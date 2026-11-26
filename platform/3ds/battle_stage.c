#include "battle_stage.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <errno.h>
#include "battle_audio_player.h"
#include "colosseum3ds/battle_audio.h"
#include "save_codec.h"
static uint32_t word(const unsigned char *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static float real(const unsigned char *p){uint32_t u=word(p);float f;memcpy(&f,&u,4);return f;}
static int fail(char *e,size_t n,const char *s){if(e&&n)snprintf(e,n,"%s",s);return 0;}
static void confusion_cancel(C3BattleStage *s);
static void tail_cancel(C3BattleStage *s);
static void growl_cancel(C3BattleStage *s);
static void stat_down_cancel(C3BattleStage *s);
static void tackle_cancel(C3BattleStage *s);
static void release(C3BattleStage *s){tackle_cancel(s);c3_battle_camera_close(&s->tackle_camera_program);free(s->tackle_bytes);s->tackle_bytes=NULL;s->tackle_available=s->tackle_camera_available=0;stat_down_cancel(s);c3_battle_camera_close(&s->attack_down_camera_program);c3_wzx_stat_down_program_close(&s->attack_down_program);free(s->attack_down_bytes);s->attack_down_bytes=NULL;s->attack_down_available=s->attack_down_camera_available=0;c3_battle_camera_close(&s->stat_down_camera_program);c3_wzx_stat_down_program_close(&s->stat_down_program);memset(&s->stat_down,0,sizeof s->stat_down);free(s->stat_down_bytes);s->stat_down_bytes=NULL;s->stat_down_available=s->stat_down_camera_available=0;growl_cancel(s);c3_battle_camera_close(&s->growl_camera_program);c3_wzx_growl_program_close(&s->growl_program);memset(&s->growl,0,sizeof s->growl);free(s->growl_bytes);s->growl_bytes=NULL;s->growl_available=s->growl_camera_available=0;tail_cancel(s);c3_battle_camera_close(&s->tail_camera_program);c3_wzx_tail_whip_program_close(&s->tail_program);memset(&s->tail,0,sizeof s->tail);s->tail_available=s->tail_camera_available=0;confusion_cancel(s);c3_battle_camera_close(&s->confusion_camera_program);s->confusion_camera_available=0;c3_wzx_confusion_sequence_close(&s->confusion_program);free(s->confusion_bytes[0]);s->confusion_bytes[0]=NULL;free(s->confusion_bytes[1]);s->confusion_bytes[1]=NULL;free(s->confusion_damage_particles);s->confusion_damage_particles=NULL;s->confusion_available=0;c3_wzx_reflect_cancel(&s->reflect);c3_wzx_reflect_program_close(&s->reflect_program);free(s->reflect_bytes);s->reflect_bytes=NULL;c3_battle_camera_cancel(&s->source_camera);c3_battle_camera_close(&s->camera_program);for(uint32_t i=s->count;i>0;--i)c3_title_close(&s->models[i-1]);s->count=0;free(s->particle_bytes);s->particle_bytes=NULL;}
static int stage_sound(C3BattleStage *s,uint32_t id,char *e,size_t n)
{
    if(!s->sound_cue)return 1;
    if(s->cue_serial==UINT32_MAX)return fail(e,n,"Audio cue identity exhausted.");
    return s->sound_cue(++s->cue_serial,id,e,n);
}
#include "battle_damage_effect.inc"
#include "battle_reflect_effect.inc"
#include "battle_wzx_confusion.inc"
#include "battle_tail_whip_effect.inc"
#include "battle_growl_effect.inc"
#include "battle_stat_down_effect.inc"
#include "battle_tackle_effect.inc"
int c3_battle_stage_load(C3BattleStage *s,const char *root,const uint16_t hp[4],FILE *trace,char *error,size_t cap)
{
    unsigned char data[128+128*C3_BATTLE_STAGE_MODELS];char path[512];
    if(!s||!root||!hp)return fail(error,cap,"Invalid battle stage arguments.");
    memset(s,0,sizeof *s);s->trace=trace;
    if(snprintf(path,sizeof path,"%s/scene.c3v",root)>=(int)sizeof path)return fail(error,cap,"Battle path too long.");
    FILE *f=fopen(path,"rb");if(!f)return fail(error,cap,"Missing prepared battle scene.c3v; prepare source assets.");
    size_t bytes=fread(data,1,sizeof data,f);int extra=fgetc(f);int io=ferror(f);fclose(f);
    if(io||extra!=EOF||bytes<128||memcmp(data,"C3BV",4)||word(data+4)!=1||word(data+8)!=bytes||word(data+16)!=6)return fail(error,cap,"Invalid battle scene descriptor header.");
    uint32_t count=word(data+12),seen=0,arenas=0;
    if(!count||count>C3_BATTLE_STAGE_MODELS||bytes!=128u+128u*count)return fail(error,cap,"Battle descriptor record bounds.");
    for(unsigned i=20;i<32;++i)if(data[i])return fail(error,cap,"Battle descriptor reserved header.");
    for(unsigned i=80;i<128;++i)if(data[i])return fail(error,cap,"Battle descriptor reserved camera.");
    float camera[12];for(unsigned i=0;i<12;++i){camera[i]=real(data+32+4*i);if(!isfinite(camera[i]))return fail(error,cap,"Nonfinite battle camera.");}
    memcpy(s->camera.eye,camera,12);memcpy(s->camera.target,camera+3,12);s->camera.roll=camera[6];s->camera.fov_y_degrees=camera[7];s->camera.near_plane=camera[8];s->camera.far_plane=camera[9];s->camera.aspect=camera[10];
    float view=0;for(unsigned i=0;i<3;++i){float d=camera[i]-camera[3+i];view+=d*d;}
    if(!isfinite(view)||view<=0)return fail(error,cap,"Degenerate battle camera direction.");
    if(camera[7]<=0||camera[7]>=180||camera[8]<=0||camera[9]<=camera[8]||camera[10]<=0||camera[11]!=0)return fail(error,cap,"Invalid battle camera frustum.");
    for(uint32_t i=0;i<count;++i){const unsigned char *r=data+128+128*i;uint32_t slot=word(r+48),shared=word(r+52);
        if(!memchr(r,0,48)||!r[0]||strchr((const char *)r,'/')||strchr((const char *)r,'\\')||strstr((const char *)r,"..")||(slot>=6&&slot!=UINT32_MAX))goto invalid;
        for(size_t j=strlen((const char *)r)+1;j<48;++j)if(r[j])goto invalid;
        if(slot<6){if(seen&(1u<<slot))goto invalid;seen|=1u<<slot;}else ++arenas;
        for(unsigned j=116;j<128;++j)if(r[j])goto invalid;
        s->slots[i]=slot;
        for(unsigned j=0;j<5;++j){s->transforms[i][j]=real(r+96+4*j);if(!isfinite(s->transforms[i][j]))goto invalid;}
        if(s->transforms[i][4]<=0)goto invalid;
        s->count=i+1;
        if(shared!=UINT32_MAX){if(shared>=i||s->models[shared].borrowed_storage)goto invalid;
            if(!c3_title_instance(&s->models[i],&s->models[shared],error,cap))goto bad;
        }else{if(snprintf(path,sizeof path,"%s/%s",root,(const char *)r)>=(int)sizeof path)goto invalid;
            if(!c3_title_load(&s->models[i],path,error,cap))goto bad;}
        for(unsigned j=0;j<9;++j){uint32_t clip=word(r+60+4*j);if(clip!=UINT32_MAX&&clip>=s->models[i].clip_count)goto invalid;s->roles[i][j]=clip;}
        s->clips[i]=word(r+56);if(s->clips[i]>=s->models[i].clip_count||s->roles[i][0]!=s->clips[i])goto invalid;
        s->draw[i]=&s->models[i];
    }
    if(seen!=63||!arenas)goto invalid;
#ifndef C3_ARENA_OVERVIEW_CAMERA
    /* Native command-phase view (NOT the original battle camera sequence, which
     * is not ported): behind and above the player's pair, looking across at the
     * opponents. The arena's authored camera is a steep overhead overview. Only
     * eye/target change; the authored lens, roll and clip planes are kept so
     * effect cameras inheriting them are unchanged. Slots 0/1 are the player's
     * Pokemon and 2/3 the opponent's. Build with -DC3_ARENA_OVERVIEW_CAMERA to
     * restore the authored overview. */
    {
        float player[3]={0,0,0},enemy[3]={0,0,0};
        for(uint32_t i=0;i<count;++i){
            float *side=s->slots[i]<2?player:s->slots[i]<4?enemy:NULL;
            if(side)for(unsigned j=0;j<3;++j)side[j]+=s->transforms[i][j]*.5f;
        }
        float axis[2]={enemy[0]-player[0],enemy[2]-player[2]};
        float span=sqrtf(axis[0]*axis[0]+axis[1]*axis[1]);
        if(isfinite(span)&&span>.5f){
            axis[0]/=span;axis[1]/=span;
            /* Back 7.5 keeps both player Pokemon whole inside the 30-degree
             * lens at the 5:3 top-screen width (lower left/right); height 3.2
             * keeps the opponent trainer visible above the player's trainer. */
            s->camera.eye[0]=player[0]-axis[0]*7.5f;s->camera.eye[1]=player[1]+3.2f;s->camera.eye[2]=player[2]-axis[1]*7.5f;
            s->camera.target[0]=player[0]+axis[0]*span*.75f;s->camera.target[1]=player[1]+.9f;s->camera.target[2]=player[2]+axis[1]*span*.75f;
        }
    }
#endif
    /* Optional, exact-source attack slice. Absence preserves the accepted
     * actor-only build. A present but invalid descriptor is not ignored. */
    if(snprintf(path,sizeof path,"%s/bite.c3w",root)>=(int)sizeof path)goto invalid;
    errno=0;FILE *optional=fopen(path,"rb");
    if(optional){
        if(fclose(optional)||s->count>=C3_BATTLE_STAGE_MODELS)goto invalid;
        if(!c3_wzx_bite_load(&s->bite_program,path,error,cap))goto bad;
        if(snprintf(path,sizeof path,"%s/bite_attack.c3t",root)>=(int)sizeof path)goto invalid;
        uint32_t i=s->count++;s->bite_model=i;s->slots[i]=UINT32_MAX-1u;
        if(!c3_title_load(&s->models[i],path,error,cap))goto bad;
        C3Title *m=&s->models[i];uint8_t digest[20];
        if(m->file_bytes>UINT32_MAX||m->clip_count!=1||m->fps!=120||m->clips[0].loop||
           m->clips[0].frame_count!=2u*s->bite_program.model_frames+1u)goto invalid;
        c3_save_codec_sha1(digest,m->file_data,(uint32_t)m->file_bytes);
        if(memcmp(digest,s->bite_program.model_sha1,20)){
            fail(error,cap,"Bite effect pack differs from its prepared descriptor.");goto bad;
        }
        for(unsigned j=0;j<9;++j)s->roles[i][j]=0;
        s->draw[i]=m;s->transforms[i][4]=1;s->bite_available=1;
        for(uint32_t j=0;j<i;++j)if(s->slots[j]==0)s->bite_owner=j;
        if(s->roles[s->bite_owner][1]!=s->bite_program.owner_clip)goto invalid;
        if(trace){fprintf(trace,"wzx_bite_admitted model=1 floor_color=1 sound_request=85 attack_binding=accepted_local_72_142_165\n");fflush(trace);}
    }else if(errno!=ENOENT){fail(error,cap,"Cannot inspect optional Bite WZX pack.");goto bad;}
    if(!damage_load(s,root,error,cap))goto bad;
    if(!reflect_load(s,root,error,cap)||!confusion_load(s,root,error,cap)||!confusion_camera_load(s,root,error,cap)||!tail_load(s,root,error,cap)||!growl_load(s,root,error,cap)||!stat_down_load(s,root,error,cap)||!tackle_load(s,root,error,cap))goto bad;
    c3_battle_presentation_init(&s->presentation,hp);
    if(!c3_battle_presentation_wait_limit(&s->presentation,20000))goto invalid;
#ifndef C3_NO_GPU_SKIN
    /* Only the animated actors (four Pokemon slots, two trainers) are worth
     * the linear memory of a GPU skin stream. */
    {uint64_t actors=0;for(uint32_t i=0;i<s->count&&i<64u;++i)if(s->slots[i]<6u)actors|=UINT64_C(1)<<i;
     c3_stage_renderer_request_gpu_skin(actors);}
#endif
    if(c3_stage_renderer_init(s->draw,s->count,error,cap)!=C3_RENDER_OK)goto bad;
    s->initialized=1;
    /* #69: leading arena records are the stage; depth resets after them. */
    {uint32_t stage=0;while(stage<s->count&&s->slots[stage]==UINT32_MAX)++stage;
     if(!c3_stage_renderer_set_depth_split(stage)){fail(error,cap,"Battle depth split rejected.");goto bad;}}
    if(s->damage_available&&c3_stage_renderer_particle_pack(&s->particle_pack,error,cap)!=C3_RENDER_OK)return 0;
    if(s->reflect_available&&c3_stage_renderer_particle_pack(&s->reflect_pack,error,cap)!=C3_RENDER_OK)return 0;
    if(s->confusion_available){
        for(unsigned p=0;p<2;++p)if(c3_stage_renderer_particle_pack(&s->confusion_pack[p],error,cap)!=C3_RENDER_OK)return 0;
        if(!c3_stage_renderer_confusion_program(&s->confusion_mask,error,cap))return 0;
    }
    if(s->growl_available&&c3_stage_renderer_particle_pack(&s->growl_pack,error,cap)!=C3_RENDER_OK)return 0;
    if(s->attack_down_available&&c3_stage_renderer_particle_pack(&s->attack_down_pack,error,cap)!=C3_RENDER_OK)return 0;
    if(s->stat_down_available&&c3_stage_renderer_particle_pack(&s->stat_down_pack,error,cap)!=C3_RENDER_OK)return 0;
    if(s->tackle_available&&c3_stage_renderer_particle_pack(&s->tackle_pack,error,cap)!=C3_RENDER_OK)return 0;
    for(uint32_t i=0;i<s->count;++i){
        const float *t=s->transforms[i];C3Title *m=&s->models[i];
        if(s->slots[i]==UINT32_MAX&&m->clip_count==1&&m->clips[0].frame_count==1&&
           t[0]==0&&t[1]==0&&t[2]==0&&t[3]==0&&t[4]==1){
            s->immutable[i]=1;
            if(!c3_stage_renderer_set_static(i,true)){fail(error,cap,"Static arena admission failed.");return 0;}
        }
    }
    if(trace){fprintf(trace,"battle_stage_loaded models=%lu actors=6 camera=source descriptor_version=1\n",(unsigned long)s->count);fflush(trace);}return 1;
invalid:fail(error,cap,"Invalid battle model/clip/transform descriptor.");
bad:release(s);return 0;
}
static void event(const C3BattlePreviewEvent *e,int finished,void *user)
{
    C3BattleStage *s=user;
    if(finished){
        if(e->kind==C3_PREVIEW_EVENT_HP&&s->tackle.active&&e->group==s->tackle_group)c3_battle_presentation_wait(&s->presentation,1);
        if(e->kind==C3_PREVIEW_EVENT_HP&&s->confusion_active&&e->group==s->confusion_group)c3_battle_presentation_wait(&s->presentation,1);
        if(e->kind==C3_PREVIEW_EVENT_HP&&s->damage.active&&e->group==s->bite_group)
            c3_battle_presentation_wait(&s->presentation,1);
        return;
    }
    /* A new explicit owner action supersedes a carried Tackle half-rate track. */
    if(e->kind==C3_PREVIEW_EVENT_MOVE)for(unsigned i=0;i<s->count;++i)if(s->slots[i]==e->actor&&s->owner_motion_end[i]){
        s->growl_motion[i]=0;s->growl_motion_units[i]=0;s->owner_motion_end[i]=0;
    }
    if(e->kind==C3_PREVIEW_EVENT_HP&&s->tackle_hit&&e->group==s->tackle_group){s->presentation.duration_ms=0;return;}
    if(e->kind==C3_PREVIEW_EVENT_CRITICAL&&s->tackle_hit&&e->group==s->tackle_group){s->presentation.duration_ms=0;return;}
    if(e->kind==C3_PREVIEW_EVENT_MOVE&&e->move==33&&s->tackle_available&&e->actor>=2&&e->actor<4){
        if(!tackle_event(s,e,s->error,sizeof s->error)||s->tackle_hit)return;
    }
    if(s->stat_down.active){snprintf(s->error,sizeof s->error,"Overlapping stat-down presentation event.");return;}
    if(e->kind==C3_PREVIEW_EVENT_STATUS&&
       ((s->stat_down_available&&e->move==39)||(s->attack_down_available&&e->move==45))&&
       e->actor>=2&&e->actor<4&&e->target<2&&
       e->stages[e->target][e->move==45?0:1]<s->presentation.stages[e->target][e->move==45?0:1]){
        stat_down_event(s,e,s->error,sizeof s->error);return;
    }
    if(e->kind==C3_PREVIEW_EVENT_HP&&s->damage_available&&s->damage_hit&&e->group==s->bite_group)return;
    if(e->kind==C3_PREVIEW_EVENT_CRITICAL&&s->damage_hit&&e->group==s->bite_group){s->presentation.duration_ms=0;return;}
    if(e->kind==C3_PREVIEW_EVENT_MOVE&&e->move==115&&e->actor==1&&s->reflect_available){
        if(!reflect_event(s,e,s->error,sizeof s->error))return;
    }
    if(e->kind==C3_PREVIEW_EVENT_HP&&s->confusion_available&&s->confusion_hit&&e->group==s->confusion_group)return;
    if(e->kind==C3_PREVIEW_EVENT_CRITICAL&&s->confusion_hit&&e->group==s->confusion_group){s->presentation.duration_ms=0;return;}
    if(e->kind==C3_PREVIEW_EVENT_MOVE&&e->move==93&&e->actor==1&&s->confusion_available){
        if(!confusion_event(s,e,s->error,sizeof s->error))return;
    }
    if(e->kind==C3_PREVIEW_EVENT_MOVE&&e->move==39&&e->actor>=2&&e->actor<4&&s->tail_available){
        if(!tail_event(s,e,s->error,sizeof s->error))return;
    }
    if(e->kind==C3_PREVIEW_EVENT_MOVE&&e->move==45&&e->actor>=2&&e->actor<4&&s->growl_available){
        if(!growl_event(s,e,s->error,sizeof s->error))return;
    }
    unsigned role=0,slot=e->actor;
    switch(e->kind){case C3_PREVIEW_EVENT_SEND_OUT:role=5;break;
    case C3_PREVIEW_EVENT_MOVE:
        /* Qualified source move WZX roots select these PKX animation entries.
         * This samples actor motion only: the original WZX effects remain unsupported. */
        switch(e->move){
        case 44:case 216:case 33:case 165:role=1;break; /* PKX entry2: Bite, Tackle. */
        case 290:case 289:case 93:case 270:case 45:role=2;break; /* PKX entry1. */
        case 115:case 269:case 39:role=0;break; /* Source explicitly keeps idle entry0. */
        default:role=6;break; /* Unqualified move binding fails explicitly. */
        }break;
    case C3_PREVIEW_EVENT_HP:role=3;slot=e->target;break;
    case C3_PREVIEW_EVENT_FAINT:role=4;slot=e->target;break;
    case C3_PREVIEW_EVENT_OUTCOME:
        if(e->outcome==C3_PREVIEW_DRAW)return;
        role=e->outcome==C3_PREVIEW_PLAYER_WON?7:8;slot=4;break;
    default:return;}
    if(e->kind==C3_PREVIEW_EVENT_MOVE&&e->move==44&&e->actor==0&&s->bite_available){
        if(!c3_wzx_bite_begin(&s->bite,&s->bite_program)){
            snprintf(s->error,sizeof s->error,"Bite WZX initialization failed.");return;
        }
        s->bite_sequence=e->sequence;s->bite_group=e->group;s->damage_hit=0;s->damage_pending=0;
        if(s->damage_available){
            /* Select actual committed HP target, including combat retargets.
             * Misses have no HP event and never start the damage resource. */
            for(uint32_t j=s->presentation.cursor+1;j<s->presentation.count&&s->presentation.events[j].group==e->group;++j){
                const C3BattlePreviewEvent *next=&s->presentation.events[j];
                if(next->kind==C3_PREVIEW_EVENT_HP&&next->actor==e->actor&&next->target>=2&&next->target<4){
                    for(uint32_t k=0;k<s->count;++k)if(s->slots[k]==next->target){s->damage_owner=k;s->damage_hit=1;s->damage_pending=1;}
                    break;
                }
            }
        }
        if(!camera_begin(s,C3_BATTLE_CAMERA_ATTACK,e->actor,s->damage_hit?s->slots[s->damage_owner]:e->target,s->error,sizeof s->error))return;
        const float *owner=s->transforms[s->bite_owner],*a=s->bite_program.anchor;
        float *t=s->transforms[s->bite_model],co=cosf(owner[3]),si=sinf(owner[3]);
        t[0]=owner[0]+owner[4]*(co*a[0]+si*a[2]);t[1]=owner[1]+owner[4]*a[1];
        t[2]=owner[2]+owner[4]*(-si*a[0]+co*a[2]);t[3]=owner[3];t[4]=owner[4];
        c3_battle_presentation_wait(&s->presentation,1);s->presentation.duration_ms=0;
        if(s->trace){fprintf(s->trace,"wzx_bite_start event=%lu start_tick=%lu stop_tick=%lu source_part=59 audio=%s\n",(unsigned long)e->sequence,(unsigned long)s->bite_program.model_start,(unsigned long)(s->bite_program.control_start+s->bite_program.control_delay),s->sound_cue?"prepared":"unavailable");fflush(s->trace);}
    }
    for(uint32_t i=0;i<s->count;++i)if(s->slots[i]==slot||(e->kind==C3_PREVIEW_EVENT_OUTCOME&&s->slots[i]==5)||(e->kind==C3_PREVIEW_EVENT_SEND_OUT&&s->slots[i]<4&&(e->target_mask&(1u<<s->slots[i])))){
        unsigned actor_role=e->kind==C3_PREVIEW_EVENT_OUTCOME&&s->slots[i]==5?(role==7?8:7):role;
        if(s->roles[i][actor_role]==UINT32_MAX){snprintf(s->error,sizeof s->error,"Unsupported source clip: actor %u role %u.",(unsigned)s->slots[i],actor_role);return;}
        if(!(e->kind==C3_PREVIEW_EVENT_MOVE&&e->move==45&&s->growl_available)){s->growl_motion[i]=0;s->growl_motion_units[i]=0;s->owner_motion_end[i]=0;}
        if(s->slots[i]<2){s->stat_down_motion[s->slots[i]]=0;s->stat_down_motion_units[s->slots[i]]=0;}
        s->clips[i]=s->roles[i][actor_role];s->clocks[i]=0;s->fresh[i]=1;
        if(e->kind==C3_PREVIEW_EVENT_SEND_OUT){
            if(s->slots[i]>=4){snprintf(s->error,sizeof s->error,"Send-out target is not a Pokemon slot.");return;}
            s->presentation.visible[s->slots[i]]=1;
            if(s->trace){fprintf(s->trace,"battle_source_sendout actor=%lu pose=source_idle appearance_effect=unsupported cameras=unsupported audio=unsupported\n",(unsigned long)s->slots[i]);fflush(s->trace);}
        }
        C3Title *m=&s->models[i];
        if(actor_role==0||(actor_role==5&&s->clips[i]==s->roles[i][0]))continue;
        if(m->clips[s->clips[i]].loop){snprintf(s->error,sizeof s->error,"Action role %u is looping; source completion unavailable.",actor_role);return;}
        c3_battle_presentation_wait(&s->presentation,1);
        if(e->kind==C3_PREVIEW_EVENT_MOVE||e->kind==C3_PREVIEW_EVENT_FAINT||e->kind==C3_PREVIEW_EVENT_OUTCOME)
            s->presentation.duration_ms=0; /* Authored clip completion owns action timing. */
    }
}
int c3_battle_stage_submit(C3BattleStage *s,const C3BattlePreviewEvent *e,uint32_t count)
{
    if(!c3_battle_presentation_submit(&s->presentation,e,count))return 0;
    for(uint32_t i=0;i<count;++i)if(e[i].kind==C3_PREVIEW_EVENT_INTRO){memset(s->presentation.visible,0,sizeof s->presentation.visible);break;}
    return 1;
}
int c3_battle_stage_step(C3BattleStage *s,uint32_t ms,char *error,size_t cap)
{
    if(!s||!s->initialized)return fail(error,cap,"Battle stage is not initialized.");
    /* Retain every elapsed millisecond while bounding catch-up work. Geometry is
     * sampled only after the event/clock timeline reaches its final state. */
    if(ms>4000)return fail(error,cap,"Battle timeline overload: step exceeds 4000 ms.");
    if(s->confusion_camera.active)c3_battle_camera_pause(&s->confusion_camera,s->presentation.paused);
    if(s->tail_camera.active)c3_battle_camera_pause(&s->tail_camera,s->presentation.paused);
    if(s->growl_camera.active)c3_battle_camera_pause(&s->growl_camera,s->presentation.paused);
    if(s->attack_down_camera.active)c3_battle_camera_pause(&s->attack_down_camera,s->presentation.paused);
    if(s->stat_down_camera.active)c3_battle_camera_pause(&s->stat_down_camera,s->presentation.paused);
    if(s->tackle_camera.active)c3_battle_camera_pause(&s->tackle_camera,s->presentation.paused);
    uint32_t remaining=ms;
    int endpoint=1;
    do {
        if(s->presentation.paused)break;
        /* Settle queued starts at this endpoint before advancing any clock.
         * Each zero-duration completion advances the bounded event cursor;
         * waits and positive-duration events leave it unchanged. */
        for(unsigned settle=0;settle<C3_PREVIEW_EVENT_LIMIT;++settle){
            uint32_t cursor=s->presentation.cursor;
            if(!c3_battle_presentation_step(&s->presentation,0,event,s))return fail(error,cap,"Battle presentation event timeline failed.");
            if(s->error[0])return fail(error,cap,s->error);
            for(uint32_t i=0;i<s->count;++i)s->fresh[i]=0;
            if(s->presentation.cursor==cursor)break;
        }
        uint32_t tick=endpoint?0:1;
        if(s->bite.active){
            uint32_t before=s->bite.model_starts,sound=s->bite.sound_requests;
            if(!c3_wzx_bite_step(&s->bite,tick))return fail(error,cap,"Bite WZX clock failed.");
            if(sound!=s->bite.sound_requests&&s->sound_cue&&!stage_sound(s,0x85,error,cap))return 0;
            if(s->trace&&s->bite.model_starts!=before){fprintf(s->trace,"wzx_bite_model_start tick=%lu sound85=%s\n",(unsigned long)s->bite_program.model_start,s->sound_cue?"requested":"unavailable");fflush(s->trace);}
            if(!s->bite.active){
                s->clips[s->bite_owner]=s->roles[s->bite_owner][0];s->clocks[s->bite_owner]=0;s->fresh[s->bite_owner]=1;
                if(s->trace){fprintf(s->trace,"wzx_bite_stop tick=%lu model_hidden=1 floor_restored=1\n",(unsigned long)(s->bite_program.control_start+s->bite_program.control_delay));fflush(s->trace);}
                if(s->damage_pending&&!damage_begin(s,error,cap))return 0;
                else if(!s->damage.active&&s->source_camera.active){c3_battle_camera_cancel(&s->source_camera);s->camera=s->source_camera.camera;}
            }
        }
        else if(!damage_step(s,tick,error,cap))return 0;
        if(!reflect_step(s,tick,error,cap)||!confusion_step(s,tick,error,cap)||!tail_step(s,tick,error,cap)||!growl_step(s,tick,error,cap)||!stat_down_step(s,tick,error,cap)||!tackle_step(s,tick,error,cap))return 0;
        if(s->source_camera.active){C3BattleCameraActor actors[4];camera_actors(s,actors);
            if(!c3_battle_camera_step(&s->source_camera,tick,actors,error,cap))return 0;
            s->camera=s->source_camera.camera;
        }
        /* Completion observes the clocks at this tick, before advancing events. */
        for(uint32_t i=0;i<s->count;++i){
            if(s->immutable[i]&&s->sampled[i])continue;
            if((s->growl_motion[i]==1&&s->clips[i]!=s->roles[i][2])||
               (s->growl_motion[i]==2&&s->clips[i]!=s->roles[i][0])||
               (s->growl_motion[i]==3&&s->clips[i]!=s->roles[i][1])||
               (s->growl_motion[i]==4&&s->clips[i]!=s->roles[i][3])){
                s->growl_motion[i]=0;s->growl_motion_units[i]=0;s->owner_motion_end[i]=0;
            }
            if(s->slots[i]<2&&s->stat_down_motion[s->slots[i]]&&s->clips[i]!=s->roles[i][0]){
                s->stat_down_motion[s->slots[i]]=0;s->stat_down_motion_units[s->slots[i]]=0;
            }
            if(s->confusion_active&&i==(s->confusion_phase?s->confusion_target:s->confusion_owner))s->clocks[i]=confusion_owner_seconds(s);
            else if(s->slots[i]<2&&s->stat_down_motion[s->slots[i]]){
                unsigned slot=s->slots[i];
                if(s->stat_down.active&&!s->stat_down.teardown_requested&&i==s->stat_down_owner)s->stat_down_motion_units[slot]=s->stat_down.units;
                else if(!s->fresh[i])s->stat_down_motion_units[slot]+=(uint64_t)tick*60;
                uint64_t period=(uint64_t)s->stat_down_motion_period[slot]*1000;
                s->clocks[i]=(float)((double)(s->stat_down_motion_units[slot]%period)/60000.*s->stat_down_motion_rate[slot]);
            }
            else if(s->growl_available&&i==s->growl_model)s->clocks[i]=s->growl.model_seconds;
            else if(s->growl_motion[i]){
                if(s->tackle.active&&((s->tackle.phase==1&&i==s->tackle_owner&&s->growl_motion[i]==3)||(s->tackle.phase==2&&i==s->tackle_target&&s->growl_motion[i]==4)))s->growl_motion_units[i]=s->tackle.units;
                else if(s->growl.active&&!s->growl.stop_requested&&i==s->growl_owner)s->growl_motion_units[i]=s->growl.units;
                else if(!s->fresh[i])s->growl_motion_units[i]+=(uint64_t)tick*60;
                /* The historical Growl carrier also owns admitted Tackle cast/hit
                 * callbacks; all use source .5 rate and retain the idle remainder. */
                uint64_t end=s->growl_motion[i]==1?366000:(uint64_t)s->owner_motion_end[i]*1000;
                if(s->growl_motion[i]!=2&&end&&s->growl_motion_units[i]>=end){
                    s->growl_motion[i]=2;s->growl_motion_units[i]-=end;s->clips[i]=s->roles[i][0];
                }
                s->clocks[i]=(float)((double)s->growl_motion_units[i]/60000.*.5);
            }
            else if(s->tail_available&&i==s->tail_model)s->clocks[i]=s->tail.effect_seconds;
            else if(s->tail.active&&i==s->tail_owner)s->clocks[i]=s->tail.owner_seconds;
            else if(s->reflect_available&&i==s->reflect_model)s->clocks[i]=s->reflect.model_seconds;
            else if(s->reflect.active&&i==s->reflect_owner)s->clocks[i]=s->reflect.owner_seconds;
            else if(s->bite_available&&i==s->bite_model)s->clocks[i]=s->bite.model_seconds;
            else if(s->damage_available&&i==s->damage_model)s->clocks[i]=s->damage.model_seconds;
            else if(s->damage.active&&i==s->damage_owner)s->clocks[i]=s->damage.owner_seconds;
            else if(s->bite.active&&i==s->bite_owner)s->clocks[i]=s->bite.owner_seconds;
            else if(!s->fresh[i])s->clocks[i]+=(float)tick/1000.0f;
        }
        if(s->presentation.waiting){
            int source_move=s->damage_hit&&s->presentation.cursor<s->presentation.count&&
                s->presentation.events[s->presentation.cursor].kind==C3_PREVIEW_EVENT_MOVE&&
                s->presentation.events[s->presentation.cursor].group==s->bite_group;
            int active=source_move?(s->bite.active||s->damage_pending||!s->damage.hp_gates):(s->bite.active||s->damage.active);
            active|=s->reflect.active||s->tail.active||s->growl.active||s->stat_down.active;
            if(s->tackle_hit&&s->presentation.cursor<s->presentation.count&&s->presentation.events[s->presentation.cursor].kind==C3_PREVIEW_EVENT_MOVE&&s->presentation.events[s->presentation.cursor].group==s->tackle_group)active|=s->tackle.active&&(s->tackle.phase!=2||!s->tackle.hp_gates);
            else active|=s->tackle.active;
            if(s->confusion_hit&&s->presentation.cursor<s->presentation.count&&s->presentation.events[s->presentation.cursor].kind==C3_PREVIEW_EVENT_MOVE&&s->presentation.events[s->presentation.cursor].group==s->confusion_group)active|=s->confusion_pending||!s->confusion_hp_gate;
            else active|=s->confusion_active;
            for(uint32_t i=0;i<s->count;++i){C3Title *m=&s->models[i];
                if(s->confusion_active&&(i==s->confusion_owner||i==s->confusion_target))continue;
                if(s->growl_motion[i]||(s->slots[i]<2&&s->stat_down_motion[s->slots[i]]))continue;
                if(s->growl_available&&i==s->growl_model)continue;
                if(s->tail_available&&i==s->tail_model)continue;
                if(s->reflect_available&&i==s->reflect_model)continue;
                if(s->bite_available&&i==s->bite_model)continue;
                /* A committed hit marker survives the effect; only an active damage
                 * sequence owns this actor clock. Later FAINT must await its clip. */
                if(s->damage_available&&(i==s->damage_model||(s->damage.active&&i==s->damage_owner)))continue;
                if(s->clips[i]!=s->roles[i][0]&&s->clocks[i]*m->fps<(float)m->clips[s->clips[i]].frame_count)active=1;
            }
            if(!active)c3_battle_presentation_wait(&s->presentation,0);
        }
        if(!c3_battle_presentation_step(&s->presentation,tick,event,s))return fail(error,cap,"Battle presentation event timeline failed.");
        if(s->error[0])return fail(error,cap,s->error);
        for(uint32_t i=0;i<s->count;++i){
            C3Title *m=&s->models[i];
            s->fresh[i]=0;
            if(s->growl_motion[i]||(s->slots[i]<2&&s->stat_down_motion[s->slots[i]])||(s->damage.active&&i==s->damage_owner)||(s->confusion_active&&(i==s->confusion_owner||i==s->confusion_target)))continue;
            C3TitleClip *clip=&m->clips[s->clips[i]];
            if(!clip->loop&&s->clocks[i]*m->fps>=(float)clip->frame_count&&s->clips[i]!=s->roles[i][4]){s->clips[i]=s->roles[i][0];s->clocks[i]=0;}
        }
        if(endpoint){
            if(!remaining)break;
            endpoint=0;
        }else{
            --remaining;endpoint=1;
        } /* Every source endpoint settles, including newly started resources. */
    } while(1);
    for(uint32_t i=0;i<s->count;++i){C3Title *m=&s->models[i];
        if(s->slots[i]==UINT32_MAX&&!c3_stage_renderer_set_modulation(i,s->confusion_floor_enabled?s->confusion_floor_rgb:s->growl.floor_enabled?s->growl.floor_rgb:s->reflect.floor_enabled?s->reflect.floor_rgb:s->damage.floor_enabled?s->damage.floor_rgb:s->bite.floor_enabled?s->bite.floor_rgb:NULL))
            return fail(error,cap,"Battle floor modulation failed.");
        if(s->immutable[i]&&s->sampled[i])continue;
        int effect=s->bite_available&&i==s->bite_model;
        int damage_effect=s->damage_available&&i==s->damage_model;
        float *t=s->transforms[i];
        int visible=(s->growl_available&&i==s->growl_model)?s->growl.model_visible:(s->tail_available&&i==s->tail_model)?s->tail.effect_visible:(s->reflect_available&&i==s->reflect_model)?s->reflect.model_visible:effect?s->bite.model_visible:damage_effect?s->damage.model_visible:(s->slots[i]>=4||s->presentation.visible[s->slots[i]]);
        int identity=t[0]==0&&t[1]==0&&t[2]==0&&t[3]==0&&t[4]==1;
        /* The stage never rewrites sampled vertices. Scale, yaw and translation
         * are folded into the bone matrices (specular origins stay unplaced, as
         * before), unchanged batches keep their vertices and a hidden actor is
         * not skinned at all. */
        m->retained=1;m->hidden=(uint8_t)!visible;
#ifndef C3_NO_GPU_SKIN
        /* Supported batches are skinned and lit by the GPU from pose.skin. */
        m->gpu_batches=c3_stage_renderer_gpu_skin_mask(i);
#endif
        if(identity)m->placement.enabled=0;
        else{
            for(unsigned axis=0;axis<5;++axis)if(!isfinite(t[axis]))return fail(error,cap,"Battle actor transform overflow.");
            c3_title_place_yaw(m,t,cosf(t[3]),sinf(t[3]),t[4],0);
        }
        if(!c3_title_animate(m,s->clips[i],s->clocks[i]))return fail(error,cap,"Battle clip sampling failed.");
        s->sampled[i]=1;
        if(!visible)for(uint32_t j=0;j<m->batch_count;++j)m->pose.materials[j].visible=0;
    }
    if(!c3_stage_renderer_confusion(s->confusion_type12.active?&s->confusion_type12:NULL))return fail(error,cap,"Confusion capture state binding failed.");
    if(s->particles.bank.profile==C3_PARTICLE_PROFILE_TACKLE_V1){
        if(!c3_stage_renderer_particles_source_order(&s->particles))return fail(error,cap,"Tackle source-order particle binding failed.");
        return 1;
    }
    if(s->particles.bank.profile==C3_PARTICLE_PROFILE_GROWL_V1){
        if(!c3_stage_renderer_particles_app_srt(&s->particles))return fail(error,cap,"Growl AppSRT binding failed.");
        return 1;
    }
    if(s->particles.bank.profile==C3_PARTICLE_PROFILE_GREEN_DOWN_V1||s->particles.bank.profile==C3_PARTICLE_PROFILE_RED_DOWN_V1){
        static const float world[12]={.1f,0,0,0,0,.1f,0,0,0,0,.1f,0};
        if(!c3_stage_renderer_particles(&s->particles,world))return fail(error,cap,"Stat-down world particle binding failed.");
        return 1;
    }
    if(s->confusion_active)return confusion_bind_particles(s,error,cap);
    return s->reflect.active?reflect_bind_particles(s,error,cap):damage_bind_particles(s,error,cap);
}
int c3_battle_stage_draw(C3BattleStage *s,C3TitleRenderStats *stats,char *error,size_t cap){return c3_stage_renderer_draw(s->draw,s->count,&s->camera,1,stats,error,cap);}
int c3_battle_stage_close(C3BattleStage *s){tackle_cancel(s);stat_down_cancel(s);growl_cancel(s);tail_cancel(s);confusion_cancel(s);c3_wzx_bite_cancel(&s->bite);c3_wzx_damage_cancel(&s->damage);c3_wzx_reflect_cancel(&s->reflect);c3_particle_cancel(&s->particles);if(s->initialized&&!c3_stage_renderer_try_shutdown())return 0;s->initialized=0;release(s);return 1;}
