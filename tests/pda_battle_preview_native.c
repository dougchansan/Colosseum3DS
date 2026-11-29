/* Host probe for the summary model's battle-pack source: real C3T loader,
 * battle3d index and idle animation; GPU ownership stubbed. Without
 * arguments only the idle-clip choice is checked. With a prepared
 * boot/battle3d folder (private, never committed) every species the index
 * names, or the species listed after it, is opened, sampled and framed. */
#include "pda_preview.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int initialized,busy,frames;
int c3_stage_renderer_set_texture_routing(const uint8_t route[3],char *e,size_t n)
{(void)route;(void)e;(void)n;assert(!"battle packs carry no shiny routing");return C3_RENDER_ERROR;}
int c3_stage_renderer_set_modulation(size_t index,const uint8_t brightness[3])
{(void)index;(void)brightness;assert(!"battle packs carry no shiny modulation");return 0;}
int c3_stage_renderer_init(const C3Title *const *models,size_t count,char *error,size_t capacity)
{
    (void)error;(void)capacity;assert(!initialized&&count==1&&models[0]);
    assert(models[0]->vertex_count<=C3_STAGE_MAX_VERTICES&&models[0]->texture_count<=C3_STAGE_MAX_TEXTURES);
    initialized=1;return C3_RENDER_OK;
}
bool c3_stage_renderer_try_shutdown(void){if(busy)return false;initialized=0;return true;}
static float worst=0,worst_still=0,worst_orbit=0;
/* Largest |NDC| of a vertex under the look-at camera (Y up); every vertex
 * in front of the near plane. */
static float projected(const C3TitleCamera *c,const float v[3])
{
    float f[3],r[3],u[3],d[3],l=0;
    for(unsigned k=0;k<3;++k){f[k]=c->target[k]-c->eye[k];l+=f[k]*f[k];}
    l=sqrtf(l);for(unsigned k=0;k<3;++k)f[k]/=l;
    r[0]=-f[2];r[1]=0;r[2]=f[0];l=sqrtf(r[0]*r[0]+r[2]*r[2]);r[0]/=l;r[2]/=l;
    u[0]=r[1]*f[2]-r[2]*f[1];u[1]=r[2]*f[0]-r[0]*f[2];u[2]=r[0]*f[1]-r[1]*f[0];
    for(unsigned k=0;k<3;++k)d[k]=v[k]-c->eye[k];
    float z=d[0]*f[0]+d[1]*f[1]+d[2]*f[2],x=d[0]*r[0]+d[1]*r[1]+d[2]*r[2],y=d[0]*u[0]+d[1]*u[1]+d[2]*u[2];
    assert(z>c->near_plane&&z<c->far_plane);
    float t=tanf(c->fov_y_degrees*.5f*.01745329252f);
    return fmaxf(fabsf(y)/(z*t),fabsf(x)/(z*t*c->aspect));
}
int c3_stage_renderer_draw(const C3Title *const *models,size_t count,const C3TitleCamera *camera,float fade,C3TitleRenderStats *stats,char *error,size_t capacity)
{
    (void)stats;(void)error;(void)capacity;assert(initialized&&fade==1.f&&count==1);
    for(unsigned j=0;j<models[0]->vertex_count;++j){
        const float *v=models[0]->draw_vertices[j].pos;
        for(unsigned k=0;k<3;++k)assert(isfinite(v[k]));
        float r=projected(camera,v);if(r>worst)worst=r;
    }
    ++frames;return C3_RENDER_OK;
}
static void clip_choice(void)
{
    C3Title t;memset(&t,0,sizeof t);C3Battle3dModel m;memset(&m,0,sizeof m);
    for(unsigned i=0;i<C3_BATTLE3D_ENTRIES;++i)m.entry_clip[i]=C3_BATTLE3D_NO_CLIP;
    uint32_t clip=99;float period=-1;
    t.clip_count=3;t.fps=60;t.clips[2]=(C3TitleClip){10,90,1};t.clips[1]=(C3TitleClip){0,30,0};
    assert(!c3_pda_preview_battle_clip(&m,&t,&clip,&period)); /* no idle entry */
    m.entry_clip[0]=3;assert(!c3_pda_preview_battle_clip(&m,&t,&clip,&period)); /* out of range */
    m.entry_clip[0]=2;assert(c3_pda_preview_battle_clip(&m,&t,&clip,&period)&&clip==2&&period==0);
    m.entry_clip[0]=1;assert(c3_pda_preview_battle_clip(&m,&t,&clip,&period)&&clip==1&&fabsf(period-.5f)<1e-6f);
    m.kind=1;assert(!c3_pda_preview_battle_clip(&m,&t,&clip,&period)); /* a trainer pack */
}
static int open_draw(const char *root,unsigned species)
{
    char error[256];C3PdaPreview *preview=NULL;
    if(!c3_pda_preview_open_battle(&preview,root,(uint16_t)species,error,sizeof error)){
        assert(!preview&&!initialized);fprintf(stderr,"species %u: %s\n",species,error);return 0;}
    assert(c3_pda_preview_source(preview)==C3_PDA_SOURCE_BATTLE);
    /* Original pose first (no stick), then a C-stick orbit. */
    worst=0;
    for(unsigned tick=0;tick<=240;++tick)
        assert(c3_pda_preview_draw(preview,(float)tick/60.f,NULL,error,sizeof error)==C3_RENDER_OK);
    float still=worst;
    for(unsigned tick=0;tick<=240;++tick){
        c3_pda_preview_control(preview,.5f,tick<120?-.25f:.25f,1.f/60.f);
        assert(c3_pda_preview_draw(preview,(float)tick/60.f,NULL,error,sizeof error)==C3_RENDER_OK);
    }
    if(getenv("C3_FRAMING_LOG"))fprintf(stderr,"species %u still %.3f orbit %.3f\n",species,(double)still,(double)worst);
    if(still>worst_still)worst_still=still;
    if(worst>worst_orbit)worst_orbit=worst;
    busy=1;assert(!c3_pda_preview_close(&preview)&&preview&&initialized);
    busy=0;assert(c3_pda_preview_close(&preview)&&!preview&&!initialized);
    return 1;
}
int main(int argc,char **argv)
{
    clip_choice();
    char error[256];C3PdaPreview *preview=NULL;
    assert(!c3_pda_preview_open_battle(&preview,"/nonexistent-battle3d",197,error,sizeof error)&&!preview);
    assert(!c3_pda_preview_open_any(&preview,"/nonexistent-pda","/nonexistent-battle3d",197,0,0,error,sizeof error)&&!preview);
    if(argc<2){printf("Summary battle model: idle clip choice checked (no prepared pack folder given).\n");return 0;}
    unsigned opened=0,missing=0;
    if(argc>2){for(int i=2;i<argc;++i){if(open_draw(argv[1],(unsigned)strtoul(argv[i],NULL,10)))++opened;else return 1;}}
    else{
        char path[512];C3Battle3dIndex index={0};snprintf(path,sizeof path,"%s/index.c3n",argv[1]);
        if(!c3_battle3d_index_load(&index,path,error,sizeof error)){fprintf(stderr,"%s\n",error);return 1;}
        for(unsigned s=1;s<=411;++s){
            if(!c3_battle3d_species(&index,(uint16_t)s,NULL)){++missing;continue;}
            if(open_draw(argv[1],s))++opened;else{c3_battle3d_index_free(&index);return 1;}
        }
        c3_battle3d_index_free(&index);
        /* The PDA source wins only when its folder has the species. */
        assert(c3_pda_preview_open_any(&preview,"/nonexistent-pda",argv[1],197,0,0,error,sizeof error));
        assert(c3_pda_preview_source(preview)==C3_PDA_SOURCE_BATTLE&&c3_pda_preview_close(&preview));
    }
    printf("Summary battle model: %u species opened, %u not in the index, %d frames; still pose within %.2f of the screen edge (C-stick orbit %.2f).\n",
           opened,missing,frames,(double)worst_still,(double)worst_orbit);
    /* The original pose keeps the whole idle loop on the top screen; the
     * C-stick orbit (a 3DS extra) may turn a long model past an edge. */
    assert(worst_still<1.f);
    return 0;
}
