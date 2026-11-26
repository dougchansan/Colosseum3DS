/* Compile the production publisher with a bounded libctru surface stub. */
#include "bottom_screen.h"
#include <3ds.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define MAX_BYTES (320u*240u*3u)
static unsigned char guarded[MAX_BYTES+32u];
static unsigned char expected[MAX_BYTES];
static PrintConsole console;
static int screen_format;
static unsigned flushes;
PrintConsole *consoleGetDefault(void){return &console;}
int gfxGetScreenFormat(int screen){assert(screen==GFX_BOTTOM);return screen_format;}
unsigned char *gfxGetFramebuffer(int screen,int side,uint16_t *width,uint16_t *height)
{assert(screen==GFX_BOTTOM&&side==GFX_LEFT&&!width&&!height);return guarded+16;}
void gfxFlushBuffers(void){++flushes;}
/* GSP model: one image scans out; a presented descriptor is queued and
 * becomes the scanned image at the next vblank. */
static unsigned char vram[2][MAX_BYTES];
static int vram_ok,vram_next,pending,presents;
static const unsigned char *scanned,*queued;
static u32 last_stride,last_mode;
u32 osConvertVirtToPhys(const void *a)
{const unsigned char *p=a;return p>=vram[0]&&p<vram[2]?0x18000000u:0x20000000u;}
void *vramAlloc(size_t bytes){assert(bytes==MAX_BYTES);return vram_ok&&vram_next<2?vram[vram_next++]:NULL;}
void vramFree(void *a){(void)a;}
int GSPGPU_FlushDataCache(const void *a,u32 bytes){(void)a;(void)bytes;++flushes;return 0;}
int gspIsPresentPending(unsigned screen){assert(screen==GFX_BOTTOM);return pending;}
int gspPresentBuffer(unsigned screen,unsigned swap,const void *a,const void *b,u32 stride,u32 mode)
{assert(screen==GFX_BOTTOM&&swap<2&&a==b);queued=a;pending=1;++presents;last_stride=stride;last_mode=mode;return 1;}
static void vblank(void){if(pending){scanned=queued;pending=0;}}
static void unchanged(size_t begin,size_t end)
{for(size_t i=begin;i<end;++i)assert(guarded[i]==0xa5);}
static void exercise(int format)
{
    screen_format=format;size_t bytes=320u*240u*(format==GSP_RGB565_OES?2u:3u);
    memset(guarded,0xa5,sizeof guarded);unsigned count=flushes;
    C3BottomUi *ui=c3_bottom_screen_begin();assert(ui->pixels!=guarded+16);
    assert(ui->rotated_bgr==(format==GSP_RGB565_OES?C3_UI_ROTATED_RGB565:C3_UI_ROTATED_BGR8));
    unchanged(0,sizeof guarded);assert(flushes==count);
    c3_ui_rect(ui,0,0,320,240,0x123456);c3_ui_rect(ui,319,239,1,1,0xff0000);
    unchanged(0,sizeof guarded);assert(flushes==count);memcpy(expected,ui->pixels,bytes);
    c3_bottom_screen_present();assert(flushes==count+1);assert(!memcmp(guarded+16,expected,bytes));
    unchanged(0,16);unchanged(16+bytes,sizeof guarded);
    c3_ui_rect(ui,0,0,320,240,0xabcdef);c3_bottom_screen_present();
    assert(flushes==count+1);assert(!memcmp(guarded+16,expected,bytes));
    c3_bottom_screen_begin();c3_bottom_screen_close();c3_bottom_screen_present();assert(flushes==count+1);
    assert(!memcmp(guarded+16,expected,bytes));unchanged(0,16);unchanged(16+bytes,sizeof guarded);
    c3_bottom_screen_title(1,0);assert(flushes==count+2);unchanged(0,16);unchanged(16+bytes,sizeof guarded);
    c3_bottom_screen_notice("NOTICE","Complete image","B: return");assert(flushes==count+3);
    unchanged(0,16);unchanged(16+bytes,sizeof guarded);
}
/* #64: two messages published inside one scanout tore into one frame.
 * Every publication must leave the scanned image untouched, and after the
 * next vblank the newest image must be the one on screen. */
static void triple_buffered(int format)
{
    screen_format=format;size_t bytes=320u*240u*(format==GSP_RGB565_OES?2u:3u);
    static unsigned char before[MAX_BYTES],want[MAX_BYTES];
    unsigned seed=12345u;
    for(int step=0;step<400;++step){
        C3BottomUi *ui=c3_bottom_screen_begin();
        c3_ui_rect(ui,0,0,320,240,(uint32_t)step*0x010203u);memcpy(want,ui->pixels,bytes);
        if(scanned)memcpy(before,scanned,bytes);
        const unsigned char *on_screen=scanned;
        c3_bottom_screen_present();
        assert(scanned==on_screen);
        if(scanned)assert(!memcmp(before,scanned,bytes));
        assert(queued&&queued!=scanned&&!memcmp(queued,want,bytes));
        assert(c3_bottom_screen_pixels()==queued);
        assert(last_stride==240u*(format==GSP_RGB565_OES?2u:3u));
        assert(last_mode==(u32)format+(osConvertVirtToPhys(queued)>=0x18000000u&&osConvertVirtToPhys(queued)<0x20000000u?0x300u:0x100u));
        seed=seed*1103515245u+12345u;
        if((seed>>16)%3u)vblank(); /* sometimes two publications share a scanout */
        if(!pending)assert(!memcmp(scanned,want,bytes));
    }
    vblank();
    /* Console text returns to libctru's buffer. */
    c3_bottom_screen_console();vblank();assert(scanned==guarded+16);
    c3_bottom_screen_console();assert(!pending||queued==guarded+16);
}
int main(void)
{
    c3_bottom_screen_present();assert(!flushes);
    exercise(GSP_RGB565_OES);exercise(GSP_BGR8_OES);
    /* A console-format transition cannot publish stale bytes into its new layout. */
    memset(guarded,0xa5,sizeof guarded);screen_format=GSP_BGR8_OES;c3_bottom_screen_begin();
    unsigned count=flushes;screen_format=GSP_RGB565_OES;c3_bottom_screen_present();
    unchanged(0,sizeof guarded);assert(flushes==count);
    /* With VRAM: triple-buffered publication without tearing. */
    c3_bottom_screen_close();vram_ok=1;scanned=guarded+16;
    triple_buffered(GSP_RGB565_OES);triple_buffered(GSP_BGR8_OES);
    assert(vram_next==2);
    puts("Bottom screen: triple-buffered publication never writes the scanned image.");
    puts("Bottom screen: deferred publication, RGB565/BGR8 copy bounds and wrapper completion passed.");return 0;
}
