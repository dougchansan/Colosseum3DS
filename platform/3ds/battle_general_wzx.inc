/* General WZX effect layer of the 3D battle stage; included by
 * battle_general_stage.c. The player core (src/wzx_player.c) schedules the
 * nodes; this file is its backend: effect models attached to the owner's
 * body-part bones, particle launches, type-0 colour keyframes on the floor
 * or the owner, and owner hide/show. Other effect types and sounds play
 * nothing yet (the node still keeps its scheduled time). */
#include "colosseum3ds/wzx_player.h"
#include "colosseum3ds/wzx_index.h"
#include "colosseum3ds/wzx_camera.h"

#define WZX_SEQUENCES 64u /* battle-long ball/trainer specials (up to 52) plus a turn's moves */
#define WZX_BANKS 28u
#define WZX_SYSTEMS 12u /* renderer slots 1..12 (slot 0: the generic damage effect) */
#define WZX_PLAYERS 4u
#define WZX_EFFECT_SLOT (UINT32_MAX - 3u)

/* Sequences and banks stay loaded for the whole battle once read (a cache
 * flushed only when full): on the console every open in boot/battle3d scans
 * that FAT directory from its start (~2200 entries, up to ~0.85 s each,
 * boot_index.h), and reading a turn's packs again before every turn stalled
 * it for 1-9 s. Effect models belong to one batch (they need a renderer
 * restart), but their file bytes are kept with the sequence. */
typedef struct {
    char name[48];
    uint8_t *bytes; size_t size;
    uint8_t bad;                          /* the pack is missing or invalid: not read again */
    C3WzxPack pack;
    int32_t node_model[C3_WZX_MAX_NODES]; /* stage model index per model node this batch, -1 none */
    int32_t node_bank[C3_WZX_MAX_NODES];  /* bank index per particle node, -1 none */
    uint8_t *model_bytes[C3_WZX_MAX_NODES]; uint32_t model_size[C3_WZX_MAX_NODES]; /* a model node's .c3t file */
    uint8_t model_bad[C3_WZX_MAX_NODES];  /* unreadable or not drawable: the node keeps its time, unseen */
} WzxSequence;
typedef struct { char name[48]; uint8_t *bytes; size_t size; C3ParticlePack pack; uint8_t registered; } WzxBank;
typedef struct {
    C3WzxPlayer player;
    WzxSequence *sequence;
    unsigned owner, target;   /* battle positions */
    int32_t node_system[C3_WZX_MAX_NODES];
    uint8_t node_live[C3_WZX_MAX_NODES];
    uint64_t units;           /* ms*60 not yet turned into ticks */
    /* A model node with `drive` carries the owner (Dig, Fly, Dive, balls):
     * the owner follows that joint's motion from where it started. */
    int32_t drive_node;
    float drive_base[3], drive_ref[3];
    uint16_t special;         /* battle special id (kind 4 runs), else 0 */
    uint8_t active, kind;
} WzxRun;
struct C3BattleWzxLayer {
    C3WzxIndex index;
    WzxSequence sequences[WZX_SEQUENCES]; unsigned sequence_count;
    WzxBank banks[WZX_BANKS]; unsigned bank_count;
    C3ParticleSystem *systems; uint8_t system_used[WZX_SYSTEMS];
    WzxRun runs[WZX_PLAYERS];
    uint32_t base_count;      /* stage models before this batch's effect models */
    int floor_tint; uint8_t floor_rgb[3];
    int owner_tint[4]; uint8_t owner_rgb[4][3];
    uint32_t started, skipped;
    /* The original battle camera (src/wzx_camera.c). */
    C3WzxCameraTables camera_tables;
    C3WzxCamera camera;
    C3WzxCameraScene scene;
    C3TitleCamera home;
    uint8_t camera_ok, sequence_camera, command_phase;
    /* The original base camera circling the arena (battle_home.c3h); absent,
     * `home` stays the native view behind the hero's side. */
    C3WzxHomeCamera home_camera;
    uint64_t home_units;
    uint8_t home_ok;
    unsigned persistent_sequences, persistent_banks; /* the Poke Ball specials, never flushed */
    uint8_t overflow;         /* a sequence or bank found the cache full */
    unsigned opened;          /* files read by the current preparation */
    char follow[48]; unsigned follow_owner; uint16_t follow_voice, follow_special; uint8_t follow_pending;
};
/* Ball specials (lbl_803727C8): ball item k (1 Master .. 12 Premier) has in,
 * open, out at rows 3k-2, 3k-1, 3k (the item row's fields 0x0D-0x0F); the
 * faint downin rows 0x3D-0x40 exist for the first four balls, the others
 * use the Poke Ball's. Poke Ball (4): 0x0A-0x0C, 0x40. */
enum { BALL_IN = 0x0A, BALL_OPEN = 0x0B, BALL_OUT = 0x0C, BALL_DOWN = 0x40 };
static uint16_t ball_special(unsigned ball, unsigned which /* 0 in, 1 open, 2 out, 3 down */)
{
    if (ball < 1 || ball > 12) ball = 4;
    if (which == 3) return (uint16_t)(ball <= 4 ? 0x3C + ball : 0x40);
    return (uint16_t)(3 * (ball - 1) + 1 + which);
}
/* fight_action.c: the trainer intro (0x5F, wzx_intro_zako) and the battle's
 * end (0x59 wzx_win / 0x5A wzx_lose). */
enum { TRAINER_INTRO = 0x5F, BATTLE_WIN = 0x59, BATTLE_LOSE = 0x5A };
/* Battle-grid order the camera uses: each trainer, then its Pokemon. */
static const unsigned grid_slot[6] = {4, 0, 1, 5, 2, 3};
static unsigned slot_actor(unsigned slot) { for (unsigned a = 0; a < 6; ++a) if (grid_slot[a] == slot) return a; return 0; }

static int read_all(const char *path, uint8_t **out, size_t *bytes)
{
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    long n = -1; uint8_t *data = NULL;
    if (!fseek(f, 0, SEEK_END)) n = ftell(f);
    if (n > 0 && n <= 8 * 1024 * 1024 && !fseek(f, 0, SEEK_SET) && (data = malloc((size_t)n)) && fread(data, 1, (size_t)n, f) == (size_t)n) {
        fclose(f); *out = data; *bytes = (size_t)n; return 1;
    }
    fclose(f); free(data); return 0;
}

static unsigned slot_pkx(const C3BattleGeneralStage *s, unsigned slot)
{
    int m = model_for_slot(s, slot);
    unsigned v = 0xFFFF;
    if (m >= 0 && sscanf(s->files[m], "pkx%u.c3t", &v) != 1) v = 0xFFFF;
    return v;
}

static void wzx_free_sequence(WzxSequence *q)
{
    free(q->bytes);
    for (uint32_t k = 0; k < C3_WZX_MAX_NODES; ++k) free(q->model_bytes[k]);
    memset(q, 0, sizeof *q);
}

/* End the batch: runs, launches, tints and the effect models stop; the
 * loaded sequences and banks stay for the next batch. */
static void wzx_release_batch(C3BattleGeneralStage *s)
{
    struct C3BattleWzxLayer *w = s->wzx;
    if (!w) return;
    for (unsigned i = 0; i < WZX_PLAYERS; ++i) if (w->runs[i].active) c3_wzx_player_stop(&w->runs[i].player);
    memset(w->runs, 0, sizeof w->runs);
    for (unsigned i = 0; i < WZX_SYSTEMS; ++i) { c3_particle_cancel(&w->systems[i]); w->system_used[i] = 0; }
    w->follow_pending = 0;
    while (s->count > w->base_count) { c3_title_close(&s->models[s->count - 1]); memset(&s->models[s->count - 1], 0, sizeof s->models[0]); --s->count; }
    for (unsigned i = 0; i < w->sequence_count; ++i)
        for (uint32_t k = 0; k < C3_WZX_MAX_NODES; ++k)
            if (w->sequences[i].node_model[k] >= (int32_t)w->base_count) w->sequences[i].node_model[k] = -1;
    w->floor_tint = 0; memset(w->owner_tint, 0, sizeof w->owner_tint);
}

/* Drop every sequence and bank loaded after the persistent ones. The
 * renderer must be stopped (its banks are borrowed). */
static void wzx_flush(C3BattleGeneralStage *s)
{
    struct C3BattleWzxLayer *w = s->wzx;
    if (!w) return;
    for (unsigned i = w->persistent_sequences; i < w->sequence_count; ++i) wzx_free_sequence(&w->sequences[i]);
    for (unsigned i = w->persistent_banks; i < w->bank_count; ++i) { free(w->banks[i].bytes); memset(&w->banks[i], 0, sizeof w->banks[i]); }
    w->sequence_count = w->persistent_sequences; w->bank_count = w->persistent_banks;
}

static void wzx_close(C3BattleGeneralStage *s)
{
    if (!s->wzx) return;
    s->wzx->persistent_sequences = s->wzx->persistent_banks = 0;
    s->wzx->base_count = 0;
    wzx_release_batch(s);
    wzx_flush(s);
    c3_wzx_index_free(&s->wzx->index);
    c3_wzx_home_camera_free(&s->wzx->home_camera);
    free(s->wzx->systems); free(s->wzx); s->wzx = NULL;
}

static int wzx_open(C3BattleGeneralStage *s, const char *root)
{
    char path[512];
    struct C3BattleWzxLayer *w = calloc(1, sizeof *w);
    if (!w) return 0;
    w->systems = calloc(WZX_SYSTEMS, sizeof *w->systems);
    snprintf(path, sizeof path, "%s/wzx.c3n", root);
    if (!w->systems || !c3_wzx_index_load(&w->index, path, s->error, sizeof s->error)) { s->error[0] = 0; free(w->systems); free(w); return 0; }
    w->base_count = s->count;
    s->wzx = w;
    snprintf(path, sizeof path, "%s/wzx_camera.c3k", root);
    char error[160];
    if (c3_wzx_camera_tables_load(&w->camera_tables, path, error, sizeof error)) {
        c3_wzx_camera_init(&w->camera, &w->camera_tables, 0xCA3E0000u ^ s->cue_serial);
        c3_wzx_camera_idle_reset(&w->camera, 0);
        w->camera_ok = 1;
    } else if (s->trace) { fprintf(s->trace, "wzx_camera_unavailable reason=%s\n", error); fflush(s->trace); }
    w->home = s->camera;
    /* fn_801C2F00: the field's base camera, scaled by the largest Pokemon's
     * field class (not known here: the default class, lbl_8047DF68). */
    snprintf(path, sizeof path, "%s/battle_home.c3h", root);
    if (c3_wzx_home_camera_load(&w->home_camera, path, error, sizeof error)) {
        w->home_ok = 1;
        c3_wzx_home_camera_sample(&w->home_camera, 0, w->home_camera.scale[3], &w->home);
        s->camera = w->home;
    } else if (s->trace) { fprintf(s->trace, "battle_home_camera_unavailable reason=%s\n", error); fflush(s->trace); }
    return 1;
}

/* A model node that can carry an effect model this batch. */
static int wzx_model_node(const WzxSequence *q, uint32_t i, C3WzxNode *n)
{
    c3_wzx_pack_node(&q->pack, i, n);
    return !n->status && n->file && (n->kind == C3_WZX_MODEL || n->kind == C3_WZX_EFFECT) && strstr(n->file, ".c3t") &&
           q->node_model[i] < 0 && !q->model_bad[i];
}

/* This batch's effect models of a sequence, from the kept file bytes (the
 * card is read only the first time). The renderer must be stopped. */
static void wzx_attach_models(C3BattleGeneralStage *s, const char *root, WzxSequence *q)
{
    struct C3BattleWzxLayer *w = s->wzx; char path[512], error[160];
    for (uint32_t i = 0; i < q->pack.node_count; ++i) {
        C3WzxNode n;
        if (!wzx_model_node(q, i, &n) || s->count >= C3_GSTAGE_MODELS) continue;
        if (!q->model_bytes[i]) {
            uint8_t *bytes = NULL; size_t size = 0;
            snprintf(path, sizeof path, "%s/%s", root, n.file);
            ++w->opened;
            if (!read_all(path, &bytes, &size) || size > UINT32_MAX) { free(bytes); q->model_bad[i] = 1; continue; }
            q->model_bytes[i] = bytes; q->model_size[i] = (uint32_t)size;
        }
        uint32_t m = s->count;
        if (!c3_title_load_memory(&s->models[m], q->model_bytes[i], q->model_size[i], error, sizeof error)) {
            memset(&s->models[m], 0, sizeof s->models[m]); q->model_bad[i] = 1;
        } else if (!c3_stage_renderer_validate(&s->models[m], error, sizeof error)) {
            /* A material the renderer cannot draw: the node keeps its time, unseen. */
            if (s->trace) { fprintf(s->trace, "wzx_model_unsupported file=%s reason=%s\n", n.file, error); fflush(s->trace); }
            c3_title_close(&s->models[m]); memset(&s->models[m], 0, sizeof s->models[m]); q->model_bad[i] = 1;
        } else {
            s->count = m + 1; s->slots[m] = WZX_EFFECT_SLOT; s->draw[m] = &s->models[m];
            s->transforms[m][4] = 1; s->clips[m] = 0; s->clocks[m] = 0; s->appear[m] = 1;
            snprintf(s->files[m], sizeof s->files[m], "%s", n.file);
            q->node_model[i] = (int32_t)m;
        }
        if (q->model_bad[i]) { free(q->model_bytes[i]); q->model_bytes[i] = NULL; }
    }
}

static WzxSequence *wzx_cached(const struct C3BattleWzxLayer *w, const char *name)
{
    for (unsigned i = 0; i < w->sequence_count; ++i) if (!strcmp(w->sequences[i].name, name)) return (WzxSequence *)&w->sequences[i];
    return NULL;
}

/* A sequence for this batch: loaded once (with its particle banks), then
 * reused; its effect models are attached for the batch. NULL: missing,
 * invalid, or no room (w->overflow). The renderer must be stopped. */
static WzxSequence *wzx_sequence(C3BattleGeneralStage *s, const char *root, const char *name)
{
    struct C3BattleWzxLayer *w = s->wzx; char path[512], error[160];
    WzxSequence *q = wzx_cached(w, name);
    if (q) { if (q->bad) return NULL; wzx_attach_models(s, root, q); return q; }
    if (w->sequence_count >= WZX_SEQUENCES) { w->overflow = 1; return NULL; }
    q = &w->sequences[w->sequence_count];
    memset(q, 0, sizeof *q);
    snprintf(q->name, sizeof q->name, "%s", name);
    for (uint32_t i = 0; i < C3_WZX_MAX_NODES; ++i) { q->node_model[i] = -1; q->node_bank[i] = -1; }
    ++w->sequence_count;
    snprintf(path, sizeof path, "%s/%s", root, name);
    ++w->opened;
    if (!read_all(path, &q->bytes, &q->size) || !c3_wzx_pack_decode(&q->pack, q->bytes, q->size, error, sizeof error)) {
        /* Kept as missing: looking for it again costs a whole directory scan. */
        if (s->trace) { fprintf(s->trace, "wzx_pack_unavailable name=%s\n", name); fflush(s->trace); }
        free(q->bytes); q->bytes = NULL; q->size = 0; q->bad = 1; return NULL;
    }
    for (uint32_t i = 0; i < q->pack.node_count; ++i) {
        C3WzxNode n; c3_wzx_pack_node(&q->pack, i, &n);
        if (n.status || !n.file || n.kind != C3_WZX_PARTICLE || !strstr(n.file, ".c3p")) continue;
        int found = -1;
        for (unsigned b = 0; b < w->bank_count; ++b) if (!strcmp(w->banks[b].name, n.file)) found = (int)b;
        if (found < 0 && w->bank_count >= WZX_BANKS) w->overflow = 1;
        else if (found < 0) {
            WzxBank *bk = &w->banks[w->bank_count]; memset(bk, 0, sizeof *bk);
            uint8_t sha[20];
            snprintf(path, sizeof path, "%s/%s", root, n.file);
            ++w->opened;
            if (read_all(path, &bk->bytes, &bk->size)) {
                c3_save_codec_sha1(sha, bk->bytes, (uint32_t)bk->size);
                if (c3_particle_pack_decode_general(&bk->pack, bk->bytes, bk->size, sha, error, sizeof error) ||
                    c3_particle_pack_decode(&bk->pack, bk->bytes, bk->size, sha, error, sizeof error)) {
                    snprintf(bk->name, sizeof bk->name, "%s", n.file); found = (int)w->bank_count++;
                } else { free(bk->bytes); memset(bk, 0, sizeof *bk); }
            }
        }
        q->node_bank[i] = found;
    }
    wzx_attach_models(s, root, q);
    return q;
}

/* At stage load, after wzx_open: the Poke Ball specials stay loaded. */
static void wzx_load_persistent(C3BattleGeneralStage *s, const char *root)
{
    struct C3BattleWzxLayer *w = s->wzx;
    if (!w) return;
    uint16_t ids[4 * 12 + 4] = {TRAINER_INTRO, BATTLE_WIN, BATTLE_LOSE, s->cast.intro_wzx};
    unsigned n = 4;
    for (unsigned ball = 1; ball <= 12; ++ball) if (s->cast.ball_mask & (1u << ball))
        for (unsigned which = 0; which < 4; ++which) ids[n++] = ball_special(ball, which);
    for (unsigned i = 0; i < n; ++i) {
        unsigned dup = 0; for (unsigned j = 0; j < i; ++j) dup |= ids[j] == ids[i];
        if (dup) continue;
        if (!ids[i]) continue;
        const char *name = c3_wzx_index_special(&w->index, ids[i]);
        if (name) (void)wzx_sequence(s, root, name);
    }
    /* Their models stay loaded for the battle: the file bytes are not needed. */
    for (unsigned i = 0; i < w->sequence_count; ++i)
        for (uint32_t k = 0; k < C3_WZX_MAX_NODES; ++k) { free(w->sequences[i].model_bytes[k]); w->sequences[i].model_bytes[k] = NULL; }
    w->persistent_sequences = w->sequence_count; w->persistent_banks = w->bank_count;
    w->base_count = s->count;
}

/* The packs a batch plays, in event order (duplicates kept): a status's
 * special; a move's own root for its user's PKX; the target's half of a move
 * for each target it plays on. */
#define WZX_BATCH_NAMES (2u * C3_PREVIEW_EVENT_LIMIT)
/* A MOVE event's root on its user: the attack (kind 1), or the charge form
 * (kind 3), or the one the move has (a move on its own user has kind 3). */
static const char *wzx_move_name(const C3BattleGeneralStage *s, const C3BattlePreviewEvent *e, unsigned *kind)
{
    if (!s->wzx || e->actor >= 4) return NULL;
    uint16_t pkx = (uint16_t)slot_pkx(s, e->actor);
    *kind = e->charge ? 3 : 1;
    const char *name = c3_wzx_index_move(&s->wzx->index, e->move, *kind, pkx, 0);
    if (!name) { *kind = 4 - *kind; name = c3_wzx_index_move(&s->wzx->index, e->move, *kind, pkx, 0); }
    return name;
}
/* An event's target half (kind 2), by the target's PKX. */
static const char *wzx_part_name(const C3BattleGeneralStage *s, const C3BattlePreviewEvent *e)
{
    if (!s->wzx || !e->part_move || e->part_at >= 4) return NULL;
    return c3_wzx_index_move(&s->wzx->index, e->part_move, 2, (uint16_t)slot_pkx(s, e->part_at), 0);
}
static unsigned wzx_batch_names(const C3BattleGeneralStage *s, const C3BattlePreviewEvent *e, uint32_t count, const char **out)
{
    const struct C3BattleWzxLayer *w = s->wzx; unsigned n = 0;
    if (count > C3_PREVIEW_EVENT_LIMIT) count = C3_PREVIEW_EVENT_LIMIT;
    for (uint32_t i = 0; i < count; ++i) {
        const char *half = wzx_part_name(s, &e[i]);
        if (half) out[n++] = half;
        if (e[i].kind == C3_PREVIEW_EVENT_STATUS && e[i].effect && e[i].target < 4) {
            const char *name = c3_wzx_index_special(&w->index, e[i].effect);
            if (name) out[n++] = name;
            continue;
        }
        if (e[i].kind != C3_PREVIEW_EVENT_MOVE || e[i].actor >= 4) continue;
        unsigned kind;
        const char *own = wzx_move_name(s, &e[i], &kind);
        if (own) out[n++] = own;
    }
    return n;
}

/* 1 when every pack of the batch is already loaded (or known missing) and
 * none of them carries an effect model: the batch then needs neither the
 * card nor a renderer restart. */
static int wzx_batch_cached(const C3BattleGeneralStage *s, const C3BattlePreviewEvent *e, uint32_t count)
{
    const char *names[WZX_BATCH_NAMES];
    unsigned n = wzx_batch_names(s, e, count, names);
    for (unsigned k = 0; k < n; ++k) {
        const WzxSequence *q = wzx_cached(s->wzx, names[k]);
        if (!q) return 0;
        if (q->bad) continue;
        for (uint32_t i = 0; i < q->pack.node_count; ++i) { C3WzxNode node; if (wzx_model_node(q, i, &node)) return 0; }
    }
    return 1;
}

/* Load what this batch's moves need (only what no earlier batch loaded).
 * The renderer must be stopped. */
static void wzx_prepare(C3BattleGeneralStage *s, const C3BattlePreviewEvent *e, uint32_t count, const char *root)
{
    struct C3BattleWzxLayer *w = s->wzx;
    if (!w) return;
    const char *names[WZX_BATCH_NAMES];
    unsigned n = wzx_batch_names(s, e, count, names);
    wzx_release_batch(s);
    w->overflow = 0; w->opened = 0;
    for (unsigned k = 0; k < n; ++k) (void)wzx_sequence(s, root, names[k]);
    if (w->overflow) {
        /* The cache is full: start it again with this batch alone. */
        if (s->trace) { fprintf(s->trace, "wzx_cache_flush sequences=%u banks=%u\n", w->sequence_count, w->bank_count); fflush(s->trace); }
        wzx_release_batch(s); wzx_flush(s); w->overflow = 0;
        for (unsigned k = 0; k < n; ++k) (void)wzx_sequence(s, root, names[k]);
    }
    if (s->trace) { fprintf(s->trace, "wzx_prepare sequences=%u banks=%u models=%lu opened=%u\n", w->sequence_count, w->bank_count,
        (unsigned long)(s->count - w->base_count), w->opened); fflush(s->trace); }
}

static int wzx_register_banks(C3BattleGeneralStage *s, char *error, size_t cap)
{
    struct C3BattleWzxLayer *w = s->wzx;
    if (!w) return 1;
    for (unsigned b = 0; b < w->bank_count; ++b)
        if (c3_stage_renderer_particle_pack(&w->banks[b].pack, error, cap) != C3_RENDER_OK) {
            if (s->trace) { fprintf(s->trace, "wzx_bank_not_registered name=%s error=%s\n", w->banks[b].name, error); fflush(s->trace); }
            error[0] = 0;
            /* The renderer's bank limit: later banks stay unbound. They were
             * never registered, so they go, and no kept sequence points at them. */
            for (unsigned k = b; k < w->bank_count; ++k) { free(w->banks[k].bytes); memset(&w->banks[k], 0, sizeof w->banks[k]); }
            for (unsigned i = 0; i < w->sequence_count; ++i)
                for (uint32_t k = 0; k < C3_WZX_MAX_NODES; ++k) if (w->sequences[i].node_bank[k] >= (int32_t)b) w->sequences[i].node_bank[k] = -1;
            w->bank_count = b; if (w->persistent_banks > b) w->persistent_banks = b;
            break;
        }
    return 1;
}

/* The owner's body-map part in native world units, from its retained part bone. */
static void wzx_part_position(const C3BattleGeneralStage *s, unsigned slot, unsigned attach, float out[3])
{
    int m = model_for_slot(s, slot);
    const float *t = m >= 0 ? s->transforms[m] : NULL;
    out[0] = out[1] = out[2] = 0;
    if (!t) return;
    unsigned bone = attach < 17 ? s->part_bone[slot < 6 ? slot : 0][attach] : 0xFF;
    const C3Title *model = &s->models[m];
    float local[3] = {0, 0, 0};
    if (bone != 0xFF && bone < model->bone_count) {
        const float *b = model->pose.matrices[bone]; local[0] = b[3]; local[1] = b[7]; local[2] = b[11];
    } else if (slot >= 4 && attach != 0) local[1] = attach == 16 ? .9f : 1.4f; /* trainers keep no parts */
    float co = cosf(t[3]), si = sinf(t[3]);
    out[0] = t[0] + t[4] * (co * local[0] + si * local[2]);
    out[1] = t[1] + t[4] * local[1];
    out[2] = t[2] + t[4] * (-si * local[0] + co * local[2]);
}

static WzxRun *run_of(void *user) { return user; }
static C3BattleGeneralStage *wzx_stage; /* the single live stage (backend callbacks) */

/* World position (native) of a source joint of a node's effect model. */
static int effect_joint(const C3BattleGeneralStage *s, int32_t m, const C3WzxNode *n, uint32_t joint, float out[3])
{
    unsigned bone = c3_wzx_node_joint(n, joint);
    const C3Title *t = &s->models[m];
    if (bone == 0xFFFF || bone >= t->bone_count) return 0;
    const float *b = t->pose.matrices[bone], *x = s->transforms[m];
    float co = cosf(x[3]), si = sinf(x[3]);
    out[0] = x[0] + x[4] * (co * b[3] + si * b[11]);
    out[1] = x[1] + x[4] * b[7];
    out[2] = x[2] + x[4] * (-si * b[3] + co * b[11]);
    return isfinite(out[0]) && isfinite(out[1]) && isfinite(out[2]);
}

static void colour_at(const C3WzxNode *n, int32_t local, uint8_t rgb[3], int *hold)
{
    /* Type-0 keys: from ARGB, to ARGB, duration (-1 holds), interpolation.
     * The words are 0xAARRGGBB: neutral 0x80808080, the move dim 0x803A3A3A
     * (the encounter-10 damage effect reads the same low three bytes). */
    uint32_t mode = c3_wzx_payload_u32(n, 0x14), count = c3_wzx_payload_u32(n, 0x10);
    uint32_t at = mode == 1 || mode == 2 ? 0x18 : 0x1C;
    int32_t t = local; *hold = 0;
    for (uint32_t k = 0; k < count && k < 32; ++k) {
        uint32_t from = c3_wzx_payload_u32(n, at + 16 * k), to = c3_wzx_payload_u32(n, at + 16 * k + 4);
        int32_t span = (int32_t)c3_wzx_payload_u32(n, at + 16 * k + 8);
        if (span < 0 || t < span || k + 1 == count) {
            float f = span > 0 ? (float)(t < span ? t : span) / (float)span : 1.f;
            if (span < 0) { f = 0; *hold = 1; }
            for (unsigned c = 0; c < 3; ++c) {
                float a = (float)(from >> (16 - 8 * c) & 255), b = (float)(to >> (16 - 8 * c) & 255);
                rgb[c] = (uint8_t)(a + (b - a) * f + .5f);
            }
            if (span >= 0 && t >= span && k + 1 == count) *hold = 0;
            return;
        }
        t -= span;
    }
    rgb[0] = rgb[1] = rgb[2] = 128;
}

#include "battle_wzx_effects.inc"

/* Camera-basis generators face the current view (source units, x10). */
static void particle_camera(C3BattleGeneralStage *s, C3ParticleSystem *sys)
{
    char error[96];
    const C3TitleCamera *c = &s->camera;
    float eye[3] = {10 * c->eye[0], 10 * c->eye[1], 10 * c->eye[2]};
    float target[3] = {10 * c->target[0], 10 * c->target[1], 10 * c->target[2]};
    static const float up[3] = {0, 1, 0};
    (void)c3_particle_set_camera(sys, eye, target, up, error, sizeof error);
}

/* A type-0 effect node tints the floor (target 1) or its owner (target 2). */
static int wzx_colour_apply(struct C3BattleWzxLayer *w, const WzxRun *r, const C3WzxNode *n, int32_t local)
{
    uint32_t target = c3_wzx_payload_u32(n, 0xC);
    uint8_t rgb[3]; int hold;
    colour_at(n, local, rgb, &hold);
    if (target == 1) { w->floor_tint = 1; memcpy(w->floor_rgb, rgb, 3); }
    else if (target == 2 && r->owner < 4) { w->owner_tint[r->owner] = 1; memcpy(w->owner_rgb[r->owner], rgb, 3); }
    return hold;
}

/* fn_801DCEA8: an owner left in the air is back on its seat in one step. */
static void wzx_land(C3BattleGeneralStage *s, unsigned owner)
{
    int m = model_for_slot(s, owner);
    if (s->aloft >> owner & 1 && m >= 0) memcpy(s->transforms[m], s->aloft_base[owner], 12);
    s->aloft &= (uint8_t)~(1u << owner);
}

static int be_start(void *user, uint32_t i, const C3WzxNode *n)
{
    WzxRun *r = run_of(user); C3BattleGeneralStage *s = wzx_stage; struct C3BattleWzxLayer *w = s->wzx;
    char error[160];
    r->node_system[i] = -1;
    switch (n->kind) {
    case C3_WZX_MODEL: {
        int32_t m = r->sequence->node_model[i];
        if (m < 0) return 0;
        wzx_part_position(s, r->owner, n->attach, s->transforms[m]);
        int om = model_for_slot(s, r->owner);
        s->transforms[m][3] = om >= 0 ? s->transforms[om][3] : 0;
        s->transforms[m][4] = om >= 0 ? s->transforms[om][4] : 1;
        s->clocks[m] = 0; s->clips[m] = 0; r->node_live[i] = 1;
        /* A ball's out carrier: the Pokemon grows out of the ball on the
         * carrier joint's scale, which the prepared pack does not keep
         * (battle_send_out.h). */
        if (c3_wzx_payload_u32(n, 0x10) && om >= 0 && r->owner < 4 && r->kind == 4 && c3_send_out_is_ball_out(r->special)) {
            s->appear[om] = 0;
            if (s->trace) { fprintf(s->trace, "wzx_send_out_emerge owner=%u special=%#x ticks=%u\n", r->owner, r->special, C3_SEND_OUT_EMERGE_TICKS); fflush(s->trace); }
        }
        if (c3_wzx_payload_u32(n, 0x10) && om >= 0 && r->drive_node < 0) {
            /* _wazaSequenceModelEntryStart: drive attaches the owner to joint drive_part. */
            if (!c3_title_animate(&s->models[m], 0, 0)) return 1;
            if (effect_joint(s, m, n, c3_wzx_payload_u32(n, 0x14), r->drive_ref)) {
                memcpy(r->drive_base, s->transforms[om], 12); r->drive_node = (int32_t)i;
            }
        }
        return 1; }
    case C3_WZX_PARTICLE: {
        int32_t b = r->sequence->node_bank[i];
        if (b < 0 || b >= (int32_t)w->bank_count) return 0;
        int sys = -1;
        for (unsigned k = 0; k < WZX_SYSTEMS; ++k) if (!w->system_used[k]) { sys = (int)k; break; }
        if (sys < 0) return 0;
        float p[3]; wzx_part_position(s, r->owner, n->attach, p);
        float src[3] = {10 * p[0], 10 * p[1], 10 * p[2]};
        int om = model_for_slot(s, r->owner);
        uint32_t root = c3_wzx_payload_u32(n, 0);
        if (!c3_particle_begin_position_flags(&w->systems[sys], &w->banks[b].pack.bank, root, 0x57A70000u ^ (i * 977u) ^ s->cue_serial,
                                              src, om >= 0 ? s->transforms[om][3] : 0, 1.f, 1.f, 0, error, sizeof error)) {
            if (s->trace) { fprintf(s->trace, "wzx_particle_refused node=%lu root=%lu error=%s\n", (unsigned long)i, (unsigned long)root, error); fflush(s->trace); }
            return 0;
        }
        particle_camera(s, &w->systems[sys]);
        w->system_used[sys] = 1; r->node_system[i] = sys; r->node_live[i] = 1;
        return 1; }
    case C3_WZX_EFFECT: {
        uint32_t type = c3_wzx_payload_u32(n, 0);
        if (type != 0) return wzx_effect_start(s, r, i, n);
        /* filterStart turns modulation on with the first key at once; waiting
           for the first update leaves one frame lit (a flash before the dim). */
        (void)wzx_colour_apply(w, r, n, 0);
        r->node_live[i] = 1; return 1; }
    case C3_WZX_SOUND:
        s->sound_owner = (int)r->owner;
        (void)sound(s, c3_wzx_payload_u32(n, 0), error, sizeof error);
        s->sound_owner = -1;
        return 1;
    case C3_WZX_ACTION: {
        uint32_t action = c3_wzx_payload_u32(n, 0);
        if (r->owner < 4 && (action == 2 || action == 3)) {
            s->presentation.visible[r->owner] = action == 3;
            if (action == 2 && r->kind == 3) s->under |= (uint8_t)(1u << r->owner); else s->under &= (uint8_t)~(1u << r->owner);
        }
        if (r->owner < 4 && action == 6) wzx_land(s, r->owner);
        return 1; }
    default: return 0;
    }
}

static int be_update(void *user, uint32_t i, const C3WzxNode *n, uint32_t ticks, int32_t local)
{
    WzxRun *r = run_of(user); C3BattleGeneralStage *s = wzx_stage; struct C3BattleWzxLayer *w = s->wzx;
    char error[160];
    switch (n->kind) {
    case C3_WZX_MODEL: {
        int32_t m = r->sequence->node_model[i];
        if (m < 0) return 0;
        /* A model that carries its owner stays where it began: the owner
         * hangs on it, and following the owner would drive it on and on. */
        if (n->postype && r->drive_node != (int32_t)i) wzx_part_position(s, r->owner, n->attach, s->transforms[m]);
        C3Title *t = &s->models[m];
        if (r->drive_node == (int32_t)i) {
            float now[3]; int om = model_for_slot(s, r->owner);
            if (om >= 0 && effect_joint(s, m, n, c3_wzx_payload_u32(n, 0x14), now))
                for (unsigned k = 0; k < 3; ++k) s->transforms[om][k] = r->drive_base[k] + now[k] - r->drive_ref[k];
        }
        float length = t->clip_count ? (float)t->clips[0].frame_count / t->fps : 0;
        s->clocks[m] = (float)local / 60.f;
        uint32_t mflags = c3_wzx_payload_u32(n, 0x18);
        /* Over with its own clip; bit 2 holds the last frame until the
         * sequence stops, without keeping it going (2: held). */
        if (s->clocks[m] >= length) { if (mflags & 2) { s->clocks[m] = length > 0 ? length - 1.f / t->fps : 0; return 2; } return t->clip_count || !n->tidx ? 0 : -1; }
        return 1; }
    case C3_WZX_PARTICLE: {
        int sys = r->node_system[i];
        if (sys < 0) return 0;
        if (n->postype) { float p[3]; wzx_part_position(s, r->owner, n->attach, p); float src[3] = {10 * p[0], 10 * p[1], 10 * p[2]};
            c3_particle_position(&w->systems[sys], src, error, sizeof error); }
        particle_camera(s, &w->systems[sys]);
        if (!c3_particle_step(&w->systems[sys], ticks * 1000u / 60u, 0, error, sizeof error)) return 0;
        return !c3_particle_finished(&w->systems[sys]); }
    case C3_WZX_EFFECT: {
        if (c3_wzx_payload_u32(n, 0) != 0) return wzx_effect_update(s, r, i, n, ticks, local);
        int hold = wzx_colour_apply(w, r, n, local);
        int32_t frames = (int32_t)c3_wzx_payload_u32(n, 4);
        if (hold) return 2; /* its key has no end (fn_8013AB34) */
        return frames > 0 ? local < frames : -1; }
    default: return -1;
    }
}

static void be_stop(void *user, uint32_t i, const C3WzxNode *n, int forced)
{
    WzxRun *r = run_of(user); C3BattleGeneralStage *s = wzx_stage; struct C3BattleWzxLayer *w = s->wzx;
    r->node_live[i] = 0;
    if (r->drive_node == (int32_t)i) {
        int om = model_for_slot(s, r->owner);
        /* Bit 8 leaves the owner where it was carried (Fly, Bounce: a null
         * above its seat, effect+0x5C). */
        if (om >= 0 && r->owner < 4 && c3_wzx_payload_u32(n, 0x18) & 8) {
            memcpy(s->aloft_base[r->owner], r->drive_base, 12);
            s->aloft |= (uint8_t)(1u << r->owner);
        } else if (om >= 0) memcpy(s->transforms[om], r->drive_base, 12);
        r->drive_node = -1;
    }
    if (n->kind == C3_WZX_PARTICLE && r->node_system[i] >= 0) {
        c3_particle_cancel(&w->systems[r->node_system[i]]); w->system_used[r->node_system[i]] = 0; r->node_system[i] = -1;
    }
    if (n->kind == C3_WZX_EFFECT && c3_wzx_payload_u32(n, 0) != 0) wzx_effect_stop(s, r, i, n, forced);
    if (n->kind == C3_WZX_EFFECT && c3_wzx_payload_u32(n, 0) == 0) {
        uint32_t target = c3_wzx_payload_u32(n, 0xC);
        if (target == 1) w->floor_tint = 0; else if (target == 2 && r->owner < 4) w->owner_tint[r->owner] = 0;
    }
}

static const C3WzxBackend wzx_backend = {NULL, be_start, be_update, be_stop};

static int camera_part(void *user, unsigned actor, unsigned body_slot, float out[3])
{
    C3BattleGeneralStage *s = user;
    if (actor >= 6) return 0;
    unsigned slot = grid_slot[actor];
    if (model_for_slot(s, slot) < 0) return 0;
    if (slot >= 4 || body_slot >= 17 || s->part_bone[slot][body_slot] == 0xFF) {
        int m = model_for_slot(s, slot);
        out[0] = s->transforms[m][0]; out[1] = s->transforms[m][1] + .8f * s->transforms[m][4]; out[2] = s->transforms[m][2];
        return 1;
    }
    wzx_part_position(s, slot, body_slot, out);
    return 1;
}

/* Fill the camera's actor view of the stage (root, yaw, bounds, timing). */
static void camera_scene(C3BattleGeneralStage *s)
{
    struct C3BattleWzxLayer *w = s->wzx;
    C3WzxCameraScene *c = &w->scene;
    memset(c, 0, sizeof *c);
    c->count = 6; c->part_world = camera_part; c->user = s;
    c->grid_scale[0] = c->grid_scale[1] = c->grid_scale[2] = 1;
    c->base = w->home;
    for (unsigned a = 0; a < 6; ++a) {
        unsigned slot = grid_slot[a];
        int m = model_for_slot(s, slot);
        C3WzxCameraActor *x = &c->actors[a];
        x->is_trainer = slot >= 4;
        x->pokemon_count = (uint16_t)(s->cast.active_per_side ? s->cast.active_per_side : 1);
        x->source_facing = slot == 4 || slot < 2 ? 1 : -1;
        /* fn_801DABAC reads the owner's PKX sequence kind (Rui's cut-in: 0). */
        x->scale_selector = s->scale_selector[slot];
        if (m < 0) continue;
        const float *t = s->transforms[m];
        x->present = slot >= 4 || s->presentation.visible[slot];
        memcpy(x->position, t, 12); x->yaw = t[3];
        /* No sampled model bound: span of the retained parts, else a body-sized box. */
        float lo[3] = {-.4f, 0, -.4f}, hi[3] = {.4f, 1.2f, .4f};
        if (slot < 4) {
            int any = 0;
            for (unsigned k = 0; k < 17; ++k) {
                unsigned bone = s->part_bone[slot][k];
                if (bone == 0xFF || bone >= s->models[m].bone_count) continue;
                const float *b = s->models[m].pose.matrices[bone];
                float v[3] = {b[3], b[7], b[11]};
                if (!isfinite(v[0]) || !isfinite(v[1]) || !isfinite(v[2]) || fabsf(v[0]) > 1000 || fabsf(v[1]) > 1000 || fabsf(v[2]) > 1000) continue; /* not sampled yet (hidden) */
                for (unsigned j = 0; j < 3; ++j) { if (!any || v[j] < lo[j]) lo[j] = v[j]; if (!any || v[j] > hi[j]) hi[j] = v[j]; }
                any = 1;
            }
            if (any) { lo[1] = 0; for (unsigned j = 0; j < 3; ++j) { float pad = .15f * (hi[j] - lo[j]) + .05f; lo[j] -= j == 1 ? 0 : pad; hi[j] += pad; } }
        }
        for (unsigned j = 0; j < 3; ++j) { x->bound_min[j] = lo[j] * t[4]; x->bound_max[j] = hi[j] * t[4]; }
        if (slot < 4) for (unsigned e = 0; e < C3_WZX_CAMERA_ENTRIES && e < C3_BATTLE3D_ENTRIES; ++e)
            for (unsigned k = 0; k < 4; ++k) x->timing[e][k] = (int32_t)s->timing[slot][e][k];
    }
}

static void camera_sequence(C3BattleGeneralStage *s, const WzxSequence *q, unsigned kind, unsigned id, unsigned owner)
{
    struct C3BattleWzxLayer *w = s->wzx; char error[160];
    if (!w->camera_ok || w->command_phase) return;
    camera_scene(s);
    /* `present` picks idle candidates; a sequence's owner may still be in its ball. */
    w->scene.actors[slot_actor(owner)].present = 1;
    C3WzxCameraSequence seq = {q->pack.flags, q->pack.part_sel, q->pack.entry, kind, id,
                               q->pack.camera_at ? q->pack.bytes + q->pack.camera_at : NULL, q->pack.camera_count};
    if (c3_wzx_camera_begin_sequence(&w->camera, &w->scene, slot_actor(owner), &seq, &s->camera, error, sizeof error)) w->sequence_camera = 1;
    else if (s->trace) {
        const C3WzxCameraActor *x = &w->scene.actors[slot_actor(owner)];
        fprintf(s->trace, "wzx_camera_refused name=%s reason=%s present=%u pos=%.2f,%.2f,%.2f yaw=%.2f min=%.2f,%.2f,%.2f max=%.2f,%.2f,%.2f\n",
            q->name, error, x->present, (double)x->position[0], (double)x->position[1], (double)x->position[2], (double)x->yaw,
            (double)x->bound_min[0], (double)x->bound_min[1], (double)x->bound_min[2],
            (double)x->bound_max[0], (double)x->bound_max[1], (double)x->bound_max[2]);
        fflush(s->trace);
    }
}

static void camera_step(C3BattleGeneralStage *s, uint32_t ms)
{
    struct C3BattleWzxLayer *w = s->wzx; char error[160];
    if (!w) return;
    /* The base camera's offset animation loops at 0.5 frames per tick for
     * the whole battle; each command phase resumes it where it is. */
    if (w->home_ok) { w->home_units += (uint64_t)ms * 60u; c3_wzx_home_camera_sample(&w->home_camera, w->home_units, w->home_camera.scale[3], &w->home); }
    if (!w->camera_ok) { s->camera = w->home; return; }
    int running = 0;
    for (unsigned i = 0; i < WZX_PLAYERS; ++i) running |= w->runs[i].active;
    if (w->sequence_camera && !running) { c3_wzx_camera_end(&w->camera); w->sequence_camera = 0; c3_wzx_camera_idle_reset(&w->camera, w->command_phase); }
    /* The move viewer has no idle cuts: between loops its reset camera holds. */
    if (s->viewer) w->camera.idle_disabled = 1;
    camera_scene(s);
    if (!c3_wzx_camera_step(&w->camera, &w->scene, ms, error, sizeof error)) {
        if (s->trace) { fprintf(s->trace, "wzx_camera_failed reason=%s\n", error); fflush(s->trace); }
        w->camera_ok = 0; s->camera = w->home; return;
    }
    s->camera = !w->command_phase && c3_wzx_camera_active(&w->camera) ? w->camera.camera : w->home;
}

/* Start a prepared sequence on an owner; the owner's clip comes from the
 * sequence's PKX entry, delayed by the player's motion delay. */
static WzxRun *wzx_begin_id(C3BattleGeneralStage *s, const char *name, unsigned kind, unsigned owner, unsigned target, unsigned id)
{
    struct C3BattleWzxLayer *w = s->wzx; char error[160];
    if (!w || !name || owner >= 6) return NULL;
    WzxSequence *q = NULL;
    for (unsigned i = 0; i < w->sequence_count; ++i) if (!strcmp(w->sequences[i].name, name)) q = &w->sequences[i];
    if (!q) return NULL;
    wzx_stage = s;
    /* wazaSequenceStart: one sequence per owner; what still plays there stops. */
    for (unsigned i = 0; i < WZX_PLAYERS; ++i) if (w->runs[i].active && w->runs[i].owner == owner) {
        WzxRun *old = &w->runs[i];
        c3_wzx_player_stop(&old->player); old->active = 0; w->started += old->player.started; w->skipped += old->player.skipped;
        if (s->part_run == old) s->part_run = NULL;
        if (s->trace) { fprintf(s->trace, "wzx_replaced name=%s owner=%u ticks=%ld\n", old->sequence->name, owner, (long)old->player.time); fflush(s->trace); }
    }
    WzxRun *r = NULL;
    for (unsigned i = 0; i < WZX_PLAYERS; ++i) if (!w->runs[i].active) { r = &w->runs[i]; break; }
    if (!r) return NULL;
    memset(r, 0, sizeof *r);
    r->sequence = q; r->owner = owner; r->target = target; r->kind = (uint8_t)kind; r->drive_node = -1;
    r->special = (uint16_t)(kind == 4 && id >= 0x1000 ? id & 0xFFF : 0);
    int32_t timing[16] = {0};
    unsigned entry = q->pack.entry < C3_BATTLE3D_ENTRIES ? q->pack.entry : 0;
    for (unsigned k = 0; k < 4; ++k) timing[k] = (int32_t)s->timing[owner][entry][k];
    C3WzxBackend backend = wzx_backend; backend.user = r;
    wzx_stage = s;
    /* wazaSequenceStart starts the camera before the first update, which
     * may already hide the owner (a ball's open sequence). */
    camera_sequence(s, q, kind == 3 && id >= 0x1000 ? 4 : kind, id & 0xFFF, owner);
    if (!c3_wzx_player_begin(&r->player, &q->pack, kind, timing, &backend, error, sizeof error)) return NULL;
    r->active = 1;
    int m = model_for_slot(s, owner);
    /* Pokemon play the sequence's entry; of the trainers only the
     * partner's cut-in (special 0xA0 in the hero's place) does. */
    if (m >= 0 && (owner < 4 || (owner == 4 && s->cutin_active)) && s->entry_clip[owner][entry] != C3_BATTLE3D_NO_CLIP && s->entry_clip[owner][entry] < s->models[m].clip_count) {
        s->clips[m] = s->entry_clip[owner][entry];
        s->clocks[m] = -(float)r->player.motion_delay / 60.f; s->hold[m] = 0;
    }
    if (s->trace) { fprintf(s->trace, "wzx_begin name=%s kind=%u owner=%u entry=%u nodes=%lu delay=%ld end=%ld damage=%ld\n", name, kind, owner, entry,
        (unsigned long)q->pack.node_count, (long)r->player.motion_delay, (long)c3_wzx_player_mark(&r->player, C3_WZX_TIME_END),
        (long)c3_wzx_player_mark(&r->player, C3_WZX_TIME_DAMAGE)); fflush(s->trace); }
    return r;
}

#define wzx_begin(s, name, kind, owner, target) wzx_begin_id(s, name, kind, owner, target, s->wzx_id)

/* A battle special on a Pokemon; `then` (0: none) follows when it ends,
 * with `voice` (a cry) at its start. */
static WzxRun *wzx_special(C3BattleGeneralStage *s, uint16_t special, unsigned owner, uint16_t then, uint16_t voice)
{
    struct C3BattleWzxLayer *w = s->wzx;
    if (!w || owner >= 6) return NULL;
    const char *name = c3_wzx_index_special(&w->index, special);
    s->wzx_id = 0x1000u | special;
    WzxRun *r = name ? wzx_begin(s, name, 4, owner, owner) : NULL;
    const char *next = then ? c3_wzx_index_special(&w->index, then) : NULL;
    if (r && next) { snprintf(w->follow, sizeof w->follow, "%s", next); w->follow_owner = owner; w->follow_voice = voice; w->follow_special = then; w->follow_pending = 1; }
    return r;
}

static void wzx_step(C3BattleGeneralStage *s, uint32_t ms)
{
    struct C3BattleWzxLayer *w = s->wzx;
    if (!w) return;
    wzx_stage = s;
    for (unsigned i = 0; i < WZX_PLAYERS; ++i) {
        WzxRun *r = &w->runs[i];
        if (!r->active) continue;
        r->units += (uint64_t)ms * 60u;
        uint32_t ticks = (uint32_t)(r->units / 1000u); r->units -= (uint64_t)ticks * 1000u;
        if (!c3_wzx_player_step(&r->player, ticks)) {
            r->active = 0;
            w->started += r->player.started; w->skipped += r->player.skipped;
            if (s->trace) { fprintf(s->trace, "wzx_end name=%s owner=%u ticks=%ld started=%lu skipped=%lu\n", r->sequence->name, r->owner,
                (long)r->player.time, (unsigned long)r->player.started, (unsigned long)r->player.skipped); fflush(s->trace); }
        }
    }
    if (w->follow_pending) {
        int busy = 0;
        for (unsigned i = 0; i < WZX_PLAYERS; ++i) busy |= w->runs[i].active && w->runs[i].owner == w->follow_owner;
        if (!busy) {
            char error[160];
            w->follow_pending = 0;
            if (w->follow_voice) { s->sound_owner = (int)w->follow_owner; (void)sound(s, w->follow_voice, error, sizeof error); s->sound_owner = -1; }
            s->wzx_id = 0x1000u | w->follow_special;
            if (wzx_begin(s, w->follow, 4, w->follow_owner, w->follow_owner)) s->wzx_attack_wait = 1;
        }
    }
    camera_step(s, ms);
    wzx_effect_frame(s);
}

static int wzx_running(const C3BattleGeneralStage *s, unsigned kind)
{
    if (kind == 3 && s->wzx && s->wzx->follow_pending) return 1;
    if (!s->wzx) return 0;
    for (unsigned i = 0; i < WZX_PLAYERS; ++i) if (s->wzx->runs[i].active && (!kind || s->wzx->runs[i].kind == kind)) return 1;
    return 0;
}

/* A damage sequence (kind 2) still playing on the position. */
static int wzx_hit_running(const C3BattleGeneralStage *s, unsigned owner)
{
    if (!s->wzx) return 0;
    for (unsigned i = 0; i < WZX_PLAYERS; ++i)
        if (s->wzx->runs[i].active && s->wzx->runs[i].kind == 2 && s->wzx->runs[i].owner == owner) return 1;
    return 0;
}

/* Script op 0C at a fainted target: what plays on it ends at its end mark. */
static void wzx_owner_down(C3BattleGeneralStage *s, unsigned owner)
{
    if (s->wzx) for (unsigned i = 0; i < WZX_PLAYERS; ++i) if (s->wzx->runs[i].active && s->wzx->runs[i].owner == owner) s->wzx->runs[i].player.down = 1;
}

/* fightOutPokemonFreeAllSequenceWaza (fn_801DA83C on the Pokemon's model):
 * every sequence still running on the owner stops (a knocked-out target's
 * damage sequence, whose tail plays on behind the HP gate). */
static void wzx_free_owner(C3BattleGeneralStage *s, unsigned owner)
{
    struct C3BattleWzxLayer *w = s->wzx;
    if (!w) return;
    wzx_stage = s;
    for (unsigned i = 0; i < WZX_PLAYERS; ++i) {
        WzxRun *r = &w->runs[i];
        if (!r->active || r->owner != owner) continue;
        c3_wzx_player_stop(&r->player); r->active = 0;
        w->started += r->player.started; w->skipped += r->player.skipped;
        if (s->part_run == r) s->part_run = NULL;
        if (s->trace) { fprintf(s->trace, "wzx_freed name=%s owner=%u ticks=%ld\n", r->sequence->name, r->owner, (long)r->player.time); fflush(s->trace); }
    }
    if (w->follow_pending && w->follow_owner == owner) w->follow_pending = 0; /* its chained special goes too */
}

static int wzx_model_visible(const C3BattleGeneralStage *s, uint32_t model)
{
    if (!s->wzx) return 0;
    for (unsigned i = 0; i < WZX_PLAYERS; ++i) {
        const WzxRun *r = &s->wzx->runs[i];
        if (!r->active) continue;
        for (uint32_t k = 0; k < r->sequence->pack.node_count; ++k)
            if (r->node_live[k] && r->sequence->node_model[k] == (int32_t)model) return 1;
    }
    return 0;
}

/* Every live launch in its own renderer slot (1..WZX_SYSTEMS), in world
 * source units like the damage effect. */
static int wzx_bind_systems(const C3BattleGeneralStage *s)
{
    static const float world[12] = {.1f,0,0,0,0,.1f,0,0,0,0,.1f,0};
    for (unsigned k = 0; k < WZX_SYSTEMS && k + 1 < C3_STAGE_MAX_PARTICLE_SYSTEMS; ++k) {
        const C3ParticleSystem *sys = s->wzx && s->wzx->system_used[k] ? &s->wzx->systems[k] : NULL;
        if (!c3_stage_renderer_particles_set(k + 1, sys, sys ? world : NULL) && sys) return 0;
    }
    return 1;
}
