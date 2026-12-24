#include "colosseum3ds/friendship.h"
#include "colosseum3ds/battle_general.h"
#include "colosseum3ds/heart_gauge.h"
#include "colosseum3ds/shadow_moves.h"
#include "save_codec.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* C3B2 layout (tools/prepare_battle_encounters.py). */
#define HEADER 128u
#define ENTRY 672u
#define MOVE_ROW 56u
#define SPECIES_ROW 284u
#define TYPE_ROW 44u
#define GROWTH_ROW 0x194u
#define TRAINER_MON 80u
#define MAGIC UINT32_C(0x43334742)
#define NO_MON 255u
#define STRUGGLE 165u
#define SHADOW_ROWS 0x61u  /* common_rel 0x1439D8: Shadow data IDs 0..0x60 */
#define SHADOW_ROW 0x38u
#define SIDE0_ROW 580u     /* id, count, trainer 52, kind 12, 6 records, 2 names */
#define AI_ROW 40u         /* FightTrainerAiData */
#define NATURE_ROW 40u     /* PokemonSeikakuData */
#define PART_ROW 12u       /* FightTrainerPokemonPartData +8, WazaTypeRevise */
#define MOVE_KINDS 0x34u   /* move row: up to three kinds of move (1 an attack), 0 none */
#define MOVE_RISK 0x13u
#define SHADOW_RUSH 0x164u

static uint16_t be16(const uint8_t *p){return (uint16_t)((unsigned)p[0]<<8|p[1]);}
static uint32_t be32(const uint8_t *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
static void put16(uint8_t *p,unsigned v){p[0]=(uint8_t)(v>>8);p[1]=(uint8_t)v;}
static void put32(uint8_t *p,uint32_t v){p[0]=(uint8_t)(v>>24);p[1]=(uint8_t)(v>>16);p[2]=(uint8_t)(v>>8);p[3]=(uint8_t)v;}
static int fail(char *e,const char *m){if(e)snprintf(e,C3_GB_ERROR_SIZE,"%s",m);return 0;}

/* ---- pack ---------------------------------------------------------------- */

static const uint8_t *entry(const C3BattlePack *p,uint32_t id)
{return p&&p->bytes&&id<p->encounters?p->bytes+p->entries_at+id*ENTRY:NULL;}
static const uint8_t *move_row(const C3BattlePack *p,uint16_t id)
{return id&&id<p->moves?p->bytes+HEADER+id*MOVE_ROW:NULL;}
static const uint8_t *species_row(const C3BattlePack *p,uint16_t id)
{return id&&id<p->species?p->bytes+p->species_at+id*SPECIES_ROW:NULL;}
static void copy_name(char out[C3_GB_NAME],const uint8_t *in)
{memcpy(out,in,C3_GB_NAME);out[C3_GB_NAME-1]=0;if(!out[0])snprintf(out,C3_GB_NAME,"?");}
/* The side-0 CPU trainer row of an encounter (pack v3), or NULL. */
static const uint8_t *side0_row(const C3BattlePack *p,uint32_t id)
{
    for(uint32_t i=0;p&&p->bytes&&i<p->side0_count;++i){const uint8_t *r=p->bytes+p->side0_at+i*SIDE0_ROW;
        if(be16(r)==id)return r;}
    return NULL;
}

int c3_battle_pack_decode(C3BattlePack *out,const void *bytes,size_t size,char *e)
{
    const uint8_t *p=bytes;uint8_t digest[20];
    if(!out||!p||size<HEADER||size>8u*1024u*1024u)return fail(e,"Invalid story-battle pack size.");
    C3BattlePack k={0};
    k.encounters=be32(p+12);k.moves=be32(p+16);k.species=be32(p+20);k.types=be32(p+24);k.growth=be32(p+28);
    k.species_at=be32(p+112);k.types_at=be32(p+116);k.growth_at=be32(p+120);k.entries_at=be32(p+124);
    unsigned version=size>=8?be32(p+4):0;
    if(memcmp(p,"C3B2",4)||version<1||version>3||be32(p+8)!=size||!k.encounters||k.encounters>4096||
       k.moves<STRUGGLE+1||k.moves>1024||k.species<2||k.species>1024||k.types!=18||k.growth!=8)
        return fail(e,"Unsupported story-battle pack header.");
    k.names_at=k.entries_at+k.encounters*ENTRY;
    k.shadow_at=version>=2?k.names_at+(k.species+k.moves+2u*k.encounters)*C3_GB_NAME:0;
    if(version==3){uint64_t at=(uint64_t)k.shadow_at+SHADOW_ROWS*SHADOW_ROW;
        if(at+4u>size)return fail(e,"Story-battle pack sections do not match its size.");
        k.side0_at=(uint32_t)at+4u;k.side0_count=be32(p+at);
        if(k.side0_count>k.encounters)return fail(e,"Story-battle pack sections do not match its size.");
        at=(uint64_t)k.side0_at+(uint64_t)k.side0_count*SIDE0_ROW;
        if(at+4u>size)return fail(e,"Story-battle pack sections do not match its size.");
        k.ai_count=be32(p+at);k.ai_at=(uint32_t)at+4u;at+=4u+(uint64_t)k.ai_count*AI_ROW;
        if(k.ai_count>4096||at+4u>size)return fail(e,"Story-battle pack sections do not match its size.");
        k.ai_value_count=be32(p+at);k.ai_value_at=(uint32_t)at+4u;
        if(k.ai_value_count>4096)return fail(e,"Story-battle pack sections do not match its size.");
        at=(uint64_t)k.ai_value_at+4u*(uint64_t)k.ai_value_count;
        if(at+4u>size)return fail(e,"Story-battle pack sections do not match its size.");
        k.nature_count=be32(p+at);k.nature_at=(uint32_t)at+4u;at+=4u+(uint64_t)k.nature_count*NATURE_ROW;
        if(k.nature_count>64||at+4u>size)return fail(e,"Story-battle pack sections do not match its size.");
        k.dp_filter_count=be32(p+at);k.dp_filter_at=(uint32_t)at+4u;
        if(k.dp_filter_count>64)return fail(e,"Story-battle pack sections do not match its size.");
        at=(uint64_t)k.dp_filter_at+k.dp_filter_count+2u;
        if(at+4u<=size){k.part_count=be32(p+at);k.part_at=(uint32_t)at+4u;
            if(!k.part_count||k.part_count>256)return fail(e,"Story-battle pack sections do not match its size.");}}
    if(k.species_at!=HEADER+k.moves*MOVE_ROW||k.types_at!=k.species_at+k.species*SPECIES_ROW||
       k.growth_at!=k.types_at+k.types*TYPE_ROW||k.entries_at!=k.growth_at+k.growth*GROWTH_ROW||
       (uint64_t)k.names_at+(uint64_t)(k.species+k.moves+2u*k.encounters)*C3_GB_NAME+
       (version>=2?SHADOW_ROWS*SHADOW_ROW:0u)+(version==3?20u+(uint64_t)k.side0_count*SIDE0_ROW+(uint64_t)k.ai_count*AI_ROW+4u*(uint64_t)k.ai_value_count+
        (uint64_t)k.nature_count*NATURE_ROW+k.dp_filter_count+2u:0u)+(k.part_count?4u+k.part_count*PART_ROW:0u)!=size)
        return fail(e,"Story-battle pack sections do not match its size.");
    c3_save_codec_sha1(digest,p+HEADER,size-HEADER);
    if(memcmp(digest,p+72,20))return fail(e,"Story-battle pack digest mismatch.");
    for(uint32_t i=0;i<k.encounters;++i){const uint8_t *r=p+k.entries_at+i*ENTRY;
        if(be16(r)!=i||r[2]>C3_GB_PARTY||be16(r+4)>5)return fail(e,"Damaged story-battle encounter index.");}
    for(uint32_t i=0;i<k.side0_count;++i){const uint8_t *r=p+k.side0_at+i*SIDE0_ROW;
        if(be16(r)>=k.encounters||!r[2]||r[2]>C3_GB_PARTY||be16(p+k.entries_at+be16(r)*ENTRY+4))
            return fail(e,"Damaged story-battle side-0 trainer.");}
    k.bytes=malloc(size);if(!k.bytes)return fail(e,"Story-battle pack allocation failed.");
    memcpy(k.bytes,p,size);k.size=size;*out=k;if(e)e[0]=0;return 1;
}
int c3_battle_pack_load(C3BattlePack *out,const char *path,char *e)
{
    if(!out||!path)return fail(e,"Missing story-battle pack path.");
    FILE *f=fopen(path,"rb");if(!f)return fail(e,"Prepare battles.c3x to enable story battles.");
    long n=-1;if(!fseek(f,0,SEEK_END))n=ftell(f);
    if(n<(long)HEADER||n>8L*1024L*1024L||fseek(f,0,SEEK_SET)){fclose(f);return fail(e,"Invalid story-battle pack file.");}
    uint8_t *b=malloc((size_t)n);
    if(!b){fclose(f);return fail(e,"Story-battle pack allocation failed.");}
    size_t got=fread(b,1,(size_t)n,f);int bad=ferror(f);fclose(f);
    int ok=!bad&&got==(size_t)n&&c3_battle_pack_decode(out,b,(size_t)n,e);
    if(!ok&&(bad||got!=(size_t)n))fail(e,"Truncated story-battle pack.");
    free(b);return ok;
}
void c3_battle_pack_free(C3BattlePack *p){if(p){free(p->bytes);memset(p,0,sizeof *p);}}
int c3_battle_pack_set_nature_rates(C3BattlePack *p,const uint8_t *rates,size_t bytes)
{
    if(!p||!rates||!bytes||bytes%2u||bytes>sizeof p->nature_rates)return 0;
    memcpy(p->nature_rates,rates,bytes);p->nature_rate_count=(uint32_t)(bytes/2u);return 1;
}
const char *c3_battle_pack_reason(unsigned r)
{
    static const char *const text[]={"admitted","player side is not the hero alone","more than one opponent trainer",
        "opponent has no Pokemon","unsupported battle type","encounter index out of range"};
    return r<6?text[r]:"unknown";
}
int c3_battle_pack_move_name(const C3BattlePack *p,uint16_t move,char name[C3_GB_NAME])
{
    if(!p||!p->bytes||!name||move>=p->moves)return 0;
    copy_name(name,p->bytes+p->names_at+(p->species+move)*C3_GB_NAME);return 1;
}
int c3_battle_pack_move(const C3BattlePack *p,uint16_t id,C3GeneralMoveInfo *out)
{
    const uint8_t *m=p&&p->bytes&&out?move_row(p,id):NULL;
    if(!m)return 0;
    out->priority=(int8_t)m[0];out->pp=m[1];out->type=m[2];out->range=m[3];out->accuracy=m[4];
    out->power=(int16_t)be16(m+22);out->effect=be16(m+26);return 1;
}
uint16_t c3_battle_pack_species_voice(const C3BattlePack *p,uint16_t species)
{
    const uint8_t *s=p&&p->bytes?species_row(p,species):NULL;
    return s?(uint16_t)be16(s+14):0;
}
int c3_battle_pack_shadow(const C3BattlePack *p,unsigned id,C3ShadowInfo *out)
{
    if(!p||!p->bytes||!p->shadow_at||!out||!id||id>=SHADOW_ROWS)return 0;
    const uint8_t *r=p->bytes+p->shadow_at+id*SHADOW_ROW;
    out->catch_rate=r[0];out->species=be16(r+2);out->gauge=be16(r+8);out->snag_flag=be16(r+0x12);
    return out->species!=0;
}
int c3_battle_pack_info(const C3BattlePack *p,uint32_t id,C3BattleEncounterInfo *out)
{
    const uint8_t *r=entry(p,id);
    if(!r||!out)return 0;
    C3BattleEncounterInfo i={0};
    const uint8_t *enc=r+8,*floor=r+64,*type=r+120,*trainer=r+128,*kind=r+180;
    i.id=(uint16_t)id;i.reason=be16(r+4);i.kind=enc[0];i.wipeout=enc[2];i.floor_data_id=be16(enc+4);
    i.battle_floor=be16(floor+2);i.active_per_side=type[2];i.trainer_id=be16(enc+32);
    i.trainer_kind=be16(trainer+2);i.prize_base=be16(kind);i.party_count=r[2];
    i.bgm=be32(enc+12);if(!i.bgm)i.bgm=be32(floor+12);if(!i.bgm)i.bgm=be32(kind+8);if(!i.bgm)i.bgm=1;
    i.intro_wzx=be32(enc+20);if(!i.intro_wzx)i.intro_wzx=be32(floor+8);
    i.environment_sound=be32(floor+16);i.terrain=floor[0];
    {const uint8_t *k=r+88;i.back_save=k[0];i.use_item=k[4];i.can_run=k[6];i.draws=k[7];i.get_exp=k[8];i.get_money=k[9];
     i.money_pool=k[10];i.critical=k[14];i.soul_dew=k[16];i.friendship=k[11];i.friendship_entry=k[18];i.exp_bonus=k[17];i.partner_aura=k[15];i.hero_steals=k[19];i.hyper_mode=k[22];}
    for(unsigned k=0;k<i.party_count;++k){const uint8_t *m=r+192+k*TRAINER_MON;
        i.species[k]=be16(m+10);i.levels[k]=m[4];i.shadow_count=(uint8_t)(i.shadow_count+(m[3]!=0));}
    const uint8_t *names=p->bytes+p->names_at+(p->species+p->moves+2u*id)*C3_GB_NAME;
    copy_name(i.trainer,names);copy_name(i.title,names+C3_GB_NAME);
    {const uint8_t *s0=side0_row(p,id);
     /* An older pack has no side-0 roster: the encounter stays refused. */
     if(be16(enc+24)!=1||be32(enc+28)!=1){if(!s0&&!i.reason)i.reason=1;}
     if(s0&&!i.reason){i.cpu_side0=1;i.side0_party_count=s0[2];
        copy_name(i.side0_trainer,s0+548);copy_name(i.side0_title,s0+564);}}
    *out=i;return 1;
}

/* ---- Pokemon ------------------------------------------------------------- */

/* Gen-3 nature table: n/5 raises and n%5 lowers Atk, Def, Spe, SpA, SpD. */
static const uint8_t nature_stat[5]={1,2,5,3,4};
static unsigned compute_stat(unsigned stat,unsigned base,unsigned iv,unsigned ev,unsigned level,unsigned nature)
{
    unsigned core=(2u*base+iv+ev/4u)*level/100u;
    if(stat==0)return base==1?1:core+level+10u;
    unsigned v=core+5u;
    if(nature<25&&nature/5!=nature%5){
        if(nature_stat[nature/5]==stat)v=v*110u/100u;
        if(nature_stat[nature%5]==stat)v=v*90u/100u;
    }
    return v;
}
static unsigned move_pp(const C3BattlePack *p,uint16_t id,unsigned ups)
{const uint8_t *m=move_row(p,id);return m?m[1]*(5u+(ups>3?3:ups))/5u:0;}
static void species_fields(const C3BattlePack *p,C3GeneralMon *m)
{
    const uint8_t *s=species_row(p,m->species);
    m->types[0]=s[0x30];m->types[1]=s[0x31];m->growth=s[0];m->base_exp=be16(s+6);
    copy_name(m->name,p->bytes+p->names_at+m->species*C3_GB_NAME);
}
/* pokemonGetTokuseiDataId: PokemonData tokuseiDataId[2] (+0x32); the flag
 * picks the second only when the species has one (pokemonSetTokuseiFlag). */
static uint8_t species_ability(const C3BattlePack *p,uint16_t species,unsigned flag)
{const uint8_t *s=species_row(p,species);return s?s[0x32+(flag&&s[0x33]?1:0)]:0;}
/* The moves just read are the Pokemon's own (pokemonBiosGetPokemonWazaPtr
 * mode 0); c3_general_shadow_moves then decides what each slot shows. */
static void own_moves_from_shown(C3GeneralMon *m)
{
    memcpy(m->own_moves,m->moves,sizeof m->own_moves);memcpy(m->own_pp,m->pp,sizeof m->own_pp);
    memcpy(m->own_pp_max,m->pp_max,sizeof m->own_pp_max);m->hidden=m->mimicked=0;
}
/* A slot's own PP as the record should keep it (the live PP while shown). */
static uint8_t own_pp(const C3GeneralMon *m,unsigned j){return (m->hidden|m->mimicked)>>j&1u?m->own_pp[j]:m->pp[j];}
void c3_general_shadow_moves(C3GeneralMon *m)
{
    if(!m)return;
    int shadow=m->shadow!=0;
    unsigned level=c3_shadow_level(shadow,m->dp,m->dp_max>0?(uint32_t)(m->dp_max/100):0u);
    for(unsigned i=0;i<4;++i){
        uint8_t bit=(uint8_t)(1u<<i);
        if(m->mimicked&bit)continue;
        if(!(m->hidden&bit))m->own_pp[i]=m->pp[i];
        uint16_t shown=c3_shadow_shown_move(m->own_moves[i],i,shadow,m->trainer,level);
        m->moves[i]=shown;
        if(shown!=m->own_moves[i]){m->pp[i]=m->pp_max[i]=C3_SHADOW_STAND_IN_PP;m->hidden|=bit;}
        else{m->pp[i]=m->own_pp[i];m->pp_max[i]=m->own_pp_max[i];m->hidden&=(uint8_t)~bit;}
    }
}
static int mon_from_trainer(const C3BattlePack *p,C3GeneralMon *m,const uint8_t *r)
{
    memset(m,0,sizeof *m);
    m->species=be16(r+10);m->level=r[4];m->ball=4; /* trainer records carry no ball: Poke Ball */
    if(!species_row(p,m->species)||!m->level||m->level>100)return 0;
    species_fields(p,m);
    m->nature=r[2]<25?r[2]:0;m->shadow=r[3];m->friendship=be16(r+8);
    /* +0x10 is signed: below 0 pokemonCreate's own, which is no item. */
    m->held_item=(int32_t)be32(r+0x10)>0?(uint16_t)be32(r+0x10):0u;
    /* fightTrainerPokemonData +0 TokuseiFlag (s8; below 0 pokemonCreate's
     * own choice, not modelled: the first ability), +5 KeyPlayerFlag, +6
     * PartDataId. */
    m->ability=species_ability(p,m->species,(int8_t)r[0]>0?(unsigned)r[0]:0u);m->key_player=r[5];m->part=r[6];
    const uint8_t *s=species_row(p,m->species);
    /* PokemonData +2 gender ratio; the record's SexDataId (+1, 0 male, 1
     * female) picks for a mixed species. A record that leaves it to
     * pokemonCreate's random personality (-1) is taken as male: that draw
     * is not modelled (#120). */
    m->gender=s[2]==255?2:s[2]==254?1:!s[2]?0:r[1]==1?1:0;
    for(unsigned j=0;j<6;++j){int8_t iv=(int8_t)r[0x1c+j];int16_t ev=(int16_t)be16(r+0x22+2*j);
        m->ivs[j]=(uint8_t)(iv<0?0:iv>31?31:iv);m->evs[j]=(uint16_t)(ev<0?0:ev>255?255:ev);
        m->stats[j]=(uint16_t)compute_stat(j,be16(s+0x84+2*j),m->ivs[j],m->evs[j],m->level,m->nature);}
    m->max_hp=m->hp=m->stats[0];
    unsigned count=0;
    for(unsigned j=0;j<4;++j){uint32_t id=be32(r+0x34+8*j);
        if(id&&id<p->moves){m->moves[count]=(uint16_t)id;m->pp[count]=m->pp_max[count]=(uint8_t)move_pp(p,(uint16_t)id,r[0x30+8*j]);++count;}}
    if(!count){
        /* No authored moves: the last four level-up moves at or below the
         * level (species row +0xBA, 20 x {level, pad, move}). */
        for(unsigned j=0;j<20;++j){const uint8_t *l=s+0xba+4*j;uint16_t id=be16(l+2);
            if(!l[0]||l[0]>m->level||!id||id>=p->moves)continue;
            unsigned dup=0;for(unsigned k=0;k<4;++k)dup|=m->moves[k]==id;
            if(dup)continue;
            if(count==4){memmove(m->moves,m->moves+1,3*sizeof m->moves[0]);count=3;}
            m->moves[count++]=id;
        }
        for(unsigned k=0;k<count;++k)m->pp[k]=m->pp_max[k]=(uint8_t)move_pp(p,m->moves[k],0);
    }
    /* fightTrainerPokemonDataId (status 0xC9) is the trainer row's id. */
    m->trainer=1;own_moves_from_shown(m);c3_general_shadow_moves(m);
    return 1;
}
/* PokemonBios condition record (+0x64): its first halfword is the
 * persistent condition, as the bag's cure masks read it (inventory.c):
 * 3 poison, 4 bad poison, 5 paralysis, 6 burn, 7 freeze, 8 sleep. */
static uint8_t status_from_record(unsigned id)
{
    switch(id){case 3:return C3_GB_POISON;case 4:return C3_GB_TOXIC;case 5:return C3_GB_PARALYSIS;
    case 6:return C3_GB_BURN;case 7:return C3_GB_FREEZE;case 8:return C3_GB_SLEEP;default:return C3_GB_NONE;}
}
static unsigned status_to_record(unsigned status)
{
    static const uint8_t id[]={0,8,3,6,7,5,4}; /* C3_GB_NONE..C3_GB_TOXIC */
    return status<sizeof id?id[status]:0;
}
static void befriend(C3GeneralMon *m,unsigned row);
/* Such an entry (0x10 bytes: id +0, sub id +2, turns it lasts +4, turns gone
 * +5, count +6, value +8, +0xC) as fn_8011B2C0 enters it: kaisuu row 0, -1,
 * for one without an end; bad poison counts from 1, which is also where
 * fightTrainerBackFightPokemonToTemotiPokemon puts it back. An entry that is
 * there already keeps its other fields. */
static void write_condition(uint8_t *e,unsigned id,unsigned turns)
{
    if(id!=be16(e)){memset(e,0,7);memset(e+8,0,6);put16(e,id);if(id)e[4]=0xFF;}
    if(id==8){e[4]=(uint8_t)turns;e[5]=0;}
    if(id==4)e[6]=1;
}
enum{REC_CONDITION=0x64,REC_HYPER=0xE8,JOUTAI_HYPER=0x3E};
static int mon_from_party(const C3BattlePack *p,C3GeneralMon *m,const uint8_t *r,unsigned slot)
{
    memset(m,0,sizeof *m);
    m->species=be16(r);m->level=r[0x60];m->ball=r[0x0F]>=1&&r[0x0F]<=12?r[0x0F]:4; /* PokemonBios catchBallId */
    if(!species_row(p,m->species)||!m->level||m->level>100||r[0xcb])return 0;
    species_fields(p,m);
    m->party_slot=(uint8_t)slot;m->exp=be32(r+0x5c);m->held_item=be16(r+0x88);
    /* pokemonBiosGetDarkFlag (status 0xC2): a Shadow data ID and a gauge
     * that is not negative (purification writes -100). */
    m->hp=be16(r+0x8a);m->friendship=be16(r+0xb0);m->friend_pool=be16(r+0xe4);m->shadow=(uint8_t)c3_shadow_record_is_shadow(r);m->nature=(uint8_t)(be32(r+4)%25u);
    m->ability=species_ability(p,m->species,r[0xcc]); /* PokemonBios tokuseiFlag */
    {unsigned ratio=species_row(p,m->species)[2];   /* pokemonGetSex: personality & 255 under the ratio is female */
     m->gender=ratio==255?2:ratio==254?1:!ratio?0:(be32(r+4)&255u)<ratio?1:0;}
    for(unsigned j=0;j<6;++j){m->stats[j]=be16(r+0x8c+2*j);m->ivs[j]=(uint8_t)be16(r+0xa4+2*j);m->evs[j]=be16(r+0x98+2*j);}
    m->max_hp=m->stats[0];
    if(!m->max_hp||m->hp>m->max_hp)return 0;
    m->status=status_from_record(be16(r+0x64));
    if(m->shadow){C3ShadowInfo sh;m->dp=(int32_t)be32(r+0xdc);
        m->dp_max=c3_battle_pack_shadow(p,be16(r+0xd8),&sh)?(int32_t)sh.gauge*100:0;
        m->hyper=be16(r+REC_HYPER)==JOUTAI_HYPER;}
    /* What is left of its sleep; it wakes at its next action at the latest
     * when the record has no turns left (canceller case 1). */
    if(m->status==C3_GB_SLEEP){int left=(int8_t)r[REC_CONDITION+4]-(int8_t)r[REC_CONDITION+5];m->status_turns=(uint8_t)(left<1?1:left);}
    for(unsigned j=0;j<4;++j){uint16_t id=be16(r+0x78+4*j);
        if(id&&id<p->moves){m->moves[j]=id;m->pp[j]=r[0x7a+4*j];m->pp_max[j]=(uint8_t)move_pp(p,id,r[0x7b+4*j]);
            if(m->pp[j]>m->pp_max[j])m->pp[j]=m->pp_max[j];}}
    m->trainer=be16(r+0xd6)!=0;own_moves_from_shown(m);c3_general_shadow_moves(m);
    return 1;
}

/* ---- events -------------------------------------------------------------- */

static C3GeneralMon *at(C3GeneralBattle *b,unsigned pos)
{unsigned s=pos/2,i=pos%2;return pos<4&&i<b->active_count&&b->active[s][i]!=NO_MON?&b->party[s][b->active[s][i]]:NULL;}
static const C3GeneralMon *cat(const C3GeneralBattle *b,unsigned pos){return at((C3GeneralBattle *)b,pos);}
static int alive(C3GeneralBattle *b,unsigned pos){C3GeneralMon *m=at(b,pos);return m&&m->hp;}
static int say(C3GeneralBattle *b,C3GeneralEventKind kind,unsigned actor,unsigned target,uint16_t move,const char *f,...)
{
    if(b->event_count>=C3_GB_EVENT_LIMIT)return 1; /* the log saturates; the battle continues */
    C3GeneralEvent *e=&b->events[b->event_count++];
    memset(e,0,sizeof *e);e->kind=(uint8_t)kind;e->actor=(uint8_t)actor;e->target=(uint8_t)target;e->move=move;
    for(unsigned i=0;i<4;++i){const C3GeneralMon *m=cat(b,i);e->hp[i]=m?m->hp:0;e->max_hp[i]=m?m->max_hp:0;e->mon[i]=m?b->active[i/2][i%2]:NO_MON;e->level[i]=m?m->level:0;
        if(m&&m->vanish)e->hidden|=(uint8_t)(1u<<i);}
    {const C3GeneralMon *m=actor<4?cat(b,actor):NULL;e->species=m?m->species:0;e->ball=m?m->ball:0;}
    e->stat=-1;
    va_list ap;va_start(ap,f);vsnprintf(e->text,sizeof e->text,f,ap);va_end(ap);
    return 1;
}
/* attackanimation (op 09, fn_80226FD4) plays a move only when it is neither a
 * miss, a failure nor without effect (fightWazaIsHit: 0x40, 0x43, 0x45). The
 * event that names it, or the line that hands it to another user (Snatch,
 * Magic Coat), is told first; this says it plays there, from a at d. The
 * first target it works on counts. i: the event's index, as event_count was
 * before it (a full log has none). */
static void plays(C3GeneralBattle *b,uint32_t i,unsigned a,unsigned d,uint16_t id)
{
    if(i>=b->event_count||b->events[i].play_by)return;
    b->events[i].play_by=(uint8_t)(a+1u);b->events[i].play_at=(uint8_t)(d<4?d:a);   /* aimed at nobody: at its user */
    b->events[i].play_move=id;
}
static void plays_not(C3GeneralBattle *b,uint32_t i)
{if(i<b->event_count){C3GeneralEvent *e=&b->events[i];e->play_by=e->play_at=e->play_charge=0;e->play_move=0;}}
#define MOVE_SCARY_FACE 184u
/* The charge form (fightWazaWzxTypeFuncTame before the strike's turn). */
static void charges(C3GeneralBattle *b,uint32_t i,unsigned a,unsigned d,uint16_t id)
{plays(b,i,a,d,id);if(i<b->event_count)b->events[i].play_charge=1;}
/* The target's half, before event i (where what the move does to d is told).
 * Scary Face has one that its wrapper (fightWazaWzxTypeFuncAtt) never plays. */
static void part(C3GeneralBattle *b,uint32_t i,unsigned a,unsigned d,uint16_t id)
{
    if(i>=b->event_count||id==MOVE_SCARY_FACE)return;
    b->events[i].part_by=(uint8_t)(a+1u);b->events[i].part_at=(uint8_t)d;b->events[i].part_move=id;
}
static void keeps_hidden(C3GeneralBattle *b,uint32_t i,unsigned a){if(i<b->event_count)b->events[i].hidden|=(uint8_t)(1u<<a);}
/* A line of the strike itself, which the target's half plays on behind. */
static int tells(C3GeneralBattle *b,unsigned a,unsigned d,const char *text)
{
    const uint32_t i=b->event_count;
    if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s",text))return 0;
    if(i<b->event_count)b->events[i].beside=1;
    return 1;
}
static int tells_hits(C3GeneralBattle *b,unsigned a,unsigned d,unsigned n){char s[32];snprintf(s,sizeof s,"Hit %u time(s)!",n);return tells(b,a,d,s);}
static int fails(C3GeneralBattle *b,uint32_t i,unsigned a){plays_not(b,i);return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");}
/* The positions before a new log starts (log_start_*): the HUD's state
 * until the log's first event is shown. */
static void begin_log(C3GeneralBattle *b)
{
    b->event_count=0;
    for(unsigned i=0;i<4;++i){const C3GeneralMon *m=cat(b,i);
        b->log_start_hp[i]=m?m->hp:0;b->log_start_max_hp[i]=m?m->max_hp:0;b->log_start_mon[i]=m?b->active[i/2][i%2]:NO_MON;b->log_start_level[i]=m?m->level:0;}
}
static const char *who(C3GeneralBattle *b,unsigned pos)
{
    static char text[4][40];C3GeneralMon *m=at(b,pos);
    if(!m)return "?";
    snprintf(text[pos],sizeof text[pos],"%s%s",pos/2!=b->viewer?"Foe ":"",m->name);return text[pos];
}
static const char *side_label(const C3GeneralBattle *b,unsigned s)
{return b->link?b->side_name[s]:b->info.cpu_side0&&!s?b->info.side0_trainer:b->info.trainer;}
/* What a trainer says as a Pokemon goes in or comes back. Only the hero (the
 * one this console plays) has words of his own; everyone else's line names
 * their class and themselves, or in a link battle, where nobody has a class,
 * just the name (0x7673, 0x7684). */
static int speaks(const C3GeneralBattle *b,unsigned s){return s==b->viewer&&!b->info.cpu_side0;}
static const char *side_title(const C3GeneralBattle *b,unsigned s)
{return b->link?"":s?b->info.title:b->info.side0_title;}
/* The faced records (fn_80202C1C, fn_80203198). A Pokemon that comes in has
 * none and nobody has one of it; one that faints or is snagged is struck off
 * by its foes; each entrance ends with everyone on the field noting whom
 * they had not met, at the HP it has then. */
static void unmet(C3GeneralBattle *b,unsigned pos)
{for(unsigned q=0;q<2;++q)memset(&b->faced[(1u-pos/2u)*2u+q][pos%2u],0,sizeof b->faced[0][0]);}
static void meets(C3GeneralBattle *b)
{
    for(unsigned pos=0;pos<4;++pos)for(unsigned f=0;alive(b,pos)&&f<2;++f){
        const C3GeneralMon *y=at(b,(1u-pos/2u)*2u+f);
        if(!y||!y->hp||b->faced[pos][f].met)continue;
        b->faced[pos][f].met=1;b->faced[pos][f].hp=y->hp;b->faced[pos][f].damage=0;}
}
/* fn_80226914 (op 0B): the HP a's own hit took from the foe at d. */
static void faced_hit(C3GeneralBattle *b,unsigned a,unsigned d,unsigned lost)
{
    if(a/2u==d/2u||!b->faced[a][d%2u].met)return;
    lost+=b->faced[a][d%2u].damage;b->faced[a][d%2u].damage=(uint16_t)(lost>0xFFFFu?0xFFFFu:lost);
}
/* fn_8021D9C0 and table 0x80279EB8: the hero goes by the most it took from
 * any foe it still faces, in hundredths of the HP that foe had then. */
static int calls_back(C3GeneralBattle *b,C3GeneralEventKind kind,unsigned pos)
{
    static const char *const words[4]={"%s, that's enough!\nCome back!","%s, come back!","%s, OK!\nCome back!","%s, good!\nCome back!"};
    const unsigned s=pos/2u;const char *n=at(b,pos)->name,*t=side_title(b,s);int most=-1;
    if(!speaks(b,s))return t[0]?say(b,kind,pos,255,0,"%s %s\nwithdrew %s!",t,side_label(b,s),n):
                                say(b,kind,pos,255,0,"%s withdrew\n%s!",side_label(b,s),n);
    for(unsigned f=0;f<2;++f)if(b->faced[pos][f].met){
        int rate=(int)(b->faced[pos][f].damage*100u/(b->faced[pos][f].hp?b->faced[pos][f].hp:1u));if(rate>most)most=rate;}
    return say(b,kind,pos,255,0,words[most<0?1:!most?0:most<30?1:most<70?2:3],n);
}
/* fn_8021DB78 and table 0x80279EA0: the hero goes by the foe with the least
 * of its HP left, of those still standing. */
static int announce_send(C3GeneralBattle *b,unsigned s,unsigned a,const C3GeneralMon *m)
{
    static const char *const words[4]={"Go! %s!","Do it! %s!","Go for it, %s!","Your foe's weak!\nGet 'em, %s!"};
    const char *t=side_title(b,s);unsigned least=100;
    if(!speaks(b,s))return t[0]?say(b,C3_GB_EVENT_SWITCH,s*2+a,255,0,"%s %s\nsent out %s!",t,side_label(b,s),m->name):
                                say(b,C3_GB_EVENT_SWITCH,s*2+a,255,0,"%s sent out\n%s!",side_label(b,s),m->name);
    for(unsigned f=0;f<2;++f){const C3GeneralMon *y=at(b,(1u-s)*2u+f);
        if(y&&y->hp){unsigned rate=y->hp*100u/(y->max_hp?y->max_hp:1u);if(rate<least)least=rate;}}
    return say(b,C3_GB_EVENT_SWITCH,s*2+a,255,0,words[least>=70?0:least>=40?1:least>=10?2:3],m->name);
}
/* The battle's start (fight_action.c:1322): one line for all a trainer sends
 * out, 0x7678 to 0x7674. The second Pokemon's event has no words: the line
 * stays up. */
static void opening_send(C3GeneralBattle *b,unsigned s)
{
    const C3GeneralMon *x=at(b,s*2u),*y=at(b,s*2u+1u);const char *t=side_title(b,s),*w=side_label(b,s);
    if(!x&&!y)return;
    if(!x||!y){const char *n=(x?x:y)->name;const unsigned pos=s*2u+(x?0u:1u);
        if(speaks(b,s))say(b,C3_GB_EVENT_SWITCH,pos,255,0,"Go! %s!",n);
        else if(t[0])say(b,C3_GB_EVENT_SWITCH,pos,255,0,"%s %s\nsent out %s!",t,w,n);
        else say(b,C3_GB_EVENT_SWITCH,pos,255,0,"%s sent out\n%s!",w,n);
        return;}
    if(speaks(b,s))say(b,C3_GB_EVENT_SWITCH,s*2u,255,0,"Go! %s and\n%s!",x->name,y->name);
    else if(t[0])say(b,C3_GB_EVENT_SWITCH,s*2u,255,0,"%s %s\nsent out %s and\n%s!",t,w,x->name,y->name);
    else say(b,C3_GB_EVENT_SWITCH,s*2u,255,0,"%s sent out\n%s and %s!",w,x->name,y->name);
    say(b,C3_GB_EVENT_SWITCH,s*2u+1u,255,0,"%s","");
}
static int roll(C3GeneralBattle *b,unsigned n,unsigned *out)
{uint16_t v;if(!n||!c3_battle_rng_next16(&b->rng,&v))return 0;*out=v%n;return 1;}

/* ---- begin --------------------------------------------------------------- */

static void mark_faced(C3GeneralBattle *b)
{
    for(unsigned f=0;f<b->active_count;++f){uint8_t foe=b->active[1][f];
        if(foe==NO_MON||!b->party[1][foe].hp)continue;
        for(unsigned h=0;h<b->active_count;++h){uint8_t hero=b->active[0][h];
            if(hero!=NO_MON&&b->party[0][hero].hp)b->party[1][foe].participated|=(uint8_t)(1u<<hero);}}
}
/* taken: those already picked for another place, or NULL. */
static int next_free(const C3GeneralBattle *b,unsigned side,unsigned slot,const uint8_t taken[C3_GB_PARTY])
{
    for(unsigned i=0;i<b->party_count[side];++i){
        if(b->owner_split&&b->owner[side][i]!=slot)continue;
        int used=taken&&taken[i];for(unsigned a=0;a<b->active_count;++a)used|=b->active[side][a]==i;
        if(!used&&b->party[side][i].hp)return (int)i;
    }
    return -1;
}
static int next_healthy(const C3GeneralBattle *b,unsigned side,unsigned slot){return next_free(b,side,slot,NULL);}
static void sent_out(C3GeneralBattle *b,const C3BattlePack *p,unsigned side,unsigned index);
static unsigned move_type(C3GeneralBattle *b,uint16_t id,const uint8_t *mv);
/* The positions as the original goes through them. */
static const uint8_t field_order[4]={0,2,1,3};
static void amulet_coin(C3GeneralBattle *b,unsigned pos);
static int start_abilities(C3GeneralBattle *b);
int c3_general_battle_begin(C3GeneralBattle *out,const C3BattlePack *p,uint32_t id,
    const void *party_bytes,uint32_t seed,char *e)
{
    C3BattleEncounterInfo info;const uint8_t *party=party_bytes;
    if(!out||!party||!c3_battle_pack_info(p,id,&info))return fail(e,"Unknown story-battle encounter.");
    if(info.reason)return fail(e,c3_battle_pack_reason(info.reason));
    C3GeneralBattle *b=calloc(1,sizeof *b);if(!b)return fail(e,"Battle allocation failed.");
    b->magic=MAGIC;b->encounter=id;b->info=info;b->outcome=C3_GB_RUNNING;
    b->active_count=info.active_per_side==1?1:2;
    c3_battle_rng_init(&b->rng,seed);
    if(info.cpu_side0){
        /* fightTrainerCreate for a CPU trainer in slot 0: its roster, not the hero's party. */
        const uint8_t *s0=side0_row(p,id);
        for(unsigned i=0;i<s0[2];++i){
            if(!mon_from_trainer(p,&b->party[0][b->party_count[0]],s0+68+i*TRAINER_MON)){free(b);return fail(e,"Damaged side-0 Pokemon record.");}
            b->player_order[b->party_count[0]]=(uint8_t)i;++b->party_count[0];
        }
    }else for(unsigned i=0;i<C3_GB_PARTY;++i){
        if(!be16(party+i*C3_GB_POKEMON_SIZE))continue;
        if(!mon_from_party(p,&b->party[0][b->party_count[0]],party+i*C3_GB_POKEMON_SIZE,i))continue;
        if(info.friendship&&info.friendship_entry)befriend(&b->party[0][b->party_count[0]],C3_FRIEND_ENTRY);
        b->player_order[b->party_count[0]++]=(uint8_t)i;
    }
    const uint8_t *r=entry(p,id);
    for(unsigned i=0;i<info.party_count;++i)
        if(!mon_from_trainer(p,&b->party[1][b->party_count[1]],r+192+i*TRAINER_MON)){free(b);return fail(e,"Damaged opponent Pokemon record.");}
        else ++b->party_count[1];
    /* fightTrainerCreateFightTrainerDataIdToHero: the trainers' items. */
    for(unsigned s=0;s<2;++s){const uint8_t *t=s?r+128:info.cpu_side0?side0_row(p,id)+4:NULL;
        for(unsigned i=0;t&&i<C3_GB_TRAINER_BAG;++i){const uint16_t item=be16(t+0x14+2*i);unsigned k=0;
            if(!item)continue;
            while(b->trainer_bag[s][k].item&&b->trainer_bag[s][k].item!=item)++k;
            b->trainer_bag[s][k].item=item;++b->trainer_bag[s][k].count;}}
    memset(b->active,NO_MON,sizeof b->active);begin_log(b);
    for(unsigned s=0;s<2;++s)for(unsigned a=0;a<b->active_count;++a){int n=next_healthy(b,s,a);if(n>=0)b->active[s][a]=(uint8_t)n;}
    if(b->active[0][0]==NO_MON){free(b);return fail(e,"The hero has no Pokemon able to battle.");}
    if(b->active[1][0]==NO_MON){free(b);return fail(e,"The opponent has no Pokemon.");}
    mark_faced(b);b->okane_bai=1;
    for(unsigned a=0;a<b->active_count;++a)if(b->active[0][a]!=NO_MON){sent_out(b,p,0,b->active[0][a]);amulet_coin(b,a);}
    /* 0x766D, whoever fights them: EAGUN's battle too. */
    say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s %s\nwould like to battle!",info.title,info.trainer);
    opening_send(b,1);opening_send(b,0);
    if(!start_abilities(b)){free(b);return fail(e,"Battle random-number failure.");}
    *out=*b;free(b);if(e)e[0]=0;return 1;
}

int c3_general_mon_from_record(const C3BattlePack *p,const uint8_t r[C3_GB_POKEMON_SIZE],unsigned slot,C3GeneralMon *m)
{return p&&r&&m&&be16(r)&&mon_from_party(p,m,r,slot);}
int c3_general_mon_from_trainer(const C3BattlePack *p,uint32_t id,unsigned index,C3GeneralMon *m)
{
    C3BattleEncounterInfo info;
    if(!p||!m||!c3_battle_pack_info(p,id,&info)||index>=info.party_count)return 0;
    return mon_from_trainer(p,m,entry(p,id)+192+index*TRAINER_MON);
}
int c3_general_battle_begin_link(C3GeneralBattle *out,const C3BattleEncounterInfo *stage,unsigned per_side,
    const C3GeneralMon mons[2][C3_GB_PARTY],const uint8_t counts[2],const uint8_t owner[2][C3_GB_PARTY],
    const char names[2][C3_GB_NAME],uint32_t seed,unsigned viewer,char *e)
{
    if(!out||!stage||!mons||!counts||!names||viewer>1)return fail(e,"Invalid link battle.");
    for(unsigned s=0;s<2;++s)if(!counts[s]||counts[s]>C3_GB_PARTY)return fail(e,"Each side needs one to six Pokemon.");
    C3GeneralBattle *b=calloc(1,sizeof *b);if(!b)return fail(e,"Battle allocation failed.");
    b->magic=MAGIC;b->encounter=stage->id;b->info=*stage;b->outcome=C3_GB_RUNNING;
    b->active_count=per_side==1?1:2;b->link=1;b->viewer=(uint8_t)viewer;b->owner_split=owner!=NULL;
    c3_battle_rng_init(&b->rng,seed);
    for(unsigned s=0;s<2;++s){
        memcpy(b->side_name[s],names[s],C3_GB_NAME);b->side_name[s][C3_GB_NAME-1]=0;
        b->party_count[s]=counts[s];
        for(unsigned i=0;i<counts[s];++i){b->party[s][i]=mons[s][i];b->party[s][i].participated=0;
            if(owner)b->owner[s][i]=owner[s][i];
            if(!b->party[s][i].species||!b->party[s][i].max_hp){free(b);return fail(e,"Damaged link Pokemon record.");}}
    }
    for(unsigned i=0;i<C3_GB_PARTY;++i)b->player_order[i]=(uint8_t)i;
    /* The stage encounter lends its floor, music and intro only. */
    b->info.party_count=counts[1];b->info.active_per_side=b->active_count;b->info.wipeout=0;b->info.prize_base=0;
    memcpy(b->info.trainer,names[1-viewer],C3_GB_NAME);b->info.trainer[C3_GB_NAME-1]=0;b->info.title[0]=0;
    for(unsigned i=0;i<C3_GB_PARTY;++i){b->info.species[i]=i<counts[1]?b->party[1][i].species:0;b->info.levels[i]=i<counts[1]?b->party[1][i].level:0;}
    memset(b->active,NO_MON,sizeof b->active);begin_log(b);
    for(unsigned s=0;s<2;++s)for(unsigned a=0;a<b->active_count;++a){int n=next_healthy(b,s,a);if(n>=0)b->active[s][a]=(uint8_t)n;}
    if(b->active[0][0]==NO_MON||b->active[1][0]==NO_MON){free(b);return fail(e,"A side has no Pokemon able to battle.");}
    say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s\nwould like to battle!",b->side_name[1-viewer]);
    opening_send(b,1-viewer);opening_send(b,viewer);
    if(!start_abilities(b)){free(b);return fail(e,"Battle random-number failure.");}
    *out=*b;free(b);if(e)e[0]=0;return 1;
}

/* ---- rules --------------------------------------------------------------- */

/* Gen-3 effect IDs (move row +0x1A) modelled below. Others: a damaging move
 * becomes a plain hit, a status move announces that nothing happened. */
enum {
    E_HIT=0,E_SLEEP=1,E_POISON_HIT=2,E_ABSORB=3,E_BURN_HIT=4,E_FREEZE_HIT=5,E_PARALYZE_HIT=6,
    E_EXPLOSION=7,E_ALWAYS_HIT=17,E_HAZE=25,E_MULTI_HIT=29,E_FLINCH_HIT=31,E_RESTORE_HP=32,
    E_TOXIC=33,E_LIGHT_SCREEN=35,E_REST=37,E_OHKO=38,E_SUPER_FANG=40,E_DRAGON_RAGE=41,
    E_HIGH_CRITICAL=43,E_DOUBLE_HIT=44,E_RECOIL=48,E_CONFUSE=49,E_REFLECT=65,E_POISON=66,
    E_PARALYZE=67,E_CONFUSE_HIT=76,E_TWINEEDLE=77,E_RECHARGE=80,E_SPLASH=85,E_LEVEL_DAMAGE=87,
    E_FALSE_SWIPE=101,E_QUICK_ATTACK=103,E_PROTECT=111,E_ENDURE=116,E_RETURN=121,
    E_FRUSTRATION=123,E_MORNING_SUN=132,E_SYNTHESIS=133,E_MOONLIGHT=134,E_SONICBOOM=130,
    E_DEFENSE_UP_HIT=138,E_ATTACK_UP_HIT=139,E_ALL_STATS_UP_HIT=140,E_SOFTBOILED=157,
    E_WILL_O_WISP=167,E_FACADE=169,E_DOUBLE_EDGE=198,E_BLAZE_KICK=200,E_POISON_FANG=202,
    E_POISON_TAIL=209,E_BULK_UP=208,E_CALM_MIND=211,E_DRAGON_DANCE=212,E_COSMIC_POWER=206,
    E_TICKLE=205,E_OVERHEAT=204,E_SUPERPOWER=182,
    /* Two-turn moves (#102) and the effects that reach a hidden Pokemon. */
    E_RAZOR_WIND=39,E_SKY_ATTACK=75,E_SKULL_BASH=145,E_SOLARBEAM=151,E_SEMI_INVULNERABLE=155,
    E_LOCK_ON=94,E_TWISTER=146,E_EARTHQUAKE=147,E_GUST=149,E_THUNDER=152,E_SKY_UPPERCUT=207,
    /* Weather (#102). */
    E_SANDSTORM=115,E_RAIN_DANCE=136,E_SUNNY_DAY=137,E_HAIL=164,E_WEATHER_BALL=203,
    /* Status moves (#120). */
    E_ROAR=28,E_MIST=46,E_FOCUS_ENERGY=47,E_MEAN_LOOK=106,E_MINIMIZE=108,E_FORESIGHT=113,
    E_SWAGGER=118,E_SAFEGUARD=124,E_PSYCH_UP=143,E_DEFENSE_CURL=156,E_FLATTER=166,
    E_LEECH_SEED=84,E_DISABLE=86,E_ENCORE=90,E_ATTRACT=120,E_TORMENT=165,E_TAUNT=175,
    E_HELPING_HAND=176,E_YAWN=187,
    /* Moves with their own damage rule (#120). */
    E_PSYWAVE=88,E_COUNTER=89,E_FLAIL=99,E_PRESENT=122,E_MAGNITUDE=126,E_MIRROR_COAT=144,
    E_ENDEAVOR=189,E_ERUPTION=190,E_LOW_KICK=196,
    /* Damaging moves' side effects (#120). */
    E_TRI_ATTACK=36,E_BIND=42,E_RAPID_SPIN=129,E_STOMP=150,E_FAKE_OUT=158,E_BRICK_BREAK=186,
    E_THRASH=27,E_ROLLOUT=117,E_FURY_CUTTER=119,E_UPROAR=159,
    /* The battle terrain's moves (#120). */
    E_NATURE_POWER=173,E_SECRET_POWER=197,E_BATON_PASS=127,
    E_CURSE=109,E_ASSIST=180,E_KNOCK_OFF=188,E_SPITE=100,E_PERISH_SONG=114,E_ROLE_PLAY=178,E_SPIKES=112,E_SNATCH=195,
    E_BELLY_DRUM=142,E_STOCKPILE=160,E_SPIT_UP=161,E_SWALLOW=162,
    E_PAIN_SPLIT=91,E_HEAL_BELL=102,E_HIDDEN_POWER=135,E_MEMENTO=168,E_REFRESH=193,
    E_VITAL_THROW=78,E_SNORE=92,E_FLAME_WHEEL=125,E_SKILL_SWAP=191,E_IMPRISON=192,E_MAGIC_COAT=183,
    E_DREAM_EATER=8,E_SMELLING_SALT=171,E_REVENGE=185,E_CRASH=45,E_TRIPLE_KICK=104,
    E_FOCUS_PUNCH=170,E_FUTURE_SIGHT=148,E_WISH=179,E_TEETER_DANCE=199,
    /* Pursuit's hit on a switching foe (#120). */
    E_PURSUIT=128,
    /* Thief and Covet: a hit that takes the target's held item (#120). */
    E_THIEF=105,
    /* Electric and Fire power halved, Electric damage doubled (#120). */
    E_MUD_SPORT=201,E_WATER_SPORT=210,E_CHARGE=174,
    /* Moves that answer the damage taken (#120). */
    E_BIDE=26,E_DESTINY_BOND=98,E_RAGE=81,E_GRUDGE=194,
    E_CAMOUFLAGE=213,E_CONVERSION2=93,E_BEAT_UP=154,E_METRONOME=83,E_SLEEP_TALK=97,E_FOLLOW_ME=172,E_MIMIC=82,E_SKETCH=95,
    E_INGRAIN=181,E_MIRROR_MOVE=9
};
#define MOVE_PURSUIT 228u
#define MOVE_AMNESIA 133u
#define MOVE_ZAP_CANNON 192u
#define MOVE_DYNAMIC_PUNCH 223u
#define MOVE_FOLLOW_ME 266u
static int shield_move(uint16_t id){return id==182||id==197||id==203;}   /* Protect, Detect, Endure */
#define MOVE_FOCUS_PUNCH 264u
#define MOVE_DOOM_DESIRE 353u
#define MOVE_REVENGE 279u
#define MOVE_HEAL_BELL 215u
#define MOVE_SNORE 173u
#define MOVE_PERISH_SONG 195u
#define MOVE_MAGIC_COAT 277u
#define MOVE_IMPRISON 286u
#define MOVE_SNATCH 289u
#define MOVE_SKETCH 166u
#define MOVE_SLEEP_TALK 214u
#define MOVE_RAGE 99u
#define MOVE_HELPING_HAND 270u
#define MOVE_BRICK_BREAK 280u
#define MOVE_ICY_WIND 196u
#define MOVE_ROCK_TOMB 317u
#define MOVE_MUD_SHOT 341u
#define MOVE_MUD_SLAP 189u
#define MOVE_FIRE_SPIN 83u
#define MOVE_OVERHEAT 315u
#define MOVE_REST 156u
#define MOVE_SPORE 147u
#define MOVE_ROLLOUT 205u
#define MOVE_ICE_BALL 301u
#define MOVE_REFRESH 287u
#define SPECIES_SHUCKLE 213u
/* tikeiData (0x80363C00, tikeiBios.c), by the battle floor's terrain:
 * grass, long grass, sand, underwater, water, pond, mountain, cave,
 * building. Secret Power's side effect (its FightKoukaId as the matching
 * Gen-3 hit effect: poison, sleep, accuracy / Defense / Attack / Speed -1,
 * confusion, flinch, paralysis), the move Nature Power becomes and the
 * type Camouflage gives (its column +0). Story
 * floors use grass, sand, underwater, mountain, cave and building; an id
 * past the table (never used) reads as building here. */
static const struct{uint8_t effect;uint16_t move;uint8_t type;}terrain_table[9]={
    {E_POISON_HIT,78,12},{E_SLEEP,75,12},{73,89,4},{69,56,11},{68,57,11},{70,61,11},{E_CONFUSE_HIT,157,5},{E_FLINCH_HIT,247,5},{E_PARALYZE_HIT,129,0}};
/* The types' names (common_rel 0xBB9.. by the type row's message). */
static const char *const type_names[18]={"NORMAL","FIGHT","FLYING","POISON","GROUND","ROCK","BUG","GHOST","STEEL","???",
    "FIRE","WATER","GRASS","ELECTR","PSYCHC","ICE","DRAGON","DARK"};
static unsigned terrain_of(const C3GeneralBattle *b){return b->info.terrain<9?b->info.terrain:8u;}
#define MOVE_MIRROR_MOVE 119u
#define MOVE_ENCORE 227u
/* fightFloorGetNowTenkouDataId's weather codes. */
enum{W_NONE=0,W_SUN=1,W_RAIN=2,W_SAND=3,W_HAIL=4};
/* Weather abilities (pokemonTokuseiData IDs). */
enum{AB_DRIZZLE=0x02,AB_SAND_VEIL=0x08,AB_CLOUD_NINE=0x0D,AB_SWIFT_SWIM=0x21,AB_CHLOROPHYLL=0x22,
     AB_RAIN_DISH=0x2C,AB_SAND_STREAM=0x2D,AB_DROUGHT=0x46,AB_AIR_LOCK=0x4D};
/* fightFloorGetNowTenkouDataId(floor, check): floor states 0x4F-0x51 (an
 * ability's weather) and 0x52-0x55 (a move's) give sun, rain, sand, hail;
 * with check set, a Cloud Nine (13) or Air Lock (0x4D) Pokemon out makes it
 * none. Damage, accuracy, speed, Solar Beam and Weather Ball check; the end
 * of turn's countdown does not. */
static unsigned weather_now(const C3GeneralBattle *b,int check)
{
    if(check)for(unsigned pos=0;pos<4;++pos){const C3GeneralMon *m=cat(b,pos);
        if(m&&m->hp&&(m->ability==AB_CLOUD_NINE||m->ability==AB_AIR_LOCK))return W_NONE;}
    return b->weather<=W_HAIL?b->weather:W_NONE;
}
#define MOVE_SOLARBEAM 76u
#define MOVE_WEATHER_BALL 311u
#define MOVE_FLY 19u
#define MOVE_SURF 57u
#define MOVE_DIG 91u
#define MOVE_WHIRLPOOL 250u
#define MOVE_DIVE 291u
#define MOVE_BOUNCE 340u
#define MOVE_TELEPORT 100u
static int two_turn(uint16_t e)
{return e==E_RAZOR_WIND||e==E_SKY_ATTACK||e==E_SKULL_BASH||e==E_SOLARBEAM||e==E_SEMI_INVULNERABLE;}
/* fn_80216874's move dispatch: Fly / Bounce set status 0x1F, Dig 0x20, Dive 0x21. */
static unsigned vanish_of(uint16_t id)
{return id==MOVE_FLY||id==MOVE_BOUNCE?1u:id==MOVE_DIG?2u:id==MOVE_DIVE?3u:0u;}
/* fightTrainerAiCheckJoutaiKieWazaHitWazaDataId (fight_trainer_ai2): in the
 * air only effects 0x92 Twister, 0x95 Gust, 0x98 Thunder and 0xCF Sky
 * Uppercut reach; underground only 0x93 Earthquake; underwater only Surf and
 * Whirlpool. That helper lets effect 0x5E (Lock-On) through too; the move's
 * own hit check (0x80376F46) does not. */
static int reaches(unsigned vanish,uint16_t id,uint16_t e)
{
    if(!vanish)return 1;
    if(vanish==1)return e==E_TWISTER||e==E_GUST||e==E_THUNDER||e==E_SKY_UPPERCUT;
    if(vanish==2)return e==E_EARTHQUAKE||e==E_MAGNITUDE;
    return id==MOVE_SURF||id==MOVE_WHIRLPOOL;
}
/* fightTrainerAiWazaDamage149 / 146 (Gust, Twister on status 0x1F), 147
 * (Earthquake on 0x20), 209 / 042 (Surf, Whirlpool on 0x21): double. */
static int doubled_on(unsigned vanish,uint16_t id,uint16_t e)
{return (vanish==1&&(e==E_GUST||e==E_TWISTER))||(vanish==2&&(e==E_EARTHQUAKE||e==E_MAGNITUDE))||(vanish==3&&(id==MOVE_SURF||id==MOVE_WHIRLPOOL));}
static int stat_effect(uint16_t e,int *stat,int *delta,int *self,int *hit)
{
    *hit=0;
    if(e>=10&&e<=16){*stat=e-10;*delta=1;*self=1;return 1;}
    if(e>=18&&e<=24){*stat=e-18;*delta=-1;*self=0;return 1;}
    if(e>=50&&e<=56){*stat=e-50;*delta=2;*self=1;return 1;}
    if(e>=58&&e<=64){*stat=e-58;*delta=-2;*self=0;return 1;}
    if(e>=68&&e<=74){*stat=e-68;*delta=-1;*self=0;*hit=1;return 1;}
    if(e==E_DEFENSE_UP_HIT){*stat=1;*delta=1;*self=1;*hit=1;return 1;}
    if(e==E_ATTACK_UP_HIT){*stat=0;*delta=1;*self=1;*hit=1;return 1;}
    return 0;
}
/* Effect order Atk Def Spe SpA SpD Acc Eva -> stage order Atk Def SpA SpD Spe Acc Eva. */
static const uint8_t effect_stage[7]={0,1,4,2,3,5,6};
int c3_general_effect_modelled(uint16_t e)
{
    int s,d,self,hit;
    if(stat_effect(e,&s,&d,&self,&hit))return 1;
    switch(e){
    case E_HIT:case E_SLEEP:case E_POISON_HIT:case E_ABSORB:case E_BURN_HIT:case E_FREEZE_HIT:
    case E_PARALYZE_HIT:case E_EXPLOSION:case E_ALWAYS_HIT:case E_HAZE:case E_MULTI_HIT:case E_FLINCH_HIT:
    case E_RESTORE_HP:case E_TOXIC:case E_LIGHT_SCREEN:case E_REST:case E_OHKO:case E_SUPER_FANG:
    case E_DRAGON_RAGE:case E_HIGH_CRITICAL:case E_DOUBLE_HIT:case E_RECOIL:case E_CONFUSE:case E_REFLECT:
    case E_POISON:case E_PARALYZE:case E_CONFUSE_HIT:case E_TWINEEDLE:case E_RECHARGE:case E_SPLASH:
    case E_LEVEL_DAMAGE:case E_FALSE_SWIPE:case E_QUICK_ATTACK:case E_PROTECT:case E_ENDURE:case E_RETURN:
    case E_FRUSTRATION:case E_MORNING_SUN:case E_SYNTHESIS:case E_MOONLIGHT:case E_SONICBOOM:
    case E_ALL_STATS_UP_HIT:case E_SOFTBOILED:case E_WILL_O_WISP:case E_FACADE:case E_DOUBLE_EDGE:
    case E_BLAZE_KICK:case E_POISON_FANG:case E_POISON_TAIL:case E_BULK_UP:case E_CALM_MIND:
    case E_DRAGON_DANCE:case E_COSMIC_POWER:case E_TICKLE:case E_OVERHEAT:case E_SUPERPOWER:
    case E_RAZOR_WIND:case E_SKY_ATTACK:case E_SKULL_BASH:case E_SOLARBEAM:case E_SEMI_INVULNERABLE:
    case E_SANDSTORM:case E_RAIN_DANCE:case E_SUNNY_DAY:case E_HAIL:case E_WEATHER_BALL:case E_THUNDER:
    case E_ROAR:case E_MIST:case E_FOCUS_ENERGY:case E_MEAN_LOOK:case E_MINIMIZE:case E_FORESIGHT:
    case E_SWAGGER:case E_SAFEGUARD:case E_PSYCH_UP:case E_DEFENSE_CURL:case E_FLATTER:
    case E_LEECH_SEED:case E_DISABLE:case E_ENCORE:case E_ATTRACT:case E_TORMENT:case E_TAUNT:
    case E_HELPING_HAND:case E_YAWN:
    case E_PSYWAVE:case E_COUNTER:case E_FLAIL:case E_PRESENT:case E_MAGNITUDE:case E_MIRROR_COAT:
    case E_ENDEAVOR:case E_ERUPTION:case E_LOW_KICK:
    case E_TWISTER:case E_EARTHQUAKE:case E_GUST:case E_SKY_UPPERCUT:case E_TRI_ATTACK:case E_BIND:
    case E_RAPID_SPIN:case E_STOMP:case E_FAKE_OUT:case E_BRICK_BREAK:case E_THRASH:case E_ROLLOUT:case E_FURY_CUTTER:case E_UPROAR:
    case E_NATURE_POWER:case E_SECRET_POWER:case E_PURSUIT:case E_THIEF:
    case E_MUD_SPORT:case E_WATER_SPORT:case E_CHARGE:case E_BIDE:case E_DESTINY_BOND:case E_RAGE:
    case E_INGRAIN:case E_MIRROR_MOVE:case E_BATON_PASS:
    case E_CURSE:case E_ASSIST:case E_KNOCK_OFF:case E_SPITE:case E_PERISH_SONG:case E_ROLE_PLAY:case E_SPIKES:case E_SNATCH:
    case E_BELLY_DRUM:case E_STOCKPILE:case E_SPIT_UP:case E_SWALLOW:case E_LOCK_ON:
    case E_PAIN_SPLIT:case E_HEAL_BELL:case E_HIDDEN_POWER:case E_MEMENTO:case E_REFRESH:
    case E_VITAL_THROW:case E_SNORE:case E_FLAME_WHEEL:case E_SKILL_SWAP:case E_IMPRISON:case E_MAGIC_COAT:
    case E_DREAM_EATER:case E_SMELLING_SALT:case E_REVENGE:case E_CRASH:case E_TRIPLE_KICK:
    case E_FOCUS_PUNCH:case E_TEETER_DANCE:case E_WISH:case E_FUTURE_SIGHT:
    case E_GRUDGE:case E_CAMOUFLAGE:case E_CONVERSION2:case E_BEAT_UP:case E_METRONOME:case E_SLEEP_TALK:case E_FOLLOW_ME:case E_MIMIC:case E_SKETCH:return 1;
    default:return 0;
    }
}
static unsigned staged(unsigned v,int s)
{return s>=0?v*(2u+(unsigned)s)/2u:v*2u/(2u+(unsigned)-s);}
/* Held items read by speed (Gen-III item numbers; fightOutPokemon soubi
 * data 0x18 Macho Brace, 0x1A Quick Claw with buff 20). */
#define ITEM_MACHO_BRACE 181u
#define ITEM_QUICK_CLAW 183u
#define ITEM_ENIGMA_BERRY 175u
#define ITEM_PERSIM_BERRY 140u
#define ITEM_CHERI_BERRY 133u
#define ITEM_PECHA_BERRY 135u
#define ITEM_RAWST_BERRY 136u
#define ITEM_ASPEAR_BERRY 137u
#define ITEM_LEPPA_BERRY 138u
#define ITEM_BERRY_JUICE 44u
#define ITEM_ORAN_BERRY 139u
#define ITEM_SITRUS_BERRY 142u
#define ITEM_FIGY_BERRY 143u   /* and WIKI, MAGO, AGUAV, IAPAPA */
#define ITEM_LIECHI_BERRY 168u /* and GANLON, SALAC, PETAYA, APICOT */
#define ITEM_LANSAT_BERRY 173u
#define ITEM_STARF_BERRY 174u
#define ITEM_MENTAL_HERB 185u
#define ITEM_CHOICE_BAND 186u
#define ITEM_LUM_BERRY 141u
#define ITEM_CHESTO_BERRY 134u
#define ITEM_WHITE_HERB 180u
/* Item 189 (Amulet Coin): soubi data 0x20, the prize doubler (fn_8022D084). */
#define ITEM_AMULET_COIN 189u
/* Held items read by the hit check, the critical check and the damage
 * (ItemDataBios +0x0A soubi data, +0x18 its strength). */
#define ITEM_BRIGHT_POWDER 179u
#define ITEM_LAX_INCENSE 221u
#define ITEM_SOUL_DEW 191u
#define ITEM_DEEP_SEA_TOOTH 192u
#define ITEM_DEEP_SEA_SCALE 193u
#define ITEM_FOCUS_BAND 196u
#define ITEM_EXP_SHARE 182u
#define ITEM_KINGS_ROCK 187u
#define ITEM_LUCKY_EGG 197u
#define ITEM_LEFTOVERS 200u
#define ITEM_SHELL_BELL 219u
#define ITEM_SCOPE_LENS 198u
#define ITEM_LIGHT_BALL 202u
#define ITEM_LUCKY_PUNCH 222u
#define ITEM_METAL_POWDER 223u
#define ITEM_THICK_CLUB 224u
#define ITEM_STICK 225u
#define SPECIES_PIKACHU 25u
#define SPECIES_FARFETCHD 83u
#define SPECIES_CUBONE 104u
#define SPECIES_MAROWAK 105u
#define SPECIES_CHANSEY 113u
#define SPECIES_DITTO 132u
#define SPECIES_CLAMPERL 373u
#define SPECIES_CASTFORM 385u
#define SPECIES_LATIAS 407u
#define SPECIES_LATIOS 408u
#define QUICK_CLAW_BUFF 20u
/* The item as the battle sees it: none once knocked off. */
static unsigned live_item(const C3GeneralMon *m){return m->knocked_off?0u:m->held_item;}
/* fightPokemonGetFriendFormPokemonFriendFilterId on one of the hero's: a
 * Shadow Pokemon only below 60% of its gauge; a fainted one only by the rows
 * for fainting. Its caller checks the kind (status 0x27). */
static void befriend(C3GeneralMon *m,unsigned row)
{
    static const uint8_t change[9][3]={[C3_FRIEND_LEVEL]={5,3,2},[C3_FRIEND_ENTRY]={3,2,1},
        [C3_FRIEND_FAINT]={0xFF,0xFF,0xFF},[C3_FRIEND_FAINT_FAR]={0xFB,0xFB,0xF6}};
    if((!m->hp&&row<C3_FRIEND_FAINT)||(m->shadow&&c3_general_dark_level(m)<3))return;
    unsigned next=c3_friendship_after(m->friendship,m->friend_pool,m->shadow!=0,live_item(m)==C3_FRIEND_SOOTHE_BELL,
                                      m->ball==C3_FRIEND_LUXURY_BALL,change[row]);
    if(m->shadow)m->friend_pool=(uint16_t)next;else m->friendship=(uint16_t)next;
}
static uint32_t exp_for(const C3BattlePack *p,unsigned group,unsigned level);
static int is_ghost(const C3GeneralMon *m){return m->types[0]==7||m->types[1]==7;}
/* fightOutPokemonGetNowNimbleness (fight_out_pokemon.c:455): Speed, the
 * stage multiplier, Macho Brace >>1, paralysis >>2, and Quick Claw wins
 * outright (0xFFFFFFFF) when the turn's shared roll is under buff*0xFFFF/100.
 * Swift Swim (0x21) in rain and Chlorophyll (0x22) in sun double Speed
 * before the stage. The badge bonus (floor 0x1D, unused by story fights)
 * does not apply. */
static uint32_t speed_of(const C3GeneralBattle *b,const C3GeneralMon *m)
{
    unsigned w=weather_now(b,1),base=m->stats[5];
    if((m->ability==AB_SWIFT_SWIM&&w==W_RAIN)||(m->ability==AB_CHLOROPHYLL&&w==W_SUN))base<<=1;
    uint32_t v=staged(base,m->stages[4]);
    if(live_item(m)==ITEM_MACHO_BRACE)v>>=1;
    if(m->status==C3_GB_PARALYSIS)v>>=2;
    if(live_item(m)==ITEM_QUICK_CLAW&&(int32_t)b->quick_claw_roll<(int32_t)(QUICK_CLAW_BUFF*0xFFFFu)/100)v=0xFFFFFFFFu;
    return v;
}
static unsigned effectiveness(const C3BattlePack *p,unsigned type,const C3GeneralMon *d,unsigned *num,unsigned *den)
{
    *num=*den=1;
    if(type>=18)return 1;
    /* fn_802274F0: against an identified Ghost (Foresight, Odor Sleuth) a
     * Normal or Fighting move skips the type table for both types. */
    if(d->identified&&type<=1&&(d->types[0]==7||d->types[1]==7))return 1;
    for(unsigned i=0;i<2;++i){
        if(i&&d->types[1]==d->types[0])break;
        if(d->types[i]>=18)continue;
        unsigned code=be16(p->bytes+p->types_at+type*TYPE_ROW+8+d->types[i]*2);
        if(code==0x43){*num=0;return 0;}
        if(code==0x41)*num*=2;
        if(code==0x42)*den*=2;
    }
    return 1;
}
/* Ability IDs (pokemonTokuseiData, the Gen-3 numbering fn_8022DCB8 and
 * fn_802274F0 switch on). */
enum{AB_TRACE=0x24,AB_INTIMIDATE=0x16,AB_LEVITATE=0x1A,AB_CLEAR_BODY=0x1D,AB_HYPER_CUTTER=0x34,AB_WHITE_SMOKE=0x49,
     AB_BATTLE_ARMOR=0x04,AB_VOLT_ABSORB=0x0A,AB_WATER_ABSORB=0x0B,AB_COMPOUND_EYES=0x0E,AB_FLASH_FIRE=0x12,
     AB_HUGE_POWER=0x25,AB_THICK_FAT=0x2F,AB_HUSTLE=0x37,AB_PLUS=0x39,AB_MINUS=0x3A,AB_GUTS=0x3E,
     AB_MARVEL_SCALE=0x3F,AB_OVERGROW=0x41,AB_BLAZE=0x42,AB_TORRENT=0x43,AB_SWARM=0x44,AB_PURE_POWER=0x4A,
     AB_SHELL_ARMOR=0x4B,
     AB_SPEED_BOOST=0x03,AB_STURDY=0x05,AB_LIMBER=0x07,AB_STATIC=0x09,AB_INSOMNIA=0x0F,AB_IMMUNITY=0x11,
     AB_SHIELD_DUST=0x13,AB_STICKY_HOLD=0x3C,AB_OWN_TEMPO=0x14,AB_ROUGH_SKIN=0x18,AB_EFFECT_SPORE=0x1B,AB_SYNCHRONIZE=0x1C,
     AB_NATURAL_CURE=0x1E,AB_SERENE_GRACE=0x20,AB_POISON_POINT=0x26,AB_INNER_FOCUS=0x27,AB_MAGMA_ARMOR=0x28,
     AB_WATER_VEIL=0x29,AB_EARLY_BIRD=0x30,AB_FLAME_BODY=0x31,AB_KEEN_EYE=0x33,AB_SHED_SKIN=0x3D,
     AB_ROCK_HEAD=0x45,AB_VITAL_SPIRIT=0x48,AB_SUCTION_CUPS=0x15,AB_OBLIVIOUS=0x0C,AB_LIQUID_OOZE=0x40,
     AB_SOUNDPROOF=0x2B,AB_WONDER_GUARD=0x19,AB_COLOR_CHANGE=0x10,AB_FORECAST=0x3B,AB_TRUANT=0x36,AB_DAMP=0x06,AB_PRESSURE=0x2E,AB_CUTE_CHARM=0x38,
     AB_SHADOW_TAG=0x17,AB_ARENA_TRAP=0x47,AB_MAGNET_PULL=0x2A,AB_LIGHTNING_ROD=0x1F};
/* The names the ability messages print, by ability ID. */
static const char *ability_name(unsigned ability)
{
    static const char *const names[]={"ability","Stench","Drizzle","Speed Boost","Battle Armor","Sturdy","Damp","Limber",
        "Sand Veil","Static","Volt Absorb","Water Absorb","Oblivious","Cloud Nine","Compoundeyes","Insomnia","Color Change",
        "Immunity","Flash Fire","Shield Dust","Own Tempo","Suction Cups","Intimidate","Shadow Tag","Rough Skin","Wonder Guard",
        "Levitate","Effect Spore","Synchronize","Clear Body","Natural Cure","Lightningrod","Serene Grace","Swift Swim",
        "Chlorophyll","Illuminate","Trace","Huge Power","Poison Point","Inner Focus","Magma Armor","Water Veil","Magnet Pull",
        "Soundproof","Rain Dish","Sand Stream","Pressure","Thick Fat","Early Bird","Flame Body","Run Away","Keen Eye",
        "Hyper Cutter","Pickup","Truant","Hustle","Cute Charm","Plus","Minus","Forecast","Sticky Hold","Shed Skin","Guts",
        "Marvel Scale","Liquid Ooze","Overgrow","Blaze","Torrent","Swarm","Rock Head","Drought","Arena Trap","Vital Spirit",
        "White Smoke","Pure Power","Shell Armor","Cacophony","Air Lock"};
    return names[ability<sizeof names/sizeof *names?ability:0];
}
/* fightFloorCheckFightOutPokemonPtrAryPokemonTokuseiDataId(0, ability, 0,
 * 0): side 0 with no Pokemon given counts every Pokemon out, on either
 * side (so a foe's Minus powers up a Plus too). */
static int ability_out(const C3GeneralBattle *b,unsigned ability)
{for(unsigned s=0;s<2;++s)for(unsigned i=0;i<b->active_count;++i){const C3GeneralMon *m=cat(b,s*2+i);
    if(m&&m->hp&&m->ability==ability)return 1;}return 0;}
/* fn_802274F0: a Levitate defender takes no Ground (type 4) move; the
 * move misses with miss message 4 (lbl_80478D78[6]) instead of the type
 * table's "doesn't affect". */
static int levitates(const C3GeneralMon *d,unsigned type){return d->ability==AB_LEVITATE&&type==4;}
/* Intimidate on each appearance: fn_8022DCB8 case 0x16 marks it with
 * DoIkakuFlag (status 0x116, cleared on every send-out by fn_80206A04), and
 * WS_IKAKU (fn_80214CB0 / fn_80214CFC) runs the drop on every Pokemon out
 * that is not the user's ally. The drop itself is the sub-script at
 * 0x8037960A, not decoded here; this follows Ruby/Sapphire's
 * BattleScript_IntimidateActivates, which Colosseum's engine derives from:
 * Clear Body, Hyper Cutter and White Smoke stop it with a message, a
 * Pokemon already at -6 is passed over without one, Mist does not stop it. */
static int intimidate(C3GeneralBattle *b,unsigned pos)
{
    C3GeneralMon *m=at(b,pos);
    if(!m||!m->hp||m->ability!=AB_INTIMIDATE||!(m->entrance&1u))return 1;
    m->entrance&=(uint8_t)~1u;
    for(unsigned i=0;i<b->active_count;++i){unsigned d=(1u-pos/2u)*2u+i;C3GeneralMon *y=at(b,d);
        if(!y||!y->hp)continue;
        const char *guard=y->ability==AB_CLEAR_BODY?"Clear Body":y->ability==AB_HYPER_CUTTER?"Hyper Cutter":
                          y->ability==AB_WHITE_SMOKE?"White Smoke":NULL;
        if(guard){if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s prevented %s's Intimidate from working!",who(b,d),guard,who(b,pos)))return 0;continue;}
        if(y->stages[0]<=-6)continue;
        --y->stages[0];
        /* The stat event names the Pokemon whose stage fell (the view's
         * stage tracking reads the actor). */
        unsigned before=b->event_count;
        if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's Intimidate cuts %s's ATTACK!",who(b,pos),who(b,d)))return 0;
        if(b->event_count>before){b->events[before].stat=0;b->events[before].stat_delta=-1;}
    }
    return 1;
}
/* Trace (fn_8022E1F8): the ability of one foe out, drawn even if there is
 * only one, until the holder leaves. The copy makes no entrance of its own.
 * Without a foe the mark waits for the next pass. 0x7611. */
static int trace_foe(C3GeneralBattle *b,unsigned pos)
{
    C3GeneralMon *m=at(b,pos),*foes[2];unsigned n=0,r;
    if(!m||!m->hp||m->ability!=AB_TRACE||!(m->entrance&2u))return 1;
    for(unsigned i=0;i<b->active_count;++i){C3GeneralMon *y=at(b,(1u-pos/2u)*2u+i);if(y&&y->hp)foes[n++]=y;}
    if(!n)return 1;
    if(!roll(b,n,&r))return 0;
    m->entrance&=(uint8_t)~2u;
    if(!m->own_ability)m->own_ability=(uint8_t)(m->ability+1u);
    m->ability=foes[r]->ability;
    return say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s TRACED\n%s's %s!",who(b,pos),foes[r]->name,ability_name(m->ability));
}
/* fn_8022E314 and fn_8022E1C4, at the battle's start and once an action, or
 * every replacement, is over (:9603, fn_8022FE80): every Intimidate that is
 * due, then every Trace. */
static int entrance_pass(C3GeneralBattle *b)
{
    for(unsigned i=0;i<4;++i)if(field_order[i]%2u<b->active_count&&!intimidate(b,field_order[i]))return 0;
    for(unsigned i=0;i<4;++i)if(field_order[i]%2u<b->active_count&&!trace_foe(b,field_order[i]))return 0;
    return 1;
}
/* Weather (#102). Rain Dance, Sunny Day, Sandstorm and Hail write the
 * floor's counted state (WS_WEATHER_CHANGE: 0x55 for a sandstorm, message
 * 0x40 "But it failed!" when it cannot be written) for 5 turns. As in Ruby /
 * Sapphire the move fails while the same weather is up and otherwise
 * replaces any other. Texts follow Ruby / Sapphire. */
static const char *const weather_start[5]={"","The sunlight got bright!","It started to rain!","A sandstorm brewed!","It started to hail!"};
static int set_weather(C3GeneralBattle *b,unsigned a,unsigned w)
{
    if(b->weather==w)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
    b->weather=(uint8_t)w;b->weather_turns=5;b->weather_permanent=0;
    return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s",weather_start[w]);
}
/* fn_8022E410 on a Pokemon's appearance: Drizzle (2) writes floor state
 * 0x50, Sand Stream (0x2D) 0x51, Drought (0x46) 0x4F, each only when it
 * can be written (not already up), and those states outrank a move's
 * weather. */
static int forecast_pass(C3GeneralBattle *b);
static int cures_pass(C3GeneralBattle *b,int count);
static void weather_ability(C3GeneralBattle *b,unsigned pos)
{
    C3GeneralMon *m=at(b,pos);
    if(!m||!m->hp)return;
    unsigned w=m->ability==AB_DRIZZLE?W_RAIN:m->ability==AB_SAND_STREAM?W_SAND:m->ability==AB_DROUGHT?W_SUN:W_NONE;
    if(!w||(b->weather==w&&b->weather_permanent))return;
    b->weather=(uint8_t)w;b->weather_turns=0;b->weather_permanent=1;
    (void)say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,w==W_RAIN?"%s's Drizzle made it rain!":
              w==W_SAND?"%s's Sand Stream whipped up a sandstorm!":"%s's Drought intensified the sun's rays!",who(b,pos));
    (void)forecast_pass(b);   /* op E7 at 0x803796D5, in all three scripts */
}
static void take_type(C3GeneralMon *m,uint8_t type);
/* Forecast (fn_8022EC40, script 0x803796D7): Castform takes the weather's
 * type and form, unless it has that type already. A sandstorm counts as none;
 * so does any weather that Cloud Nine or Air Lock holds down. No draw.
 * playanimation 0 (fn_80221104): special 0x81 as it was, the new model, then
 * that form's special. */
static int forecast(C3GeneralBattle *b,unsigned pos)
{
    static const uint8_t type[5]={0,10,11,0,15},shows[5]={0x83,0x84,0x85,0x83,0x82};
    static const uint16_t form[5]={C3_GB_CASTFORM,C3_GB_CASTFORM_SUN,C3_GB_CASTFORM_RAIN,C3_GB_CASTFORM,C3_GB_CASTFORM_HAIL};
    C3GeneralMon *m=at(b,pos);
    if(!m||!m->hp||m->species!=C3_GB_CASTFORM||m->ability!=AB_FORECAST)return 1;
    unsigned w=weather_now(b,1);
    if(m->types[0]==type[w]||m->types[1]==type[w])return 1;
    take_type(m,type[w]);
    uint32_t at0=b->event_count;
    if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s","")||!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s transformed!",who(b,pos)))return 0;
    if(at0<b->event_count)b->events[at0].special=0x81;
    if(at0+1<b->event_count){b->events[at0+1].special=shows[w];b->events[at0+1].form=form[w];}
    return 1;
}
/* fn_8022EB9C over everyone out. */
static int forecast_pass(C3GeneralBattle *b)
{
    for(unsigned i=0;i<4;++i)if(field_order[i]%2u<b->active_count&&!forecast(b,field_order[i]))return 0;
    return 1;
}
/* A Pokemon's appearance (fn_8022E410): its weather and Forecast act at once
 * (Cloud Nine and Air Lock: everyone's Forecast), Intimidate and Trace are due
 * at the next entrance_pass. */
static void on_entry(C3GeneralBattle *b,unsigned pos)
{
    C3GeneralMon *m=at(b,pos);
    weather_ability(b,pos);
    if(m&&m->ability==AB_FORECAST)(void)forecast(b,pos);
    if(m&&(m->ability==AB_CLOUD_NINE||m->ability==AB_AIR_LOCK))(void)forecast_pass(b);
    if(m&&m->hp)m->entrance=m->ability==AB_INTIMIDATE?1u:m->ability==AB_TRACE?2u:0u;
}
static int order_actors(C3GeneralBattle *b,const C3BattlePack *p,const C3GeneralCommand *cmd,int use_pri,uint8_t ary[4]);
/* After every send-out line (fightActionFlowKaisiPost): the appearances from
 * the fastest to the slowest, so the slowest one's weather stays, then the
 * pass; the turn's shared roll (0x5B) is drawn last. */
static int start_abilities(C3GeneralBattle *b)
{
    uint8_t ary[4];
    /* The leads' first-turn count (status 0xED): 2 on the send-out, less 1
     * at the battle's start (fn_80213558 mode 0 from fightSeqInit). */
    for(unsigned s=0;s<2;++s)for(unsigned a=0;a<b->active_count;++a)if(b->active[s][a]!=NO_MON)b->party[s][b->active[s][a]].fresh=1;
    if(!order_actors(b,NULL,NULL,0,ary))return 0;
    for(unsigned i=0;i<4;++i)if(ary[i]!=NO_MON)on_entry(b,ary[i]);
    if(!entrance_pass(b)||!cures_pass(b,1))return 0;
    meets(b);return c3_battle_rng_next16(&b->rng,&b->quick_claw_roll);
}
static const char *const stat_names[7]={"ATTACK","DEFENSE","SP. ATK","SP. DEF","SPEED","accuracy","evasiveness"};
/* fn_8021B910: the sum is clamped at 6 and -6 (a +2 at +5 lands on +6, still
 * "sharply"); only a stage already at its limit won't go further. */
static int change_stage(C3GeneralBattle *b,unsigned pos,unsigned stage,int delta)
{
    C3GeneralMon *m=at(b,pos);if(!m||!m->hp)return 1;
    int now=m->stages[stage],next=now+delta;
    next=next>6?6:next<-6?-6:next;
    if(next==now)return say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s won't go %s!",who(b,pos),stat_names[stage],delta>0?"higher":"lower");
    m->stages[stage]=(int8_t)next;
    unsigned before=b->event_count;
    if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s %s%s!",who(b,pos),stat_names[stage],
            delta>1?"sharply ":delta<-1?"harshly ":"",delta>0?"rose":"fell"))return 0;
    if(b->event_count>before){b->events[before].stat=(int8_t)stage;b->events[before].stat_delta=(int8_t)delta;}
    return 1;
}
/* fn_8021B910 for a drop a foe's move causes: Clear Body (0x1D) and White
 * Smoke (0x49) stop any, Keen Eye (0x33) accuracy's, Hyper Cutter (0x34)
 * Attack's. Only a move that does nothing else (loud) says so (fight_common
 * 0x760F, 0x7618); a side effect is stopped, or finds the stage at its
 * floor, without a message. */
static int lower_stage(C3GeneralBattle *b,unsigned pos,unsigned stage,int delta,int loud)
{
    C3GeneralMon *m=at(b,pos);if(!m||!m->hp)return 1;
    /* Mist (side joutai 0x4C) first (#120): a primary drop says 0x7592
     * "{1e} is protected by MIST!", a side effect is stopped silently. */
    if(b->mist[pos/2])return !loud||say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s is protected by MIST!",who(b,pos));
    if(m->ability==AB_CLEAR_BODY||m->ability==AB_WHITE_SMOKE)
        return !loud||say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s prevents stat loss!",who(b,pos),ability_name(m->ability));
    if((m->ability==AB_KEEN_EYE&&stage==5)||(m->ability==AB_HYPER_CUTTER&&stage==0))
        return !loud||say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s prevents %s loss!",who(b,pos),ability_name(m->ability),stat_names[stage]);
    if(m->stages[stage]<=-6&&!loud)return 1;
    return change_stage(b,pos,stage,delta);
}
/* The drop finds the stage at its floor (fn_8021B910 then marks the move as
 * missed, 0x40); one that Mist or an ability stops still counts as a hit. */
static int at_floor(C3GeneralBattle *b,unsigned pos,unsigned stage)
{
    const C3GeneralMon *m=at(b,pos);
    return m&&m->stages[stage]<=-6&&!b->mist[pos/2]&&m->ability!=AB_CLEAR_BODY&&m->ability!=AB_WHITE_SMOKE&&
           !(m->ability==AB_KEEN_EYE&&stage==5)&&!(m->ability==AB_HYPER_CUTTER&&stage==0);
}
/* fn_802249B8: a status condition. Insomnia (0x0F) and Vital Spirit (0x48)
 * stop sleep, Immunity (0x11) poison, Water Veil (0x29) burns, Magma Armor
 * (0x28) and sunshine freezing, Limber (7) paralysis; then the types. `by`
 * is the position whose ability causes it (NO_MON: a move); `loud` (its
 * primary or certain mode) names the ability that stops it: a move's
 * certain side effect and Synchronize, not Static and the other contact
 * abilities. A poison, burn or paralysis that lands is left in sync_status
 * for Synchronize (floor flag 0x4000, lbl_8047B628). */
/* fightOutPokemonInitJoutaiKeep: a Pokemon's multi-turn moves end (the
 * locked move 0x22, Bide 0x0C, Thrash 0x0D, Rollout 0x2F, Fury Cutter 0x2E). */
static void cancel_multi(C3GeneralMon *m)
{m->rampage=0;m->rampage_turns=0;m->rampage_count=0;m->rollout=0;m->lock_target=0;m->fury=0;
 m->uproar=0;m->uproar_count=0;m->uproar_stop=0;
 m->bide=0;m->bide_count=0;m->bide_by=0;m->bide_damage=0;}
/* fn_8021C638: an uproar (0x0B) on any Pokemon out keeps m awake, unless
 * it is Soundproof (0x2B). */
static int kept_awake(const C3GeneralBattle *b,const C3GeneralMon *m)
{
    if(m->ability==AB_SOUNDPROOF)return 0;
    for(unsigned q=0;q<4;++q){const C3GeneralMon *u=at((C3GeneralBattle *)b,q);if(u&&u->hp&&u->uproar)return 1;}
    return 0;
}
/* jumpifcantmakeasleep's table 0x80279D9C: 0x75A6 for the uproarer, else 0x75A7. */
static const char *awake_text(const C3GeneralMon *m)
{return m->uproar?"But %s can't sleep in an UPROAR!":"But the UPROAR kept %s awake!";}
/* ppreduce on a slot (the hidden stand-in rule of use_move). */
static void spend_pp(C3GeneralMon *m,unsigned slot)
{
    if(slot>=4||!m->pp[slot])return;
    if(m->hidden>>slot&1u){unsigned left=m->pp[slot]-1u;m->own_pp[slot]=(uint8_t)(left<m->own_pp_max[slot]?left:m->own_pp_max[slot]);}
    else --m->pp[slot];
}
/* What a move costs beyond that one PP. own: the slot's own move is meant,
 * whatever Mimic has put over it. */
static void spend_more(C3GeneralMon *m,unsigned slot,unsigned n,int own)
{
    if(slot>=4)return;
    uint8_t *pp=(m->hidden|(own?m->mimicked:0u))>>slot&1u?&m->own_pp[slot]:&m->pp[slot];
    *pp=(uint8_t)(*pp>n?*pp-n:0u);
}
/* pokemonSearchWazaDataId: the slot that holds a move of the Pokemon's own;
 * one it only called costs nothing more. */
static void spend_known(C3GeneralMon *m,uint16_t id,unsigned n)
{for(unsigned k=0;k<4;++k)if(m->own_moves[k]==id){spend_more(m,k,n,1);return;}}
/* fn_801F3624(0x2E): the others out with Pressure, a's partner too, or the
 * foes alone. */
static unsigned pressure_count(const C3GeneralBattle *b,unsigned a,int foes)
{
    unsigned n=0;
    for(unsigned q=0;q<4;++q){const C3GeneralMon *m=q==a||(foes&&q/2u==a/2u)?NULL:cat(b,q);n+=m&&m->hp&&m->ability==AB_PRESSURE;}
    return n;
}
/* ppreduce's rule (fn_8022808C) for what Pressure adds: by the range of the
 * move used, one for each holder it reaches, else one when its target holds
 * it. A target that is gone, or none, is the first foe up. */
static unsigned pressure_on(const C3GeneralBattle *b,unsigned a,unsigned range,unsigned target)
{
    if(range==6)return pressure_count(b,a,0);
    if(range==4||range==7)return pressure_count(b,a,1);
    if(range==2||range==5||target==a)return 0;
    const C3GeneralMon *y=target<4?cat(b,target):NULL;
    for(unsigned i=0;i<2&&!(y&&y->hp);++i)y=cat(b,(1u-a/2u)*2u+i);
    return y&&y->hp&&y->ability==AB_PRESSURE;
}
static int status_guard(const C3GeneralMon *m,unsigned status)
{
    switch(status){
    case C3_GB_SLEEP:return m->ability==AB_INSOMNIA||m->ability==AB_VITAL_SPIRIT;
    case C3_GB_POISON:case C3_GB_TOXIC:return m->ability==AB_IMMUNITY;
    case C3_GB_BURN:return m->ability==AB_WATER_VEIL;
    case C3_GB_FREEZE:return m->ability==AB_MAGMA_ARMOR;
    case C3_GB_PARALYSIS:return m->ability==AB_LIMBER;
    default:return 0;
    }
}
static const char *const status_prevented[]={"","sleep","poisoning","burns","freezing","paralysis","poisoning"};
static int status_type_guard(const C3GeneralMon *m,unsigned status)
{
    if(status==C3_GB_POISON||status==C3_GB_TOXIC)return m->types[0]==3||m->types[1]==3||m->types[0]==8||m->types[1]==8;
    if(status==C3_GB_BURN)return m->types[0]==10||m->types[1]==10;
    if(status==C3_GB_FREEZE)return m->types[0]==15||m->types[1]==15;
    return 0;
}
static int inflict_by(C3GeneralBattle *b,unsigned pos,unsigned status,unsigned by,int loud)
{
    static const char *const text[]={"","%s fell asleep!","%s was poisoned!","%s was burned!","%s was frozen solid!",
        "%s is paralyzed! It may be unable to move!","%s is badly poisoned!"};
    static const char *const caused[]={"","%s's %s made %s sleep.","%s's %s poisoned %s!","%s's %s burned %s!","%s's %s froze %s solid!",
        "%s's %s paralyzed %s! It may be unable to move!","%s's %s poisoned %s!"};
    C3GeneralMon *m=at(b,pos),*src=by<4?at(b,by):NULL;unsigned r;
    if(!m||!m->hp)return 1;
    if(status==C3_GB_SLEEP&&kept_awake(b,m))return 1;   /* SetMoveEffect case 8: silent */
    int spoken=loud&&status!=C3_GB_SLEEP&&status!=C3_GB_FREEZE;
    if(status_guard(m,status)){
        if(!spoken)return 1;
        if(src)return say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s prevents %s's %s from working!",who(b,pos),ability_name(m->ability),who(b,by),ability_name(src->ability));
        return say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s prevents %s!",who(b,pos),ability_name(m->ability),status_prevented[status]);
    }
    if(status_type_guard(m,status)){
        if(!spoken||!src)return 1;
        return say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s had no effect on %s!",who(b,by),ability_name(src->ability),who(b,pos));
    }
    if(m->status||(status==C3_GB_FREEZE&&weather_now(b,1)==W_SUN))return 1;
    m->status=(uint8_t)status;m->toxic_count=0;
    /* Put to sleep or frozen: its multi-turn moves end (fn_80200B10). */
    if(status==C3_GB_SLEEP||status==C3_GB_FREEZE)cancel_multi(m);
    if(status==C3_GB_SLEEP){if(!roll(b,4,&r))return 0;m->status_turns=(uint8_t)(2+r);}
    if(status!=C3_GB_SLEEP&&status!=C3_GB_FREEZE)b->sync_status=(uint8_t)status;
    unsigned before=b->event_count;
    if(!(src?say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,caused[status],who(b,by),ability_name(src->ability),who(b,pos)):
             say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,text[status],who(b,pos))))return 0;
    if(b->event_count>before)b->events[before].status=(uint8_t)status;
    return 1;
}
static int inflict(C3GeneralBattle *b,unsigned pos,unsigned status){return inflict_by(b,pos,status,NO_MON,0);}
/* {1f} / {20} in a story battle (_msgctrlSideName, fight_common 0x7689 /
 * 0x768A, 0x768B / 0x768C): the hero's side is "Ally", the other "Foe". */
static const char *side_word(const C3GeneralBattle *b,unsigned s){return s==b->viewer?"Ally":"Foe";}
/* A Pokemon leaving the field (switched out, dragged out, fainted): its
 * stages and move states go, and any Pokemon its Mean Look held is let go
 * (fn_80232D28 / fn_80232FE4 clear joutai 0x16 whose user is leaving). */
static void leave_field(C3GeneralBattle *b,unsigned pos)
{
    C3GeneralMon *m=at(b,pos);
    if(m){memset(m->stages,0,sizeof m->stages);m->confusion=0;m->charge=0;m->vanish=0;m->flash_fire=0;
        m->trapped_by=0;m->focus_energy=0;m->curled=0;m->minimized=0;m->identified=0;
        m->mud_sport=0;m->water_sport=0;m->charged=0;m->bond=0;m->grudge=0;m->rage=0;m->rooted=0;
        m->mirror_move=0;m->mirror_from[0]=0;m->mirror_from[1]=0;m->called_move=0;m->landed_move=0;m->landed_type=0;m->landed_by=0;
        m->last_move=0;m->disabled_move=0;m->disable_turns=0;m->encore_move=0;m->encore_slot=0;m->encore_turns=0;
        m->seeded_by=0;m->love=0;m->tormented=0;m->taunt=0;m->yawn=0;m->helping=0;m->loafing=0;m->entrance=0;m->shielded=0;m->carried=0;m->picked=0;
        m->recharge=0;m->flinch=0;   /* what it meets next time out is new (80206A04) */
        m->hit_physical=0;m->hit_special=0;m->hit_physical_by=0;m->hit_special_by=0;
        for(unsigned k=0;k<4;++k)if(m->mimicked>>k&1u){m->moves[k]=m->own_moves[k];m->pp[k]=m->own_pp[k];m->pp_max[k]=m->own_pp_max[k];}
        m->mimicked=0;
        m->cursed=0;m->choice_move=0;m->perish=0;m->snatch=0;m->stockpile=0;m->locked_by=0;m->locked_turns=0;m->imprison=0;m->coat=0;m->bound_by=0;m->bound_move=0;m->bound_turns=0;m->bound_count=0;
        cancel_multi(m);}
    /* fn_80232D28 / fn_80232FE4 also end the Attract of any Pokemon in love
     * with the one leaving; a Leech Seed it planted stays (#120). */
    for(unsigned s=0;s<2;++s)for(unsigned i=0;i<C3_GB_PARTY;++i){C3GeneralMon *o=&b->party[s][i];
        if(o->trapped_by==pos+1u)o->trapped_by=0;
        if(o->locked_by==pos+1u){o->locked_by=0;o->locked_turns=0;}
        /* fn_80232D28 / fn_80232FE4: a bind whose binder leaves ends quietly. */
        if(o->bound_by==pos+1u){o->bound_by=0;o->bound_move=0;o->bound_turns=0;o->bound_count=0;}
        if(o->love==pos+1u)o->love=0;
        /* A foe's Mirror Move record goes whoever set it, and this position's. */
        if(s!=pos/2){o->mirror_move=0;o->mirror_from[pos%2]=0;}}
}
/* A copied ability (Role Play) and Camouflage's type go when the Pokemon
 * leaves the field; a fainted one's still count for the rest of the move
 * that felled it, so they are dropped in switch_out and when the Pokemon is
 * next sent out. */
static void own_traits_back(C3GeneralMon *m)
{
    if(m->own_ability){m->ability=(uint8_t)(m->own_ability-1u);m->own_ability=0;}
    if(m->retyped){memcpy(m->types,m->own_types,sizeof m->types);m->retyped=0;}
}
/* Both types, until it leaves. */
static void take_type(C3GeneralMon *m,uint8_t type)
{
    if(!m->retyped){memcpy(m->own_types,m->types,sizeof m->own_types);m->retyped=1;}
    m->types[0]=m->types[1]=type;
}
/* Camouflage, Conversion 2 (0x7574). */
static int retype(C3GeneralBattle *b,unsigned pos,uint8_t type)
{
    take_type(at(b,pos),type);
    return say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s transformed into\nthe %s type!",who(b,pos),type_names[type]);
}
/* The slot holding move id, or -1 (none, 0xFFFF and Struggle never are). */
static int slot_of(const C3GeneralMon *m,uint16_t id)
{
    if(!id||id==0xFFFFu)return -1;
    for(unsigned k=0;k<4;++k)if(m->moves[k]==id)return (int)k;
    return -1;
}
/* fight_floor.c:460: a foe out that used Imprison knows this move now. Its
 * moves are compared as they are at each check, PP or not. */
static int sealed(const C3GeneralBattle *b,unsigned pos,uint16_t id)
{
    for(unsigned q=(1u-pos/2u)*2u,e=q+2u;id!=0x163&&q<e;++q){const C3GeneralMon *m=cat(b,q);
        if(m&&m->hp&&m->imprison&&slot_of(m,id)>=0)return 1;}
    return 0;
}
/* fightFloorCheckFightActionFightOutPokemonIrekaeSelect (fight_floor.c:506),
 * return 1: Mean Look, a bind or its own roots keep m in. */
static int held(const C3GeneralMon *m){return m->trapped_by||m->bound_by||m->rooted;}
/* The whole of it: 0 free to go, 1 held, 2 kept by the ability of the Pokemon
 * at *by. Every ability counts, the asker's own Shadow Tag does not free it
 * (that is Emerald's), and a partner's Magnet Pull keeps a Steel Pokemon too.
 * Baton Pass and Roar do not ask, nor does the place of a fainted one. */
static int kept_in(const C3GeneralBattle *b,unsigned pos,unsigned *by)
{
    static const uint8_t asked[3]={AB_SHADOW_TAG,AB_ARENA_TRAP,AB_MAGNET_PULL},order[4]={0,2,1,3};
    const C3GeneralMon *m=cat(b,pos);
    if(!m||!m->hp)return 0;
    if(held(m))return 1;
    for(unsigned i=0;i<3;++i){
        if(i==1&&(m->types[0]==2||m->types[1]==2||m->ability==AB_LEVITATE))continue;   /* Flying */
        if(i==2&&m->types[0]!=8&&m->types[1]!=8)continue;                       /* Steel alone */
        for(unsigned k=0;k<4;++k){unsigned q=order[k];const C3GeneralMon *o=cat(b,q);
            if(!o||!o->hp||o->ability!=asked[i]||q==pos||(i<2&&q/2==pos/2))continue;
            if(by)*by=q;
            return 2;}
    }
    return 0;
}
/* The move a lock on this slot holds: a called one, else the slot's own. */
static uint16_t lock_move(const C3GeneralMon *m,unsigned slot){return m->called_move?m->called_move:m->moves[slot&3u];}
/* Moveend case 14 (fight_range_8021FAD4.c:319), for Conversion 2: every
 * target of an action whose user is still up afterwards remembers the move
 * that landed on it, or that none did. The entry is wiped before the target
 * is tried and written by move_landed; `at` is the one being tried, whose old
 * entry comes back when the user falls. guess: at is only the target the
 * action was built with (fn_802128D0). a: the user as the action ends, a
 * Magic Coat's holder for what it sent back. */
typedef struct Landing {C3GeneralMon *m;unsigned a,at;uint16_t move;uint8_t type,by,guess;} Landing;
static void landing_undo(Landing *l)
{
    if(l->m&&l->m->hp){l->m->landed_move=l->move;l->m->landed_type=l->type;l->m->landed_by=l->by;}
    l->m=NULL;l->at=NO_MON;
}
static void landing_end(C3GeneralBattle *b,Landing *l){if(!alive(b,l->a))landing_undo(l);l->m=NULL;l->at=NO_MON;}
static void landing_start(C3GeneralBattle *b,Landing *l,unsigned d)
{
    if(l->at==d&&l->m){l->guess=0;return;}
    if(l->guess)landing_undo(l);else landing_end(b,l);
    l->guess=0;l->m=at(b,d);
    if(!l->m)return;
    l->at=d;l->move=l->m->landed_move;l->type=l->m->landed_type;l->by=l->m->landed_by;l->m->landed_move=0xFFFFu;
}
/* The target an action has before its move starts, by the move's range. */
static void landing_guess(C3GeneralBattle *b,Landing *l,unsigned range,unsigned target)
{
    unsigned foe=(1u-l->a/2u)*2u;
    if(range==2||range==5)return;
    if((range!=0&&range!=3)||target>=4||target==l->a||!alive(b,target))target=alive(b,foe)?foe:foe+1u;
    if(alive(b,target)){landing_start(b,l,target);l->guess=1;}
}
/* A move id of this type, chosen as `as`, has landed on d. Moveend case 15
 * (:353): the move as chosen, not one it called, is kept for d's Mirror Move
 * if row byte 10 allows it (byte 11 is King's Rock's). Only a move that
 * counts as a hit is: a miss, "But it failed!", "It doesn't affect" and a
 * stage already at its floor do not. Explosion's user is down before its
 * targets are struck, and leaves no entry of the first kind. */
static void move_landed(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d,uint16_t as,uint16_t id,unsigned type)
{
    C3GeneralMon *y=at(b,d);const uint8_t *mv=move_row(p,as);
    const uint8_t *used=move_row(p,id);
    if(y&&y->hp&&used&&be16(used+26)!=E_EXPLOSION){y->landed_move=id;y->landed_type=(uint8_t)type;y->landed_by=(uint8_t)(a+1u);}
    if(a==d||!y||!y->hp||!alive(b,a)||!mv||!mv[10])return;
    y->mirror_move=as;if(a/2!=d/2)y->mirror_from[a%2]=as;
}
/* fn_8021A054 / fightSeqMonomaneNGCheck: Mimic learns the move m last chose,
 * but for Metronome, Struggle, Sketch, Mimic (row byte 13), Shadow Rush and
 * "????", and none x has already. */
static int can_mimic(const C3BattlePack *p,const C3GeneralMon *x,const C3GeneralMon *m)
{const uint8_t *r=m->last_move<0x163u?move_row(p,m->last_move):NULL;return r&&r[13]&&slot_of(x,m->last_move)<0;}
/* fn_8021908C: Sketch takes any move the target last picked but Struggle,
 * itself, Shadow Rush and "????", and none of the user's own four. */
static int can_sketch(const C3BattlePack *p,const C3GeneralMon *x,uint16_t id)
{
    if(!move_row(p,id)||id==STRUGGLE||id==MOVE_SKETCH||id==SHADOW_RUSH||id==C3_SHADOW_HIDDEN_MOVE)return 0;
    for(unsigned k=0;k<4;++k)if(x->own_moves[k]==id)return 0;
    return 1;
}
/* The foes' own records, asked when the last one is gone. */
static unsigned mirror_list(const C3GeneralMon *m,uint16_t out[2])
{unsigned n=0;for(unsigned i=0;i<2;++i)if(m->mirror_from[i])out[n++]=m->mirror_from[i];return n;}
int c3_general_battle_trapped(const C3GeneralBattle *b,unsigned pos)
{
    if(!b||b->magic!=MAGIC||pos>=4)return 0;
    return kept_in(b,pos,NULL);
}
int c3_general_battle_switch_refusal(const C3GeneralBattle *b,unsigned pos,char *text,size_t size)
{
    unsigned by=0;int kept=b&&b->magic==MAGIC&&pos<4?kept_in(b,pos,&by):0;
    if(!text||!size)return kept;
    text[0]=0;
    if(kept==1)snprintf(text,size,"%s can't be switched out!",cat(b,pos)->name);
    if(kept==2)snprintf(text,size,"%s's %s\nprevents %s from\nswitching out!",who((C3GeneralBattle *)b,by),ability_name(cat(b,by)->ability),cat(b,pos)->name);
    return kept;
}
/* The faint command's part (fn_80224158): one of the hero's that fainted with
 * a higher level out among the foes, fainted ones too, loses friendship: more
 * when that is 30 levels or more. */
static void faint_friendship(C3GeneralBattle *b,unsigned pos)
{
    C3GeneralMon *m=at(b,pos);unsigned level,top=0;
    if(!m||pos/2||b->info.cpu_side0||!b->info.friendship)return;
    for(unsigned i=2;i<4;++i){const C3GeneralMon *y=at(b,i);if(y&&y->level>top)top=y->level;}
    level=m->level;
    if(top>level)befriend(m,top-level>=30u?C3_FRIEND_FAINT_FAR:C3_FRIEND_FAINT);
}
static int faint_message(C3GeneralBattle *b,unsigned pos)
{faint_friendship(b,pos);unmet(b,pos);return say(b,C3_GB_EVENT_FAINT,pos,pos,0,"%s fainted!",who(b,pos));}
/* announce 0: a move's hit, whose faint is told after the hit's own lines
 * (critical, hit count, effectiveness, drain) as in the original (#93). */
static int hurt_as(C3GeneralBattle *b,unsigned pos,unsigned amount,int announce)
{
    C3GeneralMon *m=at(b,pos);
    if(!m||!m->hp)return 1;
    if(!amount)amount=1;
    m->hp=(uint16_t)(amount>=m->hp?0:m->hp-amount);
    /* No message: the original only drains the HP bar (defect #54). */
    unsigned logged=b->event_count;
    if(!say(b,C3_GB_EVENT_HP,pos,pos,0,"%s",""))return 0;
    if(b->event_count>logged)b->events[logged].damage=(uint16_t)(amount>0xFFFFu?0xFFFFu:amount);
    if(!m->hp){
        if(announce&&!faint_message(b,pos))return 0;
        m->status=0;m->hyper=0;leave_field(b,pos);   /* fn_80223F1C: 0x3E goes too */
    }
    return 1;
}
static int hurt(C3GeneralBattle *b,unsigned pos,unsigned amount){return hurt_as(b,pos,amount,1);}
static void heal(C3GeneralBattle *b,unsigned pos,unsigned amount)
{
    C3GeneralMon *m=at(b,pos);if(!m||!m->hp)return;
    unsigned v=m->hp+amount;m->hp=(uint16_t)(v>m->max_hp?m->max_hp:v);
    say(b,C3_GB_EVENT_HP,pos,pos,0,"%s regained health.",who(b,pos));
}
/* HP set outright (never to nothing), up to the maximum: the bar alone. */
static int set_hp(C3GeneralBattle *b,unsigned pos,unsigned hp)
{
    C3GeneralMon *m=at(b,pos);unsigned was=m->hp,logged=b->event_count;
    m->hp=(uint16_t)(hp>m->max_hp?m->max_hp:hp);
    if(!say(b,C3_GB_EVENT_HP,pos,pos,0,"%s",""))return 0;
    if(b->event_count>logged&&m->hp<was)b->events[logged].damage=(uint16_t)(was-m->hp);
    return 1;
}
/* fn_802271E0's end, after any random factor: a Focus Band draws at every
 * hit, and one that works holds until its action is over (status 0x11A). It
 * or Endure (joutai 0x2C) leaves 1 HP. *how: 1 Endure, 2 the band, 0 not
 * asked for. */
static int band_roll(C3GeneralBattle *b,unsigned d,int *band)
{
    unsigned r;
    if(live_item(at(b,d))!=ITEM_FOCUS_BAND)return 1;
    if(!roll(b,100,&r))return 0;
    if(r<10)*band=1;
    return 1;
}
static void last_stand(const C3GeneralMon *y,uint32_t *v,int band,int *how)
{
    *how=0;
    if(*v<y->hp||(y->protect!=2&&!band))return;
    *v=y->hp-1u;*how=y->protect==2?1:2;
}
/* The bar for v, or for a hit that takes nothing. */
static int strike(C3GeneralBattle *b,unsigned d,uint32_t v){return v?hurt_as(b,d,v,0):set_hp(b,d,at(b,d)->hp);}
/* fn_8022631C's lines for it (0x75C9, 0x76BC), before the type's. */
static int stands(C3GeneralBattle *b,unsigned a,unsigned d,int how)
{
    char s[96];const C3GeneralMon *y=at(b,d);
    if(!how)return 1;
    if(how==1)snprintf(s,sizeof s,"%s ENDURED the hit!",who(b,d));
    else snprintf(s,sizeof s,"%s hung on by\nusing its %s!",who(b,d),y->item_name[0]?y->item_name:"FOCUS BAND");
    return tells(b,a,d,s);
}
/* Script 0x80379B61: a held item's few HP, the bar before 0x76BA. */
static int item_heals(C3GeneralBattle *b,unsigned pos,unsigned v,const char *name)
{
    C3GeneralMon *m=at(b,pos);
    return set_hp(b,pos,m->hp+(v?v:1u))&&
        say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s\nrestored its HP a little!",who(b,pos),m->item_name[0]?m->item_name:name);
}
static const char *item_label(const C3GeneralMon *m)
{
    static const char *const berries[]={"CHERI BERRY","CHESTO BERRY","PECHA BERRY","RAWST BERRY","ASPEAR BERRY","LEPPA BERRY","ORAN BERRY",
        "PERSIM BERRY","LUM BERRY","SITRUS BERRY","FIGY BERRY","WIKI BERRY","MAGO BERRY","AGUAV BERRY","IAPAPA BERRY"};
    static const char *const pinch[]={"LIECHI BERRY","GANLON BERRY","SALAC BERRY","PETAYA BERRY","APICOT BERRY","LANSAT BERRY","STARF BERRY"};
    const unsigned i=m->held_item;
    if(m->item_name[0])return m->item_name;
    if(i>=ITEM_CHERI_BERRY&&i<ITEM_CHERI_BERRY+15u)return berries[i-ITEM_CHERI_BERRY];
    if(i==ITEM_BERRY_JUICE)return "BERRY JUICE";
    if(i>=ITEM_LIECHI_BERRY&&i<ITEM_LIECHI_BERRY+7u)return pinch[i-ITEM_LIECHI_BERRY];
    return i==ITEM_WHITE_HERB?"WHITE HERB":i==ITEM_MENTAL_HERB?"MENTAL HERB":i==ITEM_CHOICE_BAND?"CHOICE BAND":"item";
}
/* A held item that acts once: its line, then it is gone (op 6A). */
static int item_spent(C3GeneralBattle *b,unsigned pos,const char *what)
{
    C3GeneralMon *m=at(b,pos);
    if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s\n%s",who(b,pos),item_label(m),what))return 0;
    m->held_item=0;m->item_name[0]=0;
    return 1;
}
/* The items that put something right, whenever they are asked: after each
 * strike (fn_8022B5C8), once an action is over and at the turn's end
 * (fn_8022BE2C, any mode). count: a Lum Berry that cured several problems
 * says so (0x76B6); after a strike it names the last of them (0x76B5). */
static int item_cures(C3GeneralBattle *b,unsigned pos,int count)
{
    static const char *const problem[]={"","sleep","poison","burn","ice","paralysis","poison"};
    static const char *const cured[]={"","woke it from its sleep!","cured poison!","healed its burn!","defrosted it!","cured paralysis!","cured poison!"};
    C3GeneralMon *m=at(b,pos);char s[48];
    if(!m||!m->hp)return 1;
    const unsigned item=live_item(m),had=m->status<=C3_GB_TOXIC?m->status:0u;
    int fits=0;
    switch(item){
    case ITEM_CHERI_BERRY:fits=had==C3_GB_PARALYSIS;break;
    case ITEM_CHESTO_BERRY:fits=had==C3_GB_SLEEP;break;
    case ITEM_PECHA_BERRY:fits=had==C3_GB_POISON||had==C3_GB_TOXIC;break;
    case ITEM_RAWST_BERRY:fits=had==C3_GB_BURN;break;
    case ITEM_ASPEAR_BERRY:fits=had==C3_GB_FREEZE;break;
    case ITEM_PERSIM_BERRY:
        if(!m->confusion)return 1;
        m->confusion=0;return item_spent(b,pos,"snapped it out of its confusion!");
    case ITEM_MENTAL_HERB:
        if(!m->love)return 1;
        m->love=0;return item_spent(b,pos,"cured its love problem!");
    case ITEM_LUM_BERRY:{const int both=had&&m->confusion;
        if(!had&&!m->confusion)return 1;
        snprintf(s,sizeof s,"cured its %s problem!",m->confusion?"confusion":problem[had]);
        m->status=0;m->status_turns=0;m->toxic_count=0;m->confusion=0;
        return item_spent(b,pos,both&&count?"normalized its status!":s);}
    case ITEM_WHITE_HERB:
        for(unsigned i=0;i<7;++i)if(m->stages[i]<0){m->stages[i]=0;fits=1;}
        return !fits||item_spent(b,pos,"restored its status!");
    default:return 1;
    }
    if(!fits)return 1;
    m->status=0;m->status_turns=0;m->toxic_count=0;
    return item_spent(b,pos,cured[had]);
}
/* fn_80230088 / fn_8022B5C8 over everyone out. */
static int cures_pass(C3GeneralBattle *b,int count)
{
    for(unsigned i=0;i<4;++i)if(field_order[i]%2u<b->active_count&&!item_cures(b,field_order[i],count))return 0;
    return 1;
}
/* A pinch berry's stage (0x762C), with a move's own animation. */
static int item_raises(C3GeneralBattle *b,unsigned pos,unsigned stage,int by)
{
    C3GeneralMon *m=at(b,pos);const uint32_t first=b->event_count;
    const int next=m->stages[stage]+by;
    m->stages[stage]=(int8_t)(next>6?6:next);
    if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"Using %s, the %s\nof %s %srose!",item_label(m),stat_names[stage],who(b,pos),by>1?"sharply\n":""))return 0;
    if(b->event_count>first){b->events[first].stat=(int8_t)stage;b->events[first].stat_delta=(int8_t)by;}
    m->held_item=0;m->item_name[0]=0;
    return 1;
}
/* fn_8022BE2C at the turn's end (mode 0, then mode 1). HP: Oran 10, Berry
 * Juice 20, Sitrus 30, and the five of a taste max HP/8, at half HP or less; the last confuse
 * whoever dislikes the taste (tasteDataGetAisyou: the stat its nature
 * lowers), past Safeguard, not through Own Tempo. Leppa: 10 PP to the first
 * move without any. At a quarter: a stage, Lansat's focus, Starf's two
 * stages of one of the five stats that can still rise. own: mode 2, the
 * holder's own idea in Hyper Mode: the HP items act at any HP but full, and
 * Leftovers is not one it may use (fn_8022A504's list). */
static int item_acts(C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,int own)
{
    static const char *const taste[]={"spicy","dry","sweet","bitter","sour"};
    static const uint8_t lowered[]={0,3,2,4,1},raised[]={0,1,4,2,3};
    C3GeneralMon *m=at(b,pos);const unsigned item=live_item(m);unsigned r;
    const int half=own?m->hp<m->max_hp:m->hp<=m->max_hp/2u,quarter=m->hp<=m->max_hp/4u;
    if(item==ITEM_LEFTOVERS)return own||m->hp>=m->max_hp||item_heals(b,pos,m->max_hp/16u,"LEFTOVERS");
    if(item==ITEM_ORAN_BERRY||item==ITEM_BERRY_JUICE||item==ITEM_SITRUS_BERRY)
        return !half||(set_hp(b,pos,m->hp+(item==ITEM_ORAN_BERRY?10u:item==ITEM_BERRY_JUICE?20u:30u))&&item_spent(b,pos,"restored health!"));
    if(item>=ITEM_FIGY_BERRY&&item<ITEM_FIGY_BERRY+5u){
        const unsigned t=item-ITEM_FIGY_BERRY,low=m->nature%5u;char name[C3_GB_NAME];
        if(!half)return 1;
        snprintf(name,sizeof name,"%s",item_label(m));
        if(!set_hp(b,pos,m->hp+(m->max_hp/8u?m->max_hp/8u:1u))||!item_spent(b,pos,"restored health!"))return 0;
        if(low!=lowered[t]||m->nature/5u==low)return 1;
        if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"For %s, the\n%s was too %s!",who(b,pos),name,taste[t]))return 0;
        if(m->confusion||m->ability==AB_OWN_TEMPO)return 1;
        if(!roll(b,4,&r))return 0;
        m->confusion=(uint8_t)(2u+r);
        return say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s became confused!",who(b,pos));}
    if(item==ITEM_LEPPA_BERRY){
        for(unsigned i=0;i<4;++i)if(m->moves[i]&&!m->pp[i]){char s[48],mn[C3_GB_NAME];
            c3_battle_pack_move_name(p,m->moves[i],mn);
            m->pp[i]=(uint8_t)(m->pp_max[i]<10u?m->pp_max[i]:10u);
            snprintf(s,sizeof s,"restored %s's PP!",mn);
            return item_spent(b,pos,s);}
        return 1;}
    if(item>=ITEM_LIECHI_BERRY&&item<ITEM_LIECHI_BERRY+5u){
        const unsigned stage=raised[item-ITEM_LIECHI_BERRY];
        return !quarter||m->stages[stage]>=6||item_raises(b,pos,stage,1);}
    if(item==ITEM_LANSAT_BERRY){
        if(!quarter||m->focus_energy)return 1;
        m->focus_energy=1;
        if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s used\n%s to hustle!",who(b,pos),item_label(m)))return 0;
        m->held_item=0;m->item_name[0]=0;return 1;}
    if(item==ITEM_STARF_BERRY){unsigned list[5],n=0;
        if(!quarter)return 1;
        for(unsigned i=0;i<5;++i)if(m->stages[raised[i]]<6)list[n++]=raised[i];
        return !n||(roll(b,n,&r)&&item_raises(b,pos,list[r],2));}
    return item_cures(b,pos,1);
}
/* fn_8022BB84, moveend case 9, last of all. King's Rock (soubi 0x1E, 10 in
 * 100): a move marked for it (row +0xB) that has taken HP in this action
 * makes the target flinch; the draw comes before whether it is still up.
 * Its flinch is a side effect like any other (fn_802249B8 state 8): Shield
 * Dust and Inner Focus stop it silently; on one that has acted it is gone
 * at the turn's end. Shell Bell (0x3E): an eighth of the HP this strike
 * took, at least 1, not to a full user. */
static int item_after_hit(C3GeneralBattle *b,unsigned a,unsigned d,const uint8_t *mv,unsigned lost,unsigned dealt)
{
    C3GeneralMon *x=at(b,a),*y=at(b,d);unsigned r;
    if(!x||!y||!mv)return 1;
    if(live_item(x)==ITEM_KINGS_ROCK&&dealt&&mv[11]==1){
        if(!roll(b,100,&r))return 0;
        if(r<10&&y->hp&&y->ability!=AB_SHIELD_DUST&&y->ability!=AB_INNER_FOCUS)y->flinch=1;}
    if(live_item(x)==ITEM_SHELL_BELL&&lost&&a!=d&&x->hp&&x->hp<x->max_hp)return item_heals(b,a,lost/8u,"SHELL BELL");
    return 1;
}
/* fn_8022D20C / fn_8022D2CC: Synchronize (0x1C) passes the poison, burn or
 * paralysis its holder just took to the other Pokemon of the exchange; bad
 * poison goes as plain poison. */
static int synchronize(C3GeneralBattle *b,unsigned pos,unsigned other)
{
    C3GeneralMon *m=at(b,pos);unsigned status=b->sync_status;
    if(!status||pos==other||!m||!m->hp||m->ability!=AB_SYNCHRONIZE)return 1;
    b->sync_status=0;
    return inflict_by(b,other,status==C3_GB_TOXIC?C3_GB_POISON:status,pos,1);
}
/* What Color Change may take of a strike of a's: its type + 1, or 0 when it
 * took no HP and for Struggle and Shadow Rush. */
static unsigned hue_of(C3GeneralBattle *b,uint16_t id,const uint8_t *mv,int lost)
{return lost&&id!=STRUGGLE&&id!=SHADOW_RUSH?move_type(b,id,mv)+1u:0u;}
/* fn_8022D6BC, after a strike on d that took HP. Color Change (0x10, 0x7607)
 * takes the type of any such strike its holder survives and does not have.
 * The others ask for contact (move data +6) and that a still stands (d may
 * have fainted, but for Cute Charm). Cute Charm (0x38, 0x7619), one time in
 * three: the roll is drawn first, then an Oblivious a, one in love already
 * or not of the other sex stops it silently. Rough Skin (0x18) takes a's max HP/16;
 * Effect Spore (0x1B), one time in ten, sleep, poison or paralysis
 * (lbl_8047E600); Poison Point (0x26), Static (9) and Flame Body (0x31) one
 * time in three. The rolls are drawn whatever a's own status is. */
static int touched(C3GeneralBattle *b,unsigned a,unsigned d,int contact,unsigned hue)
{
    static const uint8_t spore[3]={C3_GB_SLEEP,C3_GB_POISON,C3_GB_PARALYSIS};
    C3GeneralMon *x=at(b,a),*y=at(b,d);unsigned r,status=0;
    if(!x||!y)return 1;
    if(y->ability==AB_COLOR_CHANGE){
        if(!hue||!y->hp||y->types[0]==hue-1u||y->types[1]==hue-1u)return 1;
        take_type(y,(uint8_t)(hue-1u));
        return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s\nmade it the %s type!",who(b,d),ability_name(y->ability),type_names[hue-1u]);}
    if(!contact||!x->hp)return 1;
    switch(y->ability){
    case AB_CUTE_CHARM:
        if(!y->hp)return 1;
        if(!roll(b,3,&r))return 0;
        if(r||x->ability==AB_OBLIVIOUS||x->love||x->gender==y->gender||x->gender==2||y->gender==2)return 1;
        x->love=(uint8_t)(d+1u);
        return say(b,C3_GB_EVENT_MESSAGE,d,a,0,"%s's %s\ninfatuated %s!",who(b,d),ability_name(y->ability),who(b,a));
    case AB_ROUGH_SKIN:
        return hurt_as(b,a,x->max_hp/16u,0)&&say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s's Rough Skin hurt %s!",who(b,d),who(b,a))&&
               (x->hp||faint_message(b,a));
    case AB_EFFECT_SPORE:
        if(!roll(b,10,&r))return 0;
        if(r)return 1;
        if(!roll(b,3,&r))return 0;
        status=spore[r];break;
    case AB_POISON_POINT:status=C3_GB_POISON;break;
    case AB_STATIC:status=C3_GB_PARALYSIS;break;
    case AB_FLAME_BODY:status=C3_GB_BURN;break;
    default:return 1;
    }
    if(y->ability!=AB_EFFECT_SPORE){if(!roll(b,3,&r))return 0;if(r)return 1;}
    return inflict_by(b,a,status,d,0);
}
/* The end of a move's exchange, in the original's order: the target's
 * Synchronize, the abilities a strike sets off, the user's Synchronize,
 * everyone's cures (moveend case 8), the user's own item.
 * contact: a strike of a contact move that took HP; hue: hue_of; lost: the
 * HP it took; dealt: what the whole move has so far. */
static int after_hit(C3GeneralBattle *b,unsigned a,unsigned d,int contact,unsigned hue,const uint8_t *mv,unsigned lost,unsigned dealt)
{return synchronize(b,d,a)&&touched(b,a,d,contact,hue)&&synchronize(b,a,d)&&cures_pass(b,0)&&item_after_hit(b,a,d,mv,lost,dealt);}
/* fn_801F349C(0,6): the first Pokemon out with Damp, whoever's. */
static unsigned damp_holder(const C3GeneralBattle *b)
{
    for(unsigned k=0;k<4;++k){const C3GeneralMon *m=cat(b,field_order[k]);if(m&&m->hp&&m->ability==AB_DAMP)return field_order[k];}
    return NO_MON;
}
/* tryfaintmon (fn_80224158) after a's hit on d. Grudge (script 0x80379167,
 * 0x75EC): the move the attacker chose, not the one it called, loses all its
 * PP; not found, the slot in use does. A lock on it goes on. Destiny Bond
 * (0x80378D54): the attacker loses all its HP, 0x75BC, its faint, then the
 * target's; what the other targets' damage reads of it is kept until the
 * move is over. 2: it took the attacker with it; 0: the log is full. */
static int knock_out(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d,uint16_t chosen,unsigned slot,int bound,int grudged)
{
    C3GeneralMon *x=at(b,a),*y=at(b,d);
    if(y->hp)return 1;
    if(grudged&&x->hp){int k=slot_of(x,chosen);char gn[C3_GB_NAME];if(k<0)k=(int)(slot&3u);
        x->pp[k]=0;
        c3_battle_pack_move_name(p,x->moves[k],gn);
        if(!say(b,C3_GB_EVENT_MESSAGE,d,a,0,"%s's %s\nlost all its PP due to the GRUDGE!",who(b,a),gn))return 0;}
    if(bound&&x->hp){C3GeneralMon was=*x;
        if(!hurt_as(b,a,x->hp,0)||!say(b,C3_GB_EVENT_MESSAGE,d,a,0,"%s took\n%s with it!",who(b,d),who(b,a))||
           !faint_message(b,a)||!faint_message(b,d))return 0;
        was.friendship=x->friendship;was.friend_pool=x->friend_pool;
        *x=was;x->hp=0;x->hyper=0;return 2;}
    return faint_message(b,d);
}
/* moveend case 0 (fight_range_8021FAD4.c:141): a foe's hit that took HP from
 * a Pokemon in a Rage raises its Attack a stage (0x75B4), silent at +6. */
static int rage_builds(C3GeneralBattle *b,unsigned a,unsigned d)
{
    C3GeneralMon *y=at(b,d);unsigned before=b->event_count;
    if(!y||!y->rage||a/2==d/2||y->stages[0]>=6)return 1;
    ++y->stages[0];
    if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's RAGE is building!",who(b,d)))return 0;
    if(b->event_count>before){b->events[before].stat=0;b->events[before].stat_delta=1;}
    return 1;
}
/* moveend case 1 (fight_range_8021FAD4.c:159): a frozen Pokemon that a
 * damaging move of the Fire type hurt thaws (0x755F). It goes by the move's
 * row: neither Hidden Power nor Weather Ball does it. */
static int fire_thaws(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d,uint16_t id)
{
    C3GeneralMon *y=at(b,d);const uint8_t *mv=move_row(p,id);
    if(!y||!y->hp||a==d||y->status!=C3_GB_FREEZE||!mv||mv[2]!=10)return 1;
    y->status=0;
    return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s was defrosted!",who(b,d));
}
/* fn_80226914: damage dealt by a move or in confusion, not cut to the HP
 * left, is stored by a Pokemon using Bide. */
static void bide_store(C3GeneralMon *m,uint32_t v,unsigned from)
{if(m->bide){v+=m->bide_damage;m->bide_damage=(uint16_t)(v>0x7FFFu?0x7FFFu:v);m->bide_by=(uint8_t)(from+1u);}}
/* Thief and Covet's side effect (SetMoveEffect case 31, script 0x8037958A):
 * after the HP and its lines, before the faint, so a Pokemon knocked out is
 * robbed too. Where the battle kind reserves it (hero_steals), a foe's is a
 * plain hit, and so is that of a user whose own item is knocked off;
 * elsewhere that user steals, its own item lost. Sticky Hold (0x3C) keeps any item and says so; otherwise a user
 * holding nothing takes it, but for an Enigma Berry; the rest is silent.
 * The original equips it at the move's end: nothing reads it before then.
 * Its Sticky Hold branch jumps past the faint check (0x803798D8); how such a
 * knock-out is then told is not resolved, so the usual faint line stays. */
static int steal_item(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d,C3GeneralMon *x,C3GeneralMon *y,uint16_t id)
{
    if(b->info.hero_steals&&(a>=2||b->info.cpu_side0||x->knocked_off))return 1;
    if(!live_item(y))return 1;
    if(y->ability==AB_STICKY_HOLD){char mn[C3_GB_NAME];c3_battle_pack_move_name(p,id,mn);
        return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s made %s ineffective!",who(b,d),ability_name(y->ability),mn);}
    if(live_item(x)||y->held_item==ITEM_ENIGMA_BERRY)return 1;
    x->held_item=y->held_item;y->held_item=0;y->choice_move=0;
    if(y->item_name[0])memcpy(x->item_name,y->item_name,sizeof x->item_name);
    else snprintf(x->item_name,sizeof x->item_name,"ITEM %u",(unsigned)x->held_item);
    y->item_name[0]=0;
    return say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s stole %s's %s!",who(b,a),who(b,d),x->item_name);
}
/* Knock Off's side effect (fn_802249B8 case 54, script 0x8037913D), on a
 * target the hit left standing: its item is off, not gone. Sticky Hold
 * keeps it on; any battle kind, foes too. */
static int knock_off_item(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d,C3GeneralMon *y,uint16_t id)
{
    if(!y->hp||!live_item(y))return 1;
    if(y->ability==AB_STICKY_HOLD){char mn[C3_GB_NAME];c3_battle_pack_move_name(p,id,mn);
        return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s made %s ineffective!",who(b,d),ability_name(y->ability),mn);}
    y->knocked_off=1;y->choice_move=0;
    if(!y->item_name[0])snprintf(y->item_name,sizeof y->item_name,"ITEM %u",(unsigned)y->held_item);
    return say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s knocked off\n%s's %s!",who(b,a),who(b,d),y->item_name);
}
/* Assist's pool (fn_80215008): the moves shown by the user's own team mates
 * that can still battle, on the field or not, PP or not; row byte 14 is
 * clear for the ones the table 0x80279FA0 leaves out. */
static unsigned assist_pool(const C3GeneralBattle *b,const C3BattlePack *p,unsigned a,uint16_t out[24])
{
    unsigned n=0,s=a/2u;
    for(unsigned i=0;i<b->party_count[s]&&i<C3_GB_PARTY;++i){const C3GeneralMon *m=&b->party[s][i];
        if(i==b->active[s][a%2u]||!m->hp||(b->owner_split&&b->owner[s][i]!=a%2u))continue;
        for(unsigned k=0;k<4;++k){const uint8_t *mv=m->moves[k]?move_row(p,m->moves[k]):NULL;
            if(mv&&mv[14]&&n<24)out[n++]=m->moves[k];}}
    return n;
}
/* Metronome's pool (fn_80219E10, table 0x80279FA0): every move up to 354
 * but the ones its list leaves out, by id. The pack's row byte 12 is that
 * list, but for Focus Punch, which the table names too. */
static unsigned metronome_pool(const C3BattlePack *p,uint16_t out[354])
{
    unsigned n=0;
    for(unsigned id=1;id<=354&&id<p->moves;++id)if(id!=MOVE_FOCUS_PUNCH&&move_row(p,(uint16_t)id)[12])out[n++]=(uint16_t)id;
    return n;
}
static unsigned move_block(const C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,const C3GeneralMon *m,unsigned i);
/* Sleep Talk's pool (fn_80218D24): the slots Pokemon m at pos may choose
 * now, one without PP too, but for row byte 15's list (callers, Bide,
 * Focus Punch, Uproar and the two-turn moves). */
static unsigned sleep_talk_pool(const C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,const C3GeneralMon *m,uint8_t out[4])
{
    unsigned n=0;
    for(unsigned i=0;i<4;++i){unsigned code=move_block(b,p,pos,m,i);
        if((!code||code==6)&&move_row(p,m->moves[i])[15])out[n++]=(uint8_t)i;}
    return n;
}
/* fn_8022D394 (a move's end): a Pokemon whose ability now guards against
 * what it already has is cured, 0x7624. Only Role Play brings that about. */
static int ability_cures(C3GeneralBattle *b,unsigned pos)
{
    C3GeneralMon *m=at(b,pos);const char *what=NULL;
    if(!m||!m->hp)return 1;
    switch(m->ability){
    case AB_IMMUNITY:if(m->status==C3_GB_POISON||m->status==C3_GB_TOXIC)what="poison";break;
    case AB_LIMBER:if(m->status==C3_GB_PARALYSIS)what="paralysis";break;
    case AB_INSOMNIA:case AB_VITAL_SPIRIT:if(m->status==C3_GB_SLEEP)what="sleep";break;
    case AB_WATER_VEIL:if(m->status==C3_GB_BURN)what="burn";break;
    case AB_MAGMA_ARMOR:if(m->status==C3_GB_FREEZE)what="ice";break;
    case AB_OWN_TEMPO:if(m->confusion){m->confusion=0;what="confusion";}break;
    case AB_OBLIVIOUS:if(m->love){m->love=0;what="love";}break;
    default:break;
    }
    if(!what)return 1;
    if(m->ability!=AB_OWN_TEMPO&&m->ability!=AB_OBLIVIOUS){m->status=0;m->status_turns=0;m->toxic_count=0;}
    return say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s\ncured its %s problem!",who(b,pos),ability_name(m->ability),what);
}
/* The checks the status moves' scripts make before the accuracy roll
 * (0x80375FF6 sleep, 0x803765E1 poison, 0x80376AB9 bad poison, 0x80376B1D
 * paralysis, 0x80377CA2 Will-O-Wisp, 0x803769CF confusion): 1 goes on; the
 * move has ended with its message, failed (2) or still counting as a hit
 * (3: already so, or an ability stops it); 0 on an error. */
static int status_move_checks(C3GeneralBattle *b,const C3BattlePack *p,unsigned d,uint16_t effect,unsigned type)
{
    C3GeneralMon *y=at(b,d);const char *n=who(b,d),*f=NULL,*what=NULL;unsigned num,den,status;
    switch(effect){
    case E_SLEEP:status=C3_GB_SLEEP;break;
    case E_POISON:status=C3_GB_POISON;break;
    case E_TOXIC:status=C3_GB_TOXIC;break;
    case E_PARALYZE:status=C3_GB_PARALYSIS;break;
    case E_WILL_O_WISP:status=C3_GB_BURN;break;
    case E_CONFUSE:
        if(y->ability==AB_OWN_TEMPO)return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s prevents confusion!",n,ability_name(y->ability))?3:0;
        return !y->confusion?1:say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s is already confused!",n)?3:0;
    /* Swagger (0x803774C3) and Flatter (0x80377C3E): fn_80217D34, a target
     * already confused with the stat at +6 fails before the accuracy roll. */
    /* Roar / Whirlwind: Suction Cups (0x15) holds on first, 0x760D. */
    case E_ROAR:
        if(y->ability==AB_SUCTION_CUPS)return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s anchors itself with %s!",n,ability_name(y->ability))?3:0;
        /* then Ingrain's roots, 0x75E6. */
        return y->rooted?(say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s anchored itself with\nits roots!",n)?3:0):1;
    case E_SWAGGER:case E_FLATTER:
        return y->confusion&&y->stages[effect==E_SWAGGER?0:2]>=6?(say(b,C3_GB_EVENT_MESSAGE,d,d,0,"But it failed!")?2:0):1;
    /* Yawn (0x803780CF): Vital Spirit / Insomnia (0x7621), Safeguard
     * (0x757D), no accuracy roll, then a drowsy or statused target fails. */
    case E_YAWN:
        if(y->ability==AB_INSOMNIA||y->ability==AB_VITAL_SPIRIT)
            return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s made it ineffective!",n,ability_name(y->ability))?3:0;
        if(b->safeguard[d/2])return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s is protected by SAFEGUARD!",n)?2:0;
        return y->yawn||y->status||kept_awake(b,y)?(say(b,C3_GB_EVENT_MESSAGE,d,d,0,"But it failed!")?2:0):1;
    default:return 1;
    }
    int has=y->status==status||((y->status==C3_GB_POISON||y->status==C3_GB_TOXIC)&&(status==C3_GB_POISON||status==C3_GB_TOXIC));
    int guard=status_guard(y,status),failed=0;
    if(status==C3_GB_SLEEP){
        if(has)f="%s is already asleep!";
        else if(kept_awake(b,y))f=awake_text(y);
        else if(guard){f="%s stayed awake using its %s!";what=ability_name(y->ability);}
    }else if(status==C3_GB_BURN&&has)f="%s already has a burn.";
    else if(status==C3_GB_BURN&&status_type_guard(y,status)){f="It doesn't affect %s...";failed=1;}
    else if(guard)return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s prevents %s!",n,ability_name(y->ability),status_prevented[status])?3:0;
    else if(status==C3_GB_PARALYSIS&&!effectiveness(p,type,y,&num,&den)){f="But it failed!";failed=1;}
    else if(has)f=status==C3_GB_PARALYSIS?"%s is already paralyzed!":"%s is already poisoned.";
    else if(status_type_guard(y,status)){f="It doesn't affect %s...";failed=1;}
    if(!f&&y->status){f="But it failed!";failed=1;}
    if(!f)return 1;
    if(what)return say(b,C3_GB_EVENT_MESSAGE,d,d,0,f,n,what)?3:0;
    return say(b,C3_GB_EVENT_MESSAGE,d,d,0,f,n)?(failed?2:3):0;
}
static void check_outcome(C3GeneralBattle *b)
{
    int left[2]={0,0};
    for(unsigned s=0;s<2;++s)for(unsigned i=0;i<b->party_count[s];++i)left[s]|=b->party[s][i].hp!=0;
    /* fight_floor.c:1478: the foe's result is set first, the hero's over it;
     * only a kind that allows a draw keeps both (#120). */
    b->outcome=left[0]?(left[1]?C3_GB_RUNNING:C3_GB_WON):left[1]||(!b->link&&!b->info.draws)?C3_GB_LOST:C3_GB_DRAW;
}
static void take_move(const C3BattlePack *p,C3GeneralMon *m,unsigned k,uint16_t id)
{
    /* A lock goes on with the move it began with (status 0xF8). */
    if(!m->called_move&&(m->charge==k+1u||m->rampage==k+1u||m->bide==k+1u))m->called_move=m->moves[k];
    m->moves[k]=m->own_moves[k]=id;
    m->pp[k]=m->pp_max[k]=m->own_pp[k]=m->own_pp_max[k]=(uint8_t)move_pp(p,id,0);
    m->mimicked&=(uint8_t)~(1u<<k);m->sketched&=(uint8_t)~(1u<<k);
}
static C3GeneralEvent *told(C3GeneralBattle *b,uint32_t before)
{return b->event_count>before?&b->events[b->event_count-1u]:NULL;}
enum{SOUND_LEVEL_UP=0x4CA};
/* Script op 0x55 (fn_80165668): the script waits until it has played. */
static void jingle(C3GeneralBattle *b,uint16_t sound)
{
    const uint32_t n=b->event_count;C3GeneralEvent *e;
    say(b,C3_GB_EVENT_MESSAGE,255,255,0,"");
    if((e=told(b,n))!=NULL){e->sound=sound;e->hold=1;}
}
/* One level (fightPokemonGrowBasisStatus, script 0x80378724): the stats with
 * the effort earned so far, HP up by what the maximum gained, friendship, the
 * jingle and the line, the stat window twice, then each move of the level:
 * into a free slot, or the player is asked. */
static void grow(const C3BattlePack *p,C3GeneralBattle *b,unsigned index)
{
    C3GeneralMon *m=&b->party[0][index];const uint8_t *s=species_row(p,m->species);
    uint16_t old[6];C3GeneralEvent *e;uint32_t n;
    jingle(b,SOUND_LEVEL_UP);
    memcpy(old,m->stats,sizeof old);++m->level;++m->grown;
    for(unsigned j=0;j<6;++j)m->stats[j]=(uint16_t)compute_stat(j,be16(s+0x84+2*j),m->ivs[j]&31u,m->evs[j]+m->ev_gain[j],m->level,m->nature);
    m->max_hp=m->stats[0];
    if(m->hp&&m->max_hp>old[0])m->hp=(uint16_t)(m->hp+m->max_hp-old[0]);
    if(m->hp>m->max_hp)m->hp=m->max_hp;
    if(b->info.friendship)befriend(m,C3_FRIEND_LEVEL);
    say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s grew to\nLV. %u!",m->name,m->level);
    for(unsigned page=1;page<3;++page){
        n=b->event_count;say(b,C3_GB_EVENT_MESSAGE,255,255,0,"");
        if((e=told(b,n))==NULL)break;
        e->grew=(uint8_t)page;e->hold=1;
        for(unsigned j=0;j<6;++j)e->stats[j]=(uint16_t)(page==1?(m->stats[j]>old[j]?m->stats[j]-old[j]:0):m->stats[j]);}
    for(unsigned j=0;j<20;++j){
        const uint8_t *l=s+0xba+4*j;const uint16_t id=be16(l+2);int known=0,slot=-1;
        if(l[0]!=m->level||!id||id>=p->moves)continue;
        for(unsigned k=4;k--;){known|=m->own_moves[k]==id;if(!m->own_moves[k])slot=(int)k;}
        if(known||b->learn_count>=C3_GB_LEARNS)continue;
        C3GeneralLearn *w=&b->learn[b->learn_count++];memset(w,0,sizeof *w);w->mon=(uint8_t)index;w->move=id;
        if(slot>=0){char name[C3_GB_NAME];
            jingle(b,SOUND_LEVEL_UP);
            take_move(p,m,(unsigned)slot,id);w->slot=(uint8_t)slot;w->state=C3_GB_LEARN_DONE;
            if(!c3_battle_pack_move_name(p,id,name))snprintf(name,sizeof name,"?");
            say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s learned\n%s!",m->name,name);
        }else{n=b->event_count;say(b,C3_GB_EVENT_MESSAGE,255,255,0,"");
            if((e=told(b,n))!=NULL){e->learn=b->learn_count;e->hold=1;}}
    }
}
int c3_general_battle_learn(C3GeneralBattle *b,const C3BattlePack *p,unsigned index,int slot)
{
    if(!b||!p||b->magic!=MAGIC||index>=b->learn_count||b->learn[index].state!=C3_GB_LEARN_ASK)return 0;
    C3GeneralLearn *w=&b->learn[index];C3GeneralMon *m=&b->party[0][w->mon];
    if(slot<0){w->state=C3_GB_LEARN_REFUSED;return 1;}
    if(slot>3||!m->own_moves[slot]||c3_battle_pack_move_is_hm(p,m->own_moves[slot]))return 0;
    w->forgot=m->own_moves[slot];w->slot=(uint8_t)slot;w->state=C3_GB_LEARN_DONE;
    take_move(p,m,(unsigned)slot,w->move);return 1;
}
/* Experience owed for a fainted foe (fn_802232F4): giveExp * level / 7,
 * shared among the hero's Pokemon up that faced it; when any of them up holds
 * an EXP. SHARE (soubi 0x19), half of it, and the other half among the
 * holders, who may have a part of both. Then x1.5 each for a Lucky Egg
 * (0x28), a trainer's Pokemon and one from another trainer. A Shadow
 * Pokemon keeps its part from gauge level 3 down, without a line. */
static void award(const C3BattlePack *p,C3GeneralBattle *b,unsigned foe_index)
{
    C3GeneralMon *foe=&b->party[1][foe_index];
    unsigned met=0,shares=0;
    if(foe->paid)return;
    foe->paid=1;
    if(!b->info.get_exp){foe->participated=0;return;} /* fightFloorGetStatus 0x24 */
    for(unsigned i=0;i<b->party_count[0];++i)if(b->party[0][i].hp){
        met+=foe->participated>>i&1u;shares+=live_item(&b->party[0][i])==ITEM_EXP_SHARE;}
    if(!met&&!shares)return;
    uint32_t each=(uint32_t)foe->base_exp*foe->level/7u,held=0;
    if(shares){each/=2u;held=each/shares;if(!held)held=1;}
    if(met){each/=met;if(!each)each=1;}
    const uint8_t *fs=species_row(p,foe->species);
    for(unsigned i=0;i<b->party_count[0];++i){C3GeneralMon *m=&b->party[0][i];
        const unsigned item=live_item(m);uint32_t gain=0;
        if(!m->hp||m->level>=100)continue;
        if(foe->participated>>i&1u)gain=each;
        if(item==ITEM_EXP_SHARE)gain+=held;
        if(!gain)continue;
        if(item==ITEM_LUCKY_EGG)gain=gain*150u/100u;
        if(b->info.exp_bonus)gain=gain*150u/100u;
        if(m->foreign)gain=gain*150u/100u;
        if(m->shadow&&m->dp_max>0){if(c3_general_dark_level(m)>=3){m->exp+=gain;m->participated=1;}continue;}
        /* Effort (pokemonGetEffortFromPokemon): the foe species' giveEffort
         * (+0x90), twice with a Macho Brace, capped at 255 a stat and 510
         * in all; not to a Shadow Pokemon. */
        if(fs&&!m->shadow){unsigned total=0;
            for(unsigned j=0;j<6;++j)total+=m->evs[j]+m->ev_gain[j];
            for(unsigned j=0;j<6;++j){unsigned y=be16(fs+0x90+2*j)*(item==ITEM_MACHO_BRACE?2u:1u),have=m->evs[j]+m->ev_gain[j];
                if(have+y>255u)y=have<255u?255u-have:0;
                if(total+y>510u)y=total<510u?510u-total:0;
                m->ev_gain[j]=(uint16_t)(m->ev_gain[j]+y);total+=y;}}
        m->exp+=gain;m->participated=1;
        say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s gained%s\n%lu EXP. Points!",m->name,m->foreign?" a boosted":"",(unsigned long)gain);
        while(m->level<100&&m->exp>=exp_for(p,m->growth,m->level+1u))grow(p,b,i);
        if(m->level>=100)m->exp=exp_for(p,m->growth,100);
    }
    foe->participated=0;
}
/* Flail / Reversal (fn_80218A6C): HP*48/max HP, at least 1 while up,
 * against the table at 0x80279F7C. */
static unsigned flail_power(const C3GeneralMon *x)
{
    static const uint8_t lim[6]={1,4,9,16,32,48},pw[6]={200,150,100,80,40,20};
    unsigned k=x->max_hp?x->hp*48u/x->max_hp:0,i=0;if(!k&&x->hp)k=1;
    while(i<5&&k>lim[i])++i;
    return pw[i];
}
/* Low Kick (fn_802151C0): the target species' weight (+0x0C, 0.1 kg)
 * against the table at 0x80279F88. */
static unsigned low_kick_power(const C3BattlePack *p,const C3GeneralMon *y)
{
    const uint8_t *s=species_row(p,y->species);unsigned w=s?be16(s+12):0;
    return w<100?20u:w<250?40u:w<500?60u:w<1000?80u:w<2000?100u:120u;
}
/* fn_80232110's power / 2 (fightFloorCheckFightOutPokemonPtrAryJoutaiDataId):
 * Electric while any Pokemon up on either side has used Mud Sport, Fire
 * with Water Sport; two users count once. */
static unsigned sport_power(C3GeneralBattle *b,unsigned type,unsigned power)
{
    for(unsigned q=0;q<4;++q){const C3GeneralMon *m=at(b,q);
        if(m&&m->hp&&((type==13&&m->mud_sport)||(type==10&&m->water_sport)))return power/2u;}
    return power;
}
/* The row of a move m uses. Hidden Power's (fn_80217018, then
 * pokemonGetMezamerupower) has the type and power of m's IVs, taken in the
 * order HP, Attack, Defense, Speed, Sp. Atk, Sp. Def: their second bits
 * give 30..70, their first a type from Fighting to Dark, never Normal. */
static const uint8_t *mon_row(const C3BattlePack *p,const C3GeneralMon *m,uint16_t id,uint8_t row[56])
{
    static const uint8_t order[6]={0,1,2,5,3,4};
    const uint8_t *mv=move_row(p,id);unsigned odd=0,two=0,type;
    if(!mv||be16(mv+26)!=E_HIDDEN_POWER)return mv;
    for(unsigned i=0;i<6;++i){odd|=(m->ivs[order[i]]&1u)<<i;two|=(m->ivs[order[i]]>>1&1u)<<i;}
    type=1u+odd*15u/63u;
    memcpy(row,mv,56);row[2]=(uint8_t)(type>=9?type+1u:type);row[22]=0;row[23]=(uint8_t)(30u+two*40u/63u);
    return row;
}
/* The type a move hits with (Weather Ball changes with the weather). */
static unsigned move_type(C3GeneralBattle *b,uint16_t id,const uint8_t *mv)
{
    static const uint8_t ball[5]={0,10,11,5,15};unsigned w=weather_now(b,1);
    return id==MOVE_WEATHER_BALL&&w?ball[w]:mv[2];
}
/* WS_CRITICAL_CHECK's stages over the table at 0x80478D58: +1 for a
 * high-critical move or a Scope Lens, +2 with Focus Energy (#120), for
 * Chansey's Lucky Punch and Farfetch'd's Stick, at most 4.
 * doCriticalAttackFlag: colosseum and Mt. Battle kinds have none. Battle
 * Armor (4) and Shell Armor (0x4B) on the defender skip the roll (no draw)
 * and the hit is never critical. */
static int critical_roll(C3GeneralBattle *b,const C3GeneralMon *x,const C3GeneralMon *y,uint16_t id,const uint8_t *mv,int *critical)
{
    static const uint8_t table[5]={16,8,4,3,2};
    unsigned r,stage=(be16(mv+26)==E_HIGH_CRITICAL?1u:0u)+(x->focus_energy?2u:0u);
    if(live_item(x)==ITEM_SCOPE_LENS)++stage;
    if((live_item(x)==ITEM_LUCKY_PUNCH&&x->species==SPECIES_CHANSEY)||(live_item(x)==ITEM_STICK&&x->species==SPECIES_FARFETCHD))stage+=2u;
    *critical=0;
    if((!b->link&&!b->info.critical)||y->ability==AB_BATTLE_ARMOR||y->ability==AB_SHELL_ARMOR)return 1;
    if(!roll(b,table[stage>4?4:stage],&r))return 0;
    *critical=r==0;
    if(!*critical&&x->hyper&&id==SHADOW_RUSH){if(!roll(b,100,&r))return 0;*critical=r<90;}
    return 1;
}
/* Beat Up's strike by m (fn_80216A58, and fn_80216CF8 in the AI's estimate): the
 * two species' base Attack and Defense, m's level and the row's power. No
 * type, stage, ability, item or screen is asked. */
static uint32_t beat_up_damage(const C3BattlePack *p,const C3GeneralMon *m,const C3GeneralMon *y,unsigned power)
{
    const uint8_t *ms=species_row(p,m->species),*ys=species_row(p,y->species);
    unsigned def=ys?be16(ys+0x88):0;
    return (ms?be16(ms+0x86):0u)*power*(2u*m->level/5u+2u)/(def?def:1u)/50u+2u;
}
/* The type an item (soubi 0x1F..0x3C, table 0x80279ED0) strengthens and by
 * how much in a hundred, 0 for any other item. */
static unsigned type_item(unsigned item,unsigned type)
{
    static const uint8_t of[17][2]={{188,6},{199,8},{203,4},{204,5},{205,12},{206,17},{207,1},{208,13},{209,11},{210,2},{211,3},{212,15},
        {213,7},{214,14},{215,10},{216,16},{217,0}};
    if(item==220)return type==11?5u:0u;   /* Sea Incense */
    for(unsigned k=0;k<17;++k)if(of[k][0]==item)return of[k][1]==type?10u:0u;
    return 0;
}
/* fn_80232110: what a hit, a Pokemon's blow at itself, the AI's estimate and
 * Future Sight's store all start from. No draw. */
static uint32_t base_damage(C3GeneralBattle *b,unsigned a,unsigned d,uint16_t id,const uint8_t *mv,unsigned type,unsigned power,int critical)
{
    const C3GeneralMon *x=at(b,a),*y=at(b,d);
    const unsigned special=type>=10,w=weather_now(b,1),xi=live_item(x),yi=live_item(y);
    int as=x->stages[special?2:0],ds=y->stages[special?3:1];
    if(critical){if(as<0)as=0;if(ds>0)ds=0;}
    /* On the raw stats, before the stages, and the power: Huge Power / Pure
     * Power x2 Attack; the items (Soul Dew for Latias and Latios x1.5, where
     * the fight kind lets it; Clamperl's DeepSeaTooth and DeepSeaScale,
     * Pikachu's Light Ball, Ditto's Metal Powder and Cubone and Marowak's
     * Thick Club x2); Thick Fat halves a Fire or Ice attacker's Sp. Atk;
     * Hustle x1.5 Attack; Plus / Minus x1.5 Sp. Atk while a Minus / Plus
     * Pokemon is out; Guts x1.5 Attack with a status; Marvel Scale x1.5
     * Defense with a status; Overgrow, Blaze, Torrent, Swarm x1.5 power to
     * Grass, Fire, Water, Bug at max HP/3 or less
     * (pokemonIsNokoriHpFollowing); Explosion / Selfdestruct (effect 7)
     * halve the Defense. Choice Band x1.5 Attack. */
    unsigned sa=x->stats[special?3:1],sd=y->stats[special?4:2];
    if(!special&&(x->ability==AB_HUGE_POWER||x->ability==AB_PURE_POWER))sa=(sa&0x7FFFu)<<1;
    sa=sa*(100u+type_item(xi,type))/100u;
    if(special){
        const int dew=b->link||b->info.soul_dew;
        if(dew&&xi==ITEM_SOUL_DEW&&(x->species==SPECIES_LATIAS||x->species==SPECIES_LATIOS))sa=sa*150u/100u;
        if(dew&&yi==ITEM_SOUL_DEW&&(y->species==SPECIES_LATIAS||y->species==SPECIES_LATIOS))sd=sd*150u/100u;
        if(xi==ITEM_DEEP_SEA_TOOTH&&x->species==SPECIES_CLAMPERL)sa=(sa&0x7FFFu)<<1;
        if(yi==ITEM_DEEP_SEA_SCALE&&y->species==SPECIES_CLAMPERL)sd=(sd&0x7FFFu)<<1;
        if(xi==ITEM_LIGHT_BALL&&x->species==SPECIES_PIKACHU)sa=(sa&0x7FFFu)<<1;
        if(y->ability==AB_THICK_FAT&&(type==10||type==15))sa/=2u;
        if((x->ability==AB_PLUS&&ability_out(b,AB_MINUS))||(x->ability==AB_MINUS&&ability_out(b,AB_PLUS)))sa=sa*150u/100u;
    }else{
        if(xi==ITEM_CHOICE_BAND)sa=sa*150u/100u;
        if(yi==ITEM_METAL_POWDER&&y->species==SPECIES_DITTO)sd=(sd&0x7FFFu)<<1;
        if(xi==ITEM_THICK_CLUB&&(x->species==SPECIES_CUBONE||x->species==SPECIES_MAROWAK))sa=(sa&0x7FFFu)<<1;
        if(x->ability==AB_HUSTLE)sa=sa*150u/100u;
        if(x->ability==AB_GUTS&&x->status)sa=sa*150u/100u;
        if(y->ability==AB_MARVEL_SCALE&&y->status)sd=sd*150u/100u;
    }
    power=sport_power(b,type,power);
    {static const uint8_t pinch[][2]={{AB_OVERGROW,12},{AB_BLAZE,10},{AB_TORRENT,11},{AB_SWARM,6}};
     for(unsigned k=0;k<4;++k)if(x->ability==pinch[k][0]&&type==pinch[k][1]&&x->max_hp/3u>=x->hp)power=power*150u/100u;}
    if(!special&&be16(mv+26)==E_EXPLOSION)sd>>=1;
    unsigned atk=staged(sa,as),def=staged(sd,ds);
    if(!def)def=1;
    /* Staged attack * power * (2L/5+2) / staged defense / 50, then burn /2
     * (physical, not with Guts), the screen of the target's own side (/3*2
     * with two Pokemon on it in a double battle, else /2; not on a critical
     * hit), the both-foes halving (range 4, two defenders), at least 1
     * (physical only), +2. */
    uint32_t v=atk*power*(2u*x->level/5u+2u)/def/50u;
    if(!special&&x->status==C3_GB_BURN&&x->ability!=AB_GUTS)v/=2u;
    unsigned side=d/2,defenders=0;
    for(unsigned i=0;i<b->active_count;++i)defenders+=alive(b,side*2+i)!=0;
    int doubles=b->active_count==2;
    if(!critical&&b->screens[side][special])v=doubles&&defenders>=2?v/3u*2u:v/2u;
    if(doubles&&mv[3]==4&&defenders>=2)v/=2u;
    /* The special side, where Fire and Water fall: rain halves Fire and
     * makes Water x1.5; Solar Beam (move 0x4C) is halved whenever
     * tenkouDataBiosGetSolarFlag is 0 (rain, sandstorm, hail); sun makes
     * Fire x1.5 and halves Water. */
    if(w==W_RAIN){if(type==10)v/=2u;else if(type==11)v=v*15u/10u;}
    if(id==MOVE_SOLARBEAM&&(w==W_RAIN||w==W_SAND||w==W_HAIL))v/=2u;
    if(w==W_SUN){if(type==10)v=v*15u/10u;else if(type==11)v/=2u;}
    /* Flash Fire's boost (status 0x3A on the attacker): Fire x1.5. */
    if(x->flash_fire&&type==10)v=v*15u/10u;
    if(!v&&!special)v=1;
    return v+2u;
}
/* stock: 0, or for Spit Up (fn_8021C308) the Stockpile count its damage is
 * multiplied by; its script has neither a critical hit nor the random factor.
 * critical: NULL for a hit whose script never asks for one (a crash). num:
 * NULL for Future Sight's base (fn_80232110 and Helping Hand alone): no
 * types, STAB or random factor, and so no draw. */
static int damage(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d,uint16_t id,const uint8_t *mv,
                  unsigned power,unsigned stock,uint32_t *out,int *critical,unsigned *num,unsigned *den)
{
    C3GeneralMon *x=at(b,a),*y=at(b,d);unsigned r;int none=0,asked=critical!=NULL;
    if(!asked)critical=&none;
    unsigned w=weather_now(b,1);
    /* Weather Ball: Water in rain, Rock in a sandstorm, Fire in sun, Ice in
     * hail (fn_80234A0C's type table) and double power in any weather. */
    unsigned type=mv[2];
    if(id==MOVE_WEATHER_BALL&&w){static const uint8_t ball[5]={0,10,11,5,15};type=ball[w];power*=2u;}
    /* fn_802274F0 skips STAB, Levitate, type effectiveness and Wonder Guard
     * for Struggle and Shadow Rush: neutral, no effectiveness message. */
    int typeless=id==STRUGGLE||id==SHADOW_RUSH;
    if(num&&typeless)*num=*den=1;
    else if(num&&!effectiveness(p,type,y,num,den)){*out=0;return 1;}
    if(stock||!asked)*critical=0;
    else if(!critical_roll(b,x,y,id,mv,critical))return 0;
    uint32_t v=base_damage(b,a,d,id,mv,type,power,*critical);
    if(!num){*out=x->helping?v*15u/10u:v;return 1;}
    if(stock)v*=stock;
    if(*critical)v*=2u;
    /* The script's damage multiplier (fightWaza 0x2C, floor 0x39 = 2), with
     * the critical one: Gust / Twister on a Pokemon in the air, Earthquake /
     * Magnitude underground, Surf / Whirlpool underwater, and Stomp,
     * Astonish, Needle Arm, Extrasensory on one that used Minimize (0x23);
     * Pursuit on a Pokemon switching out; SmellingSalt on a paralysed one
     * (0x80377E5A); Revenge when the target's position was the last to hit
     * its user this turn, physically or specially (fn_80215954). */
    {unsigned eff=be16(mv+26);
     int repaid=eff==E_REVENGE&&((x->hit_physical&&x->hit_physical_by==d+1u)||(x->hit_special&&x->hit_special_by==d+1u));
     if(doubled_on(y->vanish,id,eff)||(eff==E_STOMP&&y->minimized)||b->pursuing||
        (eff==E_SMELLING_SALT&&y->status==C3_GB_PARALYSIS)||repaid)v*=2u;}
    /* fightSeqDamageCalc then doubles a charged user's Electric damage
     * (0x24) and gives Helping Hand's x15/10. */
    if(x->charged&&type==13)v*=2u;
    if(x->helping)v=v*15u/10u;
    if(!typeless&&(type==x->types[0]||type==x->types[1]))v=v*3u/2u;
    v=v**num/ *den;
    if(!stock){if(!roll(b,16,&r))return 0;
        v=v*(85u+r)/100u;}
    if(!v)v=1;
    *out=v;return 1;
}
/* fn_8022DCB8, run after the hit check (not for "????", 0x165): Volt
 * Absorb (0x0A) takes a damaging Electric move and Water Absorb (0x0B) a
 * damaging Water move, restoring max HP/4 (fightOutPokemonMaxHpWaruValue,
 * at least 1), or at full HP only saying so; Flash Fire (0x12) takes any
 * Fire move unless its holder is frozen and sets the boost (status 0x3A).
 * The move then does nothing else to that Pokemon. The scripts print
 * fight_common 0x7605, 0x7606, 0x760C and 0x761A. Returns 1 when the move
 * was absorbed, -1 when the log is full. */
static int absorbs(C3GeneralBattle *b,const C3BattlePack *p,unsigned d,uint16_t id,const uint8_t *mv,unsigned power)
{
    C3GeneralMon *y=at(b,d);
    if(!y||!y->hp||!id||id==C3_SHADOW_HIDDEN_MOVE)return 0;
    unsigned type=mv[2],w=weather_now(b,1);
    if(id==MOVE_WEATHER_BALL&&w){static const uint8_t ball[5]={0,10,11,5,15};type=ball[w];}
    if(power&&((y->ability==AB_VOLT_ABSORB&&type==13)||(y->ability==AB_WATER_ABSORB&&type==11))){
        const char *ab=y->ability==AB_VOLT_ABSORB?"Volt Absorb":"Water Absorb";
        if(y->hp>=y->max_hp){char move[C3_GB_NAME];c3_battle_pack_move_name(p,id,move);
            return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s made %s useless!",who(b,d),ab,move)?1:-1;}
        unsigned v=y->hp+(y->max_hp/4u?y->max_hp/4u:1u);y->hp=(uint16_t)(v>y->max_hp?y->max_hp:v);
        return say(b,C3_GB_EVENT_HP,d,d,0,"%s","")&&
               say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s restored HP using its %s!",who(b,d),ab)?1:-1;
    }
    if(y->ability==AB_FLASH_FIRE&&type==10&&y->status!=C3_GB_FREEZE){
        int first=!y->flash_fire;y->flash_fire=1;
        if(first)return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's Flash Fire raised its Fire power!",who(b,d))?1:-1;
        char move[C3_GB_NAME];c3_battle_pack_move_name(p,id,move);
        return say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's Flash Fire made %s ineffective!",who(b,d),move)?1:-1;
    }
    return 0;
}
/* The Follow Me user (fightGetFollowMeTarget) on the side facing a, up. */
static unsigned follower(C3GeneralBattle *b,unsigned a)
{unsigned q=b->follow[1u-a/2u];return q&&alive(b,q-1u)?q-1u:NO_MON;}
/* fn_8022B2CC with its last argument set: a move of range 0 goes to that
 * Pokemon, whatever it was aimed at (the attacker's partner too). */
static uint8_t followed(C3GeneralBattle *b,unsigned a,unsigned target)
{unsigned q=follower(b,a);return (uint8_t)(q!=NO_MON?q:target);}
/* The rest of it (:165): with nobody asking to be followed, two or more
 * others out and no Lightning Rod on the target itself, a move whose row is
 * Electric (Hidden Power's is not) goes to a foe with one, the attacker's
 * partner spared too. Of two rods it is the one first in the turn's order
 * of actions (floor status 0x59), priority and all; no draw. NO_MON: not
 * drawn away. */
static unsigned rod_for(C3GeneralBattle *b,unsigned a,const uint8_t *mv,unsigned target)
{
    unsigned others=0;const C3GeneralMon *y=target<4?at(b,target):NULL;
    for(unsigned q=0;q<4;++q)others+=q!=a&&alive(b,q);
    if(mv[2]!=13||others<2||follower(b,a)!=NO_MON||(y&&y->ability==AB_LIGHTNING_ROD))return NO_MON;
    for(unsigned k=0;k<4;++k){unsigned q=b->acting[k];
        if(q<4&&q/2u!=a/2u&&alive(b,q)&&at(b,q)->ability==AB_LIGHTNING_ROD)return q;}
    return NO_MON;
}
/* fn_802128D0: whether a's own move mv is open to that this turn. A charge
 * turn is not, but for a Solar Beam that needs none. */
static int drawn_in(const C3GeneralBattle *b,const C3GeneralMon *x,const uint8_t *mv,unsigned charged)
{
    uint16_t e=be16(mv+26);
    return mv[3]==0&&!(e==E_CURSE&&!is_ghost(x))&&(charged||!two_turn(e)||(e==E_SOLARBEAM&&weather_now(b,1)==W_SUN));
}
/* fn_8022B2CC on the move's range ID (+3): 0 and 1 one chosen Pokemon,
 * 3 a random foe, 4 both foes, 6 every other Pokemon, 2/5/7 the user or
 * its side. A chosen foe that is gone falls to a random live foe
 * (fightFloorGetFightOutPokemonPtrRandom, one draw) when two remain, else
 * the one left. Returns -1 on an RNG failure. */
static int targets_of(C3GeneralBattle *b,unsigned a,unsigned range,unsigned chosen,uint8_t list[3])
{
    unsigned n=0,foe=1-a/2,foes[2],nf=0,r;
    for(unsigned i=0;i<b->active_count;++i)if(alive(b,foe*2+i))foes[nf++]=foe*2+i;
    if(range==4||range==6){
        for(unsigned i=0;i<nf;++i)list[n++]=(uint8_t)foes[i];
        if(range==6)for(unsigned i=0;i<b->active_count;++i){unsigned q=(a/2)*2+i;if(q!=a&&alive(b,q))list[n++]=(uint8_t)q;}
        return (int)n;
    }
    if(range!=3&&chosen<4&&alive(b,chosen)&&chosen!=a){list[0]=(uint8_t)chosen;return 1;}
    if(!nf)return 0;
    /* Its own partner chosen and gone: the first foe up, no draw. */
    if(nf==1||(range!=3&&chosen<4&&chosen/2==a/2)){list[0]=(uint8_t)foes[0];return 1;}
    if(!roll(b,nf,&r))return -1;
    list[0]=(uint8_t)foes[r];return 1;
}
/* ---- Shadow Pokemon: Hyper Mode ---------------------------------------------
 * Only the hero's Shadow Pokemon, only when the fight kind allows it
 * (FightKindData darkpokemonHypermodeFlag; fight_floor status 0x31), as
 * fightOutPokemonIsGcHeroFightOutPokemon gates it. The nature row
 * (PokemonSeikakuData) gives the chances by dark level:
 *  - entry (fn_8022EDEC mode 0, the attack canceller's last case, 14): a draw
 *    % 100 for every move of one awake and not in Hyper Mode, a locked one
 *    too; under +0x18[level] and the move is Shadow Rush: Hyper Mode
 *    (0x771B), and that is its action: the move is not used (0x80379212);
 *  - each action in Hyper Mode (mode 2): a draw % 256 == 0 ends it (0x771E);
 *  - a move other than Shadow Rush in Hyper Mode (fn_8022A6C8), chosen by the
 *    player and with PP left (Struggle, an Encore's and a locked move carry
 *    waza status 0x32 and obey): one draw % 100 against the cumulative +0x0B
 *    (another move, 0x770C), +0x0C (it attacks the opposing trainer, 0x770D),
 *    +0x0D (its own, 0x770E), +0x0E (a 40-power hit on itself, 0x770F), +0x0F
 *    (no action, 0x7710), +0x10 (its held item, 0x7711 / 0x7712), +0x11 (back
 *    to its ball, 0x7713 / 0x7714); above them it obeys;
 *  - Shadow Rush in Hyper Mode is a critical hit when the normal roll fails
 *    and a draw % 100 < 90 (fight_seq.c);
 *  - the end of turn reminds (mode 1, 0x771C);
 *  - Call (fn_80212D6C): 0x7704, 0x7705, then: in Hyper Mode a draw % 100 <
 *    +0x1F[level] snaps it out (0x7707: also wakes it, heart gauge filter 2);
 *    a failure (0x7708) wakes a sleeper on a second draw % 100 under half
 *    that chance, without a word; out of Hyper Mode Call wakes a sleeper
 *    (0x7706) or does nothing (0x771D, or 0x7709 for one that is no Shadow
 *    Pokemon).
 * The specials: 0x88 as it enters and before each act of its own, 0x57 with a
 * plain line, 0xA3 waking, 0x9F coming to its senses, 0x3A the failed return,
 * 0x74 on a trainer that is attacked.
 * Heart gauge (pokemonAddDpFormPokemonDpFilterId, colosseum3ds/heart_gauge.h):
 * filter 0 once per battle when the Pokemon is sent out, filter 2 on a
 * successful Call, each the filter's DP (pack) times the nature's
 * reliveFightout / reliveCall rate row (PokemonSeikakuRateData, common REL
 * 0x13E430, supplied with c3_battle_pack_set_nature_rates; 1/1 when the
 * caller gave none), x100 into +0xDC, never below 0.
 * Hyper Mode is a condition of the Pokemon (PokemonBios +0xE8), so it outlasts
 * the battle: the next one starts in it. Healing leaves it (pokemonAllKaihuku
 * clears 3..8 only); fainting, a Call, cologne and purification end it. */
static const uint8_t *nature_row(const C3BattlePack *p,const C3GeneralMon *m)
{return p->nature_count&&m->nature<p->nature_count?p->bytes+p->nature_at+m->nature*NATURE_ROW:NULL;}
unsigned c3_general_dark_level(const C3GeneralMon *m)
{
    if(!m||!m->shadow||m->dp_max<=0)return 7;
    int64_t dp=m->dp<0?0:m->dp,max=m->dp_max;
    if(dp*100>=max*100)return 0;
    if(dp*100>=max*80)return 1;
    if(dp*100>=max*60)return 2;
    if(dp*100>=max*40)return 3;
    if(dp*100>=max*20)return 4;
    if(dp>0)return 5;
    return 6;
}
static int hyper_capable(const C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,const C3GeneralMon *m)
{return m&&!b->link&&b->info.hyper_mode&&pos/2==0&&!b->info.cpu_side0&&m->shadow&&m->dp_max>0&&nature_row(p,m);}
static void gauge_filter(const C3BattlePack *p,C3GeneralMon *m,unsigned filter)
{
    if(filter>=p->dp_filter_count)return;
    unsigned kake=1,waru=1;
    if(p->nature_rate_count&&!c3_heart_rate(nature_row(p,m),p->nature_rates,p->nature_rate_count,filter,&kake,&waru))return;
    m->dp=c3_heart_dp_apply(m->dp,(float)(int8_t)p->bytes[p->dp_filter_at+filter],kake,waru);
    c3_general_shadow_moves(m); /* a move the drop opens shows at once */
}
/* fn_8022E6F0: the send-out drop, once per battle (flag 0xD1). */
static void sent_out(C3GeneralBattle *b,const C3BattlePack *p,unsigned side,unsigned index)
{
    C3GeneralMon *m=&b->party[side][index];
    own_traits_back(m);
    if(m->gauge_dropped||!hyper_capable(b,p,side*2,m))return;
    m->gauge_dropped=1;gauge_filter(p,m,0);
}
/* fn_8022D084 on every appearance: soubi 0x20 sets the trainer's OkaneBai to 2. */
static void amulet_coin(C3GeneralBattle *b,unsigned pos)
{const C3GeneralMon *m=at(b,pos);if(pos<2&&m&&live_item(m)==ITEM_AMULET_COIN)b->okane_bai=2;}
/* ---- an opposing Shadow Pokemon appears ------------------------------------
 * fn_8022E6F0 mode 0 (through _fightActionFlowKaisiPostSubFightOutPokemon-
 * DarkCheckAppear at the battle's start and the send-out opcode after every
 * later send-out) for a Pokemon that is not the hero's: once per battle (flag
 * 0xD1), when the fight kind's doHizukiAiFlag (floor status 0x2B) is set and
 * the hero trainer is on the field (trainer status 0x4C), the partner's
 * cut-in (model 0x32, special 0xA0, in the hero trainer's place), then
 * fightOutPokemonDarkPokemonEffect (special 0x3A) with fight_common message
 * 0x7717 "Oh! {hero}! There's a POKEMON with a black aura!", or 0x770A "Oh!
 * There's a SHADOW POKEMON!" once flag 0x9A0 is set. Encounter 0x11 (floor
 * status 0xD) plays special 0xD9 and the snag tutorial instead: 0x7729,
 * POUND's attack sequence on the Pokemon (fightOutPokemonWazaEffect(1, 1)),
 * 0x772A, and 0x772B when the hero has no Poke Balls (fn_801F7B70). Control
 * 0x2C is the partner's name, 0x2B the hero's. A page of three lines is
 * shown as two message events (the port's box holds two). */
#define ENCOUNTER_SNAG_TUTORIAL 0x11u
/* A line of the original's (its third row, if any, as an event of its own:
 * the port's box holds two) with a battle special or a move's attack
 * sequence on the Pokemon at pos; "" plays it without a line. Returns the
 * first event's index. */
static uint32_t say_rows(C3GeneralBattle *b,unsigned pos,const char *page)
{
    const uint32_t first=b->event_count;
    const char *second=strchr(page,'\n');second=second?strchr(second+1,'\n'):NULL;
    if(!second)say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s",page);
    else{say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%.*s",(int)(second-page),page);
         say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s",second+1);}
    return first;
}
static uint32_t special_line(C3GeneralBattle *b,unsigned pos,uint16_t special,uint16_t waza,const char *f,...)
{
    char page[192];va_list ap;va_start(ap,f);vsnprintf(page,sizeof page,f,ap);va_end(ap);
    const uint32_t first=say_rows(b,pos,page);
    if(first<b->event_count){b->events[first].special=special;b->events[first].waza_effect=waza;}
    return first;
}
/* That special is a trainer's (1 the hero, 2 the opponent), not the Pokemon's. */
static void trainer_special(C3GeneralBattle *b,uint32_t i,unsigned who_)
{if(i<b->event_count)b->events[i].trainer=(uint8_t)who_;}
static const char *hero_name(const C3GeneralBattle *b){return b->side_name[0][0]?b->side_name[0]:"Player";}
static void say_page(C3GeneralBattle *b,unsigned pos,const char *page)
{
    /* Each page is a fight window (fightMenuOpenMsg) that stays open until
     * fightMenuCloseMsg, after the aura: the player reads it and goes on. */
    for(uint32_t i=say_rows(b,pos,page);i<b->event_count;++i)b->events[i].hold=1;
}
static void dark_check_appear(C3GeneralBattle *b,unsigned pos)
{
    C3GeneralMon *m=at(b,pos);
    if(!m||!m->hp||!m->shadow||m->gauge_dropped||pos/2!=1||b->link||b->info.cpu_side0||b->info.partner_aura!=1)return;
    m->gauge_dropped=1;
    const char *r=b->partner_name[0]?b->partner_name:"Rui",*w=b->side_name[0][0]?b->side_name[0]:"Player";
    char page[192];int tutorial=b->encounter==ENCOUNTER_SNAG_TUTORIAL;
    unsigned first=b->event_count;
    if(tutorial)snprintf(page,sizeof page,"%s: %s!\nIt's that one! That POK\xc3\xa9MON!",r,w);
    else if(b->shadow_named)snprintf(page,sizeof page,"%s: Oh!\nThere's a SHADOW POK\xc3\xa9MON!",r);
    else snprintf(page,sizeof page,"%s: Oh! %s!\nThere's a POK\xc3\xa9MON with a black aura!",r,w);
    say_page(b,pos,page);
    if(b->event_count>first){b->events[first].cutin=1;b->events[first].special=tutorial?0xD9:0x3A;}
    if(!tutorial)return;
    snprintf(page,sizeof page,"%s: Those jerks captured me because\nI saw that POK\xc3\xa9MON.",r);say_page(b,pos,page);
    snprintf(page,sizeof page,"%s: I can see a black aura coming from it.\nThey must have done something to that\nPOK\xc3\xa9MON!",r);say_page(b,pos,page);
    first=b->event_count;
    say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s",""); /* POUND's attack sequence, no text */
    if(b->event_count>first)b->events[first].waza_effect=1;
    first=b->event_count;
    snprintf(page,sizeof page,"%s: %s, be careful!\nThis POK\xc3\xa9MON isn't afraid to attack\npeople!",r,w);say_page(b,pos,page);
    if(b->event_count>first)b->events[first].special=0xD9; /* the aura again (phase 1) */
    snprintf(page,sizeof page,"%s: I know, %s!\nI hate to say this, but there's no other\nchoice.",r,w);say_page(b,pos,page);
    snprintf(page,sizeof page,"%s: Get that POK\xc3\xa9MON back from the\nbad guys!\nPlease, you have to!",r);say_page(b,pos,page);
    snprintf(page,sizeof page,"%s: You can...\nActually, only you can do it!",r);say_page(b,pos,page);
    {unsigned balls=0;for(unsigned k=1;k<=12;++k)balls+=b->balls[k];
     if(!balls){snprintf(page,sizeof page,"%s: ...Huh? Whaaaaat?!\nWhy don't you have any POK\xc3\xa9 BALLS\nwith you?",r);say_page(b,pos,page);}}
}
void c3_general_battle_appear_checks(C3GeneralBattle *b)
{if(b&&b->magic==MAGIC&&!b->turn)for(unsigned a=0;a<b->active_count;++a)dark_check_appear(b,2+a);}
int c3_general_battle_can_call(const C3GeneralBattle *b,unsigned pos)
{return b&&b->magic==MAGIC&&!b->link&&!b->info.cpu_side0&&pos<2&&alive((C3GeneralBattle *)b,pos);}
static int call_pokemon(C3GeneralBattle *b,const C3BattlePack *p,unsigned a)
{
    C3GeneralMon *x=at(b,a);unsigned r;int wakes=0,senses=0;const char *line;
    if(!x||!x->hp)return 1;
    const int asleep=x->status==C3_GB_SLEEP;
    if(x->hyper){
        const uint8_t *n=nature_row(p,x);unsigned lv=c3_general_dark_level(x),chance=n&&lv<7?n[0x1F+lv]:0;
        if(!roll(b,100,&r))return 0;
        if(r<chance){senses=1;wakes=asleep;line="%s came to its senses\nfrom the trainer's call!";}
        else{line="It's no good!\nIt's ignoring orders!";
            if(asleep){if(!roll(b,100,&r))return 0;wakes=r<chance/2;}}
    }else{wakes=asleep;
        line=asleep?"%s eagerly responded to\nthe call!":x->shadow?"%s failed to hear!":"It's no good!\nIt's not listening!";}
    say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s called %s!",hero_name(b),x->name);
    trainer_special(b,special_line(b,a,0x57,0,"%s!",x->name),1);
    if(wakes){x->status=0;x->status_turns=0;}
    if(senses){x->hyper=0;gauge_filter(p,x,2);}
    special_line(b,a,wakes?0xA3:senses?0x9F:0x57,0,line,x->name);
    if(wakes&&senses)special_line(b,a,0x9F,0,"%s","");
    return 1;
}
/* A confused Pokemon's blow at itself, and Hyper Mode's (0x8037934F): Pound
 * (move 1) at power 40 by the whole formula, its own side's Reflect too, the
 * random factor and its own Focus Band; the bar comes before the line. */
static int hits_itself(C3GeneralBattle *b,const C3BattlePack *p,unsigned a)
{
    C3GeneralMon *x=at(b,a);const uint8_t *mv=move_row(p,1);unsigned r;int band=0,how;
    if(!mv||!roll(b,16,&r))return 0;
    uint32_t v=base_damage(b,a,a,1,mv,0,40,0)*(85u+r)/100u;
    if(!band_roll(b,a,&band))return 0;
    last_stand(x,&v,band,&how);
    bide_store(x,v,a);   /* the turn is not counted */
    return strike(b,a,v)&&say(b,C3_GB_EVENT_MESSAGE,a,a,0,"It hurt itself in its confusion!")&&stands(b,a,a,how)&&(x->hp||faint_message(b,a));
}
/* fn_8022EDEC modes 0 and 2, before the move's PP is asked. 1: go on; 2: it
 * went into Hyper Mode and that was its action; 0: an RNG failure. */
static int hyper_shift(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,uint16_t id)
{
    C3GeneralMon *x=at(b,a);unsigned r,lv=c3_general_dark_level(x);
    if(!hyper_capable(b,p,a,x))return 1;
    if(x->hyper){
        if(!roll(b,256,&r))return 0;
        if(r)return 1;
        x->hyper=0;if(x->status==C3_GB_SLEEP){x->status=0;x->status_turns=0;}
        special_line(b,a,0xA3,0,"%s came to its senses.",x->name);
        special_line(b,a,0x9F,0,"%s","");
        return 1;
    }
    if(x->status==C3_GB_SLEEP)return 1;
    if(!roll(b,100,&r))return 0;
    if(lv>=7||r>=nature_row(p,x)[0x18+lv]||id!=SHADOW_RUSH)return 1;
    x->hyper=1;cancel_multi(x);
    const uint32_t first=special_line(b,a,0x88,0,"%s's emotions rose to\na fever pitch!\nIt entered HYPER MODE!",x->name);
    if(first<b->event_count)b->events[first].hyper=1;
    return 2;
}
static int comes_in(C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,unsigned index);
/* fn_8022A6C8: what one in Hyper Mode does with an order. 1: it uses *c,
 * *own set when that is a move of its own choice, whose line is told here in
 * place of the attack string; 2: its action is over; 0: an RNG failure. */
static int hyper_acts(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,uint16_t before_last,C3GeneralCommand *c,int *own)
{
    C3GeneralMon *x=at(b,a);unsigned r;const char *w=hero_name(b);
    if(!x->hyper||!hyper_capable(b,p,a,x))return 1;
    const uint8_t *n=nature_row(p,x);unsigned cum=n[0x0B];
    if(!roll(b,100,&r))return 0;
    if(r<cum){
        uint8_t slots[4];unsigned k=0;C3GeneralMon m=*x;char name[C3_GB_NAME];
        m.last_move=before_last;   /* Torment asks for the move before */
        for(unsigned i=0;i<4;++i)if(!move_block(b,p,a,&m,i))slots[k++]=(uint8_t)i;
        if(!k)goto confused;
        if(!roll(b,k,&r))return 0;
        c->slot=slots[r];
        const uint16_t id=x->moves[c->slot];const uint8_t *mv=move_row(p,id);
        /* fn_8022B2CC with fn_8022B29C to pick: anyone else out at range 0,
         * its partner too (one draw), then Follow Me and Lightning Rod. */
        unsigned list[3],q,k2=0;const unsigned range=be16(mv+26)==E_CURSE&&!is_ghost(x)?5u:mv[3];
        for(q=0;q<4;++q)if(q!=a&&alive(b,q)&&(range==0||q/2u!=a/2u))list[k2++]=q;
        if(range==2||range==5)c->target=(uint8_t)a;
        else if(k2){r=0;
            if((range==0||range==3)&&!roll(b,k2,&r))return 0;
            c->target=(uint8_t)list[r];
            if(range==0){c->target=followed(b,a,c->target);q=rod_for(b,a,mv,c->target);if(q!=NO_MON)c->target=(uint8_t)q;}}
        c3_battle_pack_move_name(p,id,name);
        special_line(b,a,0x88,0,"%s","");
        special_line(b,a,0x57,0,"%s selfishly used\n%s without orders!",x->name,name);
        *own=1;return 1;
    }
    if(r<(cum+=n[0x0C])){
        special_line(b,a,0x88,0,"%s","");
        special_line(b,a,0,1,"%s ignored orders and\nattacked the opposing trainer!",x->name);
        trainer_special(b,special_line(b,a,0x74,0,"%s",""),2);
        return 2;}
    if(r<(cum+=n[0x0D])){
        special_line(b,a,0x88,0,"%s","");
        special_line(b,a,0,1,"Unbelievable!\n%s ignored orders and\nattacked %s!",x->name,w);
        trainer_special(b,special_line(b,a,0x74,0,"%s",""),1);
        return 2;}
    if(r<(cum+=n[0x0E])){
        special_line(b,a,0x88,0,"%s","");
        special_line(b,a,0x57,0,"%s is in HYPER MODE!\nIt attacked itself!",x->name);
        return hits_itself(b,p,a)?2:0;}
    if(r<(cum+=n[0x0F])){
confused:
        special_line(b,a,0x88,0,"%s","");
        special_line(b,a,0,MOVE_AMNESIA,"%s is in HYPER MODE!\nIt's too confused to do anything!",x->name);
        return 2;}
    if(r<(cum+=n[0x10])){
        /* Its item (fn_8022BE2C mode 2): one that acts of itself does so now,
         * an HP item whenever HP is missing. */
        const unsigned item=live_item(x);
        special_line(b,a,0x88,0,"%s","");
        const uint32_t before=b->event_count;
        if(!item)special_line(b,a,0,MOVE_AMNESIA,"%s tried to use its item\nwithout permission!\nBut it's not holding anything!",x->name);
        else if(!item_acts(b,p,a,1))return 0;
        else if(b->event_count==before)special_line(b,a,0,MOVE_AMNESIA,"%s tried to use its item\nwithout permission!\nBut it didn't know how!",x->name);
        return 2;}
    if(r<(cum+=n[0x11])){
        /* Back to its ball while a reserve is left (fn_801F8A18), whatever
         * holds it; the script (0x803799FE) then has the player choose. */
        const int next=next_healthy(b,a/2u,a%2u);const uint32_t first=b->event_count+1u;
        special_line(b,a,0x88,0,"%s","");
        if(next<0){special_line(b,a,0x3A,0,"%s tried to return to its\nBALL without permission!\nBut it doesn't know how!",x->name);return 2;}
        say(b,C3_GB_EVENT_SWITCH,a,255,0,"%s ignored orders and\nreturned to its BALL!",x->name);
        if(first<b->event_count)b->events[first].recall=1;
        if(b->choose_replace){b->passing=3;b->replace_pending=(uint8_t)(1u<<a);return 2;}
        return comes_in(b,p,a,(unsigned)next)?2:0;}
    return 1;
}
/* A Pokemon leaving by a switch or Roar: leave_field, then Natural Cure
 * (0x1E, fn_80214C04, switchoutabilities) takes its status; bad poison
 * starts its count again (fn_8021F664). */
static void switch_out(C3GeneralBattle *b,unsigned pos)
{
    C3GeneralMon *m=at(b,pos);
    leave_field(b,pos);
    if(m)m->toxic_count=0;
    if(m&&m->ability==AB_NATURAL_CURE){m->status=0;m->status_turns=0;}
    if(m)own_traits_back(m);
}
/* What meets a Pokemon once its send-out line is told (opcode 0x52,
 * fn_8021EF24), at every entrance but the battle's start: its side's Spikes
 * take max HP / 8, 6 or 4 for 1, 2 or 3 layers, not from a Flying type or
 * Levitate (0x75C5). One they fell goes no further: no Shadow scene, no
 * entrance ability, no Amulet Coin. Truant starts on its off turn (0xF9),
 * which the end of this turn turns over. Last, those out meet it. */
static int enter_field(C3GeneralBattle *b,unsigned pos)
{
    C3GeneralMon *m=at(b,pos);unsigned layers=b->spikes[pos/2&1u];
    memset(b->faced[pos],0,sizeof b->faced[pos]);unmet(b,pos);
    if(layers&&m&&m->hp&&m->types[0]!=2&&m->types[1]!=2&&m->ability!=AB_LEVITATE){
        if(!hurt_as(b,pos,m->max_hp/((5u-layers)*2u),0)||
           !say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s is hurt by SPIKES!",who(b,pos)))return 0;
        if(!m->hp)return faint_message(b,pos);
    }
    if(m)m->loafing=m->ability==AB_TRUANT;
    dark_check_appear(b,pos);on_entry(b,pos);
    amulet_coin(b,pos);meets(b);return 1;
}
/* Baton Pass (script 0x803775BE) once the replacement is chosen: the user
 * returns without a line, Pursuit never catches it, and fn_8021F664 copies
 * the states of 0x80279FE0 to the newcomer. A foe the user's Mean Look
 * holds stays held (fn_80232D28 with 0x7F), and whoever it had locked on to
 * is still aimed at: a foe for two turn ends again, its partner for what
 * was left. The newcomer takes no turn of its own (b->dragged). */
static int baton_pass(C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,unsigned index)
{
    unsigned s=pos/2;const C3GeneralMon old=*at(b,pos);uint8_t held_foes=0,aim[2][C3_GB_PARTY];
    if(!say(b,C3_GB_EVENT_SWITCH,pos,255,0,"%s",""))return 0;
    for(unsigned i=0;i<C3_GB_PARTY;++i)if(b->party[1-s][i].trapped_by==pos+1u)held_foes|=(uint8_t)(1u<<i);
    for(unsigned q=0;q<2;++q)for(unsigned i=0;i<C3_GB_PARTY;++i){const C3GeneralMon *o=&b->party[q][i];
        aim[q][i]=o->locked_by!=pos+1u?0:q==s?o->locked_turns:2;}
    switch_out(b,pos);
    for(unsigned i=0;i<C3_GB_PARTY;++i)if(held_foes>>i&1u)b->party[1-s][i].trapped_by=(uint8_t)(pos+1u);
    for(unsigned q=0;q<2;++q)for(unsigned i=0;i<C3_GB_PARTY;++i)if(aim[q][i]){b->party[q][i].locked_by=(uint8_t)(pos+1u);b->party[q][i].locked_turns=aim[q][i];}
    C3GeneralMon *m=&b->party[s][index];
    memcpy(m->stages,old.stages,sizeof m->stages);m->focus_energy=old.focus_energy;m->confusion=old.confusion;
    m->trapped_by=old.trapped_by;m->seeded_by=old.seeded_by;m->rooted=old.rooted;m->cursed=old.cursed;m->perish=old.perish;
    m->mud_sport=old.mud_sport;m->water_sport=old.water_sport;
    m->locked_by=old.locked_by;m->locked_turns=old.locked_turns;
    b->active[s][pos%2]=(uint8_t)index;b->dragged|=(uint8_t)(1u<<pos);m->fresh=2;
    mark_faced(b);sent_out(b,p,s,index);announce_send(b,s,pos%2,m);
    return enter_field(b,pos);
}
/* Whoever takes the place of one that went back to its ball in Hyper Mode
 * (script 0x803799FE): as Baton Pass's, but nothing is handed on. */
static int comes_in(C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,unsigned index)
{
    const unsigned s=pos/2u;C3GeneralMon *m=&b->party[s][index];
    switch_out(b,pos);
    b->active[s][pos%2u]=(uint8_t)index;b->dragged|=(uint8_t)(1u<<pos);m->fresh=2;
    mark_faced(b);sent_out(b,p,s,index);announce_send(b,s,pos%2u,m);
    return enter_field(b,pos);
}
/* Roar / Whirlwind after the hit check (#120; script 0x80376433, command
 * fn_8021B484): fn_801F87CC lists the target trainer's Pokemon that can
 * battle and are not out (none: "But it failed!", no draw). A user of a
 * lower level then needs ((its level + the target's) x (rand16 & 0xFF) >>
 * 8) + 1 > target level / 4, else the move fails; the one dragged out is
 * the list's rand16 % count. Script 0x80378CCE: back to its ball, the new
 * one out with 0x75F9 "{10} was dragged out!" and its appearance checks.
 * It takes no turn of its own (b->dragged). */
static int force_out(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d)
{
    C3GeneralMon *x=at(b,a),*y=at(b,d);unsigned s=d/2,list[C3_GB_PARTY],n=0,r;
    for(unsigned i=0;i<b->party_count[s]&&i<C3_GB_PARTY;++i){int out=0;
        for(unsigned k=0;k<b->active_count;++k)out|=b->active[s][k]==i;
        if(!out&&b->party[s][i].hp&&!(b->owner_split&&b->owner[s][i]!=d%2))list[n++]=i;}
    if(!n)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
    if(x->level<y->level){
        if(!roll(b,256,&r))return 0;
        if(((x->level+y->level)*r>>8)+1u<=y->level/4u)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
    }
    if(!roll(b,n,&r))return 0;
    switch_out(b,d);
    b->active[s][d%2]=(uint8_t)list[r];b->dragged|=(uint8_t)(1u<<d);b->party[s][list[r]].fresh=2;
    mark_faced(b);sent_out(b,p,s,list[r]);
    say(b,C3_GB_EVENT_SWITCH,d,255,0,"%s was dragged out!",who(b,d));
    return enter_field(b,d);
}
/* fn_802284B0's roll: Gen-3 stage table over accuracy minus evasion.
 * Weather (WS_HITCHECK's helpers): Thunder never misses in rain
 * (fn_80229B70) and has 50 accuracy in sun; Sand Veil (8) takes the chance
 * to 80% in a sandstorm. No draw for a sure move. 0 when the RNG fails. */
static int hit_roll(C3GeneralBattle *b,unsigned a,unsigned d,const uint8_t *mv,unsigned effect,int *hit)
{
    static const uint16_t num[13]={33,36,43,50,60,75,100,133,166,200,233,266,300};
    const C3GeneralMon *x=at(b,a),*y=at(b,d);unsigned r,hw=weather_now(b,1);
    *hit=1;
    /* Mean Look's script (0x803771E9) checks only Protect, never accuracy. */
    if(!mv[4]||y->locked_by==a+1u||effect==E_OHKO||effect==E_ALWAYS_HIT||effect==E_MEAN_LOOK||effect==E_YAWN||effect==E_ROLE_PLAY||
       effect==E_SKILL_SWAP||effect==E_VITAL_THROW||(effect==E_THUNDER&&hw==W_RAIN))return 1;
    /* An identified target (Foresight, Odor Sleuth) has its evasion stage ignored (fn_802284B0). */
    int st=x->stages[5]-(y->identified?0:y->stages[6]);st=st<-6?-6:st>6?6:st;
    unsigned base=effect==E_THUNDER&&hw==W_SUN?50u:mv[4];
    unsigned chance=base*num[st+6]/100u;
    /* fn_802284B0: Compound Eyes x1.3, then Sand Veil, then Hustle
     * x0.8 on a physical move, then the target's item. */
    if(x->ability==AB_COMPOUND_EYES)chance=chance*130u/100u;
    if(hw==W_SAND&&y->ability==AB_SAND_VEIL)chance=chance*80u/100u;
    if(x->ability==AB_HUSTLE&&mv[2]<10)chance=chance*80u/100u;
    /* BrightPowder and Lax Incense (soubi 0x16) on the target. */
    if(live_item(y)==ITEM_BRIGHT_POWDER)chance=chance*90u/100u;
    if(live_item(y)==ITEM_LAX_INCENSE)chance=chance*95u/100u;
    if(!roll(b,100,&r))return 0;
    *hit=r<chance;return 1;
}
/* Wonder Guard (fn_802274F0, the type step after accuracy): a move with
 * power by its row does nothing unless it is super effective, set damage and
 * one-hit KOs included. Struggle and Shadow Rush skip the step; Beat Up and
 * what Future Sight stored have none. A miss by the roll keeps its own line. */
static int wonder_guards(C3GeneralBattle *b,const C3BattlePack *p,const C3GeneralMon *d,uint16_t id,const uint8_t *mv)
{
    unsigned num,den;
    return d->ability==AB_WONDER_GUARD&&be16(mv+22)&&id!=STRUGGLE&&id!=SHADOW_RUSH&&
           (!effectiveness(p,move_type(b,id,mv),d,&num,&den)||num<=den);
}
/* 0x7540, in place of "doesn't affect" (lbl_80478D78[6] = 3). */
static int wonder_line(C3GeneralBattle *b,unsigned a,unsigned d)
{return say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s avoided damage with\n%s!",who(b,d),ability_name(AB_WONDER_GUARD));}
/* What a miss by the roll says (fn_802284B0 asks fn_802274F0 for the types
 * of a move with power, then fn_8022631C): Levitate's line or "doesn't
 * affect" before the miss itself, which for a move at several Pokemon in a
 * double battle is told of the target (0x7542). */
static int miss_line(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d,uint16_t id,const uint8_t *mv,int *immune)
{
    const C3GeneralMon *y=at(b,d);unsigned type=move_type(b,id,mv),en,ed;
    *immune=0;
    if(be16(mv+22)&&id!=STRUGGLE&&id!=SHADOW_RUSH){
        if(levitates(y,type))return say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s makes Ground moves miss with Levitate!",who(b,d));
        if(!effectiveness(p,type,y,&en,&ed)){*immune=1;return say(b,C3_GB_EVENT_MESSAGE,a,d,0,"It doesn't affect %s...",who(b,d));}}
    if(b->active_count==2&&(mv[3]==4||mv[3]==6))return say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s avoided the attack!",who(b,d));
    return say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s's attack missed!",who(b,a));
}
/* Jump Kick and Hi Jump Kick (0x803768FE, fn_8021C900): their user takes
 * half of what the kick would have done to the target, without a critical
 * hit but with a damage roll of its own (and never more than Endure or a
 * Focus Band, asked here too by op 07, would have let through), at least 1 and at most half the target's maximum HP.
 * A target its type cannot touch costs nothing; the line is told all the
 * same. */
static int crash(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d,uint16_t id,const uint8_t *mv,unsigned power)
{
    const C3GeneralMon *x=at(b,a),*y=at(b,d);uint32_t v=0;unsigned num,den;
    if(!damage(b,p,a,d,id,mv,power,0,&v,NULL,&num,&den))return 0;
    if(num){
        int band=0,how;
        if(!band_roll(b,d,&band))return 0;
        last_stand(y,&v,band,&how);
        v=v/2u?v/2u:1u;if(v>y->max_hp/2u)v=y->max_hp/2u;
        if(v&&!hurt_as(b,a,v,0))return 0;}
    return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s kept going and\ncrashed!",who(b,a))&&(x->hp||faint_message(b,a));
}
/* A miss: Rollout's lock ends (fn_80217E20), Fury Cutter's count resets
 * (fn_80217C04); a locked Thrash's miss goes to PrintMoveMissed, whose
 * ppreduce is not skipped. */
static void missed_lock(C3GeneralMon *x,const C3GeneralMon *y,unsigned effect,unsigned locked,unsigned slot)
{
    if(effect==E_ROLLOUT)cancel_multi(x);
    if(effect==E_FURY_CUTTER)x->fury=0;
    if(locked&&(effect==E_THRASH||effect==E_UPROAR)){spend_pp(x,slot);spend_more(x,slot,y->ability==AB_PRESSURE,0);}
}
static const uint8_t *ai_row(const C3GeneralBattle *b,const C3BattlePack *p,unsigned side);
static int ai_select_dasu(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,const uint8_t reserved[C3_GB_PARTY],int pass);
/* Whether another Pokemon out has still to act this turn
 * (fightFloorIsLastActionFightOutPokemon). */
static int more_to_act(C3GeneralBattle *b,unsigned a,const uint8_t acted[4])
{for(unsigned q=0;q<4;++q)if(q!=a&&alive(b,q)&&!acted[q]&&!(b->dragged>>q&1u))return 1;return 0;}
static int run_move(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,C3GeneralCommand c,const uint8_t acted[4],Landing *land)
{
    C3GeneralMon *x=at(b,a);unsigned r;
    if(!x||!x->hp)return 1;
    b->sync_status=0;
    /* Canceller case 0: Destiny Bond and Grudge end as their user acts, even
     * asleep. */
    x->bond=0;x->grudge=0;
    /* A move stopped before it starts leaves no last move (#120). */
    const uint16_t before_last=x->last_move;   /* a snatched move's user keeps it */
    const uint16_t before_carried=x->carried;
    x->last_move=x->carried=0xFFFFu;
    /* A recharge (joutai 0x12) is told below sleep, ice and Truant, and is
     * over with this turn whatever stopped it (fn_80213558 counts it off). */
    const int tired=x->recharge!=0;x->recharge=0;
    /* The attack turn of a two-turn move (#102) runs the stored move at its
     * stored target, with no PP and no Hyper Mode check. The hidden state
     * ends as the Pokemon acts: sleep, a flinch, confusion or paralysis
     * that stops it here loses the attack, as in Ruby / Sapphire. */
    unsigned charged=x->charge;
    if(charged){c.kind=0;c.slot=(uint8_t)(charged-1u);c.target=x->charge_target;}
    /* A rampage's locked turn (fight_out_pokemon.c:1086): the locked move at
     * a random foe (range 3), no PP; charged covers it from here on. */
    unsigned locked=0;
    if(!charged&&x->rampage){c.kind=0;c.slot=(uint8_t)(x->rampage-1u);charged=x->rampage;locked=1;}
    /* Bide stores energy: no command, PP or Encore (0x22 is set). */
    unsigned biding=0,energy=0,aim=NO_MON;
    if(!charged&&x->bide){c.kind=0;c.slot=(uint8_t)(x->bide-1u);charged=x->bide;biding=1;}
    uint16_t called=charged?x->called_move:0;   /* the locks' stored move */
    const int under=x->vanish!=0;
    x->charge=0;x->vanish=0;
    /* Encore (fn_802128D0, fight_range 80211A00 :10153): any move but
     * Struggle becomes the Encore slot's and picks its target again,
     * whatever was chosen, a locked move too: at range 0 a random foe (one
     * draw) while two or more others are out, else the first one up. Follow
     * Me is asked at once, a charge turn too, and a lock keeps what it says.
     * Range 3 draws as it strikes. */
    const int encored=!tired&&x->encore_turns&&c.slot<4&&x->moves[x->encore_slot&3u]==x->encore_move;
    if(encored){
        if(!charged)c.slot=(uint8_t)(x->encore_slot&3u);
        const uint8_t *em=move_row(p,x->encore_move);unsigned foes[2],nf=0,foe=(1u-a/2u)*2u;
        for(unsigned i=0;i<2;++i)if(alive(b,foe+i))foes[nf++]=foe+i;
        if(em&&nf&&em[3]!=3){int own=be16(em+26)==E_CURSE&&!is_ghost(x);
            c.target=(uint8_t)foes[0];
            if(em[3]==0&&!own&&nf+(unsigned)alive(b,a^1u)>=2){if(!roll(b,nf,&r))return 0;c.target=followed(b,a,foes[r]);}}
    }
    /* What Sketch would take, whatever stops it below; a recharge turn stands
     * for the move that asked for it (fightOutPokemonCheckFightActionSelect). */
    const uint16_t before_picked=x->picked;
    x->picked=tired?before_carried:called?called:c.slot<4?x->moves[c.slot]:STRUGGLE;
    if(tired)landing_guess(b,land,0,followed(b,a,c.target));
    else{const uint8_t *first=move_row(p,called?called:c.slot<4?x->moves[c.slot]:STRUGGLE);if(first){unsigned aim=c.target,drawn;
        if(drawn_in(b,x,first,charged)){aim=followed(b,a,aim);drawn=rod_for(b,a,first,aim);if(drawn!=NO_MON)aim=drawn;}
        landing_guess(b,land,be16(first+26)==E_CURSE&&!is_ghost(x)?5u:first[3],aim);}}
    /* Canceller case 1: during an uproar a sleeper wakes at once (0x759F)
     * and goes on to its move. */
    if(x->status==C3_GB_SLEEP&&kept_awake(b,x)){x->status=0;x->status_turns=0;
        if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s woke up due to the UPROAR!",who(b,a)))return 0;}
    if(x->status==C3_GB_SLEEP){
        /* Early Bird (0x30) counts two turns at once. */
        unsigned step=x->ability==AB_EARLY_BIRD?2u:1u;
        x->status_turns=(uint8_t)(x->status_turns>step?x->status_turns-step:0);
        /* Snore and Sleep Talk go on in their user's sleep, and tell of it later. */
        if(x->status_turns){uint16_t sid=called?called:c.slot<4?x->moves[c.slot]:STRUGGLE;if(tired||(sid!=MOVE_SNORE&&sid!=MOVE_SLEEP_TALK))
            return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is fast asleep.",who(b,a));}
        else
        {x->status=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s woke up!",who(b,a)))return 0;}
    }
    if(x->status==C3_GB_FREEZE){
        if(!roll(b,5,&r))return 0;
        /* Flame Wheel and Sacred Fire (125) go on, to thaw their user when
         * nothing below stops it (canceller case 13). */
        const uint8_t *fm=move_row(p,called?called:c.slot<4?x->moves[c.slot]:STRUGGLE);
        if(!r){x->status=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s was defrosted!",who(b,a)))return 0;}
        else if(tired||!fm||be16(fm+26)!=E_FLAME_WHEEL)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is frozen solid!",who(b,a));
    }
    /* Case 3, Truant (0x7666): nothing below is asked or drawn, and a due
     * recharge goes with it. Case 4, the recharge. */
    if(x->ability==AB_TRUANT&&x->loafing){cancel_multi(x);return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is\nloafing around!",who(b,a));}
    if(tired){cancel_multi(x);return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s must recharge!",who(b,a));}
    if(x->flinch){cancel_multi(x);return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s flinched!",who(b,a));}
    /* The attack canceller's Disable and Taunt cases (#120): the move is
     * not used and no PP is spent (0x75FD, 0x75FF). */
    {uint16_t cid=called?called:c.slot<4?x->moves[c.slot]:STRUGGLE;const uint8_t *cm=move_row(p,cid);char cn[C3_GB_NAME];
     if(x->disable_turns&&cid==x->disabled_move){c3_battle_pack_move_name(p,cid,cn);cancel_multi(x);
        return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s's %s is disabled!",who(b,a),cn);}
     if(x->taunt&&cm&&!be16(cm+22)){c3_battle_pack_move_name(p,cid,cn);cancel_multi(x);
        return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s can't use %s after the TAUNT!",who(b,a),cn);}
     /* Case 8, Imprison (0x7600): a move chosen before it was sealed too. */
     if(sealed(b,a,cid)){c3_battle_pack_move_name(p,cid,cn);cancel_multi(x);
        return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s can't use the\nsealed %s!",who(b,a),cn);}}
    if(x->confusion){
        if(!--x->confusion){if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s snapped out of confusion!",who(b,a)))return 0;}
        else{
            if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is confused!",who(b,a))||!roll(b,2,&r))return 0;
            if(!r)return hits_itself(b,p,a);
        }
    }
    if(x->status==C3_GB_PARALYSIS){
        if(!roll(b,4,&r))return 0;
        if(!r){cancel_multi(x);return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is paralyzed! It can't move!",who(b,a));}
    }
    /* Attract (80211A00 :18292): 0x7571 each turn, and on an even draw
     * 0x7572 and the move ends. */
    if(x->love&&alive(b,x->love-1u)){unsigned q=x->love-1u;
        if(!say(b,C3_GB_EVENT_MESSAGE,a,q,0,"%s is in love with %s!",who(b,a),who(b,q))||!roll(b,2,&r))return 0;
        if(!r){cancel_multi(x);return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is immobilized by love!",who(b,a));}
    }
    /* Canceller case 12, the last (80211A00 :18311): the first turn stores
     * (0x75A9), the second lets go twice the damage taken at whoever stands
     * where the last hitter did; with nobody there, one draw picks a foe,
     * or among all others when only one is left. */
    if(biding){
        if(++x->bide_count<2)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is storing energy!",who(b,a));
        energy=2u*x->bide_damage;if(x->bide_by)aim=x->bide_by-1u;
        x->bide=0;x->bide_count=0;x->bide_by=0;x->bide_damage=0;
        x->last_move=x->carried=lock_move(x,c.slot);
        if(energy&&!alive(b,aim)){unsigned all[3],foes[2],na=0,nf=0;
            for(unsigned q=0;q<4;++q)if(q!=a&&alive(b,q)){all[na++]=q;if(q/2!=a/2)foes[nf++]=q;}
            aim=NO_MON;
            if(na){if(!roll(b,na>1?nf:na,&r))return 0;aim=na>1?foes[r]:all[r];aim=followed(b,a,aim);}}
        if(!energy||aim==NO_MON)
            return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s unleashed energy!",who(b,a))&&say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
    }
    /* Case 13: still frozen, so the move is Flame Wheel or Sacred Fire (0x7561). */
    if(x->status==C3_GB_FREEZE){char fn[C3_GB_NAME];c3_battle_pack_move_name(p,called?called:x->moves[c.slot&3u],fn);
        x->status=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s was defrosted by\n%s!",who(b,a),fn))return 0;}
    int own=0;
    if(!biding){const uint16_t due=called?called:c.slot<4?x->moves[c.slot]:STRUGGLE;
        int h=hyper_shift(b,p,a,due);
        if(h==1&&!charged&&!encored&&c.slot<4&&x->pp[c.slot]&&due!=SHADOW_RUSH)h=hyper_acts(b,p,a,before_last,&c,&own);
        if(h!=1)return h!=0;}
    uint16_t id=called?called:c.slot==4?STRUGGLE:x->moves[c.slot];
    const uint8_t *mv=move_row(p,id);
    if(!mv)return 0;
    /* A stand-in slot reads its 5 PP again next time: the decrement lands
     * in the Pokemon's own slot (pokemonBiosSetPokemonWazaPp, mode 0, at
     * most that move's maximum). Shadow Rush, like Struggle, takes none
     * (fn_802128D0 sets 0x800, which ppreduce asks). What Pressure adds
     * comes once the move and its target are known. */
    if(c.slot<4&&!charged){
        /* WS_HITCHECK's PP test: a chosen move emptied before its turn (Spite)
         * is named and comes to nothing (0x80379021, 0x7662); it leaves no
         * last move. Shadow Rush goes on without PP. */
        if(!x->pp[c.slot]){char en[C3_GB_NAME];
            if(id!=SHADOW_RUSH){c3_battle_pack_move_name(p,id,en);
                return say(b,C3_GB_EVENT_MOVE,a,c.target,id,"%s used %s!",who(b,a),en)&&
                    say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But there was no PP left\nfor the move!");}}
        else if(id!=SHADOW_RUSH)spend_pp(x,c.slot);}
    char name[C3_GB_NAME];c3_battle_pack_move_name(p,id,name);
    /* fn_8022B2CC (:140): the Curse of any but a Ghost is aimed at its user. */
    if(be16(mv+26)==E_CURSE&&!is_ghost(x))c.target=(uint8_t)a;
    /* Follow Me: the move's target from here on (fightFloorSetStatus 0x43
     * writes it into the action), so a lock that starts now keeps it. */
    unsigned rod=NO_MON;
    if(drawn_in(b,x,mv,charged)){c.target=followed(b,a,c.target);
        rod=rod_for(b,a,mv,c.target);
        if(rod!=NO_MON)c.target=(uint8_t)rod;}
    /* Focus Punch (0x80377E2D, fn_80216264): HP lost this turn to a move,
     * a partner's too, breaks it: the PP is spent, the attack string is not
     * told and it leaves no last move. */
    if(be16(mv+26)==E_FOCUS_PUNCH&&(x->hit_physical||x->hit_special)){
        spend_more(x,c.slot,pressure_on(b,a,mv[3],c.target),0);
        return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s lost its focus and\ncouldn't move!",who(b,a));}
    /* Snore in its user's sleep (0x80376ED8): 0x759C before the attack
     * string, but for a Soundproof target, which has blocked it by then. */
    if(be16(mv+26)==E_SNORE&&x->status==C3_GB_SLEEP){
        const C3GeneralMon *y=at(b,alive(b,c.target)?c.target:(unsigned)c.target^1u);
        if(!(y&&y->ability==AB_SOUNDPROOF)&&!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is fast asleep.",who(b,a)))return 0;}
    /* Sleep Talk's (0x80376FA6) comes first in any case. */
    if(be16(mv+26)==E_SLEEP_TALK&&x->status==C3_GB_SLEEP&&!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is fast asleep.",who(b,a)))return 0;
    uint32_t told=b->event_count;
    if(biding){if(!say(b,C3_GB_EVENT_MOVE,a,aim,id,"%s unleashed energy!",who(b,a)))return 0;}
    else if(own){if(!say(b,C3_GB_EVENT_MOVE,a,c.target,id,"%s",""))return 0;}   /* told already */
    else if(!say(b,C3_GB_EVENT_MOVE,a,c.target,id,"%s used %s!",who(b,a),name))return 0;
    if(under)keeps_hidden(b,told,a);
    x->last_move=x->carried=x->picked=id;
    if(!charged)b->made=id;
    uint16_t chosen=id;int aimed=own;
    uint16_t effect=be16(mv+26);unsigned range=mv[3],power=(unsigned)(int16_t)be16(mv+22);
    if(id==STRUGGLE)effect=E_RECOIL;
    /* Nature Power (script 0x80377E9E, callterrainattack fn_80216410): no
     * accuracy or PP step of its own (the one PP its slot lost above is the
     * called move's ppreduce); 0x75D7 names the terrain's move, whose
     * script then runs from the start: its attack string, Protect,
     * accuracy and effects. A one-target move goes to a random foe (one
     * draw, a lone foe too) whatever was chosen; spread moves draw none.
     * The last move stays Nature Power (Disable, Encore, Torment). */
    /* Assist (script 0x80377FE0, fn_80214F10): one draw among its pool, or
     * 0x7647 with the PP spent. It may call Nature Power, which calls on. */
    /* Metronome (0x80376D6D): one draw among its pool. Sleep Talk
     * (0x80376F94): only in its user's sleep; one draw among its pool, or
     * 0x7647, and the picked move's slot is the one in use from here on.
     * Pressure: the called move pays by its own range and target; Sleep
     * Talk pays for itself, and then its move is free (0x800). */
    int free_pp=charged||c.slot>=4||id==SHADOW_RUSH;
    while(effect==E_NATURE_POWER||effect==E_MIRROR_MOVE||effect==E_ASSIST||effect==E_METRONOME||effect==E_SLEEP_TALK){uint16_t cid=0;char cn[C3_GB_NAME];
        int talk=effect==E_SLEEP_TALK;
        if(talk&&!free_pp){spend_more(x,c.slot,pressure_on(b,a,1,NO_MON),0);free_pp=1;}
        if(effect==E_NATURE_POWER)cid=terrain_table[terrain_of(b)].move;
        else if(effect==E_ASSIST){uint16_t pool[24];unsigned k=assist_pool(b,p,a,pool);
            if(!k&&!free_pp)spend_more(x,c.slot,pressure_on(b,a,1,NO_MON),0);
            if(!k)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
            if(!roll(b,k,&r))return 0;
            cid=pool[r];}
        else if(effect==E_METRONOME){uint16_t pool[354];unsigned k=metronome_pool(p,pool);
            if(!k)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
            if(!roll(b,k,&r))return 0;
            cid=pool[r];}
        else if(talk){uint8_t pool[4];C3GeneralMon m=*x;unsigned k=0;
            m.last_move=before_last;   /* Torment still asks for the move before */
            if(x->status==C3_GB_SLEEP)k=sleep_talk_pool(b,p,a,&m,pool);
            if(!k)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
            if(!roll(b,k,&r))return 0;
            c.slot=pool[r];cid=x->moves[c.slot];}
        /* Mirror Move (callmirrormove, fn_8021CCE0): the last copyable move
         * that hit the user; that record gone, one draw among the foes' own
         * (a lone one too); none, 0x7649 with the PP spent. */
        else if(x->mirror_move)cid=x->mirror_move;
        else{uint16_t from[2];unsigned k=mirror_list(x,from);
            if(!k)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"The MIRROR MOVE failed!");
            if(!roll(b,k,&r))return 0;
            cid=from[r];}
        const uint8_t *cm=move_row(p,cid);
        if(!cm)return 0;
        /* Nature Power and Mirror Move have no animation of their own. */
        if(effect==E_METRONOME||effect==E_ASSIST||talk)plays(b,told,a,c.target,id);
        c3_battle_pack_move_name(p,cid,cn);
        if(effect==E_NATURE_POWER&&!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s turned into %s!",name,cn))return 0;
        /* fn_8022B2CC: range 0 or 3 a random foe, else the first one up;
         * the Curse of any but a Ghost its user. */
        if(be16(cm+26)==E_CURSE&&!is_ghost(x))c.target=(uint8_t)a;
        else{unsigned foes[2],nf=0;
            for(unsigned i=0;i<b->active_count;++i){unsigned q=(1u-a/2u)*2u+i;if(alive(b,q))foes[nf++]=q;}
            c.target=nf?(uint8_t)foes[0]:255;aimed=1;
            if(nf&&(cm[3]==0||cm[3]==3)){if(!roll(b,nf,&r))return 0;c.target=(uint8_t)foes[r];}
            if(cm[3]==0){c.target=followed(b,a,c.target);   /* after the draw */
                rod=rod_for(b,a,cm,c.target);
                if(rod!=NO_MON)c.target=(uint8_t)rod;}}
        told=b->event_count;
        if(!say(b,C3_GB_EVENT_MOVE,a,c.target,cid,"%s used %s!",who(b,a),cn))return 0;
        /* The called move's own PP test (0x7662); none is taken from it. */
        if(talk&&!x->pp[c.slot]&&cid!=SHADOW_RUSH)
            return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But there was no PP left\nfor the move!");
        id=called=x->carried=cid;mv=cm;memcpy(name,cn,sizeof name);
        effect=id==STRUGGLE?E_RECOIL:be16(mv+26);range=mv[3];power=(unsigned)(int16_t)be16(mv+22);}
    landing_undo(land);if(c.target!=a)landing_guess(b,land,range,c.target);   /* a called move's; a's own Curse has none */
    /* The rest of ppreduce. A move of range 3, and Counter, pay when their
     * target is known; Snatch, Magic Coat and Spikes that find no room
     * (0x118) never pay more. */
    if(!free_pp&&range!=1&&range!=3&&!(effect==E_SPIKES&&b->spikes[1u-a/2u]>=3))spend_more(x,c.slot,pressure_on(b,a,range,c.target),0);
    uint8_t own_row[56];
    if(effect==E_HIDDEN_POWER){mv=mon_row(p,x,id,own_row);power=be16(mv+22);}
    /* Snatch (fn_8022A504, in WS_HITCHECK): a move with row byte 9 goes to
     * whoever waits for it, foe or partner, in the order they acted: every
     * one of them has its line (0x75F0) and stops waiting, the last gets
     * the move. The thief is its user from here on, its own sleep or
     * paralysis not asked, and Psych Up copies the one it was taken from.
     * The victim has spent its PP. Its last move stays the one before, but
     * for Psych Up: moveend case 14 swaps the two back first, and only then
     * writes the attacker's (read from the code, not seen in the game). */
    if(mv[9]==1){unsigned thief=NO_MON;
        for(unsigned k=1;k<=4;++k)for(unsigned q=0;q<4;++q){C3GeneralMon *m=at(b,q);
            if(!m||!m->hp||m->snatch!=k)continue;
            m->snatch=0;thief=q;
            if(x->ability==AB_PRESSURE)spend_known(m,MOVE_SNATCH,1);
            told=b->event_count;
            if(!say(b,C3_GB_EVENT_MESSAGE,q,a,0,"%s SNATCHED\n%s's move!",who(b,q),who(b,a)))return 0;}
        if(thief!=NO_MON){
            if(range==5){x->last_move=before_last;x->carried=before_carried;x->picked=before_picked;}
            /* The same swap leaves the thief as the victim's target. */
            {C3GeneralMon *m=at(b,thief);m->landed_move=id;m->landed_type=mv[2];m->landed_by=(uint8_t)(a+1u);}
            c.target=(uint8_t)(range==5?thief:a);a=thief;x=at(b,a);x->carried=id;}}
    /* Secret Power (WS_HIMITUNOTIKARA, then EffectHit): the terrain's side
     * effect at the row's chance, stopped silently by whatever stops it. */
    if(effect==E_SECRET_POWER)effect=terrain_table[terrain_of(b)].effect;
    int s=0,delta=0,self=0,hit_stat=0;
    int is_stat=stat_effect(effect,&s,&delta,&self,&hit_stat);
    /* The charge turn: the move's PP is spent now, the attack comes next
     * turn. Skull Bash raises Defense; Fly, Dig, Dive and Bounce hide the
     * Pokemon (fn_80216874). Solar Beam (effect 0x97) fires at once in sun
     * (fn_802128D0: the weather 1 test before fn_8022B2CC picks its target). */
    if(two_turn(effect)&&!charged&&c.slot<4&&!(effect==E_SOLARBEAM&&weather_now(b,1)==W_SUN)){
        int ok;const char *n=who(b,a);
        charges(b,told,a,c.target,id);
        x->charge=(uint8_t)(c.slot+1u);x->called_move=called;x->charge_target=c.target;x->vanish=(uint8_t)vanish_of(id);
        if(x->vanish)keeps_hidden(b,told,a);
        switch(effect){
        case E_RAZOR_WIND:ok=say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s whipped up a whirlwind!",n);break;
        case E_SKY_ATTACK:ok=say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is glowing!",n);break;
        case E_SKULL_BASH:ok=say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s lowered its head!",n)&&change_stage(b,a,1,1);break;
        case E_SOLARBEAM:ok=say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s took in sunlight!",n);break;
        default:
            if(x->vanish==2)ok=say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s dug a hole!",n);
            else if(x->vanish==3)ok=say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s hid underwater!",n);
            else if(id==MOVE_BOUNCE)ok=say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s sprang up!",n);
            else ok=say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s flew up high!",n);
        }
        /* Its script passes the hit check and ends as a hit's does (0x80375FBF):
         * the target has met this move already. */
        if(land->m)move_landed(b,p,a,land->at,chosen,id,mv[2]);
        return ok;
    }
    /* Helping Hand (0x75DC, priority +5, no Protect, no accuracy): the
     * partner's next move this turn does x1.5 damage; no partner on the
     * field, or either already helped, fails (#120). */
    if(effect==E_HELPING_HAND){unsigned q=a^1u;C3GeneralMon *y=b->active_count>1?at(b,q):NULL;
        if(!y||!y->hp||x->helping||y->helping)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
        plays(b,told,a,q,id);y->helping=1;return say(b,C3_GB_EVENT_MESSAGE,a,q,0,"%s is ready to help %s!",who(b,a),who(b,q));}
    /* Magic Coat (fn_80214E50, 0x75ED): fails as Snatch does; no draw. */
    if(effect==E_MAGIC_COAT){char mn[C3_GB_NAME];
        if(!more_to_act(b,a,acted))return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
        plays(b,told,a,c.target,id);
        x->coat=1;c3_battle_pack_move_name(p,id,mn);
        {unsigned foe=(1u-a/2u)*2u;move_landed(b,p,a,alive(b,foe)?foe:foe+1u,chosen,id,mv[2]);}
        return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s shrouded itself\nin %s!",who(b,a),mn);}
    /* Snatch (fn_80214DB0): fails only when nobody who is out has still to
     * act; no draw. It counts as a hit on the first foe for Mirror Move. */
    if(effect==E_SNATCH){unsigned last=0,foe=(1u-a/2u)*2u;
        for(unsigned q=0;q<4;++q){C3GeneralMon *m=at(b,q);if(m&&m->snatch>last)last=m->snatch;}
        if(!more_to_act(b,a,acted))return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
        plays(b,told,a,c.target,id);
        x->snatch=(uint8_t)(last+1u);
        move_landed(b,p,a,alive(b,foe)?foe:foe+1u,chosen,id,mv[2]);
        return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s waits for its target\nto make a move!",who(b,a));}
    /* Fake Out (WS_NEKODAMASHI): only while the user's first-turn count
     * (0xED) is up; else 0x7647 after the attack string, no accuracy roll. */
    if(effect==E_FAKE_OUT&&!x->fresh)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
    /* Bide (setbide, fn_8021B760): the lock is set, no line of its own. */
    if(effect==E_BIDE&&!biding&&c.slot<4){charges(b,told,a,c.target,id);cancel_multi(x);x->bide=(uint8_t)(c.slot+1u);x->called_move=called;return 1;}
    /* Curse (0x80377269), not a Ghost's: Speed -1, Attack +1, Defense +1,
     * each with its line, a stage at its limit too; it fails only with all
     * three there. No draw; Mist and Clear Body do not stop it. Special
     * 0x2D (playanimation 0x1A) in place of the move's own animation. */
    if(effect==E_CURSE&&!is_ghost(x)){
        if(x->stages[4]<=-6&&x->stages[0]>=6&&x->stages[1]>=6)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
        if(told<b->event_count)b->events[told].special=0x2D;
        return change_stage(b,a,4,-1)&&change_stage(b,a,0,1)&&change_stage(b,a,1,1);}
    /* A Ghost's (0x8037730B): no accuracy roll, past Protect; a hidden or
     * already cursed target fails it. Half its max HP, down to a faint. */
    if(effect==E_CURSE){uint8_t one[3];int k=targets_of(b,a,range,c.target,one);
        if(k<0)return 0;
        if(!k)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But there was no target...");
        unsigned d=one[0];C3GeneralMon *y=at(b,d);
        if(!y||(y->vanish&&y->locked_by!=a+1u)||y->cursed)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
        plays(b,told,a,d,id);landing_start(b,land,d);y->cursed=1;
        if(!hurt_as(b,a,x->max_hp/2u,0))return 0;
        uint32_t first=b->event_count;   /* its second op 09: after the user's bar */
        if(
           !say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s cut its own HP and\nlaid a CURSE on %s!",who(b,a),who(b,d)))return 0;
        part(b,first,a,d,id);
        move_landed(b,p,a,d,chosen,id,mv[2]);
        return x->hp?1:faint_message(b,a);}
    /* Memento (script 0x80377D42, fn_80216650): the user faints whatever
     * stops the drops, Protect too, unless both stages are at their floor.
     * No roll; a hidden target is reached. Its HP goes first, its faint is
     * told last. A stage at the floor is passed over in silence, Mist and
     * Clear Body speak once. The target's Mirror Move record is written
     * after the faint has cleared it (read from the order of the code). */
    if(effect==E_MEMENTO){uint8_t one[3];int k=targets_of(b,a,range,c.target,one);
        if(k<0)return 0;
        if(!k)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But there was no target...");
        unsigned d=one[0];C3GeneralMon *y=at(b,d);int guarded=y->protect==1&&mv[7];
        if(!guarded&&y->stages[0]<=-6&&y->stages[2]<=-6)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
        if(!hurt_as(b,a,x->hp,0))return 0;
        if(guarded){if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s protected itself!",who(b,d)))return 0;}
        else{int low0=at_floor(b,d,0),low2=at_floor(b,d,2);
            plays(b,told,a,d,id);
            if((!low0&&!lower_stage(b,d,0,-2,1))||
               (!low2&&!lower_stage(b,d,2,-2,y->ability!=AB_CLEAR_BODY&&y->ability!=AB_WHITE_SMOKE&&!b->mist[d/2])))return 0;
            const uint8_t *cm=move_row(p,chosen);
            if(!low0&&!low2&&cm&&cm[10])y->mirror_move=chosen;}
        return faint_message(b,a);}
    /* Teeter Dance (0x803782C6): everyone else who is out, by slot and then
     * by side, the partner as any foe. Each has the checks to itself: Own
     * Tempo, confused already, Protect, hidden, one accuracy draw, and only
     * then Safeguard. No type is asked, and row byte 10 keeps it from
     * Mirror Move. */
    if(effect==E_TEETER_DANCE){static const uint8_t turn[4]={0,2,1,3};
        for(unsigned k=0;k<4;++k){unsigned d=turn[k];C3GeneralMon *y=at(b,d);int hit,immune,go;
            if(d==a||!alive(b,d))continue;
            landing_start(b,land,d);
            if(!(go=status_move_checks(b,p,d,E_CONFUSE,mv[2])))return 0;
            if(go!=1)continue;
            if(y->protect==1&&mv[7]){if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s protected itself!",who(b,d)))return 0;continue;}
            if(y->vanish&&y->locked_by!=a+1u){if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s's attack missed!",who(b,a)))return 0;continue;}
            if(!hit_roll(b,a,d,mv,effect,&hit))return 0;
            if(!hit){if(!miss_line(b,p,a,d,id,mv,&immune))return 0;continue;}
            if(b->safeguard[d/2]){if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s is protected by SAFEGUARD!",who(b,d)))return 0;continue;}
            if(!roll(b,4,&r))return 0;
            plays(b,told,a,d,id);
            y->confusion=(uint8_t)(2+r);move_landed(b,p,a,d,chosen,id,mv[2]);
            uint32_t first=b->event_count;
            if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s became confused!",who(b,d)))return 0;
            part(b,first,a,d,id);}
        return 1;}
    /* Future Sight, Doom Desire (0x80377848, fn_80216D9C): only what will
     * strike the target's position is worked out now, from both as they
     * are. Neither Protect, hiding nor accuracy is asked, and nothing is
     * drawn; it fails while one already waits there. 0x75D1, 0x75D3. */
    if(effect==E_FUTURE_SIGHT){uint8_t one[3];int k=targets_of(b,a,range,c.target,one);uint32_t v;
        if(k<0)return 0;
        if(!k)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But there was no target...");
        unsigned d=one[0];
        if(b->future[d])return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
        if(!damage(b,p,a,d,id,mv,power,0,&v,NULL,NULL,NULL))return 0;
        plays(b,told,a,d,id);
        b->future[d]=3;b->future_by[d]=(uint8_t)a;b->future_move[d]=id;b->future_damage[d]=v;
        move_landed(b,p,a,d,chosen,id,mv[2]);
        return id==MOVE_DOOM_DESIRE?say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s chose\n%s as its destiny!",who(b,a),name):
                                    say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s foresaw an attack!",who(b,a));}
    /* Self / side moves: played unless they fail or no stage can move. */
    if(!power&&(range==2||range==5||range==7||self)){
        #define ROOM(stat) (x->stages[stat]<6)
        plays(b,told,a,c.target,id);
        if(is_stat&&self){if(x->stages[effect_stage[s]]==(delta>0?6:-6))plays_not(b,told);
            return change_stage(b,a,effect_stage[s],delta);}
        switch(effect){
        case E_HAZE:for(unsigned q=0;q<4;++q){C3GeneralMon *m=at(b,q);if(m)memset(m->stages,0,sizeof m->stages);}
            return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"All stat changes were eliminated!");
        case E_REFLECT:case E_LIGHT_SCREEN:{unsigned k=effect==E_LIGHT_SCREEN;
            if(b->screens[a/2][k])return fails(b,told,a);
            b->screens[a/2][k]=5;return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s raised its team's %s!",who(b,a),k?"Sp. Def":"Defense");}
        /* #120. Focus Energy (0x803769A4): joutai 0x0F once, 0x7593. */
        case E_FOCUS_ENERGY:
            if(x->focus_energy)return fails(b,told,a);
            x->focus_energy=1;return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is getting pumped!",who(b,a));
        /* Mud Sport and Water Sport (fn_802149B8, 0x75F1 / 0x75F2): fail
         * only when this Pokemon already has the same one. Charge
         * (WS_JUUDEN, 0x75D6) never fails: used again, it starts over. */
        case E_MUD_SPORT:case E_WATER_SPORT:{uint8_t *f=effect==E_MUD_SPORT?&x->mud_sport:&x->water_sport;
            if(*f)return fails(b,told,a);
            *f=1;return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s's power was weakened!",effect==E_MUD_SPORT?"Electricity":"Fire");}
        /* Spikes (fn_802182D4): a layer more on the other side's ground, up
         * to three; no roll, nobody need be there. 0x75C4. */
        case E_SPIKES:{unsigned o=1u-a/2u;
            if(b->spikes[o]>=3)return fails(b,told,a);
            ++b->spikes[o];move_landed(b,p,a,alive(b,o*2u)?o*2u:o*2u+1u,chosen,id,mv[2]);return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s\nteam had SPIKES scattered around it!",side_word(b,o));}
        /* Perish Song (fn_80218018): everyone out, the user and its partner
         * too, but for those already counting and the Soundproof; it fails
         * only when that leaves nobody. No roll; Protect does not stop it.
         * 0x7660, then 0x7614 for each Soundproof Pokemon. */
        case E_PERISH_SONG:{unsigned took=0;
            for(unsigned q=0;q<4;++q){C3GeneralMon *m=at(b,q);
                if(m&&m->hp&&!m->perish&&m->ability!=AB_SOUNDPROOF){m->perish=4;++took;}}
            spend_known(x,MOVE_PERISH_SONG,pressure_count(b,a,0));   /* done or not */
            if(!took)return fails(b,told,a);
            if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"All affected POK\xC3\xA9MON will faint in\nthree turns!"))return 0;
            for(unsigned q=0;q<4;++q){C3GeneralMon *m=at(b,q);
                if(m&&m->hp&&m->ability==AB_SOUNDPROOF&&!say(b,C3_GB_EVENT_MESSAGE,q,q,0,"%s's %s\nblocks %s!",who(b,q),ability_name(m->ability),name))return 0;}
            return 1;}
        /* Belly Drum (fn_80217434): half its max HP, which must leave some,
         * for Attack +6 from any lower stage. No roll. 0x75CB. */
        case E_BELLY_DRUM:{unsigned half=x->max_hp/2u?x->max_hp/2u:1u,before;int was=x->stages[0];
            if(was>=6||x->hp<=half)return fails(b,told,a);
            x->stages[0]=6;if(!hurt_as(b,a,half,0))return 0;
            before=b->event_count;
            if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s cut its own HP and\nmaximized ATTACK!",who(b,a)))return 0;
            if(b->event_count>before){b->events[before].stat=0;b->events[before].stat_delta=(int8_t)(6-was);}
            return 1;}
        /* Stockpile (fn_8021C490, 0x75A4 / 0x75A5): up to three, no stage. */
        case E_STOCKPILE:
            if(x->stockpile>=3)plays_not(b,told);
            if(x->stockpile>=3)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s can't STOCKPILE\nany more!",who(b,a));
            ++x->stockpile;return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s STOCKPILED %u!",who(b,a),x->stockpile);
        /* Swallow (fn_8021C190): max HP / 4, 2 or 1 for a stock of 1, 2 or
         * 3. It is used up at full HP too (0x7659, 0x7577). */
        case E_SWALLOW:{unsigned amount=x->stockpile>=3?x->max_hp:x->stockpile==2?x->max_hp/2u:x->max_hp/4u;
            if(!x->stockpile||x->hp>=x->max_hp)plays_not(b,told);
            if(!x->stockpile)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed to SWALLOW a thing!");
            x->stockpile=0;
            if(x->hp>=x->max_hp)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s's HP is full!",who(b,a));
            heal(b,a,amount?amount:1u);return 1;}
        /* Refresh (fn_80216364, 0x75D8): poison, burn and paralysis only. */
        case E_REFRESH:
            if(!x->status||x->status==C3_GB_SLEEP||x->status==C3_GB_FREEZE)return fails(b,told,a);
            x->status=0;x->status_turns=0;x->toxic_count=0;
            return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s's status returned\nto normal!",who(b,a));
        /* Heal Bell and Aromatherapy (fn_8021847C, 0x765F / 0x75F4): the
         * user's whole side, on the field and off, and never a failure. The
         * bell passes over Soundproof: the present ability of those out,
         * then the species' own of everyone, those out again included. */
        case E_HEAL_BELL:{int bell=id==MOVE_HEAL_BELL;unsigned side=a/2u;
            for(unsigned q=side*2u;q<side*2u+2u;++q){C3GeneralMon *m=at(b,q);
                if(m&&m->hp&&!(bell&&m->ability==AB_SOUNDPROOF)){m->status=0;m->status_turns=0;m->toxic_count=0;}}
            for(unsigned i=0;i<b->party_count[side];++i){C3GeneralMon *m=&b->party[side][i];
                if(m->hp&&!(bell&&(m->own_ability?m->own_ability-1u:m->ability)==AB_SOUNDPROOF)){m->status=0;m->status_turns=0;m->toxic_count=0;}}
            if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,bell?"A bell chimed!":"A soothing aroma wafted through\nthe area!"))return 0;
            for(unsigned j=0;bell&&j<2;++j){unsigned q=a^j;C3GeneralMon *m=at(b,q);
                if(m&&m->hp&&m->ability==AB_SOUNDPROOF&&!say(b,C3_GB_EVENT_MESSAGE,q,q,0,"%s's %s\nblocks %s!",who(b,q),ability_name(m->ability),name))return 0;}
            return 1;}
        /* Imprison (fn_80215374, 0x75EA): fails when its user has done so
         * already, or no foe out knows any of its moves. */
        case E_IMPRISON:{int shared=0;
            for(unsigned q=(1u-a/2u)*2u,e=q+2u;q<e;++q){const C3GeneralMon *m=at(b,q);
                for(unsigned k=0;m&&m->hp&&k<4;++k)shared|=x->moves[k]!=0x163&&slot_of(m,x->moves[k])>=0;}
            if(!x->imprison)spend_known(x,MOVE_IMPRISON,pressure_count(b,a,1));
            if(x->imprison||!shared)return fails(b,told,a);
            x->imprison=1;
            return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s sealed the\nopponent's move!",who(b,a));}
        /* Wish (fn_80215AEC): one at a position; nothing is said. */
        case E_WISH:
            if(b->wish[a])return fails(b,told,a);
            b->wish[a]=2;b->wish_by[a]=b->active[a/2][a%2];return 1;
        case E_CHARGE:x->charged=2;return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s began charging\npower!",who(b,a));
        /* Ingrain (WS_NEWOHARU, 0x75E4): no roll, no turn limit. */
        case E_INGRAIN:
            if(x->rooted)return fails(b,told,a);
            x->rooted=1;return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s planted its roots!",who(b,a));
        /* Baton Pass: only an empty bench fails it, not Mean Look or
         * Ingrain. The hero's choice stops the turn (turn_rest). */
        case E_BATON_PASS:{int n=next_healthy(b,a/2,a%2);
            if(n<0)return fails(b,told,a);
            if(a/2==0&&b->choose_replace&&!b->link&&!b->info.cpu_side0){b->passing=1;b->replace_pending=(uint8_t)(1u<<a);return 1;}
            {const uint8_t *ai=ai_row(b,p,a/2);if(ai)n=ai_select_dasu(b,p,ai,a,NULL,1);}
            return n>=0&&baton_pass(b,p,a,(unsigned)n);}
        /* Destiny Bond (WS_MICHIDURE, 0x75BB): no roll; its failure rule
         * (kind byte 0x18) is off in every encounter's kind. */
        case E_DESTINY_BOND:x->bond=1;return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is trying to take its\nfoe with it!",who(b,a));
        /* Grudge (WS_ONNEN 0x8037826E, 0x75EB): no roll; its failure rule,
         * already set, never holds, for acting has just cleared it. */
        case E_GRUDGE:x->grudge=1;return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s wants the opponent\nto bear a GRUDGE!",who(b,a));
        /* Camouflage (0x803786DA, fn_802146C4, 0x7574): both types become
         * the terrain's until it leaves the field; having it in either
         * fails it. No roll. */
        case E_CAMOUFLAGE:{uint8_t ty=terrain_table[terrain_of(b)].type;
            if(x->types[0]==ty||x->types[1]==ty)return fails(b,told,a);
            return retype(b,a,ty);}
        /* Conversion 2 (0x80376F2C, fn_80219354): both types become one that
         * the last move to land on it is weak against (0x42) or cannot touch
         * (0x43), not one it has now; one draw, for a single one too. Shadow
         * Rush does not count, nor a two-turn move or Bide while whoever
         * stands where its user stood is locked. */
        case E_CONVERSION2:{uint16_t lm=x->landed_move;const uint8_t *lv=lm!=0xFFFFu&&lm!=SHADOW_RUSH?move_row(p,lm):NULL;
            const C3GeneralMon *q=x->landed_by?at(b,x->landed_by-1u):NULL;uint8_t fit[18];unsigned k=0;
            if(lv&&q&&(two_turn(be16(lv+26))||be16(lv+26)==E_BIDE)&&(q->charge||q->bide||q->rampage))lv=NULL;
            for(unsigned ty=0;lv&&ty<18;++ty){unsigned code=x->landed_type<18?be16(p->bytes+p->types_at+x->landed_type*TYPE_ROW+8+ty*2u):0;
                if((code==0x42||code==0x43)&&ty!=x->types[0]&&ty!=x->types[1])fit[k++]=(uint8_t)ty;}
            if(!k)return fails(b,told,a);
            if(!roll(b,k,&r))return 0;
            return retype(b,a,fit[r]);}
        /* Defense Curl (WS_MARUKUNARU, 0x1A) and Minimize (WS_CHIISAKUNARU,
         * 0x23): the flag stays set even when the stage won't go higher. */
        case E_DEFENSE_CURL:x->curled=1;if(!ROOM(1))plays_not(b,told);return change_stage(b,a,1,1);
        case E_MINIMIZE:x->minimized=1;if(!ROOM(6))plays_not(b,told);return change_stage(b,a,6,1);
        /* Safeguard (fn_802178F4, side 0x4B) and Mist (fn_8021A764, 0x4C):
         * 5 turns for the user's side; already up, the move fails. */
        case E_SAFEGUARD:
            if(b->safeguard[a/2])return fails(b,told,a);
            b->safeguard[a/2]=5;return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s covered by a veil!",side_word(b,a/2));
        case E_MIST:
            if(b->mist[a/2])return fails(b,told,a);
            b->mist[a/2]=5;return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s became shrouded in MIST!",side_word(b,a/2));
        case E_RESTORE_HP:case E_SOFTBOILED:case E_MORNING_SUN:case E_SYNTHESIS:case E_MOONLIGHT:{
            if(x->hp==x->max_hp)plays_not(b,told);
            if(x->hp==x->max_hp)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s's HP is full!",who(b,a));
            /* Morning Sun, Synthesis, Moonlight: half in clear weather, 2/3
             * in sun, a quarter in other weather (Ruby / Sapphire's
             * recoverbasedonsunlight; Colosseum's sub-script is not decoded). */
            unsigned amount=x->max_hp/2u,w=weather_now(b,1);
            if((effect==E_MORNING_SUN||effect==E_SYNTHESIS||effect==E_MOONLIGHT)&&w)amount=w==W_SUN?x->max_hp*20u/30u:x->max_hp/4u;
            heal(b,a,amount?amount:1u);return 1;}
        case E_RAIN_DANCE:case E_SUNNY_DAY:case E_SANDSTORM:case E_HAIL:{
            unsigned w=effect==E_SUNNY_DAY?W_SUN:effect==E_RAIN_DANCE?W_RAIN:effect==E_SANDSTORM?W_SAND:W_HAIL;
            if(b->weather==w)plays_not(b,told);
            return set_weather(b,a,w);}
        case E_REST:
            if(x->status==C3_GB_SLEEP||kept_awake(b,x)||status_guard(x,C3_GB_SLEEP))plays_not(b,told);
            if(x->status==C3_GB_SLEEP)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is already asleep!",who(b,a));   /* a stolen one's */
            if(kept_awake(b,x))return say(b,C3_GB_EVENT_MESSAGE,a,a,0,awake_text(x),who(b,a));
            if(status_guard(x,C3_GB_SLEEP))return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s stayed awake using its %s!",who(b,a),ability_name(x->ability));
            if(x->hp==x->max_hp)return fails(b,told,a);
            x->status=C3_GB_SLEEP;x->status_turns=3;heal(b,a,x->max_hp);
            return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s slept and became healthy!",who(b,a));
        /* fn_8021D224: one draw, always, under 0xFFFF, 0x7FFF, 0x3FFF or
         * 0x1FFF after 0, 1, 2 or 3 that worked in a row, whichever of the
         * three they were; never as the last to act. A failure starts over. */
        case E_PROTECT:case E_ENDURE:{uint16_t v;
            if(!shield_move(before_carried))x->shielded=0;
            if(!c3_battle_rng_next16(&b->rng,&v))return 0;
            if(v>=0xFFFFu>>x->shielded||!more_to_act(b,a,acted)){x->shielded=0;return fails(b,told,a);}
            if(x->shielded<3)++x->shielded;
            x->protect=effect==E_PROTECT?1:2;}
            return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s %s itself!",who(b,a),effect==E_PROTECT?"protected":"braced");
        case E_BULK_UP:if(!ROOM(0)&&!ROOM(1))plays_not(b,told);return change_stage(b,a,0,1)&&change_stage(b,a,1,1);
        case E_CALM_MIND:if(!ROOM(2)&&!ROOM(3))plays_not(b,told);return change_stage(b,a,2,1)&&change_stage(b,a,3,1);
        case E_DRAGON_DANCE:if(!ROOM(0)&&!ROOM(4))plays_not(b,told);return change_stage(b,a,0,1)&&change_stage(b,a,4,1);
        case E_COSMIC_POWER:if(!ROOM(1)&&!ROOM(3))plays_not(b,told);return change_stage(b,a,1,1)&&change_stage(b,a,3,1);
        /* Follow Me (fn_802165B4, 0x75D5): never fails; the side's last
         * user of it counts. */
        case E_FOLLOW_ME:b->follow[a/2]=(uint8_t)(a+1u);
            return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s became the center\nof attention!",who(b,a));
        case E_SPLASH:return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But nothing happened!");
        default:if(id==MOVE_TELEPORT)plays_not(b,told);   /* 0x8037793B has no animation */
            return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But nothing happened!");
        }
        #undef ROOM
    }
    /* Damp (fn_8021D090, 0x7604): Selfdestruct and Explosion end here, PP
     * spent and nobody hurt. The holder counts as their target, hit. */
    if(effect==E_EXPLOSION){unsigned h=damp_holder(b);
        if(h!=NO_MON){C3GeneralMon *y=at(b,h);char mn[C3_GB_NAME];
            landing_start(b,land,h);y->landed_move=id;y->landed_type=(uint8_t)move_type(b,id,mv);y->landed_by=(uint8_t)(a+1u);
            move_landed(b,p,a,h,chosen,id,y->landed_type);
            c3_battle_pack_move_name(p,id,mn);
            return say(b,C3_GB_EVENT_MESSAGE,h,a,0,"%s's %s\nprevents %s from using\n%s!",who(b,h),ability_name(y->ability),who(b,a),mn);}
        /* The user's blast (0x80376171) whatever becomes of the targets. */
        plays(b,told,a,c.target,id);}
    /* Counter / Mirror Coat (fightSeqAimStoredTarget, fight_range_candidate
     * _80219838): the position that last hit the user physically /
     * specially this turn, a foe still standing there, is the target;
     * otherwise 0x7647 before the accuracy roll. */
    uint8_t list[3];int n;
    if(effect==E_COUNTER||effect==E_MIRROR_COAT){int phys=effect==E_COUNTER;
        unsigned got=phys?x->hit_physical:x->hit_special,by=phys?x->hit_physical_by:x->hit_special_by;
        if(!got||!by||(by-1u)/2u==a/2u||!alive(b,by-1u))return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!");
        /* A Follow Me user takes it in the hitter's place. */
        list[0]=followed(b,a,by-1u);n=1;
        if(!free_pp)spend_more(x,c.slot,pressure_on(b,a,range,list[0]),0);}
    /* A locked turn's target was drawn as the action was built. */
    else if((locked||(aimed&&range==3))&&c.target<4&&c.target/2u!=a/2u&&alive(b,c.target)){list[0]=(uint8_t)c.target;n=1;}
    else if(biding){list[0]=(uint8_t)aim;n=1;}
    else n=targets_of(b,a,range,c.target,list);
    if(n<0)return 0;
    if(!n)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But there was no target...");
    if(range==3&&!free_pp)spend_more(x,c.slot,pressure_on(b,a,range,list[0]),0);
    /* Magnitude (fn_802177E4): one draw % 100 for the whole use, and
     * 0x75CA before any accuracy roll. Eruption / Water Spout
     * (fn_80215720): 150 x HP / max HP, at least 1, once for both foes. */
    if(effect==E_MAGNITUDE){static const uint8_t cut[6]={5,15,35,65,85,95};unsigned k=0;
        if(!roll(b,100,&r))return 0;
        while(k<6&&r>=cut[k])++k;
        power=k<6?10u+20u*k:150u;
        if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"MAGNITUDE %u!",k+4u))return 0;}
    if(effect==E_ERUPTION){power=x->max_hp?power*x->hp/x->max_hp:1u;if(!power)power=1;}
    uint32_t dealt_total=0;
    /* The target whose exchange (after_hit) is still to end, and whether
     * the hit made contact: it ends after the move's own effects. */
    unsigned met=NO_MON,hue=0,lost=0,dealt=0;int contact=0,struck=0,taken=0,passed=0,dozing=x->status==C3_GB_SLEEP;   /* Snore, or a move of Sleep Talk's */
    for(int t=0;t<n;++t){unsigned d=list[t];C3GeneralMon *y=at(b,d);
        if(met!=NO_MON){if((struck&&(!rage_builds(b,a,met)||!fire_thaws(b,p,a,met,id)))||!after_hit(b,a,met,contact,hue,mv,lost,dealt))return 0;met=NO_MON;contact=0;struck=0;hue=0;}
        /* A user taken by Destiny Bond still strikes its other targets. */
        if(!x->hp&&!taken)break;
        if(!y||!y->hp)continue;
        if(effect==E_EXPLOSION)landing_undo(land);else landing_start(b,land,d);
        /* Endeavor (fn_80215808): a target with no more HP than the user
         * fails before the accuracy roll (0x7647). */
        if(effect==E_ENDEAVOR&&y->hp<=x->hp){if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;continue;}
        /* WS_HITCHECK: Soundproof (0x2B) blocks a sound move (row byte 16)
         * with 0x7613; a locked user spends no PP and its uproar goes on. */
        if(mv[16]&&y->ability==AB_SOUNDPROOF){char bn[C3_GB_NAME];c3_battle_pack_move_name(p,id,bn);
            if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s blocks %s!",who(b,d),ability_name(y->ability),bn))return 0;
            continue;}
        /* Magic Coat (fight_range_80229C28.c:277): a move with row byte 8,
         * a partner's too, goes back to its user (0x75EE), once; the holder
         * is its user from here on, for its last move and Mirror Move as
         * well. One at both foes (moveend case 16) then goes on to the
         * first user's partner, whose own coat may send it back again, but
         * only when it has not passed from one target to the next before. */
        if(t)passed=1;
        if(y->coat&&mv[8]==1){char bn[C3_GB_NAME];unsigned back=a;
            c3_battle_pack_move_name(p,id,bn);y->coat=0;
            if(x->ability==AB_PRESSURE)spend_known(y,MOVE_MAGIC_COAT,1);
            told=b->event_count;
            if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s's %s\nwas bounced back by MAGIC COAT!",who(b,a),bn))return 0;
            if(!passed){x->last_move=before_last;x->carried=before_carried;x->picked=before_picked;}   /* as with Snatch */
            land->a=d;
            a=d;x=y;x->last_move=x->carried=x->picked=chosen=id;
            back=followed(b,a,back);   /* fn_8021D40C case 1 */
            list[0]=(uint8_t)back;n=1;
            if(range==4&&!passed&&alive(b,back^1u))list[n++]=(uint8_t)(back^1u);
            t=-1;continue;}
        /* Lightning Rod (0x803796F3, 0x761E): told as the move gets here,
         * before Protect and the accuracy, not of one sent back above. */
        if(d==rod&&!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s\ntook the attack!",who(b,d),ability_name(AB_LIGHTNING_ROD)))return 0;
        /* Snore by a Pokemon that is awake, or woke up to use it. */
        if(effect==E_SNORE&&x->status!=C3_GB_SLEEP){if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;continue;}
        /* Dream Eater (0x80376202) on a target that is awake: no draw, before
         * Protect. No flag marks it a miss, so Mirror Move learns it. */
        if(effect==E_DREAM_EATER&&y->status!=C3_GB_SLEEP){
            if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s wasn't affected!",who(b,d)))return 0;
            move_landed(b,p,a,d,chosen,id,move_type(b,id,mv));continue;}
        if(y->protect==1&&mv[7]&&effect!=E_PSYCH_UP){
            /* WS_HITCHECK: Protect ends the attacker's multi-turn moves. */
            /* A locked turn blocked so still spends its PP (the cancel comes
             * before the scripts' 0x22 test); Fury Cutter's count resets. */
            if(x->rampage){if(locked){spend_pp(x,c.slot);spend_more(x,c.slot,y->ability==AB_PRESSURE,0);}cancel_multi(x);}
            if(effect==E_FURY_CUTTER)x->fury=0;
            /* Spit Up (0x80377BD1): the stock is spent on it; none, 0x7658. */
            if(effect==E_SPIT_UP){
                if(!x->stockpile){if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed to SPIT UP a thing!"))return 0;continue;}
                x->stockpile=0;}
            if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s protected itself!",who(b,d)))return 0;
            if(effect==E_CRASH&&!crash(b,p,a,d,id,mv,power))return 0;
            continue;}
        if(!power){int go=status_move_checks(b,p,d,effect,mv[2]);if(!go)return 0;
            if(go==3)move_landed(b,p,a,d,chosen,id,move_type(b,id,mv));
            if(go!=1)continue;}
        /* This user has locked on to the target (fn_80228DAC, after Protect):
         * the move finds it hidden or not and draws no accuracy. Mean Look's
         * script asks for a target in sight all the same. */
        int sure=y->locked_by==a+1u;
        /* Pain Split (0x80376E8D, fn_802195A0): half of both HP together,
         * rounded down, to each, up to its maximum. No roll, no type; a
         * hidden target fails it. The user's bar, the target's, one line.
         * Bide stores the target's loss; Counter does not see it. */
        if(effect==E_PAIN_SPLIT){
            if(y->vanish&&!sure){if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;continue;}
            plays(b,told,a,d,id);
            unsigned half=((unsigned)x->hp+y->hp)/2u;
            if(y->hp>half){bide_store(y,y->hp-half,a);faced_hit(b,a,d,y->hp-half);}
            if(!set_hp(b,a,half))return 0;
            uint32_t first=b->event_count;   /* its second op 09: after the user's bar */
            if(!set_hp(b,d,half))return 0;
            part(b,first,a,d,id);
            if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"The battlers shared their pain!"))return 0;
            move_landed(b,p,a,d,chosen,id,move_type(b,id,mv));continue;}
        /* Role Play (WS_NARIKIRI) and Skill Swap fail on a hidden target
         * rather than miss. */
        if((effect==E_ROLE_PLAY||effect==E_SKILL_SWAP)&&y->vanish&&!sure){if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;continue;}
        /* Mimic (0x80376D3F, fn_8021A054): no accuracy; a hidden target fails
         * it. From there on it leaves no last move, whatever comes of it.
         * The slot in use, Mimic's own, holds the move with 5 PP at most
         * until its user leaves the field; the record keeps Mimic and the PP
         * it has left. 0x766B. */
        if(effect==E_MIMIC){char ln[C3_GB_NAME];unsigned k=c.slot;const uint16_t lm=y->last_move;
            const int seen=!y->vanish||sure;
            if(seen)x->last_move=x->carried=x->picked=0xFFFFu;
            if(!seen||k>3||!can_mimic(p,x,y)){if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;continue;}
            plays(b,told,a,d,id);
            x->own_pp[k]=x->pp[k];
            x->mimicked|=(uint8_t)(1u<<k);x->moves[k]=lm;
            {unsigned most=move_row(p,lm)[1];x->pp[k]=x->pp_max[k]=(uint8_t)(most<5u?most:5u);}
            c3_battle_pack_move_name(p,lm,ln);
            uint32_t first=b->event_count;
            if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s learned\n%s!",who(b,a),ln))return 0;
            part(b,first,a,d,id);
            continue;}
        /* Sketch (0x80376F6D, fn_8021908C): no accuracy, and a hidden target
         * is no matter. The slot in use, Sketch's own, is the move from now
         * on, with its full PP. 0x75BA. */
        if(effect==E_SKETCH){char ln[C3_GB_NAME];unsigned k=c.slot;const uint16_t lm=y->picked;
            x->last_move=x->carried=x->picked=0xFFFFu;
            if(k>3||!can_sketch(p,x,lm)){if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;continue;}
            plays(b,told,a,d,id);
            take_move(p,x,k,lm);x->sketched|=(uint8_t)(1u<<k);
            c3_battle_pack_move_name(p,lm,ln);
            uint32_t first=b->event_count;
            if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s SKETCHED\n%s!",who(b,a),ln))return 0;
            part(b,first,a,d,id);
            continue;}
        /* A hidden target (Fly, Dig, Dive, Bounce) is missed before the
         * accuracy roll, never-miss moves included, unless the move reaches it. */
        if(y->vanish&&!(sure&&effect!=E_MEAN_LOOK)&&!reaches(y->vanish,id,effect)){missed_lock(x,y,effect,locked,c.slot);
            if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s's attack missed!",who(b,a)))return 0;
            if(effect==E_CRASH&&!crash(b,p,a,d,id,mv,power))return 0;
            continue;}
        /* One-hit KO moves (0x8037658B, fn_8021AC1C): the types, then Sturdy
         * (5, script 0x803797A0), then the roll, which stages, abilities and
         * weather leave alone: under the row's 30 + the levels' difference
         * from 1..100, and never against a higher level (0x75AD). A user
         * locked on to the target needs the level alone. */
        int band=0,how=0;
        if(effect==E_OHKO){unsigned en,ed;int able=x->level>=y->level,hit=able;
            if(levitates(y,mv[2])){if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s makes Ground moves miss with Levitate!",who(b,d)))return 0;continue;}
            if(wonder_guards(b,p,y,id,mv)){if(!wonder_line(b,a,d))return 0;continue;}
            if(!effectiveness(p,mv[2],y,&en,&ed)){if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"It doesn't affect %s...",who(b,d)))return 0;continue;}
            if(!band_roll(b,d,&band))return 0;
            if(y->ability==AB_STURDY){if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s was protected by Sturdy!",who(b,d)))return 0;continue;}
            if(!sure){if(!roll(b,100,&r))return 0;hit=able&&r+1u<mv[4]+(unsigned)x->level-y->level;}
            if(!hit){if(!(able?say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s's attack missed!",who(b,a)):
                               say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s is unaffected!",who(b,d))))return 0;
                continue;}}
        {int hit,immune=0;
            if(!hit_roll(b,a,d,mv,effect,&hit))return 0;
            if(!hit){
                missed_lock(x,y,effect,locked,c.slot);
                /* Leech Seed's miss goes on to its command, which says 0x759A. */
                if(!(effect==E_LEECH_SEED?say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s evaded the attack!",who(b,d)):
                                          miss_line(b,p,a,d,id,mv,&immune)))return 0;
                if(effect==E_CRASH&&!immune&&!crash(b,p,a,d,id,mv,power))return 0;
                continue;
            }
        }
        /* Spit Up (0x80377B97) asks for a stock only now, and has used it up
         * whatever its type does. */
        unsigned stock=0;
        if(effect==E_SPIT_UP){stock=x->stockpile;x->stockpile=0;
            if(!stock){if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed to SPIT UP a thing!"))return 0;continue;}}
        /* Rage's state is set once the hit check passes, a Ghost's too. */
        if(effect==E_RAGE)x->rage=1;
        {int ab=absorbs(b,p,d,id,mv,power);if(ab<0)return 0;if(ab)continue;}
        /* Beat Up (script 0x80377943): after the one accuracy roll, a strike
         * by each of the user's own trainer's Pokemon in party order that is
         * up and has no status, the user too, until the target is down. Each
         * has a critical roll and a draw % 16, its line (0x75D4, the name
         * alone) before the bar, and the end of a move's exchange. No one to
         * strike: 0x7647. Helping Hand on the user counts for them all. */
        if(effect==E_BEAT_UP){unsigned strikes=0,side=a/2u;
            int bound=y->bond&&side!=d/2u,grudged=y->grudge&&side!=d/2u;
            for(unsigned i=0;i<b->party_count[side]&&i<C3_GB_PARTY&&y->hp;++i){
                const C3GeneralMon *m=&b->party[side][i];int critical,down;unsigned before=y->hp;
                if(!m->hp||m->status||(b->owner_split&&b->owner[side][i]!=a%2u))continue;
                uint32_t v=beat_up_damage(p,m,y,power);
                if(x->helping)v=v*15u/10u;
                if(!critical_roll(b,x,y,id,mv,&critical)||!roll(b,16,&r))return 0;
                if(critical)v*=2u;
                v=v*(100u-r)/100u;if(!v)v=1;
                if(!band_roll(b,d,&band))return 0;
                last_stand(y,&v,band,&how);
                ++strikes;plays(b,told,a,d,id);bide_store(y,v,a);
                uint32_t first=b->event_count;
                if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s's attack!",m->name)||!strike(b,d,v))return 0;
                faced_hit(b,a,d,before-y->hp);part(b,first,a,d,id);
                if((critical&&!tells(b,a,d,"A critical hit!"))||!stands(b,a,d,how))return 0;
                y->hit_special=(uint16_t)(before-y->hp);y->hit_special_by=(uint8_t)(a+1u);
                if(!(down=knock_out(b,p,a,d,chosen,c.slot,bound,grudged)))return 0;
                if(down==2){taken=1;break;}
                if(!rage_builds(b,a,d)||!after_hit(b,a,d,0,hue_of(b,id,mv,before>y->hp),mv,before-y->hp,before-y->hp))return 0;
                move_landed(b,p,a,d,chosen,id,mv[2]);}
            if(!strikes&&!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;
            continue;}
        if(!power){
            if(is_stat&&!self){int kept=!at_floor(b,d,effect_stage[s]),was=y->stages[effect_stage[s]];
                uint32_t first=b->event_count;
                if(!lower_stage(b,d,effect_stage[s],delta,1))return 0;
                if(y->stages[effect_stage[s]]!=was){plays(b,told,a,d,id);part(b,first,a,d,id);}
                if(kept)move_landed(b,p,a,d,chosen,id,move_type(b,id,mv));
                continue;}
            /* Safeguard on the target's side: the status moves' scripts jump
             * to 0x80378B44, fight_common 0x757D (#120). */
            if(b->safeguard[d/2]&&(effect==E_SLEEP||effect==E_POISON||effect==E_TOXIC||effect==E_PARALYZE||
                                   effect==E_WILL_O_WISP||effect==E_CONFUSE)){
                if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s is protected by SAFEGUARD!",who(b,d)))return 0;
                continue;
            }
            met=d;int kept=1,show=-1;   /* show: played, where that is not kept */
            /* Where the target's half plays: before the first thing told. The
             * one Whirlwind drives out is gone by then: with the move's name. */
            uint32_t first=effect==E_ROAR?told:b->event_count;
            switch(effect){
            case E_SLEEP:if(!inflict(b,d,C3_GB_SLEEP))return 0;break;
            case E_POISON:if(!inflict(b,d,C3_GB_POISON))return 0;break;
            case E_TOXIC:if(!inflict(b,d,C3_GB_TOXIC))return 0;break;
            case E_PARALYZE:if(!inflict(b,d,C3_GB_PARALYSIS))return 0;break;
            case E_WILL_O_WISP:if(!inflict(b,d,C3_GB_BURN))return 0;break;
            case E_CONFUSE:if(!roll(b,4,&r))return 0;y->confusion=(uint8_t)(2+r);
                if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s became confused!",who(b,d)))return 0;
                break;
            /* Clear Body tells of itself once a move (status 0x113). */
            case E_TICKLE:{int was=y->stages[0]+y->stages[1];kept=!at_floor(b,d,0)&&!at_floor(b,d,1);
                if(!lower_stage(b,d,0,-1,1)||!lower_stage(b,d,1,-1,y->ability!=AB_CLEAR_BODY&&y->ability!=AB_WHITE_SMOKE&&!b->mist[d/2]))return 0;
                show=y->stages[0]+y->stages[1]!=was;break;}
            /* #120. Mean Look, Block, Spider Web (fn_802249B8 case 32): joutai
             * 0x16 with the user stored; it fails on a Pokemon already held. */
            case E_MEAN_LOOK:
                if(y->trapped_by){kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;break;}
                y->trapped_by=(uint8_t)(a+1u);
                if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s can't escape now!",who(b,d)))return 0;
                break;
            /* The one dragged out is the target by then, and keeps the move. */
            case E_ROAR:{unsigned was=b->active[d/2][d%2];if(!force_out(b,p,a,d))return 0;kept=b->active[d/2][d%2]!=was;break;}
            /* Foresight, Odor Sleuth (WS_MIYABURU): joutai 0x19, no failure. */
            case E_FORESIGHT:
                y->identified=1;
                if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s identified %s!",who(b,a),who(b,d)))return 0;
                break;
            /* Psych Up (WS_JIKOANJI, fightOutPokemonCopyAllAbiCnt): all seven stages. */
            case E_PSYCH_UP:
                memcpy(x->stages,y->stages,sizeof x->stages);
                if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s copied %s's stat changes!",who(b,a),who(b,d)))return 0;
                break;
            /* Swagger (+2 Attack) and Flatter (+1 Sp. Atk): fn_8021B910 says
             * nothing at +6 and the script goes on to the confusion, which
             * Own Tempo (0x760B) or Safeguard (0x757D) stops and an existing
             * confusion makes silent (fn_802249B8 case 7). */
            case E_SWAGGER:case E_FLATTER:{unsigned k=effect==E_SWAGGER?0u:2u;
                kept=y->stages[k]<6;show=1;   /* before the stage and what stops the confusion */
                if(kept&&!change_stage(b,d,k,effect==E_SWAGGER?2:1))return 0;
                if(y->ability==AB_OWN_TEMPO){if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s prevents confusion!",who(b,d),ability_name(y->ability)))return 0;break;}
                if(b->safeguard[d/2]){kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s is protected by SAFEGUARD!",who(b,d)))return 0;break;}
                if(y->confusion)break;
                if(!roll(b,4,&r))return 0;
                y->confusion=(uint8_t)(2+r);
                if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s became confused!",who(b,d)))return 0;
                break;}
            /* Leech Seed (fight_range_8021CA00): seeded already 0x759A, a
             * Grass target 0x7543, else the planter's position, 0x7599. */
            case E_LEECH_SEED:
                if(y->seeded_by){kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s evaded the attack!",who(b,d)))return 0;break;}
                if(y->types[0]==12||y->types[1]==12){kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"It doesn't affect %s...",who(b,d)))return 0;break;}
                y->seeded_by=(uint8_t)(a+1u);
                if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s was seeded!",who(b,d)))return 0;
                break;
            /* Disable (fight_range_candidate_80219838): the target's last
             * move, still known and with PP, for 3..5 turns (0x75B5). */
            case E_DISABLE:{int k=slot_of(y,y->last_move);char mn[C3_GB_NAME];
                if(y->disable_turns||k<0||!y->pp[k]){kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;break;}
                if(!roll(b,3,&r))return 0;
                y->disabled_move=y->last_move;y->disable_turns=(uint8_t)(3u+r);
                c3_battle_pack_move_name(p,y->disabled_move,mn);
                if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s was disabled!",who(b,d),mn))return 0;
                break;}
            /* Encore (fight_range_candidate_802192B4): not Struggle, Encore,
             * Mirror Move or nothing; known with PP; 3..6 turns (0x75B7). */
            case E_ENCORE:{uint16_t lm=y->last_move;int k=slot_of(y,lm);
                if(y->encore_turns||lm==STRUGGLE||lm==MOVE_ENCORE||lm==MOVE_MIRROR_MOVE||k<0||!y->pp[k]){
                    kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;
                    break;}
                if(!roll(b,4,&r))return 0;
                y->encore_move=lm;y->encore_slot=(uint8_t)k;y->encore_turns=(uint8_t)(3u+r);
                if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s got an ENCORE!",who(b,d)))return 0;
                break;}
            /* Attract (fight_range_exact_8021A6CC): Oblivious (0x7609), then
             * the same gender, in love already or no gender fails (0x7570). */
            case E_ATTRACT:
                if(y->ability==AB_OBLIVIOUS){if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s prevents romance!",who(b,d),ability_name(y->ability)))return 0;show=0;break;}
                if(x->gender==y->gender||y->love||x->gender==2||y->gender==2){kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;break;}
                y->love=(uint8_t)(a+1u);
                if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s fell in love!",who(b,d)))return 0;
                break;
            /* Torment and Taunt (fight_range_80211A00_exact_80214450): once
             * (0x75D9); Taunt for 2 turns (0x75DB). */
            case E_TORMENT:
                if(y->tormented){kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;break;}
                y->tormented=1;
                if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s was subjected to TORMENT!",who(b,d)))return 0;
                break;
            case E_TAUNT:
                if(y->taunt){kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;break;}
                y->taunt=2;
                if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s fell for the TAUNT!",who(b,d)))return 0;
                break;
            /* Spite (fn_80218824): 2..5 PP off the slot of the move the
             * target last chose (Assist, not what it called), no more than
             * it has; under 2 PP, or no such move, fails without the draw. An
             * emptied slot ends the move it was locked in. 0x75BD. */
            case E_SPITE:{uint16_t lm=y->last_move;int k=lm==SHADOW_RUSH||lm==C3_SHADOW_HIDDEN_MOVE?-1:slot_of(y,lm);char mn[C3_GB_NAME];
                if(k<0||y->pp[k]<2u){kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;break;}
                if(!roll(b,4,&r))return 0;
                unsigned off=2u+r;if(off>y->pp[k])off=y->pp[k];
                y->pp[k]=(uint8_t)(y->pp[k]-off);
                if(!y->pp[k]){cancel_multi(y);y->charge=0;y->vanish=0;}
                c3_battle_pack_move_name(p,lm,mn);
                if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"Reduced %s's\n%s by %u!",who(b,d),mn,off))return 0;
                break;}
            /* Role Play: the target's present ability, Wonder Guard and none
             * apart, until the user leaves the field; it does not make its
             * entrance. 0x75E1. */
            case E_ROLE_PLAY:
                if(!y->ability||y->ability==AB_WONDER_GUARD){kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;break;}
                if(!x->own_ability)x->own_ability=(uint8_t)(x->ability+1u);
                x->ability=y->ability;
                if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s copied\n%s's %s!",who(b,a),who(b,d),ability_name(x->ability))||!ability_cures(b,a))return 0;
                break;
            /* Skill Swap (fn_80215614, 0x75E9): any two abilities but Wonder
             * Guard, one of them may be none, until each leaves the field.
             * No entrance; at the move's end all out are cured by what they
             * have now. */
            case E_SKILL_SWAP:{uint8_t mine=x->ability;
                if((!x->ability&&!y->ability)||x->ability==AB_WONDER_GUARD||y->ability==AB_WONDER_GUARD){
                    kept=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"But it failed!"))return 0;
                    break;}
                if(!x->own_ability)x->own_ability=(uint8_t)(x->ability+1u);
                if(!y->own_ability)y->own_ability=(uint8_t)(y->ability+1u);
                x->ability=y->ability;y->ability=mine;
                if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s swapped abilities\nwith its target!",who(b,a)))return 0;
                for(unsigned q=0;q<4;++q)if(!ability_cures(b,q))return 0;
                break;}
            /* Yawn: the checks ran before (status_move_checks); 0x75E7. */
            /* Lock-On, Mind Reader (fn_802192B4, 0x75B9): never "already";
             * used again it starts over, and another user's replaces it. */
            case E_LOCK_ON:
                y->locked_by=(uint8_t)(a+1u);y->locked_turns=2;
                if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s took aim at\n%s!",who(b,a),who(b,d)))return 0;
                break;
            case E_YAWN:
                y->yawn=2;
                if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s made %s drowsy!",who(b,a),who(b,d)))return 0;
                break;
            default:if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"But nothing happened!"))return 0;
            }
            if(show<0?kept:show){plays(b,told,a,d,id);part(b,first,a,d,id);}
            if(kept)move_landed(b,p,a,d,chosen,id,move_type(b,id,mv));
            continue;
        }
        /* Brick Break (fn_80214450): after the accuracy check and before the
         * damage, the attacker's foes lose Reflect and Light Screen (0x75FA),
         * against a Ghost too. */
        int parted=0;   /* the target's half has played */
        if(effect==E_BRICK_BREAK){unsigned fs=1u-a/2u;
            if(b->screens[fs][0]||b->screens[fs][1]){b->screens[fs][0]=b->screens[fs][1]=0;
                plays(b,told,a,d,id);
                uint32_t first=b->event_count;
                if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"The wall shattered!"))return 0;
                part(b,first,a,d,id);parted=1;}}
        /* Levitate (fn_802274F0: after accuracy, before the type table; not for Struggle or
         * Shadow Rush): a damaging Ground move misses, Fissure included. */
        if(id!=STRUGGLE&&id!=SHADOW_RUSH&&levitates(y,mv[2])){
            if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s makes Ground moves miss with Levitate!",who(b,d)))return 0;
            continue;
        }
        /* Rollout's lock and Fury Cutter's count end on any miss (fn_80217E20,
         * fn_80217C04), a rampage only against a type it cannot touch (0x108). */
        const int barred=wonder_guards(b,p,y,id,mv);
        if(barred&&effect!=E_PRESENT){unsigned en,ed;
            if(effect==E_ROLLOUT)cancel_multi(x);
            else if(effect==E_FURY_CUTTER)x->fury=0;
            else if(!effectiveness(p,move_type(b,id,mv),y,&en,&ed)){if(x->uproar)x->uproar_stop=1;else if(x->rampage)cancel_multi(x);}
            if(!wonder_line(b,a,d))return 0;
            continue;
        }
        /* Fixed and special damage. */
        uint32_t v=0;int critical=0;unsigned num=1,den=1;
        if(effect==E_OHKO)v=y->hp;
        else if(effect==E_SUPER_FANG)v=y->hp/2u?y->hp/2u:1u;
        else if(effect==E_DRAGON_RAGE)v=40;
        else if(effect==E_SONICBOOM)v=20;
        else if(effect==E_LEVEL_DAMAGE)v=x->level;
        /* Set damage, no critical hit, random factor, STAB or type scaling:
         * Counter / Mirror Coat twice the HP lost; Endeavor the difference;
         * Psywave level x (draw % 11 x 10 + 50) / 100 (fn_80219CF4). */
        else if(effect==E_BIDE)v=energy;
        else if(effect==E_COUNTER)v=2u*x->hit_physical;
        else if(effect==E_MIRROR_COAT)v=2u*x->hit_special;
        else if(effect==E_ENDEAVOR)v=y->hp-x->hp;
        else if(effect==E_PSYWAVE){if(!roll(b,11,&r))return 0;v=x->level*(r*10u+50u)/100u;}
        else{
            unsigned pw=power;
            /* Present (fn_8021799C): one draw & 255 after the accuracy roll:
             * power 40, 80 or 120, or the target heals max HP/4 (0x7576),
             * Ghosts too, or at full HP 0x7577. */
            if(effect==E_PRESENT){if(!roll(b,256,&r))return 0;
                if(r>=204){
                    if(y->hp>=y->max_hp){if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's HP is full!",who(b,d)))return 0;continue;}
                    /* Wonder Guard's miss stands: the line alone. */
                    if(!barred){plays(b,told,a,d,id);
                        uint32_t first=b->event_count;
                        heal(b,d,y->max_hp/4u?y->max_hp/4u:1u);
                        part(b,first,a,d,id);}
                    if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s regained health!",who(b,d)))return 0;
                    continue;}
                if(barred){if(!wonder_line(b,a,d))return 0;continue;}
                pw=r<102?40u:r<178?80u:120u;}
            if(effect==E_FLAIL)pw=flail_power(x);
            if(effect==E_LOW_KICK)pw=low_kick_power(p,y);
            if(effect==E_RETURN)pw=x->friendship*10u/25u;
            if(effect==E_FRUSTRATION)pw=(255u-(x->friendship>255?255:x->friendship))*10u/25u;
            if(effect==E_FACADE&&x->status&&x->status!=C3_GB_SLEEP&&x->status!=C3_GB_FREEZE)pw*=2u;
            /* Rollout / Ice Ball (fn_80217E20): each hit in a row stacks (at
             * most 5) and the first locks the move at this target; power is
             * base << (hits - 1), x2 after Defense Curl (joutai 0x1A); the
             * fifth hit ends it. Fury Cutter (fn_80217C04): base << (hits -
             * 1), stacking to 5 and staying there. */
            if(effect==E_ROLLOUT&&c.slot<4){unsigned k;
                if(x->rollout<5)++x->rollout;
                if(!x->rampage){x->rampage=(uint8_t)(c.slot+1u);x->called_move=called;x->lock_target=(uint8_t)d;}
                k=x->rollout;if(k>=5){x->rollout=0;x->rampage=0;x->lock_target=0;}
                pw<<=k-1u;if(x->curled)pw*=2u;}
            if(effect==E_FURY_CUTTER){if(x->fury<5)++x->fury;pw<<=x->fury-1u;}
            if(!pw)pw=1;
            if(!damage(b,p,a,d,id,mv,pw,stock,&v,&critical,&num,&den))return 0;
            if(!num){
                /* "Doesn't affect" (0x108) counts as not acting: the rampage ends. */
                if(x->uproar)x->uproar_stop=1;   /* it calms down at the turn's end */
                else if(x->rampage)cancel_multi(x);else if(effect==E_FURY_CUTTER)x->fury=0;
                if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"It doesn't affect %s...",who(b,d)))return 0;
                continue;}
        }
        if((effect==E_SUPER_FANG||effect==E_DRAGON_RAGE||effect==E_SONICBOOM||effect==E_LEVEL_DAMAGE||effect==E_OHKO||
            effect==E_COUNTER||effect==E_MIRROR_COAT||effect==E_ENDEAVOR||effect==E_PSYWAVE||effect==E_BIDE)){
            unsigned en,ed;if(!effectiveness(p,mv[2],y,&en,&ed)){if(!say(b,C3_GB_EVENT_MESSAGE,a,d,0,"It doesn't affect %s...",who(b,d)))return 0;continue;}}
        plays(b,told,a,d,id);
        unsigned hits=1;
        if(effect==E_MULTI_HIT){if(!roll(b,8,&r))return 0;hits=r<3?2:r<6?3:r<7?4:5;}
        if(effect==E_DOUBLE_HIT||effect==E_TWINEEDLE)hits=2;
        /* Triple Kick (0x80377092): power 10, 20, 30, each kick with its own
         * accuracy roll; the first that misses, or that Endure stops, ends
         * the series. */
        int triple=effect==E_TRIPLE_KICK;
        if(triple)hits=3;
        unsigned landed=0,took=0;
        /* The bond mark (hitmarker 0x40): a foe's move; Explosion's user is
         * already down in the original. */
        int bound=y->bond&&a/2!=d/2&&effect!=E_EXPLOSION;
        int grudged=y->grudge&&a/2!=d/2&&effect!=E_EXPLOSION&&id!=STRUGGLE&&id!=SHADOW_RUSH;
        for(unsigned h=0;h<hits&&y->hp&&(x->hp||taken)&&(x->status!=C3_GB_SLEEP||dozing);++h){
            if(triple&&h){int hit;if(!hit_roll(b,a,d,mv,effect,&hit))return 0;if(!hit)break;}
            uint32_t hv=v;if(h&&!(effect==E_OHKO)){int cr;unsigned nn,dd;if(!damage(b,p,a,d,id,mv,triple?power*(h+1u):power,0,&hv,&cr,&nn,&dd))return 0;critical=cr;num=nn;den=dd;}   /* the last strike's line */
            if(effect!=E_OHKO&&!band_roll(b,d,&band))return 0;
            last_stand(y,&hv,band,&how);
            if(effect==E_FALSE_SWIPE&&hv>=y->hp)hv=y->hp-1u;
            unsigned before=y->hp;
            bide_store(y,hv,a);
            /* A hit held off at 1 HP takes nothing: the bar stays. The critical line follows the bar (0x80375F9C:
             * 0B 12, then 0D). */
            uint32_t first=b->event_count;
            if(!strike(b,d,hv))return 0;
            faced_hit(b,a,d,before-y->hp);
            if(!parted)part(b,first,a,d,id);
            parted=0;
            if(critical&&!tells(b,a,d,"A critical hit!"))return 0;
            dealt_total+=before-y->hp;++landed;
            /* datahpupdate: the HP lost and the hitter, physical (types 0-8)
             * or special (10-17) by the type table; the last hit counts. */
            {unsigned ty=move_type(b,id,mv);
             if(ty<9){y->hit_physical=(uint16_t)(before-y->hp);y->hit_physical_by=(uint8_t)(a+1u);}
             else if(ty>=10&&ty<18){y->hit_special=(uint16_t)(before-y->hp);y->hit_special_by=(uint8_t)(a+1u);}}
            if(hits>1&&before>y->hp&&!rage_builds(b,a,d))return 0;
            if(hits==1)struck=before>y->hp;
            took+=before-y->hp;
            if(hits>1&&!after_hit(b,a,d,mv[6]&&before>y->hp,hue_of(b,id,mv,before>y->hp),mv,before-y->hp,took))return 0; /* each strike touches */
            /* Endure's mark ends the series (0x803764DB), the band's does not. */
            if(how==1)break;
        }
        /* A series has rung the bell at each strike; the King's Rock is asked
         * once more after it (0x80376588: moveend from case 4). */
        if(landed){met=d;contact=struck&&mv[6]&&a!=d;hue=hue_of(b,id,mv,struck);dealt=took;lost=hits>1?0u:took;}
        /* The result message (op 0F) comes before the count (0x8037652D). */
        if(landed&&!stands(b,a,d,how))return 0;
        if(effect==E_OHKO&&!y->hp&&!tells(b,a,d,"It's a one-hit KO!"))return 0;
        if(num>den&&!tells(b,a,d,"It's super effective!"))return 0;
        if(num<den&&!tells(b,a,d,"It's not very effective..."))return 0;
        if(hits>1&&!triple&&!tells_hits(b,a,d,landed))return 0;
        /* Triple Kick counts its kicks after that line, then draws for a
         * side effect it does not have. */
        if(triple&&(!tells_hits(b,a,d,landed)||!roll(b,100,&r)))return 0;
        /* fn_8021C0F4: half the HP taken, at least 1, a full user's too: its
         * bar, then the line. Absorb's script (0x803760BE) turns it round for
         * Liquid Ooze; Dream Eater's (0x80376243) does not ask. */
        if((effect==E_ABSORB||effect==E_DREAM_EATER)&&x->hp&&landed){unsigned share=dealt_total/2u?dealt_total/2u:1u;
            int ooze=effect==E_ABSORB&&y->ability==AB_LIQUID_OOZE;
            if(!(ooze?hurt_as(b,a,share,0):set_hp(b,a,x->hp+share)))return 0;
            if(!(ooze?say(b,C3_GB_EVENT_MESSAGE,a,d,0,"It sucked up the LIQUID OOZE!"):
                 say(b,C3_GB_EVENT_MESSAGE,a,d,0,effect==E_ABSORB?"%s had its energy\ndrained!":"%s's dream was eaten!",who(b,d))))return 0;
            if(!x->hp&&!faint_message(b,a))return 0;}
        /* SmellingSalt's side effect (0xA4) is certain: no draw, and neither
         * Shield Dust nor Safeguard stops it. */
        if(effect==E_SMELLING_SALT&&landed&&y->hp&&y->status==C3_GB_PARALYSIS){y->status=0;
            if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s was healed of\nparalysis!",who(b,d)))return 0;}
        /* The row's chance is 100: one draw, always met. */
        if(effect==E_THIEF){if(!roll(b,100,&r)||!steal_item(b,p,a,d,x,y,id))return 0;}
        if(effect==E_KNOCK_OFF){if(!roll(b,100,&r)||!knock_off_item(b,p,a,d,y,id))return 0;}
        if(effect==E_SPIT_UP&&!roll(b,100,&r))return 0;   /* its side-effect step has no effect */
        /* Recoil (fn_802249B8 effects 14 and 38, script 0x8037952F), before
         * the target's faint is told: Shadow Rush takes its user's max
         * HP/16, give or take 1 (a draw % 3 - 1), not a share of the damage;
         * the others a quarter, or a third (effect 0xC6) of it. Rock Head
         * (0x45) stops all but Struggle's and Shadow Rush's. */
        if((effect==E_RECOIL||effect==E_DOUBLE_EDGE)&&x->hp&&dealt_total&&(x->ability!=AB_ROCK_HEAD||id==STRUGGLE||id==SHADOW_RUSH)){
            unsigned rv=dealt_total/(effect==E_RECOIL?4u:3u);
            if(id==SHADOW_RUSH){if(!roll(b,3,&r))return 0;rv=x->max_hp/16u+r;rv=rv?rv-1u:0;}
            if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s is hit with recoil!",who(b,a))||!hurt(b,a,rv?rv:1))return 0;}
        if(landed){int down=knock_out(b,p,a,d,chosen,c.slot,bound,grudged);if(!down)return 0;
            if(down==2){taken=1;met=NO_MON;contact=0;struck=0;hue=0;continue;}}
        if(landed)move_landed(b,p,a,d,chosen,id,move_type(b,id,mv));
        /* Secondary effects on a surviving target. */
        unsigned chance=mv[5]?mv[5]:100u;
        /* fn_80224820: Serene Grace (0x20) doubles the chance, which is met
         * at a draw % 100 up to and including it; at 100 or more the effect
         * is certain, and tells what stops it. */
        if(x->ability==AB_SERENE_GRACE)chance*=2u;
        int certain=chance>=100u;
        int secondary=0;
        switch(effect){case E_POISON_HIT:case E_BURN_HIT:case E_FREEZE_HIT:case E_PARALYZE_HIT:case E_FLINCH_HIT:
            case E_CONFUSE_HIT:case E_TWINEEDLE:case E_BLAZE_KICK:case E_POISON_FANG:case E_POISON_TAIL:case E_ALL_STATS_UP_HIT:
            case E_SKY_ATTACK:case E_THUNDER:secondary=1;break;   /* Sky Attack: a 30% flinch; Thunder: 30% paralysis */
            case E_SLEEP:secondary=power!=0;break;   /* Secret Power on long grass */
            case E_STOMP:case E_TWISTER:case E_TRI_ATTACK:case E_BIND:case E_FAKE_OUT:case E_THRASH:case E_UPROAR:
            case E_FLAME_WHEEL:case E_SNORE:secondary=1;break;
            case E_SEMI_INVULNERABLE:secondary=id==MOVE_BOUNCE;break;   /* Bounce: a 30% paralysis */
            default:secondary=is_stat&&hit_stat;}
        if(secondary&&(y->hp||(is_stat&&self)||effect==E_THRASH||effect==E_UPROAR)){
            /* Fake Out's flinch is certain (0x88): no draw. */
            if(effect==E_FAKE_OUT)r=0;
            else if(!roll(b,100,&r))return 0;
            /* Shield Dust (0x13) stops a side effect on its holder: the
             * SetMoveEffect kinds below 0x0A, so not a bind (0x0D). */
            int own=(is_stat&&self)||effect==E_ALL_STATS_UP_HIT||effect==E_BIND||effect==E_THRASH||effect==E_UPROAR;
            if(r<=chance&&(own||y->ability!=AB_SHIELD_DUST)){
                if(is_stat&&hit_stat){
                    if(self&&delta>0&&x->stages[effect_stage[s]]>=6)continue; /* silent at the limit */
                    if(!(self?change_stage(b,a,effect_stage[s],delta):lower_stage(b,d,effect_stage[s],delta,0)))return 0;}
                /* Safeguard (side 0x4B) stops a side effect 1..7 (sleep, poison, burn,
                 * freeze, paralysis, bad poison, confusion) without a message (#120). */
                else if(b->safeguard[d/2]&&(effect==E_POISON_HIT||effect==E_TWINEEDLE||effect==E_POISON_TAIL||effect==E_POISON_FANG||
                        effect==E_BURN_HIT||effect==E_FLAME_WHEEL||effect==E_BLAZE_KICK||effect==E_FREEZE_HIT||effect==E_PARALYZE_HIT||
                        effect==E_SEMI_INVULNERABLE||effect==E_THUNDER||effect==E_CONFUSE_HIT||effect==E_SLEEP)){}
                else switch(effect){
                case E_POISON_HIT:case E_TWINEEDLE:case E_POISON_TAIL:if(!inflict_by(b,d,C3_GB_POISON,NO_MON,certain))return 0;break;
                case E_POISON_FANG:if(!inflict_by(b,d,C3_GB_TOXIC,NO_MON,certain))return 0;break;
                case E_SLEEP:if(!inflict_by(b,d,C3_GB_SLEEP,NO_MON,certain))return 0;break;
                case E_BURN_HIT:case E_FLAME_WHEEL:case E_BLAZE_KICK:if(!inflict_by(b,d,C3_GB_BURN,NO_MON,certain))return 0;break;
                case E_FREEZE_HIT:if(!inflict(b,d,C3_GB_FREEZE))return 0;break;
                case E_PARALYZE_HIT:case E_SEMI_INVULNERABLE:case E_THUNDER:if(!inflict_by(b,d,C3_GB_PARALYSIS,NO_MON,certain))return 0;break;
                case E_FLINCH_HIT:case E_SNORE:case E_SKY_ATTACK:case E_STOMP:case E_TWISTER:if(!acted[d]&&y->ability!=AB_INNER_FOCUS)y->flinch=1;break;
                /* A certain flinch: Inner Focus says so (0x7622). */
                case E_FAKE_OUT:
                    if(y->ability==AB_INNER_FOCUS){if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s's %s prevents flinching!",who(b,d),ability_name(y->ability)))return 0;}
                    else if(!acted[d])y->flinch=1;
                    break;
                /* Tri Attack (fn_802249B8 case 9): a target with no status
                 * draws % 3 for burn, freeze or paralysis; then Safeguard and
                 * the guards stop it silently. */
                case E_TRI_ATTACK:if(!y->status){static const uint8_t tri[3]={C3_GB_BURN,C3_GB_FREEZE,C3_GB_PARALYSIS};
                    if(!roll(b,3,&r))return 0;
                    if(!b->safeguard[d/2]&&!inflict(b,d,tri[r]))return 0;}
                    break;
                /* Binding (case 13): a target not bound already, by anyone,
                 * for 2..5 turns (one draw % 4), with the move's own text. */
                /* WS_ABARERU / case 53: the first hit locks its user for 2..3
                 * uses (one draw % 2); the script reruns seteffectwithchance,
                 * one more draw % 100 with nothing set. */
                case E_THRASH:if(!x->rampage&&c.slot<4){
                    if(!roll(b,2,&r))return 0;
                    x->rampage=(uint8_t)(c.slot+1u);x->called_move=called;x->rampage_turns=(uint8_t)(2u+r);x->rampage_count=0;
                    if(!roll(b,100,&r))return 0;}
                    break;
                /* Case 10 (AFFECTS_USER): the first hit sets 0x0B for 2..5
                 * uses (one draw % 4) and locks the move (0x803794CC). */
                case E_UPROAR:if(!x->uproar&&c.slot<4){
                    if(!roll(b,4,&r))return 0;
                    x->uproar=(uint8_t)(2u+r);x->uproar_count=0;x->uproar_stop=0;x->rampage=(uint8_t)(c.slot+1u);x->called_move=called;
                    if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s caused an UPROAR!",who(b,a)))return 0;}
                    break;
                case E_BIND:if(!y->bound_by){int ok;
                    if(!roll(b,4,&r))return 0;
                    y->bound_by=(uint8_t)(a+1u);y->bound_move=id;y->bound_turns=(uint8_t)(2u+r);y->bound_count=0;
                    if(id==20)ok=say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s was squeezed by %s's BIND!",who(b,d),who(b,a));
                    else if(id==35)ok=say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s was WRAPPED by %s!",who(b,d),who(b,a));
                    else if(id==83||id==MOVE_WHIRLPOOL)ok=say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s was trapped in the vortex!",who(b,d));
                    else if(id==128)ok=say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s CLAMPED %s!",who(b,a),who(b,d));
                    else ok=say(b,C3_GB_EVENT_MESSAGE,a,d,0,"%s was trapped by SAND TOMB!",who(b,d));
                    if(!ok)return 0;}
                    break;
                case E_CONFUSE_HIT:if(!y->confusion&&y->ability!=AB_OWN_TEMPO){if(!roll(b,4,&r))return 0;y->confusion=(uint8_t)(2+r);
                    if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s became confused!",who(b,d)))return 0;}break;
                case E_ALL_STATS_UP_HIT:for(unsigned k=0;k<5;++k)if(x->stages[k]<6&&!change_stage(b,a,k,1))return 0;break;
                }
            }
        }
    }
    if(taken){x->status=0;leave_field(b,a);}
    /* User-side consequences after all targets. */
    /* Rapid Spin (fn_80217220) on a hit its target survives frees its user:
     * a bind while its binder's position is filled (0x75CD), then Leech Seed
     * (0x75CE), then all the Spikes on its side (0x75CF). */
    if(effect==E_RAPID_SPIN&&x->hp&&dealt_total&&met!=NO_MON&&alive(b,met)){
        if(x->bound_by&&at(b,x->bound_by-1u)){unsigned q=x->bound_by-1u;char mn[C3_GB_NAME];c3_battle_pack_move_name(p,x->bound_move,mn);
            x->bound_by=0;x->bound_move=0;x->bound_turns=0;x->bound_count=0;
            if(!say(b,C3_GB_EVENT_MESSAGE,a,q,0,"%s got free of %s's %s!",who(b,a),who(b,q),mn))return 0;}
        if(x->seeded_by){x->seeded_by=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s shed LEECH SEED!",who(b,a)))return 0;}
        if(b->spikes[a/2]){b->spikes[a/2]=0;if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s blew away SPIKES!",who(b,a)))return 0;}}
    if(effect==E_EXPLOSION&&x->hp){x->hp=1;if(!hurt(b,a,1))return 0;}
    if(effect==E_RECHARGE&&x->hp&&dealt_total)x->recharge=1;
    if(effect==E_OVERHEAT&&x->hp&&dealt_total&&!change_stage(b,a,2,-2))return 0;
    if(effect==E_SUPERPOWER&&x->hp&&dealt_total&&(!change_stage(b,a,0,-1)||!change_stage(b,a,1,-1)))return 0;
    return met==NO_MON||((!struck||(rage_builds(b,a,met)&&fire_thaws(b,p,a,met,id)))&&after_hit(b,a,met,contact,hue,mv,lost,dealt));
}

/* fn_802128D0 with the end of fn_80211B94 (fight_seq.c:513): whoever has just
 * acted, or been kept from it, forgets what landed on it before. */
static int use_move(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,C3GeneralCommand c,const uint8_t acted[4])
{
    Landing l={NULL,a,NO_MON,0,0,0,0};
    if(!run_move(b,p,a,c,acted,&l))return 0;
    landing_end(b,&l);
    C3GeneralMon *m=at(b,l.a);if(m)m->landed_move=0;
    return 1;
}

/* ---- turns --------------------------------------------------------------- */

/* fn_801FFEC8's check of one slot (#120): 1 Disable, 2 Torment (the last
 * move again, not Struggle), 3 Taunt (a move with no power), 4 Imprison,
 * 5 a Choice Band that holds to another move, 6 no PP; a
 * later check's code wins. "????" (0x165) and 0x163 are never chosen
 * (fightPokemonCountOutOkWaza): 7. */
static unsigned move_block(const C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,const C3GeneralMon *m,unsigned i)
{
    uint16_t id=m->moves[i];const uint8_t *mv=id?move_row(p,id):NULL;unsigned code=0;
    if(!mv||id==C3_SHADOW_HIDDEN_MOVE||id==0x163)return 7;
    if(m->disable_turns&&id==m->disabled_move)code=1;
    if(m->tormented&&id==m->last_move&&id!=STRUGGLE)code=2;
    if(m->taunt&&!be16(mv+22))code=3;
    if(sealed(b,pos,id))code=4;
    if(live_item(m)==ITEM_CHOICE_BAND&&m->choice_move&&m->choice_move!=id)code=5;
    if(!m->pp[i])code=6;
    return code;
}
uint8_t c3_general_battle_legal_moves(const C3GeneralBattle *b,const C3BattlePack *p,unsigned pos)
{
    const C3GeneralMon *m=b&&b->magic==MAGIC?cat(b,pos):NULL;uint8_t mask=0;
    if(!m||!m->hp)return 0;
    for(unsigned i=0;i<4;++i)if(!move_block(b,p,pos,m,i))mask|=(uint8_t)(1u<<i);
    /* Encore leaves its slot alone; when that slot can't be used, Struggle. */
    if(m->encore_turns)mask&=(uint8_t)(1u<<(m->encore_slot&3u));
    return mask;
}
int c3_general_battle_move_refusal(const C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,unsigned slot,char *text,size_t size)
{
    const C3GeneralMon *m=b&&p&&b->magic==MAGIC&&pos<4?cat(b,pos):NULL;char mn[C3_GB_NAME];
    if(text&&size)text[0]=0;
    if(!m||slot>=4)return 7;
    unsigned code=move_block(b,p,pos,m,slot);
    if(text&&size&&code==6)snprintf(text,size,"There's no PP left for this move!");
    if(!text||!size||code<1||code>5)return (int)code;
    c3_battle_pack_move_name(p,m->moves[slot],mn);
    if(code==1)snprintf(text,size,"%s's %s is disabled!",m->name,mn);
    else if(code==2)snprintf(text,size,"%s can't use the same move twice in a row due to the TORMENT!",m->name);
    else if(code==3)snprintf(text,size,"%s can't use %s after the TAUNT!",m->name,mn);
    else if(code==4)snprintf(text,size,"%s can't use the\nsealed %s!",m->name,mn);
    else{c3_battle_pack_move_name(p,m->choice_move,mn);
        snprintf(text,size,"%s allows the use of\nonly %s!",item_label(m),mn);}
    return (int)code;
}
unsigned c3_general_battle_encore_slot(const C3GeneralBattle *b,unsigned pos)
{
    const C3GeneralMon *m=b&&b->magic==MAGIC&&pos<4?cat(b,pos):NULL;
    return m&&m->hp&&m->encore_turns?m->encore_slot+1u:0u;
}
int c3_general_battle_choose_with(const C3GeneralBattle *cb,const C3BattlePack *p,unsigned pos,C3BattleRng *rng,C3GeneralCommand *c)
{
    C3GeneralBattle *b=(C3GeneralBattle *)cb;
    if(!b||!c||!rng||b->magic!=MAGIC||!alive(b,pos))return 0;
    uint8_t mask=c3_general_battle_legal_moves(b,p,pos);unsigned slots[4],n=0,foes[2],nf=0;uint16_t v;
    for(unsigned i=0;i<4;++i)if(mask>>i&1u)slots[n++]=i;
    c->kind=0;c->slot=4;
    if(n){if(!c3_battle_rng_next16(rng,&v))return 0;c->slot=(uint8_t)slots[v%n];}
    unsigned foe=1-pos/2;
    for(unsigned i=0;i<b->active_count;++i)if(alive(b,foe*2+i))foes[nf++]=foe*2+i;
    if(!nf)return 0;
    if(!c3_battle_rng_next16(rng,&v))return 0;
    c->target=(uint8_t)foes[v%nf];return 1;
}
/* ---- trainer AI ------------------------------------------------------------
 * fn_802342CC (fight_range_exact_80233DB0.c:395) for a trainer whose data
 * names an AI row (trainer row +6), on its side's active Pokemon:
 *  1. switch roll: AI +7 > draw % 100, then per Pokemon
 *     fightTrainerAiSelectFightActionIrekae: switch when
 *     fightTrainerAiGetFightPokemonIrekaeModosuValue > 0;
 *  2. item roll (AI +8) when the fight kind allows items: drawn, but the
 *     trainers' items are not modelled, so no item is used;
 *  3. combo roll (AI +6): drawn; fn_8024E534 is a stub returning 0;
 *  4. the Pokemon still without an action, sorted by speed
 *     (fightFloorSortFightOutPokemonPtrArySub without priority), each pick
 *     a target and a move (fn_8023A308): a random target (AI +0x11) or the
 *     scored one, a random move (AI +0x12) or fn_8023A740's scores.
 * fn_8023A740: each usable move's score is its value function's (AI +0x13;
 * ai_rate, ai_rate_status and ai_scores have them all but Trick's), then
 * the AI value codes (pack: s32 per code, added with the +-200 clamp of
 * fn_80239984): 0x3C the move can hit, 0x3E one with no value of its own can,
 * 0x3D it can't (AI +0x15; the per-move hit functions: ai_refuses, a few in
 * ai_scores), 0x3F
 * resisted / 0x40 no effect (fn_8023793C, damaging moves), 0x42 the AI's
 * preferred types (AI +0x20 pairs, value scaled by fn_802398E4), 0x44 the
 * highest estimated damage, 0x45 more than the target's HP, 0x46 at least
 * its HP, 0x47 that and the best accuracy, 0x4A a both-foes move against
 * two; then the jitter draw % (2*AI +0x19 + 1) - AI +0x19 (retail has
 * lbl_8047882E set), and fightTrainerAiGetValueAryMaxBanme's choice (ties
 * at random, one draw). The damage estimate (AI +0xE; the per-move
 * fightTrainerAiWazaDamage* functions are not ported) is the engine's
 * damage at the full roll without a critical hit. The target comes before
 * the move (fn_8023B498: ai_aid, ai_aim). Not ported: codes 8, 0x34-0x36,
 * 0x38 and 0x48, which are worth 0. */
static const uint8_t *ai_row(const C3GeneralBattle *b,const C3BattlePack *p,unsigned side)
{
    const uint8_t *t=NULL;
    if(!p->ai_count||b->link)return NULL;
    if(side==1)t=entry(p,b->encounter)+128;
    else if(b->info.cpu_side0){const uint8_t *s0=side0_row(p,b->encounter);t=s0?s0+4:NULL;}
    if(!t)return NULL;
    unsigned id=be16(t+6);
    return id<p->ai_count?p->bytes+p->ai_at+id*AI_ROW:NULL;
}
static int32_t ai_code(const C3BattlePack *p,unsigned code)
{return code<p->ai_value_count?(int32_t)be32(p->bytes+p->ai_value_at+code*4u):0;}
/* fn_80239984 / fightTrainerAiAddValue: add, clamped to +-200 on the side moved. */
static int32_t ai_add(int32_t v,int32_t d)
{if(d>0)return v+d>200?200:v+d;if(d<0)return v+d<-200?-200:v+d;return v;}
static int32_t ai_add_scaled(int32_t v,uint8_t x,int32_t code)
{int16_t f=(int16_t)(x*100/255-50);return ai_add(v,(int16_t)(f*code/50));}
static int ai_draw(C3GeneralBattle *b,unsigned n,unsigned *out){uint16_t v;if(!c3_battle_rng_next16(&b->rng,&v))return 0;*out=n?v%n:v;return 1;}
/* fn_802395C8 with the type check flag: Struggle, Shadow Rush, Future
 * Sight and Doom Desire count as typeless (9). */
static unsigned ai_move_type(const uint8_t *ai,uint16_t id,const uint8_t *mv)
{return ai[0xB]==1&&(id==0xa5||id==0x164||id==0xf8||id==0x161)?9u:mv[2];}
/* The estimate (fightSeqGetNromalWazaDamage): the engine's damage formula at
 * the full roll, no critical hit, and its type step, so nothing against
 * Levitate or Wonder Guard, known or not. The set amounts are given whatever
 * the target's type. */
static uint32_t ai_damage_at(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d,uint16_t id,int see,unsigned kick)
{
    C3GeneralMon *x=at(b,a),*y=at(b,d);uint8_t row[56];const uint8_t *mv=x?mon_row(p,x,id,row):NULL;
    if(!x||!y||!mv)return 0;
    /* fightTrainerAiWazaDamage091: below nothing when it would heal. */
    if(be16(mv+26)==E_FUTURE_SIGHT){uint32_t v=0;   /* Damage148: what it would store */
        return damage(b,p,a,d,id,mv,be16(mv+22),0,&v,NULL,NULL,NULL)?v:0;}
    if(be16(mv+26)==E_PAIN_SPLIT)return y->hp-((unsigned)x->hp+y->hp)/2u;
    unsigned power=(unsigned)(int16_t)be16(mv+22),effect=be16(mv+26),num=1,den=1,type=mv[2];
    const int typeless=id==STRUGGLE||id==SHADOW_RUSH;   /* fn_802274F0 passes both by */
    if(!power)return 0;
    if(kick)power=kick;
    /* fightTrainerAiWazaDamage089 / 144 / 026 / 081 give 0, 088 the level, 189 the HP
     * difference; 126 counts power 70, 122 power 40; 099, 196 and 190 their
     * own power. */
    if(effect==E_COUNTER||effect==E_MIRROR_COAT||effect==E_BIDE||effect==E_RAGE)return 0;   /* 026, 081 too */
    if(effect==E_PSYWAVE)return x->level;
    if(effect==E_ENDEAVOR)return y->hp>x->hp?(unsigned)(y->hp-x->hp):0u;
    if(effect==E_DRAGON_RAGE)return 40;
    if(effect==E_SONICBOOM)return 20;
    if(effect==E_LEVEL_DAMAGE)return x->level;
    if(effect==E_OHKO)return y->hp;   /* 038 */
    /* Super Fang (040) is worked out as the move of power 1 it is. */
    if(!typeless&&(levitates(y,type)||wonder_guards(b,p,y,id,mv)||!effectiveness(p,type,y,&num,&den)))return 0;
    if(effect==E_MAGNITUDE)power=70;
    if(effect==E_PRESENT)power=40;
    if(effect==E_FLAIL)power=flail_power(x);
    if(effect==E_LOW_KICK)power=low_kick_power(p,y);
    if(effect==E_ERUPTION){power=x->max_hp?power*x->hp/x->max_hp:1u;if(!power)power=1;}
    /* Damage158 gives 0; 150 doubles on a minimized target, 146 / 149 / 147
     * and Surf / Whirlpool on one hidden where they reach. */
    if(effect==E_FAKE_OUT)return 0;
    if(effect==E_STOMP&&y->minimized)power*=2u;
    if(effect==E_ROLLOUT&&x->curled)power*=2u;   /* Damage117: Defense Curl only, not the count */
    if(doubled_on(y->vanish,id,effect))power*=2u;
    uint32_t v=base_damage(b,a,d,id,mv,type,power,0);
    if(x->charged&&type==13)v*=2u;
    if(!typeless&&(type==x->types[0]||type==x->types[1]))v=v*3u/2u;
    /* fightTrainerAiWazaDamage161: Spit Up by the stock, one when unseen. */
    if(effect==E_SPIT_UP&&see&&x->stockpile)v*=x->stockpile;
    /* fightTrainerAiWazaDamage128: Pursuit always counts double. */
    /* fightTrainerAiWazaDamage171: SmellingSalt doubles on a paralysis it sees. */
    if(effect==E_SMELLING_SALT&&see&&y->status==C3_GB_PARALYSIS)return v*num/den*2u;
    return effect==E_PURSUIT?v*num/den*2u:v*num/den;
}
/* fightTrainerAiWazaDamage104 adds up Triple Kick's three kicks; 029 counts
 * a move of two to five hits as three, 044 and 077 those of two. */
static uint32_t ai_damage(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,unsigned d,uint16_t id,int see)
{
    const uint8_t *mv=move_row(p,id);unsigned eff=mv?be16(mv+26):0u;
    /* Damage154: every living Pokemon of the side, those with a status too. */
    if(eff==E_BEAT_UP){uint32_t v=0;const C3GeneralMon *y=at(b,d);
        for(unsigned i=0;y&&i<b->party_count[a/2u]&&i<C3_GB_PARTY;++i){const C3GeneralMon *m=&b->party[a/2u][i];
            if(m->hp)v+=beat_up_damage(p,m,y,be16(mv+22));}
        return v;}
    if(eff==E_TRIPLE_KICK)return ai_damage_at(b,p,a,d,id,see,10)+ai_damage_at(b,p,a,d,id,see,20)+ai_damage_at(b,p,a,d,id,see,30);
    return ai_damage_at(b,p,a,d,id,see,0)*(eff==E_MULTI_HIT?3u:eff==E_DOUBLE_HIT||eff==E_TWINEEDLE?2u:1u);
}
/* wazaIsWazaTypeId 1 (row bytes 52..54): what the AI counts as an attack.
 * The moves with power, but for the one-hit KO ones and Focus Punch (class
 * 8) and Counter, Bide and Mirror Coat (10); and Pain Split. */
static int ai_attack(const uint8_t *mv)
{
    unsigned eff=mv?be16(mv+26):0u;
    return mv&&(eff==E_PAIN_SPLIT||(be16(mv+22)&&eff!=E_OHKO&&eff!=E_FOCUS_PUNCH&&eff!=E_COUNTER&&eff!=E_MIRROR_COAT&&eff!=E_BIDE));
}
/* fn_802367CC: the usable moves (PP left) as slots; 0 when only Struggle. */
static unsigned ai_moves(C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,uint8_t slots[4])
{
    uint8_t mask=c3_general_battle_legal_moves(b,p,pos);unsigned n=0;
    for(unsigned i=0;i<4;++i)if(mask>>i&1u)slots[n++]=(uint8_t)i;
    return n;
}
static unsigned ai_foes(C3GeneralBattle *b,unsigned pos,unsigned foes[2])
{unsigned n=0,foe=1-pos/2;for(unsigned i=0;i<b->active_count;++i)if(alive(b,foe*2+i))foes[n++]=foe*2+i;return n;}
static unsigned ai_type_against(const C3BattlePack *p,const uint8_t *ai,unsigned type,const C3GeneralMon *d,int power);
static int ai_has_type(const uint8_t *ai,const C3GeneralMon *m,unsigned type);
/* fn_8023A740 without the final choice: scores[] per slot, each with its
 * jitter draw (2 x jit + 1 values) unless jit is negative. 0 when the RNG
 * fails. */
/* ValueJisin: Earthquake, Magnitude (1). ValueJibaku: Selfdestruct,
 * Explosion (2). They strike the partner too. */
static unsigned ai_quake(uint16_t id){return id==89||id==222?1u:id==120||id==153?2u:0u;}
/* Protect, Detect, Endure. */
static int ai_shields(uint16_t id){return id==182||id==197||id==203;}
/* The partner has already chosen to be switched out. */
#define MATE_LEAVES 0xFFFFu
/* What the AI knows is wrong with m (+5), a letter each: poison, toxic,
 * burn, paraLysis, freeZe, leech Seed, cUrse, Confusion, Attract, perish
 * sonG, Yawn. */
static int ai_ill(const uint8_t *ai,const C3GeneralMon *m,char what)
{
    if(ai[5]!=1)return 0;
    switch(what){
    case 'p':return m->status==C3_GB_POISON;
    case 't':return m->status==C3_GB_TOXIC;
    case 'b':return m->status==C3_GB_BURN;
    case 'l':return m->status==C3_GB_PARALYSIS;
    case 'z':return m->status==C3_GB_FREEZE;
    case 's':return m->seeded_by!=0;
    case 'u':return m->cursed!=0;
    case 'c':return m->confusion!=0;
    case 'a':return m->love!=0;
    case 'g':return m->perish!=0;
    default:return m->yawn!=0;}
}
static int32_t ai_put(const C3BattlePack *p,int32_t sc,unsigned code){return ai_add(sc,ai_code(p,code));}
/* code + i for each trouble i of `which` that m has. */
static int32_t ai_ills(const C3BattlePack *p,const uint8_t *ai,const C3GeneralMon *m,const char *which,unsigned code,int32_t sc)
{for(;*which;++which,++code)if(ai_ill(ai,m,*which))sc=ai_put(p,sc,code);return sc;}
/* A move's chance over the code's value. */
static int32_t ai_share(const C3BattlePack *p,int32_t sc,unsigned chance,unsigned code)
{int32_t by=ai_code(p,code);return by?ai_add(sc,(int32_t)chance/by):sc;}
/* fn_80236D60: the species' Speed, not the Pokemon's. */
static int ai_faster(const C3BattlePack *p,const C3GeneralMon *a,const C3GeneralMon *d)
{const uint8_t *as=species_row(p,a->species),*ds=species_row(p,d->species);return as&&ds&&be16(as+0x8E)>be16(ds+0x8E);}
/* Asleep for longer than this turn. */
static int ai_sleeps_on(const uint8_t *ai,const C3GeneralMon *m)
{return ai[5]==1&&m->status==C3_GB_SLEEP&&m->status_turns>(ai[0xC]==1&&m->ability==AB_EARLY_BIRD?2u:1u);}
/* fn_80235BE4 with what the trainer sees, then fn_801F8A18: the Pokemon at
 * pos could not be switched for another. */
static int ai_stuck(const C3GeneralBattle *b,const uint8_t *ai,unsigned pos)
{
    const C3GeneralMon *m=cat(b,pos);
    if(next_healthy(b,pos/2,pos%2)<0||(ai[5]==1&&held(m)))return 1;
    if(ai[0xC]!=1)return 0;
    for(unsigned q=0;q<4;++q){const C3GeneralMon *o=cat(b,q);
        if(!o||!o->hp||q==pos)continue;
        if(q/2!=pos/2&&(o->ability==AB_SHADOW_TAG||
           (o->ability==AB_ARENA_TRAP&&m->ability!=AB_LEVITATE&&!(ai[0xB]==1&&(m->types[0]==2||m->types[1]==2)))))return 1;
        if(o->ability==AB_MAGNET_PULL&&ai[0xB]==1&&(m->types[0]==8||m->types[1]==8))return 1;}
    return 0;
}
/* The fightTrainerAiWazaValue* functions of the attacks with a side effect
 * (Tuika*, Tuikou*): the effect's worth, Helping Hand from the partner, a
 * stage already at its lowest, an effect the target is safe from. `share`:
 * each but Helping Hand's is the move's chance over the code. stat -1: the
 * last one is for a target with a condition too; -2: not. */
static const struct AiSide{uint8_t effect,share;int8_t stat;uint16_t worth,boost,lowest,safe;uint8_t by[4];}ai_sides[]={
    {E_POISON_HIT,1,-1,0x113,0x114,0,0x115,{AB_IMMUNITY,AB_SHIELD_DUST}},
    {E_TWINEEDLE,1,-1,0x113,0x114,0,0x115,{AB_IMMUNITY,AB_SHIELD_DUST}},
    {E_BURN_HIT,1,-1,0xE7,0xE8,0,0xEA,{AB_WATER_VEIL}},
    {E_FREEZE_HIT,1,-1,0x100,0x101,0,0x103,{AB_MAGMA_ARMOR,AB_SHIELD_DUST}},
    {E_PARALYZE_HIT,1,-1,0x104,0x105,0,0x106,{AB_LIMBER,AB_SHIELD_DUST}},
    {E_THUNDER,1,-1,0x104,0x105,0,0x106,{AB_LIMBER,AB_SHIELD_DUST}},
    {E_SLEEP,1,-1,0x10D,0,0,0x10F,{AB_INSOMNIA,AB_SHIELD_DUST}},      /* Secret Power on grass */
    {E_POISON_FANG,0,-1,0x11A,0x11B,0,0x11C,{AB_IMMUNITY,AB_SHIELD_DUST}},
    {E_POISON_TAIL,0,-1,0x117,0x118,0,0x119,{AB_IMMUNITY,AB_SHIELD_DUST}},
    {E_BLAZE_KICK,0,-1,0xFC,0xFD,0,0xFF,{AB_WATER_VEIL,AB_SHIELD_DUST}},
    {E_CONFUSE_HIT,1,-2,0xE3,0xE4,0,0xE6,{AB_SHIELD_DUST,AB_OWN_TEMPO}},
    {68,0,0,0xBF,0xC0,0xC1,0xC2,{AB_CLEAR_BODY,AB_SHIELD_DUST,AB_WHITE_SMOKE,AB_HYPER_CUTTER}},
    {69,1,1,0xC3,0xC4,0xC5,0xC6,{AB_CLEAR_BODY,AB_SHIELD_DUST,AB_WHITE_SMOKE}},
    {70,1,4,0xC7,0xC8,0xCA,0xCB,{AB_CLEAR_BODY,AB_SHIELD_DUST,AB_WHITE_SMOKE}},
    {71,0,2,0xD3,0xD4,0xD5,0xD6,{AB_CLEAR_BODY,AB_SHIELD_DUST,AB_WHITE_SMOKE}},
    {72,1,3,0xD7,0xD8,0xD9,0xDA,{AB_CLEAR_BODY,AB_SHIELD_DUST,AB_WHITE_SMOKE}},
    {73,1,5,0xDB,0xDC,0xDD,0xDE,{AB_CLEAR_BODY,AB_SHIELD_DUST,AB_WHITE_SMOKE,AB_KEEN_EYE}}};
/* A stage as the AI counts it, 0..12; a raised evasion is nothing on one it
 * sees identified (fn_802357CC). */
static int ai_stage(const uint8_t *ai,const C3GeneralMon *m,unsigned k)
{const int v=6+m->stages[k];return k==6&&v>6&&ai[5]==1&&m->identified?6:v;}
/* Any of its seven stages in lo..hi. */
static int ai_staged(const uint8_t *ai,const C3GeneralMon *m,int lo,int hi)
{int any=0;for(unsigned k=0;k<7;++k){const int v=ai_stage(ai,m,k);any|=v>=lo&&v<=hi;}return any;}
/* fn_80235714: the stages add up to AI +0xF: raised enough. */
static int ai_risen(const uint8_t *ai,const C3GeneralMon *m)
{int sum=0;for(unsigned k=0;k<7;++k)sum+=6+m->stages[k];return sum>=ai[0xF];}
/* A foe out of pos is of one of these species (0: none). */
static int ai_faces(const C3GeneralBattle *b,unsigned pos,uint16_t s0,uint16_t s1,uint16_t s2,uint16_t s3)
{
    int any=0;
    for(unsigned i=0;i<b->active_count;++i){const C3GeneralMon *f=cat(b,(1u-pos/2u)*2u+i);
        any|=f&&f->hp&&(f->species==s0||f->species==s1||f->species==s2||f->species==s3);}
    return any;
}
/* The stat rises' value functions (Kougeki-, Bougyo-, Tokukou-,
 * KaihirituAppu, Kousokuidou, Dowasure, Kosumopawaa, BirudoAppu, Ryuunomai,
 * Meisou): four codes each, and the stage the last one counts. */
static const struct AiRise{uint8_t effect,stage;uint16_t code;}ai_rises[]={
    {10,0,0x1E4},{50,0,0x1E4},{11,1,0x1E8},{51,1,0x1E8},{52,4,0x1EC},{13,2,0x1F0},{53,2,0x1F0},{54,3,0x1F4},
    {16,6,0x1F8},{E_MINIMIZE,6,0x1F8},{E_COSMIC_POWER,3,0x1FC},{E_BULK_UP,0,0x200},{E_DRAGON_DANCE,4,0x204},{E_CALM_MIND,3,0x208}};
/* The four weathers' (Nihonbare, Amagoi, Sunaarasi, Arare): the first code,
 * the types and abilities of its own side that like it. */
static const struct AiSky{uint8_t effect,weather;uint16_t code;uint8_t types[3],by[2];}ai_skies[]={
    {E_SUNNY_DAY,W_SUN,0x152,{10,12,10},{AB_CHLOROPHYLL,AB_CHLOROPHYLL}},
    {E_RAIN_DANCE,W_RAIN,0x14E,{11,11,11},{AB_SWIFT_SWIM,AB_RAIN_DISH}},
    {E_SANDSTORM,W_SAND,0x15B,{5,4,8},{AB_SAND_VEIL,AB_SAND_VEIL}},
    {E_HAIL,W_HAIL,0x156,{15,15,15},{0,0}}};
#define SPECIES_SHEDINJA 303u
/* The status moves' value functions. */
static int32_t ai_rate_status(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,unsigned target,
                              uint16_t id,unsigned eff,int32_t sc)
{
    const C3GeneralMon *x=at(b,pos),*y=at(b,target),*o=b->active_count>1&&alive(b,pos^1u)?at(b,pos^1u):NULL;
    const uint8_t *ys=species_row(p,y->species);
    const unsigned ab=ai[0xC]==1?y->ability:0,own=pos/2u,item=live_item(x);
    /* By its species, not its own stats: Attack, Defense, Sp. Atk, Sp. Def. */
    const unsigned atk=ys?be16(ys+0x86):0u,def=ys?be16(ys+0x88):0u,spa=ys?be16(ys+0x8A):0u,spd=ys?be16(ys+0x8C):0u;
    const uint16_t did=y->carried;uint8_t row[56],usable[4];
    /* The last move the target carried out, not the two dummies. */
    const uint8_t *dv=did&&did!=0xFFFFu&&did!=C3_SHADOW_HIDDEN_MOVE&&did!=0x163?mon_row(p,y,did,row):NULL;
    for(unsigned i=0;i<sizeof ai_rises/sizeof *ai_rises;++i){const struct AiRise *r=&ai_rises[i];int follow=0;
        if(r->effect!=eff)continue;
        if(!ai_risen(ai,x))sc=ai_put(p,sc,r->code);
        for(unsigned j=0,n=o?ai_moves(b,p,pos^1u,usable):0u;j<n;++j)follow|=o->moves[usable[j]]==MOVE_FOLLOW_ME;
        if(follow)sc=ai_put(p,sc,r->code+1u);
        if(ai_risen(ai,x))sc=ai_put(p,sc,r->code+2u);
        {const int over=ai_stage(ai,x,r->stage)-6;return over>0?ai_add(sc,over*ai_code(p,r->code+3u)):sc;}}
    for(unsigned i=0;i<sizeof ai_skies/sizeof *ai_skies;++i){const struct AiSky *s=&ai_skies[i];
        const int harsh=s->weather>=W_SAND,up=weather_now(b,0)==s->weather;int likes=0,form=0;
        if(s->effect!=eff)continue;
        /* The whole side, by what each is of its own. */
        for(unsigned j=0;j<b->party_count[own];++j){const C3GeneralMon *m=&b->party[own][j];const uint8_t *ms=species_row(p,m->species);
            if(!m->hp)continue;
            form|=m->species==SPECIES_CASTFORM;
            for(unsigned k=0;k<3;++k)likes|=ai[0xB]==1&&ms&&(ms[0x30]==s->types[k]||ms[0x31]==s->types[k]);
            for(unsigned k=0;k<2;++k)likes|=ai[0xC]==1&&s->by[k]&&(m->own_ability?m->own_ability-1u:m->ability)==s->by[k];}
        if(!up)sc=ai_put(p,sc,s->code);
        if(likes)sc=ai_put(p,sc,s->code+1u);
        if(harsh&&ai_faces(b,pos,SPECIES_SHEDINJA,0,0,0))sc=ai_put(p,sc,s->code+2u);
        if(form)sc=ai_put(p,sc,s->code+(harsh?3u:2u));
        return up?ai_put(p,sc,s->code+(harsh?4u:3u)):sc;}
    switch(eff){
    case 18:case 58:   /* ValueKougekiDaun */
        if(atk>spa)sc=ai_put(p,sc,0x183);
        return y->stages[0]<=-2?ai_put(p,sc,0x184):sc;
    case 19:case 59:   /* ValueBougyoDaun */
        if(def>spd)sc=ai_put(p,sc,0x185);
        return y->stages[1]<=-2?ai_put(p,sc,0x186):sc;
    case 62:   /* ValueTokubouDaun */
        if(def<spd)sc=ai_put(p,sc,0x187);
        return y->stages[3]<=-2?ai_put(p,sc,0x188):sc;
    case 20:case 60:{int fast=0;   /* ValueSubayasaDaun: it outruns one of the user's side */
        for(unsigned j=0;j<b->active_count;++j){const C3GeneralMon *m=at(b,own*2u+j);fast|=m&&m->hp&&ai_faster(p,y,m);}
        return ai_put(p,sc,fast?0x181:0x182);}
    case 23:return y->stages[5]<=-2?ai_put(p,sc,0x189):sc;   /* ValueMeityuuDaun */
    case 24:   /* ValueKaihiDaun */
        if(ai_stage(ai,y,6)>=7)sc=ai_put(p,sc,0x18A);
        return ai_stage(ai,y,6)<=4?ai_put(p,sc,0x18B):sc;
    case E_TICKLE:   /* ValueKusuguruDaun */
        if(atk>spa)sc=ai_put(p,sc,0x18C);
        if(def>spd)sc=ai_put(p,sc,0x18D);
        return y->stages[0]<=-2&&y->stages[1]<=-2?ai_put(p,sc,0x18E):sc;
    case E_DEFENSE_CURL:{int roll=0;const int over=x->stages[1];   /* ValueMarukunaru */
        sc=ai_put(p,sc,ai_risen(ai,x)?0x20E:0x20C);
        if(over>0)sc=ai_add(sc,over*ai_code(p,0x20F));
        for(unsigned j=0,n=ai_moves(b,p,pos,usable);j<n;++j)roll|=x->moves[usable[j]]==MOVE_ROLLOUT||x->moves[usable[j]]==MOVE_ICE_BALL;
        return roll?ai_put(p,sc,0x20D):sc;}
    case E_SLEEP:case E_YAWN:{int other=0;   /* ValueNemurare; Spore has none */
        if(id==MOVE_SPORE)return sc;
        if(!(ai[5]==1&&y->status))sc=ai_put(p,sc,0x14C);
        for(unsigned j=0;ai[5]==1&&j<b->party_count[target/2u];++j){const C3GeneralMon *m=&b->party[target/2u][j];other|=m!=y&&m->hp&&m->status==C3_GB_SLEEP;}
        return other?ai_put(p,sc,0x14D):sc;}
    /* ValueDoku, ValueOnibi: Wobbuffet, Wynaut, Shedinja or Shuckle is out;
     * the target last used Refresh. */
    case E_POISON:case E_TOXIC:case E_WILL_O_WISP:{const unsigned c=eff==E_WILL_O_WISP?0x217u:0x215u;
        if(ai_faces(b,pos,202,360,SPECIES_SHEDINJA,SPECIES_SHUCKLE))sc=ai_put(p,sc,c);
        if(eff==E_WILL_O_WISP&&atk>spa)sc=ai_put(p,sc,0x218);
        return did==MOVE_REFRESH?ai_put(p,sc,eff==E_WILL_O_WISP?0x219:0x216):sc;}
    case E_MORNING_SUN:case E_SYNTHESIS:case E_MOONLIGHT:{const unsigned w=weather_now(b,ai[0xC]==1);   /* ValueKaihuku1 */
        if(w==W_SUN)sc=ai_put(p,sc,0x144);
        if(x->hp<=x->max_hp/2u)sc=ai_put(p,sc,0x145);
        return w>W_SUN?ai_put(p,sc,0x146):sc;}
    case E_RESTORE_HP:case E_SOFTBOILED:return x->hp<=x->max_hp/2u?ai_put(p,sc,0x147):sc;   /* ValueKaihuku2 */
    case E_REST:   /* ValueNemuru */
        if(item==ITEM_CHESTO_BERRY||item==ITEM_LUM_BERRY)sc=ai_put(p,sc,0x148);
        if(x->hp<=x->max_hp/2u)sc=ai_put(p,sc,0x149);
        if(ai[5]==1&&x->status)sc=ai_put(p,sc,0x14A);
        return ai_put(p,sc,0x14B);
    case E_DISABLE:return ai_faster(p,x,y)&&ai_attack(dv)?ai_put(p,sc,0x19C):sc;   /* ValueKanasibari */
    case E_ENCORE:{const uint16_t lm=y->last_move;   /* ValueAnkooru: the one it chose */
        if(!lm||lm==0xFFFFu||lm==C3_SHADOW_HIDDEN_MOVE||lm==0x163||!ai_faster(p,x,y))return sc;
        return ai_attack(mon_row(p,y,lm,row))?sc:ai_put(p,sc,0x190);}
    case E_SWAGGER:case E_FLATTER:{const unsigned c=eff==E_SWAGGER?0x191u:0x194u;   /* ValueIbaru, ValueOdareru */
        if(eff==E_SWAGGER?spa>atk:atk>spa)sc=ai_put(p,sc,c);
        if(atk>def)sc=ai_put(p,sc,c+1u);
        return ab==AB_OWN_TEMPO?ai_put(p,sc,c+2u):sc;}
    case E_MEAN_LOOK:return ai_ills(p,ai,y,"ptblcaugs",0x19D,sc);   /* ValueKoukanKinsi */
    case E_FORESIGHT:   /* ValueMiyaburu */
        if(ai_has_type(ai,y,7))sc=ai_put(p,sc,0x167);
        if(ai_stage(ai,y,6)>=8)sc=ai_put(p,sc,0x168);
        return ai[5]==1&&y->identified?ai_put(p,sc,0x169):sc;
    /* ValueKuroikiri: what the foes' and its own side's stages would lose. */
    case E_HAZE:{static const uint8_t in[8][3]={{0,8,9},{1,3,4},{0,10,12},{1,0,2},{1,8,9},{0,3,4},{1,10,12},{0,0,2}};
        for(unsigned i=0;i<8;++i){int any=0;
            for(unsigned j=0;j<b->active_count;++j){const C3GeneralMon *m=at(b,(in[i][0]?own:1u-own)*2u+j);any|=m&&m->hp&&ai_staged(ai,m,in[i][1],in[i][2]);}
            if(any)sc=ai_put(p,sc,0x1B6u+i);}
        return sc;}
    case E_PSYCH_UP:   /* ValueJikoanji */
        if(ai_staged(ai,y,8,9))sc=ai_put(p,sc,0x1BE);
        if(ai_staged(ai,y,10,12))sc=ai_put(p,sc,0x1BF);
        if(ai_staged(ai,y,3,4))sc=ai_put(p,sc,0x1C0);
        return ai_staged(ai,y,0,2)?ai_put(p,sc,0x1C1):sc;
    case E_MIST:{int k,d,self=1,hit=1;   /* ValueSiroikiri: the target last lowered a stage */
        const uint16_t de=dv?be16(dv+26):0u;
        return dv&&(de==E_TICKLE||(stat_effect(de,&k,&d,&self,&hit)&&!self&&!hit))?ai_put(p,sc,0x1C2):sc;}
    default:return sc;}
}
/* fightTrainerAiWazaHitCheck's part that can matter when moves are chosen:
 * the target is still up in the air, underground or underwater, will be when
 * the faster user's move comes, and that move does not reach there; not when
 * the user has locked on to it. On equal Speed the original draws; here the
 * user counts as the slower. The rules it asks for first (sleep clause and
 * the like) are off in every story battle, and nobody is protected yet. */
static int ai_misses(const C3GeneralBattle *b,const uint8_t *ai,unsigned pos,unsigned foe,uint16_t id,unsigned eff)
{
    const C3GeneralMon *x=cat(b,pos),*y=cat(b,foe);
    if(ai[5]!=1||!y->vanish||y->locked_by==pos+1u||speed_of(b,x)<=speed_of(b,y))return 0;
    return y->vanish==2?eff!=E_EARTHQUAKE:!reaches(y->vanish,id,(uint16_t)eff);
}
/* fightTrainerAiCheckSawagu: an uproar keeps m awake. */
static int ai_uproar(const C3GeneralBattle *b,const uint8_t *ai,const C3GeneralMon *m)
{
    int any=0;
    for(unsigned q=0;q<4;++q){const C3GeneralMon *u=cat(b,q);any|=u&&u->hp&&u->uproar;}
    return any&&ai[5]==1&&!(ai[0xC]==1&&m->ability==AB_SOUNDPROOF);
}
/* fightTrainerAiCheckAbiCnt for a drop: stage k of the one at foe can go down. */
static int ai_drops(const C3GeneralBattle *b,const uint8_t *ai,unsigned foe,unsigned k)
{
    const C3GeneralMon *y=cat(b,foe);const unsigned ab=ai[0xC]==1?y->ability:0;
    return !b->mist[foe/2u]&&ab!=AB_CLEAR_BODY&&ab!=AB_WHITE_SMOKE&&!(ab==AB_KEEN_EYE&&k==5)&&!(ab==AB_HYPER_CUTTER&&k==0)&&y->stages[k]>-6;
}
/* The moves' own fightTrainerAiWazaHit* functions against one foe: 1 when
 * the move is refused. Those not named here are in ai_scores, or never
 * refuse. */
static int ai_refused(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,unsigned foe,uint16_t id,const uint8_t *mv,unsigned eff)
{
    const C3GeneralMon *x=at(b,pos),*y=at(b,foe);
    const unsigned ab=ai[0xC]==1?y->ability:0;
    const int sees=ai[5]==1,ill=sees&&y->status,safe=b->safeguard[foe/2u]!=0,miss=ai_misses(b,ai,pos,foe,id,eff);
    int k,d,self,hit;
    if(be16(mv+22)){   /* what the type cannot touch, and what would miss */
        if(eff==E_PAIN_SPLIT||eff==E_FAKE_OUT||eff==E_FUTURE_SIGHT)return 0;
        if(ai_attack(mv)&&ai_type_against(p,ai,ai_move_type(ai,id,mv),y,(int16_t)be16(mv+22))==0x43)return 1;
        return miss&&eff!=E_OHKO&&eff!=E_PURSUIT;}
    switch(eff){
    case E_SLEEP:return ill||ab==AB_INSOMNIA||ab==AB_VITAL_SPIRIT||ai_uproar(b,ai,y)||safe||miss;
    case E_CONFUSE:case E_TEETER_DANCE:return ab==AB_OWN_TEMPO||(sees&&y->confusion)||safe||miss;
    case E_PARALYZE:return ab==AB_LIMBER||ill||safe||miss||ai_type_against(p,ai,ai_move_type(ai,id,mv),y,0)==0x43;
    case E_POISON:case E_TOXIC:return ab==AB_IMMUNITY||ill||ai_has_type(ai,y,3)||ai_has_type(ai,y,8)||safe||miss;
    case E_WILL_O_WISP:return ab==AB_WATER_VEIL||ill||ai_has_type(ai,y,10)||safe||miss;
    /* Hit187 asks for the sleep clause the wrong way round (fn_80229704 must
     * say 1: one of theirs asleep, under that rule), so without the rule no
     * trainer wants to use Yawn. */
    case E_YAWN:return 1;
    case E_LEECH_SEED:return (sees&&y->seeded_by)||ai_has_type(ai,y,12)||miss;
    case E_DISABLE:k=slot_of(y,y->last_move);return k<0||!y->pp[k]||(sees&&y->disable_turns)||miss;
    case E_ENCORE:k=slot_of(y,y->last_move);
        return k<0||!y->pp[k]||y->last_move==STRUGGLE||y->last_move==MOVE_ENCORE||y->last_move==MOVE_MIRROR_MOVE||(sees&&y->encore_turns)||miss;
    case E_MEAN_LOOK:return sees&&y->trapped_by;
    case E_FORESIGHT:return miss;
    /* Hit118; Hit166 looks at the target's Speed stage, not its Sp. Atk's. */
    case E_SWAGGER:return ab==AB_OWN_TEMPO||(sees&&y->confusion&&y->stages[0]>=6)||safe||miss;
    case E_FLATTER:return ab==AB_OWN_TEMPO||(sees&&y->confusion&&y->stages[4]>=6&&y->stages[2]>=6)||safe||miss;
    case E_ATTRACT:return ab==AB_OBLIVIOUS||x->gender==y->gender||x->gender==2||y->gender==2||(sees&&(y->vanish||y->love));
    case E_TORMENT:return (sees&&y->tormented)||miss;
    case E_TAUNT:return (sees&&y->taunt)||miss;
    case E_ROAR:return ab==AB_SUCTION_CUPS||(sees&&y->rooted)||next_healthy(b,foe/2u,foe%2u)<0||miss;
    case E_TICKLE:return !ai_drops(b,ai,foe,0)&&!ai_drops(b,ai,foe,1);
    case E_MEMENTO:return !ai_drops(b,ai,foe,0)&&!ai_drops(b,ai,foe,2);
    case E_SAFEGUARD:return b->safeguard[pos/2u]!=0;
    case E_MIST:return b->mist[pos/2u]!=0;
    case E_FOCUS_ENERGY:return sees&&x->focus_energy;
    case E_SUNNY_DAY:return weather_now(b,0)==W_SUN;
    case E_RAIN_DANCE:return weather_now(b,0)==W_RAIN;
    case E_SANDSTORM:return weather_now(b,0)==W_SAND;
    case E_HAIL:return weather_now(b,0)==W_HAIL;
    case E_RESTORE_HP:case E_SOFTBOILED:case E_MORNING_SUN:case E_SYNTHESIS:case E_MOONLIGHT:return x->hp>=x->max_hp;
    case E_REST:return x->hp>=x->max_hp||(sees&&x->status==C3_GB_SLEEP)||ai_uproar(b,ai,x);
    case E_COSMIC_POWER:return x->stages[1]>=6&&x->stages[3]>=6;
    case E_BULK_UP:return x->stages[0]>=6&&x->stages[1]>=6;
    case E_CALM_MIND:return x->stages[2]>=6&&x->stages[3]>=6;
    case E_DRAGON_DANCE:return x->stages[0]>=6&&x->stages[4]>=6;
    case E_DEFENSE_CURL:return x->stages[1]>=6;
    case E_MINIMIZE:return x->stages[6]>=6;
    default:
        if(!stat_effect((uint16_t)eff,&k,&d,&self,&hit))return 0;
        k=effect_stage[k];
        return self?x->stages[k]>=6:!ai_drops(b,ai,foe,(unsigned)k)||miss;}
}
/* fn_8023C530: refused outright when the target's Volt Absorb, Water Absorb,
 * Flash Fire or Soundproof takes it (whatever the move's range: a Sunny Day
 * too); else by the function above, one foe being enough for a move that
 * strikes several. Nature Power (Hit173) as the terrain's move. */
static int ai_refuses(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,unsigned target,uint16_t id,const uint8_t *mv)
{
    const C3GeneralMon *y=at(b,target);const unsigned eff=be16(mv+26),type=ai_move_type(ai,id,mv),ab=ai[0xC]==1?y->ability:0;
    unsigned foes[2],n;
    if(be16(mv+22)&&((ab==AB_VOLT_ABSORB&&type==13)||(ab==AB_WATER_ABSORB&&type==11)))return 1;
    if((ab==AB_FLASH_FIRE&&type==10&&y->status!=C3_GB_FREEZE)||(ab==AB_SOUNDPROOF&&mv[16]))return 1;
    if(eff==E_NATURE_POWER){const uint16_t as=terrain_table[terrain_of(b)].move;const uint8_t *to=move_row(p,as);
        return to&&be16(to+26)!=E_NATURE_POWER&&ai_refuses(b,p,ai,pos,target,as,to);}
    if(mv[3]!=2&&mv[3]!=4&&mv[3]!=6)return ai_refused(b,p,ai,pos,target,id,mv,eff);
    n=ai_foes(b,pos,foes);
    for(unsigned i=0;i<n;++i)if(!ai_refused(b,p,ai,pos,foes[i],id,mv,eff))return 0;
    return 1;
}
/* What a move's own fightTrainerAiWazaValue function gives it (AI +0x13, * table 0x8035C430 by move id): the attacks', the screens' and Helping
 * Hand's; the status moves' through ai_rate_status. dmg: the estimate
 * against the target. The rest are in ai_scores. */
static int32_t ai_rate(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,unsigned target,uint16_t mate,
                       uint16_t id,const uint8_t *mv,unsigned eff,unsigned type,int32_t dmg,int32_t sc)
{
    const C3GeneralMon *x=at(b,pos),*y=at(b,target),*o=b->active_count>1&&alive(b,pos^1u)?at(b,pos^1u):NULL;
    const unsigned ab=ai[0xC]==1?y->ability:0,own=ai[0xC]==1?x->ability:0,chance=mv[5],foe=(1u-pos/2u)*2u;
    const int boost=mate==MOVE_HELPING_HAND,ill=ai[5]==1&&y->status;
    /* Secret Power (ValueHimitunotikara): as the terrain's effect. */
    if(eff==E_SECRET_POWER)eff=terrain_table[terrain_of(b)].effect;
    else if(eff==E_SLEEP)return ai_rate_status(b,p,ai,pos,target,id,eff,sc);
    /* Nature Power (ValueSizennotikara): the terrain's move's. */
    else if(eff==E_NATURE_POWER){const uint16_t as=terrain_table[terrain_of(b)].move;const uint8_t *to=move_row(p,as);
        return to&&be16(to+26)!=E_NATURE_POWER?ai_rate(b,p,ai,pos,target,mate,as,to,be16(to+26),ai_move_type(ai,as,to),0,sc):sc;}
    /* Speed drops: Icy Wind (ValueKogoerukaze), then Rock Tomb and Mud Shot
     * (ValueKanarazuSubayasaDaun), by who outruns whom. */
    if(id==MOVE_ICY_WIND||id==MOVE_ROCK_TOMB||id==MOVE_MUD_SHOT){
        const int icy=id==MOVE_ICY_WIND;unsigned foes=0,fast=0;int slow=0;
        for(unsigned j=0;j<b->active_count;++j){const C3GeneralMon *m=at(b,pos/2u*2u+j);slow|=m&&m->hp&&ai_faster(p,m,y);}
        for(unsigned i=0;i<b->active_count;++i){const C3GeneralMon *f=at(b,foe+i);int outruns=0;
            if(!f||!f->hp)continue;
            for(unsigned j=0;j<b->active_count;++j){const C3GeneralMon *m=at(b,pos/2u*2u+j);outruns|=m&&m->hp&&ai_faster(p,f,m);}
            ++foes;fast+=outruns!=0;}
        for(unsigned i=0;i<(icy?fast:fast!=0);++i)sc=ai_put(p,sc,icy?0xCF:0xCC);
        if(icy&&foes>=2)sc=ai_put(p,sc,0xD0);
        if(icy&&slow)sc=ai_put(p,sc,0xD1);
        if(!icy&&y->stages[4]<=-6)sc=ai_put(p,sc,0xCD);
        if(ab==AB_CLEAR_BODY||ab==AB_SHIELD_DUST||ab==AB_WHITE_SMOKE)sc=ai_put(p,sc,icy?0xD2:0xCE);
        return sc;}
    if(id==MOVE_MUD_SLAP){   /* ValueDorokake */
        sc=ai_put(p,sc,0xDF);
        if(y->stages[5]<=-6)sc=ai_put(p,sc,0xE0);
        if(ab==AB_CLEAR_BODY||ab==AB_SHIELD_DUST||ab==AB_WHITE_SMOKE||ab==AB_KEEN_EYE)sc=ai_put(p,sc,0xE1);
        return y->stages[5]<=-2?ai_put(p,sc,0xE2):sc;}
    if(id==MOVE_ZAP_CANNON||id==MOVE_DYNAMIC_PUNCH)return sc;   /* their own, in ai_scores */
    for(unsigned i=0;i<sizeof ai_sides/sizeof *ai_sides;++i){const struct AiSide *s=&ai_sides[i];int safe=0;
        if(s->effect!=eff)continue;
        if(eff==E_POISON_TAIL)sc=ai_put(p,sc,0x116);
        if(eff==E_BLAZE_KICK)sc=ai_put(p,sc,0xFB);
        sc=s->share?ai_share(p,sc,chance,s->worth):ai_put(p,sc,s->worth);
        if(boost&&s->boost)sc=ai_put(p,sc,s->boost);
        if(eff==E_BURN_HIT&&ai_ill(ai,y,'z'))sc=ai_put(p,sc,0xE9);
        if(eff==E_BLAZE_KICK&&ai_ill(ai,y,'z'))sc=ai_put(p,sc,0xFE);
        if(eff==70&&ai_ill(ai,y,'l'))sc=ai_put(p,sc,0xC9);
        if(eff==E_CONFUSE_HIT&&ai_ill(ai,y,'c'))sc=ai_share(p,sc,chance,0xE5);
        /* Another of the target's side has it already: only one may. */
        if(eff==E_FREEZE_HIT||eff==E_SLEEP){int other=0;
            for(unsigned j=0;ai[5]==1&&j<b->party_count[target/2u];++j){const C3GeneralMon *m=&b->party[target/2u][j];
                other|=m!=y&&m->status==(eff==E_SLEEP?C3_GB_SLEEP:C3_GB_FREEZE);}
            if(other)sc=ai_share(p,sc,chance,eff==E_SLEEP?0x10E:0x102);}
        if(s->stat>=0&&y->stages[s->stat]<=-6)sc=s->share?ai_share(p,sc,chance,s->lowest):ai_put(p,sc,s->lowest);
        for(unsigned j=0;j<4;++j)safe|=s->by[j]&&ab==s->by[j];
        if(safe||(s->stat==-1&&ill))sc=s->share?ai_share(p,sc,chance,s->safe):ai_put(p,sc,s->safe);
        return sc;}
    switch(eff){
    /* ValueTuujouIryoku: a plain attack, better when helped. */
    case E_HIT:case E_BIDE:case E_MULTI_HIT:case 34:case E_DOUBLE_HIT:case E_CRASH:case E_RECOIL:case E_RAGE:case E_FLAIL:
    case E_FALSE_SWIPE:case E_TRIPLE_KICK:case E_FURY_CUTTER:case E_RETURN:case E_PRESENT:case E_FRUSTRATION:case E_RAPID_SPIN:
    case E_GUST:case E_BEAT_UP:case E_SPIT_UP:case E_FACADE:case E_ERUPTION:case E_LOW_KICK:case E_DOUBLE_EDGE:case E_SKY_UPPERCUT:
        return boost&&id!=STRUGGLE?ai_put(p,sc,0x4D):sc;
    case E_HIGH_CRITICAL:sc=ai_put(p,sc,0x51);return boost?ai_put(p,sc,0x52):sc;
    case E_QUICK_ATTACK:sc=ai_put(p,sc,0x53);return boost?ai_put(p,sc,0x54):sc;          /* ValueKouPuraioritii */
    case E_ALL_STATS_UP_HIT:sc=ai_put(p,sc,0x133);return boost?ai_put(p,sc,0x134):sc;    /* ValueZennouryokuappu */
    case E_RAZOR_WIND:return ai_put(p,ai_put(p,sc,0x5F),0x60);
    case E_SKULL_BASH:return ai_put(p,ai_put(p,sc,0x61),0x62);
    case E_SKY_ATTACK:if(ai_faster(p,x,y))sc=ai_put(p,sc,0xBB);return ai_put(p,sc,0xBC);  /* ValueGoddobaado */
    case E_FLAME_WHEEL:return boost?ai_put(p,sc,0xF8):sc;
    case E_DREAM_EATER:return boost?ai_put(p,sc,0x224):sc;
    case E_ALWAYS_HIT:   /* ValueHittyuu */
        if(y->stages[6]>0&&!(ai[5]==1&&y->identified))sc=ai_put(p,sc,0x4E);
        if(x->stages[5]<0)sc=ai_put(p,sc,0x4F);
        return boost?ai_put(p,sc,0x50):sc;
    case E_ABSORB:{int32_t by=ai_code(p,0x63);   /* ValueKyuusyuu: its share of the user's HP */
        if(by&&x->hp)sc=ai_add(sc,dmg/2*100/x->hp/by);
        if(boost)sc=ai_put(p,sc,0x64);
        return ab==AB_LIQUID_OOZE?ai_put(p,sc,0x65):sc;}
    case E_FLINCH_HIT:case E_STOMP:case E_TWISTER:   /* ValueTuikaHirumi: only when it comes first */
        if(ai_faster(p,x,y))sc=ai_ills(p,ai,y,"ptbsulcag",0xB1,ai_share(p,sc,chance,0xB0));
        return boost?ai_put(p,sc,0xBA):sc;
    case E_FAKE_OUT:   /* ValueNekodamasi */
        if(x->fresh)sc=ai_put(p,sc,0xBD);
        return ab==AB_INNER_FOCUS||ab==AB_SHIELD_DUST?ai_put(p,sc,0xBE):sc;
    case E_DRAGON_RAGE:case E_LEVEL_DAMAGE:case E_PSYWAVE:case E_SONICBOOM:   /* ValueTeiryouDameeji */
        return y->species==SPECIES_SHUCKLE?ai_put(p,sc,0x220):sc;
    case E_SUPER_FANG:return y->hp>=y->max_hp/2u?ai_put(p,sc,0x18F):sc;   /* ValueIkarinomaeba */
    case E_ENDEAVOR:return x->hp?ai_add(sc,(int32_t)(y->hp/x->hp)*ai_code(p,0x180)):sc;   /* ValueGamusyara */
    case E_ATTACK_UP_HIT:sc=ai_share(p,sc,chance,0x131);return x->stages[0]>=6?ai_share(p,sc,chance,0x132):sc;
    case E_DEFENSE_UP_HIT:sc=ai_put(p,sc,0x12F);return x->stages[1]>=6?ai_put(p,sc,0x130):sc;
    case E_TRI_ATTACK:sc=ai_put(p,sc,0x11D);   /* ValueToraiatakku */
        if(ill)sc=ai_put(p,sc,0x11E);
        return ab==AB_SHIELD_DUST||ab==AB_LIMBER||ab==AB_WATER_VEIL||ab==AB_MAGMA_ARMOR?ai_put(p,sc,0x11F):sc;
    case E_RECHARGE:if(boost)sc=ai_put(p,sc,0x110);   /* ValueHandou */
        if(own==AB_TRUANT)sc=ai_put(p,sc,0x111);
        return ai_put(p,sc,0x112);
    case E_SUPERPOWER:case E_OVERHEAT:{   /* fn_802473B4; ValueOobaahiito for Overheat alone */
        const int heat=id==MOVE_OVERHEAT;
        if(live_item(x)==ITEM_WHITE_HERB)sc=ai_put(p,sc,heat?0x128:0x12C);
        if(boost)sc=ai_put(p,sc,heat?0x129:0x12D);
        sc=ai_put(p,sc,heat?0x12A:0x12E);
        return heat&&ai_ill(ai,y,'z')?ai_put(p,sc,0x12B):sc;}
    case E_THRASH:   /* ValueAbareru */
        if(own==AB_OWN_TEMPO)sc=ai_put(p,sc,0x66);
        if(live_item(x)==ITEM_PERSIM_BERRY||live_item(x)==ITEM_LUM_BERRY)sc=ai_put(p,sc,0x67);
        return ai_put(p,sc,0x68);
    case E_ROLLOUT:   /* ValueKorogaru: its HP left, in percent */
        if(ai[5]==1&&x->curled)sc=ai_put(p,sc,0x9C);
        return ai_put(p,ai_share(p,sc,x->hp*100u/x->max_hp,0x9D),0x9E);
    case E_SOLARBEAM:case E_WEATHER_BALL:{const unsigned w=weather_now(b,ai[0xC]==1);
        if(eff==E_WEATHER_BALL)return w?ai_put(p,sc,w==W_HAIL?0x137:w==W_SAND?0x138:0x136):sc;
        if(w==W_SUN)sc=ai_put(p,sc,0x120);
        if(boost)sc=ai_put(p,sc,0x121);
        return w==W_SUN?sc:ai_put(p,sc,w?0x122:0x123);}
    case E_THIEF:   /* ValueDouguUbau; the foes cannot steal in a story battle */
        if(!(b->info.hero_steals&&(pos>=2||b->info.cpu_side0||x->knocked_off))&&!live_item(x)&&live_item(y)&&y->held_item!=ITEM_ENIGMA_BERRY)
            sc=ai_put(p,sc,0x124);
        return ab==AB_STICKY_HOLD?ai_put(p,sc,0x125):sc;
    case E_BRICK_BREAK:   /* ValueKawarawari */
        if(b->screens[target/2u][0]||b->screens[target/2u][1])sc=ai_put(p,sc,0x221);
        return boost?ai_put(p,sc,0x222):sc;
    case E_BIND:case E_PURSUIT:{   /* ValueSokubaku, ValueHonoonouzu, ValueOiuti: what makes the target wish to leave */
        const int stuck=ai_stuck(b,ai,target),spin=id==MOVE_FIRE_SPIN;
        if(eff==E_PURSUIT){sc=ai_ills(p,ai,y,"ptbscaugy",0x139,sc);return stuck?ai_put(p,sc,0x142):sc;}
        if(!stuck)sc=ai_put(p,sc,spin?0xEB:0x9F);
        sc=ai_ills(p,ai,y,spin?"ptbscaugz":"ptbscaug",spin?0xEC:0xA0,sc);
        return stuck?ai_put(p,sc,spin?0xF5:0xA8):sc;}
    case E_SEMI_INVULNERABLE:{   /* ValueSorawotobu, ValueTobihaneru */
        const unsigned c=id==MOVE_BOUNCE?0x7Eu:0x69u,hid=vanish_of(id);int found=0;
        sc=ai_ills(p,ai,y,"ptblcaugs",c,sc);
        if(ai_faster(p,x,y))sc=ai_put(p,sc,c+9u);
        if(id==MOVE_BOUNCE)sc=ai_put(p,sc,0x88);
        sc=ai_ills(p,ai,x,"ptblcaugs",id==MOVE_BOUNCE?0x89:0x73,sc);
        for(unsigned i=0;i<b->active_count;++i){const C3GeneralMon *f=at(b,foe+i);
            for(unsigned j=0;f&&f->hp&&j<4;++j){const uint8_t *fm=f->moves[j]?move_row(p,f->moves[j]):NULL;unsigned e=fm?be16(fm+26):0;
                found|=fm&&(e==E_LOCK_ON||(hid==2?e==E_EARTHQUAKE:reaches(hid,f->moves[j],(uint16_t)e)));}}
        if(found)sc=ai_put(p,sc,id==MOVE_BOUNCE?0x92:0x7C);
        return ai[5]==1&&x->locked_by?ai_put(p,sc,id==MOVE_BOUNCE?0x93:0x7D):sc;}
    /* ValueJisin, ValueJibaku: what it does to the partner. Substitutes
     * (0x98, 0x99) are not ported. */
    case E_EARTHQUAKE:case E_MAGNITUDE:case E_EXPLOSION:{const int quake=eff!=E_EXPLOSION;const unsigned c=quake?0xA9u:0x94u;
        if(o){const unsigned hit=ai_type_against(p,ai,type,o,(int16_t)be16(mv+22));uint8_t usable[4];int could=0;
            if(hit==0x43)sc=ai_put(p,sc,c);
            if(hit==0x42)sc=ai_put(p,sc,c+1u);
            for(unsigned j=0,n=ai_moves(b,p,pos^1u,usable);j<n;++j)could|=ai_shields(o->moves[usable[j]]);
            if(could)sc=ai_put(p,sc,c+2u);}
        if(ai_shields(mate))sc=ai_put(p,sc,c+3u);
        if(quake&&boost)sc=ai_put(p,sc,0xAD);
        if(o){if(ai_shields(o->carried))sc=ai_put(p,sc,quake?0xAE:0x9A);
            if((ai[0xE]==1?ai_damage(b,p,pos,pos^1u,id,ai[5]==1):0u)>=o->hp)sc=ai_put(p,sc,quake?0xAF:0x9B);}
        return sc;}
    case E_UPROAR:{int rest=0;uint8_t usable[4];   /* ValueSawagu */
        if(o&&ai_sleeps_on(ai,o))sc=ai_put(p,sc,0x1CC);
        for(unsigned j=0,n=o?ai_moves(b,p,pos^1u,usable):0u;j<n;++j)rest|=o->moves[usable[j]]==MOVE_REST;
        if(rest)sc=ai_put(p,sc,0x1CD);
        return ai_sleeps_on(ai,y)?ai_put(p,sc,0x1CE):sc;}
    /* ValueHikarinokabe, ValueRihurekutaa: not up yet, a target whose species
     * hits that way, one that last used Brick Break. */
    case E_LIGHT_SCREEN:case E_REFLECT:{const int light=eff==E_LIGHT_SCREEN;const unsigned c=light?0x21Du:0x21Au;
        const uint8_t *ys=species_row(p,y->species);
        if(ai[0x15]!=1||!b->screens[pos/2u][light])sc=ai_put(p,sc,c);
        if(ys&&(light?be16(ys+0x86)<be16(ys+0x8A):be16(ys+0x86)>be16(ys+0x8A)))sc=ai_put(p,sc,c+1u);
        return y->carried==MOVE_BRICK_BREAK?ai_put(p,sc,c+2u):sc;}
    /* ValueTedasuke: the partner has chosen an attack, could, does something
     * else; must recharge, loafs about, sleeps on. */
    case E_HELPING_HAND:{int could=0;uint8_t usable[4],row[56];
        const int chose=o&&ai_attack(mon_row(p,o,mate,row));
        if(!o)return sc;
        if(chose)sc=ai_put(p,sc,0x1B0);
        for(unsigned j=0,n=ai_moves(b,p,pos^1u,usable);j<n;++j)could|=ai_attack(mon_row(p,o,o->moves[usable[j]],row));
        if(could)sc=ai_put(p,sc,0x1B1);
        if(mate&&!chose)sc=ai_put(p,sc,0x1B2);
        if(ai[5]==1&&o->recharge)sc=ai_put(p,sc,0x1B3);
        if(o->loafing)sc=ai_put(p,sc,0x1B4);
        return ai_sleeps_on(ai,o)?ai_put(p,sc,0x1B5):sc;}
    default:return ai_rate_status(b,p,ai,pos,target,id,eff,sc);}
}/* mate: the move the partner has already chosen this turn (Struggle, 0xA5, counts
   * as an attack: ValueTedasuke skips 0x163 and 0x165 only), MATE_LEAVES, or 0. */
static int ai_scores(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,unsigned target,uint16_t mate,
                      const uint8_t *slots,unsigned n,int jit,int32_t scores[4],unsigned *refused)
{
    C3GeneralMon *x=at(b,pos),*y=at(b,target);
    int32_t dmg[4]={0},diff[4]={0},metric[4]={0},max_dmg=-0xFFFF,max_metric=0;
    unsigned hp=y?y->hp:0;
    for(unsigned k=0;k<n;++k){uint16_t id=x->moves[slots[k]];uint8_t row[56];const uint8_t *mv=mon_row(p,x,id,row);
        dmg[k]=ai[0xE]==1?(int32_t)ai_damage(b,p,pos,target,id,ai[5]==1):0;
        diff[k]=(int32_t)hp-dmg[k];
        if(ai_attack(mv)){if(max_dmg<dmg[k])max_dmg=dmg[k];
            if(diff[k]<=0){metric[k]=mv[4]?mv[4]:100;if(max_metric<metric[k])max_metric=metric[k];}}}
    for(unsigned k=0;k<n;++k){uint16_t id=x->moves[slots[k]];uint8_t row[56];const uint8_t *mv=mon_row(p,x,id,row);
        int32_t sc=0;int damaging=ai_attack(mv);
        unsigned type=mv?ai_move_type(ai,id,mv):9;
        /* The sports and Ingrain: Hit201 / Hit210 / Hit181 give 0 when the
         * user has the same one (AI +0x15, and +5 to see it), else the
         * value function's name alone (ValueToriaezutukae) gives 0x3E.
         * Charge (ValueJyuuden): 0x1D2 with another Electric move to use,
         * 0x1D3 when already charged. */
        unsigned eff=mv?be16(mv+26):0u,can=0x3C;
        if(eff==E_MUD_SPORT||eff==E_WATER_SPORT||eff==E_INGRAIN)
            can=ai[0x15]==1&&ai[5]==1&&(eff==E_INGRAIN?x->rooted:eff==E_MUD_SPORT?x->mud_sport:x->water_sport)?0x3Du:0x3Eu;
        /* Wish (Hit179), Future Sight and Doom Desire (Hit148), of that kind
         * too: one already waits at the position. */
        if(eff==E_WISH||eff==E_FUTURE_SIGHT)
            can=ai[0x15]==1&&ai[5]==1&&(eff==E_WISH?b->wish[pos]:b->future[target])?0x3Du:0x3Eu;
        /* Imprison (Hit192), of that kind too: in force already, or no foe
         * out shares a move. */
        if(eff==E_IMPRISON){int shared=0;unsigned foe=(1u-pos/2u)*2u;
            for(unsigned q=foe;q<foe+2u;++q){const C3GeneralMon *m=at(b,q);
                for(unsigned j=0;m&&m->hp&&j<4;++j)shared|=x->moves[j]!=0x163&&slot_of(m,x->moves[j])>=0;}
            can=ai[0x15]==1&&(!shared||(ai[5]==1&&x->imprison))?0x3Du:0x3Eu;}
        /* Vital Throw (ValueAteminage, Hit078), Flame Wheel (ValueJikokaitou
         * its Helping Hand part in ai_rate, Hit125), Snore
         * (ValueNemuriKoudou, Hit092): awake, or a type it cannot touch. */
        if((eff==E_VITAL_THROW||eff==E_FLAME_WHEEL||eff==E_SNORE)&&y){
            if(ai[0x13]==1&&eff==E_VITAL_THROW){
                if(y->stages[6]>0&&!(ai[5]==1&&y->identified))sc=ai_add(sc,ai_code(p,0x58));
                if(x->stages[5]<0)sc=ai_add(sc,ai_code(p,0x59));
                sc=ai_add(sc,ai_code(p,0x5A));}
            if(ai[0x13]==1&&eff==E_FLAME_WHEEL){int32_t good=ai_code(p,0xF7),bad=ai_code(p,0xFA);
                if(ai[5]==1&&x->status==C3_GB_FREEZE)sc=ai_add(sc,ai_code(p,0xF6));
                if(good)sc=ai_add(sc,(int32_t)mv[5]/good);
                if(ai[5]==1&&y->status==C3_GB_FREEZE)sc=ai_add(sc,ai_code(p,0xF9));
                if(bad&&((ai[5]==1&&y->status)||(ai[0xC]==1&&(y->ability==AB_WATER_VEIL||y->ability==AB_SHIELD_DUST))))
                    sc=ai_add(sc,(int32_t)mv[5]/bad);}
            int asleep=ai[5]==1&&x->status==C3_GB_SLEEP;
            if(ai[0x13]==1&&eff==E_SNORE&&asleep)
                sc=ai_add(sc,ai_code(p,x->status_turns>(ai[0xC]==1&&x->ability==AB_EARLY_BIRD?2u:1u)?0x1D0:0x1D1));
            if(ai[0x15]==1&&((eff==E_SNORE&&!asleep)||ai_type_against(p,ai,type,y,(int)be16(mv+22))==0x43))can=0x3D;}
        /* Sleep Talk: Snore's value; refused (Hit097) awake, or with no
         * move to call that could be chosen now, PP included. */
        if(eff==E_SLEEP_TALK){int asleep=ai[5]==1&&x->status==C3_GB_SLEEP,any=0;
            if(ai[0x13]==1&&asleep)
                sc=ai_add(sc,ai_code(p,x->status_turns>(ai[0xC]==1&&x->ability==AB_EARLY_BIRD?2u:1u)?0x1D0:0x1D1));
            for(unsigned i=0;i<4;++i)any|=!move_block(b,p,pos,x,i)&&move_row(p,x->moves[i])[15];
            if(ai[0x15]==1&&(!asleep||!any))can=0x3D;}
        /* Metronome (ValueTokubetuYuusen, Hit083): never refused. */
        if(eff==E_METRONOME&&ai[0x13]==1)sc=ai_add(sc,ai_code(p,0x55));
        /* Skill Swap (ValueSukirusuwappu, Hit191): a Truant or Color Change
         * of its own to be rid of, or of the target's to be given. */
        if(eff==E_SKILL_SWAP&&y&&ai[0xC]==1){
            if(ai[0x13]==1&&(x->ability==AB_TRUANT||x->ability==AB_COLOR_CHANGE))sc=ai_add(sc,ai_code(p,0x1E0));
            if(ai[0x13]==1&&(y->ability==AB_TRUANT||y->ability==AB_COLOR_CHANGE))sc=ai_add(sc,ai_code(p,0x1E1));
            if(ai[0x15]==1&&(x->ability==AB_WONDER_GUARD||y->ability==AB_WONDER_GUARD))can=0x3D;}
        /* Dream Eater (ValueYumekui, Hit008): what it would give back, in
         * percent of the user's HP, over 0x223 (0x224 in
         * ai_rate). SmellingSalt (ValueKituke), Revenge (ValueRibenji: the
         * target last used an attack), the one-hit KO moves
         * (ValueItigekihissatu, Hit038), Counter and Mirror Coat (ValueKauntaa,
         * ValueMiraakooto: a foe out whose species has the more Attack, or
         * Sp. Atk; a last move of that kind). None hits what its type cannot. */
        if(y&&(eff==E_DREAM_EATER||eff==E_SMELLING_SALT||eff==E_REVENGE||eff==E_OHKO||eff==E_COUNTER||eff==E_MIRROR_COAT||
               eff==E_BIDE||eff==E_FOCUS_PUNCH)){
            uint16_t lm=y->carried;uint8_t lrow[56];
            const uint8_t *lv=lm&&lm!=0xFFFFu&&lm!=C3_SHADOW_HIDDEN_MOVE&&lm!=0x163?mon_row(p,y,lm,lrow):NULL;
            if(ai[0x13]==1){
                if(eff==E_DREAM_EATER){int32_t by=ai_code(p,0x223);if(by&&x->hp)sc=ai_add(sc,dmg[k]/2*100/x->hp/by);}
                if(eff==E_SMELLING_SALT&&ai[5]==1&&y->status==C3_GB_PARALYSIS)sc=ai_add(sc,ai_code(p,0x143));
                if(eff==E_REVENGE){if(ai_attack(lv))sc=ai_add(sc,ai_code(p,0x56));sc=ai_add(sc,ai_code(p,0x57));}
                if(eff==E_OHKO)sc=ai_add(sc,ai_code(p,0x135));
                /* Focus Punch (ValueKiaipanti): its own last move was
                 * Revenge; a foe out asleep, one frozen. */
                if(eff==E_FOCUS_PUNCH){int still=0,ice=0;
                    for(unsigned i=0;ai[5]==1&&i<b->active_count;++i){const C3GeneralMon *f=at(b,(1-pos/2)*2+i);
                        if(f&&f->hp){still|=f->status==C3_GB_SLEEP;ice|=f->status==C3_GB_FREEZE;}}
                    if(x->carried==MOVE_REVENGE)sc=ai_add(sc,ai_code(p,0x5B));
                    if(still)sc=ai_add(sc,ai_code(p,0x5C));
                    if(ice)sc=ai_add(sc,ai_code(p,0x5D));
                    sc=ai_add(sc,ai_code(p,0x5E));}
                if(eff==E_COUNTER||eff==E_MIRROR_COAT){unsigned sp=eff==E_MIRROR_COAT,lt=lv?ai_move_type(ai,lm,lv):9u;int strong=0;
                    for(unsigned i=0;i<b->active_count;++i){const C3GeneralMon *f=at(b,(1-pos/2)*2+i);
                        const uint8_t *fs=f&&f->hp?species_row(p,f->species):NULL;
                        strong|=fs&&(sp?be16(fs+0x86)<be16(fs+0x8A):be16(fs+0x86)>be16(fs+0x8A));}
                    if(strong)sc=ai_add(sc,ai_code(p,sp?0x164:0x162));
                    if(lv&&(sp?lt>=10&&lt<18:lt<9))sc=ai_add(sc,ai_code(p,sp?0x165:0x163));}}
            if(ai[0x15]==1&&(ai_type_against(p,ai,type,y,(int)be16(mv+22))==0x43||
                (eff==E_DREAM_EATER&&!(ai[5]==1&&y->status==C3_GB_SLEEP))||
                (eff==E_OHKO&&(x->level<y->level||(ai[0xC]==1&&y->ability==AB_STURDY)))))can=0x3D;}
        /* Hit007 (fightTrainerAiCheckSimerike): a Damp it sees, its own too. */
        if(eff==E_EXPLOSION&&ai[0x15]==1&&ai[0xC]==1&&damp_holder(b)!=NO_MON)can=0x3D;
        /* Teeter Dance (ValueHurahuradansu, Hit199): what the partner has
         * against confusion. */
        if(eff==E_TEETER_DANCE){const C3GeneralMon *o=b->active_count>1&&alive(b,pos^1u)?at(b,pos^1u):NULL;
            if(ai[0x13]==1){
                if(b->active_count>1)sc=ai_add(sc,ai_code(p,0x1C7));
                if(o&&(live_item(o)==ITEM_PERSIM_BERRY||live_item(o)==ITEM_LUM_BERRY))sc=ai_add(sc,ai_code(p,0x1C8));
                if(o&&ai[0xC]==1&&o->ability==AB_OWN_TEMPO)sc=ai_add(sc,ai_code(p,0x1C9));
                if(o)sc=ai_add(sc,ai_code(p,0x1CA));}}
        /* Magic Coat (ValueMajikkukooto): on its user's first turn out. */
        if(eff==E_MAGIC_COAT&&ai[0x13]==1&&x->fresh)sc=ai_add(sc,ai_code(p,0x166));
        /* ValueKyouseikoutai: a stage of the target's two up or more (its
         * evasion not under Foresight) 0x1AC, its side's Spikes 0x1AD.. */
        if(eff==E_ROAR&&ai[0x13]==1&&y){int up=0;unsigned laid=b->spikes[1u-pos/2u];
            for(unsigned q=0;q<7;++q)up|=y->stages[q]>=2&&!(q==6&&ai[5]==1&&y->identified);
            if(up)sc=ai_add(sc,ai_code(p,0x1AC));
            if(laid)sc=ai_add(sc,ai_code(p,0x1ACu+laid));}
        /* Spikes (ValueMakibisi, Hit112): the fewer there are the better. */
        if(eff==E_SPIKES){unsigned laid=b->spikes[1u-pos/2u];
            if(ai[0x13]==1&&laid<3)sc=ai_add(sc,ai_code(p,0x1C4u+laid));
            if(ai[0x15]==1&&laid>=3)can=0x3D;}
        /* Mirror Move: ValueOomugaesi (the recorded move's own value, 0 for
         * all that are ported), then Hit009; each asks for the record
         * (fightTrainerAiCheckOumu), one draw when only the foes' are left. */
        if(eff==E_MIRROR_MOVE){uint16_t from[2];unsigned k=x->mirror_move?0:mirror_list(x,from),r;
            if(k&&ai[0x13]==1&&!ai_draw(b,0,&r))return 0;
            if(k&&ai[0x15]==1&&!ai_draw(b,0,&r))return 0;
            if(ai[0x15]==1&&!k&&!x->mirror_move)can=0x3D;}
        /* Baton Pass (ValueBatontatti): 0x214 when the stages, counted 0..12
         * each, add up to AI +0xF; Hit127 asks for a reserve. */
        if(eff==E_BATON_PASS){int sum=0;for(unsigned j=0;j<7;++j)sum+=6+x->stages[j];
            if(ai[0x13]==1&&sum>=ai[0xF])sc=ai_add(sc,ai_code(p,0x214));
            if(ai[0x15]==1&&next_healthy(b,pos/2,pos%2)<0)can=0x3D;}
        /* Curse (ValueNoroi, Hit109). Its types are seen with AI +0xB. The
         * other kind's Hit refuses at the target's stage limits, though the
         * move is the user's own, and at the user's, as the original does. */
        if(eff==E_CURSE){int ghost=ai[0xB]==1&&is_ghost(x),sum=0;for(unsigned j=0;j<7;++j)sum+=6+x->stages[j];
            if(ai[0x13]==1&&ghost){
                if(x->hp>=x->max_hp/2u)sc=ai_add(sc,ai_code(p,0x174));
                else if(x->hp<=x->max_hp/4u)sc=ai_add(sc,ai_code(p,0x175));
                sc=ai_add(sc,ai_code(p,0x177));}
            else if(ai[0x13]==1)sc=ai_add(sc,ai_code(p,sum<ai[0xF]?0x176:0x178));
            if(ai[0x15]==1&&y&&(ghost?ai[5]==1&&(y->cursed||y->vanish):
                (y->stages[4]<=-6&&y->stages[0]>=6&&y->stages[1]>=6)||(x->stages[4]<=-6&&x->stages[0]>=6&&x->stages[1]>=6)))can=0x3D;}
        /* Assist (ValueTokubetuYuusen, Hit180). */
        if(eff==E_ASSIST){uint16_t pool[24];
            if(ai[0x13]==1)sc=ai_add(sc,ai_code(p,0x55));
            if(ai[0x15]==1&&!assist_pool(b,p,pos,pool))can=0x3D;}
        /* Knock Off (ValueHatakiotosu): an item to lose, Sticky Hold. */
        if(eff==E_KNOCK_OFF&&ai[0x13]==1&&y){
            if(live_item(y))sc=ai_add(sc,ai_code(p,0x126));
            if(ai[0xC]==1&&y->ability==AB_STICKY_HOLD)sc=ai_add(sc,ai_code(p,0x127));}
        /* Spite (ValueUrami, Hit100): with a last move to take PP from and
         * a user whose species is the faster, 0x197 for a move of 5 PP or
         * less, 0x198 up to 10. The value is that of the move it carried out,
         * the hit that of the one it chose. One PP left still counts. */
        if(eff==E_SPITE&&y){uint16_t lm=y->last_move,did=y->carried;int k=slot_of(y,lm);const uint8_t *lv=did&&did!=0xFFFFu?move_row(p,did):NULL;
            const uint8_t *xs=species_row(p,x->species),*ys=species_row(p,y->species);
            if(ai[0x13]==1&&lv&&did!=C3_SHADOW_HIDDEN_MOVE&&did!=0x163&&xs&&ys&&be16(xs+0x8E)>be16(ys+0x8E))
                sc=ai_add(sc,lv[1]<=5?ai_code(p,0x197):lv[1]<=10?ai_code(p,0x198):0);
            if(ai[0x15]==1&&(lm==C3_SHADOW_HIDDEN_MOVE||k<0||!y->pp[k]||(ai[5]==1&&y->vanish)))can=0x3D;}
        /* Perish Song (ValueToriaezutukae, Hit114): a foe it would take. */
        if(eff==E_PERISH_SONG){unsigned new=0;can=0x3E;
            for(unsigned i=0;i<b->active_count;++i){C3GeneralMon *f=at(b,(1-pos/2)*2+i);
                new+=f&&f->hp&&!(ai[5]==1&&f->perish)&&!(ai[0xC]==1&&f->ability==AB_SOUNDPROOF);}
            if(ai[0x15]==1&&!new)can=0x3D;}
        /* Snatch (ValueYokodori): the target last used a move that raises
         * its own stages (class 4, row bytes 52..54); a foe out is NINJASK,
         * SCIZOR or GOREBYSS; the user's own last move was Snatch. */
        if(eff==E_SNATCH&&ai[0x13]==1){uint16_t lm=y?y->carried:0;const uint8_t *lv=lm&&lm!=0xFFFFu?move_row(p,lm):NULL;
            if(lv&&lm!=C3_SHADOW_HIDDEN_MOVE&&lm!=0x163&&(lv[52]==4||lv[53]==4||lv[54]==4))sc=ai_add(sc,ai_code(p,0x1A9));
            for(unsigned i=0;i<b->active_count;++i){C3GeneralMon *f=at(b,(1-pos/2)*2+i);
                if(f&&f->hp&&(f->species==0x12E||f->species==0xD4||f->species==0x177)){sc=ai_add(sc,ai_code(p,0x1AA));break;}}
            if(x->carried==id)sc=ai_add(sc,ai_code(p,0x1AB));}
        /* Follow Me (ValueKonoyubitomare): a type of a foe out strikes the
         * partner hard; the partner is a key Pokemon of kind 2; a foe out
         * is NINJASK, SCIZOR or GOREBYSS. Never refused. */
        if(eff==E_FOLLOW_ME&&ai[0x13]==1){const C3GeneralMon *o=at(b,pos^1u);int weak=0,listed=0;
            for(unsigned i=0;i<b->active_count;++i){const C3GeneralMon *f=at(b,(1-pos/2)*2+i);if(!f||!f->hp)continue;
                listed|=f->species==0x12E||f->species==0xD4||f->species==0x177;
                for(unsigned j=0;o&&o->hp&&j<2;++j)weak|=ai_type_against(p,ai,f->types[j],o,(int16_t)be16(mv+22))==0x41;}
            if(weak)sc=ai_add(sc,ai_code(p,0x1A6));
            if(o&&o->hp&&ai[4]==1&&o->key_player==2)sc=ai_add(sc,ai_code(p,0x1A7));
            if(listed)sc=ai_add(sc,ai_code(p,0x1A8));}
        /* Protect and Detect (ValueMamoru), Endure (ValueKoraeru): never
         * refused. What the partner could use (bits 1, 2 of ai_quake) or
         * has chosen, a stage its own Speed Boost follows, a shield up
         * already. A Ghost need not fear Explosion, nor a Flying type,
         * Levitate or Wonder Guard an Earthquake. A partner with Follow Me. */
        if((eff==E_PROTECT||eff==E_ENDURE)&&ai[0x13]==1){
            const uint16_t lm=x->carried;const uint8_t *lv=lm&&lm!=0xFFFFu&&lm!=C3_SHADOW_HIDDEN_MOVE&&lm!=0x163?move_row(p,lm):NULL;
            unsigned could=0,picked=ai_quake(mate);int follow=0;uint8_t usable[4];
            if(b->active_count>1&&alive(b,pos^1u)){const C3GeneralMon *o=at(b,pos^1u);unsigned m=ai_moves(b,p,pos^1u,usable);
                for(unsigned j=0;j<m;++j){uint16_t o_id=o->moves[usable[j]];could|=ai_quake(o_id);follow|=o_id==MOVE_FOLLOW_ME;}}
            if(eff==E_PROTECT){const unsigned ab=ai[0xC]==1?x->ability:0;const int typed=ai[0xB]==1;
                if(could)sc=ai_add(sc,ai_code(p,0x1D7));
                if(picked)sc=ai_add(sc,ai_code(p,0x1D8));
                if(ab==AB_SPEED_BOOST&&lv&&(lv[52]==4||lv[53]==4||lv[54]==4))sc=ai_add(sc,ai_code(p,0x1D9));
                if((lm==182||lm==197)&&x->shielded)sc=ai_add(sc,ai_code(p,0x1DA));
                if(typed&&is_ghost(x)){
                    if(could&2u)sc=ai_add(sc,ai_code(p,0x1DB));
                    if(picked==2)sc=ai_add(sc,ai_code(p,0x1DC));}
                if((typed&&(x->types[0]==2||x->types[1]==2))||ab==AB_LEVITATE||ab==AB_WONDER_GUARD){
                    if(could&1u)sc=ai_add(sc,ai_code(p,0x1DD));
                    if(picked==1)sc=ai_add(sc,ai_code(p,0x1DE));}
                if(follow)sc=ai_add(sc,ai_code(p,0x1DF));}
            else{unsigned w=weather_now(b,ai[0xC]==1);int weak=0;
                for(unsigned j=0;y&&ai[0xB]==1&&j<2;++j)weak|=ai_type_against(p,ai,y->types[j],x,(int16_t)be16(mv+22))==0x41;
                if(weak)sc=ai_add(sc,ai_code(p,0x16A));
                if(x->hp<=x->max_hp/2u)sc=ai_add(sc,ai_code(p,0x16B));
                if(could)sc=ai_add(sc,ai_code(p,0x16C));
                if(picked)sc=ai_add(sc,ai_code(p,0x16D));
                /* Poison, burn, paralysis, Curse and Leech Seed. */
                if(ai[5]==1&&((x->status&&x->status!=C3_GB_SLEEP&&x->status!=C3_GB_FREEZE)||x->cursed||x->seeded_by))sc=ai_add(sc,ai_code(p,0x16E));
                if(lm==203&&x->shielded)sc=ai_add(sc,ai_code(p,0x16F));
                if(x->hp==1)sc=ai_add(sc,ai_code(p,0x171));
                if(w==W_SAND||w==W_HAIL)sc=ai_add(sc,ai_code(p,0x172));}}
        /* Belly Drum (ValueHaradaiko, Hit142): the stages' sum against AI
         * +0xF, a partner with Follow Me, the user at half its HP. */
        if(eff==E_BELLY_DRUM){int sum=0,low=x->hp<=x->max_hp/2u;for(unsigned j=0;j<7;++j)sum+=6+x->stages[j];
            if(ai[0x13]==1){const C3GeneralMon *o=at(b,pos^1u);int follow=0;
                if(sum<ai[0xF])sc=ai_add(sc,ai_code(p,0x210));
                for(unsigned j=0;o&&o->hp&&j<4;++j)follow|=o->moves[j]==MOVE_FOLLOW_ME&&o->pp[j];
                if(follow)sc=ai_add(sc,ai_code(p,0x211));
                if(sum>=ai[0xF])sc=ai_add(sc,ai_code(p,0x212));
                if(low)sc=ai_add(sc,ai_code(p,0x213));}
            if(ai[0x15]==1&&(x->stages[0]>=6||low))can=0x3D;}
        /* Stockpile (ValueTakuwaeru, Hit160), Spit Up (Hit161), Swallow
         * (ValueKaihuku2, Hit162): the stock as the AI sees it (+5). */
        {unsigned have=ai[5]==1?x->stockpile:0;
         if(eff==E_STOCKPILE){
             if(ai[0x13]==1&&have<3)sc=ai_add(sc,ai_code(p,0x1D4u+have));
             if(ai[0x15]==1&&have>=3)can=0x3D;}
         if(eff==E_SPIT_UP&&ai[0x15]==1&&(!have||(y&&ai_type_against(p,ai,type,y,(int16_t)be16(mv+22))==0x43)))can=0x3D;
         if(eff==E_SWALLOW){
             if(ai[0x13]==1&&x->hp<=x->max_hp/2u)sc=ai_add(sc,ai_code(p,0x147));
             if(ai[0x15]==1&&(!have||x->hp>=x->max_hp))can=0x3D;}}
        /* Lock-On, Mind Reader (ValueRokkuon), and the two that wait for it:
         * Zap Cannon (ValueDenjihou: a target faster by species than one of
         * the trainer's own, locked on to, past paralysis) and DynamicPunch
         * (ValueBakuretuPanti: locked on to, always, past confusion). */
        if(ai[0x13]==1&&y){unsigned lock=ai[5]==1?y->locked_by:0;int mine=lock==pos+1u;
            if(eff==E_LOCK_ON&&(!lock||mine))sc=ai_add(sc,ai_code(p,mine?0x17A:0x179));
            if(id==MOVE_ZAP_CANNON){int fast=0;const uint8_t *ys=species_row(p,y->species);
                for(unsigned i=0;i<b->active_count;++i){const C3GeneralMon *o=at(b,pos/2*2+i);
                    const uint8_t *os=o&&o->hp?species_row(p,o->species):NULL;fast|=ys&&os&&be16(ys+0x8E)>be16(os+0x8E);}
                if(fast)sc=ai_add(sc,ai_code(p,0x107));
                if(mine)sc=ai_add(sc,ai_code(p,0x108));
                if((ai[5]==1&&y->status)||(ai[0xC]==1&&(y->ability==AB_LIMBER||y->ability==AB_SHIELD_DUST)))sc=ai_add(sc,ai_code(p,0x109));}
            if(id==MOVE_DYNAMIC_PUNCH){
                if(mine)sc=ai_add(sc,ai_code(p,0x10A));
                sc=ai_add(sc,ai_code(p,0x10B));
                if((ai[5]==1&&y->confusion)||(ai[0xC]==1&&y->ability==AB_OWN_TEMPO))sc=ai_add(sc,ai_code(p,0x10C));}}
        /* Role Play (ValueRandamuSentaku, Hit178): 0..0x1CB's 20, one draw
         * at every scoring. */
        if(eff==E_ROLE_PLAY){unsigned r;
            if(ai[0x13]==1){if(!ai_draw(b,(unsigned)ai_code(p,0x1CB)+1u,&r))return 0;sc=ai_add(sc,(int32_t)r);}
            if(ai[0x15]==1&&y&&ai[0xC]==1&&y->ability==AB_WONDER_GUARD)can=0x3D;}
        /* Mimic (Hit082): the same draw; a last move it cannot learn. */
        if(eff==E_MIMIC){unsigned r;
            if(ai[0x13]==1){if(!ai_draw(b,(unsigned)ai_code(p,0x1CB)+1u,&r))return 0;sc=ai_add(sc,(int32_t)r);}
            if(ai[0x15]==1&&y&&!can_mimic(p,x,y))can=0x3D;}
        /* Sketch (Hit095): a move it cannot take. */
        if(eff==E_SKETCH&&ai[0x15]==1&&y&&!can_sketch(p,x,y->picked))can=0x3D;
        /* Camouflage: the same draw; not with the terrain's type (Hit213,
         * fn_80237DBC). */
        if(eff==E_CONVERSION2&&ai[0x13]==1){unsigned r;if(!ai_draw(b,(unsigned)ai_code(p,0x1CB)+1u,&r))return 0;sc=ai_add(sc,(int32_t)r);}   /* never refused */
        if(eff==E_CAMOUFLAGE){unsigned r;uint8_t ty=terrain_table[terrain_of(b)].type;
            if(ai[0x13]==1){if(!ai_draw(b,(unsigned)ai_code(p,0x1CB)+1u,&r))return 0;sc=ai_add(sc,(int32_t)r);}
            if(ai[0x15]==1&&ai[0xB]==1&&(x->types[0]==ty||x->types[1]==ty))can=0x3D;}
        if(eff==E_CHARGE&&ai[0x13]==1){int spark=0;
            for(unsigned j=0;j<n;++j){uint16_t o=x->moves[slots[j]];uint8_t orow[56];const uint8_t *om=mon_row(p,x,o,orow);
                spark|=o!=id&&om&&ai_move_type(ai,o,om)==13;}
            if(spark)sc=ai_add(sc,ai_code(p,0x1D2));
            if(ai[5]==1&&x->charged)sc=ai_add(sc,ai_code(p,0x1D3));}
        /* Hidden Power (ValueTokubetuYuusen, Hit135). */
        if(eff==E_HIDDEN_POWER){
            if(ai[0x13]==1)sc=ai_add(sc,ai_code(p,0x55));
            if(ai[0x15]==1&&y&&ai_type_against(p,ai,type,y,(int)be16(mv+22))==0x43)can=0x3D;}
        /* Pain Split (ValueItamiwake): the two shares of HP in percent. */
        if(eff==E_PAIN_SPLIT&&ai[0x13]==1&&y){unsigned own=x->hp*100u/x->max_hp,its=y->hp*100u/y->max_hp;
            sc=ai_add(sc,own*3u<=its?ai_code(p,0x17D):own*2u<=its?ai_code(p,0x17C):own>=its*3u?ai_code(p,0x17F):own>=its*2u?ai_code(p,0x17E):0);}
        /* Refresh (ValueRihuressyu, Hit193) and the bells (ValueAroma,
         * Hit102, which knows Soundproof; the value does not). */
        if(eff==E_REFRESH){unsigned had=ai[5]==1?x->status:0;
            if(ai[0x13]==1&&had)sc=ai_add(sc,ai_code(p,0x160));
            if(ai[0x15]==1&&(!had||had==C3_GB_SLEEP||had==C3_GB_FREEZE))can=0x3D;}
        if(eff==E_HEAL_BELL){int ill=0,cured=0;
            for(unsigned i=0;ai[5]==1&&i<b->party_count[pos/2];++i){const C3GeneralMon *m=&b->party[pos/2][i];
                if(!m->hp||!m->status)continue;
                ill=1;cured|=!(id==MOVE_HEAL_BELL&&ai[0xC]==1&&(m->own_ability?m->own_ability-1u:m->ability)==AB_SOUNDPROOF);}
            if(ai[0x13]==1&&ill)sc=ai_add(sc,ai_code(p,0x161));
            if(ai[0x15]==1&&!cured)can=0x3D;}
        /* Destiny Bond, Memento, Grudge (ValueMitizure): the user at 10, 30
         * or 50% HP. Grudge not while it holds one (Hit194). */
        if(eff==E_GRUDGE&&ai[0x15]==1&&ai[5]==1&&x->grudge)can=0x3D;
        if((eff==E_DESTINY_BOND||eff==E_MEMENTO||eff==E_GRUDGE)&&ai[0x13]==1){unsigned full=x->max_hp;
            sc=ai_add(sc,x->hp<=full/10u?ai_code(p,0x19B):x->hp<=full*3u/10u?ai_code(p,0x19A):x->hp<=full/2u?ai_code(p,0x199):0);}
        /* Fake Out (Hit158) past the first turn; a screen that is up (Hit035,
         * Hit065); Helping Hand (Hit176) with no partner, or given already. */
        if(ai[0x15]==1&&eff==E_FAKE_OUT&&!x->fresh)can=0x3D;
        if(ai[0x15]==1&&(eff==E_LIGHT_SCREEN||eff==E_REFLECT)&&b->screens[pos/2u][eff==E_LIGHT_SCREEN])can=0x3D;
        if(ai[0x15]==1&&eff==E_HELPING_HAND&&(b->active_count<2||!alive(b,pos^1u)||(ai[5]==1&&(x->helping||at(b,pos^1u)->helping))))can=0x3D;
        /* The others that are only ValueToriaezutukae. */
        if(eff==E_CONFUSE||eff==E_LEECH_SEED||eff==E_PARALYZE||eff==E_FOCUS_ENERGY||eff==E_ATTRACT||eff==E_SAFEGUARD||id==MOVE_SPORE)can=0x3E;
        if(ai[0x15]==1&&mv&&y&&ai_refuses(b,p,ai,pos,target,id,mv))can=0x3D;
        if(refused)*refused|=(can==0x3Du)<<k;
        if(ai[0x13]==1&&mv&&y)sc=ai_rate(b,p,ai,pos,target,mate,id,mv,eff,type,dmg[k],sc);
        sc=ai_add(sc,ai_code(p,can));
        if(type!=9&&damaging&&y){unsigned code=ai_type_against(p,ai,type,y,(int16_t)be16(mv+22));
            if(code==0x42)sc=ai_add(sc,ai_code(p,0x3F));
            if(code==0x43)sc=ai_add(sc,ai_code(p,0x40));}
        /* What the Pokemon's part (with AI +0x14, else part 1) makes of each
         * of the move's up to three kinds (the data has none past 11). */
        {const unsigned part=ai[0x14]==1?x->part:1u;
            for(unsigned j=0;mv&&part<p->part_count&&j<3;++j)if(mv[MOVE_KINDS+j]&&mv[MOVE_KINDS+j]<PART_ROW)
                sc=ai_add_scaled(sc,p->bytes[p->part_at+part*PART_ROW+mv[MOVE_KINDS+j]],ai_code(p,0x41));}
        if(type!=9)for(unsigned j=0;j<2;++j){unsigned t=ai[0x20+2*j];
            if(t!=9&&type==t)sc=ai_add_scaled(sc,ai[0x21+2*j],ai_code(p,0x42));}
        /* The same of the trainer's own two kinds. */
        for(unsigned j=0;mv&&j<6;++j){const unsigned kind=ai[0x24+2*(j%2)];
            if(kind&&mv[MOVE_KINDS+j/2]==kind)sc=ai_add_scaled(sc,ai[0x25+2*(j%2)],ai_code(p,0x43));}
        if(damaging){
            if(max_dmg<=dmg[k])sc=ai_add(sc,ai_code(p,0x44));
            if(diff[k]<0)sc=ai_add(sc,ai_code(p,0x45));
            if(diff[k]<=0)sc=ai_add(sc,ai_code(p,0x46));
            if(diff[k]<=0&&max_metric<=metric[k])sc=ai_add(sc,ai_code(p,0x47));
        }
        /* 0x48, a move of kind 2 with little HP left, is worth 0. fn_802392A8:
         * accurate enough (Swift, Vital Throw, Thunder in rain: 100). */
        if(mv&&(eff==E_ALWAYS_HIT||eff==E_VITAL_THROW||(eff==E_THUNDER&&weather_now(b,1)==W_RAIN)?100u:mv[4])>=ai[0x16])sc=ai_add(sc,ai_code(p,0x49));
        if(mv&&mv[3]==4&&y){unsigned two=0;for(unsigned i=0;i<b->active_count;++i)two+=alive(b,(target/2)*2+i)!=0;
            if(two>=2)sc=ai_add(sc,ai_code(p,0x4A));}
        /* fn_80238060: little PP left; fn_80239154: a move with a risk. */
        if(x->pp_max[slots[k]]&&x->pp[slots[k]]*100u/x->pp_max[slots[k]]<=ai[0x18])sc=ai_add(sc,ai_code(p,0x4B));
        if(mv&&ai[0x17]==1&&mv[MOVE_RISK]==1)sc=ai_add(sc,ai_code(p,0x4C));
        if(jit>=0){unsigned r;if(!ai_draw(b,0,&r))return 0;
            sc=ai_add(sc,(int32_t)((r&0xFFFFu)%(2u*(unsigned)jit+1u))-(int32_t)jit);}
        scores[k]=sc;}
    return 1;
}
/* fightTrainerAiGetValueAryMaxBanme with random ties: -1 when every value
 * is under -200. */
static int ai_argmax(C3GeneralBattle *b,const int32_t *v,unsigned n,int *out)
{
    int32_t best=-200;unsigned ties=0,r;int first=-1;
    for(unsigned i=0;i<n;++i){if(v[i]<-200)continue;if(first<0||v[i]>best){best=v[i];first=(int)i;ties=1;}else if(v[i]==best)++ties;}
    if(first<0){*out=-1;return 1;}
    if(ties==1){*out=first;return 1;}
    if(!ai_draw(b,0,&r))return 0;
    r=(r&0xFFFFu)%ties;
    for(unsigned i=0;i<n;++i)if(v[i]==best&&!r--){*out=(int)i;return 1;}
    *out=first;return 1;
}
/* fn_8023C530: the move in that slot is not refused against the target. Its
 * worth (+0x13) and damage (+0xE) are not asked for, nor the draws they take. */
static int ai_can_hit(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,unsigned target,unsigned slot)
{
    const uint8_t one=(uint8_t)slot;int32_t sc[4];unsigned no=0;uint8_t only[AI_ROW];
    memcpy(only,ai,sizeof only);only[0x13]=only[0xE]=0;
    return ai[0x15]!=1||(ai_scores(b,p,only,pos,target,0,&one,1,-1,sc,&no)&&!no);
}
#define MOVE_HIDDEN_POWER 237u
/* fn_80236584 over a list: which of these moves can be picked, as slots in
 * the list's order. Hidden Power only as a Fire move. */
static unsigned ai_knows(const C3BattlePack *p,const C3GeneralMon *x,const uint8_t *slots,unsigned n,const uint16_t *list,unsigned size,uint8_t out[11])
{
    unsigned m=0;
    for(unsigned i=0;i<size;++i)for(unsigned k=0;k<n;++k){uint8_t row[56];const uint8_t *mv;
        if(x->moves[slots[k]]!=list[i])continue;
        mv=mon_row(p,x,list[i],row);
        if(list[i]!=MOVE_HIDDEN_POWER||(mv&&mv[2]==10))out[m++]=slots[k];
        break;}
    return m;
}
/* fn_8023B498 to :366: a move of the user's that does its partner good.
 * Fire into Flash Fire not yet lit; a status for Guts or Marvel Scale;
 * Skill Swap to take Truant off it, or Huge or Pure Power from (key 2) or to
 * (key 3) it; Swagger on one that cannot be confused, or cures itself, and
 * is not raised yet; Psych Up on one that is while the user is not.
 * 1 with the slot in *slot, 0 none, -1 an RNG failure. */
static int ai_aid(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,const uint8_t *slots,unsigned n,unsigned *slot)
{
    static const uint16_t fire[11]={52,83,172,53,126,299,7,315,307,221,MOVE_HIDDEN_POWER},ail[4]={92,261,77,139},swap=285,swagger=207,psych=244;
    if(b->active_count<2||!alive(b,pos^1u))return 0;
    const C3GeneralMon *x=at(b,pos),*o=at(b,pos^1u);
    const unsigned ab=ai[0xC]==1?o->ability:0u,mine=ai[0xC]==1?x->ability:0u,key=ai[4]==1?o->key_player:0u,berry=live_item(o);
    uint8_t can[11];unsigned m=0,r;
    if(ab==AB_FLASH_FIRE&&!(ai[5]==1&&o->flash_fire))m=ai_knows(p,x,slots,n,fire,11,can);
    if((ab==AB_GUTS||ab==AB_MARVEL_SCALE)&&!(ai[5]==1&&o->status))m=ai_knows(p,x,slots,n,ail,4,can);
    if(m){if(!ai_draw(b,0,&r))return -1;*slot=can[r%m];return 1;}
    if(ab==AB_TRUANT||(key==2&&(ab==AB_HUGE_POWER||ab==AB_PURE_POWER))||(key==3&&(mine==AB_HUGE_POWER||mine==AB_PURE_POWER)))m=ai_knows(p,x,slots,n,&swap,1,can);
    if(!m&&!ai_risen(ai,o)&&(ab==AB_OWN_TEMPO||berry==ITEM_PERSIM_BERRY||berry==ITEM_LUM_BERRY))m=ai_knows(p,x,slots,n,&swagger,1,can);
    if(!m&&ai_risen(ai,o)&&!ai_risen(ai,x))m=ai_knows(p,x,slots,n,&psych,1,can);
    if(m)*slot=can[0];
    return m!=0;
}
/* The rest of it: which foe to attack, by what the moves would do to it and
 * its worth. 0x34 to 0x36 (the least HP, the lowest level, the hardest
 * hitter) and 0x38 (the partner's target) are worth 0. A move that strikes
 * more than one counts once for every foe out. -1 none, -2 an RNG failure. */
static int ai_aim(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,const uint8_t *slots,unsigned n,const unsigned foes[2],unsigned nf)
{
    const C3GeneralMon *x=at(b,pos);
    uint32_t hurt[2]={0},worth[2]={0},most=0,top=0;int hits[2]={0},fells[2]={0},best;int32_t v[2]={0};
    for(unsigned i=0;i<nf;++i){const C3GeneralMon *y=at(b,foes[i]);const uint8_t *sp=species_row(p,y->species);
        for(unsigned j=0;sp&&j<6;++j)worth[i]+=be16(sp+0x84+2*j);
        worth[i]*=y->level;
        for(unsigned k=0;k<n;++k){const uint16_t id=x->moves[slots[k]];uint8_t row[56];const uint8_t *mv=mon_row(p,x,id,row);
            const int hit=ai_can_hit(b,p,ai,pos,foes[i],slots[k]);hits[i]|=hit;
            if(!ai_attack(mv)||ai[0xE]!=1)continue;
            const uint32_t d=ai_damage(b,p,pos,foes[i],id,ai[5]==1),all=d*(mv[3]==2||mv[3]==4||mv[3]==6?nf:1u);
            if(hurt[i]<all)hurt[i]=all;
            fells[i]|=hit&&y->hp<d;}
        if(most<hurt[i])most=hurt[i];
        if(top<worth[i])top=worth[i];}
    for(unsigned i=0;i<nf;++i){unsigned r;
        if(most<=hurt[i])v[i]=ai_add(v[i],ai_code(p,0x37));
        if(top<=worth[i])v[i]=ai_add(v[i],ai_code(p,0x39));
        if(!hits[i])v[i]=ai_add(v[i],ai_code(p,0x3A));
        if(fells[i])v[i]=ai_add(v[i],ai_code(p,0x3B));
        if(!ai_draw(b,0,&r))return -2;
        v[i]=ai_add(v[i],(int32_t)((r&0xFFFFu)%(2u*ai[0x19]+1u))-(int32_t)ai[0x19]);}
    return ai_argmax(b,v,nf,&best)?best:-2;
}
/* fn_8023A308 for one Pokemon. */
static int ai_pick_move(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,uint16_t mate,C3GeneralCommand *c)
{
    uint8_t slots[4];unsigned n=ai_moves(b,p,pos,slots),foes[2],nf=ai_foes(b,pos,foes),r,target;
    c->kind=0;c->slot=4;c->target=nf?(uint8_t)foes[0]:(uint8_t)(2-2*(pos/2));
    if(!n||!nf)return 1;   /* Struggle */
    if(ai[0x11]==1){if(!ai_draw(b,0,&r))return 0;target=foes[(r&0xFFFFu)%nf];}
    else{const int aid=ai_aid(b,p,ai,pos,slots,n,&r);int best;
        if(aid<0)return 0;
        if(aid){c->slot=(uint8_t)r;c->target=(uint8_t)(pos^1u);return 1;}
        if((best=ai_aim(b,p,ai,pos,slots,n,foes,nf))==-2)return 0;
        if(best<0)return 1;
        target=foes[best];}
    int k;
    if(ai[0x12]==1){if(!ai_draw(b,0,&r))return 0;k=(int)((r&0xFFFFu)%n);}
    else{
        int32_t sc[4];if(!ai_scores(b,p,ai,pos,target,mate,slots,n,ai[0x19],sc,NULL))return 0;
        if(!ai_argmax(b,sc,n,&k))return 0;
        if(k<0)return 1;
    }
    c->slot=slots[k];c->target=(uint8_t)target;return 1;
}
/* fightTrainerAiSelectIrekaeDasuFightPokemon (0x8024E690): which reserve
 * Pokemon an AI trainer sends in, both after a faint and for a switch
 * (fightTrainerAiSelectFightActionIrekae). The candidates are the side's
 * healthy Pokemon that are not out (fn_801F87CC, party order). With
 * PokemonSelectRandomFlag (AI +0) one draw picks one; with
 * PokemonDataOrderOutFlag (AI +2) the lowest trainer data entry (party
 * order) goes. Otherwise each candidate is scored with the AI value codes
 * (pack, fightTrainerAiAddValue's +-200 clamp):
 *   0x1A/0x1B/0x1C its KeyPlayerFlag 1/2/3 (record +5) when AI +4 is set;
 *   0x1D (scaled by AI +0x21/+0x23) each of the AI's preferred types it has;
 *   0x1E HP at or under AI +0xD percent; 0x1F no usable move can hit an
 *   opponent out (fn_8023C530); 0x21 the highest Speed stat; 0x20 the best
 *   defensive type score (fn_802389D4: fn_8010C54C mode 0 over its types,
 *   +10 per attacking type resisted or blocked, -10 per weakness);
 *   0x22 per opponent out and per damaging move of its own that is super
 *   effective on it; 0x23 per opponent out and per damaging move of the
 *   opponent's that is super effective on it; 0x24 (PokemonSelectWeakPoint,
 *   AI +1) per type it is weak to that an ally already out is weak to too;
 *   0x25/0x26 (fightTrainerAiGetFightPokemonIrekaeDasuTokuseiAddsubDataId)
 *   Intimidate with an opponent at full HP, or Trace with an opponent whose
 *   ability is none of {1,2,0x23,0x24,0x2D,0x32,0x35,0x36,0x3B,0x46};
 *   then the jitter draw % (2*AI +0x19 + 1) - AI +0x19, and
 *   fightTrainerAiGetValueAryMaxBanme picks (ties: one draw).
 * Type checks need ZokuseiCheckFlag (AI +0xB) and ability checks
 * TokuseiCheckFlag (AI +0xC), as in the original (fn_80238E30, fn_80239058,
 * fn_80238B0C with Levitate/Wonder Guard). Not modelled: the Baton Pass
 * branch (move 0xE2 is not in the port), the weather codes 0x27-0x2C (no
 * weather: fn_80235B04 is 0), and the per-move hit functions fn_8023C530
 * calls when WazaHitFlag (AI +0x15) is set: a damaging move then hits unless
 * the type chart blocks it, a status move always. When every value is under
 * -200 the original returns -1; here the first candidate goes, so a fainted
 * slot is never left empty while the trainer has Pokemon. */
static unsigned type_code(const C3BattlePack *p,unsigned attack,unsigned defend)
{return attack<18&&defend<18?be16(p->bytes+p->types_at+attack*TYPE_ROW+8+defend*2):0x3f;}
/* fn_80238B0C, fn_8023793C: a move type against a Pokemon, as the AI sees it:
 * 0x43 no effect, 0x42 resisted, 0x41 super effective, 0x3F otherwise, for
 * the typeless 9 and for types it does not know. */
static unsigned ai_type_against(const C3BattlePack *p,const uint8_t *ai,unsigned type,const C3GeneralMon *d,int power)
{
    unsigned weak=0,resist=0,n=0,result=0x3f;int none=0;
    const int ghost=ai[5]==1&&ai[0xB]==1&&d->identified&&type<=1&&(d->types[0]==7||d->types[1]==7);
    if(type==9)return 0x3f;
    if(ai[0xC]==1&&d->ability==0x1A&&type==4)return 0x43;
    for(unsigned i=0;ai[0xB]==1&&i<2;++i){unsigned t=d->types[i];if(t==9)continue;++n;
        unsigned c=type_code(p,type,t);if(c==0x43&&!ghost)none=1;weak+=c==0x41;resist+=c==0x42;}
    if(!n)return 0x3f;
    if(none)return 0x43;
    if(weak!=resist)result=weak>resist?0x41:0x42;
    /* Foresight seen (+5): Normal and Fighting are plain against its Ghost. */
    if(ghost)result=0x3f;
    if(ai[0xC]==1&&d->ability==0x19&&result!=0x41&&power>0)return 0x43;
    return result;
}
static int ai_has_type(const uint8_t *ai,const C3GeneralMon *m,unsigned type)
{return ai[0xB]==1?(m->types[0]==type||m->types[1]==type):type==9;}
/* fn_802389D4 / fn_8010C54C mode 0. */
static int32_t ai_type_score(const C3BattlePack *p,const uint8_t *ai,const C3GeneralMon *m)
{
    int32_t v=0;
    for(unsigned k=0;ai[0xB]==1&&k<2;++k){unsigned t=m->types[k];if(t==9)continue;
        for(unsigned i=0;i<18;++i){if(i==9)continue;unsigned c=type_code(p,i,t);
            if(c==0x43||c==0x42)v+=10;else if(c==0x41)v-=10;}}
    return v;
}
static unsigned mon_moves(const C3BattlePack *p,const C3GeneralMon *m,uint16_t ids[4])
{unsigned n=0;for(unsigned k=0;k<4;++k)if(m->moves[k]&&m->pp[k]&&m->moves[k]!=C3_SHADOW_HIDDEN_MOVE&&m->moves[k]!=0x163&&move_row(p,m->moves[k]))ids[n++]=m->moves[k];return n;}
/* The same for one of the reserve, as if it had just come out at pos: any of
 * its moves against any foe out. */
static int ai_reserve_hits(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,unsigned i)
{
    C3GeneralMon *m=&b->party[pos/2u][i];const uint8_t fresh=m->fresh,was=b->active[pos/2u][pos%2u];unsigned foes[2];int hit=0;
    const unsigned nf=ai_foes(b,pos,foes);
    b->active[pos/2u][pos%2u]=(uint8_t)i;m->fresh=1;
    for(unsigned f=0;f<nf&&!hit;++f)for(unsigned k=0;k<4&&!hit;++k)
        if(m->moves[k]&&m->pp[k]&&m->moves[k]!=C3_SHADOW_HIDDEN_MOVE&&m->moves[k]!=0x163&&move_row(p,m->moves[k]))hit=ai_can_hit(b,p,ai,pos,foes[f],k);
    b->active[pos/2u][pos%2u]=was;m->fresh=fresh;
    return hit;
}
/* pass: for Baton Pass the trainer takes one draw among the first of these
 * groups with anyone in it (key player kind, part; 255 any, 0x8027A434),
 * with no scoring (fight_trainer_ai_irekae_parent.c:237). */
static int ai_select_dasu(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,const uint8_t reserved[C3_GB_PARTY],int pass)
{
    const unsigned s=pos/2u;   /* pos: the place to fill */
    uint8_t cand[C3_GB_PARTY];unsigned count=0,r;int32_t values[C3_GB_PARTY]={0};
    for(unsigned i=0;i<b->party_count[s];++i){int used=reserved&&reserved[i];
        for(unsigned a=0;a<b->active_count;++a)used|=b->active[s][a]==i;
        if(!used&&b->party[s][i].hp)cand[count++]=(uint8_t)i;}
    if(!count)return -1;
    const C3GeneralMon *foes[2],*allies[C3_GB_PARTY];unsigned nf=0,na=0;
    for(unsigned a=0;a<b->active_count;++a){uint8_t f=b->active[1-s][a],o=b->active[s][a];
        if(f!=NO_MON&&b->party[1-s][f].hp)foes[nf++]=&b->party[1-s][f];
        if(o!=NO_MON&&b->party[s][o].hp)allies[na++]=&b->party[s][o];}
    for(unsigned i=0;reserved&&i<b->party_count[s];++i)if(reserved[i]&&b->party[s][i].hp)allies[na++]=&b->party[s][i];
    if(ai[0]==1){if(!ai_draw(b,0,&r))return -2;return cand[(r&0xFFFFu)%count];}
    static const uint8_t groups[7][2]={{3,2},{3,255},{1,2},{1,255},{0,2},{0,255},{255,255}};
    for(unsigned g=0;pass&&g<7;++g){uint8_t in[C3_GB_PARTY];unsigned n=0;
        for(unsigned i=0;i<count;++i){const C3GeneralMon *m=&b->party[s][cand[i]];
            unsigned kind=ai[4]==1?m->key_player:0,part=ai[0x14]==1?m->part:1;
            if((groups[g][0]==255||groups[g][0]==kind)&&(groups[g][1]==255||groups[g][1]==part))in[n++]=cand[i];}
        if(n)return ai_draw(b,n,&r)?in[r]:-2;}
    uint32_t max_speed=0;int32_t max_score=-0xFFFF;
    for(unsigned i=0;i<count;++i){const C3GeneralMon *m=&b->party[s][cand[i]];int32_t t=ai_type_score(p,ai,m);
        if(max_speed<m->stats[5])max_speed=m->stats[5];
        if(max_score<t)max_score=t;}
    if(ai[2]==1)return cand[0];
    unsigned range=ai[0x19];
    for(unsigned i=0;i<count;++i){
        const C3GeneralMon *m=&b->party[s][cand[i]];uint16_t mine[4],theirs[4];unsigned n=mon_moves(p,m,mine);const int hit=ai_reserve_hits(b,p,ai,pos,cand[i]);
        int32_t v=values[i];unsigned kind=ai[4]==1?m->key_player:0;
        if(kind>=1&&kind<=3)v=ai_add(v,ai_code(p,0x19+kind));
        for(unsigned k=0;k<2;++k){unsigned t=ai[0x20+2*k];if(t!=9&&ai_has_type(ai,m,t))v=ai_add_scaled(v,ai[0x21+2*k],ai_code(p,0x1D));}
        if(m->max_hp&&(unsigned)m->hp*100u/m->max_hp<=ai[0xD])v=ai_add(v,ai_code(p,0x1E));
        if(!hit)v=ai_add(v,ai_code(p,0x1F));
        if(max_speed<=m->stats[5])v=ai_add(v,ai_code(p,0x21));
        if(max_score<=ai_type_score(p,ai,m))v=ai_add(v,ai_code(p,0x20));
        for(unsigned f=0;f<nf;++f)for(unsigned k=0;k<n;++k){uint8_t row[56];const uint8_t *mv=mon_row(p,m,mine[k],row);unsigned t=ai_move_type(ai,mine[k],mv);
            if(t==9||!be16(mv+22))continue;
            if(ai_type_against(p,ai,t,foes[f],(int16_t)be16(mv+22))==0x41)v=ai_add(v,ai_code(p,0x22));}
        for(unsigned f=0;f<nf;++f){unsigned fn=mon_moves(p,foes[f],theirs);
            for(unsigned k=0;k<fn;++k){uint8_t row[56];const uint8_t *mv=mon_row(p,foes[f],theirs[k],row);unsigned t=ai_move_type(ai,theirs[k],mv);
                if(t==9||!be16(mv+22))continue;
                if(ai_type_against(p,ai,t,m,(int16_t)be16(mv+22))==0x41)v=ai_add(v,ai_code(p,0x23));}}
        if(ai[1]==1)for(unsigned t=0;t<18;++t){if(t==9||ai_type_against(p,ai,t,m,1)!=0x41)continue;
            for(unsigned q=0;q<na;++q)if(ai_type_against(p,ai,t,allies[q],1)==0x41)v=ai_add(v,ai_code(p,0x24));}
        {   /* fightTrainerAiGetFightPokemonIrekaeDasuTokuseiAddsubDataId */
            static const uint8_t trace_ok[10]={0x01,0x02,0x23,0x24,0x2D,0x32,0x35,0x36,0x3B,0x46};
            unsigned code=0,ab=ai[0xC]==1?m->ability:0;
            if(ab==0x16)for(unsigned f=0;f<nf&&!code;++f)if(foes[f]->hp>=foes[f]->max_hp)code=0x25;
            if(!code&&ab==0x24)for(unsigned f=0;f<nf&&!code;++f){int found=0;unsigned fab=ai[0xC]==1?foes[f]->ability:0;
                for(unsigned j=0;j<10;++j)found|=fab==trace_ok[j];
                if(!found)code=0x26;}
            if(code)v=ai_add(v,ai_code(p,code));
        }
        if(!ai_draw(b,0,&r))return -2;
        v=ai_add(v,(int32_t)((r&0xFFFFu)%(2u*range+1u))-(int32_t)range);
        values[i]=v;
    }
    int best;
    if(!ai_argmax(b,values,count,&best))return -2;
    return cand[best<0?0:best];
}
/* fightTrainerAiGetFightOutPokemonIrekaeJoutaiBadJoutaiAddsbuDataId: the
 * code of the first of these it suffers from that the AI sees, 0 for none.
 * A Perish Song counts only while its HP is not low. (0xD, Nightmare, is
 * not in the port.) */
static unsigned ai_leaving(const uint8_t *ai,const C3GeneralMon *m,int low)
{
    if(ai[5]!=1)return 0;
    return m->confusion?0x9u:m->love?0xAu:m->perish&&!low?0xBu:m->bound_turns?0xCu:m->cursed?0xEu:m->identified?0xFu:
           m->tormented?0x10u:m->seeded_by?0x11u:m->locked_by?0x12u:m->yawn?0x13u:m->imprison?0x14u:m->grudge?0x15u:
           m->disable_turns?0x16u:m->encore_turns?0x17u:m->taunt?0x18u:0u;
}
/* fightTrainerAiGetFightPokemonIrekaeModosuValue: what speaks for taking it
 * back. A key Pokemon (1), low HP (2, a key one 3), its stages raised (4)
 * or lowered (5) enough; no usable move that is not refused by every foe
 * (6; one out of reach counts as hit), one that would knock a foe out (7);
 * what it suffers from. Code 8 (a foe out of a better species while its HP
 * is low) is worth 0 in the original and left out. Above 0, fightTrainerAiSelectIrekaeDasuFightPokemon picks the Pokemon to
 * switch in (ai_select_dasu). Returns -1 on an RNG failure. */
static int ai_switch(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,
                     const uint8_t reserved[C3_GB_PARTY],C3GeneralCommand *c)
{
    uint8_t slots[4];unsigned n=ai_moves(b,p,pos,slots),foes[2],nf=ai_foes(b,pos,foes);
    C3GeneralMon *x=at(b,pos);int hittable=0,faster=0,sum=0;int32_t value=0;
    const int key=ai[4]==1&&x->key_player,low=x->max_hp&&(unsigned)x->hp*100u/x->max_hp<=ai[0xD];
    /* A Pokemon that can't leave stays: the real check (exact_80233DB0.c:477),
     * whether or not this trainer has seen the ability (#120). */
    if(kept_in(b,pos,NULL))return 0;
    for(unsigned i=0;i<nf;++i)for(unsigned k=0;k<n;++k){uint16_t id=x->moves[slots[k]];uint8_t row[56];const uint8_t *mv=mon_row(p,x,id,row);
        if(id==C3_SHADOW_HIDDEN_MOVE)continue;
        const int hit=ai_can_hit(b,p,ai,pos,foes[i],slots[k]);
        if(hit||(ai[5]==1&&at(b,foes[i])->vanish))hittable=1;
        if(!hit||!ai_attack(mv)||ai[0xE]!=1)continue;
        if(at(b,foes[i])->hp<ai_damage(b,p,pos,foes[i],id,ai[5]==1))faster=1;}
    for(unsigned k=0;k<7;++k)sum+=6+x->stages[k];
    if(key)value=ai_add(value,ai_code(p,1));
    if(!low)value=ai_add(value,ai_code(p,2));else if(key)value=ai_add(value,ai_code(p,3));
    if(ai_risen(ai,x))value=ai_add(value,ai_code(p,4));
    if(sum<=ai[0x10])value=ai_add(value,ai_code(p,5));
    if(!hittable)value=ai_add(value,ai_code(p,6));
    if(faster)value=ai_add(value,ai_code(p,7));
    {const unsigned code=ai_leaving(ai,x,low);if(code)value=ai_add(value,ai_code(p,code));}
    if(value<=0)return 0;
    int pick=ai_select_dasu(b,p,ai,pos,reserved,0);
    if(pick==-2)return -1;
    if(pick<0)return 0;
    c->kind=1;c->slot=(uint8_t)pick;c->target=0;return 1;
}
/* fightTrainerAiSelectFightActionItem (0x802502EC) for one Pokemon. Each
 * item that would do something is worth: 0x2E HP (or a Full Restore) with
 * its HP at AI +0xD percent or under, 0x2F a cure (or a Full Restore) when
 * it is ill, neither for a Shadow Pokemon; 0x30 a stage up while it is not
 * raised enough; 0x31 a Dire Hit for part 2. A Guard Spec's 0x32 and the
 * key Pokemon's 0x33 can never be reached there. With one worth something
 * the best is drawn for (ties: one draw), but the item taken is the first
 * worth more than 0. What the partner uses this turn is not there. */
static int item_helps(const C3GeneralMon *x,const C3GeneralBagItem *e);
static unsigned item_type(const C3GeneralBagItem *e);
static int ai_item(C3GeneralBattle *b,const C3BattlePack *p,const uint8_t *ai,unsigned pos,const C3GeneralCommand *mate,C3GeneralCommand *c)
{
    const C3GeneralMon *x=at(b,pos);const C3GeneralBagItem *bag=b->trainer_bag[pos/2u];
    int32_t v[C3_GB_TRAINER_BAG]={0};unsigned slots[C3_GB_TRAINER_BAG],n=0,k=0;int best;
    for(unsigned i=0;i<C3_GB_TRAINER_BAG;++i)if(bag[i].item&&bag[i].count>(unsigned)(mate&&mate->slot==i))slots[n++]=i;
    for(unsigned i=0;i<n;++i){const C3GeneralBagItem *e=&bag[slots[i]];const unsigned type=item_type(e);
        if(type==7||!item_helps(x,e))continue;
        if(type<=2&&!x->shadow&&x->hp*100u/x->max_hp<=ai[0xD])v[i]=ai_add(v[i],ai_code(p,0x2E));
        if((type==1||type==3)&&!x->shadow&&ai[5]==1&&x->status)v[i]=ai_add(v[i],ai_code(p,0x2F));
        if(type==5&&!ai_risen(ai,x))v[i]=ai_add(v[i],ai_code(p,0x30));
        if(type==4&&ai[0x14]==1&&x->part==2)v[i]=ai_add(v[i],ai_code(p,0x31));}
    while(k<n&&v[k]<=0)++k;
    if(k==n)return 0;
    if(!ai_argmax(b,v,n,&best))return -1;
    c->kind=4;c->slot=(uint8_t)slots[k];c->target=b->active[pos/2u][pos%2u];return 1;
}
/* fn_802342CC for side s: fills cmd[s*2 + a] for its live positions.
 * Returns 0 on an RNG failure, -1 when the side has no AI row. */
static int order_actors(C3GeneralBattle *b,const C3BattlePack *p,const C3GeneralCommand *cmd,int use_pri,uint8_t ary[4]);
static int ai_side(C3GeneralBattle *b,const C3BattlePack *p,unsigned s,C3GeneralCommand cmd[4])
{
    const uint8_t *ai=ai_row(b,p,s);unsigned r;uint8_t done[4]={0};
    if(!ai)return -1;
    if(!ai_draw(b,0,&r))return 0;
    if(ai[7]>(r&0xFFFFu)%100u){
        uint8_t reserved[C3_GB_PARTY]={0}; /* fightTrainerCheckCanIrekae 3: already a switch target */
        for(unsigned a=0;a<b->active_count;++a){unsigned pos=s*2+a;int sw;
            if(!alive(b,pos))continue;
            if((sw=ai_switch(b,p,ai,pos,reserved,&cmd[pos]))<0)return 0;
            if(sw){done[pos]=1;reserved[cmd[pos].slot]=1;}}}
    if(b->info.use_item){
        if(!ai_draw(b,0,&r))return 0;
        if(ai[8]>(r&0xFFFFu)%100u)for(unsigned a=0;a<b->active_count;++a){const unsigned pos=s*2+a;const C3GeneralMon *m=at(b,pos);int used;
            if(!alive(b,pos)||done[pos]||m->charge||m->bide||m->rampage||m->recharge)continue;   /* it has its action already */
            if((used=ai_item(b,p,ai,pos,done[pos^1u]==2?&cmd[pos^1u]:NULL,&cmd[pos]))<0)return 0;
            if(used)done[pos]=2;}}
    if(!ai_draw(b,0,&r))return 0;                     /* combo roll: fn_8024E534 returns 0 */
    uint8_t ary[4];uint16_t mate=0;   /* what the faster of the two chose */
    if(!order_actors(b,p,NULL,0,ary))return 0;
    for(unsigned k=0;k<4;++k){unsigned pos=ary[k];
        if(pos>=4||pos/2!=s||done[pos])continue;
        if(!ai_pick_move(b,p,ai,pos,done[pos^1u]==1?MATE_LEAVES:mate,&cmd[pos]))return 0;
        /* One bound to an earlier move does not use what it chose here. */
        const C3GeneralMon *m=at(b,pos);
        mate=m->charge||m->bide||m->rampage||m->recharge?0u:cmd[pos].slot<4?m->moves[cmd[pos].slot]:STRUGGLE;}
    return 1;
}

/* ---- snagging ------------------------------------------------------------ */

static const char *const ball_name[13]={"","MASTER BALL","ULTRA BALL","GREAT BALL","POKE BALL",
    "SAFARI BALL","NET BALL","DIVE BALL","NEST BALL","REPEAT BALL","TIMER BALL","LUXURY BALL","PREMIER BALL"};
const char *c3_general_ball_name(unsigned ball){return ball>=1&&ball<=12?ball_name[ball]:"";}
static int snag_allowed(C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,unsigned ball,unsigned target)
{
    C3ShadowInfo sh;const C3GeneralMon *y=target<4?cat(b,target):NULL;
    return !b->link&&b->snag&&pos/2==0&&target/2==1&&ball>=1&&ball<=12&&b->balls[ball]&&
           y&&y->hp&&y->shadow&&c3_battle_pack_shadow(p,y->shadow,&sh);
}
int c3_general_battle_can_snag(const C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,unsigned ball,unsigned target)
{return b&&p&&b->magic==MAGIC&&pos<4&&alive((C3GeneralBattle *)b,pos)&&snag_allowed((C3GeneralBattle *)b,p,pos,ball,target);}
static uint32_t isqrt(uint32_t v){uint32_t r=0;while((r+1u)*(r+1u)<=v)++r;return r;}
/* fn_80213A78 (fightActionHokaku's catch): the Shadow table's catch rate,
 * the ball multiplier in tenths, the HP factor, x2 asleep or frozen, x1.5
 * poisoned, paralysed or burnt; 255 or more (or the Master Ball, or
 * encounter 0x11) is a catch, else four shake checks against
 * 0xFFFF0 / sqrt(sqrt(0xFF0000 / odds)) with the battle RNG. */
static int throw_ball(C3GeneralBattle *b,const C3BattlePack *p,unsigned a,C3GeneralCommand c)
{
    static const char *const broke[4]={"Oh, no! The POKEMON broke free!","Aww! It appeared to be caught!",
        "Aargh! Almost had it!","Shoot! It was so close, too!"};
    unsigned ball=c.slot,t=c.target,shakes=0;C3ShadowInfo sh;
    if(ball<1||ball>12)return 0;
    if(!b->balls[ball])return say(b,C3_GB_EVENT_MESSAGE,a,255,0,"There are no %ss left!",ball_name[ball]);
    --b->balls[ball];++b->balls_used[ball];
    say(b,C3_GB_EVENT_MESSAGE,a,t,0,"You threw a %s!",ball_name[ball]);
    C3GeneralMon *y=t<4?at(b,t):NULL;
    if(!y||!y->hp||!y->shadow||!c3_battle_pack_shadow(p,y->shadow,&sh))return say(b,C3_GB_EVENT_MESSAGE,a,t,0,"But there was no target...");
    if(ball==1||b->encounter==0x11)shakes=4;
    else{
        unsigned mult=10;
        switch(ball){
        case 2:mult=20;break;
        case 3:mult=15;break;
        case 6:mult=y->types[0]==11||y->types[1]==11||y->types[0]==6||y->types[1]==6?30:10;break;
        case 8:mult=y->level<40?(40u-y->level<10u?10u:40u-y->level):10u;break;
        case 10:mult=b->turn+9u>40u?40u:b->turn+9u;break; /* turns already taken + 10 */
        default:break; /* Dive needs the battle floor's water status; Repeat a Shadow already snagged */
        }
        uint32_t mx=y->max_hp?y->max_hp:1u,hp=y->hp;
        uint32_t odds=(uint32_t)sh.catch_rate*mult/10u*(mx*3u-hp*2u)/(mx*3u);
        if(y->status==C3_GB_SLEEP||y->status==C3_GB_FREEZE)odds*=2u;
        else if(y->status)odds=odds*15u/10u;
        if(odds>=255u)shakes=4;
        else if(odds){
            uint32_t q=isqrt(isqrt(0xff0000u/odds)),limit=q?0xffff0u/q:0xffffu;
            while(shakes<4){uint16_t v;if(!c3_battle_rng_next16(&b->rng,&v))return 0;if(v>=limit)break;++shakes;}
        }
    }
    if(shakes<4)return say(b,C3_GB_EVENT_MESSAGE,a,t,0,"%s",broke[shakes]);
    unsigned index=b->active[t/2][t%2];
    b->caught_hp[index]=y->hp;
    y->ball=(uint8_t)ball;y->hp=0;y->participated=0;b->caught[index]=(uint8_t)ball;unmet(b,t);
    return say(b,C3_GB_EVENT_FAINT,t,t,0,"Gotcha! %s was snagged!",y->name);
}

/* ---- the bag ------------------------------------------------------------- */

/* The item row's battleUseFunc (ItemDataBios +0x20, main.dol 0x80363CE8
 * rows): fn_80023B9C medicine on a party Pokemon, fn_80023968 PP restore
 * (a move with itemParamGetPPSelectFlag), fn_8002217C X items / Dire Hit /
 * Guard Spec on the Pokemon choosing, fn_80023DA8 message 0x44C6 only,
 * fn_80021B14 the Enigma Berry; 0 none. Balls (fn_80022050) are balls[]. */
uint8_t c3_general_bag_use_class(uint32_t f)
{
    switch(f){
    case 0x80023B9Cu:return C3_GB_USE_MEDICINE;
    case 0x80023968u:return C3_GB_USE_PP;
    case 0x8002217Cu:return C3_GB_USE_BATTLE;
    case 0:return C3_GB_USE_NONE;
    default:return C3_GB_USE_REFUSED;
    }
}
int c3_general_bag_item_selects_move(const C3GeneralBagItem *e){return e&&(e->param[4]>>5&1u);}
/* What fn_80144574 did to the Pokemon (its ItemUsePokemonLog types). */
enum { IL_SLEEP=1u<<0, IL_POISON=1u<<1, IL_BURN=1u<<2, IL_FREEZE=1u<<3, IL_PARALYSIS=1u<<4,
       IL_CONFUSION=1u<<5, IL_REVIVE=1u<<6, IL_HP=1u<<7, IL_PP=1u<<8, IL_STAGE=1u<<9, IL_CRITICAL=1u<<10,
       IL_LOVE=1u<<11, IL_GUARD=1u<<12 };
typedef struct { unsigned mask, hp; int8_t stage[7]; } ItemLog;
/* fn_80144574 for the effects a battle item has (itemParamGet* layout):
 * +0 bits 1-4 Attack up, bit 5 Dire Hit, bit 7 infatuation; +1 Defense
 * (high) / Speed (low) up; +2 accuracy (high) / Sp. Atk (low) up; +3 cures
 * bit 0 confusion, 1 paralysis, 2 freeze, 3 burn, 4 poison, 5 sleep, bit 7
 * Guard Spec; +4 bit 5 PP-selective, bit 6 Revive; +10 HP (255 all, 254
 * half; Revive only on a fainted Pokemon, the rest only on a living one);
 * +11 PP for the chosen move or all four (not Struggle or Shadow Rush).
 * Stages rise only on a Pokemon that is out, to +6. Returns whether
 * anything changed. Dire Hit, infatuation and Guard Spec (the side's Mist,
 * `mist`, five turns) also need a Pokemon that is out. */
static int item_effect(C3GeneralMon *y,int out,uint8_t *mist,const C3GeneralBagItem *e,unsigned move,ItemLog *log)
{
    const uint8_t *q=e->param;
    memset(log,0,sizeof *log);
    if(out&&y->hp){
        if((q[0]&0x80)&&y->love){y->love=0;log->mask|=IL_LOVE;}
        if((q[0]&0x20)&&!y->focus_energy){y->focus_energy=1;log->mask|=IL_CRITICAL;}   /* joutai 0x0F, Focus Energy's */
        static const uint8_t stage_of[5]={0,1,4,5,2};
        unsigned boost[5]={q[0]>>1&15u,q[1]>>4,q[1]&15u,q[2]>>4,q[2]&15u};
        for(unsigned k=0;k<5;++k){int s=y->stages[stage_of[k]];
            if(!boost[k]||s>=6)continue;
            int next=s+(int)boost[k];if(next>6)next=6;
            log->stage[stage_of[k]]=(int8_t)(next-s);y->stages[stage_of[k]]=(int8_t)next;log->mask|=IL_STAGE;}
        if((q[3]&0x80)&&!*mist){*mist=5;log->mask|=IL_GUARD;}
    }
    if((q[3]&0x20)&&y->status==C3_GB_SLEEP){y->status=0;y->status_turns=0;log->mask|=IL_SLEEP;}
    if((q[3]&0x10)&&(y->status==C3_GB_POISON||y->status==C3_GB_TOXIC)){y->status=0;y->toxic_count=0;log->mask|=IL_POISON;}
    if((q[3]&0x08)&&y->status==C3_GB_BURN){y->status=0;log->mask|=IL_BURN;}
    if((q[3]&0x04)&&y->status==C3_GB_FREEZE){y->status=0;log->mask|=IL_FREEZE;}
    if((q[3]&0x02)&&y->status==C3_GB_PARALYSIS){y->status=0;log->mask|=IL_PARALYSIS;}
    if((q[3]&0x01)&&y->confusion){y->confusion=0;log->mask|=IL_CONFUSION;}
    {   unsigned boost=q[10];int revive=q[4]>>6&1u;
        if(boost&&y->hp<y->max_hp&&(y->hp==0)==revive){
            unsigned gain=boost==255?y->max_hp:boost==254?(y->max_hp/2u?y->max_hp/2u:1u):boost==253?0u:boost;
            unsigned next=y->hp+gain;if(next>y->max_hp)next=y->max_hp;
            if(next>y->hp){log->hp=next-y->hp;y->hp=(uint16_t)next;log->mask|=revive?IL_REVIVE:IL_HP;}
        }
    }
    if(q[11]){
        for(unsigned i=0;i<4;++i){
            if((q[4]&0x20)&&i!=move)continue;
            /* The slot itself takes it, under a move of Mimic's. */
            const int under=y->mimicked>>i&1u;
            uint8_t *pp=under?&y->own_pp[i]:&y->pp[i],max=under?y->own_pp_max[i]:y->pp_max[i];
            if(!y->moves[i]||y->moves[i]==STRUGGLE||y->moves[i]==SHADOW_RUSH||*pp>=max)continue;
            unsigned next=*pp+q[11];*pp=(uint8_t)(next>max?max:next);log->mask|=IL_PP;
        }
    }
    return log->mask!=0;
}
/* fightSeqGetItemType: 1 a Full Restore, 2 HP, 3 a cure, 4 a Dire Hit, 5 a
 * stage up, 6 a Guard Spec, 7 anything else. */
static unsigned item_type(const C3GeneralBagItem *e)
{
    const uint8_t *q=e->param;
    return e->item==19?1u:q[10]?2u:q[3]&0x3Fu?3u:q[0]&0x20u?4u:(q[0]&0x1Eu)||q[1]||q[2]?5u:q[3]&0x80u?6u:7u;
}
/* itemUse2PokemonSimulation: it would do something to a Pokemon that is out. */
static int item_helps(const C3GeneralMon *x,const C3GeneralBagItem *e)
{C3GeneralMon copy=*x;uint8_t mist=0;ItemLog log;return e->use!=C3_GB_USE_NONE&&item_effect(&copy,1,&mist,e,0,&log);}
/* fn_80211E18 for a trainer's item (scripts lbl_80375E24 by its type): "<title>
 * <name> used <item>!" (0x769C), its special on the Pokemon, then the HP
 * and 0x76B7 (a Full Restore's too), a cure's line (table 0x80279E30: the
 * ailment it had, for one that cures them all), 0x762C for a stage, 0x75F7
 * for a Dire Hit. The item is gone whatever it did. */
static int use_trainer_item(C3GeneralBattle *b,unsigned a,C3GeneralCommand c)
{
    static const char *const stat[7]={"ATTACK","DEFENSE","SP. ATK","SP. DEF","SPEED","accuracy","evasiveness"};
    static const struct{unsigned bit;const char *text;}cure[6]={{IL_SLEEP,"woke it from its sleep!"},{IL_POISON,"cured poison!"},{IL_BURN,"healed its burn!"},
        {IL_FREEZE,"defrosted it!"},{IL_PARALYSIS,"cured paralysis!"},{IL_CONFUSION,"snapped it out of its confusion!"}};
    const unsigned s=a>1u;C3GeneralMon *y=at(b,a);C3GeneralBagItem *e=c.slot<C3_GB_TRAINER_BAG?&b->trainer_bag[s][c.slot]:NULL;ItemLog log;
    if(!y||!e||!e->item||!e->count)return 1;
    const unsigned type=item_type(e);const uint32_t used=b->event_count+1u;
    if(!say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s %s\nused %s!",s?b->info.title:b->info.side0_title,s?b->info.trainer:b->info.side0_trainer,e->name))return 0;
    --e->count;++e->used;
    if(!item_effect(y,1,&b->mist[s],e,0,&log))return 1;
    if(type==5){unsigned k=0;while(k<6&&!log.stage[k])++k;
        if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"Using %s, the %s\nof %s %srose!",e->name,stat[k],who(b,a),log.stage[k]>1?"sharply ":""))return 0;
        if(used<b->event_count){b->events[used].special=1;b->events[used].stat=(int8_t)k;b->events[used].stat_delta=log.stage[k];}
        return 1;}
    if(type==4){if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s used\n%s to hustle!",who(b,a),e->name))return 0;
        if(used<b->event_count)b->events[used].special=0x1D;
        return 1;}
    if(!say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s",""))return 0;
    if(used<b->event_count)b->events[used].special=7;
    if(type<=2)return say(b,C3_GB_EVENT_HP,a,a,0,"%s's %s\nrestored health!",who(b,a),e->name);
    for(unsigned k=0;k<6;++k)if(log.mask&cure[k].bit)return say(b,C3_GB_EVENT_MESSAGE,a,a,0,"%s's %s\n%s",who(b,a),e->name,cure[k].text);
    return 1;
}
/* The battle position the hero's party member is out at, else 255. */
static unsigned hero_position(const C3GeneralBattle *b,unsigned party)
{for(unsigned a=0;a<b->active_count;++a)if(b->active[0][a]==party)return a;return NO_MON;}
C3GeneralItemCheck c3_general_battle_item_check(const C3GeneralBattle *cb,unsigned pos,unsigned bag,unsigned party,
                                                unsigned move,unsigned reserved)
{
    C3GeneralBattle *b=(C3GeneralBattle *)cb;
    if(!b||b->magic!=MAGIC||pos>=2||!alive(b,pos)||b->link||b->info.cpu_side0||bag>=b->bag_count||bag>=C3_GB_BAG)
        return C3_GB_ITEM_INVALID;
    if(!b->info.use_item)return C3_GB_ITEM_NOT_NOW;
    const C3GeneralBagItem *e=&b->bag[bag];
    if(e->count<=reserved)return C3_GB_ITEM_NONE_LEFT;
    if(e->use!=C3_GB_USE_MEDICINE&&e->use!=C3_GB_USE_PP&&e->use!=C3_GB_USE_BATTLE)return C3_GB_ITEM_CANT_USE;
    if(e->use==C3_GB_USE_BATTLE)party=b->active[0][pos];
    if(party>=b->party_count[0]||!b->party[0][party].species)return C3_GB_ITEM_INVALID;
    const C3GeneralMon *y=&b->party[0][party];
    /* fn_80121ADC(pokemon, 0x3E): a Pokemon in Hyper Mode takes no item. */
    if(y->hyper)return C3_GB_ITEM_HYPER;
    if(c3_general_bag_item_selects_move(e)&&(move>3||!y->moves[move]))return C3_GB_ITEM_NEED_MOVE;
    C3GeneralMon copy=*y;uint8_t mist=b->mist[0];ItemLog log;
    return item_effect(&copy,hero_position(b,party)!=NO_MON,&mist,e,move,&log)?C3_GB_ITEM_OK:C3_GB_ITEM_NO_EFFECT;
}
/* The hero's item. The original uses it in the bag as it is chosen, before
 * a trainer's AI chooses (gs_title.c fn_80021B14, fn_80023B9C), and says
 * there what it did; here "<hero> used <item>!" goes before that line. The
 * line: an X item's from lbl_80266D78 (Mist, accuracy, Sp. Atk, Defense,
 * Speed, Dire Hit, Attack), else fn_800216E8's from lbl_80266C7C, the first
 * of sleep, poison, burn, freeze, paralysis, confusion, infatuation,
 * Revive, HP, PP; a cure and a second effect of another group give 0x4201. */
static int use_bag_item(C3GeneralBattle *b,unsigned a,C3GeneralCommand c)
{
    if(c.slot>=b->bag_count)return 1;
    C3GeneralBagItem *e=&b->bag[c.slot];
    unsigned party=e->use==C3_GB_USE_BATTLE?b->active[0][a]:c.target&15u;
    if(!e->count||party>=b->party_count[0])return 1;
    C3GeneralMon *y=&b->party[0][party];
    const char *w=b->side_name[0][0]?b->side_name[0]:"Player";
    if(!say(b,C3_GB_EVENT_MESSAGE,a,255,0,"%s used %s %s!",w,strchr("AEIOU",e->name[0])?"an":"a",e->name))return 0;
    unsigned pos=hero_position(b,party);ItemLog log;C3GeneralMon before=*y;
    if(y->hyper||!item_effect(y,pos!=NO_MON,&b->mist[0],e,c.target>>4,&log)){
        *y=before;return say(b,C3_GB_EVENT_MESSAGE,a,255,0,"It's meaningless to use that item.");}
    --e->count;++e->used;
    if(log.mask&IL_GUARD)return say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"The allied team became shrouded\nin MIST!");
    if(log.mask&(IL_STAGE|IL_CRITICAL)){
        static const struct{uint8_t stat;const char *name;}rose[5]={{5,"ACCURACY"},{2,"SP. ATK"},{1,"DEFENSE"},{4,"SPEED"},{0,"ATTACK"}};
        unsigned k=0;while(k<4&&!log.stage[rose[k].stat])++k;
        if(k==4&&(log.mask&IL_CRITICAL))return say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s is getting pumped!",y->name);
        const unsigned first=b->event_count;
        if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's %s\nincreased!",y->name,rose[k].name))return 0;
        if(b->event_count>first){b->events[first].stat=(int8_t)rose[k].stat;b->events[first].stat_delta=log.stage[rose[k].stat];}
        return 1;
    }
    static const struct { unsigned bit; int group; const char *text; } line[10]={
        {IL_SLEEP,0," woke up."},{IL_POISON,1," was cured of its\npoisoning."},{IL_BURN,2,"'s burn was healed."},
        {IL_FREEZE,3," was thawed out."},{IL_PARALYSIS,4," was cured of\nparalysis."},
        {IL_CONFUSION,5," snapped out of its\nconfusion."},{IL_LOVE,6," got over its\ninfatuation."},{IL_REVIVE,-1," regained health."},
        {IL_HP,7," regained health\nby "},{IL_PP,-1,"PP was restored."}};
    unsigned k=0;
    while(k<10&&!(log.mask&line[k].bit))++k;
    if(k==10)return 1;
    const char *text=line[k].text;char by[32];
    if(line[k].bit==IL_HP){snprintf(by,sizeof by,"%s%u!",text,log.hp);text=by;}
    if(line[k].group>=0)for(unsigned j=k+1;j<10;++j)
        if((log.mask&line[j].bit)&&line[j].group>=0&&line[j].group!=line[k].group){text=" became healthy.";break;}
    /* An HP change on a Pokemon that is out moves its gauge. */
    int gauge=pos!=NO_MON&&(log.mask&(IL_HP|IL_REVIVE));
    return say(b,gauge?C3_GB_EVENT_HP:C3_GB_EVENT_MESSAGE,gauge?pos:a,gauge?pos:255,0,"%s%s",line[k].bit==IL_PP?"":y->name,text);
}

/* ---- turns --------------------------------------------------------------- */
int c3_general_battle_choose(C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,C3GeneralCommand *c)
{
    if(!b||!c||b->magic!=MAGIC||!alive(b,pos))return 0;
    {   /* the original trainer AI for an AI trainer's position */
        C3GeneralCommand all[4];memset(all,0,sizeof all);
        int r=ai_side(b,p,pos/2,all);
        if(r==0)return 0;
        if(r>0){*c=all[pos];return 1;}
    }
    uint8_t mask=c3_general_battle_legal_moves(b,p,pos);unsigned slots[4],n=0,r,foes[2],nf=0;
    for(unsigned i=0;i<4;++i)if(mask>>i&1u)slots[n++]=i;
    c->kind=0;c->slot=4;
    if(n){if(!roll(b,n,&r))return 0;c->slot=(uint8_t)slots[r];}
    unsigned foe=1-pos/2;
    for(unsigned i=0;i<b->active_count;++i)if(alive(b,foe*2+i))foes[nf++]=foe*2+i;
    if(!nf)return 0;
    if(!roll(b,nf,&r))return 0;
    c->target=(uint8_t)foes[r];return 1;
}
static int command_valid(C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,C3GeneralCommand c)
{
    if(!alive(b,pos))return 1;
    if(at(b,pos)->recharge)return 1;   /* its turn goes on recharging: no command is asked for (#106) */
    if(at(b,pos)->charge)return 1;     /* nor on a two-turn move's attack turn (#102) */
    if(at(b,pos)->rampage)return 1;    /* nor while a rampage holds it */
    if(at(b,pos)->bide)return 1;       /* nor while Bide stores energy */
    if(c.kind==1){
        unsigned s=pos/2;
        if(kept_in(b,pos,NULL))return 0;
        if(c.slot>=b->party_count[s]||!b->party[s][c.slot].hp)return 0;
        if(b->owner_split&&b->owner[s][c.slot]!=pos%2)return 0;
        for(unsigned a=0;a<b->active_count;++a)if(b->active[s][a]==c.slot)return 0;
        return 1;
    }
    if(c.kind==2)return snag_allowed(b,p,pos,c.slot,c.target);
    if(c.kind==3)return c3_general_battle_can_call(b,pos);
    if(c.kind==4)return c3_general_battle_item_check(b,pos,c.slot,c.target&15u,c.target>>4,0)==C3_GB_ITEM_OK;
    if(c.kind!=0||c.target>=4)return 0;
    uint8_t mask=c3_general_battle_legal_moves(b,p,pos);
    return c.slot==4?!mask:c.slot<4&&(mask>>c.slot&1u);
}
/* Pursuit at a chosen switch (BattleScript_ActionSwitch 0x8037889D: the
 * 0xBA loop, fn_802175A8; the hit, sub 0x80378902). After "come back", each
 * foe in field order (positions 0, 2, 1, 3) whose move command is Pursuit
 * at the switcher, not asleep or frozen, hits it while it is still out:
 * "used PURSUIT!", the PP, no accuracy or side-effect roll, the critical
 * roll and damage x2 (fightWaza 0x2C), the HP, then the critical and
 * effectiveness lines, a faint with its experience at once, the contact
 * abilities. That foe takes no other action this turn (status 0x112); no
 * last move is recorded. Faint replacements, Roar, Baton Pass, items, balls
 * and Call never trigger it. */
/* Switches all come before moves (action_bracket), so a pursuer has not
 * acted yet; each one has a single target. */
static int pursuer(const C3GeneralBattle *b,const C3GeneralCommand *cmd,unsigned pos,unsigned q)
{
    const C3GeneralMon *x;
    if(q%2u>=b->active_count||q/2u==pos/2u||!alive((C3GeneralBattle *)b,q))return 0;
    x=cat(b,q);
    if(cmd[q].kind!=0||cmd[q].slot>=4||x->moves[cmd[q].slot]!=MOVE_PURSUIT||cmd[q].target!=pos)return 0;
    /* Recharging, its command is zeroed (slot 0, target 0): no Pursuit. The
     * menu refuses any move but an Encore's. */
    if(x->recharge)return 0;
    /* fn_802175A8 asks Truant's off turn too, but not whether the ability
     * is still there. */
    if(x->loafing)return 0;
    return x->status!=C3_GB_SLEEP&&x->status!=C3_GB_FREEZE;
}
static int pursued(const C3GeneralBattle *b,const C3GeneralCommand *cmd,unsigned pos)
{for(unsigned k=0;k<4;++k)if(pursuer(b,cmd,pos,field_order[k]))return 1;return 0;}
static int pursue(C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,const C3GeneralCommand *cmd,uint8_t acted[4])
{
    const uint8_t *mv=move_row(p,MOVE_PURSUIT);char name[C3_GB_NAME];
    if(!mv)return 0;
    c3_battle_pack_move_name(p,MOVE_PURSUIT,name);
    for(unsigned k=0;k<4;++k){unsigned q=field_order[k];C3GeneralMon *x=at(b,q),*y=at(b,pos);
        if(!y||!y->hp)break;
        if(!pursuer(b,cmd,pos,q))continue;
        acted[q]=1;
        uint32_t told=b->event_count;
        if(!say(b,C3_GB_EVENT_MOVE,q,pos,MOVE_PURSUIT,"%s used %s!",who(b,q),name))return 0;
        spend_pp(x,cmd[q].slot);spend_more(x,cmd[q].slot,y->ability==AB_PRESSURE,0);
        uint32_t v=0;int critical=0,ok;unsigned num=1,den=1;
        if(wonder_guards(b,p,y,MOVE_PURSUIT,mv)){if(!wonder_line(b,q,pos))return 0;continue;}
        b->pursuing=1;ok=damage(b,p,q,pos,MOVE_PURSUIT,mv,(unsigned)(int16_t)be16(mv+22),0,&v,&critical,&num,&den);b->pursuing=0;
        if(!ok)return 0;
        if(!num){if(!say(b,C3_GB_EVENT_MESSAGE,q,pos,0,"It doesn't affect %s...",who(b,pos)))return 0;continue;}
        plays(b,told,q,pos,MOVE_PURSUIT);
        /* No Counter / Mirror Coat record: leaving the field clears it. */
        unsigned before=y->hp;int band=0,how;
        if(!band_roll(b,pos,&band))return 0;
        last_stand(y,&v,band,&how);
        uint32_t first=b->event_count;
        if(!strike(b,pos,v))return 0;
        part(b,first,q,pos,MOVE_PURSUIT);   /* q's record of it goes as it leaves */
        if((critical&&!tells(b,q,pos,"A critical hit!"))||!stands(b,q,pos,how))return 0;
        if(num>den&&!tells(b,q,pos,"It's super effective!"))return 0;
        if(num<den&&!tells(b,q,pos,"It's not very effective..."))return 0;
        if(!y->hp){if(!faint_message(b,pos))return 0;
            if(pos/2u==1u&&!b->link){uint8_t i=b->active[1][pos%2u];if(i!=NO_MON&&!b->caught[i])award(p,b,i);}}
        if(!after_hit(b,q,pos,mv[6]&&before>y->hp,hue_of(b,MOVE_PURSUIT,mv,before>y->hp),mv,before-y->hp,before-y->hp))return 0;
    }
    return 1;
}
/* Each fainted foe's experience (fn_802232F4, opcode 0x23 of the faint
 * script) is shared out before anyone is replaced, once (paid). */
static void award_fainted(const C3BattlePack *p,C3GeneralBattle *b)
{
    for(unsigned a=0;a<b->active_count;++a){uint8_t i=b->active[1][a];
        if(i!=NO_MON&&!b->party[1][i].hp&&!b->link&&!b->caught[i])award(p,b,i);}
}
/* The faint check (script 0x80378798, opcode 0x24 fn_80222C44) once nobody
 * has won: fightFloorLoopValidFightTrainer runs fn_802230BC for the manual
 * trainers (the hero) first, then the AI trainers; for each of its out
 * slots in order that is empty, while fn_801F8A18 finds a healthy reserve,
 * fightTrainerSelectIrekaeFightPokemon picks one (the hero:
 * fightMenuFightTrainerGcHeroSelectIrekaeFightPokemon with retry 0, the
 * party menu that reopens on cancel and refuses a fainted Pokemon or one
 * already out or chosen, status 0xD2; the AI: fightTrainerAiSelectIrekae-
 * DasuFightPokemon) and fn_801F8F24 takes it. Then every replacement is sent
 * out (fn_80222EF0, script 0x8037879E). choice: the hero's pick per
 * position, NULL for the first healthy reserve (the original's timeout pick,
 * fightTrainerTimeOutSelectIrekaeFightPokemon). So nobody picks with a
 * newcomer in sight, not even their own; the send-outs go position by
 * position (0, 2, 1, 3), each with its entrance, and that order is the same
 * on both consoles of a link battle (sides are absolute there), whose last
 * weather ability in wins. */
static uint8_t replace_wanted(const C3GeneralBattle *b);
static int replace_fainted(const C3BattlePack *p,C3GeneralBattle *b,const uint8_t choice[2])
{
    award_fainted(p,b);
    int pick[4]={-1,-1,-1,-1};uint8_t taken[2][C3_GB_PARTY]={{0}},empty=0;
    for(unsigned s=0;s<2;++s)for(unsigned a=0;a<b->active_count;++a){
        if(alive(b,s*2u+a))continue;
        const uint8_t *ai=ai_row(b,p,s);
        int n=!s&&choice&&(b->replace_pending>>a&1u)?choice[a]:ai?ai_select_dasu(b,p,ai,s*2u+a,taken[s],0):next_free(b,s,a,taken[s]);
        if(n==-2)return 0;
        empty|=(uint8_t)(1u<<(s*2u+a));pick[s*2u+a]=n;
        if(n>=0)taken[s][n]=1;
    }
    for(unsigned k=0;k<4;++k){
        const unsigned pos=field_order[k],s=pos/2u,a=pos%2u;int n=pick[pos];
        if(!(empty>>pos&1u))continue;
        /* One that Spikes fell on the way in is replaced at once (its script
         * goes back to the faint check, 0x80378798): experience, whether the
         * battle is decided, the next one. The hero is asked again, once
         * everyone else is out. */
        for(;;){
            b->active[s][a]=n<0?NO_MON:(uint8_t)n;
            if(n<0)break;
            taken[s][n]=0;
            /* No command of its own this turn, whoever stood there; the
             * turn's end counts its first turn down. */
            b->party[s][n].fresh=2;b->dragged|=(uint8_t)(1u<<(s*2+a));
            announce_send(b,s,a,&b->party[s][n]);sent_out(b,p,s,(unsigned)n);mark_faced(b);
            if(!enter_field(b,s*2+a))return 0;
            if(b->party[s][n].hp)break;
            award_fainted(p,b);check_outcome(b);
            if(b->outcome!=C3_GB_RUNNING){b->replace_pending=0;return 1;}
            if(!s&&b->choose_replace&&!b->link&&!b->info.cpu_side0)break;
            const uint8_t *ai=ai_row(b,p,s);
            n=ai?ai_select_dasu(b,p,ai,pos,taken[s],0):next_free(b,s,a,taken[s]);
            if(n==-2)return 0;
        }
    }
    mark_faced(b);b->replace_pending=b->turn<C3_GB_MAX_TURNS?replace_wanted(b):0;
    return b->replace_pending||(entrance_pass(b)&&cures_pass(b,1)&&forecast_pass(b));   /* once every place is filled */
}
/* The hero positions the original asks about: empty ones in slot order
 * while a healthy reserve is left, each choice taking one. */
static uint8_t replace_wanted(const C3GeneralBattle *b)
{
    unsigned left=0;uint8_t mask=0;
    if(!b->choose_replace||b->link||b->info.cpu_side0||b->outcome!=C3_GB_RUNNING)return 0;
    for(unsigned i=0;i<b->party_count[0];++i){int used=0;
        for(unsigned a=0;a<b->active_count;++a)used|=b->active[0][a]==i;
        left+=!used&&b->party[0][i].hp;}
    for(unsigned a=0;a<b->active_count&&left;++a){uint8_t i=b->active[0][a];
        if(i!=NO_MON&&b->party[0][i].hp)continue;
        mask|=(uint8_t)(1u<<a);--left;}
    return mask;
}
int c3_general_battle_can_replace(const C3GeneralBattle *b,unsigned pos,unsigned index,unsigned taken)
{
    if(!b||b->magic!=MAGIC||pos>=b->active_count||!(b->replace_pending>>pos&1u))return 0;
    if(index>=b->party_count[0]||index==taken||!b->party[0][index].hp)return 0;
    for(unsigned a=0;a<b->active_count;++a)if(b->active[0][a]==index)return 0;
    return 1;
}
static int turn_rest(C3GeneralBattle *b,const C3BattlePack *p,C3GeneralTurnRun *r);
/* fn_8022FE80, and the end of every action's script (fn_80211B94): the
 * experience, then the faint check. A decided battle sends nobody out (#96);
 * otherwise every empty place is filled now, in the middle of the turn, and
 * the entrance abilities follow. 1: go on; 2: the turn stops for the hero's
 * choice, its rest kept in b->run. The send-out script ends with 0x68
 * (fn_8021DF3C) unless a side has two out: in a single battle nobody acts
 * any more this turn. choice: as for replace_fainted. */
static int faint_check(C3GeneralBattle *b,const C3BattlePack *p,C3GeneralTurnRun *r,const uint8_t choice[2])
{
    if(!choice){
        award_fainted(p,b);check_outcome(b);
        if(b->outcome!=C3_GB_RUNNING)return 1;
        b->replace_pending=b->turn<C3_GB_MAX_TURNS?replace_wanted(b):0;}
    if(choice||!b->replace_pending){
        const uint8_t before=b->dragged;b->dragged=0;
        if(!replace_fainted(p,b,choice))return 0;
        if(b->dragged&&b->active_count==1)r->next=4;
        b->dragged|=before;}
    if(b->outcome!=C3_GB_RUNNING||!b->replace_pending)return 1;
    b->passing=2;b->run=*r;return 2;
}
int c3_general_battle_replace(C3GeneralBattle *out,const C3BattlePack *p,const uint8_t choice[2],char *e)
{
    if(!out||!p||!choice||out->magic!=MAGIC||out->outcome!=C3_GB_RUNNING||!out->replace_pending)
        return fail(e,"No replacement is waiting.");
    for(unsigned a=0;a<out->active_count;++a){
        if(!(out->replace_pending>>a&1u))continue;
        unsigned other=a?0u:1u,taken=other<out->active_count&&(out->replace_pending>>other&1u)?choice[other]:NO_MON;
        if(!c3_general_battle_can_replace(out,a,choice[a],taken))return fail(e,"That Pokemon cannot battle now.");
    }
    C3GeneralBattle *b=malloc(sizeof *b);if(!b)return fail(e,"Turn allocation failed.");
    *b=*out;begin_log(b);
    /* The rest of the turn that stopped here: b->dragged skips the newcomer. */
    C3GeneralTurnRun r=b->run;const unsigned a=b->replace_pending&1u?0:1;
    const int back=b->passing==3,passes=back||b->passing==1;int ok=1;
    b->passing=0;memset(&b->run,0,sizeof b->run);
    if(passes){b->replace_pending=0;ok=back?comes_in(b,p,a,choice[a]):baton_pass(b,p,a,choice[a]);}
    if(ok)ok=faint_check(b,p,&r,passes?NULL:choice);
    if(ok==1)ok=turn_rest(b,p,&r);
    if(ok){*out=*b;if(e)e[0]=0;}
    else fail(e,"Battle turn failed: random-number or table bounds.");
    free(b);return ok;
}
static int order_actors(C3GeneralBattle *b,const C3BattlePack *p,const C3GeneralCommand *cmd,int use_pri,uint8_t ary[4]);
/* Future Sight and Doom Desire land (fn_80230318, 0x80378F39) at the end of
 * the second turn after their use, once everyone's own effects and the
 * experience for those are done: position by position (0, 2, 1, 3), on
 * whoever stands there; an empty one keeps its count. The accuracy step is
 * taken now, by the Pokemon at the user's position or else its partner,
 * though that one has fainted too (target kind 0xE is the slot itself);
 * the miss script first clears every other mark, so all misses read "But it
 * failed!". Then the random factor. Bide and Destiny Bond take no notice,
 * Rage does. */
static int future_lands(C3GeneralBattle *b,const C3BattlePack *p,C3GeneralTurnRun *run)
{
    static const uint8_t turn[4]={0,2,1,3};
    while(run->step<4){unsigned d=turn[run->step++],by=b->future_by[d],r;C3GeneralMon *y=at(b,d);int hit=0;
        if(!alive(b,d)||!b->future[d]||--b->future[d])continue;
        if(!alive(b,by)&&at(b,by^1u))by^=1u;
        const uint8_t *mv=move_row(p,b->future_move[d]);
        if(!mv||!at(b,by))continue;
        if((!y->vanish||y->locked_by==by+1u)&&!hit_roll(b,by,d,mv,E_FUTURE_SIGHT,&hit))return 0;
        char name[C3_GB_NAME];c3_battle_pack_move_name(p,b->future_move[d],name);
        uint32_t first=b->event_count;
        if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"%s took\n%s's attack!",who(b,d),name))return 0;
        if(hit)part(b,first,by,d,b->future_move[d]);   /* playanimation 0x12, 0x13 */
        if(!hit){if(!say(b,C3_GB_EVENT_MESSAGE,d,d,0,"But it failed!"))return 0;continue;}
        if(!roll(b,16,&r))return 0;
        uint32_t v=b->future_damage[d]*(85u+r)/100u;int band=0,how;
        if(!band_roll(b,d,&band))return 0;
        last_stand(y,&v,band,&how);
        if(!strike(b,d,v)||!stands(b,by,d,how)||(!y->hp&&!faint_message(b,d))||!rage_builds(b,by,d))return 0;
        const int s=faint_check(b,p,run,NULL);if(s!=1)return s;}
    return 1;
}
/* fn_80213270: the side counters first (Reflect, Light Screen:
 * fn_802317E4), then each Pokemon in speed order (fn_80230568: poison /8,
 * bad poison max/16 x count, burn /8, each stopping at a faint), then the
 * turn's new Quick Claw roll. came_in: a bit per position switched in this
 * turn (status 0xED at 2), which Speed Boost passes over. This is the part
 * up to the first faint check (fn_8022FE80); turn_rest does what follows. */
static int end_of_turn(C3GeneralBattle *b,const C3BattlePack *p,unsigned came_in,uint8_t ary[4])
{
    /* fn_802317E4's side counters (#120): Reflect on both sides, then
     * Light Screen, Mist, Safeguard. Reflect, Light Screen and Mist end
     * with 0x7598 "{20}'s {0d} wore off!", Safeguard with 0x757E. */
    static const char *const screen[2]={"REFLECT","LIGHT SCREEN"};
    b->follow[0]=b->follow[1]=0;   /* fn_80213270, both sides */
    for(unsigned k=0;k<2;++k)for(unsigned s=0;s<2;++s)if(b->screens[s][k]&&!--b->screens[s][k])
        say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s's %s wore off!",side_word(b,s),screen[k]);
    for(unsigned s=0;s<2;++s)if(b->mist[s]&&!--b->mist[s])
        say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s's MIST wore off!",side_word(b,s));
    for(unsigned s=0;s<2;++s)if(b->safeguard[s]&&!--b->safeguard[s])
        say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s's SAFEGUARD faded!",side_word(b,s));
    /* The first step's _fightSeqTurnCheckSubFightOutPokemon: a sleeper's
     * locked move (one Sleep Talk called) ends. */
    for(unsigned pos=0;pos<4;++pos){C3GeneralMon *m=at(b,pos);if(m){m->flinch=0;m->protect=0;m->helping=0;
        if(m->status==C3_GB_SLEEP&&(m->charge||m->bide||m->rampage)){cancel_multi(m);m->charge=0;m->vanish=0;}}}
    if(!order_actors(b,p,NULL,0,ary))return 0;
    /* Wish (fn_80232024, 0x80379052), before the weather: whoever stands
     * at the position gets half its own max HP; the turn after
     * its use, or later when nobody stood there. 0x75E3, the bar, 0x7576,
     * or 0x7577 at full HP. */
    for(unsigned k=0;k<4;++k){unsigned pos=ary[k];C3GeneralMon *m=pos<4?at(b,pos):NULL;
        if(!m||!m->hp||!b->wish[pos]||--b->wish[pos])continue;
        int full=m->hp>=m->max_hp;
        if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's WISH came true!",b->party[pos/2][b->wish_by[pos]].name)||
           (!full&&!set_hp(b,pos,m->hp+m->max_hp/2u))||
           !say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,full?"%s's HP is full!":"%s regained health!",who(b,pos)))return 0;}
    /* fn_802317E4's weather block, after the side counters: rain, then
     * sandstorm, sun, hail (only one is ever up). A move's weather counts
     * up to its 5 turns and ends with a message; an ability's goes on. A
     * sandstorm or hail that goes on hurts each Pokemon out in speed order
     * by max HP/16 (Ruby / Sapphire's weatherdamage: not Rock, Ground or
     * Steel in a sandstorm, not Ice in hail, not a Pokemon underground or
     * underwater, not while Cloud Nine / Air Lock is out). */
    if(b->weather&&b->weather<=W_HAIL){
        static const char *const goes_on[5]={"","The sunlight is strong.","Rain continues to fall.","The sandstorm rages.","Hail continues to fall."};
        static const char *const stops[5]={"","The sunlight faded.","The rain stopped.","The sandstorm subsided.","The hail stopped."};
        unsigned w=b->weather;
        int ends=!b->weather_permanent&&(!b->weather_turns||!--b->weather_turns);
        if(!say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s",ends?stops[w]:goes_on[w]))return 0;
        if(ends){b->weather=0;b->weather_turns=0;}
        else if((w==W_SAND||w==W_HAIL)&&weather_now(b,1))for(unsigned k=0;k<4;++k){unsigned pos=ary[k];C3GeneralMon *m=pos<4?at(b,pos):NULL;
            if(!m||!m->hp||m->vanish==2||m->vanish==3)continue;
            int immune=0;for(unsigned i=0;i<2;++i){unsigned t=m->types[i];
                immune|=w==W_SAND?(t==4||t==5||t==8):t==15;}
            if(immune)continue;
            if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,w==W_SAND?"%s is buffeted by the sandstorm!":"%s is stricken by HAIL!",who(b,pos))||
               !hurt(b,pos,m->max_hp/16u?m->max_hp/16u:1u))return 0;
        }
    }
    for(unsigned k=0;k<4;++k){unsigned pos=ary[k];C3GeneralMon *m=pos<4?at(b,pos):NULL;
        if(!m||!m->hp)continue;
        /* Ingrain, first of all (fn_80230568 :7151): max HP/16, at least 1,
         * not at full HP; the bar fills before 0x75E5. */
        if(m->rooted&&m->hp<m->max_hp){
            unsigned v=m->hp+(m->max_hp/16u?m->max_hp/16u:1u);m->hp=(uint16_t)(v>m->max_hp?m->max_hp:v);
            if(!say(b,C3_GB_EVENT_HP,pos,pos,0,"%s","")||
               !say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s absorbed nutrients\nwith its roots!",who(b,pos)))return 0;}
        /* fn_80230568 -> fn_8022DF08: Rain Dish (0x2C) restores max HP/16
         * in rain, before the status damage. */
        if(m->ability==AB_RAIN_DISH&&weather_now(b,1)==W_RAIN&&m->hp<m->max_hp){
            unsigned v=m->hp+(m->max_hp/16u?m->max_hp/16u:1u);m->hp=(uint16_t)(v>m->max_hp?m->max_hp:v);
            if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's Rain Dish restored its HP a little!",who(b,pos))||
               !say(b,C3_GB_EVENT_HP,pos,pos,0,"%s",""))return 0;}
        /* Shed Skin (0x3D) cures any status one time in three; Speed Boost
         * (3) raises Speed a stage. Both before the status damage. */
        if(m->ability==AB_SHED_SKIN&&m->status){
            static const char *const problem[]={"","sleep","poison","burn","ice","paralysis","poison"};
            unsigned r,had=m->status;if(!roll(b,3,&r))return 0;
            if(!r){m->status=0;m->status_turns=0;m->toxic_count=0;
                if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's Shed Skin cured its %s problem!",who(b,pos),problem[had<=C3_GB_TOXIC?had:0]))return 0;}}
        if(m->ability==AB_SPEED_BOOST&&m->stages[4]<6&&!(came_in>>pos&1u)){
            unsigned before=b->event_count;++m->stages[4];
            if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's Speed Boost raised its SPEED!",who(b,pos)))return 0;
            if(b->event_count>before){b->events[before].stat=4;b->events[before].stat_delta=1;}}
        /* Truant (fn_8022DCB8 case 0x36), asleep or not, with no line. */
        if(m->ability==AB_TRUANT)m->loafing=!m->loafing;
        if(!item_acts(b,p,pos,0))return 0;
        /* Leech Seed (80211A00 ~7189, after the abilities and items, before
         * poison): max HP/8 (at least 1) to whoever stands at the planter's
         * position, if it is out; Liquid Ooze (0x40) hurts it instead. */
        if(m->seeded_by&&alive(b,m->seeded_by-1u)){unsigned q=m->seeded_by-1u,v=m->max_hp/8u?m->max_hp/8u:1u;
            if(v>m->hp)v=m->hp;
            if(!say(b,C3_GB_EVENT_MESSAGE,pos,q,0,"%s's health is sapped by LEECH SEED!",who(b,pos))||!hurt_as(b,pos,v,0))return 0;
            if(m->ability==AB_LIQUID_OOZE){if(!say(b,C3_GB_EVENT_MESSAGE,q,q,0,"It sucked up the LIQUID OOZE!")||!hurt(b,q,v))return 0;}
            else heal(b,q,v);
            if(!m->hp){if(!faint_message(b,pos))return 0;continue;}}
        if(m->status==C3_GB_POISON||m->status==C3_GB_BURN){
            if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s is hurt by its %s!",who(b,pos),m->status==C3_GB_BURN?"burn":"poison")||
               !hurt(b,pos,m->max_hp/8u))return 0;}
        else if(m->status==C3_GB_TOXIC){if(m->toxic_count<15)++m->toxic_count;
            if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s is hurt by poison!",who(b,pos))||
               !hurt(b,pos,(m->max_hp/16u?m->max_hp/16u:1u)*m->toxic_count))return 0;}
        if(!m->hp)continue;
        /* Curse (fn_80230568 :7271): max HP/4, the bar before 0x75C3. */
        if(m->cursed){
            if(!hurt_as(b,pos,m->max_hp/4u,0)||!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s is afflicted by\nthe CURSE!",who(b,pos)))return 0;
            if(!m->hp){if(!faint_message(b,pos))return 0;continue;}}
        /* A bind (fn_80230568, after Curse): max HP/16 for its 2..5 turns
         * (0x758E), then freed the turn after (0x758F). */
        if(m->bound_by){char mn[C3_GB_NAME];c3_battle_pack_move_name(p,m->bound_move,mn);
            if(m->bound_count>=m->bound_turns){m->bound_by=0;m->bound_move=0;m->bound_turns=0;m->bound_count=0;
                if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s was freed from %s!",who(b,pos),mn))return 0;}
            else{++m->bound_count;
                if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s is hurt by %s!",who(b,pos),mn)||!hurt(b,pos,m->max_hp/16u?m->max_hp/16u:1u))return 0;
                if(!m->hp)continue;}}
        /* Uproar (fn_80230568 :7310, after bind): every sleeper out but a
         * Soundproof one wakes (0x759F); then the count; a turn the user
         * could not act, or the last use, calms it down (0x75A2), else
         * 0x75A1. */
        if(m->uproar){
            for(unsigned q=0;q<4;++q){C3GeneralMon *z=at(b,q);
                if(z&&z->hp&&z->status==C3_GB_SLEEP&&z->ability!=AB_SOUNDPROOF){z->status=0;z->status_turns=0;
                    if(!say(b,C3_GB_EVENT_MESSAGE,q,q,0,"%s woke up due to the UPROAR!",who(b,q)))return 0;}}
            if(++m->uproar_count>=m->uproar||m->uproar_stop){cancel_multi(m);
                if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s calmed down.",who(b,pos)))return 0;}
            else if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s is making an UPROAR!",who(b,pos)))return 0;}
        /* The rampage (fight_range 80211A00 :7343, after bind and Uproar):
         * 0x0D counts its uses; when they run out the lock ends in
         * confusion "out of fatigue" (0x75AB), 2..5 turns, past Safeguard,
         * not through Own Tempo or an existing confusion. */
        if(m->rampage_turns){
            if(++m->rampage_count>=m->rampage_turns){m->rampage_turns=0;m->rampage_count=0;}
            if(m->rampage&&!m->rampage_turns){m->rampage=0;
            if(!m->confusion&&m->ability!=AB_OWN_TEMPO){unsigned r;
                if(!roll(b,4,&r))return 0;
                m->confusion=(uint8_t)(2u+r);
                if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s became confused out of fatigue!",who(b,pos)))return 0;}}}
        /* Then Disable, Encore, Taunt and Yawn (80211A00 7136-7534): Disable
         * and Encore end quietly when the move has left its slot. */
        if(m->disable_turns){
            if(slot_of(m,m->disabled_move)<0){m->disable_turns=0;m->disabled_move=0;}
            else if(!--m->disable_turns){m->disabled_move=0;
                if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s is disabled no more!",who(b,pos)))return 0;}}
        if(m->encore_turns){
            if(m->moves[m->encore_slot&3u]!=m->encore_move){m->encore_turns=0;m->encore_move=0;}
            else if(!--m->encore_turns||!m->pp[m->encore_slot&3u]){m->encore_turns=0;m->encore_move=0;
                if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's ENCORE ended!",who(b,pos)))return 0;}}
        if(m->locked_turns&&!--m->locked_turns)m->locked_by=0;   /* Lock-On, quietly */
        if(m->charged)--m->charged;   /* Charge (80211A00 7449), quietly */
        if(m->taunt)--m->taunt;
        /* Yawn's second end of turn: sleep for 2..5 turns (0x754D) unless
         * statused or Insomnia / Vital Spirit; Safeguard is not asked again. */
        if(m->yawn&&!--m->yawn&&!m->status&&!status_guard(m,C3_GB_SLEEP)&&!kept_awake(b,m)){
            m->charge=0;m->vanish=0;
            if(!inflict(b,pos,C3_GB_SLEEP))return 0;}
        if(m->hyper&&hyper_capable(b,p,pos,m))special_line(b,pos,0x57,0,"%s is in HYPER MODE!",m->name);
    }
    return 1;
}
/* Perish Song's counts (fn_802301A8): a pass of its own after everyone's
 * other effects, in the same order, decided battle or not. 3 at the end of
 * the turn it was used, then 2, 1 and, on 0, the faint: the bar, 0x75C7, the
 * faint line, and its place is filled before the next one's count. */
static int perish_counts(C3GeneralBattle *b,const C3BattlePack *p,C3GeneralTurnRun *run)
{
    while(run->step<4){unsigned pos=run->ending[run->step++];C3GeneralMon *m=pos<4?at(b,pos):NULL;
        if(!m||!m->hp||!m->perish)continue;
        unsigned left=--m->perish;
        if(!left&&!hurt_as(b,pos,m->hp,0))return 0;
        if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s's PERISH count fell\nto %u!",who(b,pos),left)||(!left&&!faint_message(b,pos)))return 0;
        const int s=faint_check(b,p,run,NULL);if(s!=1)return s;}
    return 1;
}
static int turn_over(C3GeneralBattle *b)
{
    /* The turn's end (fn_80213558 mode 0): the first-turn counts go down,
     * nobody waits to Snatch or wears a Magic Coat any more. */
    for(unsigned s=0;s<2;++s)for(unsigned i=0;i<C3_GB_PARTY;++i){C3GeneralMon *m=&b->party[s][i];if(m->fresh)--m->fresh;m->snatch=0;m->coat=0;}
    return c3_battle_rng_next16(&b->rng,&b->quick_claw_roll);
}
int c3_general_battle_command_valid(const C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,C3GeneralCommand c)
{return b&&p&&b->magic==MAGIC&&pos<4&&command_valid((C3GeneralBattle *)b,p,pos,c);}
/* lbl_80375BB8: the action kind's bracket (Run 0, Item 1, Call 2,
 * Switch 3, Move 4); a ball and a bag item are items. */
static int action_bracket(const C3GeneralCommand *c){return c->kind==1?3:c->kind==2||c->kind==4?1:c->kind==3?2:4;}
static int8_t command_priority(C3GeneralBattle *b,const C3BattlePack *p,unsigned pos,const C3GeneralCommand *c)
{
    const C3GeneralMon *m=at(b,pos);
    if(!m||c->kind||m->recharge)return 0;   /* fightOutPokemonGetCmpNimblenessWazaDataId: no move, priority 0 */
    const uint8_t *mv=move_row(p,c->slot==4?STRUGGLE:m->moves[c->slot&3]);
    return mv?(int8_t)mv[0]:0;
}
/* fightFloorCmpfightOutPokemonNimbleness (fight_floor.c:1712): 1 when x
 * acts first. Move priority counts when either is non-zero, then the
 * higher speed, then fn_800E0C54() & 1. */
static int cmp_nimbleness(C3GeneralBattle *b,const C3BattlePack *p,const C3GeneralCommand *cmd,int use_pri,unsigned x,unsigned y,int *first)
{
    uint32_t sx=speed_of(b,at(b,x)),sy=speed_of(b,at(b,y));
    int8_t px=use_pri?command_priority(b,p,x,&cmd[x]):0,py=use_pri?command_priority(b,p,y,&cmd[y]):0;
    uint16_t v;
    if(px||py){if(px>py){*first=1;return 1;}if(px<py){*first=0;return 1;}}
    if(sx!=sy){*first=sx>sy;return 1;}
    if(!c3_battle_rng_next16(&b->rng,&v))return 0;
    *first=v&1u;return 1;
}
/* fightFloorSortFightOutPokemonPtrArySub (fight_floor.c:1559) over the
 * four positions, empty or fainted ones as NULL (255): the exchange sort,
 * bracket first when use_pri, then the comparison above. */
static int order_actors(C3GeneralBattle *b,const C3BattlePack *p,const C3GeneralCommand *cmd,int use_pri,uint8_t ary[4])
{
    for(unsigned pos=0;pos<4;++pos)ary[pos]=alive(b,pos)?(uint8_t)pos:NO_MON;
    for(unsigned i=0;i<3;++i)for(unsigned j=i+1;j<4;++j){
        uint8_t t;
        if(ary[i]==NO_MON&&ary[j]==NO_MON)continue;
        if(ary[i]==NO_MON){t=ary[i];ary[i]=ary[j];ary[j]=t;continue;}
        if(ary[j]==NO_MON)continue;
        int p1=use_pri?action_bracket(&cmd[ary[i]]):0,p2=use_pri?action_bracket(&cmd[ary[j]]):0,first;
        if(p1<p2)continue;
        if(p1>p2){t=ary[i];ary[i]=ary[j];ary[j]=t;continue;}
        if(!cmp_nimbleness(b,p,cmd,use_pri,ary[i],ary[j],&first))return 0;
        if(!first){t=ary[i];ary[i]=ary[j];ary[j]=t;}
    }
    return 1;
}
/* The prize opcode 0x5D (fn_8021E754): mult x SyoukinBairitu (the
 * opponent trainer kind's prize base) x best x the hero's OkaneBai, where
 * - mult is 4 with okanePool (floor status 0x26; that amount goes to
 *   scriptAddPremium, the Premium pool, instead of money and no line is
 *   shown), else 2 when the fight type sends out more than one Pokemon a
 *   side (floor status 0x18, fightoutPokemonNum), else 1;
 * - best is the highest level among the opponent trainer's valid Pokemon
 *   (fainted ones included) and the hero's Pokemon with CatchEntryFlag
 *   (status 0xCF: snagged this battle, fn_80213A78), which are opponent
 *   Pokemon too, so every opponent party member counts once;
 * - OkaneBai is okane_bai (1, or 2 with the Amulet Coin). */
static int pays_prize(const C3GeneralBattle *b)
{return b->outcome==C3_GB_WON&&b->info.get_money&&!b->info.money_pool;}
static int pays_premium(const C3GeneralBattle *b)
{return b->outcome==C3_GB_WON&&b->info.get_money&&b->info.money_pool;}
static uint32_t prize_money(const C3GeneralBattle *b)
{
    unsigned best=0;for(unsigned i=0;i<b->party_count[1];++i)if(b->party[1][i].level>best)best=b->party[1][i].level;
    uint32_t mult=b->info.money_pool?4u:b->info.active_per_side>1?2u:1u,bai=b->okane_bai?b->okane_bai:1u;
    return mult*((uint32_t)b->info.prize_base*(best*bai));
}
/* The won trainer battle's prize line, fight_common.fsys message 0x7546
 * "{13} got ${4b} for winning!". fightActionFlowSyuuryou runs the post-win
 * script 0x80378801 after the defeat line (0x766C) and the trainer's lose
 * speech; its prize opcode pays the fight hero, sets 0x13 to the hero's name
 * and 0x4B (msgctrlMoney: thousands commas) to the amount, then prints it.
 * The opcode skips the line when getOkane is clear, with okanePool (the
 * amount goes to the Premium pool) or when side 0 has no hero (a CPU
 * trainer; link battles). Without a hero name (side_name[0], from
 * c3_battle_story_prepare) the fight text's own "Player" stands in. */
static void say_prize(C3GeneralBattle *b)
{
    char digits[16],money[24];unsigned n=0,k=0;uint32_t v=prize_money(b);
    do{digits[n++]=(char)('0'+v%10u);v/=10u;}while(v);
    while(n){money[k++]=digits[--n];if(n&&n%3==0)money[k++]=',';}
    money[k]=0;
    say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s got $%s for winning!",b->side_name[0][0]?b->side_name[0]:"Player",money);
}
/* What a decided battle says; nothing while it runs. */
static void outcome_lines(C3GeneralBattle *b)
{
    if(b->outcome!=C3_GB_RUNNING&&b->link){
        unsigned foe=1u-b->viewer;int won=b->outcome==(b->viewer?C3_GB_LOST:C3_GB_WON);
        if(b->outcome==C3_GB_DRAW)say(b,C3_GB_EVENT_OUTCOME,255,255,0,"The battle with %s ended in a draw.",b->side_name[foe]);
        else say(b,C3_GB_EVENT_OUTCOME,255,255,0,won?"You won the battle against %s!":"You lost the battle against %s...",b->side_name[foe]);
    }else if(b->outcome!=C3_GB_RUNNING&&b->info.cpu_side0)
        say(b,C3_GB_EVENT_OUTCOME,255,255,0,b->outcome==C3_GB_DRAW?"The battle ended in a draw.":"%s %s won the battle!",
            b->outcome==C3_GB_WON?b->info.side0_title:b->info.title,b->outcome==C3_GB_WON?b->info.side0_trainer:b->info.trainer);
    else if(b->outcome==C3_GB_LOST){
        /* fightActionFlowSyuuryou on a loss (buff 3): fight_common 0x7547
         * "{13} is out of usable POKeMON!", the trainer's win line (trainer
         * status 8/1, not in the battle pack), then 0x7548 "{13} whited
         * out!"; control 0x13 is the hero trainer's name. The whiteout
         * itself (money, party, return point) is fn_8020DAD0's, after the
         * battle (c3_battle_story_apply). */
        const char *w=b->side_name[0][0]?b->side_name[0]:"Player";
        say(b,C3_GB_EVENT_OUTCOME,255,255,0,"%s is out of usable\nPOK\xc3\xa9MON!",w);
        say(b,C3_GB_EVENT_MESSAGE,255,255,0,"%s whited out!",w);
    }else if(b->outcome!=C3_GB_RUNNING){
        say(b,C3_GB_EVENT_OUTCOME,255,255,0,b->outcome==C3_GB_WON?"You defeated %s %s!":
            "The battle with %s %s ended in a draw.",b->info.title,b->info.trainer);
        if(pays_prize(b))say_prize(b);
    }
}
/* The turn from where r has got to: the actions from r->next on, then its
 * end and the battle's. A Baton Pass or a faint that waits for the hero's
 * choice stops it (b->run keeps r). */
static int turn_rest(C3GeneralBattle *b,const C3BattlePack *p,C3GeneralTurnRun *r)
{
    C3GeneralCommand *cmd=r->cmd;uint8_t *acted=r->acted;int s;
    while(b->outcome==C3_GB_RUNNING&&r->next<4){unsigned pos=r->order[r->next++];
        if(pos>=4)continue;
        if(acted[pos])continue;   /* Pursuit spent its turn at a switch */
        if(!alive(b,pos)){acted[pos]=1;continue;}
        /* Dragged in by Roar this turn: it has no command of its own. */
        if(b->dragged>>pos&1u){acted[pos]=1;continue;}
        if(cmd[pos].kind==1){
            /* With a Pursuit coming, "come back" is only a message: the
             * return to the ball (returnatktoball) follows the hits, a
             * silent recall, and is skipped once the switcher has fainted. */
            int chased=pursued(b,cmd,pos);
            calls_back(b,chased?C3_GB_EVENT_MESSAGE:C3_GB_EVENT_SWITCH,pos);
            if(chased){if(!pursue(b,p,pos,cmd,acted))return 0;
                if(alive(b,pos))say(b,C3_GB_EVENT_SWITCH,pos,255,0,"%s","");}
            switch_out(b,pos);
            r->came_in|=(uint8_t)(1u<<pos);b->active[pos/2][pos%2]=cmd[pos].slot;b->party[pos/2][cmd[pos].slot].fresh=2;mark_faced(b);sent_out(b,p,pos/2,cmd[pos].slot);
            announce_send(b,pos/2,pos%2,&b->party[pos/2][cmd[pos].slot]);if(!enter_field(b,pos))return 0;
        }else if(cmd[pos].kind==2){at(b,pos)->fury=0;at(b,pos)->bond=0;at(b,pos)->grudge=0;at(b,pos)->landed_move=0;if(!throw_ball(b,p,pos,cmd[pos]))return 0;}   /* fightSeqSpecificationActionCounterInit */
        else if(cmd[pos].kind==3){at(b,pos)->fury=0;at(b,pos)->bond=0;at(b,pos)->grudge=0;at(b,pos)->landed_move=0;if(!call_pokemon(b,p,pos))return 0;}
        else if(cmd[pos].kind==4){at(b,pos)->fury=0;at(b,pos)->bond=0;at(b,pos)->grudge=0;at(b,pos)->landed_move=0;if((pos/2u||b->info.cpu_side0)&&!use_trainer_item(b,pos,cmd[pos]))return 0;}
        else{const C3GeneralMon *u=at(b,pos);b->made=cmd[pos].slot<4?u->moves[cmd[pos].slot]:STRUGGLE;
            const int band=live_item(u)==ITEM_CHOICE_BAND;
            if(!use_move(b,p,pos,cmd[pos],acted))return 0;
            if(b->passing){b->run=*r;return 1;}
            /* moveend case 6: a Choice Band holds whoever made its move to
             * the one it made (an Encore's, or its own choice in Hyper Mode),
             * for as long as it knows it. */
            {C3GeneralMon *now=at(b,pos);const uint16_t chose=b->made;
             if(now==u&&band&&live_item(now)==ITEM_CHOICE_BAND&&!now->choice_move&&chose!=STRUGGLE&&chose!=SHADOW_RUSH&&now->last_move!=0xFFFFu)now->choice_move=chose;
             if(now&&now->choice_move&&slot_of(now,now->choice_move)<0)now->choice_move=0;}
            /* fightOutPokemonCheckNoAttackFlag: a locked Pokemon stopped before
             * its move (flinch, paralysis, confusion, Disable...) loses the lock. */
            C3GeneralMon *m=at(b,pos);
            if(m&&m->rampage_turns&&m->last_move==0xFFFFu)cancel_multi(m);
            else if(m&&m->uproar&&m->last_move==0xFFFFu)m->uproar_stop=1;}
        acted[pos]=1;
        if((s=faint_check(b,p,r,NULL))!=1)return s!=0;
    }
    /* A battle decided by an action has no turn's end; one decided within
     * the end plays the rest of it. */
    if(r->stage||b->outcome==C3_GB_RUNNING){
        if(!r->stage){
            if(!end_of_turn(b,p,(unsigned)(r->came_in|b->dragged),r->ending))return 0;
            r->stage=1;r->step=0;
            if((s=faint_check(b,p,r,NULL))!=1)return s!=0;}
        if(r->stage==1){
            if((s=future_lands(b,p,r))!=1)return s!=0;
            r->stage=2;r->step=0;}
        if((s=perish_counts(b,p,r))!=1)return s!=0;
        if(!turn_over(b))return 0;}
    if(b->outcome==C3_GB_RUNNING&&b->turn>=C3_GB_MAX_TURNS)b->outcome=C3_GB_DRAW;
    outcome_lines(b);
    return 1;
}
/* link: player holds all four positions' commands and nothing is drawn
 * for the opponent; otherwise player[0..1] is the hero and the opponent
 * policy picks side 1's commands from the battle RNG. */
static int turn_core(C3GeneralBattle *out,const C3BattlePack *p,const C3GeneralCommand *player,int link,char *e)
{
    if(!out||!p||!player||out->magic!=MAGIC||out->outcome!=C3_GB_RUNNING||out->turn>=C3_GB_MAX_TURNS)
        return fail(e,"Invalid or finished battle.");
    if(out->replace_pending)return fail(e,"Choose the Pokemon to send out first.");
    for(unsigned pos=0;pos<4;++pos){
        if(!link&&(pos/2||out->info.cpu_side0))continue;
        if(pos%2<out->active_count&&!command_valid(out,p,pos,player[pos]))return fail(e,"Choose a usable move or a healthy Pokemon.");
    }
    /* The hero's two commands together (fight_menu.c SubItem): one ball a
     * turn (fightTrainerIsSelectedItemBall, message 0x426D), and the same
     * bag item twice only while two are left. */
    if(!link&&!out->info.cpu_side0&&out->active_count==2&&alive(out,0)&&alive(out,1)){
        if(player[0].kind==2&&player[1].kind==2)return fail(e,"Only one ball can be thrown a turn.");
        if(player[0].kind==4&&player[1].kind==4&&player[0].slot==player[1].slot&&
           c3_general_battle_item_check(out,1,player[1].slot,player[1].target&15u,player[1].target>>4,1)!=C3_GB_ITEM_OK)
            return fail(e,"Choose a usable move or a healthy Pokemon.");
    }
    C3GeneralBattle *b=malloc(sizeof *b);if(!b)return fail(e,"Turn allocation failed.");
    *b=*out;begin_log(b);++b->turn;
    C3GeneralTurnRun run={0};C3GeneralCommand *cmd=run.cmd;int ok=0;
    b->dragged=0;
    /* The turn reset (fight_range_80213558) ends any Helping Hand. */
    for(unsigned s=0;s<2;++s)for(unsigned i=0;i<C3_GB_PARTY;++i){C3GeneralMon *m=&b->party[s][i];
        m->helping=0;m->hit_physical=0;m->hit_special=0;m->hit_physical_by=0;m->hit_special_by=0;}
    for(unsigned s=0;s<2;++s){
        int human=link||(s==0&&!b->info.cpu_side0);
        int r=human?-1:ai_side(b,p,s,cmd);
        if(!r)goto failed;
        for(unsigned a=0;a<b->active_count;++a){unsigned pos=s*2+a;
            if(!alive(b,pos))continue;
            if(human)cmd[pos]=player[pos];
            else if(r<0&&!c3_general_battle_choose(b,p,pos,&cmd[pos]))goto failed;
            /* A recharging Pokemon neither switches nor uses an item: it
             * only recharges, whatever came in for it. */
            if(at(b,pos)->recharge)memset(&cmd[pos],0,sizeof cmd[pos]);
            /* A two-turn move's attack turn: the stored move, whatever came in. */
            {const C3GeneralMon *m=at(b,pos);
             if(m->charge){cmd[pos].kind=0;cmd[pos].slot=(uint8_t)(m->charge-1u);cmd[pos].target=m->charge_target;}
             else if(m->bide){cmd[pos].kind=0;cmd[pos].slot=(uint8_t)(m->bide-1u);cmd[pos].target=(uint8_t)pos;}
             else if(m->rampage){
                /* fn_8022B2CC at the action's build: range 3 (Thrash) draws a
                 * foe each turn, even a lone one; range 0 (Rollout) keeps its
                 * target while two or more others are out, else draws. */
                const uint8_t *lm=move_row(p,lock_move(m,m->rampage-1u));unsigned foes[2],nf=0,others=0,lr;
                for(unsigned i=0;i<b->active_count;++i){unsigned q=(1u-s)*2u+i,o=s*2u+i;
                    if(alive(b,q))foes[nf++]=q;
                    if(o!=pos&&alive(b,o))++others;}
                others+=nf;
                cmd[pos].kind=0;cmd[pos].slot=(uint8_t)(m->rampage-1u);cmd[pos].target=255;
                if(lm&&lm[3]==0&&others>=2)cmd[pos].target=m->lock_target;
                else if(nf){if(!roll(b,nf,&lr))goto failed;cmd[pos].target=(uint8_t)foes[lr];}}}}
        /* The hero's items act before a trainer chooses. */
        if(human&&!link)for(unsigned pos=0;pos<b->active_count;++pos)if(alive(b,pos)&&cmd[pos].kind==4&&!use_bag_item(b,pos,cmd[pos]))goto failed;}
    if(!order_actors(b,p,cmd,1,run.order))goto failed;
    memcpy(b->acting,run.order,4);
    /* fn_80211A78, before the first action, a switch or an item too: in the
     * order they will act, everyone awake whose command is Focus Punch and
     * whose Truant (0xF9 alone) is not on its off turn. */
    for(unsigned k=0;k<4;++k){unsigned pos=run.order[k];const C3GeneralMon *m=pos<4?at(b,pos):NULL;
        if(!m||!m->hp||cmd[pos].kind||cmd[pos].slot>=4||m->recharge||m->loafing||m->status==C3_GB_SLEEP||m->moves[cmd[pos].slot]!=MOVE_FOCUS_PUNCH)continue;
        if(!say(b,C3_GB_EVENT_MESSAGE,pos,pos,0,"%s is tightening its\nfocus!",who(b,pos)))goto failed;}
    /* fn_8022FE20: a Rage ends before anyone acts unless Rage (99) is the
     * move chosen again. */
    for(unsigned pos=0;pos<4;++pos){C3GeneralMon *m=at(b,pos);
        if(m&&(cmd[pos].kind||cmd[pos].slot>=4||m->moves[cmd[pos].slot]!=MOVE_RAGE))m->rage=0;}
    if(!turn_rest(b,p,&run))goto failed;
    *out=*b;ok=1;if(e)e[0]=0;
    goto done;
failed:fail(e,"Battle turn failed: random-number or table bounds.");
done:free(b);return ok;
}
int c3_general_battle_turn(C3GeneralBattle *out,const C3BattlePack *p,const C3GeneralCommand player[2],char *e)
{
    C3GeneralCommand all[4]={{0}};
    if(!player)return fail(e,"Invalid or finished battle.");
    all[0]=player[0];all[1]=player[1];
    return turn_core(out,p,all,0,e);
}
int c3_general_battle_turn_link(C3GeneralBattle *out,const C3BattlePack *p,const C3GeneralCommand commands[4],char *e)
{
    if(!out||!out->link)return fail(e,"Not a link battle.");
    return turn_core(out,p,commands,1,e);
}

/* ---- link state hash and mirror ------------------------------------------- */

uint32_t c3_general_battle_hash(const C3GeneralBattle *b)
{
    uint8_t buf[64];uint32_t h=2166136261u;size_t n;
#define MIX(len) do{for(size_t q=0;q<(len);++q){h^=buf[q];h*=16777619u;}}while(0)
    if(!b)return 0;
    n=0;put32(buf,b->turn);put32(buf+4,(uint32_t)b->outcome);put32(buf+8,b->rng.seed);
    put32(buf+12,(uint32_t)(b->rng.draws>>32));put32(buf+16,(uint32_t)b->rng.draws);
    buf[20]=b->active_count;buf[21]=b->party_count[0];buf[22]=b->party_count[1];
    memcpy(buf+23,b->active,4);memcpy(buf+27,b->screens,4);
    buf[31]=b->weather;buf[32]=b->weather_turns;buf[33]=b->weather_permanent;
    memcpy(buf+34,b->safeguard,2);memcpy(buf+36,b->mist,2);memcpy(buf+38,b->spikes,2);memcpy(buf+40,b->follow,2);n=42;MIX(n);
    memcpy(buf,b->wish,4);memcpy(buf+4,b->wish_by,4);memcpy(buf+8,b->future,4);memcpy(buf+12,b->future_by,4);
    for(unsigned q=0;q<4;++q){put16(buf+16+2*q,b->future_move[q]);put32(buf+24+4*q,b->future_damage[q]);}
    n=40;MIX(n);
    for(unsigned s=0;s<2;++s)for(unsigned i=0;i<b->party_count[s]&&i<C3_GB_PARTY;++i){
        const C3GeneralMon *m=&b->party[s][i];
        put16(buf,m->species);put16(buf+2,m->hp);put16(buf+4,m->max_hp);
        buf[6]=m->status;buf[7]=m->status_turns;buf[8]=m->toxic_count;buf[9]=m->confusion;
        buf[10]=m->flinch;buf[11]=m->protect;buf[12]=m->recharge;buf[13]=m->level;
        memcpy(buf+14,m->stages,7);memcpy(buf+21,m->pp,4);
        for(unsigned k=0;k<4;++k)put16(buf+25+2*k,m->moves[k]);
        buf[33]=m->charge;buf[34]=m->charge_target;buf[35]=m->vanish;buf[36]=m->flash_fire;
        buf[37]=m->trapped_by;buf[38]=m->focus_energy;buf[39]=m->curled;buf[40]=m->minimized;buf[41]=m->identified;
        put16(buf+42,m->last_move);put16(buf+44,m->disabled_move);put16(buf+46,m->encore_move);
        buf[48]=m->disable_turns;buf[49]=m->encore_slot;buf[50]=m->encore_turns;buf[51]=m->seeded_by;buf[52]=m->love;
        buf[53]=m->tormented;buf[54]=m->taunt;buf[55]=m->yawn;buf[56]=m->helping;buf[57]=m->gender;
        put16(buf+58,m->hit_physical);put16(buf+60,m->hit_special);buf[62]=m->hit_physical_by;buf[63]=m->hit_special_by;
        n=64;MIX(n);
        put16(buf,m->bound_move);buf[2]=m->bound_by;buf[3]=m->bound_turns;buf[4]=m->bound_count;buf[5]=m->fresh;
        buf[6]=m->rampage;buf[7]=m->rampage_turns;buf[8]=m->rampage_count;buf[9]=m->rollout;buf[10]=m->lock_target;buf[11]=m->fury;buf[12]=m->uproar;buf[13]=m->uproar_count;buf[14]=m->uproar_stop;
        buf[15]=m->mud_sport;buf[16]=m->water_sport;buf[17]=m->charged;
        buf[18]=m->bide;buf[19]=m->bide_count;buf[20]=m->bide_by;buf[21]=m->bond;buf[22]=m->rage;put16(buf+23,m->bide_damage);
        put16(buf+25,m->mirror_move);put16(buf+27,m->mirror_from[0]);put16(buf+29,m->mirror_from[1]);put16(buf+31,m->called_move);buf[33]=m->rooted;
        buf[34]=m->cursed;buf[35]=m->knocked_off;
        buf[36]=m->perish;buf[37]=m->ability;buf[38]=m->own_ability;buf[39]=m->snatch;buf[43]=m->imprison;
        buf[40]=m->stockpile;buf[41]=m->locked_by;buf[42]=m->locked_turns;buf[44]=m->coat;
        buf[45]=m->grudge;buf[46]=m->types[0];buf[47]=m->types[1];buf[48]=m->retyped;buf[49]=m->own_types[0];buf[50]=m->own_types[1];
        put16(buf+51,m->landed_move);buf[53]=m->landed_type;buf[54]=m->landed_by;buf[55]=m->mimicked;for(unsigned k=0;k<4;++k)buf[56+k]=own_pp(m,k);buf[60]=m->loafing;buf[61]=m->entrance;buf[62]=m->shielded;n=63;MIX(n);put16(buf,m->carried);put16(buf+2,m->choice_move);put16(buf+4,m->picked);buf[6]=m->sketched;n=7;MIX(n);
    }
#undef MIX
    return h;
}
static uint8_t flip(uint8_t pos){return pos<4?(uint8_t)(pos^2u):pos;}
void c3_general_battle_mirror(const C3GeneralBattle *in,C3GeneralBattle *out)
{
    if(!in||!out)return;
    if(out!=in)*out=*in;
    C3GeneralMon tmp[C3_GB_PARTY];
    memcpy(tmp,out->party[0],sizeof tmp);memcpy(out->party[0],out->party[1],sizeof tmp);memcpy(out->party[1],tmp,sizeof tmp);
    for(unsigned s=0;s<2;++s)for(unsigned i=0;i<C3_GB_PARTY;++i){C3GeneralMon *m=&out->party[s][i];
        if(m->charge)m->charge_target=flip(m->charge_target);
        if(m->trapped_by)m->trapped_by=(uint8_t)(flip(m->trapped_by-1u)+1u);
        if(m->locked_by)m->locked_by=(uint8_t)(flip(m->locked_by-1u)+1u);
        if(m->seeded_by)m->seeded_by=(uint8_t)(flip(m->seeded_by-1u)+1u);
        if(m->love)m->love=(uint8_t)(flip(m->love-1u)+1u);
        if(m->hit_physical_by)m->hit_physical_by=(uint8_t)(flip(m->hit_physical_by-1u)+1u);
        if(m->hit_special_by)m->hit_special_by=(uint8_t)(flip(m->hit_special_by-1u)+1u);
        if(m->bound_by)m->bound_by=(uint8_t)(flip(m->bound_by-1u)+1u);
        if(m->bide_by)m->bide_by=(uint8_t)(flip(m->bide_by-1u)+1u);
        if(m->landed_by)m->landed_by=(uint8_t)(flip(m->landed_by-1u)+1u);
        if(m->rampage)m->lock_target=(uint8_t)flip(m->lock_target);}
    {uint8_t q=out->safeguard[0];out->safeguard[0]=out->safeguard[1];out->safeguard[1]=q;
     q=out->mist[0];out->mist[0]=out->mist[1];out->mist[1]=q;
     q=out->spikes[0];out->spikes[0]=out->spikes[1];out->spikes[1]=q;
     /* A position + 1: the two sides' are two apart. */
     q=out->follow[0];out->follow[0]=(uint8_t)(out->follow[1]?out->follow[1]-2u:0);out->follow[1]=(uint8_t)(q?q+2u:0);}
#define SWAP(f,type) do{type v=out->f[q];out->f[q]=out->f[q+2];out->f[q+2]=v;}while(0)
    for(unsigned q=0;q<2;++q){SWAP(wish,uint8_t);SWAP(wish_by,uint8_t);SWAP(future,uint8_t);SWAP(future_by,uint8_t);SWAP(future_move,uint16_t);SWAP(future_damage,uint32_t);}
#undef SWAP
    for(unsigned q=0;q<4;++q)if(out->future_move[q])out->future_by[q]=flip(out->future_by[q]);
    for(unsigned q=0;q<2;++q){unsigned char f[sizeof out->faced[0]];
        memcpy(f,out->faced[q],sizeof f);memcpy(out->faced[q],out->faced[q+2],sizeof f);memcpy(out->faced[q+2],f,sizeof f);}
    uint8_t t;
    t=out->party_count[0];out->party_count[0]=out->party_count[1];out->party_count[1]=t;
    for(unsigned k=0;k<2;++k){t=out->active[0][k];out->active[0][k]=out->active[1][k];out->active[1][k]=t;
        t=out->screens[0][k];out->screens[0][k]=out->screens[1][k];out->screens[1][k]=t;}
    for(unsigned i=0;i<C3_GB_PARTY;++i){t=out->owner[0][i];out->owner[0][i]=out->owner[1][i];out->owner[1][i]=t;}
    char name[C3_GB_NAME];
    memcpy(name,out->side_name[0],C3_GB_NAME);memcpy(out->side_name[0],out->side_name[1],C3_GB_NAME);memcpy(out->side_name[1],name,C3_GB_NAME);
    if(out->outcome==C3_GB_WON)out->outcome=C3_GB_LOST;else if(out->outcome==C3_GB_LOST)out->outcome=C3_GB_WON;
    out->viewer^=1u;
    for(unsigned i=0;i<out->info.party_count&&i<C3_GB_PARTY;++i){out->info.species[i]=0;out->info.levels[i]=0;}
    out->info.party_count=out->party_count[1];
    for(unsigned i=0;i<out->party_count[1];++i){out->info.species[i]=out->party[1][i].species;out->info.levels[i]=out->party[1][i].level;}
    for(uint32_t i=0;i<out->event_count;++i){C3GeneralEvent *ev=&out->events[i];
        ev->actor=flip(ev->actor);ev->target=flip(ev->target);
        if(ev->play_by){ev->play_by=(uint8_t)(flip(ev->play_by-1u)+1u);ev->play_at=flip(ev->play_at);}
        if(ev->part_by){ev->part_by=(uint8_t)(flip(ev->part_by-1u)+1u);ev->part_at=flip(ev->part_at);}
        ev->hidden=(uint8_t)((ev->hidden<<2|ev->hidden>>2)&15u);
        for(unsigned k=0;k<2;++k){uint16_t x=ev->hp[k];ev->hp[k]=ev->hp[k+2];ev->hp[k+2]=x;
            x=ev->max_hp[k];ev->max_hp[k]=ev->max_hp[k+2];ev->max_hp[k+2]=x;
            uint8_t y=ev->mon[k];ev->mon[k]=ev->mon[k+2];ev->mon[k+2]=y;
            y=ev->level[k];ev->level[k]=ev->level[k+2];ev->level[k+2]=y;}}
}

/* ---- writeback ----------------------------------------------------------- */

static C3MoveForgetPrompt forget_prompt;static void *forget_context;
void c3_general_set_forget_prompt(C3MoveForgetPrompt prompt,void *context){forget_prompt=prompt;forget_context=context;}
int c3_battle_pack_move_is_hm(const C3BattlePack *p,uint16_t id){const uint8_t *m=p&&p->bytes?move_row(p,id):NULL;return m&&m[0x12]==1;}
int c3_battle_pack_set_move(const C3BattlePack *p,uint8_t r[C3_GB_POKEMON_SIZE],unsigned slot,uint16_t id)
{
    if(!p||!r||slot>3||!move_row(p,id))return 0;
    uint8_t *w=r+0x78+4*slot;put16(w,id);w[2]=(uint8_t)move_pp(p,id,0);w[3]=0;return 1;
}
/* A level's move for record r (four known: the prompt). Returns the slot it
 * went into (forgot = the move replaced, 0 for a free slot), or -1. */
static int learn_move(const C3BattlePack *p,uint8_t r[C3_GB_POKEMON_SIZE],uint16_t id,uint16_t *forgot)
{
    int free_slot=-1;*forgot=0;
    for(unsigned k=0;k<4;++k){uint16_t have=be16(r+0x78+4*k);if(!have&&free_slot<0)free_slot=(int)k;}
    if(free_slot<0){
        if(!forget_prompt)return -1;
        int slot=forget_prompt(forget_context,p,r,id);
        if(slot<0||slot>3||c3_battle_pack_move_is_hm(p,be16(r+0x78+4*slot)))return -1;
        *forgot=be16(r+0x78+4*slot);free_slot=slot;
    }
    c3_battle_pack_set_move(p,r,(unsigned)free_slot,id);
    return free_slot;
}
static uint32_t exp_for(const C3BattlePack *p,unsigned group,unsigned level)
{return be32(p->bytes+p->growth_at+(group<8?group:0)*GROWTH_ROW+(level>100?100:level)*4u);}
int c3_general_battle_writeback(const C3GeneralBattle *b,const C3BattlePack *p,
    uint8_t party[C3_GB_PARTY][C3_GB_POKEMON_SIZE],C3GeneralRewards *rw)
{
    if(!b||!p||!party||!rw||b->magic!=MAGIC||b->outcome==C3_GB_RUNNING)return 0;
    C3GeneralRewards out;memset(&out,0,sizeof out);
    out.result_code=b->outcome==C3_GB_WON?2u:3u;
    out.wipeout=b->outcome!=C3_GB_WON&&b->info.wipeout;
    memcpy(out.balls_used,b->balls_used,sizeof out.balls_used);
    for(unsigned i=0;i<b->party_count[1];++i)if(b->caught[i])out.caught[out.caught_count++]=(uint8_t)i;
    /* A CPU trainer fought on the hero's side: the hero copy is untouched
     * and the result says which side won (2 side 0, 3 side 1). */
    if(b->info.cpu_side0){out.wipeout=0;*rw=out;return 1;}
    /* scriptAddPremium writes the save's flag 0A9E, not the fight hero
     * copy, so backSaveDataFlag does not discard it. */
    if(pays_premium(b))out.premium=prize_money(b);
    for(unsigned i=0;i<b->party_count[0];++i)
        if(be16(party[b->party[0][i].party_slot])!=b->party[0][i].species)return 0;
    /* backSaveDataFlag clear: the hero copy (party, money) is discarded. */
    if(!b->info.back_save){*rw=out;return 1;}
    out.written=1;
    if(pays_prize(b))out.prize=prize_money(b);
    for(unsigned i=0;i<b->party_count[0];++i){
        const C3GeneralMon *m=&b->party[0][i];uint8_t *r=party[m->party_slot];unsigned slot=m->party_slot;
        uint32_t before=be32(r+0x5c),gain=m->exp>before?m->exp-before:0;
        put16(r+0x8a,m->hp);
        /* fightTrainerBackFightPokemonToTemotiPokemon copies the battle
         * record whole: an item taken with Thief or Covet is kept. */
        put16(r+0x88,m->held_item);
        /* The moves its levels brought, in order; one the player was never
         * asked about is asked now. */
        unsigned fresh=0; /* slots filled here, with their full PP */
        for(unsigned j=0;j<4;++j)if(m->sketched>>j&1u)c3_battle_pack_set_move(p,r,j,m->own_moves[j]);
        for(unsigned k=0;k<b->learn_count;++k){const C3GeneralLearn *w=&b->learn[k];uint16_t forgot=w->forgot;int at=-1;
            if(w->mon!=i)continue;
            if(w->state==C3_GB_LEARN_DONE)c3_battle_pack_set_move(p,r,w->slot,w->move);
            else if(w->state==C3_GB_LEARN_REFUSED||(at=learn_move(p,r,w->move,&forgot))<0){
                if(out.skipped_count[slot]<4)out.skipped[slot][out.skipped_count[slot]++]=w->move;
                continue;}
            if(out.learned_count[slot]<4){out.forgot[slot][out.learned_count[slot]]=forgot;out.learned[slot][out.learned_count[slot]++]=w->move;}
            if(at>=0)fresh|=1u<<at;}
        /* Again, for a Sketch learned in this battle and used in it. */
        for(unsigned j=0;j<4;++j)if(m->sketched>>j&1u&&!(fresh>>j&1u))c3_battle_pack_set_move(p,r,j,m->own_moves[j]);
        if(r[0xcd]!=1){ /* never a record marked as illegal */
            put16(r+0xb0,m->friendship);if(m->shadow)put16(r+0xe4,m->friend_pool);}
        for(unsigned j=0;j<4;++j)if(m->own_moves[j]&&!(fresh>>j&1u))r[0x7a+4*j]=own_pp(m,j);
        /* Persistent condition: a fainted Pokemon keeps none. */
        write_condition(r+REC_CONDITION,m->hp?status_to_record(m->status):0,m->status_turns);
        for(unsigned j=0;j<6;++j)if(m->ev_gain[j])put16(r+0x98+2*j,be16(r+0x98+2*j)+m->ev_gain[j]);
        if(m->shadow&&m->dp_max>0)put32(r+0xdc,(uint32_t)m->dp);
        if(m->shadow)write_condition(r+REC_HYPER,m->hyper?JOUTAI_HYPER:0,0);
        out.exp[slot]=gain;
        if(!gain)continue;
        if(m->shadow){put32(r+0xe0,be32(r+0xe0)+gain);continue;}
        uint32_t cap=exp_for(p,m->growth,100),exp=before+gain>cap?cap:before+gain;
        put32(r+0x5c,exp);
        if(m->grown){
            /* Level and stats as the battle left them (HP is above). */
            for(unsigned j=0;j<6;++j)put16(r+0x8c+2*j,m->stats[j]);
            r[0x60]=m->level;out.levels_gained[slot]=m->grown;
        }
    }
    *rw=out;return 1;
}

/* pokemonCreate's PokemonBios for a snagged opponent, then
 * pokemonSetDarkPokemonStatus (pokemon_range_8011F77C.c). heroCatchPokemon
 * copies the battle PokemonBios as it is at the throw (pokemonBiosCopy, then
 * pokemonSetCatchStatus writes only the catch fields 0x71-0x76), so the record
 * keeps the HP at the throw, the persistent condition and the current PP;
 * fn_80213A78 zeroes HP (status 0x83) and runs pokemonInitJoutai only on the
 * battle copy afterwards. Stat stages and volatile conditions are not in a
 * PokemonBios. */
int c3_general_snag_record(const C3BattlePack *p,const C3GeneralBattle *b,unsigned index,
                           const C3SnagOwner *o,uint16_t gauge,uint32_t seed,uint8_t r[C3_GB_POKEMON_SIZE])
{
    if(!p||!b||!o||!r||b->magic!=MAGIC||index>=b->party_count[1]||!b->caught[index])return 0;
    const C3GeneralMon *m=&b->party[1][index];
    if(!species_row(p,m->species)||!m->shadow||!b->caught_hp[index]||b->caught_hp[index]>m->max_hp)return 0;
    memset(r,0,C3_GB_POKEMON_SIZE);
    C3BattleRng rng;c3_battle_rng_init(&rng,seed);uint32_t pid=0;
    for(unsigned tries=0;tries<4096;++tries){uint16_t hi,lo;
        if(!c3_battle_rng_next16(&rng,&lo)||!c3_battle_rng_next16(&rng,&hi))return 0;
        pid=(uint32_t)hi<<16|lo;if(pid%25u==m->nature)break;}
    put16(r,m->species);put32(r+4,pid);memcpy(r+8,o->attest,4);
    put16(r+0x0c,o->floor);r[0x0e]=m->level;r[0x0f]=b->caught[index];
    put32(r+0x14,o->trainer_id);memcpy(r+0x18,o->name,0x16);
    for(unsigned i=0;i<10&&m->name[i]&&m->name[i]!='?';++i){put16(r + 0x2e + (2*i),(uint8_t)m->name[i]);put16(r + 0x44 + (2*i),(uint8_t)m->name[i]);}
    put32(r+0x5c,exp_for(p,m->growth,m->level));r[0x60]=m->level;
    write_condition(r+REC_CONDITION,status_to_record(m->status),m->status_turns);
    /* The record keeps the Pokemon's own moves (the snag only clears
     * fightTrainerPokemonDataId); Shadow Rush and "????" are what it shows. */
    for(unsigned j=0;j<4;++j)if(m->own_moves[j]){put16(r+0x78+4*j,m->own_moves[j]);r[0x7a+4*j]=own_pp(m,j);}
    put16(r+0x88,m->held_item);
    put16(r+0x8c,m->max_hp);for(unsigned j=1;j<6;++j)put16(r+0x8c+2*j,m->stats[j]);
    put16(r+0x8a,b->caught_hp[index]);
    for(unsigned j=0;j<6;++j){put16(r+0x98+2*j,m->evs[j]);put16(r+0xa4+2*j,m->ivs[j]);}
    put16(r+0xb0,m->friendship);
    put16(r+0xd8,m->shadow);put32(r+0xdc,(uint32_t)gauge*100u);put32(r+0xe0,0);
    return 1;
}

/* _expRecover (pokemon_relive.c): each level also raises friendship (filter
 * 0), as in battle. It pays `add` experience into one party
 * record a level at a time. Each level reached sets the experience to that
 * level's threshold, recomputes the stats (the writeback's stat rule and HP
 * carry) and tries the species' level-up moves for the new level
 * (pokemonGetOboeWazaDataId): a move the Pokemon lacks goes into a free slot
 * with its full PP; with four moves known the bound forget prompt asks which
 * to forget (evolutionWazaLearn with cbWazaForget), else it is skipped. The remainder that does not reach a level is added and the
 * stored-up experience (status 0xC6, +0xE0) is cleared; at level 100 the
 * loop stops and leaves it, as the original does. */
int c3_battle_pack_recover_exp(const C3BattlePack *p,uint8_t r[C3_GB_POKEMON_SIZE],uint32_t add,C3ExpRecovery *out)
{
    C3ExpRecovery o;memset(&o,0,sizeof o);
    if(!p||!r||!out)return 0;
    uint16_t species=be16(r);const uint8_t *s=species_row(p,species);
    if(!s)return 0;
    unsigned group=s[0];uint32_t rest=add;
    for(;;){
        if(!rest){put32(r+0xe0,0);break;}
        unsigned level=r[0x60];
        if(level>=100)break;
        uint32_t exp=be32(r+0x5c),next=exp_for(p,group,level+1);
        exp+=rest;
        if(exp<next){put32(r+0x5c,exp);rest=0;continue;}
        rest=exp-next;put32(r+0x5c,next);o.level_up=1;
        ++level;
        unsigned nature=be32(r+4)%25u,old_max=be16(r+0x8c);
        for(unsigned j=0;j<6;++j)
            put16(r+0x8c+2*j,(unsigned)compute_stat(j,be16(s+0x84+2*j),be16(r+0xa4+2*j)&31u,be16(r+0x98+2*j),level,nature));
        unsigned new_max=be16(r+0x8c),hp=be16(r+0x8a);
        if(hp)hp+=new_max>old_max?new_max-old_max:0;
        put16(r+0x8a,hp>new_max?new_max:hp);
        r[0x60]=(uint8_t)level;
        if(be16(r+0x8a)&&r[0xcb]!=1&&r[0xcd]!=1){static const uint8_t change[3]={5,3,2}; /* friend filter 0 */
            put16(r+0xb0,c3_friendship_after(be16(r+0xb0),0,0,be16(r+0x88)==C3_FRIEND_SOOTHE_BELL,r[0x0f]==C3_FRIEND_LUXURY_BALL,change));}
        if(o.level_count<C3_EXP_RECOVERY_MAX)o.levels[o.level_count++]=(uint8_t)level;
        for(unsigned j=0;j<20;++j){const uint8_t *l=s+0xba+4*j;uint16_t id=be16(l+2);
            if(l[0]!=level||!id||id>=p->moves)continue;
            int known=0;uint16_t forgot;
            for(unsigned k=0;k<4;++k)known|=be16(r+0x78+4*k)==id;
            if(known)continue;
            if(learn_move(p,r,id,&forgot)<0){if(o.skipped_count<C3_EXP_RECOVERY_MAX)o.skipped[o.skipped_count++]=id;continue;}
            if(o.learned_count<C3_EXP_RECOVERY_MAX){o.forgot[o.learned_count]=forgot;o.learned[o.learned_count]=id;o.learned_level[o.learned_count++]=(uint8_t)level;}
        }
    }
    *out=o;return 1;
}

/* ---- gift Pokemon (fn_801CADA8) ------------------------------------------ */

/* The heroPokemonGet* arguments (retail 80130660..80130CD8). moves[0] 0:
 * pokemonCreate's level-up moves; exp 0: the level's; ot_message 0: the
 * hero's name, ID and sex (heroCatchPokemon); attest 0: the save's, else
 * gamedataAttestCreate(attest, 3, the save's area, its language). */
static const struct {
    uint16_t species; uint8_t level; uint16_t moves[4]; uint32_t exp; uint8_t friendship;
    uint8_t place, ot_sex; uint16_t ot_message; uint32_t ot_id; int8_t sex;
    uint8_t attest; uint16_t item; uint8_t memo, box;
} gifts[7]={
    {0,0,{0},0,0,0,0,0,0,0,0,0,0,0},
    {0x0c5,26,{0x2c,0x122,0x10d,0x121},0x4a6f,0xdc,0xfe,0,0,0,0,0,0,0,0}, /* Blacky: Umbreon */
    {0x0c4,25,{0x5d,0xd8,0x73,0x10e},0x3ff4,0xdc,0xfe,0,0,0,0,0,0,0,0},   /* Eifie: Espeon */
    {0x161,13,{0},0,0x46,0xfe,0,0x12ac,0x911d,-1,0,0,1,1},                 /* Prasle: Plusle, DUKING */
    {0x0fa,70,{0},0,0x46,0xff,0,0x12ad,0x2740,-1,8,0,1,1},                 /* Houou: Ho-Oh */
    {0x019,10,{0},0,0x46,0xff,0,0x12ae,0x7991,-1,9,0xca,1,1},              /* Pikachu, holding item 0xCA */
    {0x0fb,10,{0},0,0x46,0xff,1,0x12af,0x7991,-1,9,0,1,1},                 /* Celebi */
};
/* pokemonSetStatus 0x76/0x77 (LenCpy): at most ten characters, zero-filled. */
static void gift_name(uint8_t out[0x16],const uint8_t *in)
{
    memset(out,0,0x16);
    for(unsigned i=0;i<10&&(in[2*i]|in[2*i+1]);++i){out[2*i]=in[2*i];out[2*i+1]=in[2*i+1];}
}
/* pokemonWazaCheckValid: a move other than 0 and 0x163. */
static int gift_move_valid(uint16_t id){return id&&id!=0x163u;}
/* pokemonSetWazaStatus(obj, id, 1): a known move is skipped; otherwise the
 * first free slot takes it, else the moves shift up and it takes slot 3. */
static void gift_learn(const C3BattlePack *p,uint8_t r[C3_GB_POKEMON_SIZE],uint16_t id)
{
    for(unsigned k=0;k<4;++k){uint16_t have=be16(r+0x78+4*k);if(gift_move_valid(have)&&have==id)return;}
    for(unsigned k=0;k<4;++k)if(!gift_move_valid(be16(r+0x78+4*k))){c3_battle_pack_set_move(p,r,k,id);return;}
    memmove(r+0x78,r+0x7c,12);c3_battle_pack_set_move(p,r,3,id);
}
/* pokemonResetBasisStatus: the level from the experience
 * (pokemonGetLevelFromExp), its stats and the HP raised by the maximum's
 * increase (pokemonSetLevelBasisStatus; species 0x12F keeps 1). */
static void gift_reset(const C3BattlePack *p,const uint8_t *s,uint8_t r[C3_GB_POKEMON_SIZE])
{
    unsigned level=1,nature=be32(r+4)%25u,old_max=be16(r+0x8c),shedinja=be16(r)==0x12fu;
    while(level<100&&exp_for(p,s[0],level+1)<=be32(r+0x5c))++level;
    r[0x60]=(uint8_t)level;
    for(unsigned j=0;j<6;++j)
        put16(r+0x8c+2*j,compute_stat(j,be16(s+0x84+2*j),be16(r+0xa4+2*j),be16(r+0x98+2*j),level,nature));
    if(shedinja)put16(r+0x8c,1);
    unsigned hp=be16(r+0x8a),max=be16(r+0x8c);
    if(hp||!old_max){hp=shedinja?1u:(uint16_t)(hp+max-old_max);put16(r+0x8a,hp>max?max:hp);}
}
static uint32_t gift_random32(uint16_t (*random16)(void *),void *context)
{
    /* (fn_800E0C54() & 0xFFFF) | (fn_800E0C54() << 16): the right operand,
     * the high half, is drawn first. */
    uint32_t high=random16(context);
    return high<<16|random16(context);
}
int c3_battle_pack_gift_record(const C3BattlePack *p,unsigned kind,const C3GiftHero *hero,
                               C3GiftMessage message,void *message_context,
                               uint16_t (*random16)(void *context),void *random_context,
                               uint8_t r[C3_GB_POKEMON_SIZE],C3GiftInfo *info)
{
    if(!p||!p->bytes||kind<1||kind>6||!hero||!random16||!r)return 0;
    const uint8_t *s=species_row(p,gifts[kind].species);
    uint8_t text[0x16],ot_name[0x16];
    if(!s)return 0;
    unsigned level=gifts[kind].level,own=gifts[kind].ot_message!=0;
    uint32_t trainer=own?gifts[kind].ot_id:hero->trainer_id;
    if(own){if(!message||!message(message_context,gifts[kind].ot_message,text))return 0;gift_name(ot_name,text);}
    else memcpy(ot_name,hero->name,sizeof ot_name);
    /* pokemonInit: everything clear but the trainer sex (2), +0xD0 (0xFF)
     * and the heart gauge (-100). */
    memset(r,0,C3_GB_POKEMON_SIZE);
    r[0x10]=2;r[0xd0]=0xff;put32(r+0xdc,(uint32_t)-100);
    /* pokemonCreate */
    put16(r,gifts[kind].species);
    put32(r+4,gift_random32(random16,random_context));
    if(gifts[kind].attest){r[8]=gifts[kind].attest;r[9]=3;r[10]=hero->attest[2];r[11]=hero->attest[3];}
    else memcpy(r+8,hero->attest,4);
    if(message&&message(message_context,be32(s+0x18),text))gift_name(r+0x2e,text);
    else{const uint8_t *name=p->bytes+p->names_at+gifts[kind].species*C3_GB_NAME;
        for(unsigned i=0;i<10&&i<C3_GB_NAME&&name[i];++i)put16(r + 0x2e + 2*i,name[i]);}
    memcpy(r+0x44,r+0x2e,0x16);
    r[0x60]=(uint8_t)level;
    unsigned iv=random16(random_context);
    put16(r+0xa4,iv&31u);put16(r+0xa6,(iv>>5)&31u);put16(r+0xa8,(iv>>10)&31u);
    iv=random16(random_context);
    put16(r+0xae,iv&31u);put16(r+0xaa,(iv>>5)&31u);put16(r+0xac,(iv>>10)&31u);
    put32(r+0x5c,exp_for(p,s[0],level));
    put16(r+0xb0,be16(s+8)>255u?255u:be16(s+8));
    if(random16(random_context)&1u)r[0xcc]=s[0x33]?1:0;
    /* pokemonOboeWaza for each level up to the gift's: that level's rows in
     * table order, until a row without a move. */
    for(unsigned l=1;l<=level;++l)
        for(unsigned j=0;j<20;++j){const uint8_t *row=s+0xba+4*j;uint16_t id=be16(row+2);
            if(row[0]!=l)continue;
            if(!id)break;
            if(id<p->moves)gift_learn(p,r,id);
        }
    gift_reset(p,s,r);
    /* The gift's own fields (pokemonWazaCreate, pokemonCreateRndFit with
     * no shiny personality for its trainer, experience, friendship, held
     * item), pokemonResetBasisStatus and the catch status. */
    if(gifts[kind].moves[0])for(unsigned k=0;k<4;++k)c3_battle_pack_set_move(p,r,k,gifts[kind].moves[k]);
    unsigned ratio=s[2],fixed=ratio==0||ratio==254||ratio==255;
    uint32_t pid=0;unsigned tries;
    for(tries=0;tries<65536u;++tries){
        pid=gift_random32(random16,random_context);
        if(gifts[kind].sex>=0&&!fixed&&(ratio>(pid&255u)?1:0)!=(unsigned)gifts[kind].sex)continue;
        if(((trainer>>16)^(trainer&0xffffu)^(pid>>16)^(pid&0xffffu))<8u)continue;
        break;
    }
    if(tries==65536u)return 0;
    put32(r+4,pid);
    if(gifts[kind].exp)put32(r+0x5c,gifts[kind].exp);
    put16(r+0xb0,gifts[kind].friendship);
    if(gifts[kind].item)put16(r+0x88,gifts[kind].item);
    gift_reset(p,s,r);
    put16(r+0x0c,gifts[kind].place);r[0x0e]=r[0x60];r[0x0f]=4;
    r[0x10]=own?gifts[kind].ot_sex:hero->sex;
    put32(r+0x14,trainer);memcpy(r+0x18,ot_name,0x16);
    if(info){info->species=gifts[kind].species;info->level=r[0x60];info->memo=gifts[kind].memo;info->box=gifts[kind].box;}
    return 1;
}
