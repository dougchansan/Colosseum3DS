#include "colosseum3ds/block_region.h"
#include <string.h>

#define STEP 16u

void c3_block_region_init(C3BlockRegion *region, void *base, size_t bytes)
{
    size_t skip = base ? (STEP - (uintptr_t)base % STEP) % STEP : 0;
    memset(region, 0, sizeof *region);
    if (!base || bytes < skip + STEP) return;
    region->base = (uint8_t *)base + skip;
    region->bytes = (bytes - skip) / STEP * STEP;
}

/* The free bytes before block i (i == count: up to the region's end). */
static size_t gap_before(const C3BlockRegion *region, uint32_t i, size_t *at)
{
    size_t from = i ? region->blocks[i - 1u].at + region->blocks[i - 1u].bytes : 0;
    size_t to = i < region->count ? region->blocks[i].at : region->bytes;
    *at = from;
    return to - from;
}

void *c3_block_region_alloc(C3BlockRegion *region, size_t bytes)
{
    size_t best_bytes = 0, best_at = 0;
    uint32_t best = 0;
    int found = 0;
    if (!bytes || bytes > region->bytes || region->count == C3_BLOCK_REGION_BLOCKS) return NULL;
    bytes = (bytes + STEP - 1u) / STEP * STEP;
    for (uint32_t i = 0; i <= region->count; ++i) {
        size_t at, gap = gap_before(region, i, &at);
        if (gap >= bytes && (!found || gap < best_bytes)) { found = 1; best = i; best_bytes = gap; best_at = at; }
    }
    if (!found) return NULL;
    memmove(region->blocks + best + 1u, region->blocks + best, (region->count - best) * sizeof region->blocks[0]);
    region->blocks[best].at = best_at;
    region->blocks[best].bytes = bytes;
    ++region->count;
    region->used += bytes;
    return region->base + best_at;
}

int c3_block_region_release(C3BlockRegion *region, void *block)
{
    for (uint32_t i = 0; block && i < region->count; ++i) {
        if (region->base + region->blocks[i].at != (uint8_t *)block) continue;
        region->used -= region->blocks[i].bytes;
        --region->count;
        memmove(region->blocks + i, region->blocks + i + 1u, (region->count - i) * sizeof region->blocks[0]);
        return 1;
    }
    return 0;
}

size_t c3_block_region_largest(const C3BlockRegion *region)
{
    size_t largest = 0;
    if (region->count == C3_BLOCK_REGION_BLOCKS) return 0;
    for (uint32_t i = 0; i <= region->count; ++i) {
        size_t at, gap = gap_before(region, i, &at);
        if (gap > largest) largest = gap;
    }
    return largest;
}
