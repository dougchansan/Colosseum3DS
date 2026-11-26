#ifndef COLOSSEUM3DS_STAGE_ORDER_H
#define COLOSSEUM3DS_STAGE_ORDER_H

#include <stddef.h>

/* Draw groups of the scene renderer. The original submits each GSmodel in
 * list order with its opaque, texture-edge and translucent passes before the
 * next model (gs_model_main.c fn_800E3604: fn_801A13CC masks 1, 4, 2; HSD's
 * z-sort listing is never enabled in retail, so translucent DObjs draw at
 * once). A translucent map layer that does not write depth is therefore
 * covered by a character drawn after the map, instead of washing over it.
 *
 * leading > 0 selects that order: models [0, leading) are one group (one
 * original map split into several packs at the batch bound), every later model
 * is its own group, and each group draws its opaque then its translucent
 * batches. leading == 0 keeps one group of every model: all opaque, then all
 * translucent. Returns the end of the group that starts at start. */
static inline size_t c3_stage_draw_group_end(size_t start, size_t count, size_t leading)
{
    if (start >= count) return count;
    if (!leading) return count;
    if (start < leading) return leading < count ? leading : count;
    return start + 1;
}

/* Battle depth split (#69). GSgfx_BeginFrame (fn_800D3FA4) draws the stage
 * models first, then a full-screen quad with Z-compare ALWAYS, Z-update on
 * and colour update off that resets depth to far, then Pokemon, effect
 * models and the WZX particles. So nothing drawn after the stage is hidden
 * by the floor. split > 0 marks models [0, split) as the stage: a draw
 * group never crosses split, and the depth reset precedes the first group
 * at or after split (or, with no such group, the effects after the models). */
static inline size_t c3_stage_draw_group_end_split(size_t start, size_t count, size_t leading, size_t split)
{
    size_t end = c3_stage_draw_group_end(start, count, leading);
    return split && start < split && end > split ? split : end;
}
static inline int c3_stage_depth_reset_due(size_t start, size_t split, int done)
{
    return split && !done && start >= split;
}

#endif
