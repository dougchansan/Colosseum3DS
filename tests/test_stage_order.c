#include "colosseum3ds/stage_order.h"

#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

/* Draw order of a pack per pass: returns the index of (model, translucent)
 * in the submitted sequence, walking groups exactly as the renderer does. */
static unsigned slot(size_t count, size_t leading, size_t model, unsigned translucent)
{
    unsigned at = 0;
    for (size_t group = 0, end; group < count; group = end) {
        end = c3_stage_draw_group_end(group, count, leading);
        for (unsigned pass = 0; pass < 2; ++pass)
            for (size_t m = group; m < end; ++m) {
                if (m == model && pass == translucent) return at;
                ++at;
            }
    }
    return ~0u;
}

int main(void)
{
    /* Default: one group, all opaque before all translucent. */
    CHECK(c3_stage_draw_group_end(0, 5, 0) == 5);
    CHECK(slot(5, 0, 0, 1) > slot(5, 0, 4, 0));
    /* Shop: map0, map1 (one original map), Wes, people. The map's
     * translucent light shaft precedes Wes's opaque pass, so Wes covers it. */
    CHECK(c3_stage_draw_group_end(0, 9, 2) == 2);
    CHECK(c3_stage_draw_group_end(2, 9, 2) == 3);
    CHECK(c3_stage_draw_group_end(8, 9, 2) == 9);
    CHECK(c3_stage_draw_group_end(9, 9, 2) == 9);
    CHECK(slot(9, 2, 0, 1) < slot(9, 2, 2, 0));
    CHECK(slot(9, 2, 1, 0) < slot(9, 2, 0, 1)); /* the map's packs stay opaque-first */
    CHECK(slot(9, 2, 2, 1) < slot(9, 2, 3, 0)); /* each person: opaque, translucent */
    /* A leading group larger than the scene clamps. */
    CHECK(c3_stage_draw_group_end(0, 3, 7) == 3);
    /* #69 battle: two arena packs, then four actors. The stage group ends
     * at the split and the depth reset comes once, before the actors. */
    CHECK(c3_stage_draw_group_end_split(0, 6, 0, 2) == 2);
    CHECK(c3_stage_draw_group_end_split(2, 6, 0, 2) == 6);
    CHECK(c3_stage_draw_group_end_split(0, 6, 0, 0) == 6);   /* no split: today's order */
    CHECK(c3_stage_draw_group_end_split(0, 9, 2, 2) == 2 && c3_stage_draw_group_end_split(2, 9, 2, 2) == 3);
    CHECK(c3_stage_draw_group_end_split(0, 2, 0, 2) == 2);   /* stage only */
    CHECK(!c3_stage_depth_reset_due(0, 2, 0) && c3_stage_depth_reset_due(2, 2, 0));
    CHECK(!c3_stage_depth_reset_due(3, 2, 1) && !c3_stage_depth_reset_due(5, 0, 0));
    {   /* Walk the groups as the renderer does: exactly one reset, after
         * every stage model and before every actor. */
        size_t resets = 0, reset_at = 99; int done = 0;
        for (size_t g = 0, e; g < 6; g = e) {
            e = c3_stage_draw_group_end_split(g, 6, 0, 2);
            if (c3_stage_depth_reset_due(g, 2, done)) { ++resets; reset_at = g; done = 1; }
            CHECK(e <= 2 || g >= 2);
        }
        CHECK(resets == 1 && reset_at == 2);
        /* Stage only: the reset is still due after the models, before effects. */
        done = 0;
        for (size_t g = 0, e; g < 2; g = e) {
            e = c3_stage_draw_group_end_split(g, 2, 0, 2);
            if (c3_stage_depth_reset_due(g, 2, done)) done = 1;
        }
        CHECK(!done && c3_stage_depth_reset_due(2, 2, done));
    }
    printf("stage order: %u checks passed\n", checks);
    return 0;
}
