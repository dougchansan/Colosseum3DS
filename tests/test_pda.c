/* Reuse the existing synthetic card/initialization fixture and codec helpers. */
#define main c3_game_state_fixture_main
#include "test_game_state.c"
#undef main
#include "ingame_menu.h"
#include "colosseum3ds/story.h"

static C3IngameEvent tap(C3IngameMenu *m,C3GameState *state,uint16_t button)
{
    C3N3dsInput input={.held=button,.pressed=button};C3IngameEvent e=c3_ingame_update(m,state,&input,1.0f/60.0f);
    input.held=input.pressed=0;c3_ingame_update(m,state,&input,1.0f/60.0f);return e;
}
static void runtime_events(const char *pack_path,const C3PdaAssets *assets)
{
    C3GameState state={0};char error[192];CHECK(c3_game_state_new(&state,"WES",7,pack_path,error));
    uint8_t *before=malloc(C3_SAVE_BODY_SIZE),*after=malloc(C3_SAVE_BODY_SIZE);CHECK(before&&after);
    memcpy(before,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE);memcpy(after,before,C3_SAVE_BODY_SIZE);
    after[0x7f3]^=1;CHECK(c3_game_state_add_play_time(&state,5));
    CHECK(c3_game_state_inventory_commit(&state,before,after,C3_SAVE_BODY_SIZE));
    C3GameSummary summary;CHECK(c3_game_state_summary(&state,&summary)&&summary.play_seconds==5);
    CHECK(!c3_game_state_inventory_commit(&state,before,after,C3_SAVE_BODY_SIZE));
    memcpy(before,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE);memcpy(after,before,C3_SAVE_BODY_SIZE);
    after[0x70]^=1;CHECK(!c3_game_state_inventory_commit(&state,before,after,C3_SAVE_BODY_SIZE));
    CHECK(!memcmp(before,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE));
    C3IngameMenu menu;c3_ingame_init(&menu,&state);c3_ingame_set_assets(&menu,assets);
    menu.page=C3_GAME_POKEMON;menu.detail=0;uint16_t species;uint32_t pid,trainer;uint8_t pokemon[312];
    CHECK(c3_game_state_pokemon(&state,0,pokemon));
    CHECK(c3_ingame_preview_identity(&menu,&state,&species,&pid,&trainer));
    CHECK(species==197&&pid==c3_pda_be32(pokemon+4)&&trainer==c3_pda_be32(pokemon+0x14));
    CHECK(tap(&menu,&state,C3_PAD_Y).kind==C3_INGAME_PREVIEW);
    menu.page=C3_GAME_MEMO_ENTRY;menu.detail=0;CHECK(!c3_ingame_preview_identity(&menu,&state,&species,&pid,&trainer));
    uint8_t *raw=(uint8_t*)c3_game_state_body(&state,NULL);w16(raw+0x82a8+4,197);
    C3GameMemo memo;CHECK(c3_game_state_memo(&state,0,&memo));
    CHECK(c3_ingame_preview_identity(&menu,&state,&species,&pid,&trainer));
    CHECK(species==memo.species&&pid==memo.personality&&trainer==memo.trainer_id);
    /* A Memo entry shows its model only after Y; leaving the page drops it. */
    menu.model_request=0;CHECK(!c3_ingame_model_wanted(&menu,&state,&species,&pid,&trainer));
    CHECK(tap(&menu,&state,C3_PAD_Y).kind==C3_INGAME_PREVIEW&&menu.model_request);
    CHECK(c3_ingame_model_wanted(&menu,&state,&species,&pid,&trainer)&&species==memo.species);
    CHECK(tap(&menu,&state,C3_PAD_Y).kind==C3_INGAME_PREVIEW&&!menu.model_request);
    tap(&menu,&state,C3_PAD_Y);tap(&menu,&state,C3_PAD_B);
    CHECK(menu.page==C3_GAME_MEMO&&!menu.model_request&&!c3_ingame_model_wanted(&menu,&state,&species,&pid,&trainer));
    /* A party summary wants its Pokemon's model as soon as it opens. */
    menu.page=C3_GAME_HUB;menu.selection=0;menu.model_hidden=0;menu.preview=0;
    tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_PARTY);
    unsigned party=menu.count;CHECK(party>=1);
    tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_POKEMON&&menu.detail==menu.order[0]);
    CHECK(c3_ingame_model_wanted(&menu,&state,&species,&pid,&trainer)&&species==197);
    /* Y while it is not drawn (failed to load) asks again; drawn, Y hides it
     * for the rest of the menu; Y again shows it. */
    CHECK(tap(&menu,&state,C3_PAD_Y).kind==C3_INGAME_PREVIEW&&!menu.model_hidden);
    menu.preview=1;CHECK(tap(&menu,&state,C3_PAD_Y).kind==C3_INGAME_PREVIEW&&menu.model_hidden);
    menu.preview=0;CHECK(!c3_ingame_model_wanted(&menu,&state,&species,&pid,&trainer));
    tap(&menu,&state,C3_PAD_Y);CHECK(!menu.model_hidden&&c3_ingame_model_wanted(&menu,&state,&species,&pid,&trainer));
    /* Up/Down step through the party on the same tab; the model follows. */
    menu.tab=1;
    for(unsigned i=1;i<party;++i){
        tap(&menu,&state,C3_PAD_DOWN);
        CHECK(menu.page==C3_GAME_POKEMON&&menu.tab==1&&menu.selection==i&&menu.detail==menu.order[i]);
        uint8_t p[312];CHECK(c3_game_state_pokemon(&state,menu.detail,p));
        CHECK(c3_ingame_model_wanted(&menu,&state,&species,&pid,&trainer)&&species==c3_pda_be16(p)&&pid==c3_pda_be32(p+4));
    }
    tap(&menu,&state,C3_PAD_DOWN);CHECK(menu.selection==party-1u);
    tap(&menu,&state,C3_PAD_UP);CHECK(menu.selection==(party>1?party-2u:0u)&&menu.detail==menu.order[menu.selection]&&menu.tab==1);
    {   /* MOVES tab (the WazaViewer preview): Up/Down move a cursor over the
         * four rows, wrapping, and leave the party row alone; the top screen
         * plays the shown move under it, an empty row idles (move 0). Other
         * tabs, a hidden model and the party list want no move preview. */
        unsigned at=menu.selection,detail=menu.detail;uint16_t move=99;uint8_t p[312];
        CHECK(c3_game_state_pokemon(&state,detail,p));
        CHECK(!c3_ingame_move_preview(&menu,&state,&move)&&move==0);
        tap(&menu,&state,C3_PAD_R);CHECK(menu.tab==2&&menu.move_cursor==0);
        CHECK(c3_ingame_move_preview(&menu,&state,&move)&&move==c3_pda_shown_move(&state,p,0));
        for(unsigned i=1;i<=4;++i){menu.sound=0;tap(&menu,&state,C3_PAD_DOWN);
            CHECK(menu.move_cursor==i%4u&&menu.selection==at&&menu.detail==detail&&menu.sound==C3_INGAME_SOUND_CURSOR);
            CHECK(c3_ingame_move_preview(&menu,&state,&move)&&move==c3_pda_shown_move(&state,p,i%4u));}
        tap(&menu,&state,C3_PAD_UP);CHECK(menu.move_cursor==3&&menu.selection==at);
        /* An empty slot: the preview is still wanted, idle. */
        uint8_t saved[312];memcpy(saved,p,sizeof saved);w16(p+0x78+3*4,0);
        if(c3_game_state_set_pokemon(&state,detail,p)){
            CHECK(c3_ingame_move_preview(&menu,&state,&move)&&move==0);
            CHECK(c3_game_state_set_pokemon(&state,detail,saved));memcpy(p,saved,sizeof p);
        }
        /* The stylus picks a row (press chooses it, release does nothing more). */
        CHECK(c3_ingame_hit(&menu,100,70+32+4)==1&&c3_ingame_hit(&menu,100,70+3*32+4)==3);
        C3N3dsInput touch={0};touch.touch_pressed=touch.touch_held=1;touch.touch_x=100;touch.touch_y=70+2*32+4;
        CHECK(c3_ingame_touch(&menu,&touch)==0&&menu.move_cursor==2&&menu.selection==at&&menu.page==C3_GAME_POKEMON);
        touch.touch_pressed=touch.touch_held=0;touch.touch_released=1;
        CHECK(c3_ingame_touch(&menu,&touch)==0&&menu.move_cursor==2&&menu.tab==2);
        CHECK(c3_ingame_move_preview(&menu,&state,&move)&&move==c3_pda_shown_move(&state,p,2));
        /* The bottom screen draws the MOVES page with the cursor row. */
        {   static uint8_t moves_pixels[320u*240u*3u];C3BottomUi moves_ui;
            c3_ui_begin(&moves_ui,moves_pixels,0,NULL,NULL);c3_ingame_draw_to(&menu,&state,&moves_ui);}
        /* Hidden model: no preview; shown again: the same row. */
        menu.preview=1;tap(&menu,&state,C3_PAD_Y);CHECK(menu.model_hidden&&!c3_ingame_move_preview(&menu,&state,&move)&&move==0);
        menu.preview=0;tap(&menu,&state,C3_PAD_Y);CHECK(!menu.model_hidden&&c3_ingame_move_preview(&menu,&state,&move));
        /* Another tab keeps the cursor but wants the plain model. */
        tap(&menu,&state,C3_PAD_L);CHECK(menu.tab==1&&menu.move_cursor==2&&!c3_ingame_move_preview(&menu,&state,&move));
        CHECK(c3_ingame_model_wanted(&menu,&state,&species,&pid,&trainer));
        tap(&menu,&state,C3_PAD_R);CHECK(menu.tab==2&&c3_ingame_move_preview(&menu,&state,&move));
        CHECK(!c3_ingame_move_preview(NULL,&state,&move)&&!c3_ingame_move_preview(&menu,&state,NULL));
        tap(&menu,&state,C3_PAD_L);
    }
    tap(&menu,&state,C3_PAD_B);CHECK(menu.page==C3_GAME_PARTY&&!c3_ingame_model_wanted(&menu,&state,&species,&pid,&trainer));
    {uint16_t move=99;CHECK(!c3_ingame_move_preview(&menu,&state,&move)&&move==0);}
    /* Opening a summary from the list starts the cursor on the first move. */
    menu.move_cursor=3;tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_POKEMON&&menu.move_cursor==0);
    tap(&menu,&state,C3_PAD_B);CHECK(menu.page==C3_GAME_PARTY);
    menu.page=C3_GAME_MAIL;
    C3IngameEvent event=tap(&menu,&state,C3_PAD_Y);CHECK(menu.page==C3_GAME_TONES&&event.kind==C3_INGAME_PLAY_TONE&&event.tone==0);
    event=tap(&menu,&state,C3_PAD_DOWN);CHECK(event.kind==C3_INGAME_PLAY_TONE&&event.tone==1);
    event=tap(&menu,&state,C3_PAD_Y);CHECK(event.kind==C3_INGAME_PLAY_TONE&&event.tone==1);
    event=tap(&menu,&state,C3_PAD_B);unsigned sort,tone;
    CHECK(event.kind==C3_INGAME_STOP_TONE&&c3_game_state_mail_settings(&state,&sort,&tone)&&tone==0);
    tap(&menu,&state,C3_PAD_Y);tap(&menu,&state,C3_PAD_DOWN);event=tap(&menu,&state,C3_PAD_A);
    CHECK(event.kind==C3_INGAME_STOP_TONE&&c3_game_state_mail_settings(&state,&sort,&tone)&&tone==1);
    c3_ingame_close(&menu);free(after);free(before);c3_game_state_free(&state);
}
static void audit_original(const char *pda_path,const char *game_path,const char *save_path,const char *story_path)
{
    size_t bytes;uint8_t *data=read_file(pda_path,&bytes);C3PdaAssets assets={0};CHECK(c3_pda_assets_open(&assets,data,bytes));
    C3GameState state={0};char error[192],text[8192];CHECK(c3_game_state_new(&state,"WES",0x12345678u,game_path,error));
    for(unsigned id=0;id<32;++id){size_t n;const uint8_t *d=c3_pda_entry(&assets,3,id,&n);CHECK(d&&n==44);
        for(unsigned k=12;k<=20;k+=4){if(!c3_pda_text(&assets,c3_pda_be32(d+k),"WES","RUI",text,sizeof text)){
                fprintf(stderr,"Original mail text decode failed: mail%u field%u message%08x\n",id,k,(unsigned)c3_pda_be32(d+k));exit(1);}}
    }
    for(unsigned i=0;i<48;++i){C3PdaSnag snag;CHECK(c3_pda_snag(&assets,&state,i,&snag));CHECK(snag.species>0&&snag.species<413);}
    C3GameMemo memo;CHECK(c3_game_state_memo(&state,0,&memo)&&memo.species==197);
    C3PdaSpecies species;CHECK(c3_pda_species(&assets,196,&species)&&species.dex==196&&species.color==7&&species.height==211&&species.weight==584);
    CHECK(c3_pda_species(&assets,197,&species)&&species.color==5);
    CHECK(c3_pda_species(&assets,335,&species)&&species.dex==296);
    /* Audit source read plans using an explicitly disposable fresh body. */
    uint8_t *fresh=(uint8_t*)c3_game_state_body(&state,NULL);
    w16(fresh+0x7d20+0x400,32);for(unsigned i=0;i<32;++i)w16(fresh+0x7d20+i*2,i);
    for(unsigned i=0;i<32;++i){C3PdaMailAction action;if(!c3_pda_mail_action(&assets,&state,i,&action)){fprintf(stderr,"Original mail read plan failed: %u\n",i);exit(1);}
        CHECK(c3_game_state_mail_read(&state,&action.save,1));}
    for(unsigned i=0;i<48;++i){C3PdaSnag snag;CHECK(c3_pda_snag(&assets,&state,i,&snag));
        if(!c3_pda_snag_text(&assets,&state,&snag,text,sizeof text)){
            fprintf(stderr,"Original Snag List text decode failed at %u message%08x\n",i,(unsigned)snag.hint_message);exit(1);}}
    if(story_path){C3Story story={0};CHECK(c3_story_load(&story,story_path,error));
        for(unsigned i=24;i<=25;++i){uint16_t key;CHECK(c3_story_start(&story,0x05960000u+i,NULL,0,&key,error));unsigned calls=0,finished=0;
            for(unsigned n=0;n<32;++n){C3StoryCall call;C3StoryStatus status=c3_story_step(&story,key,1024,&call,error);
                CHECK(status!=C3_STORY_FAILED);if(status==C3_STORY_FINISHED){finished=1;break;}
                if(status==C3_STORY_WAITING){CHECK(call.kind==C3_STORY_NATIVE&&call.native==0x4e&&call.argc==1);
                    CHECK(call.args[0]==(i==24?0xadb:0xada));CHECK(c3_game_state_set_flag(&state,call.args[0],1));CHECK(c3_story_resume(&story,key,0));++calls;}}
            CHECK(finished&&calls==1);
        }c3_story_free(&story);printf("Both original mail callbacks complete through existing native4E flag handling.\n");
    }
    if(save_path){C3GameState imported={0};CHECK(c3_game_state_load(&imported,save_path,game_path,error));
        size_t original_size;uint8_t *original_card=read_file(save_path,&original_size),*original_body=malloc(C3_SAVE_BODY_SIZE);CHECK(original_body);
        memcpy(original_body,c3_game_state_body(&imported,NULL),C3_SAVE_BODY_SIZE);unsigned mails,memos;
        CHECK(c3_game_state_mail_count(&imported,&mails)&&c3_game_state_memo_count(&imported,&memos));
        for(unsigned i=0;i<mails;++i){C3GameMail mail;CHECK(c3_game_state_mail(&imported,i,&mail));}
        for(unsigned i=0;i<memos;++i){C3GameMemo memo;CHECK(c3_game_state_memo(&imported,i,&memo));}
        for(unsigned i=0;i<48;++i){C3PdaSnag snag;CHECK(c3_pda_snag(&assets,&imported,i,&snag));}
        for(unsigned pocket=0;pocket<6;++pocket){static const unsigned counts[]={20,43,16,64,46,3};for(unsigned i=0;i<counts[pocket];++i){C3GameItem item;CHECK(c3_game_state_item(&imported,pocket,i,&item));}}
        CHECK(!memcmp(original_body,c3_game_state_body(&imported,NULL),C3_SAVE_BODY_SIZE));
        size_t after_size;uint8_t *after_card=read_file(save_path,&after_size);CHECK(after_size==original_size&&!memcmp(after_card,original_card,original_size));
        printf("Actual GCI: mail%u memo%u; all122832 live bytes and original card file unchanged by reads.\n",mails,memos);
        free(after_card);free(original_card);free(original_body);c3_game_state_free(&imported);
    }
    printf("Pinned original PDA pack:32 complete letters/read plans,48 snag records/hints,national numbers and fresh saved memo verified.\n");
    c3_game_state_free(&state);free(data);
}
int main(int argc,char **argv)
{
    char directory[]="/tmp/c3-pda-XXXXXX",pack_path[1024],save_path[1024],error[192];CHECK(mkdtemp(directory)!=NULL);
    uint8_t *pack=synthetic_pack();
    /* Synthetic level flags need more than one bit, unlike the basic game
     * fixture. Recompute the actual source-style packed positions. */
    unsigned bit=0;for(unsigned i=0;i<3593;++i){unsigned width=i>=1500&&i<=1596?8:1;pack[FLAGS+i*8]=(uint8_t)(0xc0u|width);w16(pack+FLAGS+i*8+4,bit);bit+=width;}
    w16(pack+BODY+0x7d20+0x400,6);for(unsigned i=0;i<6;++i)w16(pack+BODY+0x7d20+i*2,i);
    sign_pack(pack);snprintf(pack_path,sizeof pack_path,"%s/game.c3g",directory);write_file(pack_path,pack,PACK_SIZE);
    C3GameState state={0},reload={0};CHECK(c3_game_state_new(&state,"WES",7,pack_path,error));
    unsigned count;CHECK(c3_game_state_mail_count(&state,&count)&&count==6);CHECK(c3_game_state_memo_count(&state,&count)&&count==2);
    C3GameMail mail;CHECK(c3_game_state_mail(&state,0,&mail)&&mail.id==0&&!mail.read);
    C3GameMemo memo;CHECK(c3_game_state_memo(&state,0,&memo)&&memo.species==197&&(memo.raw&0x8000));
    size_t bytes;uint8_t *data=read_file("build/pda_fixture.c3pd",&bytes);C3PdaAssets assets={0};CHECK(c3_pda_assets_open(&assets,data,bytes));
    runtime_events(pack_path,&assets);
    C3PdaAssets before_assets=assets;data[bytes-1]^=1;CHECK(!c3_pda_assets_open(&assets,data,bytes));CHECK(!memcmp(&assets,&before_assets,sizeof assets));data[bytes-1]^=1;
    CHECK(!c3_pda_assets_open(&assets,data,63));CHECK(!c3_pda_assets_open(&assets,data,bytes-1));
    char text[8192];CHECK(c3_pda_text(&assets,400,"CUSTOM","RUI",text,sizeof text));CHECK(!strncmp(text,"CUSTOM, ",8));
    CHECK(!c3_pda_text(&assets,400,"CUSTOM","RUI",text,8));CHECK(!text[0]);
    /* The PDA font folds e-acute and gender signs; story text keeps them as UTF-8. */
    CHECK(c3_pda_text(&assets,122,"","",text,sizeof text)&&!strcmp(text,"POKe BALL F"));
    CHECK(c3_pda_text_utf8(&assets,122,"","",text,sizeof text)&&!strcmp(text,"POK\xc3\xa9 BALL \xe2\x99\x80"));
    C3PdaMailAction action;CHECK(c3_pda_mail_action(&assets,&state,0,&action));CHECK(action.save.hint_count==1);
    C3PdaMailAction bulk;CHECK(c3_pda_mail_action(&assets,&state,4,&bulk)&&bulk.save.hint_count==29);
    uint8_t *original=malloc(C3_SAVE_BODY_SIZE);CHECK(original);memcpy(original,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE);
    CHECK(c3_game_state_mail_read(&state,&action.save,0));CHECK(!memcmp(original,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE));
    C3GameMailRead broken=action.save;broken.flags[0].id=3593;CHECK(!c3_game_state_mail_read(&state,&broken,1));CHECK(!memcmp(original,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE));
    broken=action.save;broken.hint_count=C3_GAME_MAIL_HINT_MAX+1u;CHECK(!c3_game_state_mail_read(&state,&broken,1));
    CHECK(c3_game_state_mail_read(&state,&action.save,1));CHECK(c3_game_state_mail(&state,0,&mail)&&mail.read);
    uint32_t value;CHECK(c3_game_state_get_flag(&state,2000,&value)&&value==1);
    CHECK(c3_game_state_get_flag(&state,1101,&value)&&value==1);CHECK(c3_game_state_get_flag(&state,1501,&value)&&value==3);
    C3PdaSnag snag;CHECK(c3_pda_snag(&assets,&state,0,&snag)&&snag.hint==3&&!snag.snagged&&!snag.purified);
    memcpy(original,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE);CHECK(c3_game_state_mail_read(&state,&action.save,1));CHECK(!memcmp(original,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE));
    CHECK(c3_game_state_set_flag(&state,1201,1));CHECK(c3_game_state_set_flag(&state,1301,1));CHECK(c3_pda_snag(&assets,&state,0,&snag)&&snag.snagged&&snag.purified);
    C3IngameMenu menu;c3_ingame_init(&menu,&state);c3_ingame_set_assets(&menu,&assets);
    tap(&menu,&state,C3_PAD_DOWN);tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_PDA);
    tap(&menu,&state,C3_PAD_DOWN);tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_NOTICE);
    tap(&menu,&state,C3_PAD_B);CHECK(menu.page==C3_GAME_PDA);CHECK(c3_game_state_set_flag(&state,0x3f0,1));tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_MEMO&&menu.count==2);
    C3GameMemo before_memo;CHECK(c3_game_state_memo(&state,0,&before_memo));tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_MEMO_ENTRY);
    tap(&menu,&state,C3_PAD_B);CHECK(c3_game_state_memo(&state,0,&memo)&&!memcmp(&memo,&before_memo,sizeof memo));tap(&menu,&state,C3_PAD_B);
    tap(&menu,&state,C3_PAD_DOWN);tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_MAIL&&menu.count==6);
    C3IngameEvent event=tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_LETTER&&event.kind==C3_INGAME_READ_MAIL&&event.mail.save.id==5);
    CHECK(c3_game_state_mail(&state,5,&mail)&&!mail.read);CHECK(c3_game_state_mail_read(&state,&event.mail.save,1));
    unsigned char *pixels=calloc(1,320u*240u*3u+32u);CHECK(pixels);memset(pixels+320u*240u*3u,0xa5,32);
    C3BottomUi ui;c3_ui_begin(&ui,pixels,0,NULL,NULL);c3_ingame_draw_to(&menu,&state,&ui);CHECK(menu.pager.more);
    tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_LETTER&&menu.pager.offset>0);
    tap(&menu,&state,C3_PAD_B);tap(&menu,&state,C3_PAD_X);CHECK(menu.page==C3_GAME_MAIL);
    unsigned sort,tone;CHECK(c3_game_state_mail_settings(&state,&sort,&tone)&&sort==1);
    tap(&menu,&state,C3_PAD_Y);CHECK(menu.page==C3_GAME_TONES);tap(&menu,&state,C3_PAD_DOWN);tap(&menu,&state,C3_PAD_A);CHECK(c3_game_state_mail_settings(&state,&sort,&tone)&&tone==1);
    CHECK(!c3_game_state_mail_preferences(&state,3,10));CHECK(c3_game_state_mail_settings(&state,&sort,&tone)&&sort==1&&tone==1);
    tap(&menu,&state,C3_PAD_B);CHECK(menu.page==C3_GAME_PDA);tap(&menu,&state,C3_PAD_UP);tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_MEMO);
    /* Explicitly simulate the aide's update in this owned test state only. */
    uint8_t *test_body=(uint8_t*)c3_game_state_body(&state,NULL);w16(test_body+0x82a8+4,197);
    memcpy(original,test_body,C3_SAVE_BODY_SIZE);
    tap(&menu,&state,C3_PAD_Y);CHECK(menu.page==C3_GAME_MEMO_FILTER);tap(&menu,&state,C3_PAD_RIGHT);
    for(unsigned i=0;i<3;++i)tap(&menu,&state,C3_PAD_DOWN);
    tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_MEMO&&!menu.count);
    tap(&menu,&state,C3_PAD_Y);for(unsigned i=0;i<4;++i)tap(&menu,&state,C3_PAD_DOWN);tap(&menu,&state,C3_PAD_A);CHECK(menu.count==2);
    tap(&menu,&state,C3_PAD_X);tap(&menu,&state,C3_PAD_X);CHECK(menu.sort==2&&menu.count==1);
    tap(&menu,&state,C3_PAD_X);tap(&menu,&state,C3_PAD_X);CHECK(menu.sort==0&&menu.count==2);
    CHECK(!memcmp(original,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE));
    tap(&menu,&state,C3_PAD_B);tap(&menu,&state,C3_PAD_B);CHECK(menu.page==C3_GAME_HUB);
    tap(&menu,&state,C3_PAD_DOWN);tap(&menu,&state,C3_PAD_A);CHECK(menu.page==C3_GAME_OPTIONS);tap(&menu,&state,C3_PAD_RIGHT);tap(&menu,&state,C3_PAD_B);
    C3GameSummary summary;CHECK(c3_game_state_summary(&state,&summary)&&!summary.sound_mono);
    tap(&menu,&state,C3_PAD_A);tap(&menu,&state,C3_PAD_RIGHT);tap(&menu,&state,C3_PAD_DOWN);tap(&menu,&state,C3_PAD_DOWN);
    CHECK(tap(&menu,&state,C3_PAD_A).kind==C3_INGAME_OPTIONS);CHECK(c3_game_state_summary(&state,&summary)&&summary.sound_mono==1);
    tap(&menu,&state,C3_PAD_RIGHT);CHECK(tap(&menu,&state,C3_PAD_A).kind==C3_INGAME_SAVE);
    tap(&menu,&state,C3_PAD_DOWN);tap(&menu,&state,C3_PAD_LEFT);CHECK(tap(&menu,&state,C3_PAD_A).kind==C3_INGAME_LEAVE);
    memcpy(original,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE);
    for(unsigned p=0;p<=C3_GAME_NOTICE;++p){
        menu.page=(C3IngamePage)p;menu.selection=0;menu.detail=0;menu.pocket=0;menu.sort=0;menu.count=p==C3_GAME_PARTY||p==C3_GAME_MEMO?2:0;
        for(unsigned i=0;i<512;++i)menu.order[i]=i;
        c3_ui_begin(&ui,pixels,0,NULL,NULL);c3_ingame_draw_to(&menu,&state,&ui);
        CHECK(!memcmp(original,c3_game_state_body(&state,NULL),C3_SAVE_BODY_SIZE));
        for(unsigned i=0;i<32;++i)CHECK(pixels[320u*240u*3u+i]==0xa5);
    }
    {   /* A Shadow Pokemon on the party/summary pages (pokemonToMenuPokemonStatus):
         * the heart gauge from the runtime table's full gauge, and the slots it
         * shows (Shadow Rush, then a move opened under 80%, then "????"). */
        uint8_t shadow[312];uint8_t *bd=(uint8_t*)c3_game_state_body(&state,NULL);
        if(!c3_game_state_pokemon(&state,0,shadow)||!c3_pda_be16(shadow)){memset(shadow,0,sizeof shadow);w16(shadow,1);shadow[0x60]=5;w16(shadow+0x8c,20);}
        w16(shadow+0x78,33);w16(shadow+0x7c,45);w16(shadow+0x80,0);w16(shadow+0x84,0);w16(shadow+0xd6,0);w16(shadow+0xd8,5);w32(shadow+0xdc,2000);
        w16(bd+0x1b014+0x4a6+5*0x18,30);
        C3PdaHeart heart;uint32_t progress,range;
        CHECK(c3_pda_heart(&state,shadow,&heart)&&heart.range==3000&&heart.progress==2000&&heart.state==1&&heart.level==2);
        CHECK(c3_pda_shown_move(&state,shadow,0)==0x164&&c3_pda_shown_move(&state,shadow,1)==45&&c3_pda_shown_move(&state,shadow,2)==0x165&&c3_pda_shown_move(&state,shadow,3)==0x165);
        CHECK(!c3_pda_experience(&assets,shadow,&progress,&range));
        /* Its EXP bar counts the EXP banked while Shadow (poolExp +0xE0):
         * fixture growth is n^3, so level 5 spans 125..216. */
        unsigned saved_level=shadow[0x60];uint32_t saved_exp=c3_pda_be32(shadow+0x5c);
        shadow[0x60]=5;w32(shadow+0x5c,135);w32(shadow+0xe0,40);
        CHECK(c3_pda_shadow_experience(&assets,shadow,&progress,&range)&&progress==50&&range==91);
        w32(shadow+0xe0,0xfffffff0u);CHECK(c3_pda_shadow_experience(&assets,shadow,&progress,&range)&&progress==91&&range==91);
        w32(shadow+0xe0,0);CHECK(c3_pda_shadow_experience(&assets,shadow,&progress,&range)&&progress==10);
        shadow[0x60]=(uint8_t)saved_level;w32(shadow+0x5c,saved_exp);
        w16(shadow+0xe8,0x3e);CHECK(c3_pda_heart(&state,shadow,&heart)&&heart.state==2);w16(shadow+0xe8,0);
        if(c3_game_state_set_pokemon(&state,0,shadow)){
            static const C3IngamePage pages[]={C3_GAME_PARTY,C3_GAME_POKEMON,C3_GAME_POKEMON,C3_GAME_POKEMON};
            for(unsigned k=0;k<4;++k){menu.page=pages[k];menu.tab=k?k-1u:0;menu.selection=0;menu.detail=0;menu.count=1;menu.order[0]=0;
                c3_ui_begin(&ui,pixels,0,NULL,NULL);c3_ingame_draw_to(&menu,&state,&ui);for(unsigned i=0;i<32;++i)CHECK(pixels[320u*240u*3u+i]==0xa5);}
            /* Its MOVES rows under the cursor: Shadow Rush plays, a hidden
             * "????" row idles like an empty one. */
            {uint16_t move=0;menu.page=C3_GAME_POKEMON;menu.tab=2;menu.detail=0;menu.model_hidden=0;menu.active=1;
             menu.move_cursor=0;CHECK(c3_ingame_move_preview(&menu,&state,&move)&&move==0x164);
             menu.move_cursor=1;CHECK(c3_ingame_move_preview(&menu,&state,&move)&&move==45);
             menu.move_cursor=2;CHECK(c3_ingame_move_preview(&menu,&state,&move)&&move==0);
             menu.move_cursor=3;CHECK(c3_ingame_move_preview(&menu,&state,&move)&&move==0);menu.move_cursor=0;
             /* The attack clip a move without an effect sequence plays (the
              * battle's choice): physical type and power 1, special type 2,
              * no power 2, no row 2, no move 0. */
             CHECK(c3_ingame_move_role(&menu,0x164)==1&&c3_ingame_move_role(&menu,52)==2&&c3_ingame_move_role(&menu,44)==2);
             CHECK(c3_ingame_move_role(&menu,45)==2&&c3_ingame_move_role(&menu,0)==0&&c3_ingame_move_role(NULL,45)==2);}
        }
        w32(shadow+0xdc,0xffffff9cu);   /* purified: -100 */
        CHECK(!c3_pda_heart(&state,shadow,&heart)&&c3_pda_shown_move(&state,shadow,0)==33&&c3_pda_shown_move(&state,shadow,2)==0);
        CHECK(!c3_pda_shadow_experience(&assets,shadow,&progress,&range));
    }
    {   /* pokemonFaceKey: species face, shiny face, Unown by form, egg. */
        uint8_t p[312]={0};size_t n;w16(p,197);w32(p+4,0x12345678u);w32(p+0x14,0);
        CHECK(c3_pda_face_key(&assets,p)==5&&c3_pda_entry(&assets,6,C3_PDA_FACE_IMAGE+5,&n)&&n==8u+21u*21u*4u);
        w32(p+0x14,0x12345678u);CHECK(c3_pda_face_key(&assets,p)==6);
        w16(p,201);w32(p+4,0x01000003u);w32(p+0x14,0);CHECK(c3_pda_face_key(&assets,p)==7+2*(0x43%28));
        p[0xcb]=1;CHECK(c3_pda_face_key(&assets,p)==0x33d);
        p[0xcb]=0;w16(p,196);CHECK(c3_pda_face_key(&assets,p)==0);
        w16(p,0);CHECK(c3_pda_face_key(&assets,p)==0);
        /* By species alone (the battle's opponents): plain face, Unown A. */
        CHECK(c3_pda_species_face_key(&assets,197)==5&&c3_pda_species_face_key(&assets,201)==7);
        CHECK(c3_pda_species_face_key(&assets,196)==0&&c3_pda_species_face_key(&assets,0)==0&&c3_pda_species_face_key(&assets,413)==0);
        unsigned fw=0,fh=0;const uint8_t *face=c3_pda_face(&assets,5,&fw,&fh);
        CHECK(face&&fw==21&&fh==21&&face==c3_pda_entry(&assets,6,C3_PDA_FACE_IMAGE+5,&n)+8);
        CHECK(!c3_pda_face(&assets,0,&fw,&fh)&&!c3_pda_face(&assets,0x7fff,&fw,&fh));
    }
    snprintf(save_path,sizeof save_path,"%s/read.gci",directory);CHECK(c3_game_state_save(&state,save_path,error));CHECK(c3_game_state_load(&reload,save_path,pack_path,error));
    CHECK(c3_game_state_mail(&reload,0,&mail)&&mail.read);CHECK(c3_game_state_get_flag(&reload,1501,&value)&&value==3);CHECK(c3_game_state_mail_settings(&reload,&sort,&tone)&&sort==1&&tone==1);
    /* Malformed list counts are rejected, never silently turned into empties. */
    uint8_t *synthetic=(uint8_t*)c3_game_state_body(&reload,NULL);w16(synthetic+0x7d20+0x400,513);CHECK(!c3_game_state_mail_count(&reload,&count));w16(synthetic+0x82a8,501);CHECK(!c3_game_state_memo_count(&reload,&count));
    c3_ingame_close(&menu);c3_game_state_free(&state);c3_game_state_free(&reload);free(original);free(pack);free(data);free(pixels);
    CHECK(unlink(save_path)==0);CHECK(unlink(pack_path)==0);CHECK(rmdir(directory)==0);
    if(argc>=3)audit_original(argv[1],argv[2],argc>=4?argv[3]:NULL,argc>=5?argv[4]:NULL);
    printf("PDA: %u checks passed; source read flags, memo registration,48-entry snag status, menus, bounds and save/reload.\n",checks);return 0;
}
