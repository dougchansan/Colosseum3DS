/* Exercise production action routing with the shared synthetic save fixture. */
#define main c3_inventory_fixture_main
#include "test_game_state.c"
#undef main
#include "ingame_menu.h"
static void tap_inventory(C3IngameMenu *m,C3GameState *s,uint16_t button)
{
    C3N3dsInput input={.pressed=button,.held=button};c3_ingame_update(m,s,&input,1.0f/60.0f);
    input.pressed=input.held=0;c3_ingame_update(m,s,&input,1.0f/60.0f);
}
/* #104: USE on the TM in TMs slot 0, taught to party member 1. */
static void tm_use(C3IngameMenu *m,C3GameState *s)
{
    m->page=C3_GAME_ITEMS;m->pocket=3;m->count=1;m->order[0]=0;m->selection=0;
    tap_inventory(m,s,C3_PAD_X);CHECK(m->page==C3_GAME_ITEM_ACTIONS);m->selection=0;tap_inventory(m,s,C3_PAD_A);
    CHECK(m->page==C3_GAME_ITEM_TARGET);m->selection=1;tap_inventory(m,s,C3_PAD_A);
}
static void tm_moves(uint8_t *q,unsigned a,unsigned b,unsigned c,unsigned d)
{unsigned list[4]={a,b,c,d};for(unsigned i=0;i<4;++i){w16(q+0x78+i*4,list[i]);q[0x7a+i*4]=list[i]?5:0;q[0x7b+i*4]=0;}}
static void original_choices(const char *pda,const char *game)
{
    size_t bytes;uint8_t *data=read_file(pda,&bytes);C3PdaAssets assets={0};CHECK(c3_pda_assets_open(&assets,data,bytes));
    C3GameState state={0};char error[192];CHECK(c3_game_state_new(&state,"WES",7,game,error));
    uint8_t *body=(uint8_t*)c3_game_state_body(&state,NULL),*p=body+PARTY;
    /* Original Bulbasaur learns PoisonPowder and SleepPowder at level15. */
    w16(p,1);p[0x60]=14;p[0xcb]=0;w16(p+0xd8,0);w16(p+0x88,0);
    for(unsigned i=0;i<4;++i){w16(p+0x78+i*4,10+i*10);p[0x7a+i*4]=5;p[0x7b+i*4]=0;}
    memcpy(p+312,p,312);
    memset(body+0x7f0,0,80);w16(body+0x7f0,68);w16(body+0x7f2,2);
    uint8_t *before=malloc(C3_SAVE_BODY_SIZE);CHECK(before);memcpy(before,body,C3_SAVE_BODY_SIZE);
    C3IngameMenu m;c3_ingame_init(&m,&state);c3_ingame_set_assets(&m,&assets);m.selection=1;tap_inventory(&m,&state,C3_PAD_A);
    tap_inventory(&m,&state,C3_PAD_X);tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_CHOICE&&m.inventory_choice==C3_INVENTORY_NEED_REPLACEMENT&&m.inventory_result.learning_index==0);
    CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_CHOICE&&m.inventory_result.learning_index==1);CHECK(m.inventory.replacement_count==1&&m.inventory.replacements[0]==0);
    CHECK(c3_pda_be16(m.inventory_result.pokemon+0x78)==77);
    CHECK(m.inventory_result.pokemon[0x7a]>0&&c3_pda_be16(p+0x78)==10);
    /* Abandon A's second move prompt, then use the candy on B. B must get
     * its own first prompt, without A's staged replacement being reused. */
    tap_inventory(&m,&state,C3_PAD_B);CHECK(m.page==C3_GAME_ITEM_ACTIONS);
    tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_DOWN);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_CHOICE&&m.inventory_result.learning_index==0&&m.inventory.party==1);
    CHECK(!m.inventory.replacement_count&&c3_pda_be16(m.inventory_result.pokemon+0x78)==10);
    CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
    tap_inventory(&m,&state,C3_PAD_B);tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);
    tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_CHOICE&&m.inventory_result.learning_index==1);
    CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));tap_inventory(&m,&state,C3_PAD_DOWN);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_OK);
    CHECK(p[0x60]==15&&r16(p+0x78)==77&&r16(p+0x7c)==79&&r16(body+0x7f2)==1);
    CHECK(m.inventory.replacement_count==2&&m.inventory.replacements[1]==1);
    /* The next original level prompts Bulbasaur's evolution to Ivysaur. */
    tap_inventory(&m,&state,C3_PAD_A);memcpy(before,body,C3_SAVE_BODY_SIZE);
    tap_inventory(&m,&state,C3_PAD_X);tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_CHOICE&&m.inventory_choice==C3_INVENTORY_NEED_EVOLUTION&&m.inventory_result.choices[0]==2);
    CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));tap_inventory(&m,&state,C3_PAD_B);CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
    tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_OK&&r16(p)==2&&p[0x60]==16);
    /* Declining evolution retains the candy's level gain and consumes once. */
    w16(p,1);p[0x60]=15;w16(body+0x7f0,68);w16(body+0x7f2,2);tap_inventory(&m,&state,C3_PAD_A);
    tap_inventory(&m,&state,C3_PAD_X);tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_CHOICE&&m.inventory_choice==C3_INVENTORY_NEED_EVOLUTION);
    tap_inventory(&m,&state,C3_PAD_DOWN);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.inventory_result.code==C3_INVENTORY_OK&&r16(p)==1&&p[0x60]==16&&r16(body+0x7f2)==1);
    /* PP selection uses source item34 and only consumes after selection. */
    w16(body+0x7f0,34);w16(body+0x7f2,2);p[0x7a]=0;memcpy(before,body,C3_SAVE_BODY_SIZE);
    tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_X);tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_CHOICE&&m.inventory_choice==C3_INVENTORY_NEED_MOVE);CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
    tap_inventory(&m,&state,C3_PAD_A);CHECK(m.inventory_result.code==C3_INVENTORY_OK&&p[0x7a]>0&&r16(body+0x7f2)==1);
    /* #59/#42: a medicine names the Pokemon and what it did (fn_800216E8):
     * Potion (item 13) 0x420D with the HP gained, Revive (item 24) 0x4204. */
    const char *nickname="BULBASAUR";memset(p+0x2e,0,22);for(unsigned i=0;nickname[i];++i)w16(p + 0x2e + i*2,(uint8_t)nickname[i]);
    w16(body+0x7f0,13);w16(body+0x7f2,1);w16(p+0x8a,1);CHECK(r16(p+0x8c)>21);
    tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_X);tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_OK&&r16(p+0x8a)==21);
    CHECK(!strcmp(m.error,"BULBASAUR regained health\nby 20!"));
    w16(body+0x7f0,24);w16(body+0x7f2,1);w16(p+0x8a,0);
    tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_X);tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_OK&&r16(p+0x8a)==r16(p+0x8c)/2);
    CHECK(!strcmp(m.error,"BULBASAUR regained health."));
    /* Nothing to restore: 0x4261, not a port line. */
    w16(body+0x7f0,13);w16(body+0x7f2,1);w16(p+0x8a,r16(p+0x8c));
    tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_X);tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_NO_EFFECT);
    CHECK(!strcmp(m.error,"It's meaningless to use that item."));
    /* Hyper Mode takes no medicine (0x424D), and a cologne tells what it did
     * (fn_80022B3C), one line after the other; an ordinary Pokemon is delighted, no more. */
    for(unsigned c=0;c<6;++c){static const struct{unsigned pocket,item,shadow,dp,hyper;const char *said;}k[6]={
        {0,13,1,5000,1,"BULBASAUR is in HYPER MODE.\nIt won't take an item."},
        {5,543,1,5000,1,"WES massaged BULBASAUR\nusing a JOY SCENT.\n\nBULBASAUR was delighted.\n\nBULBASAUR came to its senses!\n\nThe door to BULBASAUR's heart\nopened a tiny bit!"},
        {5,544,1,5000,0,"WES massaged BULBASAUR\nusing an EXCITE SCENT.\n\nBULBASAUR was delighted.\n\nThe door to BULBASAUR's heart\nopened up a little!"},
        {5,545,1,0,1,"WES massaged BULBASAUR\nusing a VIVID SCENT.\n\nBULBASAUR was delighted.\n\nBULBASAUR came to its senses!"},
        {5,543,0,0,0,"WES massaged BULBASAUR\nusing a JOY SCENT.\n\nBULBASAUR was delighted."},
        {0,13,1,5000,0,"BULBASAUR regained health\nby 20!"}};
        uint8_t *slot=body+(k[c].pocket?0xae4:0x7f0);w16(slot,k[c].item);w16(slot+2,1);w16(p+0x8a,1);
        w16(p+0xd8,k[c].shadow);p[0xdc]=p[0xdd]=0;w16(p+0xde,k[c].dp);w16(p+0xe8,k[c].hyper?0x3e:0);
        m.page=C3_GAME_ITEMS;m.pocket=k[c].pocket;m.count=1;m.order[0]=0;m.selection=0;
        tap_inventory(&m,&state,C3_PAD_X);m.selection=0;tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);
        if(m.page!=C3_GAME_ITEM_RESULT||strcmp(m.error,k[c].said))fprintf(stderr,"case %u page %d [%s]\n",c,(int)m.page,m.error);
        CHECK(m.page==C3_GAME_ITEM_RESULT&&!strcmp(m.error,k[c].said));
        CHECK(r16(p+0xe8)==(k[c].pocket||!k[c].hyper?0:0x3e)&&r16(slot+2)==(c?0:1));
    }
    w16(p+0xd8,0);
    free(before);c3_ingame_close(&m);c3_game_state_free(&state);free(data);
}
int main(int argc,char **argv)
{
    char dir[]="/tmp/c3-inventory-ui-XXXXXX",path[1024],error[192];CHECK(mkdtemp(dir));
    uint8_t *pack=synthetic_pack();sign_pack(pack);snprintf(path,sizeof path,"%s/game.c3g",dir);write_file(path,pack,PACK_SIZE);
    C3GameState state={0};CHECK(c3_game_state_new(&state,"WES",7,path,error));
    size_t bytes;uint8_t *data=read_file("build/pda_fixture.c3pd",&bytes);C3PdaAssets assets={0};CHECK(c3_pda_assets_open(&assets,data,bytes));
    C3IngameMenu m;c3_ingame_init(&m,&state);c3_ingame_set_assets(&m,&assets);
    uint8_t *body=(uint8_t*)c3_game_state_body(&state,NULL);w16(body+0x7f0,13);w16(body+0x7f2,5);
    m.selection=1;tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEMS&&m.count);
    tap_inventory(&m,&state,C3_PAD_X);CHECK(m.page==C3_GAME_ITEM_ACTIONS);CHECK(m.inventory.move==-1&&m.inventory.replacement==-1&&m.inventory.evolution==-1);
    m.selection=2;tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_QUANTITY&&m.inventory.quantity==1);
    tap_inventory(&m,&state,C3_PAD_UP);CHECK(m.inventory.quantity==2);
    tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_CONFIRM&&m.selection==0);
    uint8_t *before=malloc(C3_SAVE_BODY_SIZE);CHECK(before);memcpy(before,body,C3_SAVE_BODY_SIZE);
    tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_ACTIONS);CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
    m.selection=2;tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_DOWN);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_RESULT);CHECK(m.inventory_result.code==C3_INVENTORY_OK);CHECK(r16(body+0x7f2)==3);
    tap_inventory(&m,&state,C3_PAD_B);CHECK(m.page==C3_GAME_ITEMS);
    m.page=C3_GAME_ITEMS;m.count=1;m.selection=0;m.order[0]=6;tap_inventory(&m,&state,C3_PAD_X);
    CHECK(m.inventory.slot==6&&m.inventory.party==0);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_TARGET);memcpy(before,body,C3_SAVE_BODY_SIZE);tap_inventory(&m,&state,C3_PAD_B);
    CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));tap_inventory(&m,&state,C3_PAD_B);

    tap_inventory(&m,&state,C3_PAD_B);m.selection=0;tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_X);CHECK(m.page==C3_GAME_PARTY_ACTIONS);
    m.selection=2;tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_TARGET&&m.inventory.pocket==6);
    tap_inventory(&m,&state,C3_PAD_DOWN);tap_inventory(&m,&state,C3_PAD_A);CHECK(m.inventory_result.code==C3_INVENTORY_OK);
    CHECK(r16(body+PARTY)==196);CHECK(r16(body+PARTY+312)==197);
    /* #92: the switch goes straight back to the party list, its cursor on
     * the moved Pokemon (no "Done." page under an ITEMS header). */
    CHECK(m.page==C3_GAME_PARTY&&m.selection==1);
    /* The same for a bag switch: the ITEMS list, the cursor on its new slot. */
    w16(body+0x7f0,13);w16(body+0x7f2,3);w16(body+0x7f4,24);w16(body+0x7f6,1);
    m.page=C3_GAME_HUB;m.selection=1;tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEMS&&m.pocket==0&&m.count==2);
    m.selection=0;tap_inventory(&m,&state,C3_PAD_X);m.selection=3;tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_TARGET);
    tap_inventory(&m,&state,C3_PAD_DOWN);tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEMS&&m.selection==1&&r16(body+0x7f0)==24&&r16(body+0x7f4)==13&&r16(body+0x7f6)==3);
    /* #119: TAKE ITEM speaks the original's held-item lines: 0x2B6A when
     * nothing is held (not the generic no-effect line), 0x2B69 naming the
     * item and the Pokemon, 0x2B6B when the bag has no room. */
    {uint8_t *q=body+PARTY;const char *nick="SUNNY";memset(q+0x2e,0,22);for(unsigned i=0;nick[i];++i)w16(q + 0x2e + i*2,(uint8_t)nick[i]);
     w16(q+0x88,0);memcpy(before,body,C3_SAVE_BODY_SIZE);
     m.page=C3_GAME_HUB;m.selection=0;tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_PARTY);
     m.selection=0;tap_inventory(&m,&state,C3_PAD_X);CHECK(m.page==C3_GAME_PARTY_ACTIONS);
     m.selection=1;tap_inventory(&m,&state,C3_PAD_A);
     CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_NO_EFFECT);
     CHECK(!strcmp(m.error,"SUNNY isn't holding\nanything."));CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
     w16(q+0x88,200);w16(body+0x7f0,24);w16(body+0x7f2,1);w16(body+0x7f4,0);w16(body+0x7f6,0);
     m.page=C3_GAME_PARTY_ACTIONS;m.selection=1;tap_inventory(&m,&state,C3_PAD_A);
     CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_OK);
     CHECK(!strcmp(m.error,"Received the LEFTOVERS\nfrom SUNNY."));
     CHECK(!r16(q+0x88)&&r16(body+0x7f4)==200&&r16(body+0x7f6)==1);
     w16(q+0x88,200);w16(body+0x7f6,99);memcpy(before,body,C3_SAVE_BODY_SIZE);
     m.page=C3_GAME_PARTY_ACTIONS;m.selection=1;tap_inventory(&m,&state,C3_PAD_A);
     CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_FULL);
     CHECK(!strcmp(m.error,"You have no room for it."));CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));}
    m.page=C3_GAME_POKEMON;m.selection=1;m.detail=1;c3_ingame_error(&m,"The selected model is unavailable.");
    CHECK(m.page==C3_GAME_NOTICE);tap_inventory(&m,&state,C3_PAD_B);CHECK(m.page==C3_GAME_POKEMON&&m.selection==1&&m.detail==1);
    m.page=C3_GAME_MEMO_ENTRY;m.selection=2;m.detail=3;c3_ingame_error(&m,"The selected model is unavailable.");
    tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_MEMO_ENTRY&&m.selection==2&&m.detail==3);
    memcpy(before,body,C3_SAVE_BODY_SIZE);m.page=C3_GAME_ITEM_CHOICE;m.inventory_origin=C3_GAME_ITEMS;
    m.inventory.move=2;m.inventory.replacement=1;m.inventory.evolution=2;
    m.inventory.replacement_count=1;m.inventory.replacements[0]=3;
    tap_inventory(&m,&state,C3_PAD_B);CHECK(m.page==C3_GAME_ITEM_ACTIONS);
    CHECK(m.inventory.move==-1&&m.inventory.replacement==-1&&m.inventory.evolution==-1&&!m.inventory.replacement_count);
    tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_TARGET);
    CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
    /* A key item (field function fn_80021A9C, here the GEAR) has no Pokemon
     * to choose: unregistered, the bag says it can't be used now and the
     * save is untouched; registered by the field, USE closes the menu with
     * the item for its script. */
    w16(body+0x840,532);w16(body+0x840+2,1);
    m.page=C3_GAME_HUB;m.selection=1;tap_inventory(&m,&state,C3_PAD_A);tap_inventory(&m,&state,C3_PAD_R);
    CHECK(m.page==C3_GAME_ITEMS&&m.pocket==1&&m.count==1);
    tap_inventory(&m,&state,C3_PAD_X);CHECK(m.page==C3_GAME_ITEM_ACTIONS&&m.selection==0);
    memcpy(before,body,C3_SAVE_BODY_SIZE);m.key_item_count=0;
    tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_RESULT&&strstr(m.error,"can't be used now"));
    CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
    tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEMS);
    tap_inventory(&m,&state,C3_PAD_X);m.key_items[0]=13;m.key_items[1]=532;m.key_item_count=2;
    {C3N3dsInput input={.pressed=C3_PAD_A,.held=C3_PAD_A};C3IngameEvent used=c3_ingame_update(&m,&state,&input,1.0f/60.0f);
     CHECK(used.kind==C3_INGAME_USE_ITEM&&used.item==532&&m.page==C3_GAME_ITEM_ACTIONS);}
    CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
    /* #95: each pocket offers the original's field actions plus SWITCH.
     * KEY ITEMS: USE, SWITCH, CANCEL (no GIVE or TOSS). */
    m.page=C3_GAME_ITEM_ACTIONS;m.selection=0;
    for(int i=0;i<4;++i)tap_inventory(&m,&state,C3_PAD_DOWN);
    CHECK(m.page==C3_GAME_ITEM_ACTIONS&&m.selection==2);
    m.selection=1;tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_TARGET&&m.inventory.action==C3_INVENTORY_REORDER);
    tap_inventory(&m,&state,C3_PAD_B);CHECK(m.page==C3_GAME_ITEM_ACTIONS);
    m.selection=2;tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEMS&&m.pocket==1);
    CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
    /* POKE BALLS: GIVE, TOSS, SWITCH, CANCEL; TOSS's quantity page backs
     * out onto TOSS. */
    m.page=C3_GAME_ITEM_ACTIONS;m.inventory.pocket=2;m.inventory.slot=0;m.selection=0;
    tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_TARGET&&m.inventory.action==C3_INVENTORY_GIVE);
    tap_inventory(&m,&state,C3_PAD_B);CHECK(m.page==C3_GAME_ITEM_ACTIONS);
    m.selection=1;tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_QUANTITY&&m.inventory.action==C3_INVENTORY_TOSS);
    tap_inventory(&m,&state,C3_PAD_B);CHECK(m.page==C3_GAME_ITEM_ACTIONS&&m.selection==1);
    for(int i=0;i<4;++i)tap_inventory(&m,&state,C3_PAD_DOWN);
    CHECK(m.selection==3);
    /* TMs: USE, GIVE, SWITCH, CANCEL (no TOSS). */
    m.inventory.pocket=3;m.selection=2;tap_inventory(&m,&state,C3_PAD_A);
    CHECK(m.page==C3_GAME_ITEM_TARGET&&m.inventory.action==C3_INVENTORY_REORDER);
    tap_inventory(&m,&state,C3_PAD_B);m.selection=0;for(int i=0;i<4;++i)tap_inventory(&m,&state,C3_PAD_DOWN);
    CHECK(m.page==C3_GAME_ITEM_ACTIONS&&m.selection==3);
    CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
    /* Touch rows match each pocket's list: 3 for KEY ITEMS, 4 for TMs. */
    m.inventory.pocket=1;CHECK(c3_ingame_hit(&m,160,65+2*25+5)==2&&c3_ingame_hit(&m,160,65+3*25+5)==C3_INGAME_HIT_NONE);
    m.inventory.pocket=3;CHECK(c3_ingame_hit(&m,160,65+3*25+5)==3&&c3_ingame_hit(&m,160,65+4*25+5)==C3_INGAME_HIT_NONE);
    m.inventory.pocket=0;CHECK(c3_ingame_hit(&m,160,65+4*25+5)==4);
    /* Other items keep their Pokemon target. */
    m.page=C3_GAME_ITEMS;m.pocket=0;m.count=1;m.selection=0;m.order[0]=0;tap_inventory(&m,&state,C3_PAD_X);
    tap_inventory(&m,&state,C3_PAD_A);CHECK(m.page==C3_GAME_ITEM_TARGET);
    /* #104: a TM speaks the original's learn-move lines (fn_802600E4), not
     * "Done.": 0x423D into a free slot; 0x4248 then 0x423D over a forgotten
     * move; 0x4241 when declined; 0x4244 already known; 0x423F not
     * compatible; 0x424C a Shadow Pokemon. */
    {uint8_t *q=body+PARTY+312;const char *nick="DUSK";memset(q+0x2e,0,22);for(unsigned i=0;nick[i];++i)w16(q + 0x2e + i*2,(uint8_t)nick[i]);
     CHECK(r16(q)==197);q[0xcb]=0;w16(q+0xd8,0);
     tm_moves(q,44,46,33,0);w16(body+0x92c,303);w16(body+0x92e,1);tm_use(&m,&state);
     CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_OK);
     CHECK(!strcmp(m.error,"DUSK learned\nHYPER BEAM!"));CHECK(r16(q+0x84)==63&&!r16(body+0x92c));
     tm_moves(q,44,46,33,98);w16(body+0x92c,303);w16(body+0x92e,1);tm_use(&m,&state);
     CHECK(m.page==C3_GAME_ITEM_CHOICE&&m.inventory_choice==C3_INVENTORY_NEED_REPLACEMENT);
     m.selection=1;tap_inventory(&m,&state,C3_PAD_A);
     CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_OK&&r16(q+0x7c)==63);
     CHECK(!strcmp(m.error,"1, 2, and... ... ... \nPoof!\n\nDUSK forgot how to use\nROAR. And...\n\nDUSK learned\nHYPER BEAM!"));
     tm_moves(q,44,46,33,98);w16(body+0x92c,303);w16(body+0x92e,1);memcpy(before,body,C3_SAVE_BODY_SIZE);tm_use(&m,&state);
     CHECK(m.page==C3_GAME_ITEM_CHOICE);m.selection=4;tap_inventory(&m,&state,C3_PAD_A);
     CHECK(m.page==C3_GAME_ITEM_RESULT&&m.inventory_result.code==C3_INVENTORY_NO_EFFECT);
     CHECK(!strcmp(m.error,"DUSK did not learn\nthe move HYPER BEAM."));CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
     tm_moves(q,44,63,33,98);memcpy(before,body,C3_SAVE_BODY_SIZE);tm_use(&m,&state);
     CHECK(m.page==C3_GAME_ITEM_RESULT&&!strcmp(m.error,"DUSK already knows\nHYPER BEAM."));CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
     tm_moves(q,44,46,33,0);w16(body+0x92c,304);memcpy(before,body,C3_SAVE_BODY_SIZE);tm_use(&m,&state);
     CHECK(m.page==C3_GAME_ITEM_RESULT&&!strcmp(m.error,"DUSK and QUICK ATTACK\nare not compatible.\nThe move can't be learned."));
     CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
     w16(body+0x92c,303);w16(q+0xd8,1);w32(q+0xdc,0);memcpy(before,body,C3_SAVE_BODY_SIZE);tm_use(&m,&state);
     CHECK(m.page==C3_GAME_ITEM_RESULT&&!strcmp(m.error,"It can't be used on a SHADOW\nPOKeMON!"));CHECK(!memcmp(before,body,C3_SAVE_BODY_SIZE));
     w16(q+0xd8,0);}
    free(before);c3_ingame_close(&m);c3_game_state_free(&state);free(data);free(pack);unlink(path);rmdir(dir);
    if(argc==3)original_choices(argv[1],argv[2]);
    printf("Inventory UI: %u checks passed.\n",checks);return 0;
}
