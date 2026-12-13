#include "title_memory.h"
#include "pack_cache.h"
#include "colosseum3ds/block_region.h"
#include "colosseum3ds/title.h"

#include <3ds.h>
#include <stdlib.h>

/* The largest area's packs are 53.9 MB (floor 76). The rest of the heap holds
 * their vertex arrays (up to 16 MB), the compressed packs being read (8 MB)
 * and everything that is not a model. */
#define REGION_BYTES (54u * 1024u * 1024u)
#define SHARED_BYTES (34u * 1024u * 1024u)
#define REGION_MIN_BYTES (24u * 1024u * 1024u)

static C3BlockRegion region;
static LightLock lock; /* two threads decode packs at once (pack_loader) */
static unsigned overflow;

static void *title_alloc(size_t bytes)
{
    LightLock_Lock(&lock);
    void *block = c3_block_region_alloc(&region, bytes);
    if (!block && region.bytes) ++overflow;
    LightLock_Unlock(&lock);
    if (!block) block = malloc(bytes);
    if (!block) {
        /* The cached packs are the only memory that can be given back. */
        c3_pack_cache_clear();
        block = malloc(bytes);
    }
    return block;
}

static void title_release(void *block)
{
    LightLock_Lock(&lock);
    int ours = c3_block_region_release(&region, block);
    LightLock_Unlock(&lock);
    if (!ours) free(block);
}

void c3_title_memory_init(void)
{
    size_t heap = (size_t)envGetHeapSize(), bytes = heap > SHARED_BYTES ? heap - SHARED_BYTES : 0;
    if (bytes > REGION_BYTES) bytes = REGION_BYTES;
    LightLock_Init(&lock);
    c3_block_region_init(&region, bytes >= REGION_MIN_BYTES ? malloc(bytes) : NULL, bytes);
    c3_title_set_memory(title_alloc, title_release);
}

int c3_title_memory_fits(size_t bytes)
{
    LightLock_Lock(&lock);
    int fits = region.bytes && c3_block_region_largest(&region) >= bytes;
    LightLock_Unlock(&lock);
    return fits;
}

size_t c3_title_memory_free(void)
{
    LightLock_Lock(&lock);
    size_t bytes = region.bytes - region.used;
    LightLock_Unlock(&lock);
    return bytes;
}

void c3_title_memory_trace(FILE *trace, const char *stage)
{
    if (!trace) return;
    LightLock_Lock(&lock);
    unsigned long bytes = (unsigned long)region.bytes, used = (unsigned long)region.used,
                  largest = (unsigned long)c3_block_region_largest(&region), blocks = (unsigned long)region.count;
    unsigned outside = overflow;
    LightLock_Unlock(&lock);
    fprintf(trace, "title_memory stage=%s region_bytes=%lu used_bytes=%lu largest_free=%lu blocks=%lu overflow=%u\n",
            stage ? stage : "unspecified", bytes, used, largest, blocks, outside);
}
