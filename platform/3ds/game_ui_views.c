#include "game_ui_views.h"
#include "colosseum3ds/floor_profile.h"
#include "n3ds_platform.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *pokemon_name(uint16_t species)
{
    switch(species) {case 197:return "UMBREON";case 196:return "ESPEON";default:return "POKEMON";}
}

static void experience(C3BottomUi *ui,const C3GamePokemon *pokemon,int x,int y,int width,int label)
{
    uint32_t progress,range;
    if(!c3_game_pokemon_experience(pokemon,&progress,&range))return;
    if(label){
        c3_ui_text(ui,x,y-6,32,1,"EXP",C3_UI_GOLD);x+=35;width-=35;
        if(pokemon->level==100){c3_ui_text_right(ui,x+width,y-6,32,"MAX",C3_UI_MUTED);width-=35;}
    }
    c3_ui_experience(ui,x,y,width,progress,range);
}

uint32_t c3_field_ui_identity(PausePage page,const C3FieldStoryView *story)
{
    uint32_t id=(uint32_t)page*0x100000u+(story?story->message_id:0)+1u;
    if(page==PAUSE_CLOSED&&story){
        if(story->blocked[0])id^=0x40000000u;
        else if(!story->dialogue)id=0;
    }
    return id;
}

void c3_field_ui_draw_to(C3BottomUi *ui,const C3GameSummary *summary,FieldPhase phase,PausePage page,
                         unsigned selection,int yes,const char *message,const C3FieldStoryView *story,
                         C3UiPager *pager)
{
    char text[160],value[48];
    c3_ui_pager_sync(pager,c3_field_ui_identity(page,story));
    snprintf(text,sizeof text,"%s   $%lu   %lu:%02lu",summary->name,(unsigned long)summary->money,
        (unsigned long)(summary->play_seconds/3600u),(unsigned long)(summary->play_seconds/60u%60u));
    c3_ui_header(ui,c3_floor_label(summary->floor)?c3_floor_label(summary->floor):"UNKNOWN AREA",text);
    if(phase==FIELD_SETUP||phase==FIELD_ARRIVAL||phase==FIELD_ARRIVAL_OUT){
        c3_ui_panel(ui,7,64,306,90);
        c3_ui_text(ui,20,80,280,3,phase==FIELD_SETUP?"Loading the area...":"Arriving...",C3_UI_WHITE);
    }else if(page==PAUSE_CLOSED&&story&&story->blocked[0]&&
             (!story->battle_id||story->battle_refused==story->battle_id)){
        /* A waiting story battle starts at once, as the original's does;
         * only a battle this build cannot play stays here with its reason. */
        c3_ui_dialogue(ui,pager,story->blocked,0,0);
        if(!pager->more)c3_ui_footer(ui,"X / START: main menu");
    }else if(page==PAUSE_CLOSED&&story&&story->dialogue){
        c3_ui_dialogue(ui,pager,story->message,story->choice,!story->choice_no);
    }else if(page==PAUSE_CLOSED){
        /* Only when the P*DA hub cannot be shown (the field scene draws it
         * in its place): a short status, no party panel. */
        c3_ui_text(ui,18,80,284,1,story&&!story->control?"An event is running...":"Circle Pad / D-pad: move",C3_UI_MUTED);
        c3_ui_footer(ui,"A: talk / inspect   X / START: menu");
    }else if(page==PAUSE_MAIN){
        static const char *const labels[]={"RESUME","POKEMON","SAVE","MAIN MENU"};
        c3_ui_panel(ui,9,58,302,151);
        for(unsigned i=0;i<4;++i)c3_ui_row(ui,68+(int)i*32,labels[i],i==selection,0);
        c3_ui_footer(ui,"A: choose   B: resume");
    }else if(page==PAUSE_PARTY){
        c3_ui_panel(ui,9,56,302,157);
        for(unsigned i=0,row=0;i<6;++i)if(summary->party[i].species){
            snprintf(text,sizeof text,"%s Lv.%u",pokemon_name(summary->party[i].species),summary->party[i].level);
            snprintf(value,sizeof value,"%u/%u HP",summary->party[i].hp,summary->party[i].max_hp);
            int y=62+(int)row++*24;
            c3_ui_row_value(ui,y,text,value,0,0);
            experience(ui,&summary->party[i],26,y+18,273,1);
        }
        c3_ui_footer(ui,"B: back");
    }else if(page==PAUSE_SAVE||page==PAUSE_LEAVE){
        c3_ui_dialogue(ui,pager,page==PAUSE_SAVE?
            "Save your game here? Continue resumes at this area's entrance. Your party and progress will be kept.":
            "Return to the main menu? Unsaved progress will be lost.",1,yes);
        if(!pager->more)c3_ui_footer(ui,"A: confirm   B: cancel");
    }else{
        c3_ui_dialogue(ui,pager,message,0,0);
        if(!pager->more)c3_ui_footer(ui,"A / B: back");
    }
}

int c3_field_top_dialogue_active(FieldPhase phase,PausePage page,const C3FieldStoryView *story)
{
    /* Mirrors c3_field_ui_draw_to's story-message branch. */
    return page==PAUSE_CLOSED&&story&&story->dialogue&&
           phase!=FIELD_SETUP&&phase!=FIELD_ARRIVAL&&phase!=FIELD_ARRIVAL_OUT&&
           !(story->blocked[0]&&(!story->battle_id||story->battle_refused==story->battle_id));
}

static int top_choice_open(const C3TopDialogue *d,const C3FieldStoryView *story,const C3UiPager *pager)
{return story->choice&&d->complete&&!pager->more;}

void c3_top_dialogue_tick(C3TopDialogue *d,const C3FieldStoryView *story,const C3UiPager *pager,float seconds)
{
    if(!d||!story||!pager)return;
    if(d->page!=story->page_serial+1u||d->offset!=pager->offset){
        d->page=story->page_serial+1u;d->offset=pager->offset;d->typed=0;d->bob=0;d->complete=!story->message[0];
    }
    if(!(seconds>0.0f))return;
    if(seconds>0.25f)seconds=0.25f;
    if(!d->complete&&d->typed<4096.0f)d->typed+=seconds*60.0f;
    d->bob+=seconds*60.0f;
    while(d->bob>=50.0f)d->bob-=50.0f;
}

/* fn_800FC7E0: the arrow sits 8 + 4cos(pi t/25) below the pen at 640x480. */
static int top_arrow_bob(const C3TopDialogue *d)
{return (int)lrintf(2.0f*cosf(3.14159265f*d->bob/25.0f));}

static int top_arrow_shown(const C3TopDialogue *d,const C3FieldStoryView *story,const C3UiPager *pager)
{return story->message[0]&&d->complete&&(pager->more||story->page_more);}

uint32_t c3_top_dialogue_key(const C3TopDialogue *d,const C3FieldStoryView *story,const C3UiPager *pager)
{
    if(!d||!story||!pager)return 0;
    uint32_t h=2166136261u;
    uint32_t parts[6]={story->page_serial,(uint32_t)pager->offset,d->complete?0xffffffffu:(uint32_t)d->typed,
        top_arrow_shown(d,story,pager)?(uint32_t)(top_arrow_bob(d)+8):0u,
        top_choice_open(d,story,pager)?2u+(uint32_t)!story->choice_no:0u,(uint32_t)story->message_id};
    for(unsigned i=0;i<6;++i){h^=parts[i];h*=16777619u;}
    return h|1u;
}

void c3_top_dialogue_draw(C3BottomUi *ui,C3TopDialogue *d,const C3FieldStoryView *story,C3UiPager *pager)
{
    if(!ui||!d||!story||!pager)return;
    const char *text=story->message;
    size_t length=strlen(text);
    if(pager->offset>length)pager->offset=0;
    if(text[0]){
        /* winMsgDraw -> fn_8001EC08: an untextured black box at window alpha
         * / 2 (0x7F open) around the rect (53,303)-(588,426), solid out to 15
         * px and fading to nothing at 30 px. Built once at half scale. */
        static uint8_t box[92*298*4];static int box_ready;
        if(!box_ready){
            for(int y=0;y<92;++y)for(int x=0;x<298;++x){
                float ox=(float)(x+11)*2.0f+1.0f,oy=(float)(y+136)*2.0f+1.0f;
                float dx=ox<53.0f?53.0f-ox:ox>588.0f?ox-588.0f:0.0f,dy=oy<303.0f?303.0f-oy:oy>426.0f?oy-426.0f:0.0f;
                float dist=sqrtf(dx*dx+dy*dy),f=(30.0f-dist)/15.0f;
                f=f<0.0f?0.0f:f>1.0f?1.0f:f;
                uint8_t *p=box+((size_t)y*298u+(size_t)x)*4u;p[0]=p[1]=p[2]=0;p[3]=(uint8_t)lrintf(127.0f*f);
            }
            box_ready=1;
        }
        c3_ui_rgba(ui,box,298,92,11,136,298,92);
        /* Font 0 at half scale from the pen (53,299); white, no shadow
         * (GSmsgExec leaves the shadow mode at 0); 4 lines a page, as the
         * 121-pixel item holds 4 lines of the 33-pixel pitch. */
        ui->plain_glyphs=1;ui->reveal_on=1;ui->reveal_cut=0;
        ui->reveal=d->typed<0.0f?0u:d->typed>4096.0f?4096u:(unsigned)d->typed;
        ui->pen_x=27;ui->pen_y=149;
        pager->next=pager->offset+c3_ui_text(ui,27,149,272,4,text+pager->offset,0xffffffu);
        pager->more=pager->next<length;
        d->complete=!ui->reveal_cut;
        ui->reveal_on=0;
        if(top_arrow_shown(d,story,pager)){
            const uint8_t *rgba;unsigned w,h;
            if(c3_ui_sprite_pixels(ui->assets,C3_UI_TALK_ARROW,&rgba,&w,&h))
                c3_ui_rgba(ui,rgba,w,h,ui->pen_x+1,ui->pen_y+4+top_arrow_bob(d),(int)w,(int)h);
            else c3_ui_sprite(ui,C3_UI_ARROW,ui->pen_x+1,ui->pen_y+4+top_arrow_bob(d),9,9);
        }
    }else{pager->next=0;pager->more=0;d->complete=1;}
    if(top_choice_open(d,story,pager)){
        /* Menu 0x12 at (50,200): the black fill (sprite 0x155 stretched to
         * 121x66 at item alpha 0xB3), YES and NO at (63,17)/(63,46), the
         * frame (sprite 0x156) over them and the cursor 35 px left of the
         * chosen answer; halved. */
        const uint8_t *rgba;unsigned w,h;
        ui->plain_glyphs=1;
        c3_ui_fill(ui,34,105,61,33,0,0xb3);
        c3_ui_text(ui,56,108,40,1,"YES",0xffffffu);
        c3_ui_text(ui,56,123,40,1,"NO",0xffffffu);
        if(c3_ui_sprite_pixels(ui->assets,C3_UI_CHOICE_FRAME,&rgba,&w,&h))c3_ui_rgba(ui,rgba,w,h,26,101,(int)w,(int)h);
        else c3_ui_panel(ui,26,101,76,42);
        int y=story->choice_no?123:108;
        if(c3_ui_sprite_pixels(ui->assets,C3_UI_CHOICE_CURSOR,&rgba,&w,&h))c3_ui_rgba(ui,rgba,w,h,39,y,(int)w,(int)h);
        else c3_ui_sprite(ui,C3_UI_HAND,39,y+2,15,11);
    }
    ui->plain_glyphs=0;
    d->drawn=c3_top_dialogue_key(d,story,pager);
}

int c3_top_dialogue_filter(const C3TopDialogue *d,uint16_t *pressed)
{
    const uint16_t keys=C3_PAD_A|C3_PAD_B|C3_PAD_UP|C3_PAD_DOWN|C3_PAD_LEFT|C3_PAD_RIGHT;
    if(!d||!pressed||d->complete||!(*pressed&keys))return 0;
    *pressed&=(uint16_t)~keys;
    return 1;
}

void c3_field_ui_hint_to(C3BottomUi *ui,const C3GameSummary *summary,const C3FieldStoryView *story,
                         const C3TopDialogue *d,const C3UiPager *pager)
{
    char text[160];
    snprintf(text,sizeof text,"%s   $%lu   %lu:%02lu",summary->name,(unsigned long)summary->money,
        (unsigned long)(summary->play_seconds/3600u),(unsigned long)(summary->play_seconds/60u%60u));
    c3_ui_header(ui,c3_floor_label(summary->floor)?c3_floor_label(summary->floor):"UNKNOWN AREA",text);
    if(story&&d&&pager&&top_choice_open(d,story,pager)){
        c3_ui_choices(ui,!story->choice_no);
        c3_ui_footer(ui,"D-pad: choose   A: confirm   B: no");
    }else c3_ui_footer(ui,story&&pager&&(pager->more||story->page_more)?"A / B / tap: next":"A / B / tap: continue");
}

void c3_battle_ui_draw_to(C3BottomUi *ui,const C3BattlePreview *b,const C3BattlePreviewTables *t,
    const C3BattlePreviewMenu *m,const C3BattlePresentation *presentation,const char *error,C3UiPager *pager)
{
    char text[192];
    unsigned hp[4];for(unsigned i=0;i<4;++i)hp[i]=presentation?presentation->hp[i]:b->mons[i].hp;
    if(presentation){
        const C3BattlePresentation *p=presentation;
        if(p->cursor<p->count&&p->events[p->cursor].kind==C3_PREVIEW_EVENT_HP&&p->duration_ms){
            const C3BattlePreviewEvent *e=&p->events[p->cursor];
            for(unsigned i=0;i<4;++i){int32_t before=e->hp_before[i],after=e->hp[i];
                hp[i]=(unsigned)(before+(after-before)*(int32_t)p->elapsed_ms/(int32_t)p->duration_ms);}
        }
    }
    for(unsigned i=0;i<4;++i){
        snprintf(text,sizeof text,"%s",c3_battle_preview_name(i));
        c3_ui_hp(ui,5+(int)(i%2)*159,4+(int)(i/2)*46,151,text,hp[i],b->mons[i].maximum_hp);
        if(i<2){
            const unsigned char *p=b->original_request.player_party[i];
            C3GamePokemon pokemon={.species=b->mons[i].species,.level=b->mons[i].level,
                .experience=(uint32_t)p[0x5c]<<24|(uint32_t)p[0x5d]<<16|(uint32_t)p[0x5e]<<8|p[0x5f],
                .shadow_id=(uint16_t)((uint16_t)p[0xd8]<<8|p[0xd9])};
            experience(ui,&pokemon,14+(int)i*159,47,133,0);
        }
    }
    c3_ui_pager_sync(pager,(uint32_t)m->page*0x10000u+(uint32_t)m->event+1u);
    if(error[0]){
        c3_ui_message(ui,pager,error,105,5);c3_ui_footer(ui,"B / X: return - saved game unchanged");
        return;
    }
    switch(m->page){
    case C3_PREVIEW_MENU_EVENTS:
        if(m->event<b->event_count)c3_ui_message(ui,pager,b->events[m->event].text,105,5);
        c3_ui_footer(ui,pager->more?"A / B: more   X: leave":"A / B: continue   X: leave preview");break;
    case C3_PREVIEW_MENU_MOVE:{
        const C3BattlePreviewMon *p=&b->mons[m->actor];uint8_t mask=c3_battle_preview_legal_moves(b,t,m->actor);
        snprintf(text,sizeof text,"%s - choose a move",c3_battle_preview_name(m->actor));
        c3_ui_text(ui,15,94,290,1,text,C3_UI_GOLD);c3_ui_panel(ui,7,111,306,102);
        if(!mask)c3_ui_row(ui,120,"STRUGGLE (no usable moves)",1,0);
        else for(unsigned i=0;i<4;++i){
            snprintf(text,sizeof text,"%u/%u PP",p->moves[i].pp,p->moves[i].maximum_pp);
            c3_ui_row_value(ui,116+(int)i*23,c3_battle_preview_move_name(p->moves[i].id),text,m->selection==i,!(mask&(1u<<i)));
        }
        c3_ui_footer(ui,"A: confirm   B: back   X: leave");break;
    }
    case C3_PREVIEW_MENU_TARGET:
        c3_ui_text(ui,15,94,290,1,"Choose a target",C3_UI_GOLD);
        c3_ui_panel(ui,7,111,306,102);
        for(unsigned i=2;i<4;++i){
            snprintf(text,sizeof text,b->mons[i].hp?"%u HP":"FAINTED",b->mons[i].hp);
            c3_ui_row_value(ui,125+(int)(i-2)*35,c3_battle_preview_name(i),text,m->target==i,!b->mons[i].hp);
        }
        c3_ui_footer(ui,"A: confirm   B: change move   X: leave");break;
    case C3_PREVIEW_MENU_CONFIRM:
        c3_ui_text(ui,15,94,290,1,"Execute these commands?",C3_UI_GOLD);
        c3_ui_panel(ui,7,111,306,102);
        for(unsigned i=0;i<2;++i)if(b->mons[i].hp){
            const C3BattlePreviewCommand *c=&m->commands[i];uint16_t id=c->slot==4?165:b->mons[i].moves[c->slot].id;
            snprintf(text,sizeof text,"%s: %s",c3_battle_preview_name(i),c3_battle_preview_move_name(id));
            c3_ui_text(ui,19,116+(int)i*43,280,1,text,C3_UI_WHITE);
            if(id!=115&&id!=270&&id!=289){
                snprintf(text,sizeof text,"Target: %s",c3_battle_preview_name(c->target));
                c3_ui_text(ui,28,133+(int)i*43,270,1,text,C3_UI_MUTED);
            }
        }
        c3_ui_footer(ui,"A: execute turn   B: revise   X: leave");break;
    case C3_PREVIEW_MENU_RESULT:
        snprintf(text,sizeof text,"PREVIEW %s\nYour commands completed this preview. The Story battle is pending. No HP, PP, money, experience or story flags were saved.",
            b->outcome==C3_PREVIEW_PLAYER_WON?"WIN":b->outcome==C3_PREVIEW_PLAYER_LOST?"LOSS":"DRAW");
        c3_ui_message(ui,pager,text,105,5);c3_ui_footer(ui,pager->more?"A / B: more":"A / B: return");break;
    case C3_PREVIEW_MENU_LEAVE:
        c3_ui_message(ui,pager,"Leave the preview? All preview changes will be discarded.",105,5);
        c3_ui_footer(ui,"A: leave   B: continue playing");break;
    default:break;
    }
}
