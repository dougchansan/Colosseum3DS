#ifndef COLOSSEUM3DS_PACK_SHARE_H
#define COLOSSEUM3DS_PACK_SHARE_H

#include <stdint.h>

/* The New 3DS's second core decodes packs 8 to 12 times slower than the main
 * one (measured on the console). Assumed until both have finished a pack. */
#define C3_PACK_SECOND_CORE_SLOWER 10u

/* Whether the second core would finish a pack of bytes before the main core
 * gets through the rest. busy_us and raw: time spent and bytes decoded so
 * far, main core first. */
static inline int c3_pack_second_core_gains(uint64_t bytes, uint64_t rest, const uint64_t busy_us[2], const uint64_t raw[2])
{
    if (!raw[0] || !raw[1]) return bytes * C3_PACK_SECOND_CORE_SLOWER <= rest;
    return bytes * busy_us[1] / raw[1] <= rest * busy_us[0] / raw[0];
}

#endif
