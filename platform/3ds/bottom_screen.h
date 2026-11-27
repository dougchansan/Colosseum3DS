#ifndef C3_BOTTOM_SCREEN_H
#define C3_BOTTOM_SCREEN_H
#include "colosseum3ds/bottom_ui.h"
/* CPU-drawn bottom screen. Never starts a C3D frame or allocates memory.
 * Completed images are published double-buffered through libctru
 * (gfxScreenSwapBuffers on GFX_BOTTOM only), never into the buffer that is
 * scanning out, and nothing waits for vblank. Console diagnostics can still
 * take over on failure: call c3_bottom_screen_console before printing.
 * Code that swaps screens must swap GFX_TOP only (not gfxSwapBuffers) while
 * UI images are published. */
void c3_bottom_screen_init(void);
void c3_bottom_screen_close(void);
int c3_bottom_screen_has_original_assets(void);
/* The loaded original pack (borrowed until close), or NULL. */
const C3UiAssets *c3_bottom_screen_assets(void);
/* Begin draws into an ordinary CPU buffer. Present publishes one complete
 * image in the current console format without swapping graphics buffers. */
C3BottomUi *c3_bottom_screen_begin(void);
void c3_bottom_screen_present(void);
/* Publish an image that present had to hold back (once per frame). */
void c3_bottom_screen_flush(void);
/* Show the text console's buffer again after UI frames were published. */
void c3_bottom_screen_console(void);
/* The newest published bottom image, in the screen's rotated format. */
const unsigned char *c3_bottom_screen_pixels(void);
void c3_bottom_screen_title(int waiting,int accepted);
void c3_bottom_screen_notice(const char *title,const char *text,const char *footer);
#endif
