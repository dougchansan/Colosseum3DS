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
/* Publication is triple-buffered (#64). Slot 0 is libctru's single bottom
 * buffer, which the text console also draws into; slots 1 and 2 are VRAM.
 * A frame is copied into a slot that is neither scanning out nor queued for
 * the next vblank, then queued with gspPresentBuffer, so a copy never lands
 * in the image being scanned and nothing waits for vblank. */
#define SLOT_BYTES (320u*240u*3u)
static unsigned char *slots[3];
static int slot_shown,slot_queued,slot_select,slots_tried;

void c3_bottom_screen_init(void)
{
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
    free(pack);pack=NULL;assets=(C3UiAssets){0};pending_bytes=0;
    if(!slots[1])slots_tried=0; /* retry VRAM on the next publication */
}

int c3_bottom_screen_has_original_assets(void){return pack!=NULL;}
const C3UiAssets *c3_bottom_screen_assets(void){return pack?&assets:NULL;}

C3BottomUi *c3_bottom_screen_begin(void)
{
    const ConsoleFont *font=&consoleGetDefault()->font;
    int format=gfxGetScreenFormat(GFX_BOTTOM)==GSP_RGB565_OES?C3_UI_ROTATED_RGB565:C3_UI_ROTATED_BGR8;
    pending_format=format;pending_bytes=320u*240u*(format==C3_UI_ROTATED_RGB565?2u:3u);
    c3_ui_begin(&screen,frame,format,&assets,
        font->gfx&&font->asciiOffset==0&&font->numChars>=128?font->gfx:NULL);
    return &screen;
}

static void present_slot(int slot,int format)
{
    /* The same framebuffer descriptor libctru builds for the bottom screen:
     * pixel format, 240-pixel column stride, and the memory-type bits for
     * the buffer's location (0x300 VRAM, 0x100 FCRAM). */
    u32 phys=osConvertVirtToPhys(slots[slot]);
    u32 mode=(u32)format|(phys>=0x18000000u&&phys<0x18600000u?0x300u:0x100u);
    u32 stride=240u*(format==GSP_RGB565_OES?2u:3u);
    slot_select^=1;
    gspPresentBuffer(GFX_BOTTOM,(unsigned)slot_select,slots[slot],slots[slot],stride,mode);
    slot_queued=slot;
}

void c3_bottom_screen_present(void)
{
    if(!pending_bytes)return;
    int screen_format=gfxGetScreenFormat(GFX_BOTTOM);
    int format=screen_format==GSP_RGB565_OES?C3_UI_ROTATED_RGB565:C3_UI_ROTATED_BGR8;
    unsigned char *console=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL);
    if(!console||format!=pending_format){pending_bytes=0;return;}
    if(!slots_tried){
        slots_tried=1;slots[1]=vramAlloc(SLOT_BYTES);slots[2]=vramAlloc(SLOT_BYTES);
        if(!slots[1]||!slots[2]){vramFree(slots[1]);vramFree(slots[2]);slots[1]=slots[2]=NULL;}
    }
    slots[0]=console;
    if(!slots[1]){
        /* No VRAM: the old single-buffer copy (may tear, never fails). */
        memcpy(console,frame,pending_bytes);gfxFlushBuffers();pending_bytes=0;return;
    }
    /* Once GSP has taken the queued descriptor, that slot is on screen. */
    if(!gspIsPresentPending(GFX_BOTTOM))slot_shown=slot_queued;
    int target=0;
    while(target==slot_shown||target==slot_queued)++target;
    memcpy(slots[target],frame,pending_bytes);
    GSPGPU_FlushDataCache(slots[target],(u32)pending_bytes);
    present_slot(target,screen_format);
    pending_bytes=0;
}

void c3_bottom_screen_console(void)
{
    /* Text console output lands in slot 0; put it back on screen. */
    if(!slots[1]||(slot_shown==0&&slot_queued==0))return;
    if(!gspIsPresentPending(GFX_BOTTOM))slot_shown=slot_queued;
    slots[0]=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL);
    if(slots[0])present_slot(0,gfxGetScreenFormat(GFX_BOTTOM));
}

const unsigned char *c3_bottom_screen_pixels(void)
{
    /* The newest published image (queued or already on screen). */
    return slots[1]?slots[slot_queued]:gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL);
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
