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

/* Card reads (linked with --wrap=fopen): on the console every open in
 * boot/battle3d scans that 2200-entry FAT directory (boot_index.h). */
static unsigned card_opens;
FILE *__real_fopen(const char *path, const char *mode);
FILE *__wrap_fopen(const char *path, const char *mode)
{
    if (mode && mode[0] == 'r') ++card_opens;
    return __real_fopen(path, mode);
}

/* Stub renderer: the stage's GPU side succeeds while the renderer is up. As
 * in title_renderer.c a shutdown leaves it without models (scene_count 0), and
 * model calls then fail until the next init. Restarts and the first arena
 * model's floor colour are recorded. */
static unsigned renderer_inits;
static size_t renderer_models;
static int floor_model = -1, floor_on;
static uint8_t floor_rgb[3];
int c3_stage_renderer_init(const C3Title *const *m, size_t n, char *e, size_t c) { (void)m; (void)e; (void)c; ++renderer_inits; renderer_models = n; return C3_RENDER_OK; }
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
int c3_stage_renderer_get_modulation(size_t m, uint8_t rgb[3], int *enabled)
{
    if (m >= renderer_models) return 0;
    memset(rgb, 128, 3); *enabled = 0;
    return 1;
}
int c3_stage_renderer_set_modulation(size_t m, const uint8_t rgb[3])
{
    if (m >= renderer_models) return 0;
    if ((int)m == floor_model) { floor_on = rgb != NULL; if (rgb) memcpy(floor_rgb, rgb, 3); }
    return 1;
}
int c3_stage_renderer_particle_pack(const C3ParticlePack *p, char *e, size_t c) { (void)p; (void)e; (void)c; return C3_RENDER_OK; }
int c3_stage_renderer_particles(const C3ParticleSystem *s, const float a[12]) { (void)s; (void)a; return 1; }
int c3_stage_renderer_particles_set(unsigned i, const C3ParticleSystem *s, const float a[12]) { (void)i; (void)s; (void)a; return 1; }
bool c3_stage_renderer_try_shutdown(void) { renderer_models = 0; return true; }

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

/* Secret Power (move 290, WZX group 0x122: wzx_himitunochikara_attack and
 * _damage, no variant or PKX override rows) from Umbreon on position 0 at
 * position 2, two turns running, as on Mt. Battle and in Realgam Tower.
 *
 * The attack pack dims the floor (type-0 key 0x80808080 -> 0x803A3A3A over
 * 50 ticks, then held) and its control node ends it 15 ticks after the hit
 * mark; the damage pack starts dim (0x803A3A3A held 80 ticks, then back to
 * 0x80808080). fightWazaWzxTypeFuncNormal waits only for the attack
 * sequence (fightWazaDoEffect: fn_801DA94C, free, return) before starting
 * the damage one in the same frame, so the floor never lights up between
 * them, although the attacker's motion is still playing.
 *
 * The second turn plays the same packs: they stay loaded, so it opens no
 * file and does not restart the renderer (the console's per-turn hitch:
 * every open in boot/battle3d costs up to ~0.85 s).
 *
 * The turn loop (battle_general_3d.c) drains the GPU before a batch that has
 * something to load, and that drain shuts the renderer down. On the console
 * turn 2 drained and then skipped the restart: "Battle floor modulation
 * failed", and the battle was lost. force_drain drains even so. */
static void secret_power_turn(C3BattleGeneralStage *s, const char *root, unsigned turn, int force_drain, FILE *trace)
{
    const uint16_t hp[4] = {50, 50, 50, 50};
    C3BattlePreviewEvent e[2]; memset(e, 0, sizeof e);
    e[0].kind = C3_PREVIEW_EVENT_MOVE; e[0].sequence = 10 * turn + 1; e[0].group = 10 * turn; e[0].actor = 0; e[0].target = 2; e[0].move = 290;
    memcpy(e[0].hp, hp, sizeof hp); memcpy(e[0].hp_before, hp, sizeof hp);
    snprintf(e[0].text, sizeof e[0].text, "UMBREON used SECRET POWER!");
    e[1].kind = C3_PREVIEW_EVENT_HP; e[1].sequence = 10 * turn + 2; e[1].group = 10 * turn; e[1].actor = 0; e[1].target = 2;
    memcpy(e[1].hp, hp, sizeof hp); memcpy(e[1].hp_before, hp, sizeof hp); e[1].hp[2] = (uint16_t)(50 - 10 * turn);
    e[1].part_move = 290; e[1].part_at = 2;
    unsigned opens = card_opens, inits = renderer_inits;
    long at = ftell(trace);
    CHECK(c3_battle_general_stage_prepared(s, e, 2) == (turn > 1));
    if (turn == 1 || force_drain) CHECK(c3_stage_renderer_try_shutdown());
    CHECK(c3_battle_general_stage_prepare(s, e, 2, root, error, sizeof error));
    opens = card_opens - opens; inits = renderer_inits - inits;
    CHECK(c3_battle_general_stage_submit(s, e, 2));
    long first_dim = -1, last_dim = -1, lit_between = 0, steps = 0;
    long lit_from = -1;
    for (; steps < 3000 && !c3_battle_general_stage_idle(s); ++steps) {
        CHECK(c3_battle_general_stage_step(s, 16, error, sizeof error));
        int dim = floor_on && floor_rgb[0] < 0x80;
        if (dim) {
            if (first_dim < 0) first_dim = steps;
            if (lit_from >= 0) { lit_between += steps - lit_from; lit_from = -1; }
            last_dim = steps;
        } else if (first_dim >= 0 && lit_from < 0) lit_from = steps;
    }
    CHECK(steps < 3000);
    /* Both halves played, attack then damage. */
    char text[4096] = ""; fseek(trace, at, SEEK_SET);
    size_t got = fread(text, 1, sizeof text - 1, trace); text[got] = 0; fseek(trace, 0, SEEK_END);
    const char *attack = strstr(text, "wzx_begin name=wx_555_0CA82000.c3w kind=1 owner=0 entry=1");
    const char *attack_end = attack ? strstr(attack, "wzx_end name=wx_555_0CA82000.c3w owner=0") : NULL;
    const char *damage = attack_end ? strstr(attack_end, "wzx_begin name=wx_556_0CA92000.c3w kind=2 owner=2 entry=8") : NULL;
    printf("secret-power turn %u: opens=%u renderer_restarts=%u steps=%ld dim=%ld..%ld lit_between=%ld\n",
           turn, opens, inits, steps, first_dim, last_dim, lit_between);
    CHECK(attack && attack_end && damage);
    CHECK(first_dim >= 0 && last_dim > first_dim);
    CHECK(lit_between == 0);
    if (turn > 1) CHECK(opens == 0 && inits == (force_drain ? 1u : 0u));
    else CHECK(opens >= 3 && inits == 1); /* wx_555, wx_556 and their particle bank */
}

static void secret_power(const char *root, const C3Battle3dIndex *x)
{
    C3BattleGeneralCast cast = {16, {197, 196, 237, 373}, {1, 196}, 2, 0, 1u << 4};
    uint16_t hp[4] = {50, 50, 50, 50};
    FILE *trace = tmpfile(); CHECK(trace);
    C3BattleGeneralStage *s = calloc(1, sizeof *s); CHECK(s);
    CHECK(c3_battle_general_stage_load(s, x, &cast, NULL, root, NULL, hp, trace, error, sizeof error));
    for (uint32_t i = 0; i < s->count && floor_model < 0; ++i) if (s->slots[i] == UINT32_MAX) floor_model = (int)i;
    CHECK(s->wzx && floor_model >= 0);
    for (unsigned p = 0; p < 4; ++p) s->presentation.visible[p] = 1;
    for (unsigned turn = 1; turn <= 4; ++turn) secret_power_turn(s, root, turn, turn == 4, trace);
    CHECK(c3_battle_general_stage_close(s)); free(s); fclose(trace);
    floor_model = -1;
}

/* Defect #118: Secret Power knocks position 2 out. The damage sequence holds
 * the timeline only to its HP gate and its tail plays on; "fainted!" showed
 * over it. The faint (its text, clip and ball special) now waits for the
 * damage sequence to end, then frees what is left on the Pokemon
 * (fn_80224060: fightOutPokemonFreeAllSequenceWaza, then KizetuEffect). */
static void knockout(const char *root, const C3Battle3dIndex *x)
{
    C3BattleGeneralCast cast = {16, {197, 196, 237, 373}, {1, 196}, 2, 0, 1u << 4};
    uint16_t hp[4] = {50, 50, 50, 50};
    FILE *trace = tmpfile(); CHECK(trace);
    C3BattleGeneralStage *s = calloc(1, sizeof *s); CHECK(s);
    CHECK(c3_battle_general_stage_load(s, x, &cast, NULL, root, NULL, hp, trace, error, sizeof error));
    for (unsigned p = 0; p < 4; ++p) s->presentation.visible[p] = 1;
    C3BattlePreviewEvent e[3]; memset(e, 0, sizeof e);
    e[0].kind = C3_PREVIEW_EVENT_MOVE; e[0].sequence = 1; e[0].group = 1; e[0].actor = 0; e[0].target = 2; e[0].move = 290;
    memcpy(e[0].hp, hp, sizeof hp); memcpy(e[0].hp_before, hp, sizeof hp);
    e[1].kind = C3_PREVIEW_EVENT_HP; e[1].sequence = 2; e[1].group = 1; e[1].actor = 0; e[1].target = 2;
    memcpy(e[1].hp, hp, sizeof hp); memcpy(e[1].hp_before, hp, sizeof hp); e[1].hp[2] = 0;
    e[1].part_move = 290; e[1].part_at = 2;
    e[2].kind = C3_PREVIEW_EVENT_FAINT; e[2].sequence = 3; e[2].group = 1; e[2].actor = 2; e[2].target = 2;
    memcpy(e[2].hp, e[1].hp, sizeof hp); memcpy(e[2].hp_before, e[1].hp, sizeof hp);
    CHECK(c3_battle_general_stage_prepare(s, e, 3, root, error, sizeof error));
    CHECK(c3_battle_general_stage_submit(s, e, 3));
    long steps = 0, reached = -1, faint_at = -1;
    char text[8192] = "";
    for (; steps < 3000 && !c3_battle_general_stage_idle(s); ++steps) {
        CHECK(c3_battle_general_stage_step(s, 16, error, sizeof error));
        if (reached < 0 && s->presentation.cursor == 2) reached = steps;
        if (faint_at < 0 && c3_battle_general_stage_shown(s) == 2) {
            faint_at = steps;
            rewind(trace); size_t got = fread(text, 1, sizeof text - 1, trace); text[got] = 0; fseek(trace, 0, SEEK_END);
        }
        if (faint_at < 0 && reached >= 0) CHECK(c3_battle_general_stage_shown(s) == 1); /* the HP event's line stays */
    }
    CHECK(steps < 3000 && reached > 0 && faint_at > 0);
    const char *damage = strstr(text, "wzx_begin name=wx_556_0CA92000.c3w kind=2 owner=2");
    const char *ended = damage ? strstr(damage, "wzx_end name=wx_556_0CA92000.c3w owner=2") : NULL;
    const char *after = ended ? strstr(ended, "general_faint_after_hit owner=2") : NULL;
    printf("knockout: faint reached at step %ld, shown at step %ld, damage sequence %s first\n", reached, faint_at, ended ? "ended" : "not ended");
    CHECK(damage && ended && after);                            /* the hit played out before "fainted!" */
    CHECK(faint_at > reached);
    CHECK(!strstr(damage, "wzx_freed name=wx_556_0CA92000.c3w"));
    CHECK(c3_battle_general_stage_close(s)); free(s); fclose(trace);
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

/* The target's half of a move (C3BattlePreviewEvent.part_move): once the
 * attack is over, before the event it is marked on, on each target and for
 * each strike; and the charge form. Each batch: its trace, and per event the
 * step at which it was first shown. */
static char halves_text[65536];
static long halves_play(C3BattleGeneralStage *s, const char *root, const C3BattlePreviewEvent *e, uint32_t n, FILE *trace, long shown[8])
{
    long at = ftell(trace), steps = 0;
    CHECK(c3_battle_general_stage_prepare(s, e, n, root, error, sizeof error));
    CHECK(c3_battle_general_stage_submit(s, e, n));
    for (unsigned i = 0; i < 8; ++i) shown[i] = -1;
    for (; steps < 4000 && !c3_battle_general_stage_idle(s); ++steps) {
        CHECK(c3_battle_general_stage_step(s, 16, error, sizeof error));
        const uint32_t now = c3_battle_general_stage_shown(s);
        if (now < n && shown[now] < 0) { shown[now] = steps; if (now) { fprintf(trace, "shown %u\n", now); } }
    }
    CHECK(steps < 4000);
    fseek(trace, at, SEEK_SET); size_t got = fread(halves_text, 1, sizeof halves_text - 1, trace); halves_text[got] = 0; fseek(trace, 0, SEEK_END);
    CHECK(!strstr(halves_text, "general_part_late"));
    return steps;
}
static unsigned halves_count(const char *what) { unsigned n = 0; for (const char *p = halves_text; (p = strstr(p, what)) != NULL; ++p) ++n; return n; }
/* Every one of `want` in this order (each with a space between). */
static void halves_order(const char *const *want, unsigned n, int line)
{
    const char *p = halves_text;
    for (unsigned i = 0; i < n; ++i) { const char *q = strstr(p, want[i]); if (!q) { fprintf(stderr, "FAIL line %d: \"%s\" not after the %u before it in:\n%s", line, want[i], i, halves_text); exit(1); } p = q + strlen(want[i]); }
}
#define ORDER(...) do { const char *const w_[] = {__VA_ARGS__}; halves_order(w_, sizeof w_ / sizeof *w_, __LINE__); } while (0)
static uint32_t halves_sequence = 1;
static C3BattlePreviewEvent halves_event(C3BattlePreviewEventKind kind, unsigned actor, unsigned target, uint16_t move, const char *text)
{
    C3BattlePreviewEvent e; memset(&e, 0, sizeof e);
    e.kind = kind; e.sequence = ++halves_sequence; e.group = kind == C3_PREVIEW_EVENT_MOVE ? e.sequence : e.sequence - 1; e.actor = (uint8_t)actor; e.target = (uint8_t)target; e.move = move;
    for (unsigned p = 0; p < 4; ++p) e.hp[p] = e.hp_before[p] = 50;
    snprintf(e.text, sizeof e.text, "%s", text);
    return e;
}
static C3BattlePreviewEvent halves_hit(unsigned target, uint16_t move)
{
    C3BattlePreviewEvent e = halves_event(C3_PREVIEW_EVENT_HP, 0, target, 0, "");
    e.hp[target] = 40; e.part_move = move; e.part_at = (uint8_t)target; return e;
}
static void halves(const char *root, const C3Battle3dIndex *x)
{
    C3BattleGeneralCast cast = {16, {197, 196, 237, 373}, {1, 196}, 2, 0, 1u << 4};
    uint16_t hp[4] = {50, 50, 50, 50}; long shown[8]; C3BattlePreviewEvent e[8];
    FILE *trace = tmpfile(); CHECK(trace);
    C3BattleGeneralStage *s = calloc(1, sizeof *s); CHECK(s);
    CHECK(c3_battle_general_stage_load(s, x, &cast, NULL, root, NULL, hp, trace, error, sizeof error));
    for (unsigned p = 0; p < 4; ++p) s->presentation.visible[p] = 1;
    /* Thunder Wave: attack, the target's half, then the line with its special. */
    e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 86, "UMBREON used THUNDER WAVE!");
    e[1] = halves_event(C3_PREVIEW_EVENT_STATUS, 0, 2, 86, "HITMONTOP is paralyzed!"); e[1].effect = 0x2F; e[1].part_move = 86; e[1].part_at = 2;
    halves_play(s, root, e, 2, trace, shown);
    ORDER("kind=1 owner=0", "wzx_end", "kind=2 owner=2", "wzx_end", "kind=3 owner=2", "shown 1", "wzx_end"); CHECK(halves_count("wzx_begin") == 3);
    /* A plain line waits too, and a second one with no mark plays none. */
    e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 73, "UMBREON used LEECH SEED!");
    e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 2, 2, 0, "HITMONTOP was seeded!"); e[1].part_move = 73; e[1].part_at = 2;
    e[2] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 2, 2, 0, "Another line");
    halves_play(s, root, e, 3, trace, shown);
    ORDER("kind=1 owner=0", "wzx_end", "kind=2 owner=2", "wzx_end", "shown 1", "shown 2"); CHECK(halves_count("wzx_begin") == 2 && shown[2] - shown[1] > 60);
    /* Surf at both foes: each one's, with its bar at the damage mark; the
     * poison that hurts one later in the group plays none. */
    e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 57, "UMBREON used SURF!"); e[1] = halves_hit(2, 57); e[2] = halves_hit(3, 57); e[3] = halves_hit(3, 0);
    halves_play(s, root, e, 4, trace, shown);
    ORDER("kind=1 owner=0", "wzx_end", "kind=2 owner=2", "kind=2 owner=3", "shown 3"); CHECK(halves_count("kind=2") == 2 && halves_count("kind=1") == 1 && shown[1] > 60 && shown[3] - shown[1] > 40);
    /* Fury Attack: one for each strike, each in the place of the last. */
    e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 31, "UMBREON used FURY ATTACK!"); for (unsigned i = 1; i < 4; ++i) e[i] = halves_hit(2, 31); e[4] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 0, 2, 0, "Hit 3 time(s)!");
    halves_play(s, root, e, 5, trace, shown);
    ORDER("kind=1 owner=0", "kind=2 owner=2", "shown 1", "kind=2 owner=2", "shown 2", "kind=2 owner=2", "shown 4"); CHECK(halves_count("kind=2") == 3 && halves_count("wzx_replaced") == 2 && shown[2] - shown[1] >= 28 && shown[2] - shown[1] < 40);
    /* Whirlwind: on the event that names it, once its attack is over. */
    e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 18, "UMBREON used WHIRLWIND!"); e[0].part_move = 18; e[0].part_at = 2; e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 2, 2, 0, "Next");
    halves_play(s, root, e, 2, trace, shown);
    ORDER("kind=1 owner=0", "wzx_end", "kind=2 owner=2", "wzx_end", "shown 1"); CHECK(shown[0] == 0);
    /* Dig: the charge form hides its user, the strike shows it again. */
    e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 91, "UMBREON used DIG!"); e[0].charge = 1; e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 0, 0, 0, "UMBREON dug a hole!"); e[0].hidden = e[1].hidden = 1;
    halves_play(s, root, e, 2, trace, shown); CHECK(halves_count("kind=3 owner=0") == 1 && halves_count("wzx_begin") == 1 && !s->presentation.visible[0]);
    e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 91, "UMBREON used DIG!"); e[1] = halves_hit(2, 91);
    halves_play(s, root, e, 2, trace, shown); ORDER("kind=1 owner=0", "kind=2 owner=2"); CHECK(halves_count("wzx_begin") == 2 && s->presentation.visible[0]);
    /* A strike that misses plays nothing: its user is in sight again once that
     * is told, and not before; nor are the others touched. */
    for (unsigned way = 0; way < 2; ++way) {
        e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 2, 0, 91, "HITMONTOP used DIG!"); e[0].charge = 1; e[0].hidden = 4;
        e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 2, 2, 0, "HITMONTOP dug a hole!"); e[1].hidden = 4; s->presentation.visible[1] = 0;
        halves_play(s, root, e, 2, trace, shown); CHECK(!s->presentation.visible[2] && !halves_count("general_in_sight"));
        e[0] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 2, 0, 91, "HITMONTOP used DIG!"); e[0].hidden = 4; e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 2, 0, 0, "HITMONTOP's attack missed!"); if (way) { e[1].kind = C3_PREVIEW_EVENT_FAINT; e[1].target = 2; e[1].effect = 4; }
        e[2] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 0, 0, 0, "Next");
        halves_play(s, root, e, 3, trace, shown);
        if (way) CHECK(!s->presentation.visible[2] && !halves_count("general_in_sight")); else { ORDER("shown 1", "general_in_sight owner=2", "shown 2"); CHECK(s->presentation.visible[2] && halves_count("general_in_sight") == 1); }
        CHECK(!s->under && !s->presentation.visible[1]); s->presentation.visible[1] = s->presentation.visible[2] = 1;
    }
    /* Fly: carried up and left there, over the turn's end and a rebuild of the
     * stage; the strike puts it down, and so does one that misses, once told. */
    for (unsigned way = 0; way < 2; ++way) {
        unsigned own = 0; while (own < s->count && s->slots[own] != 0) ++own;
        CHECK(own < s->count); float *at = s->transforms[own]; const float seat[3] = {at[0], at[1], at[2]}; C3BattleStageAway away;
        e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 19, "UMBREON used FLY!"); e[0].charge = 1; e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 0, 0, 0, "UMBREON flew up high!"); e[0].hidden = e[1].hidden = 1;
        halves_play(s, root, e, 2, trace, shown); const float up = at[1] - seat[1];
        CHECK(s->presentation.visible[0] && s->aloft == 1 && !s->under && up > 1.95f && up < 2.05f && fabsf(at[0] - seat[0]) < 1e-4f && fabsf(at[2] - seat[2]) < 1e-4f);
        c3_battle_general_stage_away(s, &away); CHECK(away.aloft == 1 && away.lift[0] == up && !memcmp(s->aloft_base[0], seat, sizeof seat)); memcpy(at, seat, sizeof seat); s->aloft = 0;
        c3_battle_general_stage_keep_away(s, &away); CHECK(s->aloft == 1 && at[1] == seat[1] + up);
        e[0] = halves_event(way ? C3_PREVIEW_EVENT_MESSAGE : C3_PREVIEW_EVENT_MOVE, 0, 2, 19, "UMBREON used FLY!"); e[0].hidden = 1; e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 0, 2, 0, "UMBREON's attack missed!"); if (!way) { e[1] = halves_hit(2, 19); }
        halves_play(s, root, e, 2, trace, shown); CHECK(!s->aloft && !memcmp(at, seat, sizeof seat) && halves_count("general_in_sight") == way && s->presentation.visible[0]);
    }
    /* A foe's own move waits until the hit on it has played out. */
    e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 57, "UMBREON used SURF!"); e[1] = halves_hit(2, 57); e[2] = halves_event(C3_PREVIEW_EVENT_MOVE, 2, 0, 33, "HITMONTOP used TACKLE!"); e[3] = halves_hit(0, 33);
    halves_play(s, root, e, 4, trace, shown); ORDER("kind=2 owner=2", "shown 1", "wzx_end", "kind=1 owner=2", "shown 2", "wzx_end", "kind=2 owner=0", "shown 3", "wzx_end"); CHECK(!halves_count("wzx_replaced"));
    /* The strike's own lines are told while it plays on; what comes after it
     * waits, a second target too, and so does the end of the log. */
    e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 57, "UMBREON used SURF!"); e[1] = halves_hit(2, 57); e[2] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 0, 2, 0, "A critical hit!"); e[2].beside = 1;
    e[3] = halves_hit(3, 57); e[4] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 3, 3, 0, "A side effect");
    halves_play(s, root, e, 5, trace, shown); ORDER("kind=2 owner=2", "shown 1", "shown 2", "wzx_end", "kind=2 owner=3", "shown 3", "wzx_end", "shown 4");
    CHECK(shown[2] - shown[1] >= 28 && halves_count("wzx_begin") == halves_count("wzx_end"));
    /* What plays on a target runs to its own end, but only to its end mark
     * once the target has fainted; and a Pokemon called back stays away. */
    for (unsigned way = 0; way < 2; ++way) {
        e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, 33, "UMBREON used TACKLE!"); e[1] = halves_hit(2, 33); e[2] = halves_event(way ? C3_PREVIEW_EVENT_FAINT : C3_PREVIEW_EVENT_MESSAGE, 2, 2, 0, "HITMONTOP fainted!"); if (way) e[2].effect = 4;
        halves_play(s, root, e, 3, trace, shown); const char *end = strstr(halves_text, "kind=2 owner=2"), *mark = end ? strstr(end, " end=") : NULL, *ticks = end ? strstr(end, " ticks=") : NULL;
        CHECK(mark && ticks); const long at = atol(mark + 5), ran = atol(ticks + 7);
        if (way) CHECK(ran >= at && ran < at + 4 && !s->presentation.visible[2]); else CHECK(ran > at + 30);
        s->presentation.visible[2] = 1;
    }
    e[0] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 2, 2, 0, "HITMONTOP, come back!"); e[0].effect = 0x104; e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 0, 0, 0, "Next"); e[2] = e[1]; e[2].sequence = ++halves_sequence;
    halves_play(s, root, e, 3, trace, shown); CHECK(halves_count("wzx_begin") == 1 && !s->presentation.visible[2] && !halves_count("general_in_sight")); s->presentation.visible[2] = 1;
    /* A trainer attacked by a Pokemon in Hyper Mode, or calling one: the
     * special plays on the trainer, and the next line waits for its end. */
    for (unsigned who = 1; who <= 2; ++who) for (unsigned call = 0; call < 2; ++call) {
        e[0] = halves_event(C3_PREVIEW_EVENT_STATUS, 0, 0, 0, ""); e[0].effect = call ? 0x57 : 0x74; e[0].trainer = (uint8_t)who; e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 0, 0, 0, "Next");
        halves_play(s, root, e, 2, trace, shown);
        if (who == 1) ORDER("owner=4", "wzx_end", "shown 1"); else ORDER("owner=5", "wzx_end", "shown 1");
        CHECK(halves_count("wzx_begin") == 1 && !halves_count("owner=0") && s->presentation.visible[0]);
    }
    /* Each move's half ends on its own, well inside the time it is given. */
    long longest = 0; unsigned which = 0, played = 0, both = 0, user_of = 0; long users = 0;
    for (uint16_t m = 1; m <= 354; ++m) {
        e[0] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 0, 2, m, "A move"); e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 2, 2, 0, "Its line"); e[1].part_move = m; e[1].part_at = 2;
        halves_play(s, root, e, 2, trace, shown);
        const unsigned n = halves_count("kind=2 owner=2"); played += n; both += n > 1;
        if (n && shown[1] - shown[0] > longest) { longest = shown[1] - shown[0]; which = m; }
        for (unsigned charge = 0; charge < 2; ++charge) {   /* and its user's */
            e[0] = halves_event(C3_PREVIEW_EVENT_MOVE, 0, 2, m, "A move"); e[0].charge = (uint8_t)charge; e[1] = halves_event(C3_PREVIEW_EVENT_MESSAGE, 2, 2, 0, "Its line");
            halves_play(s, root, e, 2, trace, shown); CHECK(!strstr(halves_text, "wzx_begin") == !strstr(halves_text, "wzx_end"));
            if (shown[1] > users) { users = shown[1]; user_of = m; }
        }
    }
    printf("user halves: longest=%ldms move=%u\n", users * 16, user_of);
    printf("target halves: moves=%u longest=%ldms move=%u\n", played, longest * 16, which);
    CHECK(played > 230 && !both && longest * 16 < 9000);
    CHECK(c3_battle_general_stage_close(s)); free(s); fclose(trace);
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
    fclose(trace);
    secret_power(argv[1], &x);
    knockout(argv[1], &x);
    halves(argv[1], &x);
    c3_battle3d_index_free(&x);
    printf("battle-general-stage: partner cut-in %d frames in the hero trainer's place, then the aura; without trn050 the aura alone\n", frames);
    return 0;
}
