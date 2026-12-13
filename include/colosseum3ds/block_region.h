#ifndef COLOSSEUM3DS_BLOCK_REGION_H
#define COLOSSEUM3DS_BLOCK_REGION_H

#include <stddef.h>
#include <stdint.h>

/* A fixed memory region that hands out blocks of one kind only, so nothing
 * that lives longer can end up between them: once its blocks are released it
 * is one piece again. Best fit, 16-byte steps, no locking. */
#define C3_BLOCK_REGION_BLOCKS 256u

typedef struct {
    uint8_t *base;
    size_t bytes, used;
    uint32_t count;
    struct { size_t at, bytes; } blocks[C3_BLOCK_REGION_BLOCKS]; /* in address order */
} C3BlockRegion;

/* Use bytes at base (the caller keeps owning them). */
void c3_block_region_init(C3BlockRegion *region, void *base, size_t bytes);
/* A block, or NULL when no gap (or no table entry) is left for it. */
void *c3_block_region_alloc(C3BlockRegion *region, size_t bytes);
/* 1: released; 0: not a block of this region (nothing was done). */
int c3_block_region_release(C3BlockRegion *region, void *block);
/* The largest block that could be handed out now. */
size_t c3_block_region_largest(const C3BlockRegion *region);

#endif
