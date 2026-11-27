#include "bottom_screen.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *pack;
static C3UiAssets assets;
static C3BottomUi screen;
/* Drawing can span several scanouts. Only publish the completed CPU image. */
static unsigned char frame[320u*240u*3u];
static size_t pending_bytes;
static int pending_format;
/* Publication is double-buffered through libctru itself (#64). The text
 * console owns one of the bottom screen's two linear buffers (console_fb);
 * once a UI image is published, double buffering is switched on and each
 * image is copied into the back buffer and queued with gfxScreenSwapBuffers,
 * the same call gfxSwapBuffers makes. If the previous swap has not been
 * taken by the vblank yet (gspIsPresentPending, a shared-memory read), the
 * back buffer may still be scanning out, so the image waits in `frame` and
 * c3_bottom_screen_flush (from c3_n3ds_poll) or the next present publishes
 * it. Nothing here waits, allocates VRAM or builds a GSP descriptor. */
static unsigned char *console_fb;
static const unsigned char *published;
static int flipping,deferred;

void c3_bottom_screen_init(void)
{
    /* Called after consoleInit, while the bottom screen is single-buffered. */
    if(!console_fb)console_fb=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL);
    FILE *f=fopen("sdmc:/3ds/Colosseum3DS/boot/ui.c3ui","rb");
    if(!f||pack){if(f)fclose(f);return;}
    if(fseek(f,0,SEEK_END)){fclose(f);return;}
    long size=ftell(f);
    if(size<32||size>1024*1024||fseek(f,0,SEEK_SET)){fclose(f);return;}
    unsigned char *data=malloc((size_t)size);
    if(data&&fread(data,1,(size_t)size,f)==(size_t)size&&!ferror(f)&&
       c3_ui_assets_open(&assets,data,(size_t)size))pack=data;
    else free(data);
    fclose(f);
}

void c3_bottom_screen_close(void)
{
    free(pack);pack=NULL;assets=(C3UiAssets){0};pending_bytes=0;deferred=0;
}

int c3_bottom_screen_has_original_assets(void){return pack!=NULL;}
const C3UiAssets *c3_bottom_screen_assets(void){return pack?&assets:NULL;}

C3BottomUi *c3_bottom_screen_begin(void)
{
    const ConsoleFont *font=&consoleGetDefault()->font;
    int format=gfxGetScreenFormat(GFX_BOTTOM)==GSP_RGB565_OES?C3_UI_ROTATED_RGB565:C3_UI_ROTATED_BGR8;
    deferred=0;pending_format=format;pending_bytes=320u*240u*(format==C3_UI_ROTATED_RGB565?2u:3u);
    c3_ui_begin(&screen,frame,format,&assets,
        font->gfx&&font->asciiOffset==0&&font->numChars>=128?font->gfx:NULL);
    return &screen;
}

static void publish(void)
{
    int format=gfxGetScreenFormat(GFX_BOTTOM)==GSP_RGB565_OES?C3_UI_ROTATED_RGB565:C3_UI_ROTATED_BGR8;
    if(format!=pending_format){pending_bytes=0;deferred=0;return;}
    /* The queued buffer is not on screen until the vblank takes it; until
     * then the back buffer can be the one scanning out. */
    if(gspIsPresentPending(GFX_BOTTOM)){deferred=1;return;}
    if(!flipping){gfxSetDoubleBuffering(GFX_BOTTOM,true);flipping=1;}
    unsigned char *back=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL);
    if(!back){pending_bytes=0;deferred=0;return;}
    memcpy(back,frame,pending_bytes);
    gfxFlushBuffers();
    gfxScreenSwapBuffers(GFX_BOTTOM,false);
    published=back;pending_bytes=0;deferred=0;
}

void c3_bottom_screen_present(void)
{
    if(pending_bytes)publish();
}

void c3_bottom_screen_flush(void)
{
    if(deferred&&pending_bytes)publish();
}

void c3_bottom_screen_console(void)
{
    /* Text console output lands in console_fb: make it current and go back
     * to single buffering so printf output shows without swaps. */
    if(!flipping)return;
    deferred=0;pending_bytes=0;
    if(console_fb&&gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL)==console_fb)
        gfxScreenSwapBuffers(GFX_BOTTOM,false);
    gfxSetDoubleBuffering(GFX_BOTTOM,false);flipping=0;
    published=NULL;
}

const unsigned char *c3_bottom_screen_pixels(void)
{
    /* The newest published image (queued or already on screen). */
    return published?published:gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL);
}

void c3_bottom_screen_title(int waiting,int accepted)
{
    C3BottomUi *ui=c3_bottom_screen_begin();
    c3_ui_title(ui,waiting,accepted);
    c3_bottom_screen_present();
}

void c3_bottom_screen_notice(const char *title,const char *text,const char *footer)
{
    C3BottomUi *ui=c3_bottom_screen_begin();
    c3_ui_header(ui,title,"");c3_ui_panel(ui,7,55,306,157);
    c3_ui_text(ui,18,63,283,8,text,C3_UI_WHITE);
    c3_ui_footer(ui,footer);
    c3_bottom_screen_present();
}
