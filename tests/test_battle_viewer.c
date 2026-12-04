/* The battle stage's move viewer (WazaViewer, wazaViewer.c), which the P*DA
 * summary's MOVES tab shows on the top screen: platform/3ds/
 * battle_general_stage.c on the host with a stub renderer, on a synthetic
 * battle3d folder written at run time (a one-triangle C3T model, a C3BN
 * index, a C3WI effect index and two C3WX sequences).
 *
 * Lifecycle: open (one Pokemon at its attacker seat, the viewer's reset
 * camera), play a move (its attack root, else its special root), replay it
 * after the pause, switch to another move (the previous move's effect
 * models and sequences released), idle for a move without a sequence and
 * for move 0, refuse while the GPU is busy, close. Renderer init/shutdown
 * stay balanced. With a directory argument (PRIVATE prepared battle3d) a
 * real species plays real moves the same way. */
#define _GNU_SOURCE
#include "battle_general_stage.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #x, error); exit(1); } } while (0)
static char error[256];

/* Stub renderer: counts ownership; `busy` makes shutdown refuse. */
static int live, inits, shutdowns, busy, draws;
static size_t last_count;
int c3_stage_renderer_init(const C3Title *const *m, size_t n, char *e, size_t c)
{ (void)e; (void)c; if (live) { fprintf(stderr, "FAIL renderer init while live\n"); exit(1); }
  for (size_t i = 0; i < n; ++i) if (!m[i]) { fprintf(stderr, "FAIL null model %zu\n", i); exit(1); }
  live = 1; ++inits; last_count = n; return C3_RENDER_OK; }
bool c3_stage_renderer_try_shutdown(void) { if (busy) return false; if (live) ++shutdowns; live = 0; return true; }
void c3_stage_renderer_request_gpu_skin(uint64_t m) { (void)m; }
int c3_stage_renderer_validate(const C3Title *t, char *e, size_t c) { (void)t; (void)e; (void)c; return 1; }
uint64_t c3_stage_renderer_gpu_skin_mask(size_t m) { (void)m; return 0; }
int c3_stage_renderer_confusion(const C3ConfusionType12 *s) { (void)s; return 1; }
int c3_stage_renderer_set_depth_split(size_t n) { return n == 0; }
int c3_stage_renderer_set_model_matrix(size_t m, const float x[12]) { (void)m; (void)x; return 1; }
int c3_stage_renderer_set_instances(const C3StageInstance *i, unsigned n) { (void)i; (void)n; return 1; }
int c3_stage_renderer_set_effect_triangles(const C3StageEffectVertex *v, unsigned n) { (void)v; (void)n; return 1; }
int c3_stage_renderer_distortion_program(const C3WzxConfusionProgram *p, char *e, size_t c) { (void)p; (void)e; (void)c; return 1; }
int c3_stage_renderer_draw(const C3Title *const *m, size_t n, const C3TitleCamera *cam, float f, C3TitleRenderStats *s, char *e, size_t c)
{ (void)m; (void)s; (void)e; (void)c;
  if (!live || n != last_count || f != 1.f || !isfinite(cam->eye[0]) || !isfinite(cam->eye[1]) || !isfinite(cam->eye[2]) || !(cam->fov_y_degrees > 0))
  { fprintf(stderr, "FAIL draw state live=%d n=%zu/%zu\n", live, n, last_count); exit(1); }
  ++draws; return C3_RENDER_OK; }
int c3_stage_renderer_set_static(size_t m, bool on) { (void)m; (void)on; return 1; }
int c3_stage_renderer_set_modulation(size_t m, const uint8_t rgb[3]) { (void)rgb; return m < last_count; }
int c3_stage_renderer_get_modulation(size_t m, uint8_t rgb[3], int *on) { (void)m; (void)rgb; if (on) *on = 0; return 1; }
int c3_stage_renderer_particle_pack(const C3ParticlePack *p, char *e, size_t c) { (void)p; (void)e; (void)c; return C3_RENDER_OK; }
int c3_stage_renderer_particles(const C3ParticleSystem *s, const float a[12]) { (void)s; (void)a; return 1; }
int c3_stage_renderer_particles_set(unsigned i, const C3ParticleSystem *s, const float a[12]) { (void)i; (void)s; (void)a; return 1; }

/* Battle-pack lookups the stage's battle events use; the viewer runs none. */
uint16_t c3_battle_pack_species_voice(const C3BattlePack *p, uint16_t species) { (void)p; (void)species; return 0; }
unsigned c3_general_view_move_role(const C3BattlePack *p, uint16_t move) { (void)p; (void)move; return 0; }

static void w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void w16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void b32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void wf(uint8_t *p, float f) { uint32_t u; memcpy(&u, &f, 4); w32(p, u); }
static void put(const char *dir, const char *name, const void *data, size_t n)
{
    char path[512]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb"); CHECK(f && fwrite(data, 1, n, f) == n); fclose(f);
}

/* tests/test_title.c's C3T1 fixture with its 3 frames at 2 fps split into
 * two clips: idle (frames 0-1, looping; frame 1 moves one vertex up 4
 * units) and attack (frame 2, once: 0.5 s). */
enum { VERTEX_OFFSET = 128, BATCH_OFFSET = 248, TEXTURE_OFFSET = 360, CLIP_OFFSET = 384, LIGHT_OFFSET = 416,
       FRAME_OFFSET = 480, FRAME_BYTES = 144, PIXEL_OFFSET = 912, FILE_BYTES = 1168 };
static void model(uint8_t *p)
{
    const uint32_t counts[] = {1, 3, 1, 1, 2, 3, 1};
    const uint32_t offsets[] = {VERTEX_OFFSET, BATCH_OFFSET, TEXTURE_OFFSET, CLIP_OFFSET, LIGHT_OFFSET, FRAME_OFFSET, PIXEL_OFFSET};
    memset(p, 0, FILE_BYTES);
    memcpy(p, "C3T1", 4); w32(p + 4, 1); w32(p + 8, FILE_BYTES);
    for (unsigned i = 0; i < 7; ++i) { w32(p + 12 + i * 4u, counts[i]); w32(p + 44 + i * 4u, offsets[i]); }
    wf(p + 40, 2); w32(p + 72, FRAME_BYTES); w32(p + 76, 256);
    for (unsigned i = 0; i < 3; ++i) {
        uint8_t *v = p + VERTEX_OFFSET + i * 40u;
        wf(v, 1); wf(v + 4, 2); wf(v + 8, 3); wf(v + 12, .70710678f); wf(v + 16, .70710678f);
        wf(v + 24, .25f); wf(v + 28, .75f); v[32] = 11; v[33] = 22; v[34] = 33; v[35] = 255;
    }
    w32(p + BATCH_OFFSET + 4, 3); w32(p + BATCH_OFFSET + 12, C3_TITLE_CULL_BACK);
    w32(p + BATCH_OFFSET + 16, 4); w32(p + BATCH_OFFSET + 20, 3);
    for (unsigned i = 0; i < 9; ++i) wf(p + BATCH_OFFSET + 32 + i * 4u, 1);
    wf(p + BATCH_OFFSET + 68, 50); wf(p + BATCH_OFFSET + 72, 1); wf(p + BATCH_OFFSET + 76, 1);
    w32(p + BATCH_OFFSET + 88, 7); w32(p + BATCH_OFFSET + 92, 7); w32(p + BATCH_OFFSET + 100, 3);
    w32(p + TEXTURE_OFFSET, 8); w32(p + TEXTURE_OFFSET + 4, 8); w32(p + TEXTURE_OFFSET + 8, PIXEL_OFFSET);
    w32(p + TEXTURE_OFFSET + 12, 256); w32(p + TEXTURE_OFFSET + 20, 1);
    w32(p + CLIP_OFFSET + 4, 2); w32(p + CLIP_OFFSET + 8, 1);
    w32(p + CLIP_OFFSET + 16, 2); w32(p + CLIP_OFFSET + 20, 1);
    w32(p + LIGHT_OFFSET, 4);
    for (unsigned i = 0; i < 3; ++i) wf(p + LIGHT_OFFSET + 8 + i * 4u, 1);
    wf(p + LIGHT_OFFSET + 48, 1); wf(p + LIGHT_OFFSET + 52, 1);
    for (unsigned i = 0; i < 3; ++i) {
        uint8_t *f = p + FRAME_OFFSET + i * FRAME_BYTES; float mid = i == 1 ? 1.f : 0.f;
        wf(f, 2); wf(f + 20, 1); wf(f + 40, 1); wf(f + 12, mid * 4);
        wf(f + 48, 2 + mid * 2); wf(f + 52, 3 + mid * 2); wf(f + 56, -.1f + mid * .4f); wf(f + 60, .2f + mid * .2f);
        wf(f + 64, .25f + mid * .5f); wf(f + 68, 1 - mid);
        for (unsigned j = 0; j < 3; ++j) { wf(f + 72 + j * 4u, .2f + mid * .6f); wf(f + 84 + j * 4u, 1); }
        wf(f + 96 + 8, 5 + mid * 4); wf(f + 96 + 28, 45 + mid * 10); wf(f + 96 + 32, .1f); wf(f + 96 + 36, 100); wf(f + 96 + 40, 4.f / 3.f);
    }
    memset(p + PIXEL_OFFSET, 255, 256);
}

/* C3BN v1: species 1 -> pkx001.c3t (entry 0 idle on clip 0, entries 1 and 2
 * attacks on clip 1), species 2 has no model; one empty trainer and floor row. */
static void index_file(const char *dir)
{
    enum { SPECIES = 3, TRAINERS = 1, FLOORS = 1, MODELS = 1 };
    uint8_t b[64 + 2 * SPECIES + 2 * TRAINERS + 32 * FLOORS + 128 * MODELS]; memset(b, 0, sizeof b);
    uint32_t sp = 64, tr = sp + 2 * SPECIES, fl = tr + 2 * TRAINERS, md = fl + 32 * FLOORS;
    memcpy(b, "C3BN", 4); w32(b + 4, 1); w32(b + 8, SPECIES); w32(b + 12, TRAINERS); w32(b + 16, FLOORS); w32(b + 20, MODELS);
    w32(b + 24, sp); w32(b + 28, tr); w32(b + 32, fl); w32(b + 36, md);
    for (unsigned i = 0; i < SPECIES; ++i) w16(b + sp + 2 * i, 0xFFFF);
    w16(b + tr, 0xFFFF); w16(b + sp + 2, 0);
    memcpy(b + md, "pkx001.c3t", 10);
    for (unsigned e = 0; e < 17; ++e) w32(b + md + 48 + 4 * e, 0xFFFFFFFFu);
    w32(b + md + 48, 0); w32(b + md + 48 + 4, 1); w32(b + md + 48 + 8, 1);
    w32(b + md + 116, 0); wf(b + md + 120, 1.f);
    put(dir, "index.c3n", b, sizeof b);
}

/* C3WI v1: move 33 attack root wx_a (control node 30 ticks, a sound and an
 * effect model fx.c3t); move 45 only a special (kind 3) root wx_b (control
 * node 12 ticks). Move 10 has no row. */
static void effect_index(const char *dir)
{
    const char names[] = "wx_a.c3w\0wx_b.c3w";
    uint8_t b[32 + 16 * 2 + sizeof names]; memset(b, 0, sizeof b);
    memcpy(b, "C3WI", 4); w32(b + 4, 1); w32(b + 8, 2); w32(b + 12, 32); w32(b + 16, 64);
    uint8_t *r = b + 32;
    r[0] = 0; r[1] = 1; w16(r + 2, 33); w16(r + 4, 0xFFFF); w16(r + 6, 0); w32(r + 8, 0);
    r += 16; r[0] = 0; r[1] = 3; w16(r + 2, 45); w16(r + 4, 0xFFFF); w16(r + 6, 0); w32(r + 8, 9);
    memcpy(b + 64, names, sizeof names);
    put(dir, "wzx.c3n", b, sizeof b);
}
static void sequence(const char *dir, const char *name, unsigned ticks, int with_model)
{
    enum { NODES = 3, PAYLOAD = 64 + NODES * 160, STRINGS = PAYLOAD + 16 };
    uint8_t b[STRINGS + 16]; memset(b, 0, sizeof b);
    unsigned nodes = with_model ? 3 : 2;
    memcpy(b, "C3WX", 4); w32(b + 4, 1); w32(b + 8, sizeof b); w32(b + 12, nodes); w32(b + 16, 2); w32(b + 32, 64); w32(b + 36, STRINGS);
    uint8_t *n = b + 64;          /* control: ends `ticks` after the owner's mark 0 */
    w32(n, 1); w32(n + 4, 1); w32(n + 112, PAYLOAD); w32(n + 116, 8); b32(b + PAYLOAD, 0); b32(b + PAYLOAD + 4, ticks);
    n += 160; w32(n, 2); w32(n + 4, 5); /* sound: no audio here, done at once */
    if (with_model) { n += 160; w32(n, 3); w32(n + 4, 2); w32(n + 120, 1); memcpy(b + STRINGS + 1, "fx.c3t", 6); }
    put(dir, name, b, sizeof b);
}

static unsigned sequences(const C3BattleGeneralStage *s) { unsigned n; c3_battle_general_stage_wzx_stats(s, &n, NULL, NULL, NULL); return n; }
static int step_ms(C3BattleGeneralStage *s, unsigned ms)
{
    for (unsigned t = 0; t < ms; t += 50) {
        CHECK(c3_battle_general_stage_step(s, 50, error, sizeof error));
        CHECK(c3_battle_general_stage_draw(s, NULL, error, sizeof error) == C3_RENDER_OK);
    }
    return 1;
}

static void synthetic(void)
{
    char base[] = "/tmp/c3viewerXXXXXX", dir[600], bare[600];
    CHECK(mkdtemp(base));
    snprintf(dir, sizeof dir, "%s/full", base); snprintf(bare, sizeof bare, "%s/bare", base);
    CHECK(!mkdir(dir, 0700) && !mkdir(bare, 0700));
    static uint8_t c3t[FILE_BYTES]; model(c3t);
    put(dir, "pkx001.c3t", c3t, sizeof c3t); put(dir, "fx.c3t", c3t, sizeof c3t); put(bare, "pkx001.c3t", c3t, sizeof c3t);
    index_file(dir); index_file(bare); effect_index(dir);
    sequence(dir, "wx_a.c3w", 30, 1); sequence(dir, "wx_b.c3w", 12, 0);

    /* Open: the attacker alone at its seat; the reset camera on its +Z side, above. */
    C3BattleGeneralStage *s = NULL;
    CHECK(c3_battle_general_stage_open_viewer(&s, dir, 1, NULL, error, sizeof error));
    CHECK(s && s->viewer && s->count == 1 && s->slots[0] == 0 && s->wzx && live && last_count == 1);
    CHECK(s->transforms[0][0] < 0 && fabsf(s->transforms[0][3] - (float)M_PI / 2) < 1e-5f);
    CHECK(s->camera.fov_y_degrees == 30.f && s->camera.eye[2] > s->camera.target[2] && s->camera.eye[1] > s->camera.target[1]);
    CHECK(fabsf(s->camera.eye[0] - s->camera.target[0]) < 1e-4f);
    {   /* height : distance = 30 : 70 */
        float dy = s->camera.eye[1] - s->camera.target[1], dz = s->camera.eye[2] - s->camera.target[2];
        CHECK(fabsf(dy / dz - 30.f / 70.f) < 1e-4f);
    }
    CHECK(!c3_battle_general_stage_viewer_playing(s) && step_ms(s, 500));

    /* A move with an attack root plays, with its effect model loaded. */
    int before = inits;
    CHECK(c3_battle_general_stage_viewer_move(s, 33, 1, dir, error, sizeof error) == 1);
    CHECK(inits == before + 1 && live && s->count == 2 && last_count == 2 && s->viewer_kind == 1 && !strcmp(s->viewer_name, "wx_a.c3w"));
    CHECK(c3_battle_general_stage_viewer_playing(s) && s->viewer_loops == 1);
    CHECK(step_ms(s, 300) && c3_battle_general_stage_viewer_playing(s));
    CHECK(step_ms(s, 400) && !c3_battle_general_stage_viewer_playing(s)); /* 30 ticks = 500 ms */
    CHECK(s->presentation.visible[0] && s->viewer_loops == 1);
    /* It replays after the pause, from its seat. */
    CHECK(step_ms(s, 1100) && s->viewer_loops == 2 && c3_battle_general_stage_viewer_playing(s));
    CHECK(s->transforms[0][0] < 0);

    /* Another move: the first one's model and sequence go, its special root plays. */
    CHECK(c3_battle_general_stage_viewer_move(s, 45, 2, dir, error, sizeof error) == 1);
    CHECK(s->count == 1 && last_count == 1 && sequences(s) == 1 && s->viewer_kind == 3 && s->viewer_loops == 1);
    CHECK(step_ms(s, 2000) && s->viewer_loops >= 2);

    /* No sequence for the move: the battle plays only its attack clip
     * (Shadow Rush before its rows were indexed), so the viewer loops that. */
    CHECK(c3_battle_general_stage_viewer_move(s, 10, 1, dir, error, sizeof error) == 1);
    CHECK(s->viewer_move == 10 && !s->viewer_name[0] && s->count == 1 && sequences(s) == 0 && s->viewer_loops == 1);
    CHECK(s->clips[0] == s->roles[0][1] && s->clips[0] != s->roles[0][0] && c3_battle_general_stage_viewer_playing(s));
    CHECK(step_ms(s, 300) && c3_battle_general_stage_viewer_playing(s));
    CHECK(step_ms(s, 300) && !c3_battle_general_stage_viewer_playing(s) && s->clips[0] == s->roles[0][0]); /* 1 frame at 2 fps */
    CHECK(step_ms(s, 1100) && s->viewer_loops == 2 && s->clips[0] == s->roles[0][1]);
    /* Without a role (or without a sequence and a clip), and with no move: idle, no replay. */
    CHECK(c3_battle_general_stage_viewer_move(s, 10, 0, dir, error, sizeof error) == 0);
    CHECK(!s->viewer_move && s->count == 1 && sequences(s) == 0 && !c3_battle_general_stage_viewer_playing(s));
    CHECK(step_ms(s, 3000) && s->viewer_loops == 0 && s->clips[0] == s->roles[0][0]);
    CHECK(c3_battle_general_stage_viewer_move(s, 0, 1, dir, error, sizeof error) == 0 && !s->viewer_move && s->clips[0] == s->roles[0][0]);
    CHECK(c3_battle_general_stage_viewer_move(s, 33, 1, dir, error, sizeof error) == 1 && s->count == 2);
    /* A clip move after a sequence move: the sequence's model goes too. */
    CHECK(c3_battle_general_stage_viewer_move(s, 10, 2, dir, error, sizeof error) == 1 && s->count == 1 && s->clips[0] == s->roles[0][2]);
    CHECK(c3_battle_general_stage_viewer_move(s, 33, 1, dir, error, sizeof error) == 1 && s->count == 2);

    /* GPU busy: the move change and the close both wait. */
    busy = 1;
    CHECK(c3_battle_general_stage_viewer_move(s, 45, 2, dir, error, sizeof error) == -1 && live);
    CHECK(!c3_battle_general_stage_free_viewer(&s) && s);
    busy = 0;
    CHECK(c3_battle_general_stage_free_viewer(&s) && !s && !live && inits == shutdowns);
    CHECK(c3_battle_general_stage_free_viewer(&s));

    /* A species without a battle pack: nothing opens. */
    CHECK(!c3_battle_general_stage_open_viewer(&s, dir, 2, NULL, error, sizeof error) && !s && !live && error[0]);
    /* Without wzx.c3n every move plays its attack clip, as the battle does;
     * with no role it idles. */
    CHECK(c3_battle_general_stage_open_viewer(&s, bare, 1, NULL, error, sizeof error) && s && !s->wzx);
    CHECK(c3_battle_general_stage_viewer_move(s, 33, 1, bare, error, sizeof error) == 1 && s->viewer_move == 33 && step_ms(s, 500));
    CHECK(c3_battle_general_stage_viewer_move(s, 33, 0, bare, error, sizeof error) == 0 && !s->viewer_move && step_ms(s, 500));
    CHECK(c3_battle_general_stage_free_viewer(&s) && !live && inits == shutdowns);

    char cmd[700]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", base); CHECK(system(cmd) == 0);
    printf("battle-viewer: synthetic lifecycle ok (renderer starts %d, draws %d)\n", inits, draws);
}

/* PRIVATE: a real species and real moves (argv: battle3d dir, species,
 * moves...; a move written role:move picks the clip role, default 1).
 * Defaults: Espeon (196) with Confusion, Psychic, Quick Attack. */
static void prepared(int argc, char **argv)
{
    unsigned species = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 0) : 196;
    unsigned moves[8] = {93, 94, 98}, roles[8] = {2, 2, 1}, count = 3;
    if (argc > 3) {
        count = 0;
        for (int i = 3; i < argc && count < 8; ++i) {
            const char *a = argv[i], *colon = strchr(a, ':');
            roles[count] = colon ? (unsigned)strtoul(a, NULL, 0) : 1;
            moves[count++] = (unsigned)strtoul(colon ? colon + 1 : a, NULL, 0);
        }
    }
    FILE *trace = getenv("C3_VIEWER_TRACE") ? stderr : NULL;
    C3BattleGeneralStage *s = NULL;
    CHECK(c3_battle_general_stage_open_viewer(&s, argv[1], (uint16_t)species, trace, error, sizeof error));
    for (unsigned i = 0; i < count; ++i) {
        int played = c3_battle_general_stage_viewer_move(s, (uint16_t)moves[i], roles[i], argv[1], error, sizeof error);
        CHECK(played >= 0);
        unsigned ms = 0, peak = s->count;
        while (played && c3_battle_general_stage_viewer_playing(s) && ms < 20000) { CHECK(step_ms(s, 50)); ms += 50; if (s->count > peak) peak = s->count; }
        unsigned long started, skipped; unsigned banks; c3_battle_general_stage_wzx_stats(s, NULL, &banks, &started, &skipped);
        printf("battle-viewer: species %u move %u played=%d %s kind=%u ms=%u models=%u banks=%u started=%lu skipped=%lu\n", species, moves[i], played,
               !played ? "-" : s->viewer_name[0] ? s->viewer_name : "attack-clip", s->viewer_kind, ms, peak, banks, started, skipped);
        CHECK(!played || ms < 20000);
    }
    CHECK(c3_battle_general_stage_free_viewer(&s) && !live && inits == shutdowns);
}

int main(int argc, char **argv)
{
    synthetic();
    if (argc > 1) prepared(argc, argv);
    return 0;
}
