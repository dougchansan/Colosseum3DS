#include "battle_general_stage.h"
#include "colosseum3ds/battle_general_view.h"
#include "colosseum3ds/battle_send_out.h"
#include "save_codec.h"
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ARENA UINT32_MAX
#define EFFECT (UINT32_MAX - 1u)
#define CUTIN_IDLE (UINT32_MAX - 4u)   /* the partner's cut-in model, not shown */
#define CUTIN_PARKED (UINT32_MAX - 5u) /* the hero trainer while the cut-in stands in */
#define PARTNER_CUTIN_SEQUENCE 0x32u
#define PARTNER_CUTIN_SPECIAL 0xA0u

static uint32_t word(const unsigned char *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static float real(const unsigned char *p){uint32_t u=word(p);float f;memcpy(&f,&u,4);return f;}
static int fail(char *e,size_t n,const char *s){if(e&&n)snprintf(e,n,"%s",s);return 0;}

/* battleGridUpdate's one-trainer layout in arena units (0.1), the same grid
 * the encounter-10 scene uses: hero side at -x facing +x. Singles stand on
 * the centre line. */
static void slot_position(unsigned slot,unsigned per_side,float out[4])
{
    static const float doubles[4][3]={{-3.5f,0,-2.625f},{-3.5f,0,2.625f},{3.5f,0,2.625f},{3.5f,0,-2.625f}};
    if(slot<4){memcpy(out,doubles[slot],12);if(per_side<2)out[2]=0;}
    /* The hero trainer stands behind his team but off the command camera's
     * centre line (the source grid has him at z 0, in front of that view). */
    else{out[0]=slot==4?-5.6875f:5.6875f;out[1]=0;out[2]=slot==4?-4.2f:0;}
    out[3]=slot==4||slot<2?(float)M_PI/2:-(float)M_PI/2;
}

const char *c3_battle_general_stage_missing(const C3Battle3dIndex *x,const C3BattleGeneralCast *c)
{
    if(!x||!x->bytes)return "no index";
    if(!c3_battle3d_floor(x,c->floor,NULL))return "floor";
    for(unsigned i=0;i<4;++i)if(c->species[i]&&!c3_battle3d_species(x,c->species[i],NULL))return "species";
    if(!c3_battle3d_trainer(x,c->trainer[0],NULL))return "hero trainer";
    if(!c3_battle3d_trainer(x,c->trainer[1],NULL))return "trainer";
    return NULL;
}

static int read_file(const char *path,unsigned char *out,size_t cap,size_t *bytes)
{
    FILE *f=fopen(path,"rb");if(!f)return 0;
    *bytes=fread(out,1,cap,f);int extra=fgetc(f),io=ferror(f);fclose(f);
    return !io&&extra==EOF;
}

static void wzx_close(C3BattleGeneralStage *s);
static void release(C3BattleGeneralStage *s)
{
    wzx_close(s);
    c3_particle_cancel(&s->particles);c3_wzx_damage_cancel(&s->damage);
    for(uint32_t i=s->count;i>0;--i)c3_title_close(&s->models[i-1]);
    s->count=0;free(s->particle_bytes);s->particle_bytes=NULL;s->damage_available=0;
}

static int model_for_slot(const C3BattleGeneralStage *s,unsigned slot)
{
    for(uint32_t i=0;i<s->count;++i)if(s->slots[i]==slot)return (int)i;
    return -1;
}
static int sound(C3BattleGeneralStage *s,uint32_t id,char *e,size_t n);
#include "battle_general_wzx.inc"

/* Load a pack once; a second cast member with the same pack borrows it. */
static int load_actor(C3BattleGeneralStage *s,const char *root,const C3Battle3dModel *m,unsigned slot,char *e,size_t n)
{
    char path[512];
    if(s->count>=C3_GSTAGE_MODELS)return fail(e,n,"Battle stage model limit.");
    uint32_t i=s->count;int shared=-1;
    for(uint32_t j=0;j<i;++j)if(s->slots[j]<6&&!s->models[j].borrowed_storage&&!strcmp(s->files[j],m->file)){shared=(int)j;break;}
    if(shared>=0){if(!c3_title_instance(&s->models[i],&s->models[shared],e,n))return 0;}
    else{
        if(snprintf(path,sizeof path,"%s/%s",root,m->file)>=(int)sizeof path)return fail(e,n,"Battle model path too long.");
        if(!c3_title_load(&s->models[i],path,e,n))return 0;
    }
    snprintf(s->files[i],sizeof s->files[i],"%s",m->file);
    s->count=i+1;s->slots[i]=slot;
    c3_battle3d_roles(m,s->roles[i]);
    C3Title *t=&s->models[i];
    if(s->roles[i][0]==C3_BATTLE3D_NO_CLIP||s->roles[i][0]>=t->clip_count)return fail(e,n,"Battle model has no idle clip.");
    for(unsigned r=0;r<9;++r)if(s->roles[i][r]!=C3_BATTLE3D_NO_CLIP&&s->roles[i][r]>=t->clip_count)return fail(e,n,"Battle model role clip out of range.");
    s->clips[i]=s->roles[i][0];
    slot_position(slot,s->cast.active_per_side,s->transforms[i]);
    s->transforms[i][4]=m->scale;
    s->appear[i]=1;s->draw[i]=t;
    if(slot<6){memcpy(s->part_bone[slot],m->part_bone,17);s->scale_selector[slot]=(int8_t)m->scale_selector;memcpy(s->timing[slot],m->timing,sizeof s->timing[slot]);
        memcpy(s->entry_clip[slot],m->entry_clip,sizeof s->entry_clip[slot]);}
    return 1;
}

static int damage_load(C3BattleGeneralStage *s,const char *root,char *e,size_t n)
{
    char path[512];
    if(!root)return 1;
    if(snprintf(path,sizeof path,"%s/bite_damage.c3w",root)>=(int)sizeof path)return 0;
    errno=0;FILE *f=fopen(path,"rb");
    if(!f)return errno==ENOENT?1:fail(e,n,"Cannot inspect the damage effect descriptor.");
    fclose(f);
    if(s->count>=C3_GSTAGE_MODELS)return fail(e,n,"Battle stage model limit (effect).");
    if(!c3_wzx_damage_load(&s->damage_program,path,e,n))return 0;
    if(snprintf(path,sizeof path,"%s/bite_damage.c3t",root)>=(int)sizeof path)return 0;
    uint32_t i=s->count;
    if(!c3_title_load(&s->models[i],path,e,n))return 0;
    s->count=i+1;s->damage_model=i;s->slots[i]=EFFECT;
    C3Title *m=&s->models[i];uint8_t hash[20];
    c3_save_codec_sha1(hash,m->file_data,(uint32_t)m->file_bytes);
    if(memcmp(hash,s->damage_program.model_sha1,20)||m->clip_count!=1||m->clips[0].loop||m->bone_count<=s->damage_program.particle_bone)
        return fail(e,n,"Damage effect model differs from its descriptor.");
    if(!c3_title_animate(m,0,0))return fail(e,n,"Cannot sample the damage effect.");
    memcpy(s->damage_particle_local,(const float[3]){m->pose.matrices[s->damage_program.particle_bone][3],
        m->pose.matrices[s->damage_program.particle_bone][7],m->pose.matrices[s->damage_program.particle_bone][11]},12);
    s->draw[i]=m;s->transforms[i][4]=1;
    for(unsigned j=0;j<9;++j)s->roles[i][j]=0;
    if(snprintf(path,sizeof path,"%s/bite_damage.c3p",root)>=(int)sizeof path)return 0;
    f=fopen(path,"rb");if(!f)return fail(e,n,"Missing damage particle pack.");
    int ok=fseek(f,0,SEEK_END)==0;long length=ok?ftell(f):-1;
    if(length<=0||(unsigned long)length>C3_PARTICLE_PACK_MAX_BYTES||fseek(f,0,SEEK_SET))ok=0;
    if(ok){s->particle_bytes=malloc((size_t)length);ok=s->particle_bytes&&fread(s->particle_bytes,1,(size_t)length,f)==(size_t)length;}
    fclose(f);
    if(!ok)return fail(e,n,"Cannot read the damage particle pack.");
    if(!c3_particle_pack_decode(&s->particle_pack,s->particle_bytes,(size_t)length,s->damage_program.particles_sha1,e,n))return 0;
    s->damage_available=1;
    return 1;
}

/* Bring the renderer up over the current models (load, and after a swap). */
static int renderer_start(C3BattleGeneralStage *s,char *error,size_t cap)
{
#ifndef C3_NO_GPU_SKIN
    {uint64_t actors=0;for(uint32_t i=0;i<s->count;++i)if(s->slots[i]<6u||(int32_t)i==s->cutin_model)actors|=UINT64_C(1)<<i;
     c3_stage_renderer_request_gpu_skin(actors);}
#endif
    if(c3_stage_renderer_init(s->draw,s->count,error,cap)!=C3_RENDER_OK)return 0;
    s->initialized=1;
    /* #69: the arena packs lead; depth resets before the actors and effects. */
    {uint32_t stage=0;while(stage<s->count&&s->slots[stage]==ARENA)++stage;
     if(!c3_stage_renderer_set_depth_split(stage))return fail(error,cap,"Battle depth split rejected.");}
    if(s->damage_available&&c3_stage_renderer_particle_pack(&s->particle_pack,error,cap)!=C3_RENDER_OK)return 0;
    wzx_register_banks(s,error,cap);
    for(uint32_t i=0;i<s->count;++i){
        const float *t=s->transforms[i];C3Title *m=&s->models[i];
        if(s->slots[i]==ARENA&&m->clip_count==1&&m->clips[0].frame_count==1&&
           t[0]==0&&t[1]==0&&t[2]==0&&t[3]==0&&t[4]==1){
            s->immutable[i]=1;
            if(!c3_stage_renderer_set_static(i,true))return fail(error,cap,"Static arena admission failed.");
        }
    }
    return 1;
}

static int arena_alternate; /* #113 */
void c3_battle_general_stage_set_arena_alternate(int on){arena_alternate=on?1:0;}

int c3_battle_general_stage_load(C3BattleGeneralStage *s,const C3Battle3dIndex *x,const C3BattleGeneralCast *cast,
                                 const C3BattlePack *pack,const char *root,const char *effects,
                                 const uint16_t hp[4],FILE *trace,char *error,size_t cap)
{
    unsigned char data[128+128*16];char path[512],name[32];size_t bytes=0;
    if(!s||!x||!cast||!root||!hp)return fail(error,cap,"Invalid battle stage arguments.");
    memset(s,0,sizeof *s);s->trace=trace;s->cast=*cast;s->pack=pack;s->message_ms=1100;
    s->index=x;s->cutin_model=s->cutin_parked=-1;
    const char *missing=c3_battle_general_stage_missing(x,cast);
    if(missing){snprintf(error,cap,"No prepared 3D %s.",missing);return 0;}
    c3_battle3d_floor(x,cast->floor,name);
    if(snprintf(path,sizeof path,"%s/%s",root,name)>=(int)sizeof path)return fail(error,cap,"Battle path too long.");
    if(!read_file(path,data,sizeof data,&bytes))return fail(error,cap,"Missing or oversized battle floor descriptor.");
    if(bytes<128||memcmp(data,"C3BV",4)||word(data+4)!=1||word(data+8)!=bytes||word(data+16)!=0)
        return fail(error,cap,"Invalid battle floor descriptor header.");
    uint32_t arenas=word(data+12);
    if(!arenas||arenas>8||bytes!=128u+128u*arenas)return fail(error,cap,"Battle floor descriptor bounds.");
    float camera[12];for(unsigned i=0;i<12;++i){camera[i]=real(data+32+4*i);if(!isfinite(camera[i]))return fail(error,cap,"Nonfinite battle floor camera.");}
    memcpy(s->camera.eye,camera,12);memcpy(s->camera.target,camera+3,12);s->camera.roll=camera[6];
    s->camera.fov_y_degrees=camera[7];s->camera.near_plane=camera[8];s->camera.far_plane=camera[9];s->camera.aspect=camera[10];
    if(camera[7]<=0||camera[7]>=180||camera[8]<=0||camera[9]<=camera[8]||camera[10]<=0)return fail(error,cap,"Invalid battle floor camera.");
    for(uint32_t i=0;i<arenas;++i){
        const unsigned char *r=data+128+128*i;uint32_t slot=word(r+48),shared=word(r+52);
        if(!memchr(r,0,48)||!r[0]||strchr((const char *)r,'/')||strchr((const char *)r,'\\')||strstr((const char *)r,"..")||slot!=ARENA)goto invalid;
        uint32_t m=s->count;
        for(unsigned j=0;j<5;++j){s->transforms[m][j]=real(r+96+4*j);if(!isfinite(s->transforms[m][j]))goto invalid;}
        if(s->transforms[m][4]<=0)goto invalid;
        if(shared!=UINT32_MAX){if(shared>=m||s->models[shared].borrowed_storage)goto invalid;
            if(!c3_title_instance(&s->models[m],&s->models[shared],error,cap))goto bad;}
        else{if(snprintf(path,sizeof path,"%s/%s",root,(const char *)r)>=(int)sizeof path)goto invalid;
            if(!c3_title_load(&s->models[m],path,error,cap))goto bad;}
        s->count=m+1;s->slots[m]=ARENA;
        s->clips[m]=word(r+56);if(s->clips[m]>=s->models[m].clip_count)goto invalid;
        /* #113: +64 names the clip the floor's init script loops instead
         * under its story flags (prepare_battle_stages.py ARENA_ALTERNATE);
         * the battle setup decides through the cast. */
        {uint32_t alternate=word(r+64);
         if(alternate!=UINT32_MAX){if(alternate>=s->models[m].clip_count)goto invalid;
             if(arena_alternate)s->clips[m]=alternate;}}
        for(unsigned j=0;j<9;++j)s->roles[m][j]=s->clips[m];
        s->draw[m]=&s->models[m];s->appear[m]=1;
    }
    for(unsigned slot=0;slot<6;++slot){
        C3Battle3dModel model;
        int ok=slot<4?cast->species[slot]&&c3_battle3d_species(x,cast->species[slot],&model):
                      c3_battle3d_trainer(x,cast->trainer[slot-4],&model);
        if(!ok)continue;
        if(!load_actor(s,root,&model,slot,error,cap))goto bad;
    }
    if(model_for_slot(s,0)<0||model_for_slot(s,2)<0)goto invalid;
    /* Without the original base camera (battle_home.c3h, loaded with the
     * WZX layer), the command-phase view of the encounter-10 scene: behind
     * and above the hero's side looking across at the opponents, through
     * the 30-degree lens that geometry was framed for. A floor's own scene
     * camera has any lens (floor 7: 5.4 degrees from far away), so only its
     * roll and clip planes are kept. */
    {
        float player[3]={0,0,0},enemy[3]={0,0,0};
        for(unsigned slot=0;slot<4;++slot){float p[4];slot_position(slot,2,p);float *side=slot<2?player:enemy;
            for(unsigned j=0;j<3;++j)side[j]+=p[j]*.5f;}
        float axis[2]={enemy[0]-player[0],enemy[2]-player[2]};
        float span=sqrtf(axis[0]*axis[0]+axis[1]*axis[1]);
        axis[0]/=span;axis[1]/=span;
        s->camera.eye[0]=player[0]-axis[0]*7.5f;s->camera.eye[1]=player[1]+3.2f;s->camera.eye[2]=player[2]-axis[1]*7.5f;
        s->camera.target[0]=player[0]+axis[0]*span*.75f;s->camera.target[1]=player[1]+.9f;s->camera.target[2]=player[2]+axis[1]*span*.75f;
        s->camera.fov_y_degrees=30.f;
    }
    if(!damage_load(s,effects,error,cap))goto bad;
    if(wzx_open(s,root)){wzx_load_persistent(s,root);if(trace){fprintf(trace,"wzx_layer rows=%lu persistent=%u\n",(unsigned long)s->wzx->index.rows,s->wzx->persistent_sequences);fflush(trace);}}
    c3_battle_presentation_init(&s->presentation,hp);
    if(!c3_battle_presentation_wait_limit(&s->presentation,20000))goto invalid;
    if(!renderer_start(s,error,cap)){if(!s->initialized)goto bad;return 0;}
    if(trace){fprintf(trace,"general_stage_loaded floor=%u descriptor=%s models=%lu species=%u,%u,%u,%u trainers=%u,%u damage_effect=%u\n",
        cast->floor,name,(unsigned long)s->count,cast->species[0],cast->species[1],cast->species[2],cast->species[3],
        cast->trainer[0],cast->trainer[1],s->damage_available);fflush(trace);}
    return 1;
invalid:fail(error,cap,"Invalid battle floor or cast descriptor.");
bad:release(s);return 0;
}

/* Best effort: a sound the audio backend has not prepared plays nothing
 * (logged once per id) rather than stopping the battle. */
static int sound(C3BattleGeneralStage *s,uint32_t id,char *e,size_t n)
{
    char problem[160];
    if(!id)return 1;
    /* MusyX positions battle sounds at their owner: pan by where the owner
     * stands across the current view. */
    if(s->sound_cue_pan){
        float pan=0;int m=s->sound_owner>=0?model_for_slot(s,(unsigned)s->sound_owner):-1;
        if(m>=0){const C3TitleCamera *c=&s->camera;
            float f[3]={c->target[0]-c->eye[0],0,c->target[2]-c->eye[2]};
            float d[3]={s->transforms[m][0]-c->eye[0],0,s->transforms[m][2]-c->eye[2]};
            float right[2]={-f[2],f[0]},rl=sqrtf(right[0]*right[0]+right[1]*right[1]),dl=sqrtf(d[0]*d[0]+d[2]*d[2]);
            if(rl>1e-4f&&dl>1e-4f)pan=.8f*(d[0]*right[0]+d[2]*right[1])/(rl*dl);}
        if(s->sound_cue_pan(id,pan))return 1;
    }
    if(!s->sound_cue)return 1;
    if(!s->sound_cue(++s->cue_serial,id,problem,sizeof problem)&&s->trace&&s->missing_sound!=id){
        s->missing_sound=id;fprintf(s->trace,"general_sound_unavailable id=%lx reason=%s\n",(unsigned long)id,problem);fflush(s->trace);}
    (void)e;(void)n;return 1;
}

static void start_clip(C3BattleGeneralStage *s,int m,unsigned role,int hold)
{
    if(m<0)return;
    uint32_t clip=s->roles[m][role];
    if(clip==C3_BATTLE3D_NO_CLIP)return;
    s->clips[m]=clip;s->clocks[m]=0;s->hold[m]=(uint8_t)hold;
    const C3Title *t=&s->models[m];
    if(clip!=s->roles[m][0]&&!t->clips[clip].loop){
        c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;
    }
}

static int damage_begin(C3BattleGeneralStage *s,int target,uint32_t sequence,char *e,size_t n)
{
    if(!s->damage_available||target<0)return 1;
    if(s->damage.active){c3_wzx_damage_cancel(&s->damage);c3_particle_cancel(&s->particles);}
    if(!c3_wzx_damage_begin(&s->damage,&s->damage_program))return fail(e,n,"Damage clock initialization failed.");
    const float *owner=s->transforms[target],*a=s->damage_program.anchor;
    float *t=s->transforms[s->damage_model],co=cosf(owner[3]),si=sinf(owner[3]);
    t[0]=owner[0]+owner[4]*(co*a[0]+si*a[2]);t[1]=owner[1]+owner[4]*a[1];
    t[2]=owner[2]+owner[4]*(-si*a[0]+co*a[2]);t[3]=owner[3];t[4]=.75f;
    s->damage_owner=(uint32_t)target;s->damage_sequence=sequence;s->particles_started=0;
    c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;
    return 1;
}

/* The status condition's or stat change's own battle special (the
 * Shadow aura, 0x3A/0xD9, on the appearing Pokemon), or a trainer's. */
static void status_special(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e)
{
    const unsigned owner=e->trainer?3u+e->trainer:e->target;
    s->presentation.duration_ms=s->message_ms;
    if(s->wzx&&e->effect&&(owner==4||owner==5||(owner<4&&s->presentation.visible[owner]))){
        const char *name=c3_wzx_index_special(&s->wzx->index,e->effect);
        s->wzx_id=0x1000u|e->effect;
        if(name&&wzx_begin(s,name,3,owner,owner<4?e->actor:owner)){s->wzx_attack_wait=1;c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;}
    }
}

/* battleGridReplaceTrainer(trainer, cut-in) and back: the cut-in model takes
 * the hero trainer's grid place, and slot 4's PKX rows are exchanged with
 * the cut-in's so the sequence reads its entries and timing. */
static void cutin_swap(C3BattleGeneralStage *s,int on)
{
    int hero=on?model_for_slot(s,4):s->cutin_parked,cut=s->cutin_model;
    if(cut<0||hero<0||(on!=0)==(s->cutin_active!=0))return;
    uint8_t bones[17];float timing[C3_BATTLE3D_ENTRIES][4];uint32_t clips[C3_BATTLE3D_ENTRIES];
    memcpy(bones,s->part_bone[4],sizeof bones);memcpy(s->part_bone[4],s->cutin_part_bone,sizeof bones);memcpy(s->cutin_part_bone,bones,sizeof bones);
    {int8_t k=s->scale_selector[4];s->scale_selector[4]=s->cutin_scale_selector;s->cutin_scale_selector=k;}
    memcpy(timing,s->timing[4],sizeof timing);memcpy(s->timing[4],s->cutin_timing,sizeof timing);memcpy(s->cutin_timing,timing,sizeof timing);
    memcpy(clips,s->entry_clip[4],sizeof clips);memcpy(s->entry_clip[4],s->cutin_entry_clip,sizeof clips);memcpy(s->cutin_entry_clip,clips,sizeof clips);
    if(on){
        s->slots[hero]=CUTIN_PARKED;s->slots[cut]=4;s->cutin_parked=hero;
        memcpy(s->transforms[cut],s->transforms[hero],4*sizeof(float)); /* its own scale stays */
        s->clips[cut]=s->roles[cut][0];s->clocks[cut]=0;s->hold[cut]=0;s->appear[cut]=1;s->sampled[cut]=0;
    }else{s->slots[cut]=CUTIN_IDLE;s->slots[hero]=4;s->cutin_parked=-1;s->sampled[hero]=0;}
    s->cutin_active=(uint8_t)(on!=0);
}

/* fn_8022E6F0 mode 0: fn_801DE418(0x32), battleGridReplaceTrainer, special
 * 0xA0 (kind 4) on it until it ends. Without the pack or the sequence the
 * aura plays alone (traced drawn=0). */
static int cutin_begin(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e)
{
    int drawn=0;
    if(s->wzx&&s->cutin_model>=0&&model_for_slot(s,4)>=0&&c3_wzx_index_special(&s->wzx->index,PARTNER_CUTIN_SPECIAL)){
        cutin_swap(s,1);
        drawn=wzx_special(s,PARTNER_CUTIN_SPECIAL,4,0,0)!=NULL;
        if(!drawn)cutin_swap(s,0);
    }
    if(s->trace){fprintf(s->trace,"general_partner_cutin owner=%u special=0xA0 model=trn%03u drawn=%d\n",(unsigned)e->target,PARTNER_CUTIN_SEQUENCE,drawn);fflush(s->trace);}
    if(!drawn)return 0;
    s->cutin_event=*e;s->wzx_attack_wait=1;
    c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;
    return 1;
}

/* Load the cut-in model for a batch that shows it (best effort: a missing
 * pack or no room leaves the aura alone). Appended after the batch's effect
 * models, it is released with them. */
static void cutin_load(C3BattleGeneralStage *s,const char *root)
{
    C3Battle3dModel model;char path[512],problem[160]="";
    if(s->cutin_model>=0||!s->index||!c3_battle3d_sequence(s->index,PARTNER_CUTIN_SEQUENCE,&model)||s->count>=C3_GSTAGE_MODELS||
       snprintf(path,sizeof path,"%s/%s",root,model.file)>=(int)sizeof path)return;
    uint32_t i=s->count;C3Title *t=&s->models[i];
    if(!c3_title_load(t,path,problem,sizeof problem)){
        memset(t,0,sizeof *t);
        if(s->trace){fprintf(s->trace,"general_partner_cutin_unloaded reason=%s\n",problem);fflush(s->trace);}
        return;
    }
    c3_battle3d_roles(&model,s->roles[i]);
    if(s->roles[i][0]>=t->clip_count){c3_title_close(t);memset(t,0,sizeof *t);return;}
    for(unsigned r=0;r<9;++r)if(s->roles[i][r]!=C3_BATTLE3D_NO_CLIP&&s->roles[i][r]>=t->clip_count)s->roles[i][r]=s->roles[i][0];
    snprintf(s->files[i],sizeof s->files[i],"%s",model.file);
    s->count=i+1;s->slots[i]=CUTIN_IDLE;s->clips[i]=s->roles[i][0];s->clocks[i]=0;s->hold[i]=0;s->appear[i]=1;s->sampled[i]=0;
    memset(s->transforms[i],0,sizeof s->transforms[i]);s->transforms[i][4]=model.scale;s->draw[i]=t;
    memcpy(s->cutin_part_bone,model.part_bone,sizeof s->cutin_part_bone);s->cutin_scale_selector=(int8_t)model.scale_selector;
    memcpy(s->cutin_timing,model.timing,sizeof s->cutin_timing);
    memcpy(s->cutin_entry_clip,model.entry_clip,sizeof s->cutin_entry_clip);
    s->cutin_model=(int32_t)i;
}

#define FAINT_WAIT_MAX_MS 3000u /* a damage sequence without an end mark: freed */
/* fn_80224060: fightOutPokemonFreeAllSequenceWaza, then KizetuEffect (the
 * faint clip and the ball's downin special). */
static void faint_begin(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e)
{
    int m=e->target<4?model_for_slot(s,e->target):-1;
    s->presentation.duration_ms=s->message_ms;
    if(e->target<4)wzx_free_owner(s,e->target);
    if(m>=0&&s->roles[m][4]!=C3_BATTLE3D_NO_CLIP)start_clip(s,m,4,1);
    if(e->target<4&&wzx_special(s,ball_special(e->effect,3),e->target,0,0)){s->wzx_attack_wait=1;c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;}
}

/* The target's half of a move (kind 2) plays before the event it is marked
 * on: once the attack is over on the event that names the move (Whirlwind);
 * an earlier strike's on the same target gives way to it. Then an HP event's bar
 * moves at the damage mark (waitanimation 5) with the tail playing on; a line
 * waits for the end (waitanimation 6). */
enum { PART_NONE, PART_ATTACK, PART_PLAYS };
#define HP_BAR_MS 450u
#define PART_WAIT_MAX_MS 10000u /* a half that never ends on its own: freed */
static int part_start(C3BattleGeneralStage *s)
{
    const C3BattlePreviewEvent *e=&s->part_event;
    s->wzx_id=e->part_move;
    s->part_run=wzx_begin(s,wzx_part_name(s,e),2,e->part_at,e->part_from);
    s->part_wait=s->part_run?PART_PLAYS:PART_NONE;s->part_wait_ms=0;
    if(s->part_run)s->wzx_move=1;
    c3_battle_presentation_wait(&s->presentation,0);
    if(s->part_run){c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;}
    return s->part_run!=NULL;
}
static int part_begin(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e)
{
    if(!wzx_part_name(s,e))return 0;
    s->part_event=*e;s->part_wait_ms=0;
    s->part_wait=e->kind==C3_PREVIEW_EVENT_MOVE&&s->wzx_attack_wait?PART_ATTACK:PART_NONE;
    if(!s->part_wait)return part_start(s);
    c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;
    return 1;
}
static void event_shown(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e);
/* 1 while the event still waits for its half. */
static int part_step(C3BattleGeneralStage *s,uint32_t ms)
{
    if(!s->part_wait)return 0;
    const C3BattlePreviewEvent *e=&s->part_event;
    int hp=e->kind==C3_PREVIEW_EVENT_HP,late=(s->part_wait_ms+=ms)>=PART_WAIT_MAX_MS;
    if(s->part_wait==PART_ATTACK){if(s->wzx_attack_wait)return 1;}
    else{
        WzxRun *r=s->part_run;
        if(r&&r->active&&!late&&!(hp&&c3_wzx_player_reached(&r->player,C3_WZX_TIME_DAMAGE)))return 1;
        if(late&&s->trace){fprintf(s->trace,"general_part_late move=%u owner=%u\n",e->part_move,e->part_at);fflush(s->trace);}
        if(late)wzx_free_owner(s,e->part_at);
        if(hp)s->presentation.duration_ms=HP_BAR_MS;
        s->part_run=NULL;s->part_wait=PART_NONE;c3_battle_presentation_wait(&s->presentation,0);
        if(!hp&&e->kind!=C3_PREVIEW_EVENT_MOVE)event_shown(s,e);
        return 1;
    }
    if(!part_start(s)&&e->kind!=C3_PREVIEW_EVENT_MOVE)event_shown(s,e);
    return 1;
}

/* EffectHit from its bar on (0x80375FA9): the lines of the strike, then
 * waitanimation 6, and only then side effects, "fainted!" (faint_wait, which
 * cuts it short), the next target or the next move. The strikes of one move on
 * one target follow each other's bar instead (0x803764C6). */
static void event_go(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e);
static int tail_begin(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e)
{
    if(!wzx_running(s,2)||e->beside||e->kind==C3_PREVIEW_EVENT_FAINT)return 0;
    if(e->kind==C3_PREVIEW_EVENT_HP&&e->part_move&&wzx_hit_running(s,e->part_at))return 0;
    s->tail_event=*e;s->tail_wait=1;
    c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;
    return 1;
}
/* 1 while an event waits. The last event of the log has nothing after it to
 * hold: c3_battle_general_stage_idle waits then. */
static int tail_step(C3BattleGeneralStage *s,uint32_t ms)
{
    if(!s->tail_wait&&s->presentation.cursor<s->presentation.count){s->tail_ms=0;return 0;}
    if(wzx_running(s,2)){
        s->tail_ms+=ms;
        if(s->tail_ms<PART_WAIT_MAX_MS)return s->tail_wait;
        if(s->trace){fprintf(s->trace,"general_part_late tail\n");fflush(s->trace);}
        for(unsigned q=0;q<4;++q)if(wzx_hit_running(s,q))wzx_free_owner(s,q);
    }
    s->tail_ms=0;
    if(!s->tail_wait)return 0;
    s->tail_wait=0;c3_battle_presentation_wait(&s->presentation,0);
    event_go(s,&s->tail_event);
    return 1;
}

static void event(const C3BattlePreviewEvent *e,int finished,void *user)
{
    C3BattleGeneralStage *s=user;
    /* A send-out whose out sequence never showed the Pokemon (no out
     * special prepared, no free player) still leaves it on the field. */
    if(finished&&e->kind==C3_PREVIEW_EVENT_SEND_OUT&&e->target<4&&!s->presentation.visible[e->target]){
        int m=model_for_slot(s,e->target);
        if(m>=0){s->presentation.visible[e->target]=1;s->appear[m]=1;}
    }
    if(finished&&(s->under|s->aloft)){
        /* moveend cases 11 and 12: a Dig that missed, was blocked or never
         * came leaves its user in sight, a Fly puts it down; one that fell or
         * left is gone. */
        if((e->kind==C3_PREVIEW_EVENT_FAINT||e->kind==C3_PREVIEW_EVENT_SEND_OUT)&&e->target<4){s->under&=(uint8_t)~(1u<<e->target);wzx_land(s,e->target);}
        for(unsigned q=0;q<4;++q)if(((s->under|s->aloft)&~e->hidden)>>q&1u){
            s->presentation.visible[q]=1;s->under&=(uint8_t)~(1u<<q);wzx_land(s,q);
            if(s->trace){fprintf(s->trace,"general_in_sight owner=%u\n",q);fflush(s->trace);}
        }
    }
    if(finished||s->error[0])return;
    if(tail_begin(s,e))return;
    event_go(s,e);
}
static void event_go(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e)
{
    if(e->kind!=C3_PREVIEW_EVENT_MOVE&&part_begin(s,e))return;
    event_shown(s,e);
    if(e->kind==C3_PREVIEW_EVENT_MOVE)(void)part_begin(s,e);
}
static void event_shown(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e)
{
    switch(e->kind){
    case C3_PREVIEW_EVENT_INTRO:
        s->presentation.duration_ms=s->message_ms+400;
        /* fight_action.c intro: the floor's appear sequence, then the
         * opponent trainer's intro with its message. */
        if(s->wzx){
            int floor=s->cast.intro_wzx&&wzx_special(s,s->cast.intro_wzx,5,0,0)!=NULL;
            if(!floor)(void)wzx_special(s,TRAINER_INTRO,5,0,0);
            if(wzx_running(s,4)){s->wzx_attack_wait=1;c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;}
        }
        break;
    case C3_PREVIEW_EVENT_STATUS:
        /* fn_8022E6F0: the partner's cut-in first; its aura follows when
         * special 0xA0 ends (c3_battle_general_stage_step). */
        if(e->cutin&&cutin_begin(s,e))break;
        status_special(s,e);
        break;
    case C3_PREVIEW_EVENT_MESSAGE:case C3_PREVIEW_EVENT_MISS:case C3_PREVIEW_EVENT_CRITICAL:
        s->presentation.duration_ms=s->message_ms;
        /* A recall (fightOutPokemonModosuEffect): the ball's in special. */
        if(e->kind==C3_PREVIEW_EVENT_MESSAGE&&(e->effect&0xFF00)==0x100&&e->actor<4&&s->presentation.visible[e->actor]&&wzx_special(s,ball_special(e->effect&0xFF,0),e->actor,0,0)){
            s->wzx_attack_wait=1;c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;
        }
        break;
    case C3_PREVIEW_EVENT_SEND_OUT:{
        int m=e->target<4?model_for_slot(s,e->target):-1;
        if(m>=0){s->appear[m]=1;s->clips[m]=s->roles[m][0];s->clocks[m]=0;s->hold[m]=0;}
        s->presentation.duration_ms=s->message_ms;
        /* fightOutPokemonDasuEffect: ball open, then out with the cry. The
         * Pokemon stays hidden through the open sequence (its action 2);
         * the out sequence shows it (action 3) and grows it from its
         * carrier (battle_send_out.h). */
        {uint16_t voice=e->target<4?c3_battle_pack_species_voice(s->pack,s->cast.species[e->target]):0;
         if(e->target<4&&wzx_special(s,ball_special(e->effect,1),e->target,ball_special(e->effect,2),voice)){
             s->wzx_attack_wait=1;c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;
         }else{
             /* No ball sequences: the Pokemon grows in place with the cry. */
             if(m>=0&&e->target<4){s->presentation.visible[e->target]=1;s->appear[m]=0;}
             if(voice&&!sound(s,voice,s->error,sizeof s->error))return;
         }}
        break;}
    case C3_PREVIEW_EVENT_MOVE:{
        int m=e->actor<4?model_for_slot(s,e->actor):-1;
        unsigned role=c3_general_view_move_role(s->pack,e->move);
        s->presentation.duration_ms=s->message_ms;
        s->wzx_move=0;s->wzx_motion_free=0;
        if(s->wzx&&e->actor<4){
            unsigned kind=1;
            const char *attack=wzx_move_name(s,e,&kind);
            s->wzx_id=e->move;
            if(attack&&wzx_begin(s,attack,kind,e->actor,e->target)){
                s->wzx_move=1;s->wzx_attack_wait=1;s->wzx_motion_free=kind==1;
                c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;
                break;
            }
        }
        start_clip(s,m,role?role:2,0);
        break;}
    case C3_PREVIEW_EVENT_HP:{
        int m=e->target<4?model_for_slot(s,e->target):-1;
        s->presentation.duration_ms=HP_BAR_MS;
        if(e->target<4&&e->hp[e->target]<e->hp_before[e->target]){
            if(s->wzx_move&&e->actor<4){start_clip(s,m,3,0);break;}
            start_clip(s,m,3,0);
            if(e->actor<4&&!damage_begin(s,m,e->sequence,s->error,sizeof s->error))return;
        }
        break;}
    case C3_PREVIEW_EVENT_FAINT:
        s->presentation.duration_ms=s->message_ms;
        /* The damage sequence holds the timeline only to its hit mark; in
         * the original the HP drain and messages that follow outlast it.
         * Here the faint waits for it (defect #118). */
        if(e->target<4&&wzx_hit_running(s,e->target)){
            wzx_owner_down(s,e->target);
            s->faint_event=*e;s->faint_wait=1;s->faint_wait_ms=0;
            c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;
            break;
        }
        faint_begin(s,e);
        break;
    case C3_PREVIEW_EVENT_OUTCOME:{
        int won=e->outcome==C3_PREVIEW_PLAYER_WON,lost=e->outcome==C3_PREVIEW_PLAYER_LOST;
        s->presentation.duration_ms=s->message_ms+600;
        if(won||lost){start_clip(s,model_for_slot(s,4),won?7:8,1);start_clip(s,model_for_slot(s,5),won?8:7,1);
            /* fight_action.c: wzx_win / wzx_lose on the hero's side. */
            if(s->wzx)(void)wzx_special(s,won?BATTLE_WIN:BATTLE_LOSE,4,0,0);}
        break;}
    default:break;
    }
}

int c3_battle_general_stage_submit(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e,uint32_t count)
{
    if(!s||!s->initialized||!c3_battle_presentation_submit(&s->presentation,e,count))return 0;
    s->faint_wait=0;s->part_wait=PART_NONE;s->part_run=NULL;s->tail_wait=0;s->tail_ms=0;
    for(uint32_t i=0;i<count;++i)if(e[i].kind==C3_PREVIEW_EVENT_INTRO){memset(s->presentation.visible,0,sizeof s->presentation.visible);break;}
    return 1;
}

void c3_battle_general_stage_away(const C3BattleGeneralStage *s,C3BattleStageAway *away)
{
    memset(away,0,sizeof *away);away->under=s->under;
    for(unsigned q=0;q<4;++q){
        int m=model_for_slot(s,q);
        if(s->aloft>>q&1u&&m>=0){away->aloft|=(uint8_t)(1u<<q);away->lift[q]=s->transforms[m][1]-s->aloft_base[q][1];}
    }
}
/* Those out of sight were loaded so; those in the air are raised again. */
void c3_battle_general_stage_keep_away(C3BattleGeneralStage *s,const C3BattleStageAway *away)
{
    s->under=away->under;
    for(unsigned q=0;q<4;++q){
        int m=model_for_slot(s,q);
        if(!(away->aloft>>q&1u)||m<0)continue;
        memcpy(s->aloft_base[q],s->transforms[m],sizeof s->aloft_base[q]);
        s->transforms[m][1]+=away->lift[q];s->aloft|=(uint8_t)(1u<<q);
    }
}

int c3_battle_general_stage_cutin(const C3BattleGeneralStage *s)
{
    return s&&s->cutin_active;
}

uint32_t c3_battle_general_stage_shown(const C3BattleGeneralStage *s)
{
    if(!s)return 0;
    /* What waits for a hit to play is not told yet, nor is its HP lost. */
    int waits=s->faint_wait||s->tail_wait||(s->part_wait&&s->part_event.kind!=C3_PREVIEW_EVENT_MOVE);
    return waits&&s->presentation.cursor?s->presentation.cursor-1:s->presentation.cursor;
}

int c3_battle_general_stage_idle(const C3BattleGeneralStage *s)
{
    return s&&s->presentation.cursor>=s->presentation.count&&(s->viewer||!wzx_running(s,2));
}

/* The move viewer (wazaViewer.c). */
#define VIEWER_GAP_MS 1000u /* idle between replays (the viewer replays on command) */
/* The attacker back at its seat, idle and shown (a sequence may have hidden
 * or carried it: Fly, Dig, a ball's drive). */
static void viewer_seat(C3BattleGeneralStage *s)
{
    int m=model_for_slot(s,0);
    if(m<0)return;
    float scale=s->transforms[m][4];
    slot_position(0,1,s->transforms[m]);s->transforms[m][4]=scale;s->under=s->aloft=0;
    s->clips[m]=s->roles[m][0];s->clocks[m]=0;s->hold[m]=0;s->appear[m]=1;
    s->presentation.visible[0]=1;
    if(s->wzx){s->wzx->owner_tint[0]=0;s->wzx->floor_tint=0;}
}
static int viewer_begin(C3BattleGeneralStage *s)
{
    viewer_seat(s);s->viewer_gap_ms=0;
    if(!s->viewer_name[0]){
        /* No effect sequence: the battle plays only the attack clip
         * (the MOVE event's start_clip, role by the move). */
        int m=model_for_slot(s,0);
        if(m<0||s->viewer_role<1||s->viewer_role>2||s->roles[m][s->viewer_role]==C3_BATTLE3D_NO_CLIP)return 0;
        s->clips[m]=s->roles[m][s->viewer_role];s->clocks[m]=0;s->hold[m]=0;
        ++s->viewer_loops;
        if(s->trace){fprintf(s->trace,"viewer_move_begin move=%u clip_role=%u loop=%lu\n",s->viewer_move,s->viewer_role,(unsigned long)s->viewer_loops);fflush(s->trace);}
        return 1;
    }
    WzxRun *r=wzx_begin_id(s,s->viewer_name,s->viewer_kind,0,2,s->viewer_move);
    if(!r)return 0;
    ++s->viewer_loops;
    if(s->trace){fprintf(s->trace,"viewer_move_begin move=%u name=%s kind=%u loop=%lu\n",s->viewer_move,s->viewer_name,s->viewer_kind,(unsigned long)s->viewer_loops);fflush(s->trace);}
    return 1;
}
static void viewer_loop(C3BattleGeneralStage *s,uint32_t ms)
{
    if(!s->viewer_move||wzx_running(s,0))return;
    int m=model_for_slot(s,0);
    /* The attack clip runs past its sequence on some moves: replay from idle. */
    if(m>=0&&s->clips[m]!=s->roles[m][0])return;
    s->viewer_gap_ms+=ms;
    if(s->viewer_gap_ms<VIEWER_GAP_MS)return;
    if(!viewer_begin(s)){s->viewer_move=0;s->viewer_name[0]=0;}
}
/* The WazaViewer reset camera (fn_801D624C: cameraSetTarget(attacker),
 * GSscene_SetMode(5), cameraSetDistance 70 (lbl_8047E310), cameraSetHeight
 * 30 (lbl_8047E314), cameraSetRotY 0 (lbl_8047E2E4); camera.c's default
 * fov 30 (lbl_8047D720)): the eye on the +Z side of the attacker, which
 * faces +X, looking at it from that height and distance. The 3DS distance
 * fits the idle loop's bounds on the top screen (the summary model's rule)
 * rather than the debug tool's fixed 7 units with pad zoom. */
#define VIEWER_HEIGHT 30.f
#define VIEWER_DISTANCE 70.f
#define VIEWER_FOV 30.f
#define VIEWER_ASPECT (400.f/240.f)
static int viewer_frame(C3BattleGeneralStage *s,char *e,size_t n)
{
    int m=model_for_slot(s,0);
    if(m<0)return fail(e,n,"Viewer has no attacker.");
    C3Title *t=&s->models[m];const C3TitleClip *c=&t->clips[s->roles[m][0]];
    float loop=t->fps>0&&c->frame_count?(float)c->frame_count/t->fps:0;
    float lo[3]={INFINITY,INFINITY,INFINITY},hi[3]={-INFINITY,-INFINITY,-INFINITY};
    t->retained=1;
    for(unsigned sample=0;sample<16;++sample){
        if(!c3_title_animate(t,s->roles[m][0],loop*(float)sample/16.f))return fail(e,n,"Viewer idle sampling failed.");
        for(uint32_t i=0;i<t->vertex_count;++i)for(unsigned k=0;k<3;++k){float v=t->draw_vertices[i].pos[k];
            if(!isfinite(v))return fail(e,n,"Invalid viewer model pose.");
            lo[k]=fminf(lo[k],v);hi[k]=fmaxf(hi[k],v);}
        if(!(loop>0))break;
    }
    float local[3],diagonal=0;
    for(unsigned k=0;k<3;++k){if(!(hi[k]>=lo[k]))return fail(e,n,"Invalid viewer model bounds.");
        local[k]=(lo[k]+hi[k])*.5f;diagonal+=(hi[k]-lo[k])*(hi[k]-lo[k]);}
    const float *x=s->transforms[m];
    float co=cosf(x[3]),si=sinf(x[3]),radius=sqrtf(diagonal)*.5f*x[4];
    if(!isfinite(radius)||radius<=0)return fail(e,n,"Invalid viewer model bounds.");
    float centre[3]={x[0]+x[4]*(co*local[0]+si*local[2]),x[1]+x[4]*local[1],x[2]+x[4]*(-si*local[0]+co*local[2])};
    float length=sqrtf(VIEWER_HEIGHT*VIEWER_HEIGHT+VIEWER_DISTANCE*VIEWER_DISTANCE);
    float distance=radius/sinf(VIEWER_FOV*.5f*.01745329252f)*1.05f;
    memset(&s->camera,0,sizeof s->camera);
    memcpy(s->camera.target,centre,sizeof centre);
    s->camera.eye[0]=centre[0];
    s->camera.eye[1]=centre[1]+distance*VIEWER_HEIGHT/length;
    s->camera.eye[2]=centre[2]+distance*VIEWER_DISTANCE/length;
    s->camera.fov_y_degrees=VIEWER_FOV;s->camera.aspect=VIEWER_ASPECT;
    s->camera.near_plane=.1f;s->camera.far_plane=fmaxf(200.f,distance*10.f);
    return 1;
}
int c3_battle_general_stage_load_viewer(C3BattleGeneralStage *s,const C3Battle3dIndex *x,uint16_t species,
                                        const char *root,FILE *trace,char *error,size_t cap)
{
    C3Battle3dModel model;
    if(!s||!x||!root)return fail(error,cap,"Invalid move viewer arguments.");
    memset(s,0,sizeof *s);s->trace=trace;s->message_ms=1100;s->cutin_model=s->cutin_parked=-1;s->sound_owner=-1;
    s->viewer=1;s->cast.species[0]=species;s->cast.active_per_side=1;
    if(!species||!c3_battle3d_species(x,species,&model))return fail(error,cap,"No prepared 3D model for this species.");
    if(!load_actor(s,root,&model,0,error,cap))goto bad;
    {const uint16_t hp[4]={1,0,0,0};c3_battle_presentation_init(&s->presentation,hp);}
    if(!viewer_frame(s,error,cap))goto bad;
    {C3TitleCamera reset=s->camera;
     if(wzx_open(s,root)){s->wzx->home_ok=0;s->wzx->home=reset;s->wzx->camera.idle_disabled=1;}
     s->camera=reset;}
    if(!renderer_start(s,error,cap)){if(!s->initialized)goto bad;return 0;}
    if(trace){fprintf(trace,"viewer_loaded species=%u file=%s wzx=%d camera=%d\n",species,s->files[model_for_slot(s,0)],s->wzx!=NULL,
        s->wzx?s->wzx->camera_ok:0);fflush(trace);}
    return 1;
bad:release(s);return 0;
}
int c3_battle_general_stage_open_viewer(C3BattleGeneralStage **out,const char *root,uint16_t species,FILE *trace,char *error,size_t cap)
{
    char path[512];C3Battle3dIndex index={0};
    if(!out||*out||!root)return fail(error,cap,"Invalid move viewer ownership.");
    if(snprintf(path,sizeof path,"%s/index.c3n",root)>=(int)sizeof path)return fail(error,cap,"Battle model path too long.");
    if(!c3_battle3d_index_load(&index,path,error,cap))return 0;
    C3BattleGeneralStage *s=calloc(1,sizeof *s);
    if(!s){c3_battle3d_index_free(&index);return fail(error,cap,"Move viewer allocation failed.");}
    int ok=c3_battle_general_stage_load_viewer(s,&index,species,root,trace,error,cap);
    c3_battle3d_index_free(&index);
    if(ok){*out=s;return 1;}
    if(s->initialized&&!c3_battle_general_stage_close(s)){*out=s;return 0;}
    release(s);free(s);return 0;
}
bool c3_battle_general_stage_free_viewer(C3BattleGeneralStage **out)
{
    if(!out||!*out)return true;
    if(!c3_battle_general_stage_close(*out))return false;
    free(*out);*out=NULL;return true;
}
int c3_battle_general_stage_viewer_move(C3BattleGeneralStage *s,uint16_t move,unsigned role,const char *root,char *error,size_t cap)
{
    if(!s||!s->viewer||!root){fail(error,cap,"Invalid move viewer.");return -1;}
    if(s->initialized){if(!c3_stage_renderer_try_shutdown()){fail(error,cap,"Renderer busy during move change.");return -1;}s->initialized=0;}
    wzx_release_batch(s);wzx_flush(s); /* the viewer shows one move at a time: nothing to keep */
    if(s->wzx){c3_wzx_camera_end(&s->wzx->camera);s->wzx->sequence_camera=0;s->wzx->camera.idle_disabled=1;s->camera=s->wzx->home;}
    viewer_seat(s);
    s->viewer_move=0;s->viewer_name[0]=0;s->viewer_kind=0;s->viewer_role=0;s->viewer_gap_ms=0;s->viewer_loops=0;
    const char *name=NULL;unsigned kind=1;WzxSequence *q=NULL;
    if(move&&s->wzx){
        uint16_t pkx=(uint16_t)slot_pkx(s,0);
        name=c3_wzx_index_move(&s->wzx->index,move,1,pkx,0);
        if(!name){name=c3_wzx_index_move(&s->wzx->index,move,3,pkx,0);kind=3;}
        if(name)q=wzx_sequence(s,root,name);
    }
    for(uint32_t i=0;i<s->count;++i)s->sampled[i]=0;
    if(!renderer_start(s,error,cap))return -1;
    if(!q){
        const char *why=!move?"none":!s->wzx?"no_wzx":!name?"no_sequence":"pack";
        if(move&&role>=1&&role<=2){
            s->viewer_move=move;s->viewer_role=(uint8_t)role;
            if(viewer_begin(s)){
                if(s->trace){fprintf(s->trace,"viewer_move_clip move=%u role=%u reason=%s\n",move,role,why);fflush(s->trace);}
                return 1;
            }
            s->viewer_move=0;s->viewer_role=0;
        }
        if(s->trace){fprintf(s->trace,"viewer_move_idle move=%u reason=%s\n",move,why);fflush(s->trace);}
        return 0;
    }
    snprintf(s->viewer_name,sizeof s->viewer_name,"%s",q->name);s->viewer_kind=(uint8_t)kind;s->viewer_move=move;
    if(!viewer_begin(s)){s->viewer_move=0;s->viewer_name[0]=0;return 0;}
    return 1;
}
int c3_battle_general_stage_viewer_playing(const C3BattleGeneralStage *s)
{
    if(!s||!s->viewer||!s->viewer_move)return 0;
    if(s->viewer_name[0])return wzx_running(s,0);
    int m=model_for_slot(s,0);
    return m>=0&&s->clips[m]!=s->roles[m][0];
}
void c3_battle_general_stage_wzx_stats(const C3BattleGeneralStage *s,unsigned *sequences,unsigned *banks,
                                       unsigned long *started,unsigned long *skipped)
{
    const struct C3BattleWzxLayer *w=s?s->wzx:NULL;
    if(sequences)*sequences=w?w->sequence_count:0;
    if(banks)*banks=w?w->bank_count:0;
    if(started)*started=w?(unsigned long)w->started:0;
    if(skipped)*skipped=w?(unsigned long)w->skipped:0;
}

static int damage_step(C3BattleGeneralStage *s,uint32_t ms,char *e,size_t n)
{
    if(!s->damage.active)return 1;
    uint32_t sounds=s->damage.sound_requests;
    if(!c3_wzx_damage_step(&s->damage,ms))return fail(e,n,"Damage clock overload.");
    const float *b=s->damage_particle_local,*t=s->transforms[s->damage_model];
    float co=cosf(t[3]),si=sinf(t[3]),position[3]={10*(t[0]+t[4]*(co*b[0]+si*b[2])),10*(t[1]+t[4]*b[1]),10*(t[2]+t[4]*(-si*b[0]+co*b[2]))};
    if(s->damage.particle_starts&&!s->particles_started){
        if(!c3_particle_begin_position_flags(&s->particles,&s->particle_pack.bank,s->damage_program.root_generator,
            0x42495445u^s->damage_sequence,position,t[3],.75f,.75f,0x10A1,e,n))return 0;
        s->particles_started=1;
    }else if(s->particles_started&&(!c3_particle_position(&s->particles,position,e,n)||!c3_particle_step(&s->particles,ms,0,e,n)))return 0;
    if(sounds!=s->damage.sound_requests&&!sound(s,s->damage_program.sound_id,e,n))return 0;
    if(c3_wzx_damage_finish(&s->damage,s->damage.model_finished,
        s->particles_started&&c3_particle_finished(&s->particles),s->damage.floor_finished)){
        if(s->trace){fprintf(s->trace,"general_damage_complete owner=%lu particles=%lu\n",(unsigned long)s->slots[s->damage_owner],(unsigned long)s->particles.emitted);fflush(s->trace);}
    }
    return 1;
}

int c3_battle_general_stage_step(C3BattleGeneralStage *s,uint32_t ms,char *error,size_t cap)
{
    if(!s||!s->initialized)return fail(error,cap,"Battle stage is not initialized.");
    if(ms>1000)ms=1000; /* a stall (load, suspend) is not battle time */
    float dt=(float)ms/1000.f;
    int active=0;
    for(uint32_t i=0;i<s->count;++i){
        if(s->immutable[i]&&s->sampled[i])continue;
        if(s->appear[i]<1){s->appear[i]+=dt*60.f/(float)C3_SEND_OUT_EMERGE_TICKS;if(s->appear[i]>1)s->appear[i]=1;}
        if(s->slots[i]==EFFECT){s->clocks[i]=s->damage.model_seconds;continue;}
        if(s->slots[i]==WZX_EFFECT_SLOT)continue;
        C3Title *m=&s->models[i];const C3TitleClip *clip=&m->clips[s->clips[i]];
        float length=(float)clip->frame_count/m->fps;
        float last=length>1.f/m->fps?length-1.f/m->fps:0;
        if(s->hold[i]&&s->clocks[i]>=last){s->clocks[i]=last;continue;} /* held on its last frame */
        s->clocks[i]+=dt;
        if(!clip->loop&&s->clocks[i]>=length){
            if(s->hold[i])s->clocks[i]=last;
            else if(s->clips[i]!=s->roles[i][0]){s->clips[i]=s->roles[i][0];s->clocks[i]=0;}
            else s->clocks[i]=0;
        }else if(s->slots[i]<6&&s->clips[i]!=s->roles[i][0]&&!clip->loop)active=1;
    }
    if(!damage_step(s,ms,error,cap))return 0;
    wzx_step(s,ms);
    if(s->viewer)viewer_loop(s,ms);
    if(s->cutin_active&&!wzx_running(s,4)){cutin_swap(s,0);status_special(s,&s->cutin_event);}
    if(s->wzx_attack_wait&&!wzx_running(s,1)&&!wzx_running(s,3)&&!wzx_running(s,4))s->wzx_attack_wait=0;
    if(s->faint_wait){
        s->faint_wait_ms+=ms;
        if(!wzx_hit_running(s,s->faint_event.target)||s->faint_wait_ms>=FAINT_WAIT_MAX_MS){
            if(s->trace){fprintf(s->trace,"general_faint_after_hit owner=%u waited_ms=%lu\n",(unsigned)s->faint_event.target,(unsigned long)s->faint_wait_ms);fflush(s->trace);}
            s->faint_wait=0;c3_battle_presentation_wait(&s->presentation,0);
            faint_begin(s,&s->faint_event);
        }
    }
    else if(tail_step(s,ms)){}
    else if(part_step(s,ms)){}
    /* The damage effect holds the timeline only until its HP gate; its
     * particles and floor flash finish behind the following events. */
    else if(s->presentation.waiting&&(!active||s->wzx_motion_free)&&!s->wzx_attack_wait&&(!s->damage.active||s->damage.hp_gates)){
        s->wzx_motion_free=0;c3_battle_presentation_wait(&s->presentation,0);
    }
    if(!c3_battle_presentation_step(&s->presentation,ms,event,s))return fail(error,cap,"Battle presentation timeline failed.");
    if(s->error[0])return fail(error,cap,s->error);
    for(uint32_t i=0;i<s->count;++i){
        C3Title *m=&s->models[i];
        const uint8_t *floor=s->wzx&&s->wzx->floor_tint?s->wzx->floor_rgb:s->damage.active&&s->damage.floor_enabled?s->damage.floor_rgb:NULL;
        if(s->slots[i]==ARENA&&!c3_stage_renderer_set_modulation(i,floor))
            return fail(error,cap,"Battle floor modulation failed.");
        if(s->wzx&&s->slots[i]<4&&!c3_stage_renderer_set_modulation(i,s->wzx->owner_tint[s->slots[i]]?s->wzx->owner_rgb[s->slots[i]]:NULL))
            return fail(error,cap,"Battle actor modulation failed.");
        if(s->immutable[i]&&s->sampled[i])continue;
        float *t=s->transforms[i];
        int visible=s->slots[i]==EFFECT?s->damage.active&&s->damage.model_visible:
                    s->slots[i]==WZX_EFFECT_SLOT?wzx_model_visible(s,i):
                    s->slots[i]==CUTIN_IDLE||s->slots[i]==CUTIN_PARKED?0:
                    /* fn_801EF7C4(0): every trainer and Pokemon is hidden
                     * while the cut-in plays; only it is shown. */
                    s->cutin_active&&s->slots[i]<6?(int32_t)i==s->cutin_model:
                    s->slots[i]>=4?1:s->presentation.visible[s->slots[i]];
        /* A Pokemon coming out of its ball grows from nothing; it is not
         * drawn until it has some size. */
        float grow=s->appear[i]<1?c3_send_out_emerge(s->appear[i]):1;
        if(grow<1e-3f)visible=0;
        m->retained=1;m->hidden=(uint8_t)!visible;
#ifndef C3_NO_GPU_SKIN
        m->gpu_batches=c3_stage_renderer_gpu_skin_mask(i);
#endif
        float scale=t[4]*grow;
        if(t[0]==0&&t[1]==0&&t[2]==0&&t[3]==0&&scale==1)m->placement.enabled=0;
        else c3_title_place_yaw(m,t,cosf(t[3]),sinf(t[3]),scale,0);
        if(!c3_title_animate(m,s->clips[i],s->clocks[i]>0?s->clocks[i]:0))return fail(error,cap,"Battle clip sampling failed.");
        s->sampled[i]=1;
        if(!visible)for(uint32_t j=0;j<m->batch_count;++j)m->pose.materials[j].visible=0;
    }
    static const float identity[12]={.1f,0,0,0,0,.1f,0,0,0,0,.1f,0};
    if(s->wzx&&!wzx_bind_systems(s)&&s->trace&&!s->particle_bind_logged){
        s->particle_bind_logged=1;fprintf(s->trace,"wzx_particle_slot_refused\n");fflush(s->trace);}
    if(s->particles_started&&s->damage.active){
        if(!c3_stage_renderer_particles(&s->particles,identity))return fail(error,cap,"Damage particle binding failed.");
    }else c3_stage_renderer_particles(NULL,NULL);
    return 1;
}

int c3_battle_general_stage_swap(C3BattleGeneralStage *s,const C3Battle3dIndex *x,unsigned slot,uint16_t species,
                                 const char *root,char *error,size_t cap)
{
    C3Battle3dModel model;char path[512];
    if(!s||slot>=4||!species)return fail(error,cap,"Invalid battle swap.");
    if(!c3_battle3d_species(x,species,&model))return fail(error,cap,"No prepared 3D species for the swap.");
    int m=model_for_slot(s,slot);
    if(m<0)return fail(error,cap,"Swap position has no model.");
    for(uint32_t j=0;j<s->count;++j)if((int)j!=m&&s->models[j].borrowed_storage&&s->slots[j]<6&&!strcmp(s->files[j],s->files[m]))
        return fail(error,cap,"Swap of a shared model needs a reload.");
    if(s->initialized){if(!c3_stage_renderer_try_shutdown())return fail(error,cap,"Renderer busy during swap.");s->initialized=0;}
    c3_particle_cancel(&s->particles);c3_wzx_damage_cancel(&s->damage);
    c3_title_close(&s->models[m]);memset(&s->models[m],0,sizeof s->models[m]);
    int shared=-1;
    for(uint32_t j=0;j<s->count;++j)if((int)j!=m&&s->slots[j]<6&&!s->models[j].borrowed_storage&&!strcmp(s->files[j],model.file)){shared=(int)j;break;}
    int ok;
    if(shared>=0)ok=c3_title_instance(&s->models[m],&s->models[shared],error,cap);
    else ok=snprintf(path,sizeof path,"%s/%s",root,model.file)<(int)sizeof path&&c3_title_load(&s->models[m],path,error,cap);
    if(!ok){if(!error[0])fail(error,cap,"Swap pack load failed.");return 0;}
    snprintf(s->files[m],sizeof s->files[m],"%s",model.file);
    c3_battle3d_roles(&model,s->roles[m]);
    C3Title *t=&s->models[m];
    if(s->roles[m][0]>=t->clip_count)return fail(error,cap,"Swapped model has no idle clip.");
    for(unsigned r=0;r<9;++r)if(s->roles[m][r]!=C3_BATTLE3D_NO_CLIP&&s->roles[m][r]>=t->clip_count)s->roles[m][r]=s->roles[m][0];
    s->clips[m]=s->roles[m][0];s->clocks[m]=0;s->hold[m]=0;s->appear[m]=1;s->sampled[m]=0;
    s->transforms[m][4]=model.scale;s->cast.species[slot]=species;s->presentation.visible[slot]=0;
    memcpy(s->part_bone[slot],model.part_bone,17);s->scale_selector[slot]=(int8_t)model.scale_selector;memcpy(s->timing[slot],model.timing,sizeof s->timing[slot]);
    memcpy(s->entry_clip[slot],model.entry_clip,sizeof s->entry_clip[slot]);
    s->draw[m]=t;
    return renderer_start(s,error,cap);
}

int c3_battle_general_stage_plays(const C3BattlePreviewEvent *e,uint32_t count)
{
    for(uint32_t i=0;i<count;++i)
        if(e[i].kind==C3_PREVIEW_EVENT_MOVE||e[i].part_move||(e[i].kind==C3_PREVIEW_EVENT_STATUS&&e[i].effect))return 1;
    return 0;
}

int c3_battle_general_stage_prepared(const C3BattleGeneralStage *s,const C3BattlePreviewEvent *e,uint32_t count)
{
    if(!s||!s->wzx||s->count!=s->wzx->base_count)return 0;
    for(uint32_t i=0;i<count;++i)if(e[i].kind==C3_PREVIEW_EVENT_STATUS&&e[i].cutin)return 0;
    return wzx_batch_cached(s,e,count);
}

int c3_battle_general_stage_prepare(C3BattleGeneralStage *s,const C3BattlePreviewEvent *e,uint32_t count,
                                    const char *root,char *error,size_t cap)
{
    if(!s||!s->wzx)return 1;
    int moves=c3_battle_general_stage_plays(e,count),cutin=0;
    for(uint32_t i=0;i<count;++i)cutin|=e[i].kind==C3_PREVIEW_EVENT_STATUS&&e[i].cutin;
    if(!moves&&!cutin&&s->count==s->wzx->base_count)return 1;
    /* Packs stay loaded across turns: a batch whose packs are all in hand
     * (and add no effect model) needs neither the card nor a renderer
     * restart, which on the console took seconds right before the move. */
    if(c3_battle_general_stage_prepared(s,e,count)){
        uint8_t rgb[3];int on;
        wzx_release_batch(s);
        if(s->trace){fprintf(s->trace,"wzx_prepare cached sequences=%u banks=%u opened=0\n",s->wzx->sequence_count,s->wzx->bank_count);fflush(s->trace);}
        /* A caller that drained the GPU also shut the renderer down
         * (c3_render_recover): it has no models, so start it again. */
        return c3_stage_renderer_get_modulation(0,rgb,&on)?1:renderer_start(s,error,cap);
    }
    if(s->initialized){if(!c3_stage_renderer_try_shutdown())return fail(error,cap,"Renderer busy during effect preparation.");s->initialized=0;}
    c3_particle_cancel(&s->particles);c3_wzx_damage_cancel(&s->damage);
    cutin_swap(s,0);s->cutin_model=-1; /* released with the batch's models */
    wzx_prepare(s,e,count,root);
    if(cutin){const char *name=c3_wzx_index_special(&s->wzx->index,PARTNER_CUTIN_SPECIAL);
        if(name)(void)wzx_sequence(s,root,name);
        cutin_load(s,root);}
    for(uint32_t i=s->wzx->base_count;i<s->count;++i)s->sampled[i]=0;
    return renderer_start(s,error,cap);
}

void c3_battle_general_stage_command_phase(C3BattleGeneralStage *s,int on)
{
    if(!s||!s->wzx)return;
    struct C3BattleWzxLayer *w=s->wzx;
    if(w->command_phase==(uint8_t)(on!=0))return;
    w->command_phase=(uint8_t)(on!=0);
    if(w->camera_ok){if(w->sequence_camera){c3_wzx_camera_end(&w->camera);w->sequence_camera=0;}c3_wzx_camera_idle_reset(&w->camera,on);}
    if(on)s->camera=w->home;
}

int c3_battle_general_stage_draw(C3BattleGeneralStage *s,C3TitleRenderStats *stats,char *error,size_t cap)
{
    return c3_stage_renderer_draw(s->draw,s->count,&s->camera,1,stats,error,cap);
}

int c3_battle_general_stage_close(C3BattleGeneralStage *s)
{
    c3_particle_cancel(&s->particles);c3_wzx_damage_cancel(&s->damage);
    if(s->initialized&&!c3_stage_renderer_try_shutdown())return 0;
    s->initialized=0;release(s);return 1;
}
