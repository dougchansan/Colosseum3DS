#include "colosseum3ds/bottom_ui.h"
#include "game_menu.h"
#include "game_ui_views.h"
#include "n3ds_platform.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BYTES (320u*240u*3u)
#define TABLE (32u+C3_UI_SPRITES_V1*16u+95u*8u)
#define PACK (TABLE+C3_UI_SPRITES_V1*8u*8u*4u+95u*256u)
static void put32(unsigned char *p,uint32_t n)
{for(unsigned i=0;i<4;++i)p[i]=(unsigned char)(n>>(8*i));}

static unsigned char *fixture(void)
{
    unsigned char *d=calloc(1,PACK);assert(d);
    memcpy(d,"C3UI",4);put32(d+4,1);put32(d+8,PACK);put32(d+12,C3_UI_SPRITES_V1);put32(d+16,95);
    unsigned next=TABLE;
    for(unsigned i=0;i<C3_UI_SPRITES_V1;++i){
        unsigned char *e=d+32+i*16;put32(e,8);put32(e+4,8);put32(e+8,next);put32(e+12,256);
        for(unsigned k=0;k<64;++k){d[next+k*4]=50;d[next+k*4+1]=100;d[next+k*4+2]=150;d[next+k*4+3]=255;}
        next+=256;
    }
    for(unsigned i=0;i<95;++i){
        unsigned char *e=d+32+C3_UI_SPRITES_V1*16+i*8;put32(e,8);put32(e+4,next);
        for(unsigned k=0;k<8;++k)d[next+k*16+k]=255;
        next+=256;
    }
    assert(next==PACK);return d;
}

static unsigned rgb565_pixel(const unsigned char *p,unsigned x,unsigned y)
{size_t at=((size_t)x*240u+239u-y)*2u;return (unsigned)p[at]|(unsigned)p[at+1]<<8;}
static void rgb565_screen(const C3UiAssets *assets)
{
    const size_t bytes=320u*240u*2u;unsigned char *guard=malloc(bytes+32);assert(guard);
    memset(guard,0xa5,bytes+32);C3BottomUi ui;
    c3_ui_begin(&ui,guard+16,C3_UI_ROTATED_RGB565,assets,NULL);
    c3_ui_rect(&ui,0,0,320,240,0);
    c3_ui_rect(&ui,0,0,1,1,0xff0000);c3_ui_rect(&ui,319,0,1,1,0x00ff00);c3_ui_rect(&ui,0,239,1,1,0x0000ff);
    assert(rgb565_pixel(ui.pixels,0,0)==0xf800&&rgb565_pixel(ui.pixels,319,0)==0x07e0&&rgb565_pixel(ui.pixels,0,239)==0x001f);
    const uint8_t red[]={255,0,0,128};c3_ui_rgba(&ui,red,1,1,2,3,1,1);
    assert(rgb565_pixel(ui.pixels,2,3)==0x8000);
    c3_ui_title(&ui,1,0);C3UiPager pager={0};c3_ui_dialogue(&ui,&pager,"RGB565 native framebuffer bounds",1,1);
    for(unsigned k=0;k<16;++k)assert(guard[k]==0xa5&&guard[bytes+16+k]==0xa5);
    free(guard);
}

/* Version 2 packs append C3_UI_BALL; version 1 packs stay valid without it. */
static void ball_sprite(const C3UiAssets *v1)
{
    const unsigned count=C3_UI_SPRITES_V2,table=32u+count*16u+95u*8u,size=table+count*256u+95u*256u;
    unsigned char *d=calloc(1,size);assert(d);
    memcpy(d,"C3UI",4);put32(d+4,2);put32(d+8,size);put32(d+12,count);put32(d+16,95);
    unsigned next=table;
    for(unsigned i=0;i<count;++i){
        unsigned char *e=d+32+i*16;put32(e,8);put32(e+4,8);put32(e+8,next);put32(e+12,256);
        for(unsigned k=0;k<64;++k){d[next+k*4]=(unsigned char)(10*i);d[next+k*4+3]=255;}
        next+=256;
    }
    for(unsigned i=0;i<95;++i){unsigned char *e=d+32+count*16+i*8;put32(e,8);put32(e+4,next);next+=256;}
    assert(next==size);
    C3UiAssets a={0};assert(c3_ui_assets_open(&a,d,size)&&a.sprites==C3_UI_SPRITES_V2);
    const uint8_t *rgba=NULL;unsigned w=0,h=0;
    assert(c3_ui_sprite_pixels(&a,C3_UI_BALL,&rgba,&w,&h)&&w==8&&h==8&&rgba[0]==10*C3_UI_BALL);
    assert(c3_ui_sprite_pixels(&a,C3_UI_STORY,&rgba,&w,&h)&&rgba[0]==0);
    assert(!c3_ui_sprite_pixels(&a,C3_UI_TALK_ARROW,&rgba,&w,&h));
    assert(v1->sprites==C3_UI_SPRITES_V1&&!c3_ui_sprite_pixels(v1,C3_UI_BALL,&rgba,&w,&h));
    assert(!c3_ui_sprite_pixels(NULL,0,&rgba,&w,&h));
    /* Text still reads the glyph table after the eleventh sprite entry. */
    unsigned char *pixels=calloc(1,BYTES);assert(pixels);C3BottomUi ui;
    c3_ui_begin(&ui,pixels,0,&a,NULL);c3_ui_text(&ui,10,10,200,1,"Ball",0xffffff);
    c3_ui_sprite(&ui,C3_UI_BALL,0,0,8,8);assert(pixels[0]==10*C3_UI_BALL);
    free(pixels);
    put32(d+4,1);assert(!c3_ui_assets_open(&a,d,size)); /* v1 must list ten */
    put32(d+4,3);assert(c3_ui_assets_open(&a,d,size)&&a.extra_glyphs==0);
    put32(d+4,4);assert(!c3_ui_assets_open(&a,d,size));
    put32(d+4,2);put32(d+12,C3_UI_SPRITES_V1);assert(!c3_ui_assets_open(&a,d,size));
    free(d);
}

/* Version 3 appends non-ASCII glyphs; the text box decodes UTF-8 and the
 * decoder's colour markup, which has no width. */
static void extra_glyphs(void)
{
    const unsigned count=C3_UI_SPRITES_V2,table=32u+count*16u+95u*8u+2u*16u,size=table+count*256u+97u*256u;
    unsigned char *d=calloc(1,size);assert(d);
    memcpy(d,"C3UI",4);put32(d+4,3);put32(d+8,size);put32(d+12,count);put32(d+16,95);put32(d+20,2);
    unsigned next=table;
    for(unsigned i=0;i<count;++i){unsigned char *e=d+32+i*16;put32(e,8);put32(e+4,8);put32(e+8,next);put32(e+12,256);next+=256;}
    for(unsigned i=0;i<95;++i){unsigned char *e=d+32+count*16+i*8;put32(e,6);put32(e+4,next);next+=256;}
    const unsigned codes[2]={0xe9,0x2642};
    for(unsigned i=0;i<2;++i){
        unsigned char *e=d+32+count*16+95*8+i*16;put32(e,codes[i]);put32(e+4,7);put32(e+8,next);
        d[next]=255; /* one opaque texel at the glyph origin */
        next+=256;
    }
    assert(next==size);
    C3UiAssets a={0};assert(c3_ui_assets_open(&a,d,size)&&a.extra_glyphs==2);
    unsigned char *pixels=calloc(1,BYTES);assert(pixels);C3BottomUi ui;
    c3_ui_begin(&ui,pixels,0,&a,NULL);
    /* "\xc3\xa9" is e-acute: one glyph with advance 7, drawn at x=10. */
    size_t drawn=c3_ui_text(&ui,10,10,200,1,"\xc3\xa9\x1b" "C47ff25ff\xe2\x99\x82",0xffffff);
    assert(drawn==strlen("\xc3\xa9\x1b" "C47ff25ff\xe2\x99\x82"));
    /* RGB8 rows: e-acute's texel in white at (10,10); the gender sign
     * after it (advance 7) in the palette green the markup selected. */
    const unsigned char *p=pixels+((size_t)10*320u+10u)*3u,*q=pixels+((size_t)10*320u+17u)*3u;
    assert(p[0]==0xff&&p[1]==0xff&&p[2]==0xff);
    assert(q[0]==0x47&&q[1]==0xff&&q[2]==0x25);
    free(pixels);
    put32(d+32+count*16+95*8+16,0xe9);assert(!c3_ui_assets_open(&a,d,size)); /* codes must ascend */
    free(d);
}

/* Rotated, bilinear blend into the top screen's rotated BGR8 layout. */
static unsigned char *top_px(unsigned char *fb,int x,int y){return fb+((size_t)x*240u+(size_t)(239-y))*3u;}
static void spin_sprite(void)
{
    const size_t bytes=400u*240u*3u;unsigned char *guard=malloc(bytes+32);assert(guard);
    memset(guard,0xa5,16);memset(guard+16,0,bytes);memset(guard+16+bytes,0xa5,16);
    unsigned char *fb=guard+16;
    const uint8_t two[]={255,0,0,255, 0,0,255,255}; /* left red, right blue */
    c3_ui_spin_rgba(fb,400,240,two,2,1,200,120,20,1.0f,0.0f);
    /* Bilinear: texel centres mix a little of their neighbour. */
    assert(top_px(fb,195,120)[2]>230&&top_px(fb,195,120)[0]<25);
    assert(top_px(fb,205,120)[0]>230&&top_px(fb,205,120)[2]<25);
    assert(top_px(fb,200,95)[0]==0&&top_px(fb,200,95)[2]==0); /* 1 px tall source: ~20 px band */
    memset(fb,0,bytes);
    c3_ui_spin_rgba(fb,400,240,two,2,1,200,120,20,0.0f,1.0f); /* quarter turn clockwise */
    assert(top_px(fb,200,115)[2]>230&&top_px(fb,200,115)[0]<25);
    assert(top_px(fb,200,125)[0]>230&&top_px(fb,200,125)[2]<25);
    assert(top_px(fb,175,120)[0]==0&&top_px(fb,175,120)[2]==0); /* band now vertical */
    /* Half transparent texels blend with what is already there. */
    memset(fb,0,bytes);
    uint8_t half[4*4*4];for(unsigned k=0;k<16;++k){half[k*4]=half[k*4+1]=half[k*4+2]=255;half[k*4+3]=128;}
    c3_ui_spin_rgba(fb,400,240,half,4,4,50,50,8,1.0f,0.0f);
    assert(top_px(fb,50,50)[1]>=126&&top_px(fb,50,50)[1]<=130);
    /* Corners clip; nothing escapes the framebuffer. */
    c3_ui_spin_rgba(fb,400,240,two,2,1,0,0,64,0.7071f,0.7071f);
    c3_ui_spin_rgba(fb,400,240,two,2,1,399,239,64,-0.7071f,0.7071f);
    c3_ui_spin_rgba(fb,400,240,two,2,1,-1000,5000,64,1.0f,0.0f);
    c3_ui_spin_rgba(fb,400,240,two,2,1,10,10,64,2.0f,0.0f); /* rejected */
    c3_ui_spin_rgba(NULL,400,240,two,2,1,10,10,64,1.0f,0.0f);
    for(unsigned k=0;k<16;++k)assert(guard[k]==0xa5&&guard[bytes+16+k]==0xa5);
    free(guard);
}

static const unsigned char *layer_px(const unsigned char *layer,unsigned x,unsigned y)
{return layer+((size_t)y*320u+x)*4u;}

/* The top screen's talk window: a transparent RGBA8 layer, typing one
 * character per frame, four lines a page, the arrow only before a KeyWait,
 * Yes/No only once the last page is printed, presses dropped meanwhile. */
static void top_dialogue(const C3UiAssets *a)
{
    const size_t bytes=320u*240u*4u;unsigned char *guard=malloc(bytes+32);assert(guard);
    memset(guard,0x77,bytes+32);unsigned char *layer=guard+16;C3BottomUi ui;
    c3_ui_begin(&ui,layer,C3_UI_RGBA8,a,NULL);
    for(size_t i=0;i<bytes;++i)assert(!layer[i]);
    c3_ui_fill(&ui,0,0,1,1,0xff0000,128);assert(!memcmp(layer_px(layer,0,0),"\x80\0\0\x80",4));
    c3_ui_fill(&ui,0,0,1,1,0xff0000,128);assert(layer_px(layer,0,0)[0]==192&&layer_px(layer,0,0)[3]==192);
    c3_ui_fill(&ui,INT_MIN,INT_MIN,INT_MAX,INT_MAX,0,10);c3_ui_fill(&ui,0,0,5,5,0,256);
    /* Typing counts glyphs and spaces; the pen follows the last glyph. */
    c3_ui_begin(&ui,layer,C3_UI_RGBA8,a,NULL);ui.reveal_on=1;ui.reveal=3;
    c3_ui_text(&ui,10,10,200,1,"AB CD",0xffffff);assert(ui.reveal_cut&&ui.pen_x==26&&ui.pen_y==10);
    assert(layer_px(layer,18,10)[3]&&!layer_px(layer,26,10)[3]);
    ui.reveal=5;ui.reveal_cut=0;c3_ui_text(&ui,10,10,200,1,"AB CD",0xffffff);assert(!ui.reveal_cut&&ui.pen_x==50);
    ui.reveal_on=0;

    C3FieldStoryView story={.control=1,.dialogue=1,.message_id=7,.page_serial=1,.page_more=1,.choice=1};
    snprintf(story.message,sizeof story.message,"L1\nL2\nL3\nL4\nL5\nL6");
    C3TopDialogue d={0};C3UiPager pager={0};
    assert(c3_field_top_dialogue_active(FIELD_CONTROL,PAUSE_CLOSED,&story));
    assert(!c3_field_top_dialogue_active(FIELD_ARRIVAL,PAUSE_CLOSED,&story)&&!c3_field_top_dialogue_active(FIELD_CONTROL,PAUSE_SAVE,&story));
    c3_top_dialogue_tick(&d,&story,&pager,0);assert(!d.complete&&d.typed==0);
    c3_ui_begin(&ui,layer,C3_UI_RGBA8,a,NULL);c3_top_dialogue_draw(&ui,&d,&story,&pager);
    assert(!d.complete&&d.drawn==c3_top_dialogue_key(&d,&story,&pager));
    uint16_t pressed=0x0301u;assert(c3_top_dialogue_filter(&d,&pressed)&&!pressed);
    for(unsigned frame=0;!d.complete;++frame){
        assert(frame<20);c3_top_dialogue_tick(&d,&story,&pager,0.02f);
        assert(c3_top_dialogue_key(&d,&story,&pager)!=d.drawn);
        c3_ui_begin(&ui,layer,C3_UI_RGBA8,a,NULL);c3_top_dialogue_draw(&ui,&d,&story,&pager);
    }
    /* 4 lines: "L1".."L4" (2 glyphs each, newline free) = 8 characters. */
    assert((unsigned)d.typed==8u&&pager.more&&pager.next==12);
    /* The box: black at alpha 127 inside, nothing beyond its feather or
     * outside the band. The arrow (this pack's fallback sprite) after L4. */
    assert(!memcmp(layer_px(layer,200,180),"\0\0\0\x7f",4)&&!layer_px(layer,11,180)[3]&&!layer_px(layer,5,5)[3]);
    assert(!memcmp(layer_px(layer,46,208),"\x32\x64\x96\xff",4));
    for(unsigned y=0;y<240;++y)if(y<C3_TOP_DIALOGUE_BAND_Y||y>=C3_TOP_DIALOGUE_BAND_Y+C3_TOP_DIALOGUE_BAND_H)
        for(unsigned x=0;x<320;++x)assert(!layer_px(layer,x,y)[3]);
    assert(!layer_px(layer,30,110)[3]); /* no Yes/No before the last page */
    pressed=0x0100u;assert(!c3_top_dialogue_filter(&d,&pressed)&&pressed==0x0100u);
    assert(c3_ui_pager_advance(&pager,&pressed)&&pager.offset==12);
    c3_top_dialogue_tick(&d,&story,&pager,0);assert(!d.complete&&d.typed==0);
    story.page_more=0;
    while(!d.complete){c3_top_dialogue_tick(&d,&story,&pager,0.25f);c3_ui_begin(&ui,layer,C3_UI_RGBA8,a,NULL);c3_top_dialogue_draw(&ui,&d,&story,&pager);}
    assert(c3_top_dialogue_key(&d,&story,&pager)==d.drawn); /* the choice opened with the last character */
    assert(!pager.more&&!memcmp(layer_px(layer,30,110),"\x32\x64\x96\xff",4)); /* the frame (fallback panel) */
    assert(!memcmp(layer_px(layer,46,208),"\0\0\0\x7f",4)); /* no arrow at the message's end */
    /* The bob moves the arrow; it is in the key only while shown. */
    uint32_t key=c3_top_dialogue_key(&d,&story,&pager);c3_top_dialogue_tick(&d,&story,&pager,0.2f);
    assert(c3_top_dialogue_key(&d,&story,&pager)==key);
    story.choice_no=1;assert(c3_top_dialogue_key(&d,&story,&pager)!=key);
    /* A choice with no message: no box, nothing to print. */
    story.message[0]=0;story.page_serial=2;pager=(C3UiPager){0};
    c3_top_dialogue_tick(&d,&story,&pager,0);assert(d.complete);
    c3_ui_begin(&ui,layer,C3_UI_RGBA8,a,NULL);c3_top_dialogue_draw(&ui,&d,&story,&pager);
    assert(!layer_px(layer,200,180)[3]&&layer_px(layer,30,110)[3]);
    for(unsigned k=0;k<16;++k)assert(guard[k]==0x77&&guard[bytes+16+k]==0x77);
    free(guard);
}

/* The field bottom screen keeps the idle P*DA hub while the top window
 * shows a message; taps then never answer a choice from the bottom screen.
 * Without the top window the message and its YES/NO box stay below. */
static void field_bottom_during_dialogue(void)
{
    C3FieldStoryView story={.control=1};
    assert(c3_field_bottom_hub(FIELD_CONTROL,PAUSE_CLOSED,&story,0)&&c3_field_bottom_hub(FIELD_FADE_IN,PAUSE_CLOSED,&story,0));
    assert(!c3_field_dialogue_touch(PAUSE_CLOSED,&story,0,250,170)&&!c3_field_dialogue_touch(PAUSE_CLOSED,&story,1,250,170));
    story.control=0;story.dialogue=1;snprintf(story.message,sizeof story.message,"Hello.");
    assert(c3_field_bottom_hub(FIELD_CONTROL,PAUSE_CLOSED,&story,1)&&!c3_field_bottom_hub(FIELD_CONTROL,PAUSE_CLOSED,&story,0));
    assert(!c3_field_bottom_hub(FIELD_ARRIVAL,PAUSE_CLOSED,&story,1)&&!c3_field_bottom_hub(FIELD_CONTROL,PAUSE_SAVE,&story,1));
    /* A tap anywhere advances the message, in either place. */
    assert(c3_field_dialogue_touch(PAUSE_CLOSED,&story,1,40,80)==C3_PAD_A&&c3_field_dialogue_touch(PAUSE_CLOSED,&story,0,40,80)==C3_PAD_A);
    assert(!c3_field_dialogue_touch(PAUSE_MAIN,&story,1,40,80));
    /* A choice: the bottom box picks the tapped answer; the top window's
     * choice ignores taps (on the hub's buttons too). */
    story.choice=1;story.choice_no=0;
    assert(c3_field_dialogue_touch(PAUSE_CLOSED,&story,0,250,170)==C3_PAD_A);
    assert(c3_field_dialogue_touch(PAUSE_CLOSED,&story,0,250,200)==(C3_PAD_A|C3_PAD_UP));
    story.choice_no=1;
    assert(c3_field_dialogue_touch(PAUSE_CLOSED,&story,0,250,200)==C3_PAD_A);
    assert(c3_field_dialogue_touch(PAUSE_CLOSED,&story,0,250,170)==(C3_PAD_A|C3_PAD_UP));
    assert(!c3_field_dialogue_touch(PAUSE_CLOSED,&story,0,40,80));
    for(int y=0;y<240;y+=7)for(int x=0;x<320;x+=9)assert(!c3_field_dialogue_touch(PAUSE_CLOSED,&story,1,x,y));
    /* An unplayable battle's reason stays on the bottom screen; a tap
     * there still means A. */
    story=(C3FieldStoryView){0};snprintf(story.blocked,sizeof story.blocked,"Not playable.");
    assert(!c3_field_bottom_hub(FIELD_CONTROL,PAUSE_CLOSED,&story,0)&&c3_field_dialogue_touch(PAUSE_CLOSED,&story,0,40,80)==C3_PAD_A);
}

int main(void)
{
    spin_sprite();
    unsigned char *data=fixture();C3UiAssets a={0};assert(c3_ui_assets_open(&a,data,PACK));
    rgb565_screen(&a);
    ball_sprite(&a);extra_glyphs();top_dialogue(&a);field_bottom_during_dialogue();
    C3UiAssets previous=a;
    assert(!c3_ui_assets_open(&a,data,PACK-1));assert(a.data==previous.data&&a.size==previous.size);
    put32(data+32+8,0);assert(!c3_ui_assets_open(&a,data,PACK));put32(data+32+8,TABLE);
    put32(data+32,7);assert(!c3_ui_assets_open(&a,data,PACK));put32(data+32,8);
    put32(data+20,1);assert(!c3_ui_assets_open(&a,data,PACK));put32(data+20,0);
    put32(data+32+C3_UI_SPRITES_V1*16,17);assert(!c3_ui_assets_open(&a,data,PACK));put32(data+32+C3_UI_SPRITES_V1*16,8);
    for(size_t i=0;i<TABLE;i+=17)assert(!c3_ui_assets_open(&a,data,i));
    unsigned char *guard=malloc(BYTES+32),*rotated=malloc(BYTES);assert(guard&&rotated);
    memset(guard,0xa5,BYTES+32);C3BottomUi ui,r;
    c3_ui_begin(&ui,guard+16,0,&a,NULL);c3_ui_begin(&r,rotated,1,&a,NULL);
    c3_ui_rect(&ui,-8,-9,20,30,0xab3456);c3_ui_rect(&r,-8,-9,20,30,0xab3456);
    c3_ui_rect(&ui,INT_MIN,INT_MIN,INT_MAX,INT_MAX,0);
    c3_ui_sprite(&ui,0,INT_MAX,INT_MIN,100,100);c3_ui_panel(&ui,INT_MAX,INT_MIN,100,100);
    c3_ui_text(&ui,INT_MAX,INT_MIN,100,2,"Safe clipping",0xffffff);
    for(unsigned y=0;y<240;++y)for(unsigned x=0;x<320;++x){
        size_t at=(y*320u+x)*3u,rt=(x*240u+239u-y)*3u;
        assert(ui.pixels[at]==rotated[rt+2]&&ui.pixels[at+1]==rotated[rt+1]&&ui.pixels[at+2]==rotated[rt]);
    }
    C3GameMenu menu;C3GameMenuSave save={.valid=1,.can_continue=1,.name="WES",.location="OUTSKIRT STAND"};
    c3_game_menu_init(&menu,&save,NULL);
    for(unsigned page=0;page<=C3_MENU_ERROR;++page){
        menu.page=(C3GameMenuPage)page;
        for(unsigned selection=0;selection<(page==C3_MENU_MAIN?6u:1u);++selection){
            menu.selection=selection;c3_ui_begin(&ui,guard+16,0,&a,NULL);c3_game_menu_draw_to(&menu,&ui);
            for(unsigned k=0;k<16;++k)assert(guard[k]==0xa5&&guard[BYTES+16+k]==0xa5);
        }
    }
    C3UiPager pager={0};char long_text[1200];memset(long_text,'W',sizeof long_text-1);long_text[sizeof long_text-1]=0;
    c3_ui_pager_sync(&pager,123);c3_ui_dialogue(&ui,&pager,long_text,1,1);assert(pager.more&&pager.next>0);
    uint16_t directions=0x000fu;assert(!c3_ui_pager_advance(&pager,&directions)&&!directions);
    uint16_t pressed=0x030fu;assert(c3_ui_pager_advance(&pager,&pressed));assert(!pressed&&pager.offset>0);
    unsigned pages=1;
    do{
        size_t old=pager.offset;c3_ui_dialogue(&ui,&pager,long_text,1,0);assert(pager.next>old);
        if(!pager.more)break;
        pressed=0x100u;assert(c3_ui_pager_advance(&pager,&pressed));assert(++pages<32);
    }while(1);
    pressed=0x100u;assert(!c3_ui_pager_advance(&pager,&pressed)&&pressed==0x100u);
    c3_ui_pager_sync(&pager,124);assert(!pager.offset&&!pager.next&&!pager.more);
    c3_ui_begin(&ui,guard+16,0,&a,NULL);
    c3_ui_title(&ui,1,0);c3_ui_title(&ui,0,1);c3_ui_title(&ui,0,0);
    unsigned title_left=320,title_right=0,title_top=240,title_bottom=0;
    for(unsigned y=62;y<82;++y)for(unsigned x=0;x<320;++x){
        size_t at=(y*320u+x)*3u;
        if(ui.pixels[at]==(C3_UI_WHITE>>16)&&ui.pixels[at+1]==((C3_UI_WHITE>>8)&255)&&ui.pixels[at+2]==(C3_UI_WHITE&255)){
            if(x<title_left)title_left=x;
            if(x>title_right)title_right=x;
            if(y<title_top)title_top=y;
            if(y>title_bottom)title_bottom=y;
        }
    }
    assert(title_left+title_right>=318&&title_left+title_right<=320&&title_bottom-title_top+1>=10);
    c3_ui_experience(&ui,10,150,102,1,2);
    assert(ui.pixels[(151u*320u+11u)*3u]==0x88&&ui.pixels[(151u*320u+60u)*3u]==0x88);
    assert(ui.pixels[(151u*320u+61u)*3u]==0x15);
    c3_ui_experience(&ui,10,150,102,UINT32_MAX,1);
    assert(ui.pixels[(151u*320u+110u)*3u]==0x88);
    c3_ui_experience(&ui,10,150,102,1,0);
    assert(ui.pixels[(151u*320u+11u)*3u]==0x15);
    c3_ui_hp_bar(&ui,10,160,102,1,2);
    assert(ui.pixels[(161u*320u+11u)*3u]==0xe8&&ui.pixels[(161u*320u+60u)*3u]==0xe8&&ui.pixels[(161u*320u+61u)*3u]==0x11);
    c3_ui_hp_bar(&ui,10,160,102,UINT_MAX,9);
    assert(ui.pixels[(161u*320u+110u)*3u]==0x50);
    c3_ui_hp_bar(&ui,10,160,102,1,0);
    assert(ui.pixels[(161u*320u+11u)*3u]==0x11);
    size_t consumed=c3_ui_text(&ui,2,2,40,1,"one two three",0xffffff);assert(consumed>0&&consumed<13);
    /* A hard line that does not fit is squeezed onto one row rather than
     * wrapped: fixture glyphs advance 8 and show ink up to 9 (shadow
     * included), so "AAAA AAAA" is 73 wide and may give up two pixels at its
     * space and one at each of the seven glyphs before the last. */
    assert(c3_ui_text_rows(&ui,73,"AAAA AAAA",NULL)==1&&c3_ui_text_rows(&ui,64,"AAAA AAAA",NULL)==1);
    assert(c3_ui_text_rows(&ui,63,"AAAA AAAA",NULL)==2&&c3_ui_text_rows(&ui,64,"AAAA AAAA\nAA",NULL)==2);
    /* Soft wrapping is by words; only a word wider than the row splits. */
    int split=-1;
    assert(c3_ui_text_rows(&ui,64,"",&split)==0&&!split);
    assert(c3_ui_text_rows(&ui,40,"one two three",&split)==4&&split==1); /* "three" is 41 wide */
    assert(c3_ui_text_rows(&ui,41,"one two three",&split)==3&&!split);
    assert(c3_ui_text_rows(&ui,57,"one two",&split)==1&&!split&&c3_ui_text_rows(&ui,49,"one two",&split)==2&&!split);
    assert(c3_ui_text_rows(&ui,C3_UI_MESSAGE_WIDTH,
        "Save your game here? Continue resumes at this area's entrance. Your party and progress will be kept.",&split)<=5&&!split);
    c3_ui_rect(&ui,0,0,320,240,0);
    assert(c3_ui_text(&ui,10,100,64,1,"AAAA AAAA",0xffffff)==9);
    {
        unsigned left=320,right=0;
        for(unsigned y=95;y<125;++y)for(unsigned x=0;x<320;++x){
            size_t at=(y*320u+x)*3u;
            if(ui.pixels[at]||ui.pixels[at+1]||ui.pixels[at+2]){if(x<left)left=x;if(x>right)right=x;}
        }
        assert(left==10&&right==72); /* ink; the black shadow at 73 ends the width */
    }
    /* A shorter value must end at the same visible right edge. Measure ink,
     * not padded character counts: this font has proportional advances. */
    const char *values[]={"9 PP","19/20 PP","100/100 PP","1","89/89","100/100"};
    for(unsigned i=0;i<sizeof values/sizeof *values;++i){
        c3_ui_rect(&ui,0,0,320,240,0);
        assert(c3_ui_text_right(&ui,299,20,120,values[i],0xffffff)>0);
        unsigned rightmost=0;
        for(unsigned y=20;y<37;++y)for(unsigned x=0;x<320;++x){
            size_t at=(y*320u+x)*3u;
            if(ui.pixels[at]==255&&ui.pixels[at+1]==255&&ui.pixels[at+2]==255)rightmost=x;
        }
        assert(rightmost==297); /* 298 is the original font's shadow. */
    }
    assert(!c3_ui_text_right(&ui,299,20,8,"100/100 PP",0xffffff));
    assert(!c3_ui_text_right(&ui,INT_MAX,INT_MIN,120,"99",0xffffff));
    c3_ui_hp(&ui,0,0,150,"UMBREON",0,0);c3_ui_hp(&ui,170,180,150,"ESPEON",UINT_MAX,UINT_MAX);
    /* Both letters of the left label must fit beside the numeric field. */
    assert(ui.pixels[((26u*320u)+17u)*3u]==(C3_UI_WHITE>>16));
    {   /* The menu face sits in the top-right corner; the bar stops short of it. */
        uint8_t face[21u*21u*4u];
        for(unsigned i=0;i<21u*21u;++i){face[i*4u]=0x12;face[i*4u+1u]=0x34;face[i*4u+2u]=0x56;face[i*4u+3u]=255;}
        c3_ui_rect(&ui,0,0,320,240,0);
        c3_ui_hp_face(&ui,5,47,151,"SUDOWOODO Lv35",94,94,face,21,21);
        const unsigned char *corner=ui.pixels+((50u*320u)+(5u+151u-8u-21u))*3u,*last=ui.pixels+((70u*320u)+(5u+151u-9u))*3u;
        assert(corner[0]==0x12&&corner[1]==0x34&&corner[2]==0x56&&last[0]==0x12&&last[2]==0x56);
        /* Bar row (y+22): green up to x+width-37, nothing green after it. */
        const unsigned char *bar_end=ui.pixels+((69u*320u)+(5u+151u-37u))*3u,*past=ui.pixels+((69u*320u)+(5u+151u-31u))*3u;
        assert(bar_end[1]==0xc6&&!(past[0]==0x50&&past[1]==0xc6));
        /* No face: the plain box, bar full width. */
        c3_ui_rect(&ui,0,0,320,240,0);
        c3_ui_hp_face(&ui,5,47,151,"SUDOWOODO Lv35",94,94,NULL,21,21);
        assert(ui.pixels[((69u*320u)+(5u+151u-11u))*3u+1u]==0xc6);
    }
    C3GameSummary summary={.name="WES",.floor=1,.money=1000};
    summary.party[0].species=197;summary.party[0].hp=summary.party[0].max_hp=89;
    summary.party[1].species=196;summary.party[1].hp=summary.party[1].max_hp=74;
    summary.party[0].level=26;summary.party[0].experience=0x4a6fu;
    summary.party[1].level=25;summary.party[1].experience=0x3ff4u;
    C3GameSummary original_summary=summary;C3FieldStoryView story={.control=1};
    for(unsigned phase=FIELD_SETUP;phase<=FIELD_CONTROL;++phase)for(unsigned page=PAUSE_CLOSED;page<=PAUSE_MESSAGE;++page){
        c3_ui_begin(&ui,guard+16,0,&a,NULL);
        c3_field_ui_draw_to(&ui,&summary,(FieldPhase)phase,(PausePage)page,0,0,"Saved.",&story,&pager);
        if(phase==FIELD_CONTROL&&page==PAUSE_CLOSED){
            /* The P*DA hub replaced the two-Pokemon HP panel (4d35744): this
             * fallback is only a status line, with no party panel left. */
            size_t at=(66u*320u+10u)*3u;assert(!(ui.pixels[at]==50&&ui.pixels[at+1]==100&&ui.pixels[at+2]==150));
            unsigned ink=0;
            for(unsigned y=80;y<97;++y)for(unsigned x=18;x<302;++x){
                size_t i=(y*320u+x)*3u,edge=(y*320u+4u)*3u;
                ink+=memcmp(ui.pixels+i,ui.pixels+edge,3)!=0;
            }
            assert(ink>0);
        }
    }
    story.dialogue=1;story.choice=1;story.choice_no=1;story.message_id=99;
    snprintf(story.message,sizeof story.message,"Would you like to battle?");
    C3FieldStoryView original_story=story;
    c3_field_ui_draw_to(&ui,&summary,FIELD_CONTROL,PAUSE_CLOSED,0,0,"",&story,&pager);
    assert(!memcmp(&story,&original_story,sizeof story)&&!memcmp(&summary,&original_summary,sizeof summary));
    C3BattlePreview *battle=calloc(1,sizeof *battle),*original_battle=malloc(sizeof *battle);assert(battle&&original_battle);
    C3BattlePreviewTables tables={0};memcpy(tables.bytes,"C3P1",4);
    battle->magic=0x43504231;battle->event_count=1;
    snprintf(battle->events[0].text,sizeof battle->events[0].text,"UMBREON used BITE!");
    for(unsigned i=0;i<4;++i){battle->mons[i].hp=89;battle->mons[i].maximum_hp=89;}
    for(unsigned i=0;i<4;++i){battle->mons[0].moves[i].id=44;battle->mons[0].moves[i].pp=20;battle->mons[0].moves[i].maximum_pp=25;}
    for(unsigned i=0;i<2;++i){
        battle->mons[i].species=summary.party[i].species;battle->mons[i].level=summary.party[i].level;
        for(unsigned k=0;k<4;++k)battle->original_request.player_party[i][0x5c+k]=(unsigned char)(summary.party[i].experience>>(24u-k*8u));
    }
    memcpy(original_battle,battle,sizeof *battle);
    for(unsigned page=C3_PREVIEW_MENU_EVENTS;page<=C3_PREVIEW_MENU_EXIT;++page){
        C3BattlePreviewMenu battle_menu={.page=(C3BattlePreviewMenuPage)page,.target=2};
        c3_ui_begin(&ui,guard+16,0,&a,NULL);
        c3_battle_ui_draw_to(&ui,battle,&tables,&battle_menu,NULL,"",&pager);
        assert(ui.pixels[(48u*320u+15u)*3u]==0x88);
        assert(!memcmp(original_battle,battle,sizeof *battle));
    }
    free(battle);free(original_battle);
    for(unsigned k=0;k<16;++k)assert(guard[k]==0xa5&&guard[BYTES+16+k]==0xa5);
    c3_game_menu_close(&menu);free(data);free(guard);free(rotated);
    puts("bottom UI: asset bounds, orientation, clipping, all menu pages and pagination passed");return 0;
}
