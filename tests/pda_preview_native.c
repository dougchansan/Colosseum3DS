/* Host integration probe: real C3T loader/animation, GPU ownership stubbed. */
#include "pda_preview.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int initialized,busy,frames,filters;
#ifdef C3_PDA_VALIDATE_BATCH
static unsigned invalid_batches;
#endif
#ifdef C3_PDA_VALIDATE_BATCH
#include "pda_valid_batch.inc"
#endif
int c3_stage_renderer_set_texture_routing(const uint8_t route[3],char *e,size_t n)
{(void)e;(void)n;assert(initialized&&route);++filters;return C3_RENDER_OK;}
int c3_stage_renderer_set_modulation(size_t index,const uint8_t brightness[3])
{(void)index;assert(initialized&&brightness);return 1;}
int c3_stage_renderer_init(const C3Title *const *models,size_t count,char *error,size_t capacity)
{(void)error;(void)capacity;assert(!initialized&&count&&models[0]);
size_t vertices=0,textures=0;assert(count<=C3_STAGE_MAX_MODELS);
for(size_t i=0;i<count;++i){vertices+=models[i]->vertex_count;textures+=models[i]->texture_count;}
assert(vertices<=C3_STAGE_MAX_VERTICES&&textures<=C3_STAGE_MAX_TEXTURES);
#ifdef C3_PDA_VALIDATE_BATCH
for(size_t i=0;i<count;++i)for(unsigned j=0;j<models[i]->batch_count;++j)if(!valid_batch(models[i],&models[i]->batches[j])){fprintf(stderr,"invalid part%lu batch%u flags%lx color%u alpha%u blend%f compare%u/%u refs%u/%u op%u\n",(unsigned long)i,j,(unsigned long)models[i]->batches[j].flags,models[i]->batches[j].color_mode,models[i]->batches[j].alpha_mode,models[i]->batches[j].texture2_blend,models[i]->batches[j].alpha_compare0,models[i]->batches[j].alpha_compare1,models[i]->batches[j].alpha_ref0,models[i]->batches[j].alpha_ref1,models[i]->batches[j].alpha_op);++invalid_batches;}
#endif
initialized=1;return C3_RENDER_OK;}
bool c3_stage_renderer_try_shutdown(void){if(busy)return false;initialized=0;return true;}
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
    (void)stats;(void)error;(void)capacity;assert(initialized&&fade==1.f);
    for(size_t i=0;i<count;++i)for(unsigned j=0;j<models[i]->vertex_count;++j){
        const float *v=models[i]->draw_vertices[j].pos;
        for(unsigned k=0;k<3;++k)assert(isfinite(v[k]));
        /* Entire authored model must stay on the top screen. */
        assert(projected(camera,v)<1.f);
    }
    ++frames;return C3_RENDER_OK;
}
int main(int argc,char **argv)
{
    assert(argc>=2);char error[256];C3PdaPreview *preview=NULL;
    assert(!c3_pda_preview_open(&preview,argv[1],201,1,0,error,sizeof error)&&!preview);
    assert(c3_pda_preview_open(&preview,argv[1],196,0,0,error,sizeof error)&&filters==1);
    assert(c3_pda_preview_close(&preview));
    for(unsigned species=196;species<=197;++species){
        if(!c3_pda_preview_open(&preview,argv[1],species,0x12345678,0x87654321,error,sizeof error)){fprintf(stderr,"%s\n",error);return 1;}
        for(unsigned tick=0;tick<=1200;++tick)assert(c3_pda_preview_draw(preview,(float)tick/120.f,NULL,error,sizeof error)==C3_RENDER_OK);
        busy=1;assert(!c3_pda_preview_close(&preview)&&preview&&initialized);
        busy=0;assert(c3_pda_preview_close(&preview)&&!preview&&!initialized);
    }
    for(int arg=2;arg<argc;++arg){
        unsigned species=(unsigned)strtoul(argv[arg],NULL,10);
        if(!c3_pda_preview_open(&preview,argv[1],species,0x12345678,0x87654321,error,sizeof error)){fprintf(stderr,"species%u: %s\n",species,error);return 1;}
        for(unsigned tick=0;tick<=120;++tick){c3_pda_preview_control(preview,.5f,-.25f,1.f/120.f);assert(c3_pda_preview_draw(preview,(float)tick/120.f,NULL,error,sizeof error)==C3_RENDER_OK);}
        assert(c3_pda_preview_close(&preview));
        assert(c3_pda_preview_open(&preview,argv[1],species,0,0,error,sizeof error));
        assert(c3_pda_preview_draw(preview,0,NULL,error,sizeof error)==C3_RENDER_OK);
        assert(c3_pda_preview_close(&preview));
    }
    assert(frames==2402+(argc-2)*122);
#ifdef C3_PDA_VALIDATE_BATCH
    assert(!invalid_batches);
#endif
    printf("Original PDA models: %d sampled frames; source batch, budget, shiny, camera and ownership checks passed.\n",frames);
    return 0;
}
