/* The model packs' memory region (src/block_region.c) and the title loader's
 * use of a supplied allocator. */
#include "colosseum3ds/block_region.h"
#include "colosseum3ds/title.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static C3BlockRegion region;
static unsigned allocs, releases;
static int refuse;

static void *counted_alloc(size_t bytes)
{
    if (refuse) return NULL;
    ++allocs;
    return c3_block_region_alloc(&region, bytes);
}
static void counted_release(void *block)
{
    if (!block) return;
    ++releases;
    assert(c3_block_region_release(&region, block));
}

static void check(const C3BlockRegion *r)
{
    size_t at = 0, used = 0;
    for (uint32_t i = 0; i < r->count; ++i) {
        assert(r->blocks[i].at >= at && r->blocks[i].bytes && r->blocks[i].at % 16u == 0);
        at = r->blocks[i].at + r->blocks[i].bytes; used += r->blocks[i].bytes;
    }
    assert(at <= r->bytes && used == r->used);
}

int main(void)
{
    enum { BYTES = 1 << 20, LIVE = 300 };
    uint8_t *memory = malloc(BYTES + 1u);
    assert(memory);
    c3_block_region_init(&region, memory + 1, BYTES);
    assert((uintptr_t)region.base % 16u == 0 && region.bytes <= BYTES && region.bytes % 16u == 0);
    assert(region.base + region.bytes <= memory + 1 + BYTES);
    assert(c3_block_region_largest(&region) == region.bytes);

    {   /* Best fit, and the released blocks join again. */
        void *a = c3_block_region_alloc(&region, 4096), *b = c3_block_region_alloc(&region, 100);
        void *c = c3_block_region_alloc(&region, 1024), *d = c3_block_region_alloc(&region, 1);
        assert(a && b && c && d && region.count == 4);
        assert(c3_block_region_release(&region, a) && c3_block_region_release(&region, c));
        assert(c3_block_region_alloc(&region, 1000) == c); /* not a's larger gap */
        assert(c3_block_region_alloc(&region, 4096) == a);
        assert(!c3_block_region_release(&region, (uint8_t *)a + 16) && !c3_block_region_release(&region, NULL));
        check(&region);
        assert(c3_block_region_release(&region, b) && c3_block_region_release(&region, a) &&
               c3_block_region_release(&region, d) && c3_block_region_release(&region, c));
        assert(!region.count && !region.used && c3_block_region_largest(&region) == region.bytes);
        assert(!c3_block_region_release(&region, a));
    }
    {   /* Limits: nothing, too much, exactly all, and a size near SIZE_MAX. */
        assert(!c3_block_region_alloc(&region, 0) && !c3_block_region_alloc(&region, region.bytes + 1u) &&
               !c3_block_region_alloc(&region, (size_t)-1));
        void *all = c3_block_region_alloc(&region, region.bytes);
        assert(all && !c3_block_region_alloc(&region, 1) && !c3_block_region_largest(&region));
        assert(c3_block_region_release(&region, all));
        void *many[C3_BLOCK_REGION_BLOCKS];
        for (unsigned i = 0; i < C3_BLOCK_REGION_BLOCKS; ++i) assert((many[i] = c3_block_region_alloc(&region, 16)) != NULL);
        assert(!c3_block_region_alloc(&region, 16) && !c3_block_region_largest(&region));
        for (unsigned i = 0; i < C3_BLOCK_REGION_BLOCKS; ++i) assert(c3_block_region_release(&region, many[i]));
        C3BlockRegion none;
        c3_block_region_init(&none, NULL, 0);
        assert(!c3_block_region_alloc(&none, 16) && !c3_block_region_release(&none, memory) && !c3_block_region_largest(&none));
    }
    {   /* Random use: blocks never overlap, and it always ends in one piece. */
        static struct { uint8_t *at; size_t bytes; uint8_t mark; } live[LIVE];
        unsigned seed = 111;
        for (unsigned step = 0; step < 20000; ++step) {
            seed = seed * 1103515245u + 12345u;
            unsigned i = (seed >> 16) % LIVE;
            if (live[i].at) {
                for (size_t k = 0; k < live[i].bytes; ++k) assert(live[i].at[k] == live[i].mark);
                assert(c3_block_region_release(&region, live[i].at));
                live[i].at = NULL;
            } else {
                seed = seed * 1103515245u + 12345u;
                live[i].bytes = 1u + (seed >> 16) % 12000u; live[i].mark = (uint8_t)step;
                size_t largest = c3_block_region_largest(&region);
                live[i].at = c3_block_region_alloc(&region, live[i].bytes);
                assert((live[i].at != NULL) == (largest >= live[i].bytes));
                if (live[i].at) memset(live[i].at, live[i].mark, live[i].bytes);
            }
            check(&region);
        }
        for (unsigned i = 0; i < LIVE; ++i) if (live[i].at) assert(c3_block_region_release(&region, live[i].at));
        assert(c3_block_region_largest(&region) == region.bytes);
    }
    {   /* The title loader takes file bytes from the supplied allocator and
         * gives every block back, also when the pack is invalid. */
        static C3Title title;
        char error[128];
        uint8_t bad[4096] = {0};
        c3_title_set_memory(counted_alloc, counted_release);
        assert(!c3_title_load_memory(&title, bad, sizeof bad, error, sizeof error) && allocs == 1 && releases == 1);
        assert(!c3_title_parse(&title, bad, sizeof bad, error, sizeof error) && allocs == 2 && releases == 2);
        refuse = 1;
        assert(!c3_title_load_memory(&title, bad, sizeof bad, error, sizeof error) && strstr(error, "Not enough memory"));
        assert(allocs == 2 && releases == 2 && !region.count);
        refuse = 0;
        c3_title_set_memory(NULL, NULL); /* back to malloc */
        assert(!c3_title_load_memory(&title, bad, sizeof bad, error, sizeof error) && allocs == 2);
    }
    free(memory);
    puts("block region checks passed");
    return 0;
}
