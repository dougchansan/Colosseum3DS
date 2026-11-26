#ifndef C3_TEST_3DS_H
#define C3_TEST_3DS_H
#include <stddef.h>
#include <stdint.h>
enum { GFX_BOTTOM, GFX_LEFT, GSP_RGB565_OES, GSP_BGR8_OES };
typedef struct { const unsigned char *gfx; unsigned asciiOffset,numChars; } ConsoleFont;
typedef struct { ConsoleFont font; } PrintConsole;
PrintConsole *consoleGetDefault(void);
int gfxGetScreenFormat(int screen);
unsigned char *gfxGetFramebuffer(int screen,int side,uint16_t *width,uint16_t *height);
void gfxFlushBuffers(void);
typedef uint32_t u32;
u32 osConvertVirtToPhys(const void *address);
void *vramAlloc(size_t bytes);
void vramFree(void *address);
int GSPGPU_FlushDataCache(const void *address,u32 bytes);
int gspIsPresentPending(unsigned screen);
int gspPresentBuffer(unsigned screen,unsigned swap,const void *fb_a,const void *fb_b,u32 stride,u32 mode);
#endif
