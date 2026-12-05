/* Host check for prepared .c3t packs against the 3DS stage renderer's
 * validate_asset/valid_batch rules (extracted verbatim from
 * platform/3ds/title_renderer.c into build/title_validate.inc).
 *
 * usage: title_pack_check [-v] PACK.c3t...   (-v lists every batch)
 * Prints one line per pack: "ok" or the model's first failing batch with
 * every valid_batch condition that rejects it. Exits 1 if any pack fails to
 * load or would be refused by c3_stage_renderer_init. */
#include "colosseum3ds/title.h"
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static int fail(char *error, size_t capacity, const char *message)
{
    if (error && capacity) snprintf(error, capacity, "%s", message);
    return -1;
}
#include "title_validate.inc"

static void explain(const C3Title *t, const C3TitleBatch *b, uint32_t next)
{
    unsigned blend = b->flags & (C3_TITLE_ADDITIVE | C3_TITLE_SUBTRACT | C3_TITLE_ADDITIVE_ONE);
    bool second_always = b->alpha_compare1 == 7 || (b->alpha_compare1 == 3 && b->alpha_ref1 == 255);
    bool alpha_ok = b->alpha_op == 0 &&
        ((b->alpha_compare0 == 7 && second_always) ||
         (b->alpha_compare0 == 4 && (second_always || (b->alpha_compare1 == 4 && b->alpha_ref1 <= b->alpha_ref0))));
    bool lit = b->flags & C3_TITLE_LIT;
    printf("    flags=0x%x color_mode=%u alpha_mode=%u texture=%u texture2=%u/%u first=%u count=%u"
           " alpha_cmp=%u/%u ref=%u/%u op=%u depth=%u shininess=%g texture2_blend=%g\n",
           b->flags, b->color_mode, b->alpha_mode, b->texture, b->texture2, t->texture_count, b->first, b->count,
           b->alpha_compare0, b->alpha_compare1, b->alpha_ref0, b->alpha_ref1, b->alpha_op, b->depth_compare,
           (double)b->shininess, (double)b->texture2_blend);
    if (b->first != next) printf("    reason: partition (first %u, expected %u)\n", b->first, next);
    if (!b->count || b->count % 3) printf("    reason: count not a positive multiple of 3\n");
    if (b->first > t->vertex_count || b->count > t->vertex_count - b->first) printf("    reason: range outside vertex arena\n");
    if (b->texture >= t->texture_count) printf("    reason: texture index\n");
    if (b->color_mode != 0 && b->color_mode != 3 && b->color_mode != 4) printf("    reason: color_mode\n");
    if (b->alpha_mode != 0 && b->alpha_mode != 2 && b->alpha_mode != 3) printf("    reason: alpha_mode\n");
    if (b->depth_compare > 7) printf("    reason: depth_compare\n");
    if (blend & (blend - 1u)) printf("    reason: more than one blend mode\n");
    if (!alpha_ok) printf("    reason: alpha compare combination\n");
    if (b->alpha_ref0 > 255u || b->alpha_ref1 > 255u) printf("    reason: alpha ref range\n");
    if (b->flags & C3_TITLE_SPECULAR) {
        if (!lit) printf("    reason: specular without lit\n");
        if (b->flags & (C3_TITLE_TEV_LERP | C3_TITLE_DUAL_MODULATE)) printf("    reason: specular with TEV lerp/dual modulate\n");
        if (blend) printf("    reason: specular with blend mode\n");
        if (!isfinite(b->shininess) || b->shininess <= 0 || b->shininess > 512) printf("    reason: shininess\n");
    }
    if (b->flags & C3_TITLE_REFLECTION_BLEND) {
        if (b->texture2 >= t->texture_count) printf("    reason: reflection texture2 index\n");
        if (b->color_mode != 4 || b->alpha_mode != 0) printf("    reason: reflection needs color modulate/alpha pass\n");
        if (!lit) printf("    reason: reflection without lit\n");
        if (b->flags & (C3_TITLE_TEV_LERP | C3_TITLE_DUAL_MODULATE)) printf("    reason: reflection with TEV lerp/dual modulate\n");
        if (!isfinite(b->texture2_blend) || b->texture2_blend < 0 || b->texture2_blend > 1) printf("    reason: texture2_blend range\n");
    }
    if (b->flags & C3_TITLE_DUAL_MODULATE) {
        if (b->texture2 >= t->texture_count) printf("    reason: dual texture2 index\n");
        if (b->color_mode != 4 || b->alpha_mode != 0) printf("    reason: dual needs color modulate/alpha pass\n");
        if (!(b->flags & C3_TITLE_TEV_LERP)) printf("    reason: dual without TEV lerp\n");
        if (lit) printf("    reason: dual with lit\n");
    }
}

int main(int argc, char **argv)
{
    int bad = 0, verbose = 0;
    if (argc > 1 && !strcmp(argv[1], "-v")) { verbose = 1; ++argv; --argc; }
    if (argc < 2) { fprintf(stderr, "usage: %s PACK.c3t...\n", argv[0]); return 2; }
    for (int a = 1; a < argc; ++a) {
        C3Title t;
        char error[256] = "";
        memset(&t, 0, sizeof t);
        if (!c3_title_load(&t, argv[a], error, sizeof error)) {
            printf("%s: LOAD FAILED: %s\n", argv[a], error);
            bad = 1;
            continue;
        }
        if (validate_asset(&t, error, sizeof error) == 0) {
            printf("%s: ok vertices=%u batches=%u textures=%u\n", argv[a], t.vertex_count, t.batch_count, t.texture_count);
            for (uint32_t i = 0; verbose && i < t.batch_count; ++i) {
                printf("  batch %u:\n", i);
                explain(&t, &t.batches[i], t.batches[i].first);
            }
        } else {
            bad = 1;
            printf("%s: REJECTED: %s (vertices=%u batches=%u textures=%u)\n", argv[a], error,
                   t.vertex_count, t.batch_count, t.texture_count);
            uint32_t next = 0;
            for (uint32_t i = 0; i < t.batch_count; ++i) {
                const C3TitleBatch *b = &t.batches[i];
                if (!valid_batch(&t, b) || b->first != next) {
                    printf("  batch %u:\n", i);
                    explain(&t, b, next);
                }
                next += b->count;
            }
        }
        c3_title_close(&t);
    }
    return bad;
}
