#ifndef C3_TITLE_MEMORY_H
#define C3_TITLE_MEMORY_H
#include <stddef.h>
#include <stdio.h>

/* Model packs' file bytes (up to 12 MB in one block) get their own part of
 * the heap. In the shared heap, blocks that outlive a model release (the
 * story, sound tables, cached panels, some of 24 bytes) landed between the
 * models and cut the freed memory up: with 40 MB free the field could not
 * reload a 10.8 MB person after a battle, and the game stopped. */

/* Once at start, before anything loads. Too small a heap (Old 3DS): no
 * region, every pack stays in the shared heap as before. */
void c3_title_memory_init(void);
/* Whether the region has a whole gap for a pack of bytes. */
int c3_title_memory_fits(size_t bytes);
/* Region bytes not in use (the allocator counts the whole region as used). */
size_t c3_title_memory_free(void);
void c3_title_memory_trace(FILE *trace, const char *stage);
#endif
