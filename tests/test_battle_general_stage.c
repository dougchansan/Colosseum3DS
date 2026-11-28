/* The 3D general battle stage (platform/3ds/battle_general_stage.c) on the
 * host with a stub renderer, on the private battle3d assets given as the
 * argument (tools/prepare_battle_stages.py, prepare_battle_wzx.py); without
 * one it reports a skip.
 *
 * The opposing Shadow Pokemon's appearance (fn_8022E6F0 mode 0, defects #31
 * and #24): the partner's cut-in model (trainer sequence 0x32, trn050) takes
 * the hero trainer's grid place while battle special 0xA0 plays on it with
 * its PKX entry 7, the hero trainer is hidden meanwhile and comes back, and
 * only then the aura special 0x3A plays on the Pokemon. Without the cut-in
 * pack the aura plays alone. */
#define _GNU_SOURCE
#include "battle_general_stage.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #x, error); exit(1); } } while (0)
static char error[256];

/* Stub renderer: the stage's GPU side always succeeds. */
int c3_stage_renderer_init(const C3Title *const *m, size_t n, char *e, size_t c) { (void)m; (void)n; (void)e; (void)c; return C3_RENDER_OK; }
void c3_stage_renderer_request_gpu_skin(uint64_t m) { (void)m; }
int c3_stage_renderer_validate(const C3Title *t, char *e, size_t c) { (void)t; (void)e; (void)c; return 1; }
uint64_t c3_stage_renderer_gpu_skin_mask(size_t m) { (void)m; return 0; }
int c3_stage_renderer_confusion(const C3ConfusionType12 *s) { (void)s; return 1; }
int c3_stage_renderer_set_depth_split(size_t n) { (void)n; return 1; }
int c3_stage_renderer_set_model_matrix(size_t m, const float x[12]) { (void)m; (void)x; return 1; }
int c3_stage_renderer_set_instances(const C3StageInstance *i, unsigned n) { (void)i; (void)n; return 1; }
int c3_stage_renderer_set_effect_triangles(const C3StageEffectVertex *v, unsigned n) { (void)v; (void)n; return 1; }
int c3_stage_renderer_distortion_program(const C3WzxConfusionProgram *p, char *e, size_t c) { (void)p; (void)e; (void)c; return 1; }
int c3_stage_renderer_draw(const C3Title *const *m, size_t n, const C3TitleCamera *cam, float f, C3TitleRenderStats *s, char *e, size_t c)
{ (void)m; (void)n; (void)cam; (void)f; (void)s; (void)e; (void)c; return C3_RENDER_OK; }
int c3_stage_renderer_set_static(size_t m, bool on) { (void)m; (void)on; return 1; }
int c3_stage_renderer_set_modulation(size_t m, const uint8_t rgb[3]) { (void)m; (void)rgb; return 1; }
int c3_stage_renderer_particle_pack(const C3ParticlePack *p, char *e, size_t c) { (void)p; (void)e; (void)c; return C3_RENDER_OK; }
int c3_stage_renderer_particles(const C3ParticleSystem *s, const float a[12]) { (void)s; (void)a; return 1; }
int c3_stage_renderer_particles_set(unsigned i, const C3ParticleSystem *s, const float a[12]) { (void)i; (void)s; (void)a; return 1; }
bool c3_stage_renderer_try_shutdown(void) { return true; }

static int slot_model(const C3BattleGeneralStage *s, uint32_t slot)
{
    for (uint32_t i = 0; i < s->count; ++i) if (s->slots[i] == slot) return (int)i;
    return -1;
}

/* Encounter 198 (Cipher Peon Skrub, Mt. Battle, the trace of defect #31):
 * battle floor 16, Wes's Espeon/Umbreon against Skrub's Shadow Makuhita
 * among his party; the appearance on position 2 with its aura. */
static int appearance(const char *root, const C3Battle3dIndex *x, int with_cutin, FILE *trace)
{
    C3BattleGeneralCast cast = {16, {197, 196, 237, 373}, {1, 196}, 2, 0, 1u << 4};
    uint16_t hp[4] = {50, 50, 50, 50};
    C3BattleGeneralStage *s = calloc(1, sizeof *s); CHECK(s);
    CHECK(c3_battle_general_stage_load(s, x, &cast, NULL, root, NULL, hp, trace, error, sizeof error));
    CHECK(s->wzx && s->cutin_model < 0 && !s->cutin_active);
    if (!with_cutin) s->index = NULL; /* as without trn050 in the index */
    C3BattlePreviewEvent e[2]; memset(e, 0, sizeof e);
    e[0].kind = C3_PREVIEW_EVENT_SEND_OUT; e[0].sequence = 1; e[0].group = 1; e[0].target = 2; e[0].actor = 2; e[0].effect = 4;
    memcpy(e[0].hp, hp, sizeof hp); memcpy(e[0].hp_before, hp, sizeof hp);
    e[1].kind = C3_PREVIEW_EVENT_STATUS; e[1].sequence = 2; e[1].group = 2; e[1].target = 2; e[1].actor = 2; e[1].effect = 0x3A;
    e[1].cutin = 1; e[1].hold = 1; memcpy(e[1].hp, hp, sizeof hp); memcpy(e[1].hp_before, hp, sizeof hp);
    snprintf(e[1].text, sizeof e[1].text, "Rui: Oh!");
    CHECK(c3_battle_general_stage_prepare(s, e, 2, root, error, sizeof error));
    int hero = slot_model(s, 4);
    CHECK(hero >= 0);
    if (with_cutin) {
        CHECK(s->cutin_model > hero && !strcmp(s->files[s->cutin_model], "trn050.c3t"));
        CHECK(s->cutin_entry_clip[7] != C3_BATTLE3D_NO_CLIP && s->cutin_entry_clip[7] < s->models[s->cutin_model].clip_count);
    } else CHECK(s->cutin_model < 0);
    CHECK(c3_battle_general_stage_submit(s, e, 2));
    unsigned cutin_frames = 0, entry_frames = 0, steps = 0, framed = 0;
    float last_eye_y = 0, last_target_y = 0;
    long cutin_end = -1;
    for (; steps < 3000 && !c3_battle_general_stage_idle(s); ++steps) {
        CHECK(c3_battle_general_stage_step(s, 16, error, sizeof error));
        if (c3_battle_general_stage_cutin(s)) {
            ++cutin_frames;
            int cut = s->cutin_model;
            /* battleGridReplaceTrainer: the cut-in stands in the hero's place
             * playing entry 7; the hero trainer is not drawn. */
            CHECK(slot_model(s, 4) == cut && s->slots[hero] != 4);
            CHECK(!memcmp(s->transforms[cut], s->transforms[hero], 4 * sizeof(float)));
            entry_frames += s->clips[cut] == s->entry_clip[4][7];
            CHECK(!s->models[cut].hidden && s->models[hero].hidden);
            /* fn_801EF7C4(0): no other trainer or Pokemon is drawn meanwhile. */
            for (uint32_t i = 0; i < s->count; ++i) if (s->slots[i] < 6 && (int)i != cut) CHECK(s->models[i].hidden);
            CHECK(!s->presentation.held);
            /* special 0xA0's DAT camera dollies in on her face (defect #75:
             * it framed her boots, its importer-unit samples taken as GC
             * units and her scale selector taken as 1 instead of 0). */
            if (cutin_frames > 1) { /* the sequence camera is published on the next step */
                const float *t = s->transforms[cut];
                float top = 0;
                for (uint32_t v = 0; v < s->models[cut].vertex_count; ++v)
                    if (s->models[cut].vertices[v].pos[1] > top) top = s->models[cut].vertices[v].pos[1];
                top *= t[4];
                float dx = s->camera.eye[0] - t[0], dz = s->camera.eye[2] - t[2];
                CHECK(sqrtf(dx * dx + dz * dz) < 4.5f * t[4]);
                CHECK(s->camera.eye[1] - t[1] > .5f * top && s->camera.target[1] - t[1] > .5f * top);
                last_eye_y = (s->camera.eye[1] - t[1]) / top; last_target_y = (s->camera.target[1] - t[1]) / top;
                ++framed;
            }
        } else if (cutin_frames && cutin_end < 0) cutin_end = (long)steps;
        if (s->presentation.held) c3_battle_presentation_release(&s->presentation);
    }
    CHECK(steps < 3000);
    if (with_cutin) {
        /* special 0xA0's camera runs 60 frames at 30 Hz (120 ticks): two
         * seconds of cut-in in 16 ms steps. */
        CHECK(cutin_frames >= 115 && cutin_frames <= 135 && cutin_end > 0);
        CHECK(entry_frames >= 55 && entry_frames <= 70); /* its one-second entry-7 clip, then idle */
        /* It ends at her face: eye and target in the top fifth of her height. */
        CHECK(framed + 1 == cutin_frames && last_eye_y > .72f && last_eye_y < .95f && last_target_y > .75f && last_target_y < 1.f);
        CHECK(slot_model(s, 4) == hero && s->models[s->cutin_model].hidden && !s->models[hero].hidden);
        CHECK(!s->models[slot_model(s, 2)].hidden && !s->models[slot_model(s, 5)].hidden); /* fn_801EF7C4(1) */
    } else CHECK(!cutin_frames);
    CHECK(c3_battle_general_stage_close(s)); free(s);
    return (int)cutin_frames;
}

/* The trace's order: the cut-in (drawn), special 0xA0 on owner 4, its end,
 * then the aura 0x3A on position 2. */
static void trace_order(FILE *trace, int drawn)
{
    char *text = NULL; size_t size = 0; FILE *copy = open_memstream(&text, &size); CHECK(copy);
    rewind(trace); int ch; while ((ch = fgetc(trace)) != EOF) fputc(ch, copy); fclose(copy);
    const char *cut = strstr(text, drawn ? "general_partner_cutin owner=2 special=0xA0 model=trn050 drawn=1"
                                         : "general_partner_cutin owner=2 special=0xA0 model=trn050 drawn=0");
    CHECK(cut);
    const char *aura = strstr(cut, "wzx_begin name=wx_5A1_0D752000.c3w kind=3 owner=2");
    CHECK(aura);
    if (drawn) {
        const char *look = strstr(text, "wzx_begin name=wx_66D_11582000.c3w kind=4 owner=4 entry=7"); /* traced just before */
        const char *look_end = look ? strstr(look, "wzx_end name=wx_66D_11582000.c3w owner=4") : NULL;
        CHECK(look && look_end && look < aura && look_end < aura);
    } else CHECK(!strstr(text, "wx_66D_11582000"));
    free(text);
}

int main(int argc, char **argv)
{
    if (argc < 2) { puts("battle-general-stage: private battle3d directory not given, skipped"); return 0; }
    char path[1024]; C3Battle3dIndex x;
    snprintf(path, sizeof path, "%s/index.c3n", argv[1]);
    CHECK(c3_battle3d_index_load(&x, path, error, sizeof error));
    CHECK(c3_battle3d_sequence(&x, 0x32, NULL));
    FILE *trace = tmpfile(); CHECK(trace);
    int frames = appearance(argv[1], &x, 1, trace);
    trace_order(trace, 1);
    fclose(trace); trace = tmpfile(); CHECK(trace);
    appearance(argv[1], &x, 0, trace);
    trace_order(trace, 0);
    fclose(trace); c3_battle3d_index_free(&x);
    printf("battle-general-stage: partner cut-in %d frames in the hero trainer's place, then the aura; without trn050 the aura alone\n", frames);
    return 0;
}
