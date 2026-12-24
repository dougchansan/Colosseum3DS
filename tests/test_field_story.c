#define _POSIX_C_SOURCE 200809L
#include "colosseum3ds/field_story.h"
#include "colosseum3ds/save.h"
#include "route_battles.h"
#include "save_codec.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Optional PRIVATE-DATA integration test. This executes the actual native
 * adapter, but it does not render screens/audio, play the opening video, or
 * claim to play a battle. The hero is positioned by this test for interaction.
 * No completed-game save is read; every run creates a fresh WES game. */
static unsigned checks;
static char error[C3_STORY_ERROR];
static FILE *trace;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s (%s)\n",__FILE__,__LINE__,#x,error); exit(1); } } while (0)
typedef struct Scene {
    C3FieldStory story;
    C3FieldMap map;
    C3Area area;
    C3FieldPlayer hero;
    C3Title wes, actors[C3_AREA_MAX_ACTORS];
    C3Title *models[C3_AREA_MAX_ACTORS];
    C3AreaCamera camera;
} Scene;
static void path(char out[1024],const char *root,const char *name)
{ CHECK(snprintf(out,1024,"%s/%s",root,name)>0&&strlen(out)<1023); }
static uint32_t flag(C3GameState *game,uint32_t id)
{ uint32_t value=0;CHECK(c3_game_state_get_flag(game,id,&value));return value; }
static int logged(const char *text)
{
    fpos_t position;char line[1024];int found=0;
    CHECK(fflush(trace)==0&&fgetpos(trace,&position)==0);rewind(trace);
    while(fgets(line,sizeof line,trace))if(strstr(line,text)){found=1;break;}
    CHECK(!ferror(trace)&&fsetpos(trace,&position)==0);return found;
}
static void close_scene(Scene *s)
{
    c3_field_story_close(&s->story);c3_field_close(&s->map);c3_area_close(&s->area);
    c3_title_close(&s->wes);c3_area_camera_close(&s->camera);
    for(unsigned i=0;i<C3_AREA_MAX_ACTORS;++i)c3_title_close(s->actors+i);
    memset(s,0,sizeof(*s));
}
static void load_scene(Scene *s,C3GameState *game,const char *root,uint32_t floor,uint32_t previous,uint8_t spawn)
{
    char file[1024];const char *name=floor==1?"outskirt":"shop";
    CHECK(c3_game_state_set_floor(game,floor,previous,spawn));
    char base[64];snprintf(base,sizeof base,"%s.c3f",name);path(file,root,base);
    CHECK(c3_field_load(&s->map,file,error,sizeof error));
    snprintf(base,sizeof base,"%s.c3a",name);path(file,root,base);
    CHECK(c3_area_load(&s->area,file,error,sizeof error));
    snprintf(base,sizeof base,"%s_wes.c3t",name);path(file,root,base);
    CHECK(c3_title_load(&s->wes,file,error,sizeof error));
    for(uint32_t i=0;i<s->area.actor_count;++i){
        if(!s->area.actors[i].file[0])continue;
        path(file,root,s->area.actors[i].file);
        CHECK(c3_title_load(s->actors+i,file,error,sizeof error));s->models[i]=s->actors+i;
    }
    if(floor==2){path(file,root,"shop_camera.c3c");CHECK(c3_area_camera_load(&s->camera,file,error,sizeof error));}
    CHECK(c3_field_spawn(&s->map,spawn,&s->hero));
    path(file,root,floor==1?"outskirt.c3s":"outskirt_shop.c3s");
    CHECK(c3_field_story_load(&s->story,file,game,&s->map,&s->area,&s->hero,&s->wes,s->models,&s->camera,trace,error));
    path(file,root,"willie.c3b");CHECK(c3_field_story_bind_battle(&s->story,file,error));
    CHECK(c3_field_story_prepare(&s->story,error));
    unsigned frame;
    for(frame=0;frame<3600&&!c3_field_story_view(&s->story)->prepared;++frame)
        CHECK(c3_field_story_tick(&s->story,1.0f/60.0f,0,error));
    CHECK(c3_field_story_view(&s->story)->prepared);
    fprintf(trace,"integration_prepared floor=%u frames=%u\n",floor,frame);
    CHECK(c3_field_story_enter(&s->story,error));
}
static void tick(Scene *s,unsigned frame)
{
    const C3FieldStoryView *v=c3_field_story_view(&s->story);
    /* A is supplied only to an existing original window/choice. */
    uint16_t pressed=v->dialogue&&frame%15==0?0x100:0;
    CHECK(c3_field_story_tick(&s->story,1.0f/60.0f,pressed,error));
    CHECK(c3_field_story_sample(&s->story,error));
}
static void until_control(Scene *s,uint32_t expected_message)
{
    unsigned frame;int seen=0;
    for(frame=0;frame<12000;++frame){
        const C3FieldStoryView *v=c3_field_story_view(&s->story);
        if(v->message_id==expected_message)seen=1;
        CHECK(!v->blocked[0]);
        if(v->control)break;
        tick(s,frame);
    }
    CHECK(frame<12000);if(expected_message)CHECK(seen);
    fprintf(trace,"integration_control floor=%u frames=%u expected_message=%05x seen=%d\n",s->area.floor,frame,expected_message,seen);
}
static void door(Scene *s,uint32_t source,uint32_t floor,uint32_t spawn)
{
    const C3AreaLink *link=c3_area_link(&s->area,1,source);
    CHECK(link&&link->script==0x05960004&&link->args[0]==floor&&link->args[1]==spawn);
    fprintf(trace,"integration_dispatch_source_door floor=%u source=%u target=%u spawn=%u geometry_not_walked=1\n",s->area.floor,source,floor,spawn);
    CHECK(c3_field_story_transition(&s->story,source,error));
    unsigned frame;
    for(frame=0;frame<3600&&!c3_field_story_view(&s->story)->next_floor;++frame)tick(s,frame);
    CHECK(frame<3600&&c3_field_story_view(&s->story)->next_floor==floor&&c3_field_story_view(&s->story)->next_spawn==spawn);
}
/* Hold the circle pad from the shop's entrance mat as the field scene does
 * (move, people push, doorway test) for every direction and frame time.
 * The original player walls (CCD object 0 +0x28) bound the aisle to
 * x -7.7..4.7, z -0.76..2.97; the only opening is the doorway, whose
 * transition surface must fire before Wes passes z 2.97. The hero is
 * restored afterwards, so the story fixture continues unchanged. */
static void shop_walls_hold(Scene *s)
{
    const C3FieldPlayer saved=s->hero;const float dts[]={1.0f/60.0f,1.0f/30.0f,0.1f,0.25f};unsigned doors=0;
    for(unsigned d=0;d<4;++d)for(unsigned angle=0;angle<360;angle+=15){
        s->hero=saved;s->hero.collision_count=0;
        float a=(float)angle*0.017453293f;int sx=(int)lroundf(127.0f*cosf(a)),sy=(int)lroundf(127.0f*sinf(a));
        for(unsigned f=0;f<(unsigned)(3.0f/dts[d]);++f){
            float before[3];memcpy(before,s->hero.position,sizeof before);
            CHECK(c3_field_move(&s->map,&s->hero,sx,sy,0,s->map.camera_yaw,dts[d]));
            c3_field_story_collide(&s->story,before);
            float from[3]={before[0],before[1]+8.5f*s->map.scale,before[2]};
            float to[3]={s->hero.position[0],s->hero.position[1]+8.5f*s->map.scale,s->hero.position[2]};
            const C3FieldTriangle *door=c3_area_transition_active(&s->area,&s->map,from,to,s->map.radius);
            if(door){CHECK(door->source_id==2&&c3_area_link(&s->area,1,2));++doors;break;}
            const float *p=s->hero.position;
            if(!(p[0]>-7.7f&&p[0]<4.7f&&p[2]>-0.76f&&p[2]<2.97f))
                fprintf(stderr,"shop escape angle=%u dt=%.3f at %.3f %.3f\n",angle,(double)dts[d],(double)p[0],(double)p[2]);
            CHECK(p[0]>-7.7f&&p[0]<4.7f&&p[2]>-0.76f&&p[2]<2.97f);
        }
    }
    CHECK(doors>0);s->hero=saved;
    fprintf(trace,"integration_shop_walls_hold directions=24 frame_times=4 doorway_fired=%u\n",doors);
}
static uint16_t counting_random(void *context){unsigned *draws=context;return (uint16_t)(0x1234u+(*draws)++);}
typedef struct {unsigned calls;uint32_t item;int32_t count;int result;} ItemProbe;
static int probe_item(void *context,uint32_t item,int32_t count)
{
    ItemProbe *probe=context;++probe->calls;probe->item=item;probe->count=count;
    return probe->result;
}
static int accept_world_map(uint32_t floor){return floor==1||floor==2||floor==0x38e;}
/* After a played general-engine battle: the same Pokemon, with the
 * writeback's experience and the prize money (c3_battle_story_apply). */
static void battle_writeback(C3GameState *game,const C3GameSummary *original)
{
    C3GameSummary now;CHECK(c3_game_state_summary(game,&now));
    CHECK(now.party_count==original->party_count);
    unsigned long before=0,after=0;
    for(unsigned i=0;i<now.party_count;++i){
        CHECK(now.party[i].species==original->party[i].species&&now.party[i].personality==original->party[i].personality);
        CHECK(now.party[i].level>=original->party[i].level&&now.party[i].experience>=original->party[i].experience);
        CHECK(now.party[i].hp<=now.party[i].max_hp);
        before+=original->party[i].experience;after+=now.party[i].experience;
    }
    CHECK(after>before&&now.money>original->money);
    fprintf(trace,"integration_battle_writeback exp_gained=%lu money=%lu prize=%lu\n",after-before,
            (unsigned long)now.money,(unsigned long)(now.money-original->money));
}
static void unchanged_party(C3GameState *game,const C3GameSummary *original)
{
    C3GameSummary now;CHECK(c3_game_state_summary(game,&now));
    CHECK(now.party_count==original->party_count);
    for(unsigned i=0;i<now.party_count;++i){
        CHECK(now.party[i].species==original->party[i].species);
        CHECK(now.party[i].level==original->party[i].level);
        CHECK(now.party[i].hp==original->party[i].hp&&now.party[i].max_hp==original->party[i].max_hp);
        CHECK(now.party[i].personality==original->party[i].personality);
    }
}
/* Return ownership of the reloaded state so the caller can reconstruct the
 * scene from the saved checkpoint instead of continuing its live VM. */
static C3GameState save_new_game(C3GameState *game,const char *prepared)
{
    char directory[]="/tmp/c3-field-story-save-XXXXXX",file[1024];C3GameState restored={0};C3GameSummary summary,before;
    CHECK(c3_game_state_summary(game,&before));
    CHECK(mkdtemp(directory)!=NULL);path(file,directory,"fresh.gci");
    CHECK(c3_game_state_save(game,file,error));CHECK(c3_game_state_load(&restored,file,prepared,error));
    CHECK(c3_game_state_summary(&restored,&summary)&&summary.floor==2&&!strcmp(summary.name,"WES"));
    CHECK(summary.previous_floor==before.previous_floor&&summary.spawn==before.spawn&&summary.saved_count==before.saved_count+1);
    CHECK(summary.party_count==2&&summary.party[0].level==26&&summary.party[1].level==25);
    CHECK(flag(&restored,0x3db)==1&&flag(&restored,0x3dc)==1&&flag(&restored,0x3dd)==0&&flag(&restored,0x3de)==0);
    CHECK(unlink(file)==0);CHECK(rmdir(directory)==0);
    fprintf(trace,"integration_save fresh_new_game_roundtrip=verified floor=2 battle_started=0 battle_completed=0\n");
    return restored;
}
/* Small synthetic programs exercise the production adapter without private
 * assets. These are structural regression fixtures, never installed game data. */
typedef struct Program {uint8_t data[1024];unsigned size;} Program;
static void be16(uint8_t *p,uint32_t v){p[0]=(uint8_t)(v>>8);p[1]=(uint8_t)v;}
static void be32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(v>>(24-8*i));}
static void le32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(v>>(8*i));}
static uint32_t bits(float f){uint32_t v;memcpy(&v,&f,4);return v;}
static void rotate_reference(float v[3],const float e[3])
{
    /* Independent axis-by-axis oracle for the source XYZ convention. */
    float y=v[1],z=v[2];v[1]=cosf(e[0])*y-sinf(e[0])*z;v[2]=sinf(e[0])*y+cosf(e[0])*z;
    float x=v[0];z=v[2];v[0]=cosf(e[1])*x+sinf(e[1])*z;v[2]=-sinf(e[1])*x+cosf(e[1])*z;
    x=v[0];y=v[1];v[0]=cosf(e[2])*x-sinf(e[2])*y;v[1]=sinf(e[2])*x+cosf(e[2])*y;
}
static void raw(Program *p,uint8_t byte){CHECK(p->size<sizeof p->data);p->data[p->size++]=byte;}
static void push(Program *p,uint32_t value)
{raw(p,8);raw(p,2);for(unsigned i=0;i<4;++i)raw(p,(uint8_t)(value>>(24-8*i)));}
static void drop(Program *p){raw(p,3);raw(p,0x82);raw(p,0);raw(p,1);}
static void call_end(Program *p,unsigned argc,int discard)
{raw(p,0x25);raw(p,0);raw(p,1);raw(p,0);raw(p,(uint8_t)(argc+1));if(discard)drop(p);}
static void native(Program *p,uint32_t id,unsigned argc,const uint32_t *args,int discard)
{push(p,0);push(p,id);for(unsigned i=0;i<argc;++i)push(p,args[i]);call_end(p,argc,discard);}
/* Bank offset of program `index` (see bank()) and absolute jumps into it. */
static unsigned program_base(const Program programs[8],unsigned index)
{unsigned base=56;for(unsigned i=0;i<index;++i)base+=programs[i].size+1;return base;}
static unsigned jump(Program *p,uint8_t op,uint32_t target){raw(p,op);unsigned at=p->size;for(unsigned i=0;i<4;++i)raw(p,(uint8_t)(target>>(24-8*i)));return at;}
static void wait_frames(Program *p,uint32_t frames){push(p,frames);raw(p,0x24);raw(p,0);raw(p,0);raw(p,0);raw(p,1);}
static unsigned bank(uint8_t *out,unsigned id,const Program programs[8])
{
    unsigned size=56;memset(out,0,56);be16(out,id);be16(out+4,8);be32(out+16,56);
    for(unsigned i=0;i<8;++i){be32(out+24+4*i,size);memcpy(out+size,programs[i].data,programs[i].size);size+=programs[i].size;out[size++]=5;}
    return size;
}
/* Message ids of group 0 the next write_programs adds (one glyph each). */
static const uint32_t *synthetic_messages;static unsigned synthetic_message_count;
static void write_programs(const char *file,const Program programs[8],uint32_t floor)
{
    uint8_t bytes[16384]={0},common[256]={0},group[512]={0};
    unsigned groups=synthetic_message_count?1u:0u,dir=96+16*groups,g=0;
    unsigned a=bank(bytes+dir,0x100,programs),b=64;
    if(groups){
        g=16+8*synthetic_message_count;be16(group+4,synthetic_message_count);
        for(unsigned i=0;i<synthetic_message_count;++i){
            be32(group+16+8*i,synthetic_messages[i]);be32(group+20+8*i,g);be16(group+g,'A'+i);g+=4;}
    }
    be16(common,0x596);be16(common+4,10);be32(common+16,64);
    /* Source common8 entry fade and common9 departure fade. */
    for(unsigned i=0;i<10;++i){
        be32(common+24+4*i,b);Program fade={0};
        if(i==8||i==9){uint32_t args[2]={i==8?2u:3u,bits(i==8?.5f:.1f)};
            native(&fade,0x1c,2,args,1);
            if(i==9){args[0]=1;native(&fade,0x1d,1,args,1);}
            memcpy(common+b,fade.data,fade.size);b+=fade.size;}
        common[b++]=5;
    }
    CHECK(dir+a+b+g<=sizeof bytes);memcpy(bytes+dir+a,common,b);memcpy(bytes+dir+a+b,group,g);
    memcpy(bytes,"C3S1",4);le32(bytes+4,1);le32(bytes+8,dir+a+b+g);le32(bytes+12,floor);
    le32(bytes+16,2);le32(bytes+20,groups);le32(bytes+24,64);le32(bytes+28,96);
    le32(bytes+64,0x100);le32(bytes+68,dir);le32(bytes+72,a);
    le32(bytes+80,0x596);le32(bytes+84,dir+a);le32(bytes+88,b);
    if(groups){le32(bytes+96,0);le32(bytes+100,dir+a+b);le32(bytes+104,g);}
    FILE *f=fopen(file,"wb");CHECK(f);CHECK(fwrite(bytes,1,dir+a+b+g,f)==dir+a+b+g);CHECK(!fclose(f));
}
/* A synthetic prepared game pack (the layout of tests/test_game_state.c's
 * synthetic_pack) whose 3593 story flags are one bit each, so flag natives
 * work on a synthetic game. */
static void synthetic_flag_pack(const char *file)
{
    enum {SIZE=176722u,BODY=128u,PREFIX=122960u,STARTERS=147600u,NATURES=147728u,FLAGS=147978u};
    static const uint32_t fields[]={1,SIZE,BODY,C3_SAVE_BODY_SIZE,PREFIX,0x6040,STARTERS,2,64,NATURES,25,10,FLAGS,3593,8};
    static const uint8_t pin[]={0x51,0xbf,0xe4,0x31,0x4a,0x21,0x8d,0xfa,0xf9,0x59,0x2f,0xc8,0x07,0x23,0xc5,0x04,0x98,0xd0,0xee,0x55};
    uint8_t *p=calloc(1,SIZE);CHECK(p);memcpy(p,"C3GS",4);memcpy(p+84,pin,20);be32(p+104,1);
    for(unsigned i=0;i<15;++i)be32(p+4+i*4,fields[i]);
    for(unsigned i=0;i<2;++i){uint8_t *q=p+STARTERS+i*64;
        be16(q,i?196:197);q[2]=(uint8_t)(i?25:26);q[3]=31;be32(q+4,i?0x3ff4:0x4a6f);be16(q+8,220);
        for(unsigned j=0;j<6;++j)be16(q+10+j*2,100);
        for(unsigned j=0;j<4;++j){be16(q+22+j*3,1+j);q[24+j*3]=10;}
        be16(q+34,'S');q[56]=1;}
    for(unsigned i=0;i<25*5;++i)p[NATURES+i*2]=p[NATURES+i*2+1]=100;
    for(unsigned i=0;i<3593;++i){p[FLAGS+i*8]=0xc1;be16(p+FLAGS+i*8+4,i);}
    c3_save_codec_sha1(p+64,p+128,SIZE-128);
    FILE *f=fopen(file,"wb");CHECK(f);CHECK(fwrite(p,1,SIZE,f)==SIZE);CHECK(!fclose(f));free(p);
}
static void synthetic_game_with(C3GameState *game,const char *pack);
static void synthetic_game(C3GameState *game){synthetic_game_with(game,NULL);}
static void synthetic_game_with(C3GameState *game,const char *pack)
{
    uint8_t *body=calloc(1,C3_SAVE_BODY_SIZE),*image=calloc(1,C3_SAVE_GCI_SIZE),random[20]={0};CHECK(body&&image);
    memcpy(body,"\x0b\x03\x02\x02",4);be32(body+0x1c,1);be16(body+0x70,'T');
    be16(body+0xa0,1);memset(body+0xa8,1,4);body[0x100]=1;be16(body+0x12a,10);be16(body+0x12c,10);
    memcpy(image,"GC6E01",6);memcpy(image+8,"pokemon_colosseum",18);be16(image+0x38,48);
    for(unsigned i=0;i<3;++i)CHECK(c3_save_encode_slot(body,C3_SAVE_BODY_SIZE,i+1,random,image+0x6040+i*C3_SAVE_SLOT_SIZE,C3_SAVE_SLOT_SIZE)==C3_SAVE_OK);
    CHECK(c3_game_state_decode(game,image,C3_SAVE_GCI_SIZE,pack,error));free(image);free(body);
}
static void synthetic_model(C3Title *model)
{
    model->fps=30;model->clip_count=4;model->frame_count=31;model->bone_count=1;model->batch_count=1;model->vertex_count=1;
    model->format_version=3;model->material_frame_bytes=92;model->frame_bytes=48+92+44;
    model->file_bytes=model->frame_bytes*31;model->file_data=calloc(1,model->file_bytes);
    model->vertices=calloc(1,sizeof(*model->vertices));model->draw_vertices=calloc(1,sizeof(*model->draw_vertices));
    model->batches=calloc(1,sizeof(*model->batches));CHECK(model->file_data&&model->vertices&&model->draw_vertices&&model->batches);
    model->vertices[0].pos[0]=1;model->vertices[0].normal[2]=1;model->batches[0].count=1;
    for(unsigned i=0;i<4;++i)model->clips[i]=(C3TitleClip){0,31,1};
    for(unsigned i=0;i<31;++i){uint8_t *frame=model->file_data+i*model->frame_bytes;
        for(unsigned j=0;j<3;++j){le32(frame+(j*4+j)*4,bits(1));le32(frame+48+(20+j)*4,bits((float)(j+1)));}
        le32(frame+48+20,bits(1));le32(frame+140+4*7,bits(45));le32(frame+140+4*8,bits(.1f));
        le32(frame+140+4*9,bits(100));le32(frame+140+4*10,bits(1));
    }
}
/* A healing machine: seven bones, the last six its ball slot parts 9-14 at
 * x = 1..6, y = 0.5; four one-second clips. */
static void synthetic_machine(C3Title *model)
{
    synthetic_model(model);free(model->file_data);
    model->bone_count=7;model->frame_bytes=48*7+92+44;model->file_bytes=model->frame_bytes*31;
    model->file_data=calloc(1,model->file_bytes);CHECK(model->file_data);
    for(unsigned i=0;i<31;++i){uint8_t *frame=model->file_data+i*model->frame_bytes,*material=frame+48*7;
        for(unsigned b=0;b<7;++b){for(unsigned j=0;j<3;++j)le32(frame+b*48+(j*4+j)*4,bits(1));
            if(b){le32(frame+b*48+3*4,bits((float)b));le32(frame+b*48+7*4,bits(.5f));}}
        for(unsigned j=0;j<3;++j)le32(material+(20+j)*4,bits((float)(j+1)));
        le32(material+20,bits(1));le32(material+92+4*7,bits(45));le32(material+92+4*8,bits(.1f));
        le32(material+92+4*9,bits(100));le32(material+92+4*10,bits(1));
    }
}
static int heal_restores;
static int heal_restore(void *context){(void)context;++heal_restores;return 1;}
/* Native D9's service stand-in: the result the scene's c3_battle_story_gift
 * would give (tests/test_story_gift.c checks the real record). */
typedef struct {unsigned calls;uint32_t kind;int result;unsigned where;} GiftProbe;
static int probe_gift(void *context,uint32_t kind,uint16_t *species,unsigned *where)
{
    GiftProbe *probe=context;++probe->calls;probe->kind=kind;*species=0x161;*where=probe->where;return probe->result;
}
static void synthetic_load_at(Scene *scene,C3GameState *game,const char *file,const Program programs[8],
                           uint32_t init,uint32_t pre,uint32_t main_script,uint32_t floor)
{
    write_programs(file,programs,floor);scene->map.floor=scene->area.floor=floor;scene->area.group=29;
    scene->map.scale=1;scene->map.radius=.4f;scene->map.walk_distance=.9f;scene->map.run_distance=1.3f;
    scene->map.walk_frames=scene->map.run_frames=30;scene->map.idle_clip=0;scene->map.walk_clip=1;scene->map.run_clip=2;
    scene->area.actor_count=1;scene->area.actors=calloc(1,sizeof(*scene->area.actors));CHECK(scene->area.actors);
    C3AreaActor *a=scene->area.actors;a->index=3;a->resource=1;a->flags=0x80000000u;a->radius=.4f;a->walk_distance=.9f;a->collision_type=1;
    a->motions[0]=0;a->motions[1]=1;a->motions[2]=2;scene->area.init_script=init;scene->area.pre_script=pre;scene->area.main_script=main_script;
    synthetic_model(&scene->wes);synthetic_model(scene->actors);scene->models[0]=scene->actors;
    scene->camera.frame_count=11;scene->camera.fps=1;scene->camera.frames=calloc(11*11,sizeof(float));CHECK(scene->camera.frames);
    for(unsigned i=0;i<11;++i){float *f=scene->camera.frames+i*11;f[0]=(float)i;f[2]=1;f[7]=45;f[8]=.1f;f[9]=100;f[10]=1;}
    CHECK(c3_field_story_load(&scene->story,file,game,&scene->map,&scene->area,&scene->hero,&scene->wes,scene->models,&scene->camera,NULL,error));
    CHECK(c3_field_story_prepare(&scene->story,error));
    for(unsigned i=0;i<10&&!c3_field_story_view(&scene->story)->prepared;++i)CHECK(c3_field_story_tick(&scene->story,0,0,error));
    CHECK(c3_field_story_view(&scene->story)->prepared);
}
static void synthetic_load(Scene *scene,C3GameState *game,const char *file,const Program programs[8],
                           uint32_t init,uint32_t pre,uint32_t main_script)
{synthetic_load_at(scene,game,file,programs,init,pre,main_script,1);}
static void synthetic_regressions(void)
{
    char directory[]="/tmp/c3-field-story-unit-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"unit.c3s");
    C3GameState game={0};synthetic_game(&game);Scene *s=calloc(1,sizeof(*s));CHECK(s);
    Program code[8]={0};uint32_t args[6]={3,0};
    /* The source staffroll return installs common8; Continue does not. */
    CHECK(c3_game_state_set_floor(&game,2,0x39f,1));
    synthetic_load_at(s,&game,file,code,0,0,0,2);
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(c3_field_story_view(&s->story)->fade==0);
    CHECK(c3_field_story_tick(&s->story,.25f,0,error));CHECK(c3_field_story_view(&s->story)->fade==.5f);
    CHECK(c3_field_story_tick(&s->story,.25f,0,error));CHECK(c3_field_story_view(&s->story)->fade==1);close_scene(s);
    CHECK(c3_game_state_set_floor(&game,2,1,1));
    synthetic_load_at(s,&game,file,code,0,0,0,2);
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(c3_field_story_view(&s->story)->fade==1);close_scene(s);
    CHECK(c3_game_state_set_floor(&game,1,0,0));

    /* Original transient models need a prepared slot and a real model. */
    args[0]=0x115a0400;native(code+3,0x70,1,args,1);
    args[0]=bits(1);native(code+3,0x9d,1,args,1);
    args[0]=0x7ffe0000;native(code+3,0x71,1,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);
    C3StoryActor *dynamic_actor=c3_field_story_actor(&s->story,3);
    s->area.actors[0].aux3=0x43334459;s->area.actors[0].resource=0x115a0400;
    dynamic_actor->visible=0;
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(dynamic_actor->index==0x7ffe0000&&dynamic_actor->visible);
    CHECK(c3_field_story_actor(&s->story,0x7ffe0000)==dynamic_actor);
    CHECK(c3_field_story_tick(&s->story,1.1f,0,error));
    CHECK(!dynamic_actor->visible&&!c3_field_story_actor(&s->story,0x7ffe0000));close_scene(s);
    memset(code,0,sizeof code);args[0]=0x115a0400;native(code+3,0x70,1,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(!c3_field_story_tick(&s->story,0,0,error));CHECK(strstr(error,"not prepared"));close_scene(s);
    memset(code,0,sizeof code);args[0]=3;args[1]=0;
    /* A6 follows the actual root matrix even beyond the vehicle's small
     * Euler range. This carrier has yaw 3.05 radians and nonzero translation. */
    memset(code,0,sizeof code);args[0]=0x115e0400;native(code+3,0x70,1,args,1);
    args[0]=3;args[1]=0x7ffe0000;args[2]=0;native(code+3,0xa6,3,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);c3_field_story_close(&s->story);
    s->area.actors=realloc(s->area.actors,2*sizeof(*s->area.actors));CHECK(s->area.actors);
    s->area.actors[1]=s->area.actors[0];s->area.actor_count=2;
    s->area.actors[1].index=254;s->area.actors[1].resource=0x115e0400;
    s->area.actors[1].aux3=0x43334459;s->area.actors[1].aux2=1;
    synthetic_model(s->actors+1);s->models[1]=s->actors+1;
    for(unsigned i=0;i<31;++i){uint8_t *frame=s->actors[1].file_data+i*s->actors[1].frame_bytes;
        le32(frame,bits(cosf(3.05f)));le32(frame+8,bits(sinf(3.05f)));
        le32(frame+32,bits(-sinf(3.05f)));le32(frame+40,bits(cosf(3.05f)));
        le32(frame+12,bits(2));le32(frame+28,bits(3));le32(frame+44,bits(4));}
    CHECK(c3_field_story_load(&s->story,file,&game,&s->map,&s->area,&s->hero,&s->wes,s->models,&s->camera,NULL,error));
    CHECK(c3_field_story_prepare(&s->story,error));
    for(unsigned i=0;i<10&&!c3_field_story_view(&s->story)->prepared;++i)CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(c3_field_story_sample(&s->story,error));
    CHECK(fabsf(s->actors[0].draw_vertices[0].pos[0]-(2+cosf(3.05f)))<1e-5f);
    CHECK(fabsf(s->actors[0].draw_vertices[0].pos[1]-3)<1e-5f);
    CHECK(fabsf(s->actors[0].draw_vertices[0].pos[2]-(4-sinf(3.05f)))<1e-5f);close_scene(s);
    memset(code,0,sizeof code);args[0]=3;args[1]=0;
    /* An absent init cannot suppress a present pre hook. */
    native(code+2,0x64,2,args,1);synthetic_load(s,&game,file,code,0,0x1000002,0);
    CHECK(!c3_field_story_actor(&s->story,3)->visible);close_scene(s);
    /* Realgam bar's four-word native 33 gets the dispatcher's zero loop.
     * Native 74 stops that resource; a later tick must not advance it. */
    memset(code,0,sizeof code);args[0]=29;args[1]=3;args[2]=1;args[3]=0;
    native(code+3,0x00,0,NULL,1);native(code+3,0x33,4,args,1);args[0]=3;native(code+3,0x74,1,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(!c3_field_story_actor(&s->story,3)->playing&&!c3_field_story_actor(&s->story,3)->loop);
    CHECK(c3_field_story_tick(&s->story,.5f,0,error));
    CHECK(c3_field_story_actor(&s->story,3)->pose.animation_seconds==0);close_scene(s);
    /* Native 97 (peopleSetShadowVisible) hides the shadow, not the person. */
    memset(code,0,sizeof code);args[0]=29;args[1]=3;args[2]=0;native(code+2,0x97,3,args,1);
    synthetic_load(s,&game,file,code,0,0x1000002,0);
    CHECK(c3_field_story_actor(&s->story,3)->visible);close_scene(s);
    /* Opcode 23 (fn_800F16C0, a developer-log print) returns no value and
     * the script goes on: the following native 64 hides the person. */
    memset(code,0,sizeof code);push(code+2,0x1234);raw(code+2,0x23);raw(code+2,0);raw(code+2,1);raw(code+2,0);raw(code+2,1);
    args[0]=3;args[1]=0;native(code+2,0x64,2,args,1);synthetic_load(s,&game,file,code,0,0x1000002,0);
    CHECK(!c3_field_story_actor(&s->story,3)->visible);close_scene(s);
    /* B5 with three words (Pyrite windmill): the zero fourth word is admitted. */
    memset(code,0,sizeof code);args[0]=29;args[1]=3;args[2]=3;native(code+2,0xb5,3,args,1);
    args[0]=3;args[1]=0;native(code+2,0x64,2,args,1);synthetic_load(s,&game,file,code,0,0x1000002,0);
    CHECK(!c3_field_story_actor(&s->story,3)->visible);close_scene(s);
    /* heroMoveInitEvent/TermEvent do not nest: 20, 20, 21 gives control back
     * (Pyrite cave: Miror B.'s event returns without 21, main then wraps the
     * next event in 20/21). */
    memset(code,0,sizeof code);native(code+3,0x20,0,NULL,1);native(code+3,0x20,0,NULL,1);native(code+3,0x21,0,NULL,1);native(code+3,0x1f,0,NULL,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    for(unsigned i=0;i<20&&!c3_field_story_view(&s->story)->control;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error));
    CHECK(c3_field_story_view(&s->story)->control);close_scene(s);
    /* Menu callbacks queue work without running it inside the paused menu. */
    memset(code,0,sizeof code);native(code+3,0x1f,0,NULL,1);args[0]=3;args[1]=0;native(code+5,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    for(unsigned i=0;i<10&&!c3_field_story_view(&s->story)->control;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error));
    CHECK(c3_field_story_view(&s->story)->control&&c3_field_story_actor(&s->story,3)->visible);
    CHECK(!c3_field_story_menu_event(&s->story,0x10000ff,error));
    CHECK(c3_field_story_menu_event(&s->story,0x1000005,error));
    CHECK(!c3_field_story_view(&s->story)->control&&c3_field_story_actor(&s->story,3)->visible);
    c3_field_story_cancel_menu_event(&s->story);CHECK(c3_field_story_tick(&s->story,.1f,0,error));
    CHECK(c3_field_story_view(&s->story)->control&&c3_field_story_actor(&s->story,3)->visible);
    CHECK(c3_field_story_menu_event(&s->story,0x1000005,error));
    CHECK(c3_field_story_tick(&s->story,.1f,0,error));CHECK(!c3_field_story_actor(&s->story,3)->visible);close_scene(s);
    memset(code,0,sizeof code);args[0]=2;args[1]=0;native(code+3,0x5f,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    for(unsigned i=0;i<10&&!c3_field_story_view(&s->story)->next_floor;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error));
    CHECK(c3_field_story_view(&s->story)->next_floor==2&&c3_field_story_view(&s->story)->fade==0);close_scene(s);
    /* Source44 turns over time, and source3E remains pending until it ends. */
    memset(code,0,sizeof code);args[0]=29;args[1]=3;args[2]=bits(90);native(code+3,0x44,3,args,1);
    args[2]=1;native(code+3,0x3e,3,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(c3_field_story_tick(&s->story,0,0,error));C3StoryActor *actor=c3_field_story_actor(&s->story,3);CHECK(actor->visible&&actor->pose.yaw==0);
    CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(actor->visible&&fabsf(actor->pose.yaw-.15707964f)<1e-6f);
    CHECK(c3_field_story_tick(&s->story,8.f/60,0,error));CHECK(actor->visible&&fabsf(actor->pose.yaw-1.4137167f)<1e-5f);
    CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(!actor->visible&&fabsf(actor->pose.yaw-1.5707964f)<1e-6f);close_scene(s);
    for(unsigned facing=0;facing<2;++facing){
        memset(code,0,sizeof code);args[0]=29;args[1]=3;args[2]=facing;args[3]=bits(.01f);args[4]=args[5]=0;
        native(code+3,0x3d,6,args,1);args[2]=1;native(code+3,0x3e,3,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
        synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
        actor=c3_field_story_actor(&s->story,3);CHECK(actor->pose.yaw==0);CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));
        CHECK(fabsf(actor->pose.position[0]-.01f)<1e-6f);
        if(facing){CHECK(actor->visible&&actor->pose.yaw>0);CHECK(c3_field_story_tick(&s->story,.2f,0,error));CHECK(!actor->visible);}
        else CHECK(!actor->visible&&actor->pose.yaw==0);
        close_scene(s);
    }
    /* Camera, animation, waits and fade share a >250ms active-frame interval. */
    memset(code,0,sizeof code);args[0]=29;args[1]=0xe51800;args[2]=args[3]=0;native(code+3,0x2a,4,args,1);
    args[0]=3;args[1]=bits(1);native(code+3,0x1c,2,args,1);args[0]=bits(.8f);native(code+3,0x9d,1,args,1);
    args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(c3_field_story_tick(&s->story,.5f,0,error));const C3FieldStoryView *v=c3_field_story_view(&s->story);actor=c3_field_story_actor(&s->story,3);
    CHECK(fabsf(v->camera_seconds-.5f)<1e-6f&&fabsf(v->camera.eye[0]-.5f)<1e-6f&&fabsf(v->fade-.5f)<1e-6f);
    CHECK(fabsf(actor->pose.animation_seconds-.5f)<1e-6f&&actor->visible);
    CHECK(c3_field_story_tick(&s->story,.31f,0,error));CHECK(!actor->visible&&fabsf(v->camera_seconds-.81f)<1e-6f);close_scene(s);
    /* A waiting parent's result survives the child slot being reused by an
     * earlier actor task before the parent gets its next scheduler turn. */
    memset(code,0,sizeof code);push(code,1);raw(code,0x24);raw(code,0);raw(code,0);raw(code,0);raw(code,1);
    args[0]=0x1000007;memset(args+1,0,5*sizeof(*args));native(code,0x03,6,args,1);
    push(code+3,0);push(code+3,0x24);args[0]=0x1000006;native(code+3,0xd1,5,args,0);call_end(code+3,1,1);
    push(code+6,0);push(code+6,3);raw(code+6,0x1f);raw(code+6,0x82);raw(code+6,0x42);drop(code+6);
    synthetic_load(s,&game,file,code,0,0,0x1000003);s->area.actors[0].move_script=0x1000000;
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));
    CHECK(c3_field_story_view(&s->story)->camera_active);close_scene(s);
    /* Retail floor init calls D1 with only its scriptID. Optional trailing
     * child parameters are zero-filled by the original VM convention. */
    memset(code,0,sizeof code);args[0]=0x1000007;native(code+3,0xd1,1,args,1);
    args[0]=3;args[1]=0;native(code+7,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(c3_field_story_tick(&s->story,0,0,error));CHECK(!c3_field_story_actor(&s->story,3)->visible);
    CHECK(c3_field_story_tick(&s->story,0,0,error));close_scene(s);
    /* Consume one movement step across both original waypoints, while3E
     * continues waiting for the final source-rate turn. */
    memset(code,0,sizeof code);args[0]=29;args[1]=3;args[2]=2;native(code+3,0x48,3,args,1);
    args[2]=bits(.01f);args[3]=args[4]=0;native(code+3,0x49,5,args,1);
    args[2]=bits(.02f);args[4]=bits(.01f);native(code+3,0x49,5,args,1);
    args[2]=0;native(code+3,0x4a,3,args,1);args[2]=1;native(code+3,0x3e,3,args,1);
    args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(c3_field_story_tick(&s->story,0,0,error));CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));
    actor=c3_field_story_actor(&s->story,3);CHECK(actor->visible&&fabsf(actor->pose.position[0]-.02f)<1e-6f&&fabsf(actor->pose.position[2]-.01f)<1e-6f);
    CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(actor->visible);
    CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(!actor->visible&&fabsf(actor->pose.yaw-.78539816f)<1e-6f);close_scene(s);
    /* Event cleanup cannot grant controller input until the blocking return
     * blend finishes and the source main thread executes native1F again. */
    memset(code,0,sizeof code);native(code+3,0x1f,0,args,1);native(code+3,0x20,0,args,1);native(code+3,0x21,0,args,1);
    args[0]=bits(.5f);args[1]=1;native(code+3,0xb3,2,args,1);native(code+3,0x1f,0,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);s->map.camera_mode=1;s->map.camera_height=4;s->map.camera_distance=6;
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));CHECK(c3_field_story_view(&s->story)->control);
    CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(!c3_field_story_view(&s->story)->control);
    CHECK(c3_field_story_tick(&s->story,.25f,0,error));CHECK(!c3_field_story_view(&s->story)->control);
    CHECK(c3_field_story_tick(&s->story,.25f,0,error));CHECK(c3_field_story_view(&s->story)->control&&!c3_field_story_view(&s->story)->camera_active);close_scene(s);
    /* A sight trainer talked to: updateChat (fn_8012C0B4) suspends the
     * person's own thread for the talk (fn_80183730/fn_80183688). Pyrite 2F
     * Geats: function 10 loops "not beaten and a9 sees the hero: run the talk
     * function"; with the thread running during the talk, both paths fought
     * the battle. Here the sight path sets the camera eye, the talk waits
     * half a second and sets the camera target; both then hide the person,
     * which ends a9 as the beaten flag does. */
    {
        memset(code,0,sizeof code);native(code+3,0x1f,0,NULL,1);
        wait_frames(code+5,30);args[0]=bits(1);args[1]=args[2]=0;native(code+5,0x26,3,args,1);
        args[0]=3;args[1]=0;native(code+5,0x64,2,args,1);
        const uint32_t loop=program_base(code,6);
        args[0]=29;args[1]=3;native(code+6,0xa9,2,args,0);unsigned unseen=jump(code+6,7,0);
        args[0]=bits(2);args[1]=args[2]=0;native(code+6,0x28,3,args,1);
        args[0]=3;args[1]=0;native(code+6,0x64,2,args,1);
        be32(code[6].data+unseen,loop+code[6].size);wait_frames(code+6,1);jump(code+6,6,loop);
        synthetic_load(s,&game,file,code,0,0,0x1000003);
        s->area.actors[0].move_script=0x1000006;s->area.actors[0].talk_script=0x1000005;
        actor=c3_field_story_actor(&s->story,3);actor->pose.position[2]=1;actor->pose.yaw=3.14159265f;
        s->hero.position[2]=-100;
        CHECK(c3_field_story_enter(&s->story,error));
        for(unsigned i=0;i<10;++i)CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));
        const C3FieldStoryView *view=c3_field_story_view(&s->story);
        CHECK(view->control&&actor->visible&&view->camera.eye[0]==0&&view->camera.target[0]==0);
        s->hero.position[2]=0;CHECK(c3_field_story_interact(&s->story,error));CHECK(!view->control);
        for(unsigned i=0;i<45;++i)CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));
        CHECK(view->camera.target[0]==1&&view->camera.eye[0]==0&&!actor->visible&&view->control);
        /* The thread resumes after the talk and still watches. */
        actor->visible=1;
        for(unsigned i=0;i<3;++i)CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));
        CHECK(view->camera.eye[0]==2&&!actor->visible);close_scene(s);
    }
    /* TalkWallThrough bypasses the talk ray only. The same solid wall still
     * blocks an actor with the bit clear; native76 can disable its CCD object. */
    for(unsigned mode=0;mode<3;++mode){
        memset(code,0,sizeof code);args[0]=0;args[1]=mode==2?0:1;native(code+3,0x76,2,args,1);native(code+3,0x1f,0,args,1);
        args[0]=3;args[1]=0;native(code+7,0x64,2,args,1);
        synthetic_load(s,&game,file,code,0,0,0x1000003);s->map.scale=.1f;s->map.object_count=1;s->map.wall_count=1;
        s->map.walls=calloc(1,sizeof(*s->map.walls));CHECK(s->map.walls);
        const float face[9]={-2,-2,.5f,2,-2,.5f,0,2,.5f};memcpy(s->map.walls[0].vertices,face,sizeof face);s->map.walls[0].normal[2]=1;
        s->area.actors[0].talk_script=0x1000007;if(mode==1)s->area.actors[0].flags|=0x10000000;
        c3_field_story_actor(&s->story,3)->pose.position[2]=1;
        CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
        CHECK(c3_field_story_view(&s->story)->control);CHECK(c3_field_story_interact(&s->story,error));
        if(!mode)CHECK(c3_field_story_view(&s->story)->control&&c3_field_story_actor(&s->story,3)->visible);
        else {CHECK(!c3_field_story_view(&s->story)->control);CHECK(c3_field_story_tick(&s->story,0,0,error));CHECK(!c3_field_story_actor(&s->story,3)->visible);}
        CHECK(c3_field_object_enabled(&s->map,0)==(mode!=2));close_scene(s);
    }
    /* Source type7 adds ancestor Eulers and rotates local translation without
     * parent scale. A generic parent*child affine product fails this fixture. */
    memset(code,0,sizeof code);args[0]=0;args[1]=100;args[2]=29;args[3]=3;args[4]=1;native(code+3,0x46,5,args,1);
    args[2]=bits(2);args[3]=bits(3);args[4]=bits(4);native(code+3,0x3b,5,args,1);
    args[2]=bits(20);args[3]=bits(90);args[4]=0;native(code+3,0x3c,5,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);s->area.actors[0].resource=0x010b0400;s->area.actors[0].part1_bone_plus_one=1;
    actor=c3_field_story_actor(&s->story,3);actor->pose.yaw=.6f;actor->pose.position[0]=5;actor->pose.position[1]=6;actor->pose.position[2]=7;
    const float joint_euler[3]={.02f,-.01f,.03f},joint_scale[3]={2,3,4};
    for(unsigned frame=0;frame<31;++frame){uint8_t *data=s->actors[0].file_data+frame*s->actors[0].frame_bytes;
        for(unsigned col=0;col<3;++col){float v[3]={0};v[col]=joint_scale[col];rotate_reference(v,joint_euler);
            for(unsigned row=0;row<3;++row)le32(data+(row*4+col)*4,bits(v[row]));}
        for(unsigned row=0;row<3;++row)le32(data+(row*4+3)*4,bits((float)(row+1)));
    }
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    float origin[3]={1,2,3},yaw[3]={0,.6f,0},parent_euler[3]={.02f,.59f,.03f},local[3]={2,3,4};
    rotate_reference(origin,yaw);rotate_reference(local,parent_euler);
    for(unsigned row=0;row<3;++row)origin[row]+=actor->pose.position[row]+local[row];
    float vertex[3]={2,0,0},child_euler[3]={.02f+20.f*3.14159265358979323846f/180.f,.59f+1.57079632679f,.03f};
    rotate_reference(vertex,child_euler);
    for(unsigned repeat=0;repeat<2;++repeat){CHECK(c3_field_story_sample(&s->story,error));
        for(unsigned row=0;row<3;++row){CHECK(fabsf(s->hero.position[row]-origin[row])<1e-4f);
            CHECK(fabsf(s->wes.draw_vertices[0].pos[row]-origin[row]-vertex[row])<1e-4f);}}
    close_scene(s);
    /* An event scene's scripted model (C3SM row) answers to its original
     * resource: native 72 hides it and native 46 seats Wes on the part the
     * row retains; any other part is refused, not left detached. */
    for(unsigned wrong=0;wrong<2;++wrong){
        memset(code,0,sizeof code);args[0]=0x10851001;args[1]=0;native(code+3,0x72,2,args,1);
        args[0]=0;args[1]=100;args[2]=29;args[3]=0x10851001;args[4]=wrong?11:12;native(code+3,0x46,5,args,1);
        synthetic_load(s,&game,file,code,0,0,0x1000003);
        C3AreaActor *row=s->area.actors;row->resource=0x10851001;row->aux3=0x4333534Du;row->aux2=12;row->part1_bone_plus_one=1;
        actor=c3_field_story_actor(&s->story,3);actor->pose.position[0]=5;actor->pose.position[1]=6;actor->pose.position[2]=7;
        CHECK(actor->visible);CHECK(c3_field_story_enter(&s->story,error));
        if(wrong){CHECK(!c3_field_story_tick(&s->story,0,0,error)&&strstr(error,"scene-model part 11"));close_scene(s);continue;}
        CHECK(c3_field_story_tick(&s->story,0,0,error));CHECK(!actor->visible);
        CHECK(c3_field_story_sample(&s->story,error));
        const float *m=s->actors[0].pose.matrices[0];
        CHECK(fabsf(s->hero.position[0]-(5+m[3]))<1e-4f&&fabsf(s->hero.position[1]-(6+m[7]))<1e-4f&&
              fabsf(s->hero.position[2]-(7+m[11]))<1e-4f);
        close_scene(s);
    }
    /* Exact source0 mapping and material owning-joint world transform. */
    memset(code,0,sizeof code);args[0]=0;args[1]=100;args[2]=args[3]=0;args[4]=1;native(code+3,0x33,5,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    actor=c3_field_story_actor(&s->story,3);actor->pose.yaw=1.57079632679f;
    actor->pose.position[0]=10;actor->pose.position[1]=20;actor->pose.position[2]=30;
    for(unsigned i=0;i<2;++i){CHECK(c3_field_story_sample(&s->story,error));CHECK(s->wes.active_clip==3);
        const float *origin=s->actors[0].pose.materials[0].specular_origin;
        CHECK(fabsf(origin[0]-13)<1e-5f&&fabsf(origin[1]-22)<1e-5f&&fabsf(origin[2]-29)<1e-5f);}
    close_scene(s);
    synthetic_load(s,&game,file,code,0,0,0x1000003);s->wes.clip_count=3;CHECK(c3_field_story_enter(&s->story,error));
    CHECK(!c3_field_story_tick(&s->story,0,0,error)&&strstr(error,"source motion 0 is not prepared"));close_scene(s);
    static const struct {uint32_t id,argc,which;} invalid[]={
        {0x1c,2,1},{0x26,3,0},{0x27,3,1},{0x28,3,2},{0x29,3,0},{0x3a,6,2},
        {0x3b,5,4},{0x3c,5,3},{0x3d,6,4},{0x44,3,2},{0x45,3,2},{0x65,4,1},
        {0x7f,3,2},{0x8c,5,2},{0x9d,1,0},{0x30,4,3},{0x49,5,4},{0xb3,2,0}
    };
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];++i)for(unsigned inf=0;inf<2;++inf){
        memset(code,0,sizeof code);memset(args,0,sizeof args);args[0]=29;args[1]=3;
        if(invalid[i].id==0x1c)args[0]=3;
        if(invalid[i].id==0x65)args[0]=3;
        args[invalid[i].which]=inf?0x7f800000u:0x7fc00000u;native(code+3,invalid[i].id,invalid[i].argc,args,1);
        synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
        C3FieldStoryView before=*c3_field_story_view(&s->story);C3StoryActor prior=*c3_field_story_actor(&s->story,3);
        C3FieldPlayer hero=s->hero;C3FieldMap map=s->map;
        CHECK(!c3_field_story_tick(&s->story,0,0,error)&&strstr(error,"finite range"));
        CHECK(!memcmp(&before,c3_field_story_view(&s->story),sizeof before));
        CHECK(!memcmp(&prior,c3_field_story_actor(&s->story,3),sizeof prior));
        CHECK(!memcmp(&hero,&s->hero,sizeof hero)&&!memcmp(&map,&s->map,sizeof map));close_scene(s);
    }
    memset(code,0,sizeof code);args[0]=3;args[1]=args[2]=0;native(code+3,0x65,3,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(!c3_field_story_tick(&s->story,0,0,error)&&strstr(error,"expects 4 arguments"));close_scene(s);
    memset(code,0,sizeof code);args[0]=10;args[1]=1;args[2]=0;native(code+3,0x98,3,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    uint8_t *saved=malloc(C3_SAVE_BODY_SIZE);CHECK(saved);memcpy(saved,c3_game_state_body(&game,NULL),C3_SAVE_BODY_SIZE);
    for(unsigned i=0;i<10;++i)CHECK(c3_field_story_tick(&s->story,.1f,0x300,error));
    v=c3_field_story_view(&s->story);CHECK(v->battle_id==10&&v->blocked[0]&&!v->control&&c3_field_story_actor(&s->story,3)->visible);
    CHECK(!memcmp(saved,c3_game_state_body(&game,NULL),C3_SAVE_BODY_SIZE));free(saved);close_scene(s);
    /* Native A4 turns toward a point with the same turn machinery as 44;
     * the y word is ignored. */
    memset(code,0,sizeof code);args[0]=29;args[1]=3;args[2]=bits(1);args[3]=bits(50);args[4]=0;args[5]=bits(1);
    native(code+3,0xa4,6,args,1);args[2]=1;native(code+3,0x3e,3,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(c3_field_story_tick(&s->story,0,0,error));actor=c3_field_story_actor(&s->story,3);CHECK(actor->visible&&actor->pose.yaw==0);
    CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(actor->visible&&fabsf(actor->pose.yaw-.15707964f)<1e-6f);
    CHECK(c3_field_story_tick(&s->story,8.f/60,0,error));CHECK(actor->visible&&fabsf(actor->pose.yaw-1.4137167f)<1e-5f);
    CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(!actor->visible&&fabsf(actor->pose.yaw-1.5707964f)<1e-6f);close_scene(s);
    /* Native A5 turns toward another person: here the hero at -x. A missing
     * target (0,101 without a partner model) leaves the person alone. */
    memset(code,0,sizeof code);args[0]=29;args[1]=3;args[2]=0;args[3]=101;args[4]=bits(1);native(code+3,0xa5,5,args,1);
    args[3]=100;native(code+3,0xa5,5,args,1);args[2]=1;native(code+3,0x3e,3,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);s->hero.position[0]=-1;CHECK(c3_field_story_enter(&s->story,error));
    CHECK(c3_field_story_tick(&s->story,0,0,error));actor=c3_field_story_actor(&s->story,3);CHECK(actor->visible&&actor->pose.yaw==0);
    CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(actor->visible&&fabsf(actor->pose.yaw+.15707964f)<1e-6f);
    CHECK(c3_field_story_tick(&s->story,8.f/60,0,error));CHECK(actor->visible&&fabsf(actor->pose.yaw-4.8694687f)<1e-5f);
    /* The turn keeps the yaw in [0, 2pi): -90 degrees is stored as 270. */
    CHECK(c3_field_story_tick(&s->story,2.f/60,0,error));CHECK(!actor->visible&&fabsf(actor->pose.yaw-4.7123890f)<1e-5f);close_scene(s);
    /* Native B1 walks the actor to one unit (0.1 x 10) from the hero along
     * the line between them and stops there; already inside that distance
     * it does not move. E8 without a follower returns at once. */
    memset(code,0,sizeof code);args[0]=29;args[1]=3;native(code+3,0xe8,2,args,1);
    args[2]=0;args[3]=100;args[4]=bits(.1f);args[5]=1;native(code+3,0xb1,6,args,1);
    args[2]=1;native(code+3,0x3e,3,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);s->hero.position[0]=5;CHECK(c3_field_story_enter(&s->story,error));
    actor=c3_field_story_actor(&s->story,3);
    {unsigned steps;for(steps=0;steps<2000&&actor->visible;++steps)CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));
     CHECK(steps>1&&steps<2000&&fabsf(actor->pose.position[0]-4)<1e-3f&&fabsf(actor->pose.position[2])<1e-3f);}
    close_scene(s);
    synthetic_load(s,&game,file,code,0,0,0x1000003);s->hero.position[0]=.5f;CHECK(c3_field_story_enter(&s->story,error));
    actor=c3_field_story_actor(&s->story,3);CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));
    CHECK(!actor->visible&&actor->pose.position[0]==0);close_scene(s);
    /* Native 60 (floorEventCtrlDoor). Mode 0 opens: the door's collision
     * object is disabled, its open animation (one second here) plays and
     * the script waits for it. Mode 3 closes at once on the close
     * animation's last frame. An unknown row or a door without a model
     * returns -1 without waiting. */
    {C3AreaDoor rows[2]={{.index=5,.open_anim=0,.close_anim=1,.open_end_anim=-1,.close_end_anim=-1,.collision_id=1,.resource=1},
                         {.index=6,.open_anim=0,.close_anim=1,.open_end_anim=-1,.close_end_anim=-1,.collision_id=0,.resource=2}};
     C3Title door_model={0};C3Title *door_models[2]={&door_model,NULL};const C3StoryDoor *door;
     synthetic_model(&door_model);
     /* Source D4_out_2 row163 has a real rest model but no animations. */
     {C3AreaDoor still={.index=163,.open_anim=-1,.close_anim=-1,.open_end_anim=-1,.close_end_anim=-1,.collision_id=-1,.resource=1};
      memset(code,0,sizeof code);synthetic_load(s,&game,file,code,0,0,0);
      CHECK(c3_field_story_bind_doors(&s->story,&still,1,door_models,error));
      CHECK(c3_field_story_door(&s->story,0)->clip==0&&!c3_field_story_door(&s->story,0)->playing);close_scene(s);}

     memset(code,0,sizeof code);args[0]=1;args[1]=5;args[2]=0;native(code+3,0x60,3,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
     synthetic_load(s,&game,file,code,0,0,0x1000003);s->map.object_count=2;
     CHECK(c3_field_story_bind_doors(&s->story,rows,2,door_models,error));
     door=c3_field_story_door(&s->story,0);CHECK(door&&door->model==&door_model&&!door->playing&&door->seconds==0&&door->clip==0);
     CHECK(!c3_field_story_door(&s->story,2)&&c3_field_object_enabled(&s->map,1));
     CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
     CHECK(door->playing&&!c3_field_object_enabled(&s->map,1)&&c3_field_story_actor(&s->story,3)->visible);
     for(unsigned i=0;i<5;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error));
     CHECK(door->playing&&fabsf(door->seconds-.5f)<1e-4f&&c3_field_story_actor(&s->story,3)->visible&&!c3_field_story_view(&s->story)->control);
     for(unsigned i=0;i<7;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error));
     CHECK(!door->playing&&door->seconds==1.0f&&!c3_field_story_actor(&s->story,3)->visible);
     CHECK(!c3_field_story_bind_doors(&s->story,rows,2,door_models,error));close_scene(s); /* not after entry */
     memset(code,0,sizeof code);args[0]=1;args[1]=5;args[2]=3;native(code+3,0x60,3,args,1);
     args[1]=9;args[2]=0;native(code+3,0x60,3,args,1);args[1]=6;args[2]=0;native(code+3,0x60,3,args,1);
     args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
     synthetic_load(s,&game,file,code,0,0,0x1000003);s->map.object_count=2;CHECK(c3_field_set_object_enabled(&s->map,1,0));
     CHECK(c3_field_story_bind_doors(&s->story,rows,2,door_models,error));CHECK(c3_field_object_enabled(&s->map,1)&&c3_field_object_enabled(&s->map,0));
     CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
     door=c3_field_story_door(&s->story,0);
     CHECK(!door->playing&&door->clip==1&&door->seconds==1.0f&&c3_field_object_enabled(&s->map,1));
     CHECK(!c3_field_object_enabled(&s->map,0)&&!c3_field_story_actor(&s->story,3)->visible); /* row 6 opened, no model, no wait */
     close_scene(s);
     /* Native 52 (GSflagGet) is admitted with one word and reads the flag
      * like 51; the synthetic save has no flag definitions, so the read
      * itself reports that rather than an unported native. */
     memset(code,0,sizeof code);args[0]=0x9a0;native(code+3,0x52,1,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
     synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
     error[0]=0;c3_field_story_tick(&s->story,0,0,error);CHECK(!strstr(error,"Unported native 52"));close_scene(s);
     /* Native 19 (menuShopOpen): without a scene shop the shop closes at
      * once; enabled, the script waits with view.shop = shop + 1 until the
      * scene reports that the player left. */
     memset(code,0,sizeof code);args[0]=3;native(code+3,0x19,1,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
     synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
     CHECK(c3_field_story_tick(&s->story,0,0,error)&&!c3_field_story_view(&s->story)->shop);close_scene(s);
     synthetic_load(s,&game,file,code,0,0,0x1000003);c3_field_story_enable_shop(&s->story,1);
     CHECK(!c3_field_story_shop_done(&s->story,error));                         /* nothing waits yet */
     CHECK(c3_field_story_enter(&s->story,error)&&c3_field_story_tick(&s->story,0,0,error));
     CHECK(c3_field_story_view(&s->story)->shop==4);
     for(unsigned i=0;i<3;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error)&&c3_field_story_view(&s->story)->shop==4);
     CHECK(c3_field_story_shop_done(&s->story,error)&&!c3_field_story_view(&s->story)->shop);
     CHECK(c3_field_story_tick(&s->story,0,0,error)&&!c3_field_story_shop_done(&s->story,error));close_scene(s);
     /* A door without a model takes its collision from its open state at
      * binding, like one with a model: here closed, so its object is on. */
     {C3AreaDoor closed_row={.index=7,.open_anim=0,.close_anim=1,.open_end_anim=-1,.close_end_anim=-1,.collision_id=1,
                             .resource=3};C3Title *no_model[1]={NULL};
      memset(code,0,sizeof code);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
      synthetic_load(s,&game,file,code,0,0,0x1000003);s->map.object_count=2;
      CHECK(c3_field_set_object_enabled(&s->map,1,0));
      CHECK(c3_field_story_bind_doors(&s->story,&closed_row,1,no_model,error));
      CHECK(c3_field_object_enabled(&s->map,1)&&c3_field_object_enabled(&s->map,0));
      close_scene(s);}
     /* Subway03A elevator142 has travel clips0/1 but no open clip;
      * row143 has no clips at all. Both bind at rest on clip0. */
     {C3AreaDoor elevator[2]={
        {.index=142,.resource=0x00d81002,.part_index=1,.open_anim=-1,.close_anim=-1,
         .open_end_anim=-1,.close_end_anim=-1,.alternate_a=0,.alternate_b=1,.collision_id=-1},
        {.index=143,.resource=0x00d81002,.open_anim=-1,.close_anim=-1,
         .open_end_anim=-1,.close_end_anim=-1,.alternate_a=-1,.alternate_b=-1,.collision_id=-1}};
      C3Title *elevator_models[2]={&door_model,&door_model};uint32_t clips=door_model.clip_count;door_model.clip_count=2;
      memset(code,0,sizeof code);synthetic_load(s,&game,file,code,0,0,0x1000003);
      CHECK(c3_field_story_bind_doors(&s->story,elevator,2,elevator_models,error));
      for(unsigned i=0;i<2;++i){door=c3_field_story_door(&s->story,i);CHECK(door&&door->clip==0&&door->seconds==0&&!door->playing);}
      elevator[0].alternate_b=2;CHECK(!c3_field_story_bind_doors(&s->story,elevator,2,elevator_models,error)&&strstr(error,"lacks animation 2"));
      close_scene(s);door_model.clip_count=clips;
     }
     /* A map object row (Mayor's house 1F model 0, the armchair) loops clip 0
      * from binding, as floorOpenObject starts it. Native 73 plays clip 1
      * one-shot from frame 0 at rate 0.5 and native 75 waits for its end;
      * the script then hides actor 3. */
     {C3AreaDoor object={.index=C3_AREA_MAP_OBJECT_ROW,.resource=0x00691000,.open_anim=-1,.close_anim=-1,
                         .open_end_anim=-1,.close_end_anim=-1,.alternate_a=-1,.alternate_b=-1,.collision_id=-1};
      C3Title *object_models[1]={&door_model};
      memset(code,0,sizeof code);args[0]=0x691000;args[1]=1;args[2]=0;args[3]=0;native(code+3,0x73,4,args,1);
      args[1]=1;native(code+3,0x75,2,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
      synthetic_load(s,&game,file,code,0,0,0x1000003);
      CHECK(c3_field_story_bind_doors(&s->story,&object,1,object_models,error));
      door=c3_field_story_door(&s->story,0);CHECK(door->clip==0&&door->playing&&door->loop&&door->seconds==0);
      CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
      CHECK(door->clip==1&&door->playing&&!door->loop&&door->seconds==0&&c3_field_story_actor(&s->story,3)->visible);
      for(unsigned i=0;i<5;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error));
      CHECK(door->playing&&fabsf(door->seconds-.5f)<1e-4f&&c3_field_story_actor(&s->story,3)->visible);
      for(unsigned i=0;i<7;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error));
      CHECK(!door->playing&&door->clip==1&&door->seconds==1.0f&&!c3_field_story_actor(&s->story,3)->visible);
      close_scene(s);
      /* Looping from frame 15 (half a second at 30 source frames a second),
       * then native 74 holds that pose. */
      memset(code,0,sizeof code);args[0]=0x691000;args[1]=2;args[2]=15;args[3]=1;native(code+3,0x73,4,args,1);
      native(code+3,0x74,1,args,1);
      synthetic_load(s,&game,file,code,0,0,0x1000003);
      CHECK(c3_field_story_bind_doors(&s->story,&object,1,object_models,error));
      CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
      door=c3_field_story_door(&s->story,0);CHECK(door->clip==2&&door->loop&&!door->playing&&fabsf(door->seconds-.5f)<1e-6f);
      close_scene(s);
      /* At rest clip 0 wraps rather than stopping at its end. */
      memset(code,0,sizeof code);synthetic_load(s,&game,file,code,0,0,0x1000003);
      CHECK(c3_field_story_bind_doors(&s->story,&object,1,object_models,error));
      CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,.75f,0,error));
      door=c3_field_story_door(&s->story,0);CHECK(door->playing&&fabsf(door->seconds-.75f)<1e-5f);
      CHECK(c3_field_story_tick(&s->story,.5f,0,error));CHECK(door->playing&&door->clip==0&&fabsf(door->seconds-.25f)<1e-5f);
      close_scene(s);}
     /* Native 53 mode 0 (fn_801D0DB0) at the Phenac Pokemon Center (group
      * 0x20, machine 0x00651003): the party is restored, the nurse (actor 3)
      * turns to part 14, one Poke Ball (catch ball 4) shows at part 9 at
      * scale 1.5, after half a second the machine plays clip 1 (one ball)
      * at rate 1.0, 0.7 s after its end the ball goes, 0.7 s later the nurse
      * turns back, and only then does the script go on (it hides actor 3).
      * The machine keeps clip 1's last frame. */
     {C3Title machine={0},ball={0};synthetic_machine(&machine);synthetic_model(&ball);
      CHECK(c3_title_animate(&machine,0,0));
      C3AreaDoor object={.index=C3_AREA_MAP_OBJECT_ROW|3u,.resource=0x00651003,.open_anim=-1,.close_anim=-1,
                         .open_end_anim=-1,.close_end_anim=-1,.alternate_a=-1,.alternate_b=-1,.collision_id=-1};
      C3Title *machine_models[1]={&machine},*balls[1]={&ball};uint8_t ball_ids[1]={4},record[0x138];
      char file_name[48];
      CHECK(c3_field_heal_machine(0x20)==0x00651003u&&c3_field_heal_machine(0x5e)==0x02e41006u&&!c3_field_heal_machine(0x1d));
      CHECK(c3_field_heal_ball("phenac_pc1f",4,file_name,sizeof file_name)&&!strcmp(file_name,"phenac_pc1f_ball_0336.c3t"));
      CHECK(c3_field_heal_ball("f079",0,file_name,sizeof file_name)&&!strcmp(file_name,"f079_ball_0364.c3t"));
      CHECK(!c3_field_heal_ball("f079",13,file_name,sizeof file_name));
      CHECK(c3_game_state_pokemon(&game,0,record));record[0x0f]=4;CHECK(c3_game_state_set_pokemon(&game,0,record));
      memset(code,0,sizeof code);args[0]=0x20;args[1]=3;args[2]=0;native(code+3,0x53,3,args,1);
      args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
      synthetic_load(s,&game,file,code,0,0,0x1000003);s->area.group=0x20;heal_restores=0;
      c3_field_story_set_party_service(&s->story,heal_restore,NULL);
      CHECK(c3_field_story_bind_doors(&s->story,&object,1,machine_models,error));
      CHECK(!c3_field_story_bind_heal_balls(&s->story,balls,ball_ids,7,error));
      CHECK(c3_field_story_bind_heal_balls(&s->story,balls,ball_ids,1,error));
      door=c3_field_story_door(&s->story,0);const C3StoryActor *nurse=c3_field_story_actor(&s->story,3);
      CHECK(c3_field_story_enter(&s->story,error));
      unsigned frame=0,shown=0,clip=0,removed=0,ended=0;
      for(;frame<600&&nurse->visible;++frame){
          CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(c3_field_story_sample(&s->story,error));
          if(!shown&&!ball.hidden){shown=frame;
              CHECK(ball.placement.enabled&&ball.placement.matrix[0]==1.5f&&ball.placement.matrix[5]==1.5f);
              CHECK(ball.placement.matrix[3]==1.0f&&ball.placement.matrix[7]==.5f&&ball.placement.matrix[11]==0);
              CHECK(fabsf(nurse->pose.yaw-1.5707964f)<1e-4f);}
          if(!clip&&door->clip==1){clip=frame;CHECK(door->playing&&!door->loop&&door->rate==2);}
          if(clip&&!ended&&!door->playing)ended=frame;
          if(shown&&!removed&&ball.hidden)removed=frame;
      }
      CHECK(heal_restores==1&&!nurse->visible);
      CHECK(shown&&shown<10);                              /* the turn: five ticks at speed 2 */
      CHECK(clip>=shown+29&&clip<=shown+31);               /* half a second per ball */
      CHECK(ended>=clip+29&&ended<=clip+31);               /* one second of clip at rate 1.0 */
      CHECK(removed>=ended+41&&removed<=ended+43);         /* 0.7 s */
      CHECK(frame>=removed+42&&frame<=removed+56);         /* 0.7 s, then the turn back */
      CHECK(door->clip==1&&!door->playing&&door->seconds==1.0f&&fabsf(nurse->pose.yaw)<1e-4f);
      close_scene(s);
      /* Without a machine pack bound (or on another floor) the native only
       * restores the party and the script continues at once. */
      synthetic_load(s,&game,file,code,0,0,0x1000003);heal_restores=0;
      c3_field_story_set_party_service(&s->story,heal_restore,NULL);
      CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
      CHECK(heal_restores==1&&!c3_field_story_actor(&s->story,3)->visible);close_scene(s);
      free(machine.file_data);free(machine.vertices);free(machine.draw_vertices);free(machine.batches);
      free(ball.file_data);free(ball.vertices);free(ball.draw_vertices);free(ball.batches);}
     /* Treasure models (defect 98): <prefix>_treasure<kind>.c3t for the chest
      * and the item; a chest row (taken flag 0x8d1) shows clip 0 shut and,
      * taken before this visit, clip 2 open; an item row hidden by its show
      * flag (0xaf9) appears once the flag is set and loops clip 0. */
     {C3Title chest={0},item={0};synthetic_model(&chest);synthetic_model(&item);
      char file_name[48],treasure[1024];uint8_t kinds[32],row[16+2*32]={0};
      CHECK(c3_field_treasure_file("f045",1,file_name,sizeof file_name)&&!strcmp(file_name,"f045_treasure1.c3t"));
      CHECK(c3_field_treasure_file("f045",2,file_name,sizeof file_name)&&!strcmp(file_name,"f045_treasure2.c3t"));
      CHECK(!c3_field_treasure_file("f045",3,file_name,sizeof file_name)&&!c3_field_treasure_file("f045",0,file_name,sizeof file_name));
      memcpy(row,"C3R1",4);le32(row+4,1);le32(row+8,1);le32(row+12,2);
      uint8_t *a=row+16,*b=row+48;
      a[0]=30;a[2]=(1u<<5)|(1u<<2);a[3]=1;a[6]=90;a[8]=0xd1;a[9]=0x08;le32(a+12,0x212);le32(a+16,bits(2));le32(a+24,bits(3));
      b[0]=31;b[2]=(2u<<5)|(1u<<2);b[3]=1;b[10]=0xf9;b[11]=0x0a;le32(b+12,0x13);le32(b+16,bits(-4));
      path(treasure,directory,"unit.c3r");{FILE *f=fopen(treasure,"wb");CHECK(f&&fwrite(row,1,sizeof row,f)==sizeof row);fclose(f);}
      CHECK(c3_field_treasure_scan(treasure,1,kinds)==2&&kinds[0]==1&&kinds[1]==2);
      CHECK(c3_field_treasure_scan(treasure,2,kinds)==-1); /* another floor's rows */
      {char none[1024];path(none,directory,"none.c3r");CHECK(c3_field_treasure_scan(none,1,kinds)==0);}
      char pack[1024];path(pack,directory,"treasure.c3g");synthetic_flag_pack(pack);
      C3GameState flagged={0};synthetic_game_with(&flagged,pack);
      memset(code,0,sizeof code);synthetic_load(s,&flagged,file,code,0,0,0);
      CHECK(c3_field_story_load_treasure(&s->story,treasure,error)&&c3_field_story_treasure_count(&s->story)==2);
      C3Title *treasure_models[2]={&chest,&item};
      CHECK(!c3_field_story_bind_treasure(&s->story,treasure_models,1,error));
      CHECK(c3_field_story_bind_treasure(&s->story,treasure_models,2,error));
      CHECK(c3_field_story_enter(&s->story,error));
      CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(c3_field_story_sample(&s->story,error));
      CHECK(!chest.hidden&&chest.retained&&chest.active_clip==0&&item.hidden);
      CHECK(chest.placement.enabled&&chest.placement.matrix[3]==2&&chest.placement.matrix[11]==3);
      CHECK(fabsf(chest.placement.matrix[0])<1e-6f); /* rotated 90 degrees */
      CHECK(c3_game_state_set_flag(&flagged,0xaf9,1));
      for(unsigned i=0;i<45;++i){CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(c3_field_story_sample(&s->story,error));}
      CHECK(!item.hidden&&item.active_clip==0&&item.clips[0].loop&&item.active_frame>0&&item.placement.matrix[3]==-4);
      CHECK(c3_game_state_set_flag(&flagged,0x8d1,1));
      CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));CHECK(c3_field_story_sample(&s->story,error));
      CHECK(!chest.hidden&&chest.active_clip==2); /* a chest stays, shown open */
      close_scene(s);c3_game_state_free(&flagged);CHECK(!unlink(pack));CHECK(!unlink(treasure));
      free(chest.file_data);free(chest.vertices);free(chest.draw_vertices);free(chest.batches);
      free(item.file_data);free(item.vertices);free(item.draw_vertices);free(item.batches);}
     CHECK(!c3_field_story_bind_doors(NULL,rows,2,door_models,error));
     free(door_model.file_data);free(door_model.vertices);free(door_model.draw_vertices);free(door_model.batches);}
    /* Native 23 writes the partner-present byte; 4C/4D without arguments,
     * 31, 7E, 83, 89, DA, A1 and B4 complete without waiting. */
    memset(code,0,sizeof code);native(code+3,0x4c,0,NULL,1);native(code+3,0x4d,0,NULL,1);native(code+3,0x31,0,NULL,1);
    args[0]=1;native(code+3,0x23,1,args,1);args[0]=1;args[1]=1;native(code+3,0x7e,2,args,1);
    args[0]=29;args[1]=3;args[2]=1;native(code+3,0x83,3,args,1);args[0]=3;args[1]=1000;args[2]=0;native(code+3,0x89,3,args,1);
    args[0]=0xb7;native(code+3,0xda,1,args,1);args[0]=2;args[1]=3;args[2]=1;native(code+3,0xa1,3,args,1);
    native(code+3,0xb4,0,NULL,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(!c3_game_state_partner(&game));CHECK(c3_field_story_enter(&s->story,error));
    CHECK(c3_field_story_tick(&s->story,0,0,error));CHECK(!c3_field_story_actor(&s->story,3)->visible&&c3_game_state_partner(&game));
    CHECK(c3_game_state_set_partner(&game,0)&&!c3_game_state_partner(&game));close_scene(s);
    /* 6F uses held movement, with the original inclusive +/-2 dead zone.
     * Dialogue button edges and non-directional held buttons do not count. */
    {static const struct {uint16_t held;int x,y,want;} inputs[]={
        {0,0,0,0},{0,2,-2,0},{0x100,0,0,0},{1,0,0,1},
        {0,3,0,1},{0,-3,0,1},{0,0,3,1},{0,0,-3,1}};
     for(unsigned i=0;i<sizeof inputs/sizeof inputs[0];++i){
        memset(code,0,sizeof code);
        push(code+3,0);push(code+3,0x64);push(code+3,3);
        native(code+3,0x6f,0,NULL,0);call_end(code+3,2,1);
        synthetic_load(s,&game,file,code,0,0,0x1000003);
        c3_field_story_set_move_input(&s->story,inputs[i].held,inputs[i].x,inputs[i].y);
        CHECK(c3_field_story_enter(&s->story,error));
        CHECK(c3_field_story_tick(&s->story,0,0x100,error));
        CHECK(c3_field_story_actor(&s->story,3)->visible==inputs[i].want);close_scene(s);
     }}
    /* D9 (fn_801CADA8) returns the gift service's heroGetPokemon result to
     * the script: here it is native 64's visibility of person 3, so party
     * slot 0 hides it and -1 (a PC box) or -2 (no room) shows it. A build
     * failure reports -2; unbound, D9 returns 1 as before the port. */
    {static const struct {int bound,result,want;unsigned where;} gifts[]={
        {1,0,0,0},{1,-1,1,100},{1,-2,1,0},{1,-3,1,0},{0,0,1,0}};
     for(unsigned i=0;i<sizeof gifts/sizeof gifts[0];++i){
        GiftProbe probe={0,0,gifts[i].result,gifts[i].where};
        memset(code,0,sizeof code);push(code+3,0);push(code+3,0x64);push(code+3,3);
        args[0]=3;native(code+3,0xd9,1,args,0);call_end(code+3,2,1);
        synthetic_load(s,&game,file,code,0,0,0x1000003);
        if(gifts[i].bound)c3_field_story_set_gift_service(&s->story,probe_gift,&probe);
        CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
        CHECK(probe.calls==(unsigned)gifts[i].bound&&(!gifts[i].bound||probe.kind==3));
        CHECK(c3_field_story_actor(&s->story,3)->visible==gifts[i].want);
        close_scene(s);
     }}
    /* DB directly mutates the bag once, including ABI u16 narrowing;
     * unlike 77 it neither opens a message nor waits for a jingle. */
    memset(code,0,sizeof code);args[0]=0x10042;args[1]=0x10003;native(code+3,0xdb,2,args,1);
    args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(!c3_field_story_tick(&s->story,0,0,error)&&strstr(error,"needs the signed item service"));close_scene(s);
    for(int result=-1;result<=2;++result){
        ItemProbe probe={0,0,0,result};synthetic_load(s,&game,file,code,0,0,0x1000003);
        c3_field_story_set_item_change_service(&s->story,probe_item,&probe);CHECK(c3_field_story_enter(&s->story,error));
        CHECK(c3_field_story_tick(&s->story,0,0,error));
        CHECK(probe.calls==1&&probe.item==0x42&&probe.count==3);
        CHECK(!c3_field_story_view(&s->story)->dialogue&&!c3_field_story_actor(&s->story,3)->visible);
        CHECK(c3_field_story_tick(&s->story,1,0,error)&&probe.calls==1);close_scene(s);
    }
    memset(code,0,sizeof code);args[0]=0x42;args[1]=(uint32_t)-65537;native(code+3,0xdb,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);ItemProbe probe={0};
    c3_field_story_set_item_change_service(&s->story,probe_item,&probe);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(c3_field_story_tick(&s->story,0,0,error)&&probe.calls==1&&probe.count==-1&&probe.item==0x42);close_scene(s);
    memset(code,0,sizeof code);args[0]=0x42;args[1]=0;native(code+3,0xdb,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);probe.calls=0;
    c3_field_story_set_item_change_service(&s->story,probe_item,&probe);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(!c3_field_story_tick(&s->story,0,0,error)&&strstr(error,"no defined retail result")&&!probe.calls);close_scene(s);
    memset(code,0,sizeof code);native(code+3,0xdb,1,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);
    c3_field_story_set_item_change_service(&s->story,probe_item,&probe);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(!c3_field_story_tick(&s->story,0,0,error)&&strstr(error,"expects 2 arguments")&&!probe.calls);close_scene(s);
    /* Native 02 needs the bound game RNG and draws twice, low half first. */
    memset(code,0,sizeof code);args[0]=7;native(code+3,0x02,1,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(!c3_field_story_tick(&s->story,0,0,error)&&strstr(error,"needs the game RNG"));close_scene(s);
    synthetic_load(s,&game,file,code,0,0,0x1000003);unsigned draws=0;c3_field_story_set_random(&s->story,counting_random,&draws);
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(draws==2&&!c3_field_story_actor(&s->story,3)->visible);
    /* #108: every field frame that advances time draws once more (the
     * original's per-frame particle draws), so a battle's seed depends on
     * how long the field ran; a zero-length tick draws nothing. */
    for(unsigned i=0;i<3;++i)CHECK(c3_field_story_tick(&s->story,1.0f/30.0f,0,error));
    CHECK(draws==5);CHECK(c3_field_story_tick(&s->story,0,0,error)&&draws==5);close_scene(s);
    memset(code,0,sizeof code);args[0]=0;native(code+3,0x02,1,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);draws=0;c3_field_story_set_random(&s->story,counting_random,&draws);
    CHECK(c3_field_story_enter(&s->story,error));CHECK(!c3_field_story_tick(&s->story,0,0,error)&&strstr(error,"zero limit")&&draws==0);close_scene(s);
    /* Native 66 starts an encounter directly and shares the 98 result path;
     * native 82 waits its substitute two seconds. */
    memset(code,0,sizeof code);args[0]=14;native(code+3,0x66,1,args,1);args[0]=0x3c9;args[1]=0;args[2]=0x7f;native(code+3,0x82,3,args,1);
    args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    for(unsigned i=0;i<10;++i)CHECK(c3_field_story_tick(&s->story,.1f,0x300,error));
    {uint32_t encounter=0;v=c3_field_story_view(&s->story);
     CHECK(v->battle_id==14&&v->blocked[0]&&c3_field_story_battle_pending(&s->story,&encounter)&&encounter==14);
     CHECK(c3_field_story_battle_result(&s->story,2,error)&&!c3_field_story_battle_pending(&s->story,NULL));
     for(unsigned i=0;i<19;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error)&&c3_field_story_actor(&s->story,3)->visible);
     for(unsigned i=0;i<3;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error));
     CHECK(!c3_field_story_actor(&s->story,3)->visible);}
    close_scene(s);
    /* A lost wipeout battle writes flag 0E05 first (fn_8020DAD0); without
     * the flag table the whiteout refuses and the battle stays pending. */
    memset(code,0,sizeof code);args[0]=2;args[1]=3;args[2]=1;native(code+3,0xa1,3,args,1);
    args[0]=14;native(code+3,0x66,1,args,1);args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    for(unsigned i=0;i<10;++i)CHECK(c3_field_story_tick(&s->story,.1f,0x300,error));
    CHECK(c3_field_story_battle_pending(&s->story,NULL));
    CHECK(!c3_field_story_battle_whiteout(&s->story,error)&&strstr(error,"0e05"));
    CHECK(c3_field_story_battle_pending(&s->story,NULL));
    close_scene(s);
    /* cbPoison: a line for each fainted member; the hero stands still until
     * the last is read. With nobody left the party whites out: half the
     * money, the party service, no Hyper Mode, the whiteout point. */
    for(unsigned out=0;out<2;++out){
        static const char lines[2][C3_STORY_POISON_LINE]={"ONE fainted!","TWO fainted!"};
        memset(code,0,sizeof code);args[0]=2;args[1]=3;args[2]=1;native(code+3,0xa1,3,args,1);native(code+3,0x1f,0,args,1);
        C3GameState walk={0};synthetic_game(&walk);C3GameSummary sum;
        CHECK(c3_game_state_summary(&walk,&sum)&&c3_game_state_add_money(&walk,1001-(int64_t)sum.money));
        uint8_t r[0x138];CHECK(c3_game_state_pokemon(&walk,0,r));memset(r+0xe8,0x11,16);r[0xe8]=0;r[0xe9]=0x3e;
        CHECK(c3_game_state_set_pokemon(&walk,0,r));
        synthetic_load(s,&walk,file,code,0,0,0x1000003);c3_field_story_set_party_service(&s->story,heal_restore,NULL);
        CHECK(!c3_field_story_poison(&s->story,lines,1,NULL,error)); /* not walking yet */
        CHECK(c3_field_story_enter(&s->story,error));
        for(unsigned i=0;i<20&&!c3_field_story_view(&s->story)->control;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error));
        v=c3_field_story_view(&s->story);CHECK(v->control);heal_restores=0;s->hero.motion=1;
        CHECK(!c3_field_story_poison(&s->story,lines,0,NULL,error)&&!c3_field_story_poison(&s->story,lines,7,NULL,error));
        CHECK(c3_field_story_poison(&s->story,lines,2,out?"WES whited out!":NULL,error));
        CHECK(!v->control&&v->dialogue&&v->message_id==0x444e&&!strcmp(v->message,"ONE fainted!")&&!s->hero.motion);
        for(unsigned i=0;i<5;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error)&&!v->control);
        CHECK(!strcmp(v->message,"ONE fainted!"));
        CHECK(c3_field_story_tick(&s->story,.2f,0x100,error)&&v->dialogue&&!strcmp(v->message,"TWO fainted!"));
        CHECK(c3_field_story_tick(&s->story,.2f,0x100,error));
        if(out){
            CHECK(v->dialogue&&v->message_id==0x444f&&!strcmp(v->message,"WES whited out!"));
            CHECK(c3_game_state_summary(&walk,&sum)&&sum.money==1001&&!heal_restores);
            CHECK(c3_field_story_tick(&s->story,.2f,0x100,error));
        }
        CHECK(!v->dialogue&&heal_restores==(int)out&&c3_game_state_summary(&walk,&sum)&&sum.money==(out?501u:1001u));
        CHECK(c3_game_state_pokemon(&walk,0,r)&&r[0xe9]==(out?0:0x3e)&&r[0xef]==0x11&&r[0xf0]==(out?0:0x11)&&r[0xf6]==0x11);
        for(unsigned i=0;i<30&&!v->next_floor;++i)CHECK(c3_field_story_tick(&s->story,.1f,0,error));
        CHECK(v->next_floor==(out?2u:0u)&&v->control==!out);
        if(out)CHECK(v->next_spawn==1);
        close_scene(s);c3_game_state_free(&walk);
    }
    {uint32_t floor=0,previous=9;uint8_t spawn=9;
     CHECK(c3_game_state_save_point(&game,&floor,&previous,&spawn)&&floor==1&&previous==0&&spawn==0);
     CHECK(c3_game_state_set_floor(&game,5,1,2));
     CHECK(c3_game_state_save_point(&game,&floor,NULL,NULL)&&floor==1);}
    CHECK(c3_game_state_set_floor(&game,2,1,1));
    /* heroMoveAddAutoEvent (native 22): the queued script starts with its
     * four arguments once the hero is free, on the floor that queued it
     * (here it clears the fade at once: effect 3, no duration)... */
    memset(code,0,sizeof code);
    {uint32_t q[5]={0x1000005,7,8,9,10};native(code+3,0x22,5,q,1);}
    native(code+3,0x1f,0,args,1);
    {uint32_t f[2]={3,0};native(code+5,0x1c,2,f,1);}
    synthetic_load_at(s,&game,file,code,0,0,0x1000003,2);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(c3_field_story_tick(&s->story,0,0,error));
    for(unsigned i=0;i<20&&c3_field_story_view(&s->story)->fade!=0;++i)CHECK(c3_field_story_tick(&s->story,1.0f/60.0f,0,error));
    {uint32_t out[5]={0};CHECK(c3_field_story_view(&s->story)->fade==0&&!c3_field_story_pending_auto_event(&s->story,out));}
    close_scene(s);
    /* ...and, handed over by the scene, on the floor a door links to. */
    memset(code,0,sizeof code);native(code+3,0x1f,0,args,1);
    {uint32_t f[2]={3,0};native(code+5,0x1c,2,f,1);}
    synthetic_load_at(s,&game,file,code,0,0,0x1000003,2);
    {uint32_t in[5]={0x1000005,1,2,3,4},out[5]={0};c3_field_story_set_auto_event(&s->story,in);
     CHECK(c3_field_story_pending_auto_event(&s->story,out)&&out[0]==0x1000005&&out[4]==4);}
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(c3_field_story_view(&s->story)->fade==1);
    for(unsigned i=0;i<20&&c3_field_story_view(&s->story)->fade!=0;++i)CHECK(c3_field_story_tick(&s->story,1.0f/60.0f,0,error));
    CHECK(c3_field_story_view(&s->story)->fade==0);close_scene(s);
    CHECK(c3_game_state_set_floor(&game,1,0,0));
    free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!rmdir(directory));
    printf("field-story synthetic regressions: %u checks passed\n",checks);
}
/* Original flag metadata is needed to exercise BB's paired BC setter and
 * prove the returned value reaches its script caller, rather than merely
 * accepting the native. Uses synthetic bytecode with the real game pack. */
static void premium_regressions(const char *prepared)
{
    char directory[]="/tmp/c3-premium-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"premium.c3s");
    C3GameState game={0};CHECK(c3_game_state_new(&game,"WES",7,prepared,error));
    Scene *s=calloc(1,sizeof(*s));CHECK(s);
    for(unsigned premium=0;premium<=1;++premium){
        Program code[8]={0};uint32_t args[1]={premium};native(code+3,0xbc,1,args,1);
        /* actorSetVisible(3, scriptGetPremium()). */
        push(code+3,0);push(code+3,0x64);push(code+3,3);
        native(code+3,0xbb,0,NULL,0);call_end(code+3,2,1);
        synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
        CHECK(c3_field_story_tick(&s->story,0,0,error));
        CHECK(flag(&game,0xa9e)==premium&&c3_field_story_actor(&s->story,3)->visible==(int)premium);close_scene(s);
    }
    {   /* B7 scriptAddPremium adds to the pool and returns the new total:
         * BC(1200), then actorSetVisible(3, B7(-1200)) reads 0 with the pool
         * emptied; a second run adds 345 to a 32-bit pool of 70000. */
        static const struct {uint32_t start,delta,total;} runs[]={{1200,(uint32_t)-1200,0},{70000,345,70345}};
        for(unsigned r=0;r<2;++r){
            Program code[8]={0};uint32_t args[1]={runs[r].start};native(code+3,0xbc,1,args,1);
            push(code+3,0);push(code+3,0x64);push(code+3,3);
            args[0]=runs[r].delta;native(code+3,0xb7,1,args,0);call_end(code+3,2,1);
            synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
            CHECK(c3_field_story_tick(&s->story,0,0,error));
            CHECK(flag(&game,0xa9e)==runs[r].total&&(c3_field_story_actor(&s->story,3)->visible!=0)==(runs[r].total!=0));close_scene(s);
        }
    }
    free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!rmdir(directory));
    puts("premium native BC/BB original flag roundtrip passed");
}
/* Poke Coupon natives (field_range_801CA7EC.c): B9 sets the coupons, BA
 * scriptAddPokecoupon adds (coupons and lifetime total) or takes (coupons
 * only) and returns the new count, B8 reads it. The Mt. Battle rest-room
 * attendant (f04d function 6, pc 091F) runs BA(0x64). Each value reaches the
 * script as actorSetVisible(3, value), so the script's own value is seen. */
static void coupon_regressions(void)
{
    char directory[]="/tmp/c3-field-story-coupon-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"unit.c3s");
    C3GameState game={0};synthetic_game(&game);Scene *s=calloc(1,sizeof(*s));CHECK(s);
    uint32_t total=0;
    CHECK(c3_game_state_coupons(&game,&total)==0&&total==0);
    static const struct {uint32_t set;int32_t delta;uint32_t coupons,total;} runs[]={
        {0,0x64,0x64,0x64},            /* the rest-room prize */
        {50,-50,0,0x64},               /* spending leaves the total */
        {9999990,0x64,9999999,0xc8},   /* the coupons stop at 9,999,999 */
        {10,-25,0,0xc8},               /* and never go below 0 */
    };
    for(unsigned r=0;r<sizeof runs/sizeof runs[0];++r){
        Program code[8]={0};uint32_t args[1]={runs[r].set};native(code+3,0xb9,1,args,1);
        push(code+3,0);push(code+3,0x64);push(code+3,3);
        args[0]=(uint32_t)runs[r].delta;native(code+3,0xba,1,args,0);call_end(code+3,2,1);
        synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
        CHECK(c3_field_story_tick(&s->story,0,0,error));
        CHECK(c3_game_state_coupons(&game,&total)==runs[r].coupons&&total==runs[r].total);
        CHECK((c3_field_story_actor(&s->story,3)->visible!=0)==(runs[r].coupons!=0));
        close_scene(s);
    }
    for(unsigned have=0;have<=1;++have){ /* B8 returns the coupons */
        Program code[8]={0};CHECK(c3_game_state_set_coupons(&game,(int32_t)have*7));
        push(code+3,0);push(code+3,0x64);push(code+3,3);
        native(code+3,0xb8,0,NULL,0);call_end(code+3,2,1);
        synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
        CHECK(c3_field_story_tick(&s->story,0,0,error));
        CHECK(c3_field_story_actor(&s->story,3)->visible==(int)have);close_scene(s);
    }
    free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!rmdir(directory));
    puts("coupon natives B8/B9/BA passed");
}
/* Native CC (fn_801C8688): three disc items name grid species, then floor
 * 0x387 runs and CC answers 1 only for its result 0. The script hides actor
 * 3 (native 64), then passes CC's value as its visibility, so the script's
 * own branch value is observed. */
static void dna_cc_program(Program *code,uint32_t a,uint32_t b,uint32_t c)
{
    memset(code,0,8*sizeof *code);Program *p=code+3;
    uint32_t hide[2]={3,0},discs[3]={a,b,c};
    native(p,0x64,2,hide,1);
    push(p,0);push(p,0x64);push(p,3);native(p,0xcc,3,discs,0);call_end(p,2,1);
}
static int dna_visible(Scene *s){return c3_field_story_actor(&s->story,3)->visible;}
static void dna_regressions(void)
{
    char directory[]="/tmp/c3-field-story-dna-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"unit.c3s");
    C3GameState game={0};synthetic_game(&game);Scene *s=calloc(1,sizeof(*s));CHECK(s);
    Program code[8];
    /* Without the puzzle floor (assets absent) CC keeps the recorded
     * temporary solve: 1, no wait. */
    dna_cc_program(code,0x200,0x202,0x205);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(c3_field_story_view(&s->story)->menu_floor==0&&dna_visible(s));
    CHECK(!c3_field_story_dna_result(&s->story,0,error)&&strstr(error,"No DNA puzzle"));close_scene(s);
    /* Enabled: the script waits on floor 0x387 with the discs' species
     * (0x204/0x205 are one species pair) until the scene reports. */
    static const int results[3]={0,1,2};static const int answers[3]={1,0,0};
    for(unsigned r=0;r<3;++r){
        synthetic_load(s,&game,file,code,0,0,0x1000003);c3_field_story_enable_menu_floor(&s->story,0x387,1);
        CHECK(c3_field_story_enter(&s->story,error));
        for(unsigned i=0;i<4;++i)CHECK(c3_field_story_tick(&s->story,1.0f/60.0f,0,error));
        const C3FieldStoryView *v=c3_field_story_view(&s->story);
        CHECK(v->menu_floor==0x387&&v->dna_species[0]==0x99&&v->dna_species[1]==0x9c&&v->dna_species[2]==0x9f);
        CHECK(!dna_visible(s)&&!v->control);
        /* The PC's menu-floor return is not the puzzle's answer path. */
        CHECK(!c3_field_story_menu_floor_done(&s->story,error)&&strstr(error,"DNA puzzle"));
        CHECK(!c3_field_story_dna_result(&s->story,3,error)&&strstr(error,"Invalid DNA"));
        CHECK(!c3_field_story_dna_result(&s->story,-1,error));
        CHECK(v->menu_floor==0x387);
        CHECK(c3_field_story_dna_result(&s->story,results[r],error));
        CHECK(v->menu_floor==0&&!v->dna_species[0]);
        CHECK(c3_field_story_tick(&s->story,1.0f/60.0f,0,error));
        CHECK(dna_visible(s)==answers[r]);
        CHECK(!c3_field_story_dna_result(&s->story,0,error));close_scene(s);
    }
    /* A disc outside 0x200-0x211 is gbaConvCheckIds result 2: CC is 0 and
     * floor 0x387 is never pushed, even when the scene could run it. */
    dna_cc_program(code,0x200,0x42,0x204);
    synthetic_load(s,&game,file,code,0,0,0x1000003);c3_field_story_enable_menu_floor(&s->story,0x387,1);
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(c3_field_story_view(&s->story)->menu_floor==0&&!dna_visible(s));close_scene(s);
    /* Every disc pair maps to its grid species (the retail check tests
     * membership only, so a one-species triple still reaches the puzzle). */
    static const uint16_t species[9]={0x99,0x9c,0x9f,0xb9,0xc8,0x11f,0xf3,0xf4,0xf5};
    for(uint32_t item=0x200;item<=0x211;++item){
        dna_cc_program(code,item,item,item);
        synthetic_load(s,&game,file,code,0,0,0x1000003);c3_field_story_enable_menu_floor(&s->story,0x387,1);
        CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
        CHECK(c3_field_story_view(&s->story)->menu_floor==0x387);
        CHECK(c3_field_story_view(&s->story)->dna_species[1]==species[(item-0x200)/2]);
        CHECK(c3_field_story_dna_result(&s->story,0,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
        CHECK(dna_visible(s));close_scene(s);
    }
    free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!rmdir(directory));
    puts("field-story DNA puzzle handoff regressions passed");
}
/* Native AD (mailMainSendByScrpt) adds each mail once, unread, and counts
 * the deliveries in view.mail_received so the scene starts the new-mail
 * alert; a repeated mail neither re-adds nor re-alerts. */
static void mail_regressions(void)
{
    char directory[]="/tmp/c3-field-story-mail-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"unit.c3s");
    C3GameState game={0};synthetic_game(&game);Scene *s=calloc(1,sizeof(*s));CHECK(s);
    Program code[8];memset(code,0,sizeof code);
    uint32_t args[1];
    args[0]=15;native(code+3,0xad,1,args,1);args[0]=15;native(code+3,0xad,1,args,1);args[0]=23;native(code+3,0xad,1,args,1);
    unsigned before=0;CHECK(c3_game_state_mail_count(&game,&before));
    synthetic_load(s,&game,file,code,0,0,0x1000003);
    CHECK(c3_field_story_view(&s->story)->mail_received==0);
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(c3_field_story_view(&s->story)->mail_received==2);
    unsigned count=0;CHECK(c3_game_state_mail_count(&game,&count)&&count==before+2);
    C3GameMail mail;
    CHECK(c3_game_state_mail(&game,before,&mail)&&mail.id==15&&!mail.read);
    CHECK(c3_game_state_mail(&game,before+1,&mail)&&mail.id==23&&!mail.read);
    close_scene(s);
    /* Mail already in the mailbox (a later floor) is not delivered again. */
    synthetic_load(s,&game,file,code,0,0,0x1000003);
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    CHECK(c3_field_story_view(&s->story)->mail_received==0);
    CHECK(c3_game_state_mail_count(&game,&count)&&count==before+2);close_scene(s);
    /* An ID outside the 512-entry mailbox fails the script. */
    memset(code,0,sizeof code);args[0]=512;native(code+3,0xad,1,args,1);
    synthetic_load(s,&game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    CHECK(!c3_field_story_tick(&s->story,0,0,error)&&strstr(error,"cannot be delivered"));close_scene(s);
    free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!rmdir(directory));
    puts("field-story mail delivery regressions passed");
}
/* The pause menu the player opens (fn_8000D710 mode 0): the windmill's
 * generator surfaces (kind 4) register the GEAR with native 11 only when
 * the hero is at them; using it queues its script for after the menu, and
 * closing the menu empties the list. */
/* Native C5 (fn_801C9B6C -> floorEventCtrlElevator): the Pyrite Building
 * arrival script attaches Wes to the cabin part (0x24) and rides travel
 * clip A, waits for it (0xC0), then steps out (0x82): open clip, Wes set 5
 * in front of the part and walked to 30 in front, close clip. The cabin
 * part is the pack's retained bone (part_bone_plus_one). Without the cabin
 * model Wes stands at the entrance nearest the elevator's surface. */
static void elevator_regressions(void)
{
    char directory[]="/tmp/c3-field-story-lift-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"unit.c3s");
    C3GameState game={0};synthetic_game(&game);Scene *s=calloc(1,sizeof(*s));CHECK(s);
    Program code[8];memset(code,0,sizeof code);
    uint32_t args[4]={1,140,0x24,1};native(code+3,0xc5,4,args,1);
    args[2]=0xc0;native(code+3,0xc5,4,args,1);args[2]=0x82;native(code+3,0xc5,4,args,1);
    args[0]=3;args[1]=0;native(code+3,0x64,2,args,1);
    C3AreaDoor row={.index=140,.door_type=2,.part_index=1,.part_bone_plus_one=1,.open_anim=0,.close_anim=1,
                    .open_end_anim=-1,.close_end_anim=-1,.alternate_a=3,.alternate_b=2,.collision_id=-1,.resource=1};
    C3Title cabin={0};synthetic_model(&cabin);
    for(unsigned c=0;c<4;++c)cabin.clips[c].loop=0;
    /* The cabin part: x 2, rising z -10 + frame/10 over each clip. */
    for(unsigned i=0;i<31;++i){uint8_t *frame=cabin.file_data+i*cabin.frame_bytes;
        le32(frame+3*4,bits(2));le32(frame+11*4,bits(-10+.1f*(float)i));}
    C3Title *models[1]={&cabin};
    synthetic_load(s,&game,file,code,0,0,0x1000003);
    /* Floor under the hall in front of the cabin (z -5..40). */
    s->map.walk_count=2;s->map.walk=calloc(2,sizeof(*s->map.walk));CHECK(s->map.walk);
    {const float a[9]={-50,0,-5,50,0,-5,50,0,40},b[9]={-50,0,-5,50,0,40,-50,0,40};
     memcpy(s->map.walk[0].vertices,a,sizeof a);memcpy(s->map.walk[1].vertices,b,sizeof b);
     s->map.walk[0].normal[1]=s->map.walk[1].normal[1]=1;s->map.object_count=1;}
    CHECK(c3_field_story_bind_doors(&s->story,&row,1,models,error));
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    const C3StoryDoor *door=c3_field_story_door(&s->story,0);
    CHECK(door->clip==3&&door->playing&&fabsf(s->hero.position[0]-2)<1e-4f&&fabsf(s->hero.position[2]+10)<1e-4f);
    CHECK(c3_field_story_tick(&s->story,.5f,0,error));
    CHECK(fabsf(s->hero.position[2]+8.5f)<1e-3f&&!c3_field_story_view(&s->story)->control); /* riding */
    unsigned steps=0;
    for(;steps<4000&&c3_field_story_actor(&s->story,3)->visible;++steps)CHECK(c3_field_story_tick(&s->story,.05f,0,error));
    CHECK(steps<4000);
    /* Stepped out from the open clip's last part position (z -7): 30 in front. */
    CHECK(fabsf(s->hero.position[0]-2)<1e-3f&&fabsf(s->hero.position[2]-23)<1e-2f);
    CHECK(door->clip==1&&!door->playing);
    close_scene(s);
    /* No cabin model: the attach and travel return -1, and stepping out
     * puts Wes at the entrance nearest the surface that calls row 140
     * (common script 05960006), facing that entrance's way. */
    C3Title *none[1]={NULL};
    synthetic_load(s,&game,file,code,0,0,0x1000003);
    s->map.spawn_count=2;s->map.spawns=calloc(2,sizeof(*s->map.spawns));
    s->area.transition_count=1;s->area.transitions=calloc(1,sizeof(*s->area.transitions));
    s->area.link_count=1;s->area.links=calloc(1,sizeof(*s->area.links));
    CHECK(s->map.spawns&&s->area.transitions&&s->area.links);
    s->map.spawns[1].position[0]=7;s->map.spawns[1].position[2]=9;s->map.spawns[1].yaw=1.5f;
    {const float v[9]={6,0,11,8,0,11,7,1,11};memcpy(s->area.transitions[0].vertices,v,sizeof v);}
    s->area.transitions[0].source_id=4;
    s->area.links[0]=(C3AreaLink){.kind=2,.source_id=4,.script=0x05960006u,.args={140,0x19,0,0}};
    CHECK(c3_field_story_bind_doors(&s->story,&row,1,none,error));
    CHECK(c3_field_story_enter(&s->story,error));
    for(steps=0;steps<400&&c3_field_story_actor(&s->story,3)->visible;++steps)CHECK(c3_field_story_tick(&s->story,.05f,0,error));
    CHECK(steps<400&&s->hero.position[0]==7&&s->hero.position[2]==9&&s->hero.yaw==1.5f);
    close_scene(s);
    /* The cabin model is there but 30 in front of its part has no floor
     * (Pyrite 3F): the same entrance fallback. */
    synthetic_load(s,&game,file,code,0,0,0x1000003);
    s->map.spawn_count=2;s->map.spawns=calloc(2,sizeof(*s->map.spawns));
    s->area.transition_count=1;s->area.transitions=calloc(1,sizeof(*s->area.transitions));
    s->area.link_count=1;s->area.links=calloc(1,sizeof(*s->area.links));
    CHECK(s->map.spawns&&s->area.transitions&&s->area.links);
    s->map.spawns[1].position[0]=7;s->map.spawns[1].position[2]=9;s->map.spawns[1].yaw=1.5f;
    {const float v[9]={6,0,11,8,0,11,7,1,11};memcpy(s->area.transitions[0].vertices,v,sizeof v);}
    s->area.transitions[0].source_id=4;
    s->area.links[0]=(C3AreaLink){.kind=2,.source_id=4,.script=0x05960006u,.args={140,0x19,0,0}};
    CHECK(c3_field_story_bind_doors(&s->story,&row,1,models,error));
    CHECK(c3_field_story_enter(&s->story,error));
    for(steps=0;steps<400&&c3_field_story_actor(&s->story,3)->visible;++steps)CHECK(c3_field_story_tick(&s->story,.05f,0,error));
    CHECK(steps<400&&s->hero.position[0]==7&&s->hero.position[2]==9);
    close_scene(s);free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!rmdir(directory));
    puts("field-story elevator regressions passed");
}
/* A sight trainer walking up to Wes (Pyrite Cave fn 9-11): heroMoveInitEvent,
 * B1 to 10 source units of (0,100), E8, then 3E waits for the trainer; 64
 * hides it as the test's end marker. Field scale 0.1 as prepared floors. */
static int sight_trainer_scene(Scene *s,C3GameState *game,const char *file,C3Title *rui,int partner,
                               float rui_x,float rui_z)
{
    int waited=0;
    Program code[8];memset(code,0,sizeof code);
    native(code+3,0x20,0,NULL,1);
    uint32_t walk[6]={29,3,0,100,bits(1.0f),1};native(code+3,0xb1,6,walk,1);
    uint32_t who[3]={29,3,1};native(code+3,0xe8,2,who,1);native(code+3,0x3e,3,who,1);
    uint32_t hide[2]={3,0};native(code+3,0x64,2,hide,1);native(code+3,0x21,0,NULL,1);
    CHECK(c3_game_state_set_partner(game,partner));
    synthetic_load(s,game,file,code,0,0,0x1000003);
    s->map.scale=.1f;
    s->map.walk_count=2;s->map.walk=calloc(2,sizeof(*s->map.walk));CHECK(s->map.walk);
    {const float a[9]={-50,0,-50,50,0,-50,50,0,50},b[9]={-50,0,-50,50,0,50,-50,0,50};
     memcpy(s->map.walk[0].vertices,a,sizeof a);memcpy(s->map.walk[1].vertices,b,sizeof b);
     s->map.walk[0].normal[1]=s->map.walk[1].normal[1]=1;s->map.object_count=1;}
    synthetic_model(rui);CHECK(c3_field_story_attach_partner(&s->story,rui,error));
    memset(s->hero.position,0,sizeof s->hero.position);s->hero.yaw=0;
    C3StoryActor *trainer=c3_field_story_actor(&s->story,3);CHECK(trainer&&trainer->visible);
    trainer->pose.position[0]=0;trainer->pose.position[1]=0;trainer->pose.position[2]=-3.0f;trainer->pose.yaw=0;
    C3StoryActor *follower=c3_field_story_person(&s->story,0,101);CHECK(follower&&follower->visible==partner);
    follower->pose.position[0]=rui_x;follower->pose.position[1]=0;follower->pose.position[2]=rui_z;
    memcpy(follower->pose.proposed,follower->pose.position,sizeof follower->pose.position);
    CHECK(c3_field_story_enter(&s->story,error));
    unsigned frames=0;
    for(;frames<600&&trainer->visible;++frames){
        char waits[512];CHECK(c3_field_story_tick(&s->story,1.0f/30.0f,0,error));
        c3_field_story_describe_waits(&s->story,waits,sizeof waits);if(strstr(waits,":aside:"))++waited;
    }
    CHECK(frames<600);return waited;
}
static void step_aside_regressions(void)
{
    char directory[]="/tmp/c3-field-story-aside-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"unit.c3s");
    C3GameState game={0};synthetic_game(&game);Scene *s=calloc(1,sizeof(*s));C3Title rui={0};CHECK(s);
    /* Rui stands in the corridor between Wes (0,0) and the trainer 30 away
     * at z -3. fn_801C7730's first ring (8 around Wes, nearest her first):
     * spot 6 (0,-0.8) lies on the corridor; spot 7 (cos 315, sin 315) x 0.8
     * is clear of it, her walk keeps 4 from Wes and does not cross the
     * Wes-trainer plane. She walks there before the trainer's 3E ends, and
     * the trainer stops 10 source units (B1) in front of Wes. */
    /* The trainer's thread waits in E8 while she walks (fieldWaitPartnerMove). */
    CHECK(sight_trainer_scene(s,&game,file,&rui,1,.1f,-1.2f)>0);
    const C3StoryActor *trainer=c3_field_story_actor(&s->story,3),*follower=c3_field_story_person(&s->story,0,101);
    float spot=.8f*cosf(.78539819f*7);
    CHECK(fabsf(follower->pose.position[0]-spot)<1e-3f&&fabsf(follower->pose.position[2]+spot)<1e-3f);
    CHECK(fabsf(follower->pose.position[0])>.4f); /* more than 4 off the Wes-trainer line */
    float gap=hypotf(trainer->pose.position[0]-s->hero.position[0],trainer->pose.position[2]-s->hero.position[2]);
    CHECK(fabsf(gap-1.0f)<1e-3f&&gap>s->map.radius+.4f&&fabsf(trainer->pose.position[0])<1e-4f);
    CHECK(s->hero.position[0]==0&&s->hero.position[2]==0);
    close_scene(s);c3_title_close(&rui);
    /* Rui behind Wes, away from the trainer: the corridor is clear and she
     * stays where she is; the trainer still stops 10 in front of Wes. */
    memset(&rui,0,sizeof rui);CHECK(!sight_trainer_scene(s,&game,file,&rui,1,.1f,1.2f));
    trainer=c3_field_story_actor(&s->story,3);follower=c3_field_story_person(&s->story,0,101);
    CHECK(follower->pose.position[0]==.1f&&follower->pose.position[2]==1.2f);
    CHECK(fabsf(trainer->pose.position[2]+1.0f)<1e-3f);
    close_scene(s);c3_title_close(&rui);
    /* No partner on the field: E8 returns at once. */
    memset(&rui,0,sizeof rui);CHECK(!sight_trainer_scene(s,&game,file,&rui,0,.1f,-1.2f));
    trainer=c3_field_story_actor(&s->story,3);follower=c3_field_story_person(&s->story,0,101);
    CHECK(follower->pose.position[0]==.1f&&follower->pose.position[2]==-1.2f);
    CHECK(fabsf(trainer->pose.position[2]+1.0f)<1e-3f);
    close_scene(s);c3_title_close(&rui);
    free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!rmdir(directory));
    puts("field-story follower step-aside regressions passed");
}
/* Relic Forest (f027 fn 4/7): native 3D walks Rui (0,101) a few steps and
 * 3E waits. The pack holds PeopleInfo idle, walk, run at clips 0, 1, 2 and
 * source motion 0 (the bind pose) at clip 3: she walks on clip 1 and stops
 * on idle clip 0, never clip 3 (defect #70). */
static void partner_scripted_walk_regressions(void)
{
    char directory[]="/tmp/c3-field-story-rui-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"unit.c3s");
    C3GameState game={0};synthetic_game(&game);Scene *s=calloc(1,sizeof(*s));C3Title rui={0};CHECK(s);
    Program code[8];memset(code,0,sizeof code);
    uint32_t walk[6]={0,101,1,bits(0),0,bits(-5.0f)};native(code+3,0x3d,6,walk,1);
    uint32_t wait[3]={0,101,1};native(code+3,0x3e,3,wait,1);
    uint32_t hide[2]={3,0};native(code+3,0x64,2,hide,1);
    CHECK(c3_game_state_set_partner(&game,1));
    synthetic_load(s,&game,file,code,0,0,0x1000003);s->map.scale=.1f;
    synthetic_model(&rui);CHECK(c3_field_story_attach_partner(&s->story,&rui,error));
    C3StoryActor *follower=c3_field_story_person(&s->story,0,101),*marker=c3_field_story_actor(&s->story,3);
    CHECK(follower&&follower->visible&&marker&&marker->visible);
    memset(follower->pose.position,0,sizeof follower->pose.position);
    memcpy(follower->pose.proposed,follower->pose.position,sizeof follower->pose.position);
    CHECK(c3_field_story_enter(&s->story,error));
    unsigned frames=0,walked=0;
    for(;frames<600&&marker->visible;++frames){
        CHECK(c3_field_story_tick(&s->story,1.0f/30.0f,0,error));
        CHECK(follower->clip!=3);
        if(marker->visible&&fabsf(follower->pose.position[2])>.01f&&fabsf(follower->pose.position[2]+.5f)>1e-4f){
            CHECK(follower->clip==1);++walked;}
    }
    CHECK(frames<600&&walked>0);
    CHECK(fabsf(follower->pose.position[2]+.5f)<1e-4f&&follower->clip==0&&follower->loop);
    close_scene(s);c3_title_close(&rui);free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!rmdir(directory));
    puts("field-story partner scripted walk regressions passed");
}
static void pause_menu_regressions(void)
{
    char directory[]="/tmp/c3-field-story-pause-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"unit.c3s");
    C3GameState game={0};synthetic_game(&game);Scene *s=calloc(1,sizeof(*s));CHECK(s);
    Program code[8];memset(code,0,sizeof code);
    /* #40: two surfaces register the same item; the menu lists it once. */
    uint32_t args[2]={532,0x1000005};native(code+4,0x11,2,args,1);native(code+4,0x11,2,args,1);
    args[0]=15;native(code+5,0xad,1,args,1);
    synthetic_load(s,&game,file,code,0,0,0);
    s->area.interaction_count=1;s->area.interactions=calloc(1,sizeof(*s->area.interactions));
    s->area.link_count=1;s->area.links=calloc(1,sizeof(*s->area.links));CHECK(s->area.interactions&&s->area.links);
    const float v[9]={.5f,0,0,.5f,1,0,.5f,0,.5f};memcpy(s->area.interactions[0].vertices,v,sizeof v);
    s->area.interactions[0].normal[0]=-1;
    s->area.links[0]=(C3AreaLink){.kind=4,.source_id=0,.script=0x1000004};
    CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
    uint32_t items[8];unsigned before=0,count=0;CHECK(c3_game_state_mail_count(&game,&before));
    s->hero.position[0]=10;CHECK(c3_field_story_pause_menu_open(&s->story,error));
    CHECK(!c3_field_story_item_menu_items(&s->story,items));CHECK(!c3_field_story_pause_menu_use(&s->story,532));
    c3_field_story_pause_menu_close(&s->story);
    s->hero.position[0]=0;CHECK(c3_field_story_pause_menu_open(&s->story,error));
    CHECK(c3_field_story_item_menu_items(&s->story,items)==1&&items[0]==532);
    CHECK(!c3_field_story_pause_menu_use(&s->story,13));CHECK(c3_field_story_pause_menu_use(&s->story,532));
    CHECK(!c3_field_story_item_menu_items(&s->story,items));
    for(unsigned i=0;i<3;++i)CHECK(c3_field_story_tick(&s->story,1.0f/60.0f,0,error));
    CHECK(c3_game_state_mail_count(&game,&count)&&count==before+1);
    /* A menu closed without a use leaves nothing registered for the next. */
    CHECK(c3_field_story_pause_menu_open(&s->story,error));c3_field_story_pause_menu_close(&s->story);
    CHECK(!c3_field_story_pause_menu_use(&s->story,532));
    close_scene(s);free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!rmdir(directory));
    puts("field-story pause menu key item regressions passed");
}
/* Natives D3 (fn_801CA358) and B6 (fn_801C9F5C, the television check's
 * news event): the report each picks from the story flags, the watched
 * flag B6 sets, its 3-second waits and messages, and the entries it shows. */
static void tv_flags(C3GameState *game,const uint32_t *set,unsigned count)
{
    static const uint32_t all[]={0x0ADA,0x0ADB,0x042C,0x0AD3,0x0AD0,0x0ACF,0x0A0F,0x0483,0x042D,0x0A08,0x0A07,0x0A06,0x0A05,0x0890};
    for(unsigned i=0;i<sizeof all/sizeof all[0];++i)CHECK(c3_game_state_set_flag(game,all[i],0));
    for(unsigned i=0;i<count;++i)CHECK(c3_game_state_set_flag(game,set[i],1));
}
/* Runs B6 in the main script; records each entry it selects and each
 * message, pressing A once a message has shown for a while. */
static unsigned tv_news(Scene *s,C3GameState *game,const char *file,uint32_t *entries,uint32_t *messages,unsigned *message_count,float *first_wait)
{
    Program code[8]={0};uint32_t args[1]={1};native(code+3,0xb6,1,args,1);
    synthetic_load(s,game,file,code,0,0,0x1000003);CHECK(c3_field_story_enter(&s->story,error));
    const C3FieldStoryView *v=c3_field_story_view(&s->story);
    unsigned entry_count=0;uint32_t serial=v->tv_serial,shown=0;float elapsed=0;*message_count=0;*first_wait=-1;
    for(unsigned frame=0;frame<900;++frame){
        if(v->tv_serial!=serial){serial=v->tv_serial;CHECK(entry_count<8);entries[entry_count++]=v->tv_entry;}
        uint32_t id=v->dialogue?v->message_id:0;
        if(id&&id!=shown){if(*first_wait<0)*first_wait=elapsed;CHECK(*message_count<8);messages[(*message_count)++]=id;}
        shown=id;
        uint16_t pressed=v->dialogue&&frame%15==14?0x100:0;
        CHECK(c3_field_story_tick(&s->story,1.0f/60.0f,pressed,error));elapsed+=1.0f/60.0f;
    }
    CHECK(!v->dialogue&&!v->message_id&&!v->blocked[0]); /* the event ended (winMsgCloseField) */
    return entry_count;
}
static void tv_regressions(void)
{
    char directory[]="/tmp/c3-field-story-tv-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"unit.c3s");
    static const uint32_t news[]={0x426E,0x426F,0x4270,0x4271,0x4272,0x439D,0x439E,0x439F,0x43A0};
    synthetic_messages=news;synthetic_message_count=sizeof news/sizeof news[0];
    char pack[1024];path(pack,directory,"game.c3g");synthetic_flag_pack(pack);
    C3GameState game={0};synthetic_game_with(&game,pack);Scene *s=calloc(1,sizeof(*s));CHECK(s);
    /* D3 in story order: the first set story flag wins; its watched flag
     * picks the second entry; with none, 0A05 is set and entry 0 shows. */
    static const struct {uint32_t set[3];unsigned count;uint32_t entry;} reports[]={
        {{0},0,0},{{0x0ACF},1,1},{{0x0ACF,0x0A06},2,2},{{0x0AD0},1,3},{{0x0AD0,0x0A07},2,4},
        {{0x0AD3,0x0A08},2,4},{{0x042C},1,3},{{0x042C,0x042D},2,4},{{0x0ADB},1,11},{{0x0ADB,0x0483},2,12},
        {{0x0ADA,0x0A0F},2,12},{{0x0ADA,0x0483},2,11}, /* ADA reads its own watched flag A0F */
        {{0x0ADB,0x0ACF,0x0A06},3,11},                  /* ADB outranks ACF */
        {{0x0AD0,0x0ACF},2,3}};                         /* the save after Silva's rescue */
    for(unsigned r=0;r<sizeof reports/sizeof reports[0];++r){
        Program code[8]={0};native(code+3,0xd3,0,NULL,1);
        tv_flags(&game,reports[r].set,reports[r].count);
        synthetic_load(s,&game,file,code,0,0,0x1000003);
        CHECK(c3_field_story_view(&s->story)->tv_entry==0); /* fn_80117E58 */
        CHECK(c3_field_story_enter(&s->story,error));CHECK(c3_field_story_tick(&s->story,0,0,error));
        const C3FieldStoryView *v=c3_field_story_view(&s->story);
        CHECK(v->tv_entry==reports[r].entry&&v->tv_enabled==(reports[r].entry==0)&&!v->dialogue);
        CHECK(flag(&game,0x0A05)==(reports[r].count==0));
        close_scene(s);
    }
    /* B6 with no report: 0A05, entry 0, 3 seconds, then message 426E. */
    uint32_t entries[8],messages[8];unsigned count;float wait;
    tv_flags(&game,NULL,0);
    unsigned selected=tv_news(s,&game,file,entries,messages,&count,&wait);
    CHECK(selected==0&&c3_field_story_view(&s->story)->tv_entry==0&&count==1&&messages[0]==0x426E);
    CHECK(wait>2.95f&&wait<3.1f&&flag(&game,0x0A05)==1);close_scene(s);
    /* Story flags give modes 1-4 and set their watched flags first, so the
     * report shown is the watched one. */
    static const struct {uint32_t story,watched,entry,message;} modes[]={
        {0x0ACF,0x0A06,2,0x426F},{0x0AD0,0x0A07,4,0x4270},{0x0AD3,0x0A08,4,0x4271},{0x042C,0x042D,4,0x4272}};
    for(unsigned m=0;m<4;++m){
        tv_flags(&game,&modes[m].story,1);
        selected=tv_news(s,&game,file,entries,messages,&count,&wait);
        CHECK(selected==1&&entries[0]==modes[m].entry&&count==1&&messages[0]==modes[m].message);
        CHECK(flag(&game,modes[m].watched)==1&&flag(&game,0x0A05)==0);close_scene(s);
    }
    /* Togetic snagged (Shadow row 0x43, flag 0890): mode 4 with no flag set. */
    {uint32_t set[2]={0x0890,0x0ACF};tv_flags(&game,set,2);}
    selected=tv_news(s,&game,file,entries,messages,&count,&wait);
    CHECK(selected==1&&entries[0]==1&&count==1&&messages[0]==0x4272&&flag(&game,0x0A06)==0);close_scene(s);
    /* The special report (0ADB): 0483, entry 12, 3 seconds, 439D, entry 14,
     * 439E, then fn_801CA358 selects 12 again. 0ADA: 0A0F, 15. */
    {uint32_t set[1]={0x0ADB};tv_flags(&game,set,1);}
    selected=tv_news(s,&game,file,entries,messages,&count,&wait);
    CHECK(selected==3&&entries[0]==12&&entries[1]==14&&entries[2]==12);
    CHECK(count==2&&messages[0]==0x439D&&messages[1]==0x439E&&wait>2.95f&&wait<3.1f);
    CHECK(flag(&game,0x0483)==1&&flag(&game,0x0A05)==0);close_scene(s);
    {uint32_t set[1]={0x0ADA};tv_flags(&game,set,1);}
    selected=tv_news(s,&game,file,entries,messages,&count,&wait);
    CHECK(selected==3&&entries[0]==12&&entries[1]==15&&entries[2]==12);
    CHECK(count==2&&messages[0]==0x439F&&messages[1]==0x43A0&&flag(&game,0x0A0F)==1);close_scene(s);
    synthetic_messages=NULL;synthetic_message_count=0;
    free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!unlink(pack));CHECK(!rmdir(directory));
    puts("field-story television report regressions passed");
}
/* Native AA (fn_80186620) as floor 04C function 27 polls it: Mt. Battle's
 * north door, segment x 7..-7 at z -1643.45 (here z -20, scale 1, radius
 * 0.4). The loop is 1F (one frame, hero ready), AA, and on a touch an
 * event (20, a marker hiding person 3, one frame, 21), as Rui's message
 * is. `words` 7 is the retail seven-word call (no push word), 8 adds
 * `push`. The scene supplies Wes's pad step before each tick and moves
 * him after it only while he has control. */
static void segment_program(Program *p,unsigned base,unsigned words,uint32_t push_word,int event)
{
    const unsigned loop=base+p->size;
    native(p,0x1f,0,NULL,1);
    uint32_t args[8]={0,100,bits(7),bits(-20),bits(-7),bits(-20),bits(.5f),push_word};
    native(p,0xaa,words,args,0);unsigned skip=jump(p,7,0);
    if(event)native(p,0x20,0,NULL,1);
    uint32_t hide[2]={3,0};native(p,0x64,2,hide,1);
    if(event){wait_frames(p,1);native(p,0x21,0,NULL,1);}
    be32(p->data+skip,base+p->size);jump(p,6,loop);
}
static int segment_frame(Scene *s,float dz)
{
    C3StoryActor *marker=c3_field_story_actor(&s->story,3);marker->visible=1;
    const float step[3]={0,0,dz};c3_field_story_set_hero_step(&s->story,step);
    CHECK(c3_field_story_tick(&s->story,1.f/60,0,error));
    if(c3_field_story_view(&s->story)->control)s->hero.position[2]+=dz;
    return !marker->visible; /* touched this frame */
}
static void segment_regressions(void)
{
    char directory[]="/tmp/c3-field-story-segment-XXXXXX",file[1024];CHECK(mkdtemp(directory));path(file,directory,"unit.c3s");
    C3GameState game={0};synthetic_game(&game);Scene *s=calloc(1,sizeof(*s));CHECK(s);
    const float wall=-20,reach=.4f;
    /* Walking north into the door: the touch fires on the step that would
     * enter reach, the event stops Wes outside it, and standing there the
     * loop never fires again (on hardware he had walked into reach and the
     * message repeated forever). */
    {Program code[8]={0};segment_program(code+3,program_base(code,3),7,0,1);
     synthetic_load(s,&game,file,code,0,0,0x1000003);s->hero.position[2]=-18;
     CHECK(c3_field_story_enter(&s->story,error));
     unsigned touches=0,frame;
     for(frame=0;frame<120&&!touches;++frame){touches+=(unsigned)segment_frame(s,-.05f);
        CHECK(s->hero.position[2]-wall>=reach);}
     CHECK(touches==1&&s->hero.position[2]-wall<reach+.05f);
     const float stopped=s->hero.position[2];
     for(frame=0;frame<180;++frame){CHECK(!segment_frame(s,0));CHECK(s->hero.position[2]==stopped);}
     CHECK(c3_field_story_view(&s->story)->control);
     /* Pushing toward the door again touches again, as in retail: heroMoveMain
      * (native 1F) runs after 21 in the same frame, so a stick held as the
      * message closes still takes its one step. */
     for(frame=0,touches=0;frame<10;++frame)touches+=(unsigned)segment_frame(s,-.05f);
     CHECK(touches>=4&&s->hero.position[2]>=stopped-.05f*(float)touches-1e-3f&&s->hero.position[2]>wall);
     /* Walking away frees him, one step per touch while inside reach. */
     unsigned quiet=0;
     for(frame=0;frame<240&&quiet<20;++frame)quiet=segment_frame(s,.05f)?0:quiet+1;
     CHECK(quiet==20&&s->hero.position[2]-wall>=reach);
     for(frame=0;frame<60;++frame)CHECK(!segment_frame(s,0));
     /* The seventh word is the unread float 0.5, not a push: standing
      * inside reach touches without moving Wes. */
     s->hero.position[2]=wall+.3f;segment_frame(s,0);segment_frame(s,0);
     unsigned inside=0;for(frame=0;frame<6;++frame)inside+=(unsigned)segment_frame(s,0);
     CHECK(inside>=2&&s->hero.position[2]==wall+.3f);
     /* The wall is the segment alone (four triangles), not rounded ends:
      * 0.3 beyond its end and 0.2 from its line does not touch, nor a
      * step that stays outside reach. */
     s->hero.position[0]=7.3f;s->hero.position[2]=wall+.2f;
     for(frame=0;frame<6;++frame)CHECK(!segment_frame(s,0));
     s->hero.position[0]=0;s->hero.position[2]=wall+1;
     for(frame=0;frame<4;++frame)CHECK(!segment_frame(s,-.1f));
     close_scene(s);}
    /* The eight-word form with push 1 (floor 04C functions 55/62, floors
     * 4E-5E functions 29/36): Wes is set radius + 0.0001 from the touched
     * wall point and loses one frame of control (heroMoveSetLockFrame). */
    {Program code[8]={0};segment_program(code+3,program_base(code,3),8,1,0);
     synthetic_load(s,&game,file,code,0,0,0x1000003);s->hero.position[2]=wall+.1f;
     CHECK(c3_field_story_enter(&s->story,error));
     int touched=0;for(unsigned frame=0;frame<4&&!touched;++frame)touched=segment_frame(s,0);
     CHECK(touched&&!c3_field_story_view(&s->story)->control);
     CHECK(fabsf(s->hero.position[2]-(wall+reach+.0001f))<1e-4f&&s->hero.position[0]==0);
     CHECK(!segment_frame(s,0)&&c3_field_story_view(&s->story)->control);
     /* A push word of zero (floors 2C, 6B, 71-73) does not push. */
     close_scene(s);memset(code,0,sizeof code);segment_program(code+3,program_base(code,3),8,0,0);
     synthetic_load(s,&game,file,code,0,0,0x1000003);s->hero.position[2]=wall+.1f;
     CHECK(c3_field_story_enter(&s->story,error));
     touched=0;for(unsigned frame=0;frame<4&&!touched;++frame)touched=segment_frame(s,0);
     CHECK(touched&&s->hero.position[2]==wall+.1f);close_scene(s);}
    free(s);c3_game_state_free(&game);CHECK(!unlink(file));CHECK(!rmdir(directory));
}
int main(int argc,char **argv)
{
    synthetic_regressions();
    segment_regressions();
    tv_regressions();
    dna_regressions();
    coupon_regressions();
    mail_regressions();
    pause_menu_regressions();
    elevator_regressions();
    step_aside_regressions();
    partner_scripted_walk_regressions();
    if(argc==3&&!strcmp(argv[1],"--premium")){premium_regressions(argv[2]);return 0;}
    if(argc<2){puts("field-story private integration skipped: supply privately prepared boot directory");return 0;}
    trace=argc>2?fopen(argv[2],"w+"):tmpfile();CHECK(trace!=NULL);
    fprintf(trace,"integration_scope=headless_actual_runtime private_original_data=1 visual_evidence=0 battle_backend=0\n");
    char prepared[1024];path(prepared,argv[1],"newgame.c3g");
    C3GameState game={0};C3GameSummary original;Scene *scene=calloc(1,sizeof(*scene));CHECK(scene!=NULL);
    CHECK(c3_game_state_new(&game,"WES",0x12345678,prepared,error));
    CHECK(c3_game_state_summary(&game,&original)&&original.party_count==2);
    CHECK(original.party[0].level==26&&original.party[1].level==25&&original.money==10000);
    CHECK(flag(&game,0x3db)==0&&flag(&game,0x3dc)==0&&flag(&game,0x3dd)==0&&flag(&game,0x3de)==0);
    /* Explicit audit checkpoint, not a claim that this test played movies. */
    CHECK(c3_game_state_set_flag(&game,0x8d0,1));CHECK(c3_game_state_set_flag(&game,0xaf8,1));
    fprintf(trace,"integration_checkpoint=fresh_after_opening hideout_video_played_by_test=0 arrival_video_played_by_test=0\n");
    load_scene(scene,&game,argv[1],1,0,0);until_control(scene,0);
    CHECK(c3_field_story_actor(&scene->story,2)->visible&&!c3_field_story_actor(&scene->story,3)->visible);
    CHECK(flag(&game,0x3dc)==0&&flag(&game,0x3de)==0);unchanged_party(&game,&original);
    /* Enter the actual original main-script rectangle before dispatching a
     * doorway. This fixture exercises the mandatory scene8 and its concurrent
     * children4..7; it is not a claim of controller-path or visual coverage. */
    scene->hero.position[0]=-2;scene->hero.position[1]=0;scene->hero.position[2]=-1;
    fprintf(trace,"integration_fixture_hero_approach_rectangle x=-2 y=0 z=-1\n");
    unsigned approach_frame;int first_line=0,second_line=0;
    for(approach_frame=0;approach_frame<18000;++approach_frame){
        tick(scene,approach_frame);const C3FieldStoryView *v=c3_field_story_view(&scene->story);
        CHECK(!v->blocked[0]);if(v->message_id==0x515d)first_line=1;if(v->message_id==0x5146)second_line=1;
        if(flag(&game,0x3da)&&v->control)break;
    }
    CHECK(approach_frame<18000&&first_line&&second_line);
    CHECK(!c3_field_story_actor(&scene->story,0)->visible&&!c3_field_story_actor(&scene->story,1)->visible&&!c3_field_story_actor(&scene->story,2)->visible);
    CHECK(!c3_field_object_enabled(&scene->map,10));
    CHECK(logged("id=46 argc=5")&&logged("id=b3 argc=2"));
    fprintf(trace,"integration_approach_scene_complete frames=%u flag03da=1 collision10=disabled passengers_hidden=1\n",approach_frame);
    door(scene,4,2,0);close_scene(scene);
    load_scene(scene,&game,argv[1],2,1,0);until_control(scene,0x426e);
    /* The shop's init script calls cameraSetFloorDefault(68.32, 73.12, -1.0):
     * -1 is the follow camera's Y rotation in radians, not "keep". */
    CHECK(fabsf(scene->map.camera_yaw+1.0f)<1e-6f);
    CHECK(fabsf(scene->map.camera_height-6.832f)<1e-3f&&fabsf(scene->map.camera_distance-7.312f)<1e-3f);
    fprintf(trace,"integration_shop_camera rot_y=%.3f height=%.3f distance=%.3f\n",(double)scene->map.camera_yaw,
            (double)scene->map.camera_height,(double)scene->map.camera_distance);
    shop_walls_hold(scene);
    CHECK(flag(&game,0x3db)==1&&flag(&game,0x3dc)==0&&flag(&game,0x3de)==0);
    C3StoryActor *willie=c3_field_story_actor(&scene->story,4);CHECK(willie&&willie->visible);
    memcpy(scene->hero.position,willie->pose.position,sizeof scene->hero.position);
    scene->hero.position[2]=0;scene->hero.yaw=0;
    fprintf(trace,"integration_fixture_hero_positioned_for_talk actor=4 x=%.3f y=%.3f z=%.3f\n",scene->hero.position[0],scene->hero.position[1],scene->hero.position[2]);
    CHECK(c3_field_story_interact(&scene->story,error));
    until_control(scene,0x514a);
    CHECK(flag(&game,0x3dc)==1&&flag(&game,0x3dd)==0&&flag(&game,0x3de)==0);
    unchanged_party(&game,&original);
    C3GameState restored=save_new_game(&game,prepared);
    close_scene(scene);c3_game_state_free(&game);game=restored;
    C3GameSummary continued;
    CHECK(c3_game_state_summary(&game,&continued));
    CHECK(continued.floor==2&&continued.previous_floor==1&&continued.spawn==0);
    fprintf(trace,"integration_continue_begin floor=%u previous=%u spawn=%u saved_count=%u\n",
            continued.floor,continued.previous_floor,continued.spawn,continued.saved_count);
    /* Rebuild every scene/VM/actor object using the saved floor tuple. No
     * story flags or coordinates are supplied as a replacement for Continue. */
    load_scene(scene,&game,argv[1],continued.floor,continued.previous_floor,continued.spawn);
    unsigned continue_frame;
    for(continue_frame=0;continue_frame<12000;++continue_frame){
        const C3FieldStoryView *v=c3_field_story_view(&scene->story);
        /* Original init still configures the TV texture on every visit;
         * the persisted flag must suppress the introductory news message. */
        CHECK(!v->blocked[0]&&v->message_id!=0x426e);
        if(v->control)break;
        tick(scene,continue_frame);
    }
    CHECK(continue_frame<12000);
    CHECK(flag(&game,0x3db)==1&&flag(&game,0x3dc)==1&&flag(&game,0x3dd)==0&&flag(&game,0x3de)==0);
    C3GameSummary resumed;
    CHECK(c3_game_state_summary(&game,&resumed));
    CHECK(resumed.floor==continued.floor&&resumed.previous_floor==continued.previous_floor&&resumed.spawn==continued.spawn&&resumed.saved_count==continued.saved_count);
    unchanged_party(&game,&original);
    fprintf(trace,"integration_continue_rebuilt_shop=1 control_frames=%u news_message_repeated=0 checkpoint_fields_preserved=1\n",continue_frame);
    door(scene,2,1,1);close_scene(scene);
    load_scene(scene,&game,argv[1],1,2,1);
    unsigned frame;
    for(frame=0;frame<18000&&!c3_field_story_view(&scene->story)->battle_id;++frame)tick(scene,frame);
    const C3FieldStoryView *view=c3_field_story_view(&scene->story);
    CHECK(frame<18000&&view->battle_id==10&&view->blocked[0]&&!view->control);
    CHECK(logged("story_battle_snapshot encounter=10 player_party=2 status=waiting_backend save_unchanged=1"));
    CHECK(logged("story_battle encounter=10 status=waiting_backend result_written=0"));
    CHECK(flag(&game,0x3dd)==1&&flag(&game,0x3de)==0);unchanged_party(&game,&original);
    for(frame=0;frame<120;++frame)CHECK(c3_field_story_tick(&scene->story,1.0f/60.0f,0x300,error));
    CHECK(c3_field_story_view(&scene->story)->battle_id==10&&!c3_field_story_view(&scene->story)->control);
    CHECK(flag(&game,0x3de)==0);unchanged_party(&game,&original);
    fprintf(trace,"integration_boundary encounter=10 native98_pending=1 battle_result_supplied=0 victory_flag03DE=0\n");
    /* The battle scene reports the original fight result. Only then does the
     * original script continue: it reads native 67, shows Willie's message
     * and writes its own flags, including Phenac's world-map unlock 03DF. */
    {uint32_t encounter=0;int general;
     CHECK(c3_field_story_battle_pending(&scene->story,&encounter)&&encounter==10);
     CHECK(!c3_field_story_battle_result(&scene->story,0,error));
     CHECK(c3_field_story_battle_pending(&scene->story,NULL)&&flag(&game,0x3de)==0);
     /* A battle the scene cannot play is refused, never won: native 98
      * keeps waiting, the view names the encounter, no flag is written. */
     CHECK(c3_field_story_battle_refuse(&scene->story,"test refusal",error));
     CHECK(c3_field_story_battle_pending(&scene->story,NULL)&&c3_field_story_view(&scene->story)->battle_refused==10);
     CHECK(strstr(c3_field_story_view(&scene->story)->blocked,"Battle 10 cannot be played")!=NULL);
     for(frame=0;frame<120;++frame)CHECK(c3_field_story_tick(&scene->story,1.0f/60.0f,0x100,error));
     CHECK(c3_field_story_battle_pending(&scene->story,NULL)&&flag(&game,0x3de)==0);unchanged_party(&game,&original);
     CHECK(logged("story_battle_refused encounter=10 reason=\"test refusal\" result_written=0 native98_waiting=1"));
     /* The field plays encounter 10 on the general battle engine like every
      * story battle (field_scene.c play_story_battle; tests/route_battles.c
      * headless). With C3_ROUTE_BATTLES=<battles.c3x> the battle is played
      * and c3_battle_story_apply writes EXP, prize money and HP/PP back and
      * resumes native 98 with the real result; without a pack the result
      * ID 2 is reported instead and the party stays unchanged. */
     char problem[256]="";
     CHECK(route_battles_open(problem,sizeof problem));
     general=route_battles_enabled();
     CHECK(route_battle_play(&scene->story,&game,1,2,trace,"integration_general_battle",problem,sizeof problem));
     if(general){
         CHECK(route_battles_was_played(10));
         CHECK(logged("integration_general_battle floor=001 encounter=10 played=1 trainer=\"RIDER WILLIE\""));
     }
     CHECK(!c3_field_story_view(&scene->story)->battle_refused);
     CHECK(!c3_field_story_battle_pending(&scene->story,NULL));
     CHECK(!c3_field_story_battle_result(&scene->story,2,error));
     CHECK(!c3_field_story_view(&scene->story)->blocked[0]&&!c3_field_story_view(&scene->story)->battle_id);
     until_control(scene,0x5145);
     CHECK(logged("story_battle_result encounter=10 result=2 native98_resumed=1"));
     CHECK(logged("id=67 argc=0"));
     CHECK(flag(&game,0x3dd)==1&&flag(&game,0x3de)==1&&flag(&game,0xa5a)==1&&flag(&game,0x3df)==1);
     if(general)battle_writeback(&game,&original);else unchanged_party(&game,&original);
     for(frame=0;frame<600;++frame)tick(scene,frame);
     CHECK(c3_field_story_view(&scene->story)->control&&!c3_field_story_view(&scene->story)->battle_id);
     CHECK(!c3_field_story_battle_pending(&scene->story,NULL));
     fprintf(trace,"integration_post_battle result=2 flags03DE_0A5A_03DF=1 control=1 challenge_repeated=0 general_engine=%d\n",general);
     CHECK(route_battles_close(trace)==0);}
    /* Leaving by the original exit surface 0 runs common script 05960004
     * with floor 0x38E (the world map). It is refused without a floor
     * predicate and requested with entrance 0 once the scene accepts it. */
    c3_field_story_set_floor_support(&scene->story,accept_world_map);
    door(scene,0,0x38e,0);
    fprintf(trace,"integration_world_map_request floor=038e spawn=0\n");
    close_scene(scene);free(scene);c3_game_state_free(&game);
    fprintf(trace,"integration_complete checks=%u\n",checks);
    if(argc<=2){char buffer[4096];size_t size;rewind(trace);
        while((size=fread(buffer,1,sizeof buffer,trace)))CHECK(fwrite(buffer,1,size,stdout)==size);
        CHECK(!ferror(trace));}
    CHECK(fclose(trace)==0);
    printf("field-story private integration: %u checks passed; ends after the reported first-battle result\n",checks);return 0;
}
