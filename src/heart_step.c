#include "colosseum3ds/heart_step.h"
#include "colosseum3ds/heart_gauge.h"
#include "colosseum3ds/inventory.h"
#include "colosseum3ds/relive.h"
#include "colosseum3ds/shadow_moves.h"
#include <string.h>

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

/* PokemonBios offsets of the save record. */
enum { SPECIES = 0x00, PERSONALITY = 0x04, CONDITION = 0x64, ITEM = 0x88, HP = 0x8A, EGG = 0xCB, EXPERIENCE = 0x5C, LEVEL = 0x60, MOVES = 0x78,
       SHADOW_ID = 0xD8, DP = 0xDC };
enum { LEARN_ROWS = 20, LEARN_AT = 0xBA, GROWTH_ROW = 404, GROWTH_GROUPS = 6 };

static void daycare_rows(C3HeartTables *t, const C3PdaAssets *a, const C3GameState *state)
{
    uint8_t r[0x138];size_t n;
    t->daycare_species = 0;
    if (!state || !c3_game_state_daycare_occupied(state) || !c3_game_state_daycare_pokemon(state, r) || !be16(r)) return;
    const uint8_t *species = c3_pda_entry(a, 15, be16(r), &n);
    if (!species || n != sizeof t->species_row) return;
    const uint8_t *growth = c3_pda_entry(a, 9, 0, &n);
    if (!growth || n != sizeof t->growth) return;
    memcpy(t->species_row, species, sizeof t->species_row);
    memcpy(t->growth, growth, sizeof t->growth);
    for (unsigned i = 0; i < LEARN_ROWS; ++i) {
        unsigned move = be16(species + LEARN_AT + i * 4 + 2);
        const uint8_t *row = move ? c3_pda_entry(a, 10, move, &n) : NULL;
        t->learn_pp[i] = row && n == 56 ? row[1] : 0;
    }
    t->daycare_species = be16(r);
}

int c3_heart_tables_from_pda(C3HeartTables *t, const C3PdaAssets *a, const C3GameState *state)
{
    size_t n;
    if (!t || !a) return 0;
    memset(t, 0, sizeof *t);
    for (unsigned i = 0; i < 25; ++i) {
        const uint8_t *row = c3_pda_entry(a, 17, i, &n);
        if (!row || n != 40) return 0;
        memcpy(t->nature[i], row, 40);
    }
    const uint8_t *rates = c3_pda_entry(a, 18, 0, &n);
    if (!rates || n != sizeof t->rates) return 0;
    memcpy(t->rates, rates, sizeof t->rates);
    const uint8_t *filter = c3_pda_entry(a, 18, 1, &n);
    if (!filter || n < sizeof t->filter) return 0;
    memcpy(t->filter, filter, sizeof t->filter);
    t->nature_count = 25; t->rate_count = C3_HEART_RATE_ROWS; t->filter_count = 6;
    const uint8_t *friends = c3_pda_entry(a, 18, 2, &n);
    if (friends && n >= sizeof t->friend_row) memcpy(t->friend_row, friends, sizeof t->friend_row);
    for (unsigned id = 1; id < 548 && !t->soothe_bell; ++id) {
        const uint8_t *item = c3_pda_entry(a, 7, id, &n);
        if (item && n == 40 && be16(item + 10) == 0x1B) t->soothe_bell = (uint16_t)id;
    }
    daycare_rows(t, a, state);
    return 1;
}

int c3_heart_add_form(uint8_t r[0x138], const C3HeartTables *t, unsigned filter)
{
    unsigned kake, waru;
    if (!r || !t || !c3_shadow_record_is_shadow(r)) return 0;
    unsigned nature = be32(r + PERSONALITY) % 25u;
    if (nature >= t->nature_count) return 0; /* pokemonSeikakuDataBiosGetPtr NULL */
    /* pokemonDpFilterDataBiosGetValue(NULL) is 0: the gauge still goes
     * through the float round trip. */
    float delta = filter < t->filter_count ? (float)t->filter[filter] : 0.0f;
    if (!c3_heart_rate(t->nature[nature], t->rates, t->rate_count, filter, &kake, &waru)) return 0;
    int32_t before = c3_shadow_record_dp(r), after = c3_heart_dp_apply(before, delta, kake, waru);
    put32(r + DP, (uint32_t)after);
    return after != before;
}

unsigned c3_heart_walk(C3HeartWalk *w, float distance)
{
    unsigned steps = 0;
    if (!w || !(distance > 0.0f)) return 0;
    w->accumulated += distance;
    while (w->accumulated >= C3_HEART_STEP_UNITS) {
        ++steps;
        w->accumulated -= C3_HEART_STEP_UNITS;
    }
    return steps;
}

/* The Shadow data ID the step uses: 0 when unset or its purify flag
 * (the Shadow table's +0x14, fn_801EEC74) is set. */
static unsigned active_shadow(const C3GameState *state, const uint8_t *r)
{
    unsigned id = be16(r + SHADOW_ID);uint32_t purified = 0, flag = c3_relive_purify_flag((uint16_t)id);
    if (id && flag && c3_game_state_get_flag(state, flag, &purified) && purified) return 0;
    return id;
}

/* The counter half shared by the party and the Day Care: 1 counted, 2
 * the counter rolled over and filter `filter` was applied. */
static int tick(C3GameState *state, const C3HeartTables *t, uint8_t *r, unsigned id, unsigned filter, int *dropped)
{
    uint16_t steps = 0;
    *dropped = 0;
    if (!c3_game_state_shadow_steps(state, id, &steps)) return 0;
    if (steps >= 0x100u) {
        *dropped = c3_heart_add_form(r, t, filter);
        return c3_game_state_set_shadow_steps(state, id, 0) ? 2 : 0;
    }
    return c3_game_state_set_shadow_steps(state, id, (uint16_t)(steps + 1u)) ? 1 : 0;
}

/* pokemonGetLevelFromExp over the cached experience table. */
static unsigned level_from_experience(const C3HeartTables *t, uint32_t experience)
{
    unsigned group = t->species_row[0], level;
    if (group >= GROWTH_GROUPS) return 0;
    const uint8_t *row = t->growth + group * GROWTH_ROW;
    for (level = 1; level < 101; ++level)
        if (be32(row + level * 4) > experience) break;
    return level - 1;
}

/* pokemonOboeWaza(p, level, 1, &counter = 0) -> pokemonSetWazaStatus. */
static uint16_t learn_level_move(uint8_t *r, const C3HeartTables *t, unsigned level)
{
    unsigned i, move = 0, pp = 0;
    for (i = 0; i < LEARN_ROWS; ++i) {
        const uint8_t *e = t->species_row + LEARN_AT + i * 4;
        if (e[0] == level) { move = be16(e + 2); pp = t->learn_pp[i]; break; }
    }
    if (!move) return 0;
    for (i = 0; i < 4; ++i) { /* pokemonSearchWazaDataId over valid slots */
        unsigned known = be16(r + MOVES + i * 4);
        if (known && known != 0x163u && known == move) return 0;
    }
    for (i = 0; i < 4; ++i) { /* the first slot pokemonWazaCheckValid refuses */
        unsigned known = be16(r + MOVES + i * 4);
        if (!known || known == 0x163u) break;
    }
    if (i == 4) { /* replace = 1: slots 1..3 move up, the move takes slot 3 */
        memmove(r + MOVES, r + MOVES + 4, 12);
        i = 3;
    }
    uint8_t *m = r + MOVES + i * 4;
    put16(m, move); m[2] = (uint8_t)pp; m[3] = 0;
    return (uint16_t)move;
}

static int daycare_step(C3GameState *state, const C3HeartTables *t, C3HeartStepReport *out)
{
    uint8_t r[0x138];
    if (!c3_game_state_daycare_pokemon(state, r)) return 0;
    unsigned id = active_shadow(state, r);
    if (id) {
        if (!c3_shadow_record_dp(r)) return 1;
        int dropped, ticked = tick(state, t, r, id, C3_HEART_DAYCARE, &dropped);
        if (!ticked) return 0;
        out->daycare |= ticked == 1 ? 1u : 0u;
        if (dropped) { out->daycare |= 2u; return c3_game_state_set_daycare_pokemon(state, r); }
        return 1;
    }
    if (r[LEVEL] >= 100) return 1;
    if (!be16(r + SPECIES) || be16(r + SPECIES) != t->daycare_species) { out->daycare |= 16u; return 1; }
    uint32_t experience = be32(r + EXPERIENCE);
    if (experience < 0xFFFFFFFFu) ++experience;
    put32(r + EXPERIENCE, experience);
    unsigned level = level_from_experience(t, experience);
    if (!level || t->nature_count < 25 ||
        !c3_inventory_recalculate_rows(r, t->species_row, t->nature[be32(r + PERSONALITY) % 25u], t->rates, level)) {
        out->daycare |= 16u; return 1;
    }
    out->daycare |= 4u;
    out->daycare_move = learn_level_move(r, t, level);
    if (out->daycare_move) out->daycare |= 8u;
    return c3_game_state_set_daycare_pokemon(state, r);
}

int c3_heart_step(C3GameState *state, const C3HeartTables *t, C3HeartStepReport *report)
{
    C3HeartStepReport out;memset(&out, 0, sizeof out);
    if (!state || !t) return 0;
    for (unsigned i = 0; i < 6; ++i) {
        uint8_t r[0x138];
        if (!c3_game_state_pokemon(state, i, r) || !be16(r + SPECIES)) continue; /* pokemonCheckValid */
        unsigned id = active_shadow(state, r);
        if (!id || !be32(r + DP)) continue;
        int dropped, ticked = tick(state, t, r, id, C3_HEART_WALK, &dropped);
        if (!ticked) return 0;
        if (ticked == 1) out.counted |= (uint8_t)(1u << i);
        if (dropped) {
            if (!c3_game_state_set_pokemon(state, i, r)) return 0;
            out.dropped |= (uint8_t)(1u << i);
        }
    }
    uint32_t on = 0, progress = 0;
    int counting = c3_game_state_get_flag(state, 0xD0, &on) && on;
    if (counting) {
        if (!c3_game_state_get_flag(state, 0xD1, &progress)) return 0;
        progress &= 0xFFFFu;
        if (progress < 10000u) ++progress;
        if (!c3_game_state_set_flag(state, 0xD1, progress)) return 0;
    }
    if (c3_game_state_daycare_occupied(state)) {
        if (!daycare_step(state, t, &out)) return 0;
        if (counting && !c3_game_state_set_daycare_steps(state, (uint16_t)progress)) return 0;
    }
    if (report) *report = out;
    return 1;
}

/* pokemonCheckValid: a species, and not marked as an illegal one. */
static int valid_member(const C3GameState *state, unsigned slot, uint8_t *r)
{
    return c3_game_state_pokemon(state, slot, r) && be16(r + SPECIES) && r[0xCD] != 1;
}
static int change_friendship(C3GameState *state, const C3HeartTables *t, uint8_t *r, unsigned filter)
{
    const uint8_t *body = c3_game_state_body(state, NULL);
    if (!body || be16(r) == 0x19C || r[EGG] == 1) return 0; /* an Egg */
    return c3_inventory_friendship(r, t->soothe_bell && be16(r + ITEM) == t->soothe_bell, t->friend_row[filter], body);
}

int c3_walk_poison(C3GameState *state, const C3HeartTables *t, C3WalkCounters *walk, C3WalkPoison *out)
{
    C3WalkPoison p = {0, 0, 0};
    if (out) *out = p;
    if (!state || !t || !walk) return 0;
    if (++walk->poison < 4) return 1;
    walk->poison = 0;
    for (unsigned i = 0; i < 6; ++i) {
        uint8_t r[0x138];
        if (!valid_member(state, i, r)) continue;
        unsigned hp = be16(r + HP), id = be16(r + CONDITION);
        if (!hp) continue;
        if (id == 3 || id == 4) {
            put16(r + HP, --hp);
            p.hurt |= (uint8_t)(1u << i);
            if (!hp) { p.fainted |= (uint8_t)(1u << i); (void)change_friendship(state, t, r, 7); }
            if (!c3_game_state_set_pokemon(state, i, r)) return 0;
        }
        if (hp) ++p.living;
    }
    if (out) *out = p;
    return 1;
}

int c3_walk_friendship(C3GameState *state, const C3HeartTables *t, C3WalkCounters *walk)
{
    if (!state || !t || !walk) return 0;
    if (++walk->friendship < 0x100) return 1;
    walk->friendship = 0;
    for (unsigned i = 0; i < 6; ++i) {
        uint8_t r[0x138];
        if (!valid_member(state, i, r) || be16(r) == 0x19C || r[EGG] == 1 || !be16(r + HP)) continue;
        if (c3_game_state_random16(state) & 1) continue;
        if (change_friendship(state, t, r, 5) && !c3_game_state_set_pokemon(state, i, r)) return 0;
    }
    return 1;
}

float c3_walk_poison_glow(float seconds)
{
    float t = seconds / C3_WALK_POISON_GLOW;
    if (!(t >= 0.0f) || t >= 1.0f) return 0.0f;
    if (t < 0.5f) return t < 0.25f ? 4.0f * t : 1.0f;
    return 1.0f - 2.0f * (t - 0.5f);
}

float c3_walk_poison_glow_next(float seconds, float delta)
{
    if (!(seconds >= 0.0f)) return -1.0f;
    seconds += delta > 0.05f ? 0.05f : delta > 0.0f ? delta : 0.0f;
    return seconds >= C3_WALK_POISON_GLOW ? -1.0f : seconds;
}
