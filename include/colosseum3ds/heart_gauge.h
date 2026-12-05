#ifndef C3_HEART_GAUGE_H
#define C3_HEART_GAUGE_H

#include <stdint.h>

/* pokemonAddDpFormPokemonDpFilterId (pokemon_range_8011F5FC.c, 0x8011F910),
 * the one place the original changes a heart gauge by an event:
 *   delta = (f32)(s8)PokemonDpFilterData[filter]     (common REL 0x1219FC)
 *   [cologne, filter 4: delta *= the item's buff]
 *   rate  = PokemonSeikakuRateData[(u8)nature[filter]] (common REL 0x13E430,
 *           8 rows {kake, waru}); nature is PokemonSeikakuData bytes 0..4
 *           (reliveFightout, reliveWalk, reliveCall, reliveSodateya,
 *           reliveNadenade) of the record's nature (personality % 25)
 *   no rate row, or waru == 0: nothing changes
 *   delta = delta * kake / waru
 *   dp    = (s32)(100.0f * max(0.0f, (f32)raw / 100.0f + delta))
 * all in single precision (fmuls/fdivs/fadds, then fctiwz), the raw value
 * being the record's +0xDC (status 0xC5, the gauge x100). It does nothing
 * for a Pokemon that is not Shadow (status 0xC2). The tables come from the
 * user's own data (the P*DA pack: entry 17 natures, 18/0 rates, 18/1
 * filters; the story-battle pack: natures and filters). Filter 5 (the
 * original's "dp * -1.0" path) reads an unset rate id there and is not
 * used by the port. */

enum {
    C3_HEART_FIGHTOUT = 0, /* sent out in battle (fn_8022E6F0) */
    C3_HEART_WALK = 1,     /* every 0x100 steps in the party (fn_801ED3B8) */
    C3_HEART_CALL = 2,     /* a Call that snaps it out of Hyper Mode */
    C3_HEART_DAYCARE = 3,  /* every 0x100 steps in the Day Care */
    C3_HEART_COLOGNE = 4   /* a cologne, times the item's buff */
};

#define C3_HEART_RATE_ROWS 8u

/* The {kake, waru} row a nature uses for a filter; 0 when the original
 * would return without a change (no row, or waru 0). */
static inline int c3_heart_rate(const uint8_t *nature_row, const uint8_t *rates, unsigned rate_rows,
                                unsigned filter, unsigned *kake, unsigned *waru)
{
    if (!nature_row || !rates || filter > C3_HEART_COLOGNE) return 0;
    unsigned id = nature_row[filter]; /* (u8)(s8) of the getter: the byte itself */
    if (id >= rate_rows || !rates[id * 2u + 1u]) return 0;
    *kake = rates[id * 2u];
    *waru = rates[id * 2u + 1u];
    return 1;
}

/* The new raw gauge (x100) after delta gauge units at kake/waru. */
static inline int32_t c3_heart_dp_apply(int32_t raw, float delta, unsigned kake, unsigned waru)
{
    delta *= (float)kake;
    delta /= (float)waru;
    float next = (float)raw / 100.0f + delta;
    if (next < 0.0f) next = 0.0f;
    return (int32_t)(100.0f * next);
}

#endif
