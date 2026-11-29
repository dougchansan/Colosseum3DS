#include "pda_preview.h"
#include "pda_spinda.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* A PDA model is one actor split into a few parts. Its descriptor bound stays
 * 16 parts; the stage model bound is sized for whole field scenes. */
#define C3_PDA_MAX_PARTS 16u
_Static_assert(C3_PDA_MAX_PARTS<=C3_STAGE_MAX_MODELS,"PDA parts must fit the stage");
struct C3PdaPreview {
    C3Title models[C3_PDA_MAX_PARTS];
    const C3Title *draw[C3_PDA_MAX_PARTS];
    unsigned count,initialized;
    float center[3],extent[3],radius,distance,yaw,pitch;
    /* The clip every part samples: 0 for a PDA pack (its single idle), the
     * PKX idle entry's pack clip for a battle pack. A nonzero period wraps
     * an idle clip the pack did not flag as looping. */
    uint32_t clip;
    float period;
    unsigned source;
};
unsigned c3_pda_preview_source(const C3PdaPreview *s){return s?s->source:0;}
static uint32_t word(const unsigned char *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static float real(const unsigned char *p){uint32_t u=word(p);float f;memcpy(&f,&u,4);return f;}
static int fail(char *e,size_t n,const char *s){if(e&&n)snprintf(e,n,"%s",s);return 0;}
/* The original menu model (menuPokemonStatus fn_8010AB00, also the
 * Strategy Memo's): no auto-rotation; the model is turned once by
 * (-0.0873, 0.2618, 0) rad, i.e. tipped back 5 degrees and turned 15
 * degrees, and the 35-degree camera on +Z at the model's centre height
 * stands 0.8 * max(width, height) / tan(17.5 deg) away. Turning the model
 * is the same as orbiting this camera the other way. */
#define C3_PDA_TURN (-.2618f)
#define C3_PDA_TILT .0873f
#define C3_PDA_FOV 35.f
#define C3_PDA_ASPECT (400.f/240.f)
static void eye_at(const C3PdaPreview *s,float distance,float yaw,float pitch,float eye[3])
{
    float angle=C3_PDA_TURN+yaw,tilt=C3_PDA_TILT+pitch;
    eye[0]=s->center[0]+sinf(angle)*cosf(tilt)*distance;
    eye[1]=s->center[1]+sinf(tilt)*distance;
    eye[2]=s->center[2]+cosf(angle)*cosf(tilt)*distance;
}
/* The original distance; the original's 200x180 window crops what comes
 * past it, the whole top screen here does not, so a deep model whose
 * bounding box would leave the screen in that pose moves back until it fits. */
static void frame(C3PdaPreview *s)
{
    float height=fmaxf(s->extent[0],s->extent[1]);if(!(height>0))height=s->radius*2.f;
    float distance=fmaxf(.8f*height/tanf(C3_PDA_FOV*.5f*.01745329252f),s->radius*1.5f);
    float t=tanf(C3_PDA_FOV*.5f*.01745329252f);
    for(unsigned pass=0;pass<40;++pass){
        float eye[3],f[3],r[3],u[3],l=0,worst=0;eye_at(s,distance,0,0,eye);
        for(unsigned k=0;k<3;++k){f[k]=s->center[k]-eye[k];l+=f[k]*f[k];}
        l=sqrtf(l);for(unsigned k=0;k<3;++k)f[k]/=l;
        r[0]=-f[2];r[1]=0;r[2]=f[0];l=sqrtf(r[0]*r[0]+r[2]*r[2]);r[0]/=l;r[2]/=l;
        u[0]=r[1]*f[2]-r[2]*f[1];u[1]=r[2]*f[0]-r[0]*f[2];u[2]=r[0]*f[1]-r[1]*f[0];
        for(unsigned corner=0;corner<8;++corner){float d[3];
            for(unsigned k=0;k<3;++k)d[k]=s->center[k]+((corner>>k)&1u?.5f:-.5f)*s->extent[k]-eye[k];
            float z=d[0]*f[0]+d[1]*f[1]+d[2]*f[2],x=d[0]*r[0]+d[1]*r[1]+d[2]*r[2],y=d[0]*u[0]+d[1]*u[1]+d[2]*u[2];
            worst=z<=0?INFINITY:fmaxf(worst,fmaxf(fabsf(y)/(z*t),fabsf(x)/(z*t*C3_PDA_ASPECT)));}
        if(worst<.97f)break;
        distance*=1.05f;
    }
    s->distance=distance;
}
bool c3_pda_preview_close(C3PdaPreview **out)
{
    if(!out||!*out)return true;
    C3PdaPreview *s=*out;
    if(s->initialized&&!c3_stage_renderer_try_shutdown())return false;
    for(unsigned i=s->count;i>0;--i)c3_title_close(&s->models[i-1]);
    free(s);*out=NULL;return true;
}
int c3_pda_preview_open(C3PdaPreview **out,const char *root,uint16_t species,uint32_t pid,uint32_t ot,char *e,size_t n)
{
    unsigned char bytes[64+48*C3_PDA_MAX_PARTS];char path[512];
    if(!out||*out||!root)return fail(e,n,"Invalid PDA preview ownership.");
    if(!species||species>411)return fail(e,n,"Invalid saved species preview.");
    if(species==201)return fail(e,n,"Unown has no canonical default PKX binding; saved-form routing is unsupported.");
    if(species==308)return fail(e,n,"Spinda requires its original five-stage material expression.");
    if(species==400)return fail(e,n,"Metagross requires original GX emboss bump mapping.");
    bool shiny=((pid>>16)^(pid&65535u)^(ot>>16)^(ot&65535u))<8u;
    if(snprintf(path,sizeof path,"%s/%u/preview.c3p",root,species)>=(int)sizeof path)return fail(e,n,"PDA preview path too long.");
    FILE *f=fopen(path,"rb");if(!f)return fail(e,n,"Original PDA model assets are missing.");
    size_t size=fread(bytes,1,sizeof bytes,f);int extra=fgetc(f),io=ferror(f);fclose(f);
    if(io||extra!=EOF||size<64||memcmp(bytes,"C3PD",4)||word(bytes+4)!=2||word(bytes+8)!=size||word(bytes+12)!=species)return fail(e,n,"Invalid PDA model descriptor.");
    unsigned count=word(bytes+16);
    if(!count||count>C3_PDA_MAX_PARTS||size!=64+48*count)return fail(e,n,"PDA model part count exceeds limits.");
    for(unsigned i=50;i<64;++i)if(bytes[i])return fail(e,n,"Invalid PDA descriptor reserved bytes.");
    for(unsigned i=44;i<47;++i)if(bytes[i]>3)return fail(e,n,"Invalid source shiny routing.");
    float bounds[6];for(unsigned i=0;i<6;++i){bounds[i]=real(bytes+20+i*4);if(!isfinite(bounds[i]))return fail(e,n,"Invalid PDA model bounds.");}
    C3PdaPreview *s=calloc(1,sizeof *s);if(!s)return fail(e,n,"PDA preview allocation failed.");
    *out=s;
    float diagonal=0;
    for(unsigned i=0;i<3;++i){float d=bounds[i+3]-bounds[i];if(d<0)goto invalid;s->center[i]=(bounds[i]+bounds[i+3])*.5f;s->extent[i]=d;diagonal+=d*d;}
    s->radius=sqrtf(diagonal)*.5f;if(!isfinite(s->radius)||s->radius<=0)goto invalid;
    frame(s);
    for(unsigned i=0;i<count;++i){const char *name=(const char *)bytes+64+48*i;
        const char *end=memchr(name,0,48);if(!end||end==name||strstr(name,"..")||strspn(name,"abcdefghijklmnopqrstuvwxyz0123456789_.")!=strlen(name))goto invalid;
        for(const char *p=end+1;p<name+48;++p)if(*p)goto invalid;
        if(snprintf(path,sizeof path,"%s/%u/%s",root,species,name)>=(int)sizeof path)goto invalid;
        if(!c3_title_load(&s->models[i],path,e,n))goto bad;
        s->count=i+1;s->draw[i]=&s->models[i];
        /* The preview only orbits its camera; sampled vertices are never rewritten. */
        s->models[i].retained=1;
        if(s->models[i].clip_count!=1||!s->models[i].clips[0].loop)goto invalid;
    }
    if(species==308){
        if(snprintf(path,sizeof path,"%s/%u/spinda.c3s",root,species)>=(int)sizeof path)goto invalid;
        if(!c3_pda_spinda_apply(s->models,s->count,pid,path,e,n))goto bad;
    }
    if(shiny)for(unsigned i=0;i<s->count;++i)for(unsigned j=0;j<s->models[i].batch_count;++j){
        C3TitleBatch *batch=&s->models[i].batches[j];
        if(batch->flags&C3_TITLE_SOURCE_ALPHA_MASK){
            /* This constant is an original solid texture folded at export,
             * so it follows the texture swap table rather than material RGB. */
            float source[4]={batch->diffuse[0],batch->diffuse[1],batch->diffuse[2],1.f};
            for(unsigned k=0;k<3;++k)batch->diffuse[k]=source[bytes[44+k]];
        }
    }
    if(c3_stage_renderer_init(s->draw,s->count,e,n)!=C3_RENDER_OK)goto bad;
    s->initialized=1;s->source=C3_PDA_SOURCE_PDA;
    if(shiny){
        if(c3_stage_renderer_set_texture_routing(bytes+44,e,n)!=C3_RENDER_OK)goto bad;
        for(unsigned i=0;i<s->count;++i)if(!c3_stage_renderer_set_modulation(i,bytes+47))goto bad;
    }
    return 1;
invalid:fail(e,n,"Invalid PDA model part or bounds.");
bad:c3_pda_preview_close(out);return 0;
}
int c3_pda_preview_battle_clip(const C3Battle3dModel *m,const C3Title *t,uint32_t *clip,float *period)
{
    if(!m||!t||!clip||!period||m->kind!=0)return 0;
    uint32_t idle=m->entry_clip[0];
    if(idle==C3_BATTLE3D_NO_CLIP||idle>=t->clip_count)return 0;
    const C3TitleClip *c=&t->clips[idle];
    *clip=idle;*period=0;
    if(!c->loop){if(!c->frame_count||!(t->fps>0))return 0;*period=(float)c->frame_count/t->fps;}
    return 1;
}
int c3_pda_preview_open_battle(C3PdaPreview **out,const char *root,uint16_t species,char *e,size_t n)
{
    char path[512];C3Battle3dIndex index={0};C3Battle3dModel model;
    if(!out||*out||!root)return fail(e,n,"Invalid PDA preview ownership.");
    if(!species||species>411)return fail(e,n,"Invalid saved species preview.");
    if(snprintf(path,sizeof path,"%s/index.c3n",root)>=(int)sizeof path)return fail(e,n,"Battle model path too long.");
    if(!c3_battle3d_index_load(&index,path,e,n))return 0;
    int found=c3_battle3d_species(&index,species,&model);
    c3_battle3d_index_free(&index);
    if(!found)return fail(e,n,"No prepared 3D model for this species.");
    if(snprintf(path,sizeof path,"%s/%s",root,model.file)>=(int)sizeof path)return fail(e,n,"Battle model path too long.");
    C3PdaPreview *s=calloc(1,sizeof *s);if(!s)return fail(e,n,"PDA preview allocation failed.");
    *out=s;
    if(!c3_title_load(&s->models[0],path,e,n))goto bad;
    s->count=1;s->draw[0]=&s->models[0];s->models[0].retained=1;
    if(!c3_pda_preview_battle_clip(&model,&s->models[0],&s->clip,&s->period)){fail(e,n,"Battle model has no idle clip.");goto bad;}
    /* Frame the whole idle loop, sampled at 16 points (a pose's first
     * frame can be far smaller than the loop: a coiled or folded start).
     * The pack is in its authored units, so the camera scales with the
     * model rather than with the battle placement scale. */
    {
        C3Title *t=&s->models[0];float lo[3]={INFINITY,INFINITY,INFINITY},hi[3]={-INFINITY,-INFINITY,-INFINITY};
        const C3TitleClip *c=&t->clips[s->clip];
        float loop=s->period>0?s->period:(t->fps>0&&c->frame_count?(float)c->frame_count/t->fps:0);
        for(unsigned sample=0;sample<16;++sample){
            if(!c3_title_animate(t,s->clip,loop*(float)sample/16.f)){fail(e,n,"Battle model idle sampling failed.");goto bad;}
            for(uint32_t i=0;i<t->vertex_count;++i)for(unsigned k=0;k<3;++k){float v=t->draw_vertices[i].pos[k];
                if(!isfinite(v)){fail(e,n,"Invalid battle model pose.");goto bad;}
                lo[k]=fminf(lo[k],v);hi[k]=fmaxf(hi[k],v);}
            if(!(loop>0))break;
        }
        float diagonal=0;
        for(unsigned k=0;k<3;++k){if(!(hi[k]>=lo[k])){fail(e,n,"Invalid battle model bounds.");goto bad;}
            s->center[k]=(lo[k]+hi[k])*.5f;s->extent[k]=hi[k]-lo[k];diagonal+=(hi[k]-lo[k])*(hi[k]-lo[k]);}
        s->radius=sqrtf(diagonal)*.5f;
        if(!isfinite(s->radius)||s->radius<=0){fail(e,n,"Invalid battle model bounds.");goto bad;}
        frame(s);
    }
    if(c3_stage_renderer_init(s->draw,s->count,e,n)!=C3_RENDER_OK)goto bad;
    s->initialized=1;s->source=C3_PDA_SOURCE_BATTLE;
    return 1;
bad:c3_pda_preview_close(out);return 0;
}
int c3_pda_preview_open_any(C3PdaPreview **out,const char *pda_root,const char *battle_root,uint16_t species,
                            uint32_t pid,uint32_t ot,char *e,size_t n)
{
    char path[512];
    if(!out||*out)return fail(e,n,"Invalid PDA preview ownership.");
    if(pda_root&&species&&species<=411&&snprintf(path,sizeof path,"%s/%u/preview.c3p",pda_root,species)<(int)sizeof path){
        FILE *f=fopen(path,"rb");
        if(f){fclose(f);return c3_pda_preview_open(out,pda_root,species,pid,ot,e,n);}
    }
    if(!battle_root)return fail(e,n,"Original PDA model assets are missing.");
    return c3_pda_preview_open_battle(out,battle_root,species,e,n);
}
int c3_pda_preview_draw(C3PdaPreview *s,float seconds,C3TitleRenderStats *stats,char *e,size_t n)
{
    if(!s||!s->initialized||!isfinite(seconds)||seconds<0){fail(e,n,"Invalid PDA preview clock.");return C3_RENDER_ERROR;}
    float sample=s->period>0?fmodf(seconds,s->period):seconds;
    for(unsigned i=0;i<s->count;++i)if(!c3_title_animate(&s->models[i],s->clip,sample)){fail(e,n,"PDA authored idle sampling failed.");return C3_RENDER_ERROR;}
    /* The original's fixed pose (frame()); the C-stick adds to that orbit
     * (a 3DS extra: the original has no rotation input). */
    C3TitleCamera camera={0};
    memcpy(camera.target,s->center,sizeof camera.target);
    eye_at(s,s->distance,s->yaw,s->pitch,camera.eye);
    camera.fov_y_degrees=C3_PDA_FOV;camera.near_plane=fmaxf(.001f,s->radius*.01f);
    camera.far_plane=s->distance+s->radius*4;camera.aspect=C3_PDA_ASPECT;
    return c3_stage_renderer_draw(s->draw,s->count,&camera,1.f,stats,e,n);
}
void c3_pda_preview_control(C3PdaPreview *s,float x,float y,float dt)
{
    if(!s||!isfinite(x)||!isfinite(y)||!isfinite(dt)||dt<0)return;
    if(dt>.1f)dt=.1f;
    x=fmaxf(-1.f,fminf(1.f,x));y=fmaxf(-1.f,fminf(1.f,y));
    s->yaw=fmodf(s->yaw+x*dt*2.f,6.283185307f);
    s->pitch=fmaxf(-1.1f,fminf(1.1f,s->pitch+y*dt*1.5f));
}
