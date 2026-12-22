#include "colosseum3ds/title.h"
#include <zlib.h>
#define ZSTD_STATIC_LINKING_ONLY /* ZSTD_d_stableOutBuffer: no window buffer */
#include <zstd.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEADER_BYTES 128u
#define BATCH_BYTES 112u
#define TEXTURE_BYTES 24u
#define CLIP_BYTES 16u

static uint32_t u32(const uint8_t *p)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    /* One load instead of four byte loads (the console and hosts are LE). */
    uint32_t value;
    memcpy(&value, p, sizeof value);
    return value;
#else
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
#endif
}

static float f32(const uint8_t *p)
{
    uint32_t bits = u32(p);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static int fail(char *error, size_t capacity, const char *message)
{
    if (error && capacity) {
        (void)snprintf(error, capacity, "%s", message);
    }
    return 0;
}

size_t c3_title_texture_bytes(uint32_t width, uint32_t height, uint32_t gpu_format, uint32_t levels)
{
    size_t level = (size_t)width * height * (gpu_format == C3_TITLE_GPU_RGB565 ? 2u : 4u), total = 0;
    for (uint32_t i = 0; i < levels; ++i, level >>= 2) total += level;
    return total;
}

/* Every magnitude is finite, so the comparisons alone reject NaN and
 * infinities (a separate isfinite test doubled the cost of pack checks). */
static int bounded(float value, float magnitude)
{
    return fabsf(value) <= magnitude;
}

static int unit(float value)
{
    return value >= 0.0f && value <= 1.0f;
}

/* The source title uses rigid joints, but inverse-transpose is still required
 * for authored nonuniform rest scaling and interpolated affine skin matrices. */
static int normal_matrix(const float *m, float *n)
{
    /* Absolute determinants reject small, well-conditioned authored scales.
     * Normalize the basis for the singularity test, then restore inverse units. */
    double scale=0;
    static const unsigned basis[9]={0,1,2,4,5,6,8,9,10};
    for(unsigned k=0;k<9;++k){
        double value=fabs((double)m[basis[k]]);
        if(!isfinite(value))return 0;
        if(value>scale)scale=value;
    }
    if(scale==0)return 0;
    double a=m[0]/scale,b=m[1]/scale,c=m[2]/scale;
    double d=m[4]/scale,e=m[5]/scale,f=m[6]/scale;
    double g=m[8]/scale,h=m[9]/scale,i=m[10]/scale;
    double determinant=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
    if(!isfinite(determinant)||fabs(determinant)<1e-12)return 0;
    double inverse=1.0/(determinant*scale);
    n[0]=(float)((e*i-f*h)*inverse);
    n[1]=(float)((f*g-d*i)*inverse);
    n[2]=(float)((d*h-e*g)*inverse);
    n[3]=(float)((c*h-b*i)*inverse);
    n[4]=(float)((a*i-c*g)*inverse);
    n[5]=(float)((b*g-a*h)*inverse);
    n[6]=(float)((b*f-c*e)*inverse);
    n[7]=(float)((c*d-a*f)*inverse);
    n[8]=(float)((a*e-b*d)*inverse);
    for(unsigned k=0;k<9;++k)if(!isfinite(n[k]))return 0;
    return 1;
}

/* Load-time check only: true guarantees normal_matrix(m) succeeds, so the
 * double-precision inverse runs only for the rare near-singular joint. The
 * basis is normalized as there; float rounding moves the determinant of
 * entries |x| <= 1 by well under 1e-5, so |det| >= 1e-3 implies the exact
 * test's 1e-12, and scale >= 1e-20 keeps every inverse entry finite. */
static int clearly_invertible(const float *m)
{
    float scale=0.0f;
    static const unsigned basis[9]={0,1,2,4,5,6,8,9,10};
    for(unsigned k=0;k<9;++k){
        float value=fabsf(m[basis[k]]);
        if(!(value<=1.0e30f))return 0;
        if(value>scale)scale=value;
    }
    if(!(scale>=1.0e-20f))return 0;
    float s=1.0f/scale;
    float a=m[0]*s,b=m[1]*s,c=m[2]*s,d=m[4]*s,e=m[5]*s,f=m[6]*s,g=m[8]*s,h=m[9]*s,i=m[10]*s;
    float determinant=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
    return fabsf(determinant)>=1.0e-3f;
}

static void read_floats(float *out, const uint8_t *p, uint32_t count)
{
    uint32_t i;
    for (i = 0; i < count; ++i) out[i] = f32(p + i*4u);
}

/* A collapsed affine has no inverse normal. It is admissible only while
 * every batch consuming that bone is hidden; positions remain exact so the
 * neighboring visible sample interpolates toward the authored collapse. */
static int bone_hidden(const C3Title *title, const uint8_t *materials, uint32_t bone)
{
    for(uint32_t batch=0;batch<title->batch_count;++batch)
        if(f32(materials+batch*title->material_frame_bytes+20u)!=0.0f&&
           ((title->batch_bones[batch]>>bone)&1u))return 0;
    return 1;
}

/* bounded(x, 1e6f) and unit(x) on a stored float's bits, for the per-frame
 * checks: non-negative IEEE-754 floats order as their integers, and NaN
 * patterns lie above infinity, so no float compare is needed. */
#define BOUND_1E6_BITS 0x49742400u /* 1000000.0f */
static int bounded_word(uint32_t bits) { return (bits & 0x7fffffffu) <= BOUND_1E6_BITS; }
static int unit_word(uint32_t bits) { return bits <= 0x3f800000u || bits == 0x80000000u; }

static int validate_frames(const C3Title *title)
{
    uint32_t frame, bone, batch, i;
    for (frame = 0; frame < title->frame_count; ++frame) {
        const uint8_t *p = title->file_data + title->frame_offset + frame*title->frame_bytes;
        for (bone = 0; bone < title->bone_count; ++bone, p += 48u) {
            float matrix[12], normal[9];
            for (i = 0; i < 12; ++i) if (!bounded_word(u32(p+i*4u))) return 0;
            read_floats(matrix, p, 12);
            if (!clearly_invertible(matrix) && !normal_matrix(matrix, normal) &&
                !bone_hidden(title, p+(title->bone_count-bone)*48u, bone)) return 0;
        }
        for (batch = 0; batch < title->batch_count; ++batch, p += title->material_frame_bytes) {
            for (i = 0; i < 4; ++i) if (!bounded_word(u32(p+i*4u))) return 0;
            for (i = 4; i < 12; ++i) if (!unit_word(u32(p+i*4u))) return 0;
            if (f32(p+20u) != 0.0f && f32(p+20u) != 1.0f) return 0;
            if (title->format_version >= 2u) {
                for (i=12; i<16; ++i) if (!bounded_word(u32(p+i*4u))) return 0;
            }
            if (title->format_version >= 3u) {
                for (i=16; i<23; ++i) if (!bounded_word(u32(p+i*4u))) return 0;
                if (u32(p+92u)) return 0;
            }
        }
        for (i = 0; i < 11; ++i) if (!bounded_word(u32(p+i*4u))) return 0;
        if (f32(p+28u) <= 1.0f || f32(p+28u) >= 179.0f ||
            f32(p+32u) <= 0.0f || f32(p+36u) <= f32(p+32u) ||
            f32(p+40u) <= 0.0f || f32(p+40u) > 10.0f || u32(p+44u)) return 0;
    }
    return 1;
}

static int decode_owned(C3Title *title, char *error, size_t capacity)
{
    const uint8_t *data = title->file_data;
    uint32_t offsets[7], i, j, next_vertex = 0, next_frame = 0, next_pixel, vertex_bytes, light_bytes;
    uint64_t expected;
    if (title->file_bytes < HEADER_BYTES || title->file_bytes > C3_TITLE_MAX_FILE_BYTES ||
        u32(data+8) != title->file_bytes)
        return fail(error, capacity, "Invalid C3T header or file length");
    title->format_version=u32(data+4);
    if ((title->format_version != 1u || memcmp(data,"C3T1",4)) &&
        (title->format_version != 2u || memcmp(data,"C3T2",4)) &&
        (title->format_version != 3u || memcmp(data,"C3T3",4)) &&
        (title->format_version != 4u || memcmp(data,"C3T4",4)))
        return fail(error, capacity, "Unsupported C3T magic or version");
    vertex_bytes=title->format_version>=2u ? 48u:40u;
    light_bytes=title->format_version==4u ? 80u:64u;
    title->material_frame_bytes=title->format_version>=3u ? 96u:(title->format_version==2u ? 64u:48u);
    title->bone_count = u32(data+12);
    title->vertex_count = u32(data+16);
    title->batch_count = u32(data+20);
    title->texture_count = u32(data+24);
    title->clip_count = u32(data+28);
    title->frame_count = u32(data+32);
    title->light_count = u32(data+36);
    title->fps = f32(data+40);
    if (!title->bone_count || title->bone_count > C3_TITLE_MAX_BONES ||
        title->vertex_count > C3_TITLE_MAX_VERTICES || title->vertex_count%3u ||
        title->batch_count > C3_TITLE_MAX_BATCHES ||
        title->texture_count > C3_TITLE_MAX_TEXTURES ||
        !title->clip_count || title->clip_count > C3_TITLE_MAX_CLIPS ||
        !title->frame_count || title->frame_count > C3_TITLE_MAX_FRAMES ||
        !title->light_count || title->light_count > C3_TITLE_MAX_LIGHTS ||
        !isfinite(title->fps) || title->fps < 1.0f || title->fps > 120.0f)
        return fail(error, capacity, "Title section count or timing exceeds limits");
    if ((!title->vertex_count || !title->batch_count || !title->texture_count) &&
        (title->vertex_count || title->batch_count || title->texture_count))
        return fail(error, capacity, "Transform-only titles require all geometry sections empty");
    /* Byte 112 is the texture encoding: 0 = RGBA8 rows, 1 = GPU-native
     * (tools/pack_textures.py). The rest stays reserved. */
    if (data[112] > 1u) return fail(error, capacity, "Unknown title texture encoding");
    for (i = 113u; i < HEADER_BYTES; ++i) if (data[i]) return fail(error, capacity, "Reserved title header bytes must be zero");
    for (i = 0; i < 7u; ++i) offsets[i] = u32(data+44u+i*4u);
    title->frame_offset = offsets[5];
    title->frame_bytes = u32(data+72u);
    if (title->frame_bytes != (title->bone_count+1u)*48u+title->batch_count*title->material_frame_bytes)
        return fail(error, capacity, "Invalid title frame stride");
    expected = HEADER_BYTES;
    if (offsets[0] != expected) return fail(error, capacity, "Noncanonical title vertex offset");
    expected += (uint64_t)title->vertex_count*vertex_bytes;
    if (offsets[1] != expected) return fail(error, capacity, "Noncanonical title batch offset");
    expected += (uint64_t)title->batch_count*BATCH_BYTES;
    if (offsets[2] != expected) return fail(error, capacity, "Noncanonical title texture offset");
    expected += (uint64_t)title->texture_count*TEXTURE_BYTES;
    if (offsets[3] != expected) return fail(error, capacity, "Noncanonical title clip offset");
    expected += (uint64_t)title->clip_count*CLIP_BYTES;
    if (offsets[4] != expected) return fail(error, capacity, "Noncanonical title light offset");
    expected += (uint64_t)title->light_count*light_bytes;
    if (offsets[5] != expected) return fail(error, capacity, "Noncanonical title frame offset");
    expected += (uint64_t)title->frame_count*title->frame_bytes;
    if (offsets[6] != expected || expected+u32(data+76u) != title->file_bytes)
        return fail(error, capacity, "Title section extents exceed file bounds");
    title->vertices = (C3TitleVertex *)calloc(title->vertex_count?title->vertex_count:1, sizeof *title->vertices);
    title->draw_vertices = (C3TitleDrawVertex *)calloc(title->vertex_count?title->vertex_count:1, sizeof *title->draw_vertices);
    title->batches = (C3TitleBatch *)calloc(title->batch_count?title->batch_count:1, sizeof *title->batches);
    title->textures = (C3TitleTexture *)calloc(title->texture_count?title->texture_count:1, sizeof *title->textures);
    if (!title->vertices || !title->draw_vertices || !title->batches || !title->textures)
        return fail(error, capacity, "Not enough memory for title geometry");
    title->resident_bytes = sizeof *title + title->file_bytes +
        title->vertex_count*(sizeof *title->vertices + sizeof *title->draw_vertices) +
        title->batch_count*sizeof *title->batches + title->texture_count*sizeof *title->textures;
    for (i = 0; i < title->vertex_count; ++i) {
        const uint8_t *p = data+offsets[0]+i*vertex_bytes;
        C3TitleVertex *v = title->vertices+i;
        read_floats(v->pos,p,3);
        read_floats(v->normal,p+12u,3);
        read_floats(v->uv,p+24u,2);
        memcpy(v->rgba,p+32u,4);
        v->bone = u32(p+36u);
        if (title->format_version>=2u) read_floats(v->uv2,p+40u,2);
        for (j=0; j<8; ++j) if (!bounded_word(u32(p+j*4u))) return fail(error,capacity,"Nonfinite or excessive title vertex");
        for (j=0; j<3; ++j) if (!bounded(v->normal[j],1.001f)) return fail(error,capacity,"Invalid title vertex normal");
        if (v->bone >= title->bone_count) return fail(error,capacity,"Title vertex bone is out of range");
        for (j=0; j<2; ++j) if (!bounded(v->uv2[j],1000000.0f)) return fail(error,capacity,"Invalid second texture coordinate");
    }
    for (i = 0; i < title->batch_count; ++i) {
        const uint8_t *p = data+offsets[1]+i*BATCH_BYTES;
        C3TitleBatch *b = title->batches+i;
        b->first=u32(p); b->count=u32(p+4); b->texture=u32(p+8); b->flags=u32(p+12);
        b->color_mode=u32(p+16); b->alpha_mode=u32(p+20);
        /* Raw HSD TObj map modes: REPLACE (5) is what mode 0 draws; ALPHA_MASK
         * (1) is drawn as MODULATE (4 colour, 3 alpha), an approximation the
         * renderer has no stage for (four battle Pokemon packs use them). */
        if (b->color_mode==5u) b->color_mode=0u;
        else if (b->color_mode==1u) b->color_mode=4u;
        if (b->alpha_mode==1u) b->alpha_mode=3u;
        b->render_mode=u32(p+24); b->texture_flags=u32(p+28);
        read_floats(b->diffuse,p+32,3); read_floats(b->ambient,p+44,3); read_floats(b->specular,p+56,3);
        b->shininess=f32(p+68); b->alpha=f32(p+72); b->texture_blend=f32(p+76);
        b->alpha_ref0=u32(p+80); b->alpha_ref1=u32(p+84);
        b->alpha_compare0=u32(p+88); b->alpha_compare1=u32(p+92);
        b->alpha_op=u32(p+96); b->depth_compare=u32(p+100);
        b->texture2=u32(p+104);
        b->texture2_blend=title->format_version>=3u ? f32(p+108):0.0f;
        if (b->first != next_vertex || !b->count || b->count%3u || b->count > title->vertex_count-next_vertex ||
            b->texture >= title->texture_count || b->flags & ~(title->format_version>=3u ? 131071u:(title->format_version==2u ? 8191u:1023u)) ||
            ((b->flags&C3_TITLE_SECOND_UV_BLEND)&&!(b->flags&C3_TITLE_REFLECTION_BLEND)) ||
            ((b->flags&C3_TITLE_PAIRED_NORMAL_EXT)&&(!(b->flags&C3_TITLE_REFLECTION_BLEND)||(b->flags&C3_TITLE_SECOND_UV_BLEND))) ||
            ((b->flags&C3_TITLE_SOURCE_ALPHA_MASK)&&((b->flags&(C3_TITLE_REFLECTION_BLEND|C3_TITLE_SECOND_UV_BLEND))!=(C3_TITLE_REFLECTION_BLEND|C3_TITLE_SECOND_UV_BLEND)||(b->flags&C3_TITLE_PAIRED_NORMAL_EXT))) ||
            (b->flags & (C3_TITLE_CULL_BACK|C3_TITLE_CULL_FRONT)) == (C3_TITLE_CULL_BACK|C3_TITLE_CULL_FRONT) ||
            (b->color_mode!=0u && b->color_mode!=3u && b->color_mode!=4u) ||
            (b->alpha_mode!=0u && b->alpha_mode!=2u && b->alpha_mode!=3u) ||
            b->alpha_ref0>255u || b->alpha_ref1>255u || b->alpha_compare0>7u || b->alpha_compare1>7u ||
            b->alpha_op>3u || b->depth_compare>7u ||
            (title->format_version<3u && u32(p+108)) || !unit(b->texture2_blend) ||
            ((b->flags&(C3_TITLE_DUAL_MODULATE|C3_TITLE_REFLECTION_BLEND)) ? (b->texture2>=title->texture_count ||
              b->color_mode!=4u || b->alpha_mode!=0u) : b->texture2!=0u) ||
            ((b->flags&C3_TITLE_DUAL_MODULATE) && (!(b->flags&C3_TITLE_TEV_LERP) ||
              (b->flags&C3_TITLE_REFLECTION_BLEND))) ||
            (!(b->flags&C3_TITLE_REFLECTION_BLEND) && b->texture2_blend!=0.0f))
            return fail(error,capacity,"Unsupported or noncanonical title batch");
        {
            uint32_t blend=b->flags&(C3_TITLE_ADDITIVE|C3_TITLE_SUBTRACT|C3_TITLE_ADDITIVE_ONE);
            if ((blend && (blend&(blend-1u))) || (blend && !(b->flags&C3_TITLE_TRANSLUCENT)))
                return fail(error,capacity,"Conflicting title blend modes");
        }
        for (j=0; j<9; ++j) if (!unit(f32(p+32+j*4u))) return fail(error,capacity,"Invalid title material color");
        if (!bounded(b->shininess,10000.0f) || b->shininess<0 || !unit(b->alpha) || !unit(b->texture_blend))
            return fail(error,capacity,"Invalid title material scalar");
        next_vertex += b->count;
    }
    if (next_vertex != title->vertex_count) return fail(error,capacity,"Title batches do not cover vertices");
    for (i = 0; i < title->batch_count; ++i) {
        const C3TitleBatch *b = title->batches+i;
        uint64_t bones = 0;
        uint8_t unit_normals = 1;
        for (j = b->first; j < b->first+b->count; ++j) {
            const C3TitleVertex *v = title->vertices+j;
            float squared = v->normal[0]*v->normal[0]+v->normal[1]*v->normal[1]+v->normal[2]*v->normal[2];
            bones |= UINT64_C(1) << v->bone;
            if (!(fabsf(squared-1.0f) <= C3_TITLE_UNIT_TOLERANCE)) unit_normals = 0;
        }
        title->batch_bones[i] = bones;
        title->batch_unit_normals[i] = unit_normals;
    }
    next_pixel=offsets[6];
    for (i=0; i<title->texture_count; ++i) {
        const uint8_t *p=data+offsets[2]+i*TEXTURE_BYTES;
        C3TitleTexture *t=title->textures+i;
        uint32_t pixel_offset=u32(p+8),pixel_bytes=u32(p+12);
        uint32_t wrap_word=u32(p+16);
        t->width=u32(p); t->height=u32(p+4); t->wrap_s=wrap_word&0xFFu; t->wrap_t=u32(p+20);
        t->gpu_native=data[112]; t->gpu_format=C3_TITLE_GPU_RGBA8; t->levels=1u;
        if (t->gpu_native) {
            uint32_t smaller=t->width<t->height?t->width:t->height, max_levels=1u;
            while (smaller>8u) { smaller>>=1; ++max_levels; }
            t->gpu_format=(wrap_word>>8)&0xFFu; t->levels=((wrap_word>>16)&0xFFu)+1u;
            if (wrap_word>>24 || (t->gpu_format!=C3_TITLE_GPU_RGBA8 && t->gpu_format!=C3_TITLE_GPU_RGB565) ||
                t->levels>max_levels)
                return fail(error,capacity,"Invalid GPU-native title texture format or levels");
        } else if (wrap_word>2u) return fail(error,capacity,"Invalid title texture extent or wrapping");
        if (t->width<8u || t->width>1024u || t->height<8u || t->height>1024u ||
            (t->width&(t->width-1u)) || (t->height&(t->height-1u)) ||
            t->wrap_s>2u || t->wrap_t>2u ||
            pixel_bytes!=c3_title_texture_bytes(t->width,t->height,t->gpu_format,t->levels) ||
            pixel_offset!=next_pixel || (uint64_t)pixel_offset+pixel_bytes>title->file_bytes)
            return fail(error,capacity,"Invalid title texture extent or wrapping");
        t->pixels=data+pixel_offset; t->size=pixel_bytes; next_pixel+=pixel_bytes;
    }
    if (next_pixel!=title->file_bytes) return fail(error,capacity,"Trailing title pixels or missing texture bytes");
    for (i=0; i<title->clip_count; ++i) {
        const uint8_t *p=data+offsets[3]+i*CLIP_BYTES;
        C3TitleClip *clip=title->clips+i;
        clip->first_frame=u32(p); clip->frame_count=u32(p+4); clip->loop=u32(p+8);
        if (clip->first_frame!=next_frame || !clip->frame_count || clip->frame_count>title->frame_count-next_frame ||
            clip->loop>1u || u32(p+12)) return fail(error,capacity,"Invalid title clip interval");
        next_frame+=clip->frame_count;
    }
    if (next_frame!=title->frame_count) return fail(error,capacity,"Title clips do not cover frames");
    for (i=0; i<title->light_count; ++i) {
        const uint8_t *p=data+offsets[4]+i*light_bytes;
        C3TitleLight *light=title->lights+i;
        light->flags=u32(p); light->attenuation_flags=u32(p+4);
        read_floats(light->rgba,p+8,4); read_floats(light->pos,p+24,3); read_floats(light->interest,p+36,3);
        light->reference_brightness=f32(p+48); light->reference_distance=f32(p+52); light->distance_function=f32(p+56);
        light->spot_function=title->format_version==4u ? u32(p+64):0u;
        light->spot_cutoff=title->format_version==4u ? f32(p+68):0.0f;
        for (j=0; j<4; ++j) if (!unit(light->rgba[j])) return fail(error,capacity,"Invalid title light color");
        for (j=0; j<6; ++j) if (!bounded(f32(p+24+j*4u),1000000.0f)) return fail(error,capacity,"Invalid title light position");
        if (light->flags&~63u || ((light->flags&3u)==3u && title->format_version<4u) || light->attenuation_flags ||
            !unit(light->reference_brightness) || !bounded(light->reference_distance,1000000.0f) || light->reference_distance<=0 ||
            !isfinite(light->distance_function) || light->distance_function<0 || light->distance_function>3 ||
            light->distance_function!=floorf(light->distance_function) || u32(p+60))
            return fail(error,capacity,"Unsupported title light attenuation");
        if (title->format_version==4u &&
            (light->spot_function>6u || !bounded(light->spot_cutoff,360.0f) ||
             ((light->flags&3u)!=3u && (light->spot_function || light->spot_cutoff!=0.0f)) ||
             u32(p+72) || u32(p+76)))
            return fail(error,capacity,"Invalid title spotlight parameters");
    }
    if (!validate_frames(title) || !c3_title_animate(title,0u,0.0f))
        return fail(error,capacity,"Invalid title animation sample");
    if (error && capacity) error[0]='\0';
    return 1;
}

static void *(*file_alloc)(size_t)=malloc;
static void (*file_release)(void *)=free;
void c3_title_set_memory(void *(*alloc)(size_t), void (*release)(void *))
{
    file_alloc=alloc&&release?alloc:malloc;
    file_release=alloc&&release?release:free;
}

void c3_title_close(C3Title *title)
{
    if (title && title->borrowed_storage) {
        free(title->draw_vertices);
        memset(title, 0, sizeof *title);
        return;
    }
    if (!title) return;
    free(title->vertices); free(title->draw_vertices); free(title->batches); free(title->textures);
    file_release(title->file_data);
    memset(title,0,sizeof *title);
}

int c3_title_instance(C3Title *instance, const C3Title *owner, char *error, size_t capacity)
{
    if (!instance || !owner || instance == owner || owner->borrowed_storage ||
        !owner->file_data || !owner->draw_vertices)
        return fail(error, capacity, "Invalid scene instance owner");
    C3TitleDrawVertex *sampled = malloc((owner->vertex_count?owner->vertex_count:1) * sizeof *sampled);
    if (!sampled) return fail(error, capacity, "Scene instance allocation failed");
    memcpy(sampled, owner->draw_vertices, owner->vertex_count * sizeof *sampled);
    c3_title_close(instance);
    *instance = *owner;
    instance->draw_vertices = sampled;
    instance->borrowed_storage = 1;
    /* The copied vertices match the owner's pose and skinned placement; the
     * instance starts with the legacy contract and no placement of its own. */
    instance->retained = instance->hidden = 0;
    memset(&instance->placement, 0, sizeof instance->placement);
    instance->resident_bytes = sizeof *instance + owner->vertex_count * sizeof *sampled;
    if (error && capacity) error[0] = '\0';
    return 1;
}

int c3_title_parse(C3Title *title, const void *data, size_t bytes, char *error, size_t capacity)
{
    C3Title *temporary;
    if (!title || !data || bytes<HEADER_BYTES || bytes>C3_TITLE_MAX_FILE_BYTES)
        return fail(error,capacity,"Invalid title buffer or size");
    temporary=(C3Title *)calloc(1,sizeof *temporary);
    if (!temporary) return fail(error,capacity,"Not enough memory for title state");
    temporary->file_data=(uint8_t *)file_alloc(bytes);
    if (!temporary->file_data) { free(temporary); return fail(error,capacity,"Not enough memory for title data"); }
    /* Copy first: data is allowed to refer to the currently loaded title. */
    memcpy(temporary->file_data,data,bytes); temporary->file_bytes=bytes;
    if (!decode_owned(temporary,error,capacity)) { c3_title_close(temporary); free(temporary); return 0; }
    c3_title_close(title); *title=*temporary; free(temporary);
    return 1;
}

int c3_title_is_compressed(const void *data, size_t bytes, size_t *raw_bytes)
{
    const uint8_t *p=(const uint8_t *)data;
    if (!p || bytes<8u || (memcmp(p,"C3Z1",4)!=0 && memcmp(p,"C3Z2",4)!=0)) return 0;
    if (raw_bytes) *raw_bytes=(size_t)p[4]|(size_t)p[5]<<8|(size_t)p[6]<<16|(size_t)p[7]<<24;
    return 1;
}

/* Inflate one zlib stream (fed by `more`) into exactly `raw` bytes. */
typedef size_t (*InflateFeed)(void *context, const uint8_t **chunk);
static int inflate_exact(uint8_t *out, size_t raw, InflateFeed more, void *context)
{
    z_stream z; memset(&z,0,sizeof z);
    if (inflateInit(&z)!=Z_OK) return 0;
    z.next_out=out; z.avail_out=(uInt)raw;
    int status=Z_OK;
    while (status==Z_OK) {
        if (!z.avail_in) {
            const uint8_t *chunk=NULL; size_t n=more(context,&chunk);
            if (!n) break;
            z.next_in=(Bytef *)chunk; z.avail_in=(uInt)n;
        }
        status=inflate(&z,Z_NO_FLUSH);
    }
    int ok=status==Z_STREAM_END && z.total_out==raw;
    inflateEnd(&z);
    return ok;
}
/* Decompress one zstd frame (fed by `more`) into exactly `raw` bytes. The
 * whole output buffer is stable, so zstd keeps no separate window. */
static int unzstd_exact(uint8_t *out, size_t raw, InflateFeed more, void *context)
{
    ZSTD_DCtx *z=ZSTD_createDCtx(); if (!z) return 0;
    int ok=!ZSTD_isError(ZSTD_DCtx_setParameter(z,ZSTD_d_stableOutBuffer,1));
    ZSTD_outBuffer o={out,raw,0}; size_t status=1;
    while (ok && status) {
        const uint8_t *chunk=NULL; size_t n=more(context,&chunk);
        if (!n) break;
        ZSTD_inBuffer in={chunk,n,0};
        while (in.pos<in.size && status) {
            status=ZSTD_decompressStream(z,&o,&in);
            if (ZSTD_isError(status)) { ok=0; break; }
        }
    }
    ZSTD_freeDCtx(z);
    return ok && !status && o.pos==raw;
}
static int unpack_exact(int zstd, uint8_t *out, size_t raw, InflateFeed more, void *context)
{ return zstd ? unzstd_exact(out,raw,more,context) : inflate_exact(out,raw,more,context); }
typedef struct { FILE *file; uint8_t buffer[65536]; } FileFeed;
static size_t feed_file(void *context, const uint8_t **chunk)
{
    FileFeed *f=(FileFeed *)context; size_t n=fread(f->buffer,1,sizeof f->buffer,f->file);
    *chunk=f->buffer; return n;
}
typedef struct { const uint8_t *data; size_t left; } MemoryFeed;
static size_t feed_memory(void *context, const uint8_t **chunk)
{
    MemoryFeed *m=(MemoryFeed *)context; size_t n=m->left; *chunk=m->data; m->data+=n; m->left=0; return n;
}

static uint64_t (*perf_clock)(void);
/* Per thread: the New 3DS loads packs on two cores at once (pack_loader). */
static _Thread_local uint64_t last_unpack_us, last_decode_us;
static uint64_t load_now(void) { return perf_clock ? perf_clock() : 0; }
void c3_title_last_load(uint64_t *unpack_us, uint64_t *decode_us)
{
    if (unpack_us) *unpack_us=last_unpack_us;
    if (decode_us) *decode_us=last_decode_us;
}
static int adopt(C3Title *title, C3Title *temporary, char *error, size_t capacity)
{
    uint64_t started=load_now();
    int decoded=decode_owned(temporary,error,capacity);
    last_decode_us=load_now()-started;
    if (!decoded) { c3_title_close(temporary); free(temporary); return 0; }
    c3_title_close(title); *title=*temporary; free(temporary);
    return 1;
}

int c3_title_load_memory(C3Title *title, const void *data, size_t bytes, char *error, size_t capacity)
{
    size_t raw=bytes; int packed;
    last_unpack_us=last_decode_us=0;
    if (!title || !data) return fail(error,capacity,"Invalid title load arguments");
    packed=c3_title_is_compressed(data,bytes,&raw);
    if (raw<HEADER_BYTES || raw>C3_TITLE_MAX_FILE_BYTES) return fail(error,capacity,"Invalid title file size");
    C3Title *temporary=(C3Title *)calloc(1,sizeof *temporary);
    if (!temporary) return fail(error,capacity,"Not enough memory for title state");
    temporary->file_data=(uint8_t *)file_alloc(raw); temporary->file_bytes=raw;
    if (!temporary->file_data) { free(temporary); return fail(error,capacity,"Not enough memory for title file"); }
    if (packed) {
        MemoryFeed feed={(const uint8_t *)data+8,bytes-8u};
        uint64_t started=load_now();
        int unpacked=unpack_exact(((const uint8_t *)data)[3]=='2',temporary->file_data,raw,feed_memory,&feed);
        last_unpack_us=load_now()-started;
        if (!unpacked) {
            c3_title_close(temporary); free(temporary); return fail(error,capacity,"Compressed title data is invalid");
        }
    } else memcpy(temporary->file_data,data,raw);
    return adopt(title,temporary,error,capacity);
}

int c3_title_load(C3Title *title, const char *path, char *error, size_t capacity)
{
    C3Title *temporary;
    FILE *file;
    long bytes;
    last_unpack_us=last_decode_us=0;
    if (!title || !path) return fail(error,capacity,"Invalid title load arguments");
    file=fopen(path,"rb");
    if (!file) return fail(error,capacity,"Cannot open title.c3t");
    {
        /* Compressed pack: inflate straight from the file in 64 KiB reads,
         * so the compressed bytes are never held whole. */
        uint8_t head[8]; size_t raw=0;
        if (fread(head,1,sizeof head,file)==sizeof head && c3_title_is_compressed(head,sizeof head,&raw)) {
            if (raw<HEADER_BYTES || raw>C3_TITLE_MAX_FILE_BYTES) { fclose(file); return fail(error,capacity,"Invalid title file size"); }
            temporary=(C3Title *)calloc(1,sizeof *temporary);
            FileFeed *feed=(FileFeed *)malloc(sizeof *feed);
            if (!temporary || !feed) { fclose(file); free(temporary); free(feed); return fail(error,capacity,"Not enough memory for title state"); }
            temporary->file_data=(uint8_t *)file_alloc(raw); temporary->file_bytes=raw;
            if (!temporary->file_data) { fclose(file); free(temporary); free(feed); return fail(error,capacity,"Not enough memory for title file"); }
            feed->file=file;
            uint64_t started=load_now();
            int ok=unpack_exact(head[3]=='2',temporary->file_data,raw,feed_file,feed);
            last_unpack_us=load_now()-started;
            free(feed);
            if (fclose(file)!=0) ok=0;
            if (!ok) { c3_title_close(temporary); free(temporary); return fail(error,capacity,"Compressed title read failed"); }
            return adopt(title,temporary,error,capacity);
        }
        if (fseek(file,0,SEEK_SET)!=0) { fclose(file); return fail(error,capacity,"Invalid title file size"); }
    }
    if (fseek(file,0,SEEK_END)!=0 || (bytes=ftell(file))<(long)HEADER_BYTES ||
        bytes>(long)C3_TITLE_MAX_FILE_BYTES || fseek(file,0,SEEK_SET)!=0) {
        fclose(file); return fail(error,capacity,"Invalid title file size");
    }
    temporary=(C3Title *)calloc(1,sizeof *temporary);
    if (!temporary) { fclose(file); return fail(error,capacity,"Not enough memory for title state"); }
    temporary->file_data=(uint8_t *)file_alloc((size_t)bytes); temporary->file_bytes=(size_t)bytes;
    if (!temporary->file_data) { fclose(file); free(temporary); return fail(error,capacity,"Not enough memory for title file"); }
    if (fread(temporary->file_data,1,(size_t)bytes,file)!=(size_t)bytes || fgetc(file)!=EOF || ferror(file)) {
        fclose(file); c3_title_close(temporary); free(temporary); return fail(error,capacity,"Title read failed or file changed");
    }
    if (fclose(file)!=0) { c3_title_close(temporary); free(temporary); return fail(error,capacity,"Title file close failed"); }
    if (!decode_owned(temporary,error,capacity)) { c3_title_close(temporary); free(temporary); return 0; }
    c3_title_close(title); *title=*temporary; free(temporary);
    return 1;
}

static float interpolate(const uint8_t *a, const uint8_t *b, uint32_t index, float fraction)
{
    float first=f32(a+index*4u),last=f32(b+index*4u);
    return first+(last-first)*fraction;
}

static uint64_t (*perf_clock)(void);
static C3TitlePerf perf;

void c3_title_perf_clock(uint64_t (*now_us)(void))
{
    perf_clock=now_us;
}

void c3_title_perf_take(C3TitlePerf *out)
{
    if (out) *out=perf;
    memset(&perf,0,sizeof perf);
}

uint64_t c3_title_perf_animate_us(void)
{
    return perf.animate_us;
}

/* One model is sampled at a time on the main thread. Keeping the per-bone and
 * per-batch scratch out of the frame keeps the 32 KiB stack shallow. */
static float scratch_sampled[C3_TITLE_MAX_BONES][12];
static float scratch_placed[C3_TITLE_MAX_BONES][12];
static float scratch_normals[C3_TITLE_MAX_BONES][9];
static uint8_t scratch_rigid[C3_TITLE_MAX_BONES];
static C3TitleMaterialState scratch_materials[C3_TITLE_MAX_BATCHES];

static int placement_skins_alike(const C3TitlePlacement *a, const C3TitlePlacement *b)
{
    if (!a->enabled || !b->enabled) return !a->enabled && !b->enabled;
    return !memcmp(a->matrix,b->matrix,sizeof a->matrix) && !memcmp(a->normal,b->normal,sizeof a->normal);
}

/* N * transpose(N) within tolerance of identity: lengths are preserved. */
static int orthonormal(const float *n)
{
    const float tolerance=C3_TITLE_UNIT_TOLERANCE;
    float aa=n[0]*n[0]+n[1]*n[1]+n[2]*n[2],bb=n[3]*n[3]+n[4]*n[4]+n[5]*n[5],cc=n[6]*n[6]+n[7]*n[7]+n[8]*n[8];
    float ab=n[0]*n[3]+n[1]*n[4]+n[2]*n[5],ac=n[0]*n[6]+n[1]*n[7]+n[2]*n[8],bc=n[3]*n[6]+n[4]*n[7]+n[5]*n[8];
    return fabsf(aa-1.0f)<=tolerance && fabsf(bb-1.0f)<=tolerance && fabsf(cc-1.0f)<=tolerance &&
           fabsf(ab)<=tolerance && fabsf(ac)<=tolerance && fabsf(bc)<=tolerance;
}

/* Positions and UVs keep the original expressions. Normals are normalised in
 * single precision, or not at all when both the source normals and the bone's
 * normal matrix are unit within C3_TITLE_UNIT_TOLERANCE. */
static void skin_batch(const C3Title *title, const C3TitleBatch *b, const C3TitleMaterialState *state,
                       const float (*matrices)[12], int unit_normals)
{
    const C3TitleVertex *restrict source=title->vertices+b->first;
    const C3TitleVertex *end=source+b->count;
    C3TitleDrawVertex *restrict target=title->draw_vertices+b->first;
    const float us=state->uv_scale[0],uc=state->uv_cross[0],uo=state->uv_offset[0];
    const float vc=state->uv_cross[1],vs=state->uv_scale[1],vo=state->uv_offset[1];
    const float u2s=state->uv2_scale[0],u2c=state->uv2_cross[0],u2o=state->uv2_offset[0];
    const float v2c=state->uv2_cross[1],v2s=state->uv2_scale[1],v2o=state->uv2_offset[1];
    for (;source<end;++source,++target) {
        const float *m=matrices[source->bone],*n=scratch_normals[source->bone];
        const float px=source->pos[0],py=source->pos[1],pz=source->pos[2];
        const float sx=source->normal[0],sy=source->normal[1],sz=source->normal[2];
        const float u=source->uv[0],v=source->uv[1],u2=source->uv2[0],v2=source->uv2[1];
        const float x=m[0]*px+m[1]*py+m[2]*pz+m[3];
        const float y=m[4]*px+m[5]*py+m[6]*pz+m[7];
        const float z=m[8]*px+m[9]*py+m[10]*pz+m[11];
        float nx=n[0]*sx+n[1]*sy+n[2]*sz;
        float ny=n[3]*sx+n[4]*sy+n[5]*sz;
        float nz=n[6]*sx+n[7]*sy+n[8]*sz;
        if (!(unit_normals && scratch_rigid[source->bone])) {
            float squared=nx*nx+ny*ny+nz*nz;
            if (squared>1e-30f) {
                float scale=1.0f/sqrtf(squared);
                nx*=scale; ny*=scale; nz*=scale;
            } else {
                /* Degenerate lengths keep the original double-precision rule. */
                double length=sqrt((double)nx*nx+(double)ny*ny+(double)nz*nz);
                if (length>0.0) { nx=(float)(nx/length); ny=(float)(ny/length); nz=(float)(nz/length); }
            }
        }
        target->pos[0]=x; target->pos[1]=y; target->pos[2]=z;
        target->normal[0]=nx; target->normal[1]=ny; target->normal[2]=nz;
        target->uv[0]=u*us+v*uc+uo;
        target->uv[1]=u*vc+v*vs+vo;
        target->uv2[0]=u2*u2s+v2*u2c+u2o;
        target->uv2[1]=u2*v2c+v2*v2s+v2o;
        memcpy(target->rgba,source->rgba,4);
    }
}

static int animate(C3Title *title, uint32_t clip_index, float seconds)
{
    const C3TitleClip *clip;
    const C3TitlePlacement *placement;
    const uint8_t *first,*last,*material_first;
    const float (*skin)[12];
    C3TitleCamera camera;
    uint64_t changed=0,needed=0,skinned=0,stale=0,gpu=0,gpu_bones=0;
    uint32_t index,next,bone,batch,i;
    double frame;
    float fraction;
    int all;
    if (!title || !title->file_data || !title->draw_vertices || clip_index>=title->clip_count || !isfinite(seconds)) return 0;
    placement=&title->placement;
    if (placement->enabled) {
        for (i=0;i<12;++i) if (!bounded(placement->matrix[i],1e12f)) return 0;
        for (i=0;i<9;++i) if (!bounded(placement->normal[i],1e6f)) return 0;
    }
    clip=title->clips+clip_index;
    frame=seconds>0 ? (double)seconds*(double)title->fps : 0.0;
    if (clip->loop && clip->frame_count>1u) frame=fmod(frame,(double)(clip->frame_count-1u));
    else if (frame>(double)(clip->frame_count-1u)) frame=(double)(clip->frame_count-1u);
    index=(uint32_t)frame;
    next=index+1u<clip->frame_count ? index+1u : index;
    fraction=(float)(frame-(double)index);
    first=title->file_data+title->frame_offset+(clip->first_frame+index)*title->frame_bytes;
    last=title->file_data+title->frame_offset+(clip->first_frame+next)*title->frame_bytes;
    /* The legacy contract rewrites everything. A retained model rewrites a
     * batch only when a bone it uses, its UV state or the placement differs
     * from what its sampled vertices were last built from. */
    all=!title->retained || !placement_skins_alike(placement,&title->skinned_placement);
    for (bone=0; bone<title->bone_count; ++bone,first+=48u,last+=48u) {
        float *m=scratch_sampled[bone];
        for (i=0;i<12;++i) m[i]=interpolate(first,last,i,fraction);
        if (all || memcmp(m,title->pose.matrices[bone],sizeof scratch_sampled[bone])) changed|=UINT64_C(1)<<bone;
    }
    material_first=first;
    for (batch=0;batch<title->batch_count;++batch,first+=title->material_frame_bytes,last+=title->material_frame_bytes) {
        C3TitleMaterialState *state=scratch_materials+batch;
        const C3TitleMaterialState *prior=title->pose.materials+batch;
        int differs;
        for (i=0;i<2;++i) {
            state->uv_scale[i]=interpolate(first,last,i,fraction);
            state->uv_offset[i]=interpolate(first,last,i+2u,fraction);
            state->uv2_scale[i]=title->format_version>=2u ? interpolate(first,last,i+12u,fraction):1.0f;
            state->uv2_offset[i]=title->format_version>=2u ? interpolate(first,last,i+14u,fraction):0.0f;
            state->uv_cross[i]=title->format_version>=3u ? interpolate(first,last,i+16u,fraction):0.0f;
            state->uv2_cross[i]=title->format_version>=3u ? interpolate(first,last,i+18u,fraction):0.0f;
        }
        for (i=0;i<3;++i) state->specular_origin[i]=title->format_version>=3u ? interpolate(first,last,i+20u,fraction):0.0f;
        state->alpha=interpolate(first,last,4u,fraction); state->visible=f32(first+20u);
        for (i=0;i<3;++i) { state->tev0[i]=f32(first+24u+i*4u); state->konst[i]=f32(first+36u+i*4u); }
        differs=!title->batch_current[batch] || (changed&title->batch_bones[batch]) ||
            memcmp(state->uv_scale,prior->uv_scale,sizeof state->uv_scale) ||
            memcmp(state->uv_offset,prior->uv_offset,sizeof state->uv_offset) ||
            memcmp(state->uv2_scale,prior->uv2_scale,sizeof state->uv2_scale) ||
            memcmp(state->uv2_offset,prior->uv2_offset,sizeof state->uv2_offset) ||
            memcmp(state->uv_cross,prior->uv_cross,sizeof state->uv_cross) ||
            memcmp(state->uv2_cross,prior->uv2_cross,sizeof state->uv2_cross);
        if (title->retained && ((title->gpu_batches>>batch)&1u)) {
            /* The GPU skins this batch from pose.skin every draw. Its sampled
             * vertices are not maintained, so a later CPU draw must rebuild. */
            if (!title->hidden && state->visible>=0.5f) { gpu|=UINT64_C(1)<<batch; gpu_bones|=title->batch_bones[batch]; }
            stale|=UINT64_C(1)<<batch;
        } else if (!title->retained || (differs && !title->hidden && state->visible>=0.5f)) {
            skinned|=UINT64_C(1)<<batch;
            needed|=title->batch_bones[batch];
        } else if (differs) stale|=UINT64_C(1)<<batch;
    }
    for (i=0;i<3;++i) { camera.eye[i]=interpolate(first,last,i,fraction); camera.target[i]=interpolate(first,last,i+3u,fraction); }
    camera.roll=interpolate(first,last,6u,fraction);
    camera.fov_y_degrees=interpolate(first,last,7u,fraction);
    camera.near_plane=interpolate(first,last,8u,fraction);
    camera.far_plane=interpolate(first,last,9u,fraction);
    camera.aspect=interpolate(first,last,10u,fraction);
    skin=placement->enabled ? (const float (*)[12])scratch_placed : (const float (*)[12])scratch_sampled;
    for (bone=0; bone<title->bone_count; ++bone) {
        float *n=scratch_normals[bone];
        if (!(((needed|gpu_bones)>>bone)&1u)) continue;
        if (!normal_matrix(scratch_sampled[bone],n)) {
            if(!bone_hidden(title,material_first,bone))return 0;
            memset(n,0,sizeof scratch_normals[bone]);
            n[0]=n[4]=n[8]=1.0f;
        }
        if (placement->enabled) {
            const float *p=placement->matrix,*q=placement->normal,*m=scratch_sampled[bone];
            float *out=scratch_placed[bone],rotated[9];
            for (i=0;i<3;++i) {
                uint32_t column;
                for (column=0;column<4;++column)
                    out[i*4u+column]=p[i*4u]*m[column]+p[i*4u+1u]*m[4u+column]+p[i*4u+2u]*m[8u+column]+(column==3u ? p[i*4u+3u]:0.0f);
                for (column=0;column<3;++column)
                    rotated[i*3u+column]=q[i*3u]*n[column]+q[i*3u+1u]*n[3u+column]+q[i*3u+2u]*n[6u+column];
            }
            memcpy(n,rotated,sizeof rotated);
        }
        scratch_rigid[bone]=(uint8_t)orthonormal(n);
    }
    /* Nothing below can fail: commit the pose, then the changed vertices. */
    memcpy(title->pose.matrices,scratch_sampled,title->bone_count*sizeof scratch_sampled[0]);
    for (bone=0; bone<title->bone_count; ++bone) {
        if (!((gpu_bones>>bone)&1u)) continue;
        memcpy(title->pose.skin[bone],skin[bone],sizeof title->pose.skin[bone]);
        memcpy(title->pose.skin_normal[bone],scratch_normals[bone],sizeof title->pose.skin_normal[bone]);
    }
    for (batch=0;batch<title->batch_count;++batch) {
        C3TitleMaterialState *state=scratch_materials+batch;
        const C3TitleBatch *b=title->batches+batch;
        if ((gpu>>batch)&1u) {
            title->batch_current[batch]=0;
            perf.vertices_gpu+=b->count;
        } else if ((skinned>>batch)&1u) {
            skin_batch(title,b,state,skin,title->batch_unit_normals[batch]);
            ++title->batch_revision[batch];
            /* A legacy caller may rewrite these vertices after this call. */
            title->batch_current[batch]=title->retained;
            perf.vertices_animated+=b->count;
        } else {
            if ((stale>>batch)&1u) title->batch_current[batch]=0;
            perf.vertices_retained+=b->count;
        }
        if (placement->enabled && placement->origin) {
            const float *p=placement->matrix;
            float x=state->specular_origin[0],y=state->specular_origin[1],z=state->specular_origin[2];
            for (i=0;i<3;++i) state->specular_origin[i]=p[i*4u]*x+p[i*4u+1u]*y+p[i*4u+2u]*z+p[i*4u+3u];
        }
        if (title->hidden) state->visible=0.0f;
        title->pose.materials[batch]=*state;
    }
    title->pose.camera=camera;
    title->skinned_placement=*placement;
    title->active_clip=clip_index; title->active_frame=(float)frame;
    return 1;
}

uint32_t c3_title_moving_vertices(const C3Title *title, uint32_t clip_index)
{
    if (!title || !title->file_data || clip_index>=title->clip_count) return 0;
    const C3TitleClip *clip=title->clips+clip_index;
    if (clip->frame_count<2u) return 0;
    const uint8_t *base=title->file_data+title->frame_offset+(size_t)clip->first_frame*title->frame_bytes;
    uint64_t bones=0,batches=0;
    for (uint32_t f=1;f<clip->frame_count;++f) {
        const uint8_t *frame=base+(size_t)f*title->frame_bytes;
        for (uint32_t b=0;b<title->bone_count;++b)
            if (memcmp(base+b*48u,frame+b*48u,48u)) bones|=UINT64_C(1)<<b;
        const size_t materials=(size_t)title->bone_count*48u;
        for (uint32_t b=0;b<title->batch_count;++b) {
            size_t at=materials+(size_t)b*title->material_frame_bytes;
            if (memcmp(base+at,frame+at,title->material_frame_bytes)) batches|=UINT64_C(1)<<b;
        }
    }
    uint32_t moving=0;
    for (uint32_t b=0;b<title->batch_count;++b)
        if (((batches>>b)&1u) || (title->batch_bones[b]&bones)) moving+=title->batches[b].count;
    return moving;
}

int c3_title_sample_bone(const C3Title *title, uint32_t clip_index, float seconds, uint32_t bone, float out[12])
{
    const C3TitleClip *clip;
    const uint8_t *first,*last;
    double frame;
    uint32_t index,next,i;
    if (!title || !title->file_data || !out || clip_index>=title->clip_count || bone>=title->bone_count || !isfinite(seconds)) return 0;
    clip=title->clips+clip_index;
    if (!clip->frame_count) return 0;
    /* The frame choice of animate(), for one sampled bone. */
    frame=seconds>0 ? (double)seconds*(double)title->fps : 0.0;
    if (clip->loop && clip->frame_count>1u) frame=fmod(frame,(double)(clip->frame_count-1u));
    else if (frame>(double)(clip->frame_count-1u)) frame=(double)(clip->frame_count-1u);
    index=(uint32_t)frame;
    next=index+1u<clip->frame_count ? index+1u : index;
    first=title->file_data+title->frame_offset+(clip->first_frame+index)*title->frame_bytes+bone*48u;
    last=title->file_data+title->frame_offset+(clip->first_frame+next)*title->frame_bytes+bone*48u;
    for (i=0;i<12;++i) out[i]=interpolate(first,last,i,(float)(frame-(double)index));
    return 1;
}

int c3_title_animate(C3Title *title, uint32_t clip_index, float seconds)
{
    uint64_t started=perf_clock ? perf_clock() : 0;
    int result=animate(title,clip_index,seconds);
    ++perf.calls;
    if (perf_clock) perf.animate_us+=perf_clock()-started;
    return result;
}
