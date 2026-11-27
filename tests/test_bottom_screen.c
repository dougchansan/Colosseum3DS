/* Compile the production publisher against a libctru/GSP model. The model
 * follows libctru's disassembly: gfxGetFramebuffer returns buffer
 * cur ^ double, gfxScreenSwapBuffers does cur ^= double and queues buffer
 * cur, and GSP takes a queued buffer (clearing the pending flag) at vblank. */
#include "bottom_screen.h"
#include <3ds.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define MAX_BYTES (320u*240u*3u)
static unsigned char fb[2][MAX_BYTES+32u];
static unsigned char expected[MAX_BYTES];
static unsigned char scanned[MAX_BYTES+32u];
static PrintConsole console;
static int screen_format,cur,dbl,shown,queued,pending;
static unsigned flushes,swaps;
PrintConsole *consoleGetDefault(void){return &console;}
int gfxGetScreenFormat(int screen){assert(screen==GFX_BOTTOM);return screen_format;}
unsigned char *gfxGetFramebuffer(int screen,int side,uint16_t *width,uint16_t *height)
{assert(screen==GFX_BOTTOM&&side==GFX_LEFT&&!width&&!height);return fb[cur^dbl]+16;}
void gfxFlushBuffers(void){++flushes;}
void gfxSetDoubleBuffering(int screen,bool enable){assert(screen==GFX_BOTTOM);dbl=enable;}
void gfxScreenSwapBuffers(int screen,bool stereo)
{assert(screen==GFX_BOTTOM&&!stereo);cur^=dbl;queued=cur;pending=1;++swaps;}
bool gspIsPresentPending(unsigned screen){assert(screen==GFX_BOTTOM);return pending;}
static void vblank(void){if(pending){shown=queued;pending=0;}}
/* The buffer scanning out must not change while software touches the screen. */
static void snap(void){memcpy(scanned,fb[shown],sizeof scanned);}
static void untouched(void){assert(!memcmp(scanned,fb[shown],sizeof scanned));}
static void guards(size_t bytes)
{for(int b=0;b<2;++b)for(size_t i=0;i<16;++i)assert(fb[b][i]==0xa5&&fb[b][16+bytes+i]==0xa5);}
static void draw(unsigned colour,size_t bytes)
{C3BottomUi *ui=c3_bottom_screen_begin();c3_ui_rect(ui,0,0,320,240,colour);memcpy(expected,ui->pixels,bytes);}
static void exercise(int format)
{
    screen_format=format;size_t bytes=320u*240u*(format==GSP_RGB565_OES?2u:3u);
    memset(fb,0xa5,sizeof fb);vblank();
    /* Drawing touches no framebuffer and publishes nothing. */
    unsigned count=swaps;snap();draw(0x123456,bytes);untouched();assert(swaps==count);
    C3BottomUi *ui=c3_bottom_screen_begin();
    assert(ui->rotated_bgr==(format==GSP_RGB565_OES?C3_UI_ROTATED_RGB565:C3_UI_ROTATED_BGR8));
    c3_ui_rect(ui,0,0,320,240,0x123456);memcpy(expected,ui->pixels,bytes);
    /* First image: goes to the buffer that is not on screen. */
    snap();c3_bottom_screen_present();untouched();assert(swaps==count+1&&dbl);
    assert(!memcmp(fb[queued]+16,expected,bytes)&&c3_bottom_screen_pixels()==fb[queued]+16);guards(bytes);
    /* A second image before the vblank waits: the back buffer is on screen. */
    draw(0xabcdef,bytes);snap();c3_bottom_screen_present();untouched();assert(swaps==count+1);
    c3_bottom_screen_flush();untouched();assert(swaps==count+1);
    vblank();snap();c3_bottom_screen_flush();untouched();assert(swaps==count+2);
    assert(!memcmp(fb[queued]+16,expected,bytes)&&queued!=shown);
    c3_bottom_screen_flush();assert(swaps==count+2); /* published once */
    /* Redrawing cancels the held image, so a half-drawn frame never shows. */
    draw(0x00ff00,bytes);c3_bottom_screen_present();assert(swaps==count+2);
    c3_bottom_screen_begin();vblank();c3_bottom_screen_flush();assert(swaps==count+2);
    /* Many publications with vblanks at arbitrary points: the scanned
     * buffer never changes and every published image is complete. */
    unsigned seed=7;
    for(int i=0;i<400;++i){
        seed=seed*1103515245u+12345u;
        if(seed>>30&1)vblank();
        if(seed>>29&1){draw(seed&0xffffffu,bytes);snap();c3_bottom_screen_present();untouched();}
        else{snap();c3_bottom_screen_flush();untouched();}
        if(!pending)assert(!memcmp(fb[shown]+16,c3_bottom_screen_pixels(),bytes));
        guards(bytes);
    }
    vblank();c3_bottom_screen_flush();
    /* Wrappers publish complete images. */
    vblank();count=swaps;snap();c3_bottom_screen_title(1,0);untouched();assert(swaps==count+1);
    vblank();snap();c3_bottom_screen_notice("NOTICE","Complete image","B: return");untouched();
    assert(swaps==count+2);guards(bytes);
    /* Close drops a drawn image. */
    vblank();count=swaps;c3_bottom_screen_begin();c3_bottom_screen_close();c3_bottom_screen_present();
    c3_bottom_screen_flush();assert(swaps==count);
}
int main(void)
{
    /* consoleInit leaves the bottom single-buffered on buffer 0. */
    memset(fb,0xa5,sizeof fb);screen_format=GSP_RGB565_OES;c3_bottom_screen_init();
    c3_bottom_screen_present();c3_bottom_screen_flush();assert(!swaps&&!flushes);
    assert(c3_bottom_screen_pixels()==fb[0]+16);
    exercise(GSP_RGB565_OES);exercise(GSP_BGR8_OES);
    /* The text console gets its own buffer back, single-buffered, so printf
     * output and gfxSwapBuffers show it. */
    vblank();draw(0x445566,320u*240u*3u);c3_bottom_screen_present();
    if(cur!=0){vblank();draw(0x778899,320u*240u*3u);c3_bottom_screen_present();}
    assert(cur==0&&dbl);
    vblank();c3_bottom_screen_console();assert(!dbl&&cur==0&&gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL)==fb[0]+16);
    assert(c3_bottom_screen_pixels()==fb[0]+16);vblank();assert(shown==0);
    c3_bottom_screen_console();assert(!dbl&&cur==0); /* idempotent */
    /* The next UI image flips again, into the non-console buffer. */
    draw(0x101010,320u*240u*3u);snap();c3_bottom_screen_present();untouched();assert(dbl&&queued==1);
    vblank();c3_bottom_screen_console();assert(!dbl&&cur==0&&pending);vblank();assert(shown==0);
    /* A console-format transition cannot publish stale bytes into its new layout. */
    screen_format=GSP_BGR8_OES;c3_bottom_screen_begin();
    unsigned count=swaps;screen_format=GSP_RGB565_OES;c3_bottom_screen_present();assert(swaps==count);
    vblank();c3_bottom_screen_flush();assert(swaps==count);
    puts("Bottom screen: double-buffered publication never writes the scanned buffer; console handoff passed.");return 0;
}
