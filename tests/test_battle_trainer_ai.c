#define C3_FIXTURE_MOVES 358 /* Water Sport (346), "????" (0x165) */
#include "colosseum3ds/battle_general.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The original trainer AI in the general battle (fn_802342CC, fn_8023A308,
 * fn_8023A740, fightTrainerAiGetFightPokemonIrekaeModosuValue) on a
 * synthetic version-3 pack (no original data): two AI rows (0 random target
 * and move, 1 scored), the AI value codes the scorer reads, and the
 * opponent trainer row's AI id (+6). */

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #x, error); exit(1); } } while (0)
static char error[256];
#include "battle_pack_fixture.h"

enum { AI_ROWS = 2, CODES = 0x225, PARTS = 3 };

/* ai_id: the opponent's AI row; singles: one Pokemon a side; switch_pct: row 1's +7. */
static uint8_t *make_ai_pack(unsigned ai_id, int singles, unsigned switch_pct, size_t *size)
{
    size_t n; uint8_t *base = make_pack(2, 50, &n);
    size_t extra = 4 + 4 + AI_ROWS * 40 + 4 + CODES * 4 + 4 + 4 + 2 /* empty nature and filter sections */ + 4 + PARTS * 12;
    uint8_t *b = calloc(1, n + extra);
    memcpy(b, base, n); free(base);
    uint8_t *r = b + g32(b + 124);
    p16(r + 128 + 6, ai_id);
    if (singles) r[122] = 1;
    uint8_t *s = b + n;
    p32(s, 0); s += 4;                          /* no side-0 trainers */
    p32(s, AI_ROWS); s += 4;
    uint8_t *row0 = s, *row1 = s + 40;
    row0[0xE] = 1; row0[0x11] = 1; row0[0x12] = 1; row0[0x13] = 1; row0[0xB] = 1; row0[0x20] = row0[0x22] = 9;
    row1[7] = (uint8_t)switch_pct; row1[0xE] = 1; row1[0x13] = 1; row1[0xB] = 1; row1[0x20] = row1[0x22] = 9;
    s += AI_ROWS * 40;
    p32(s, CODES); s += 4;
    static const struct { unsigned code; int value; } codes[] = {
        {6, 20}, {7, -30}, {0x3D, -200}, {0x3E, 20}, {0x40, -100}, {0x44, 15}, {0x46, 20}, {0x47, 20},
        {0x21, 50}, {0x23, -60}, {0x1D2, 10}, {0x1D3, -50}, {0x199, 10}, {0x19A, 20}, {0x19B, 30}, {0x214, 30},
        {0x174, 10}, {0x175, 20}, {0x176, 20}, {0x177, -5}, {0x178, -20}, {0x55, 5}, {0x126, 10}, {0x127, -10},
        {0x197, 20}, {0x198, 10}, {0x1CB, 20},
        {0x1AC, 20}, {0x1AD, 5}, {0x1AE, 10}, {0x1AF, 15}, {0x1C4, 15}, {0x1C5, 10}, {0x1C6, 5},
        {0x1A9, 20}, {0x1AA, 10}, {0x1AB, -30},
        {0x210, 30}, {0x211, 10}, {0x212, -30}, {0x213, -30}, {0x1D4, 10}, {0x1D5, 5}, {0x1D6, 2}, {0x147, 20}, {0x179, 10}, {0x17A, -10},
        {0x107, 10}, {0x108, 20}, {0x109, -10}, {0x10A, 20}, {0x10B, 10}, {0x10C, -10},
        {0x17C, 10}, {0x17D, 20}, {0x17E, -10}, {0x17F, -20}, {0x160, 20}, {0x161, 20},
        {0x58, 10}, {0x59, 10}, {0x5A, -5}, {0xF6, 50}, {0xF7, 5}, {0xF9, -30}, {0xFA, -5}, {0x1D0, 50}, {0x1D1, -10}, {0x1E0, 10}, {0x1E1, -10}, {0x166, 20},
        {0x56, 20}, {0x57, -5}, {0x135, 10}, {0x143, 10}, {0x162, 10}, {0x163, 10}, {0x164, 10}, {0x165, 10}, {0x223, 5}, {0x45, 5},
        {0x5B, 30}, {0x5C, 30}, {0x5D, 30}, {0x5E, 7}, {0x1C7, 10}, {0x1C8, 5}, {0x1C9, 10}, {0x1CA, -5}};
    for (unsigned i = 0; i < sizeof codes / sizeof codes[0]; ++i) p32(s + codes[i].code * 4, (uint32_t)codes[i].value);
    s += CODES * 4 + 4 + 4 + 2;
    p32(s, PARTS); s += 4;                      /* parts: 0 all zero, 1 plain, 2 with likes */
    memset(s + 12, 0x80, 24); s[12] = s[24] = 0; s[24 + 1] = 255; s[24 + 2] = 0; s[24 + 3] = 200; s[24 + 11] = 255;
    p32(b + 4, 3); p32(b + 8, (uint32_t)(n + extra));
    c3_save_codec_sha1(b + 72, b + 128, n + extra - 128);
    *size = n + extra;
    return b;
}

static C3BattlePack pack;
static void load(unsigned ai_id, int singles, unsigned switch_pct)
{
    size_t n; uint8_t *bytes = make_ai_pack(ai_id, singles, switch_pct, &n);
    c3_battle_pack_free(&pack);
    CHECK(c3_battle_pack_decode(&pack, bytes, n, error) && pack.ai_count == AI_ROWS && pack.ai_value_count == CODES && pack.part_count == PARTS);
    free(bytes);
}

/* As the story's trainers: refusals on, a stage sum of 44 raised, 39 lowered. */
static void load_switch(unsigned pct)
{
    load(1, 1, pct); uint8_t *row = pack.bytes + pack.ai_at + 40; row[0x15] = 1; row[0xF] = 44; row[0x10] = 39;
}

/* Moves: 1 TACKLE (Normal, 40), 3 a Fire hit (40), 4 a Normal 200-power hit. */
static void moves(void)
{
    uint8_t *m = pack.bytes + 128 + 4 * 56;
    m[1] = 10; m[2] = 0; m[3] = 0; m[4] = 100; p16(m + 22, 200);
}

static uint16_t foe_move(const C3GeneralBattle *b)
{
    for (uint32_t i = 0; i < b->event_count; ++i)
        if (b->events[i].kind == C3_GB_EVENT_MOVE && b->events[i].actor >= 2) return b->events[i].move;
    return 0;
}

/* #120, round 118: what the original's fightTrainerAiWazaValue* functions
 * give a move. One code at a time: the whole table is 0 but for it, so the
 * user (position 2) picks the move always (1) or never (-1) when the code
 * counts, and as often as not (0) when it does not. The other move, IDLE,
 * scores code 0x55 (Metronome's), 0 unless `idle`. Hero 0 is the only foe
 * out, with a reserve; 3 is the partner, whose one move is IDLE. */
enum { IDLE = 6, HELP = 270 };
typedef struct Rated { uint16_t id, effect; uint8_t chance; uint16_t power; } Rated;
static C3GeneralBattle rb;
static C3GeneralMon *rx, *ro, *ry, *rz;
static uint8_t *rrow;
static int dull;   /* FOE's species of no type any weather likes */
static void rate_row(unsigned id, unsigned effect, unsigned chance, unsigned power)
{ uint8_t *m = pack.bytes + 128 + id * 56; memset(m, 0, 56); m[1] = 10; m[4] = 100; m[5] = (uint8_t)chance; p16(m + 22, power); p16(m + 26, effect); }
static void rate_code(unsigned code, int value) { p32(pack.bytes + pack.ai_value_at + code * 4, (uint32_t)value); }
static void rate_speed(unsigned species, unsigned speed) { p16(pack.bytes + 128 + C3_FIXTURE_MOVES * 56 + species * 284 + 0x8E, speed); }
static int rate(Rated m, unsigned code, int value, void (*set)(void), int idle)
{
    unsigned picks = 0; uint8_t party[6][0x138];
    enum { SEEDS = 20 };
    for (uint32_t seed = 0; seed < SEEDS; ++seed) {
        load(1, 0, 0);
        rrow = pack.bytes + pack.ai_at + 40; rrow[5] = rrow[0xC] = 1;
        for (unsigned k = 0; k < CODES; ++k) rate_code(k, 0);
        rate_code(0x55, idle); rate_code(code, value);
        rate_row(IDLE, 83, 0, 0); rate_row(m.id, m.effect, m.chance, m.power); if (m.id != HELP) rate_row(HELP, 176, 0, 0);
        rate_speed(1, 50); rate_speed(2, 50);
        if (dull) pack.bytes[128 + C3_FIXTURE_MOVES * 56 + 2 * 284 + 0x30] = pack.bytes[128 + C3_FIXTURE_MOVES * 56 + 2 * 284 + 0x31] = 6;
        make_party(party, 1, 50, 3, 0);
        CHECK(c3_general_battle_begin(&rb, &pack, 0, party, seed, error));
        rx = &rb.party[1][rb.active[1][0]]; ro = &rb.party[1][rb.active[1][1]]; ry = &rb.party[0][rb.active[0][0]]; rz = &rb.party[0][rb.active[0][1]];
        C3GeneralMon *all[4] = {rx, ro, ry, rz};
        for (unsigned k = 0; k < 4; ++k) { all[k]->hp = all[k]->max_hp = all[k]->stats[0] = 400; all[k]->fresh = 0; all[k]->ability = 0; all[k]->held_item = 0;
            all[k]->types[0] = all[k]->types[1] = 6; memset(all[k]->moves, 0, sizeof all[k]->moves); all[k]->moves[0] = IDLE; all[k]->pp[0] = 10; }
        rz->hp = 0; rx->stats[5] = 50; ro->stats[5] = 200;
        rx->moves[1] = m.id; rx->pp[1] = 10;
        if (set) set();
        C3GeneralCommand c; CHECK(c3_general_battle_choose(&rb, &pack, 2, &c) == 1 && c.kind == 0 && c.slot < 2);
        picks += c.slot == 1;
    }
    return picks == SEEDS ? 1 : picks ? 0 : -1;
}
/* The hero's second one is out too; the first is worth more (0x39). */
static void both_up(void) { rz->hp = 400; ry->level = 100; rate_code(0x39, 100); }
#define SET(name, ...) static void name(void) { __VA_ARGS__; }
SET(set_help, ro->moves[0] = HELP) SET(set_help_late, ro->moves[0] = HELP; ro->stats[5] = 1)
SET(set_fast, rate_speed(2, 51)) SET(set_slow, rate_speed(2, 49)) SET(set_quick_only, rx->stats[5] = 900)
SET(set_y_frozen, ry->status = C3_GB_FREEZE) SET(set_y_par, ry->status = C3_GB_PARALYSIS) SET(set_y_poison, ry->status = C3_GB_POISON) SET(set_y_conf, ry->confusion = 3)
SET(set_y_asleep, ry->status = C3_GB_SLEEP; ry->status_turns = 3) SET(set_y_waking, ry->status = C3_GB_SLEEP; ry->status_turns = 1)
SET(set_y_early, ry->status = C3_GB_SLEEP; ry->status_turns = 2; ry->ability = 0x30)
SET(set_bench_frozen, rb.party[0][2].status = C3_GB_FREEZE) SET(set_bench_asleep, rb.party[0][2].status = C3_GB_SLEEP; rb.info.terrain = 1) SET(set_own_frozen, ro->status = C3_GB_FREEZE)
SET(set_y_eva, ry->stages[6] = 1) SET(set_y_eva_seen, ry->stages[6] = 1; ry->identified = 1) SET(set_x_acc, rx->stages[5] = -1)
SET(set_y_acc2, ry->stages[5] = -2) SET(set_y_acc1, ry->stages[5] = -1) SET(set_y_acc6, ry->stages[5] = -6)
SET(set_x_atk6, rx->stages[0] = 6) SET(set_x_atk5, rx->stages[0] = 5) SET(set_x_def6, rx->stages[1] = 6)
SET(set_y_ooze, ry->ability = 0x40) SET(set_y_inner, ry->ability = 0x27) SET(set_y_dust, ry->ability = 0x13) SET(set_y_sticky, ry->ability = 0x3C)
SET(set_y_limber, ry->ability = 0x07) SET(set_y_veil, ry->ability = 0x29) SET(set_y_magma, ry->ability = 0x28) SET(set_y_smoke, ry->ability = 0x49)
SET(set_x_truant, rx->ability = 0x36) SET(set_x_tempo, rx->ability = 0x14)
SET(set_x_fresh, rx->fresh = 1) SET(set_y_shuckle, ry->species = 213)
SET(set_x_low, rx->hp = 20) SET(set_y_half, ry->hp = 200) SET(set_y_low, ry->hp = 199)
SET(set_x_herb, rx->held_item = 180) SET(set_x_persim, rx->held_item = 140) SET(set_x_lum, rx->held_item = 141) SET(set_x_nolum, rx->held_item = 141; rx->knocked_off = 1)
SET(set_x_curled, rx->curled = 1) SET(set_x_locked, rx->locked_by = 1)
SET(set_sun, rb.weather = 1; rb.weather_turns = 5) SET(set_rain, rb.weather = 2; rb.weather_turns = 5) SET(set_sand, rb.weather = 3; rb.weather_turns = 5) SET(set_hail, rb.weather = 4; rb.weather_turns = 5)
SET(set_sun_nine, rb.weather = 1; rb.weather_turns = 5; ry->ability = 0x0D)
SET(set_steal, rb.info.hero_steals = 0; ry->held_item = 141) SET(set_story, rb.info.hero_steals = 1; ry->held_item = 141) SET(set_steal_full, rb.info.hero_steals = 0; ry->held_item = 141; rx->held_item = 1) SET(set_steal_enigma, rb.info.hero_steals = 0; ry->held_item = 175)
SET(set_y_reflect, rb.screens[0][0] = 3) SET(set_y_light, rb.screens[0][1] = 3) SET(set_x_reflect, rb.screens[1][0] = 3; rrow[0x15] = 1) SET(set_x_light, rb.screens[1][1] = 3; rrow[0x15] = 1)
SET(set_x_reflect_blind, rb.screens[1][0] = 3) SET(set_hit, rrow[0x15] = 1)
SET(set_alone, rb.party[0][2].hp = 0) SET(set_y_mean, ry->trapped_by = 3) SET(set_y_rooted, ry->rooted = 1) SET(set_tag, ro->ability = 0x17) SET(set_own_tag, both_up(); rz->ability = 0x17)
SET(set_trap, ro->ability = 0x47) SET(set_trap_fly, ro->ability = 0x47; ry->types[1] = 2) SET(set_trap_lev, ro->ability = 0x47; ry->ability = 0x1A)
SET(set_magnet, rx->ability = 0x2A; ry->types[0] = 8) SET(set_magnet_not, rx->ability = 0x2A) SET(set_magnet_mate, both_up(); rz->ability = 0x2A; ry->types[0] = 8; rz->types[0] = 8)
SET(set_y_brick, ry->carried = 280) SET(set_spa, p16(pack.bytes + 128 + C3_FIXTURE_MOVES * 56 + 284 + 0x86, 40); p16(pack.bytes + 128 + C3_FIXTURE_MOVES * 56 + 284 + 0x8A, 41))
SET(set_atk, p16(pack.bytes + 128 + C3_FIXTURE_MOVES * 56 + 284 + 0x86, 41); p16(pack.bytes + 128 + C3_FIXTURE_MOVES * 56 + 284 + 0x8A, 40))
SET(set_even, p16(pack.bytes + 128 + C3_FIXTURE_MOVES * 56 + 284 + 0x86, 41); p16(pack.bytes + 128 + C3_FIXTURE_MOVES * 56 + 284 + 0x8A, 41))
SET(set_o_attack, rate_row(5, 0, 0, 40); ro->moves[0] = 5) SET(set_o_attack_late, rate_row(5, 0, 0, 40); ro->moves[0] = 5; ro->stats[5] = 1) SET(set_o_late, ro->stats[5] = 1)
SET(set_o_tired, ro->recharge = 1) SET(set_o_loaf, ro->loafing = 1) SET(set_o_asleep, ro->status = C3_GB_SLEEP; ro->status_turns = 3) SET(set_o_waking, ro->status = C3_GB_SLEEP; ro->status_turns = 1)
SET(set_o_gone, ro->hp = 0) SET(set_o_gone_hit, ro->hp = 0; rrow[0x15] = 1) SET(set_o_helped, ro->helping = 1; rrow[0x15] = 1)
SET(set_o_ghost, ro->types[0] = ro->types[1] = 7; p16(pack.bytes + pack.types_at + 8 + 14, 0x43)) SET(set_o_resist, ro->types[0] = ro->types[1] = 8; p16(pack.bytes + pack.types_at + 8 + 16, 0x42))
SET(set_o_protect, rate_row(182, 111, 0, 0); ro->moves[0] = 182) SET(set_o_protect_late, rate_row(182, 111, 0, 0); ro->moves[0] = 182; ro->stats[5] = 1) SET(set_o_detect, rate_row(197, 111, 0, 0); ro->moves[0] = 197)
SET(set_o_endure, rate_row(203, 116, 0, 0); ro->moves[0] = 203) SET(set_o_nopp, rate_row(182, 111, 0, 0); ro->moves[1] = 182; ro->pp[1] = 0) SET(set_o_did, ro->carried = 197) SET(set_o_weak, ro->hp = 5)
SET(set_o_rest, rate_row(156, 37, 0, 0); ro->moves[1] = 156; ro->pp[1] = 5)
SET(set_y_gust, rate_row(16, 149, 0, 40); ry->moves[1] = 16) SET(set_y_quake, rate_row(89, 147, 0, 100); ry->moves[1] = 89) SET(set_y_surf, rate_row(57, 0, 0, 95); ry->moves[1] = 57) SET(set_y_lock, rate_row(170, 94, 0, 0); ry->moves[1] = 170)
SET(set_y_magnitude, rate_row(222, 126, 0, 1); ry->moves[1] = 222)
SET(set_long_ill, rb.info.terrain = 1; ry->status = C3_GB_POISON) SET(set_z_gust, rate_row(16, 149, 0, 40); rz->moves[1] = 16) SET(set_off, rrow[0x13] = 0)
SET(set_two, both_up()) SET(set_foe_fast, rate_speed(1, 51)) SET(set_y_spe6, ry->stages[4] = -6)
SET(set_grass, rb.info.terrain = 0) SET(set_long, rb.info.terrain = 1) SET(set_sandy, rb.info.terrain = 2) SET(set_rock, rb.info.terrain = 3) SET(set_deep, rb.info.terrain = 4) SET(set_pond, rb.info.terrain = 5) SET(set_hill, rb.info.terrain = 6) SET(set_cave, rb.info.terrain = 7; rate_speed(2, 51)) SET(set_house, rb.info.terrain = 8)
static void (*ill_then)(void); static char ill_what; static int ill_own;
static void set_ill(void)
{
    C3GeneralMon *m = ill_own ? rx : ry; if (ill_then) ill_then();
    switch (ill_what) {
    case 'p': m->status = C3_GB_POISON; break; case 't': m->status = C3_GB_TOXIC; break; case 'b': m->status = C3_GB_BURN; break;
    case 'l': m->status = C3_GB_PARALYSIS; break; case 'z': m->status = C3_GB_FREEZE; break; case 's': m->seeded_by = 1; break;
    case 'u': m->cursed = 1; break; case 'c': m->confusion = 3; break; case 'a': m->love = 1; break; case 'g': m->perish = 3; break; default: m->yawn = 2; }
}
static void set_ill_blind(void) { set_ill(); rrow[5] = 0; }
static uint8_t safe_ability; static int safe_stat;
static void set_safe(void) { ry->ability = safe_ability; }
static void set_safe_unknown(void) { ry->ability = safe_ability; rrow[0xC] = 0; }
static void set_lowest(void) { ry->stages[safe_stat] = -6; }
static void set_low5(void) { ry->stages[safe_stat] = -5; }
static void set_blind_poison(void) { ry->status = C3_GB_POISON; rrow[5] = 0; }
static int rate_fail(const char *what, unsigned i, unsigned code, int got, int want)
{ if (got != want) fprintf(stderr, "rating %s %u code %03x: %d, not %d\n", what, i, code, got, want); return got != want; }

static void check_ratings(void)
{
    unsigned bad = 0;
    {   /* Side effects: worth, Helping Hand, a stage at its lowest, a target
         * safe from it. share: the chance over the code. */
        static const struct { Rated m; int share, stat, others; uint16_t worth, boost, lowest, safe; uint8_t by[4], not_by; } cases[] = {
            {{40, 2, 100, 15}, 1, -1, 1, 0x113, 0x114, 0, 0x115, {0x11, 0x13}, 0x28}, {{41, 77, 100, 25}, 1, -1, 1, 0x113, 0x114, 0, 0x115, {0x11, 0x13}, 0x28},
            {{53, 4, 100, 95}, 1, -1, 1, 0xE7, 0xE8, 0, 0xEA, {0x29}, 0x13}, {{58, 5, 100, 95}, 1, -1, 1, 0x100, 0x101, 0, 0x103, {0x28, 0x13}, 0x29},
            {{85, 6, 100, 95}, 1, -1, 1, 0x104, 0x105, 0, 0x106, {0x07, 0x13}, 0x29}, {{87, 152, 100, 120}, 1, -1, 1, 0x104, 0x105, 0, 0x106, {0x07, 0x13}, 0x29},
            {{305, 202, 100, 50}, 0, -1, 1, 0x11A, 0x11B, 0, 0x11C, {0x11, 0x13}, 0x29}, {{342, 209, 100, 50}, 0, -1, 1, 0x117, 0x118, 0, 0x119, {0x11, 0x13}, 0x29},
            {{299, 200, 100, 85}, 0, -1, 1, 0xFC, 0xFD, 0, 0xFF, {0x29, 0x13}, 0x28}, {{93, 76, 100, 50}, 1, -1, 0, 0xE3, 0xE4, 0, 0xE6, {0x13, 0x14}, 0x1D},
            {{62, 68, 100, 65}, 0, 0, 0, 0xBF, 0xC0, 0xC1, 0xC2, {0x1D, 0x13, 0x49, 0x34}, 0x33}, {{51, 69, 100, 40}, 1, 1, 0, 0xC3, 0xC4, 0xC5, 0xC6, {0x1D, 0x13, 0x49}, 0x34},
            {{61, 70, 100, 65}, 1, 4, 0, 0xC7, 0xC8, 0xCA, 0xCB, {0x1D, 0x13, 0x49}, 0x34}, {{296, 71, 100, 70}, 0, 2, 0, 0xD3, 0xD4, 0xD5, 0xD6, {0x1D, 0x13, 0x49}, 0x34},
            {{94, 72, 100, 90}, 1, 3, 0, 0xD7, 0xD8, 0xD9, 0xDA, {0x1D, 0x13, 0x49}, 0x34}, {{190, 73, 100, 65}, 1, 5, 0, 0xDB, 0xDC, 0xDD, 0xDE, {0x1D, 0x13, 0x49, 0x33}, 0x34}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const Rated m = cases[i].m; const int up = cases[i].share ? 1 : 50, down = cases[i].share ? -1 : -50; safe_stat = cases[i].stat < 0 ? 0 : cases[i].stat;
            bad += rate_fail("side", i, cases[i].worth, rate(m, cases[i].worth, up, NULL, 0), 1);
            bad += rate_fail("side", i, cases[i].boost, rate(m, cases[i].boost, 30, set_help, 0), 1);
            bad += rate_fail("side unhelped", i, cases[i].boost, rate(m, cases[i].boost, 30, NULL, 0), 0);
            for (unsigned k = 0; k < 4 && cases[i].by[k]; ++k) { safe_ability = cases[i].by[k];
                bad += rate_fail("side safe", i, cases[i].safe, rate(m, cases[i].safe, down, set_safe, 0), -1);
                if (!k) bad += rate_fail("side unknown", i, cases[i].safe, rate(m, cases[i].safe, down, set_safe_unknown, 0), 0); }
            safe_ability = cases[i].not_by; bad += rate_fail("side not safe", i, cases[i].safe, rate(m, cases[i].safe, down, set_safe, 0), 0);
            bad += rate_fail("side ill", i, cases[i].safe, rate(m, cases[i].safe, down, set_y_poison, 0), cases[i].others ? -1 : 0);
            if (cases[i].others) bad += rate_fail("side ill unseen", i, cases[i].safe, rate(m, cases[i].safe, down, set_blind_poison, 0), 0);
            if (cases[i].lowest) { bad += rate_fail("side lowest", i, cases[i].lowest, rate(m, cases[i].lowest, down, set_lowest, 0), -1);
                bad += rate_fail("side low", i, cases[i].lowest, rate(m, cases[i].lowest, down, set_low5, 0), 0); }
        }
        /* The division: 30% over 5 is 6, over -5 is -6; 10 over 3 is 3. */
        static const struct { uint8_t chance; int by, idle, want; } parts[] = {{30, 5, 5, 1}, {30, 5, 6, 0}, {30, 5, 7, -1}, {30, -5, -7, 1}, {30, -5, -6, 0}, {30, -5, -5, -1}, {10, 3, 2, 1}, {10, 3, 3, 0}, {10, 3, 4, -1}};
        for (unsigned i = 0; i < sizeof parts / sizeof *parts; ++i) bad += rate_fail("part", i, 0x104, rate((Rated){85, 6, parts[i].chance, 95}, 0x104, parts[i].by, NULL, parts[i].idle), parts[i].want);
    }
    {   /* Troubles that keep the target from acting, or make it wish to leave;
         * and the flier's own. Unseen without AI +5. */
        static const struct { Rated m; const char *which; uint16_t code; void (*then)(void); int own; } cases[] = {
            {{44, 31, 30, 60}, "ptbsulcag", 0xB1, set_fast, 0}, {{23, 150, 30, 65}, "ptbsulcag", 0xB1, set_fast, 0}, {{239, 146, 20, 40}, "ptbsulcag", 0xB1, set_fast, 0},
            {{20, 42, 0, 15}, "ptbscaug", 0xA0, NULL, 0}, {{83, 42, 0, 15}, "ptbscaugz", 0xEC, NULL, 0}, {{228, 128, 0, 40}, "ptbscaugy", 0x139, NULL, 0},
            {{19, 155, 0, 70}, "ptblcaugs", 0x69, NULL, 0}, {{19, 155, 0, 70}, "ptblcaugs", 0x73, NULL, 1}, {{340, 155, 30, 85}, "ptblcaugs", 0x7E, NULL, 0}, {{340, 155, 30, 85}, "ptblcaugs", 0x89, NULL, 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) { ill_then = cases[i].then; ill_own = cases[i].own;
            for (unsigned k = 0; cases[i].which[k]; ++k) { ill_what = cases[i].which[k];
                bad += rate_fail("ill", i, cases[i].code + k, rate(cases[i].m, cases[i].code + k, 10, set_ill, 0), 1);
                bad += rate_fail("well", i, cases[i].code + k, rate(cases[i].m, cases[i].code + k, 10, cases[i].then, 0), 0);
                if (k % 3 == 0) bad += rate_fail("ill unseen", i, cases[i].code + k, rate(cases[i].m, cases[i].code + k, 10, set_ill_blind, 0), 0); } }
    }
    {   /* The rest: a value given (1), or not (0), after `set`. */
        const Rated tackle = {1, 0, 0, 40}, slash = {163, 43, 0, 70}, quick = {98, 103, 0, 40}, swift = {129, 17, 0, 60}, absorb = {71, 3, 0, 20}, bite = {44, 31, 100, 60}, fake = {252, 158, 0, 40},
            toss = {69, 87, 0, 1}, fang = {162, 40, 0, 1}, claw = {232, 139, 100, 50}, wing = {211, 138, 10, 70}, tri = {161, 36, 20, 80}, beam = {63, 80, 0, 150}, heat = {315, 204, 0, 140},
            power = {276, 182, 0, 120}, boostb = {354, 204, 0, 140}, thrash = {37, 27, 0, 90}, roll = {205, 117, 0, 30}, solar = {76, 151, 0, 120}, ball = {311, 203, 0, 50}, thief = {168, 105, 100, 40}, brick = {280, 186, 0, 75},
            wrap = {35, 42, 0, 15}, spin = {83, 42, 0, 15}, pursuit = {228, 128, 0, 40}, fly = {19, 155, 0, 70}, dig = {91, 155, 0, 60}, dive = {291, 155, 0, 60}, bounce = {340, 155, 30, 85},
            quake = {89, 147, 0, 100}, magnitude = {222, 126, 0, 1}, boom = {153, 7, 0, 250}, uproar = {253, 159, 0, 50}, light = {113, 35, 0, 0}, reflect = {115, 65, 0, 0}, help = {HELP, 176, 0, 0},
            icy = {196, 70, 100, 55}, tomb = {317, 70, 80, 50}, slap = {189, 73, 100, 20}, secret = {290, 197, 100, 70}, wind = {13, 39, 0, 80}, skull = {130, 145, 0, 100}, sky = {143, 75, 0, 140}, ancient = {246, 140, 10, 60},
            wheel = {172, 125, 10, 60}, dream = {138, 8, 0, 100}, burn = {53, 4, 100, 95}, ice = {58, 5, 100, 95}, kick = {299, 200, 10, 85}, tail = {342, 209, 10, 50}, slow = {61, 70, 100, 65}, psy = {93, 76, 100, 50}, blow = {165, 48, 0, 50}, gust = {16, 149, 0, 40}, sleepy = {95, 1, 0, 0};
        const struct { Rated m; uint16_t code; void (*set)(void); int want; } cases[] = {
            {tackle, 0x4D, set_help, 1}, {tackle, 0x4D, NULL, 0}, {tackle, 0x4D, set_help_late, 0}, {gust, 0x4D, set_help, 1},
            {slash, 0x51, NULL, 1}, {slash, 0x51, set_off, 0}, {slash, 0x52, set_help, 1}, {slash, 0x52, NULL, 0}, {quick, 0x53, NULL, 1}, {quick, 0x54, set_help, 1}, {quick, 0x54, NULL, 0},
            {ancient, 0x133, NULL, 1}, {ancient, 0x134, set_help, 1}, {ancient, 0x134, NULL, 0}, {wind, 0x5F, NULL, 1}, {wind, 0x60, NULL, 1}, {skull, 0x61, NULL, 1}, {skull, 0x62, NULL, 1},
            {sky, 0xBB, set_fast, 1}, {sky, 0xBB, NULL, 0}, {sky, 0xBC, NULL, 1}, {wheel, 0xF8, set_help, 1}, {wheel, 0xF8, NULL, 0}, {dream, 0x224, set_help, 1}, {dream, 0x224, NULL, 0},
            {swift, 0x4E, set_y_eva, 1}, {swift, 0x4E, set_y_eva_seen, 0}, {swift, 0x4E, NULL, 0}, {swift, 0x4F, set_x_acc, 1}, {swift, 0x4F, NULL, 0}, {swift, 0x50, set_help, 1}, {swift, 0x50, NULL, 0},
            {absorb, 0x64, set_help, 1}, {absorb, 0x64, NULL, 0}, {absorb, 0x65, set_y_ooze, 1}, {absorb, 0x65, NULL, 0},
            {bite, 0xBA, set_help, 1}, {bite, 0xBA, NULL, 0}, {fake, 0xBD, set_x_fresh, 1}, {fake, 0xBD, NULL, 0}, {fake, 0xBE, set_y_inner, 1}, {fake, 0xBE, set_y_dust, 1}, {fake, 0xBE, NULL, 0},
            {fake, 0x3D, set_hit, 1}, {fake, 0x3D, set_x_fresh, 0},
            {toss, 0x220, set_y_shuckle, 1}, {toss, 0x220, NULL, 0}, {fang, 0x18F, set_y_half, 1}, {fang, 0x18F, set_y_low, 0}, {claw, 0x132, set_x_atk5, 0}, {wing, 0x12F, NULL, 1}, {wing, 0x130, set_x_def6, 1}, {wing, 0x130, NULL, 0},
            {tri, 0x11D, NULL, 1}, {tri, 0x11E, set_y_poison, 1}, {tri, 0x11E, NULL, 0}, {tri, 0x11F, set_y_dust, 1}, {tri, 0x11F, set_y_limber, 1}, {tri, 0x11F, set_y_veil, 1}, {tri, 0x11F, set_y_magma, 1}, {tri, 0x11F, set_y_smoke, 0},
            {beam, 0x110, set_help, 1}, {beam, 0x110, NULL, 0}, {beam, 0x111, set_x_truant, 1}, {beam, 0x111, NULL, 0}, {beam, 0x112, NULL, 1},
            {heat, 0x128, set_x_herb, 1}, {heat, 0x128, NULL, 0}, {heat, 0x129, set_help, 1}, {heat, 0x129, NULL, 0}, {heat, 0x12A, NULL, 1}, {heat, 0x12B, set_y_frozen, 1}, {heat, 0x12B, NULL, 0}, {heat, 0x12E, NULL, 0},
            {power, 0x12C, set_x_herb, 1}, {power, 0x12C, NULL, 0}, {power, 0x12D, set_help, 1}, {power, 0x12D, NULL, 0}, {power, 0x12E, NULL, 1}, {boostb, 0x12E, NULL, 1}, {boostb, 0x12A, NULL, 0},
            {thrash, 0x66, set_x_tempo, 1}, {thrash, 0x66, NULL, 0}, {thrash, 0x67, set_x_persim, 1}, {thrash, 0x67, set_x_lum, 1}, {thrash, 0x67, set_x_nolum, 0}, {thrash, 0x67, NULL, 0}, {thrash, 0x68, NULL, 1},
            {roll, 0x9C, set_x_curled, 1}, {roll, 0x9C, NULL, 0}, {roll, 0x9E, NULL, 1},
            {solar, 0x120, set_sun, 1}, {solar, 0x120, set_rain, 0}, {solar, 0x120, set_sun_nine, 0}, {solar, 0x121, set_help, 1}, {solar, 0x121, NULL, 0}, {solar, 0x122, set_rain, 1}, {solar, 0x122, set_sand, 1}, {solar, 0x122, set_hail, 1}, {solar, 0x122, NULL, 0}, {solar, 0x122, set_sun, 0},
            {solar, 0x123, NULL, 1}, {solar, 0x123, set_sun, 0}, {solar, 0x123, set_rain, 0},
            {ball, 0x136, set_sun, 1}, {ball, 0x136, set_rain, 1}, {ball, 0x136, set_sand, 0}, {ball, 0x137, set_hail, 1}, {ball, 0x137, set_sand, 0}, {ball, 0x138, set_sand, 1}, {ball, 0x138, set_hail, 0}, {ball, 0x136, NULL, 0},
            {thief, 0x124, set_steal, 1}, {thief, 0x124, set_story, 0}, {thief, 0x124, set_steal_full, 0}, {thief, 0x124, set_steal_enigma, 0}, {thief, 0x124, NULL, 0}, {thief, 0x125, set_y_sticky, 1}, {thief, 0x125, NULL, 0},
            {brick, 0x221, set_y_reflect, 1}, {brick, 0x221, set_y_light, 1}, {brick, 0x221, set_x_reflect_blind, 0}, {brick, 0x222, set_help, 1}, {brick, 0x222, NULL, 0},
            {wrap, 0x9F, NULL, 1}, {wrap, 0x9F, set_alone, 0}, {wrap, 0x9F, set_y_mean, 0}, {wrap, 0xA8, set_alone, 1}, {wrap, 0xA8, set_y_mean, 1}, {wrap, 0xA8, set_y_rooted, 1}, {wrap, 0xA8, NULL, 0}, {wrap, 0xA8, set_tag, 1}, {wrap, 0xA8, set_own_tag, 0},
            {wrap, 0xA8, set_trap, 1}, {wrap, 0xA8, set_trap_fly, 0}, {wrap, 0xA8, set_trap_lev, 0}, {wrap, 0xA8, set_magnet, 1}, {wrap, 0xA8, set_magnet_not, 0}, {wrap, 0xA8, set_magnet_mate, 1},
            {spin, 0xEB, NULL, 1}, {spin, 0xEB, set_alone, 0}, {spin, 0xF5, set_alone, 1}, {spin, 0xF5, NULL, 0}, {spin, 0x9F, NULL, 0}, {pursuit, 0x142, set_alone, 1}, {pursuit, 0x142, NULL, 0},
            {fly, 0x72, set_fast, 1}, {fly, 0x72, NULL, 0}, {fly, 0x7C, set_y_gust, 1}, {fly, 0x7C, set_y_quake, 0}, {fly, 0x7C, set_y_lock, 1}, {fly, 0x7C, set_z_gust, 0}, {fly, 0x7C, NULL, 0}, {fly, 0x7D, set_x_locked, 1}, {fly, 0x7D, NULL, 0}, {fly, 0x88, NULL, 0},
            {dig, 0x7C, set_y_quake, 1}, {dig, 0x7C, set_y_magnitude, 0}, {dig, 0x7C, set_y_gust, 0}, {dive, 0x7C, set_y_surf, 1}, {dive, 0x7C, set_y_gust, 0}, {bounce, 0x87, set_fast, 1}, {bounce, 0x87, set_quick_only, 0}, {bounce, 0x88, NULL, 1}, {bounce, 0x92, set_y_gust, 1}, {bounce, 0x92, NULL, 0}, {bounce, 0x93, set_x_locked, 1}, {bounce, 0x93, NULL, 0}, {bounce, 0x72, set_fast, 0},
            {quake, 0xA9, set_o_ghost, 1}, {quake, 0xA9, NULL, 0}, {quake, 0xAA, set_o_resist, 1}, {quake, 0xAA, NULL, 0}, {quake, 0xAB, set_o_protect_late, 1}, {quake, 0xAB, set_o_endure, 1}, {quake, 0xAB, set_o_nopp, 0}, {quake, 0xAB, NULL, 0},
            {quake, 0xAC, set_o_protect, 1}, {quake, 0xAC, set_o_detect, 1}, {quake, 0xAC, set_o_endure, 1}, {quake, 0xAC, set_o_protect_late, 0}, {quake, 0xAD, set_help, 1}, {quake, 0xAD, NULL, 0}, {quake, 0xAE, set_o_did, 1}, {quake, 0xAE, NULL, 0}, {quake, 0xAF, set_o_weak, 1}, {quake, 0xAF, NULL, 0}, {quake, 0xAF, set_o_gone, 0}, {magnitude, 0xAD, set_help, 1},
            {boom, 0x94, set_o_ghost, 1}, {boom, 0x95, set_o_resist, 1}, {boom, 0x96, set_o_protect_late, 1}, {boom, 0x97, set_o_protect, 1}, {boom, 0x9A, set_o_did, 1}, {boom, 0x9B, set_o_weak, 1}, {boom, 0x9B, NULL, 0}, {boom, 0xAD, set_help, 0},
            {uproar, 0x1CC, set_o_asleep, 1}, {uproar, 0x1CC, set_o_waking, 0}, {uproar, 0x1CD, set_o_rest, 1}, {uproar, 0x1CD, NULL, 0}, {uproar, 0x1CE, set_y_asleep, 1}, {uproar, 0x1CE, set_y_waking, 0}, {uproar, 0x1CE, set_y_early, 0},
            {light, 0x21D, NULL, 1}, {light, 0x21D, set_x_light, 0}, {light, 0x21D, set_x_reflect, 1}, {light, 0x21E, set_spa, 1}, {light, 0x21E, set_atk, 0}, {light, 0x21E, set_even, 0}, {light, 0x21F, set_y_brick, 1}, {light, 0x21F, NULL, 0}, {light, 0x3D, set_x_light, 1}, {light, 0x3D, set_x_reflect, 0},
            {reflect, 0x21A, NULL, 1}, {reflect, 0x21A, set_x_reflect, 0}, {reflect, 0x21A, set_x_reflect_blind, 1}, {reflect, 0x21B, set_atk, 1}, {reflect, 0x21B, set_spa, 0}, {reflect, 0x21B, set_even, 0}, {reflect, 0x21C, set_y_brick, 1}, {reflect, 0x21C, NULL, 0}, {reflect, 0x3D, set_x_reflect, 1}, {reflect, 0x3D, set_x_light, 0},
            {help, 0x1B0, set_o_attack, 1}, {help, 0x1B0, NULL, 0}, {help, 0x1B0, set_o_attack_late, 0}, {help, 0x1B1, set_o_attack_late, 1}, {help, 0x1B1, NULL, 0}, {help, 0x1B2, NULL, 1}, {help, 0x1B2, set_o_attack, 0}, {help, 0x1B2, set_o_late, 0},
            {help, 0x1B3, set_o_tired, 1}, {help, 0x1B3, NULL, 0}, {help, 0x1B4, set_o_loaf, 1}, {help, 0x1B4, NULL, 0}, {help, 0x1B5, set_o_asleep, 1}, {help, 0x1B5, set_o_waking, 0}, {help, 0x3D, set_o_gone_hit, 1}, {help, 0x3D, set_o_gone, 0}, {help, 0x3D, set_o_helped, 1}, {help, 0x3D, set_hit, 0},
            {icy, 0xCF, set_foe_fast, 1}, {icy, 0xCF, NULL, 0}, {icy, 0xD0, set_two, 1}, {icy, 0xD0, NULL, 0}, {icy, 0xD1, set_fast, 1}, {icy, 0xD1, NULL, 0}, {icy, 0xD2, set_y_smoke, 1}, {icy, 0xD2, NULL, 0}, {icy, 0xCC, set_foe_fast, 0}, {icy, 0xCD, set_y_spe6, 0},
            {tomb, 0xCC, set_foe_fast, 1}, {tomb, 0xCC, NULL, 0}, {tomb, 0xCD, set_y_spe6, 1}, {tomb, 0xCD, NULL, 0}, {tomb, 0xCE, set_y_dust, 1}, {tomb, 0xCE, NULL, 0}, {tomb, 0xCF, set_foe_fast, 0},
            {slap, 0xDF, NULL, 1}, {slap, 0xE0, set_y_acc6, 1}, {slap, 0xE0, set_y_acc2, 0}, {slap, 0xE1, set_y_smoke, 1}, {slap, 0xE1, NULL, 0}, {slap, 0xE2, set_y_acc2, 1}, {slap, 0xE2, set_y_acc1, 0},
            {burn, 0xE9, set_y_frozen, 1}, {burn, 0xE9, NULL, 0}, {kick, 0xFB, NULL, 1}, {kick, 0xFE, set_y_frozen, 1}, {kick, 0xFE, NULL, 0}, {tail, 0x116, NULL, 1}, {slow, 0xC9, set_y_par, 1}, {slow, 0xC9, NULL, 0},
            {blow, 0x4D, set_help, 0}, {sleepy, 0x10D, NULL, 0}, {secret, 0x4D, set_help, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) bad += rate_fail("case", i, cases[i].code, rate(cases[i].m, cases[i].code, 50, cases[i].set, 0), cases[i].want);
        /* The chance over a code of 1: +100. */
        const struct { Rated m; uint16_t code; void (*set)(void); int want; } parts[] = {
            {bite, 0xB0, set_fast, 1}, {bite, 0xB0, NULL, 0}, {bite, 0xB0, set_slow, 0}, {bite, 0xB0, set_quick_only, 0}, {claw, 0x131, NULL, 1}, {claw, 0x132, set_x_atk6, 1}, {claw, 0x132, set_x_atk5, 0},
            {ice, 0x102, set_bench_frozen, 1}, {ice, 0x102, set_y_frozen, 0}, {ice, 0x102, set_own_frozen, 0}, {psy, 0xE5, set_y_conf, 1}, {psy, 0xE5, NULL, 0},
            {roll, 0x9D, NULL, 1}, {absorb, 0x63, set_x_low, 1}, {absorb, 0x63, NULL, 0},
            /* Secret Power by the terrain. */
            {secret, 0x113, set_grass, 1}, {secret, 0x10D, set_long, 1}, {secret, 0x10E, set_bench_asleep, 1}, {secret, 0x10E, set_long, 0}, {secret, 0xDB, set_sandy, 1}, {secret, 0xC3, set_rock, 1}, {secret, 0xC7, set_pond, 1}, {secret, 0xE3, set_hill, 1}, {secret, 0xB0, set_cave, 1}, {secret, 0x104, set_house, 1}, {secret, 0x104, set_grass, 0}, {secret, 0x10F, set_long_ill, 1}, {secret, 0x10F, set_long, 0},
            /* Moves of the same effects with functions of their own. */
            {{95, 1, 100, 0}, 0x10D, NULL, 0}, {{192, 6, 100, 100}, 0x104, NULL, 0}, {{223, 76, 100, 100}, 0xE3, NULL, 0}};
        for (unsigned i = 0; i < sizeof parts / sizeof *parts; ++i) bad += rate_fail("share", i, parts[i].code, rate(parts[i].m, parts[i].code, 1, parts[i].set, 0), parts[i].want);
        bad += rate_fail("deep", 0, 0xBF, rate(secret, 0xBF, 50, set_deep, 0), 1);
        /* Rollout: 100% of its HP over 20 is 5. */
        bad += rate_fail("roll", 0, 0x9D, rate(roll, 0x9D, 20, NULL, 4), 1) + rate_fail("roll", 1, 0x9D, rate(roll, 0x9D, 20, NULL, 5), 0);
        /* Icy Wind: once for each foe that outruns either of its side. */
        rate_code(0, 0); bad += rate_fail("icy", 0, 0xCF, rate(icy, 0xCF, 5, set_foe_fast, 5), 0);
    }
    CHECK(!bad);
}
static void set_endeavor(void) { rx->hp = 100; ry->hp = 399; }
static void set_two_fast(void) { rz->hp = 400; rate_speed(1, 51); }
static void set_leaving(void)
{   /* the partner's only move cannot touch either foe, so it is switched out */
    uint8_t *chart = pack.bytes + pack.types_at;
    rrow[7] = 100; rrow[0x15] = 1; rate_code(6, 20); rate_row(5, 0, 0, 40); ro->moves[0] = 5; ry->types[0] = ry->types[1] = 7; p16(chart + 8 + 14, 0x43); p16(chart + 10 * 44 + 8 + 14, 0x3f);
    pack.bytes[128 + IDLE * 56 + 2] = pack.bytes[128 + HELP * 56 + 2] = 10;
    CHECK(rb.party_count[1] >= 2); if (rb.party_count[1] < 3) { rb.party[1][2] = *ro; rb.party[1][2].status = 0; rb.party_count[1] = 3; }
    rb.party[1][2].hp = rb.party[1][2].max_hp;
}
static void check_ratings_more(void)
{
    unsigned bad = 0;
    /* Endeavor: 399 / 100 HP is 3, times the code. */
    bad += rate_fail("endeavor", 0, 0x180, rate((Rated){283, 189, 0, 1}, 0x180, 2, set_endeavor, 5), 1);
    bad += rate_fail("endeavor", 1, 0x180, rate((Rated){283, 189, 0, 1}, 0x180, 2, set_endeavor, 6), 0);
    bad += rate_fail("icy two", 0, 0xCF, rate((Rated){196, 70, 100, 55}, 0xCF, 5, set_two_fast, 9), 1);
    bad += rate_fail("icy two", 1, 0xCF, rate((Rated){196, 70, 100, 55}, 0xCF, 5, set_two_fast, 10), 0);
    bad += rate_fail("tomb two", 0, 0xCC, rate((Rated){317, 70, 80, 50}, 0xCC, 5, set_two_fast, 5), 0);
    bad += rate_fail("leaving", 0, 0x1B2, rate((Rated){HELP, 176, 0, 0}, 0x1B2, -50, set_leaving, 0), -1);
    CHECK(!bad);
}
/* #120, round 119: the status moves' values and refusals. */
#define BASE(species, off) (pack.bytes + 128 + C3_FIXTURE_MOVES * 56 + (species) * 284 + (off))
#define ROW(id) (pack.bytes + 128 + (id) * 56)
static unsigned st_stage; static int st_by; static uint8_t st_type, st_ability; static void (*hit_then)(void);
static void set_hits(void) { rrow[0x15] = 1; if (hit_then) hit_then(); }
SET(set_low, rrow[0xF] = 43) SET(set_risen, rrow[0xF] = 42)
SET(set_follow, rate_row(266, 172, 0, 0); ro->moves[2] = 266; ro->pp[2] = 5) SET(set_follow_nopp, rate_row(266, 172, 0, 0); ro->moves[2] = 266; ro->pp[2] = 0)
SET(set_follow_gone, rate_row(266, 172, 0, 0); ro->moves[2] = 266; ro->pp[2] = 5; ro->hp = 0) SET(set_follow_self, rate_row(266, 172, 0, 0); rx->moves[2] = 266; rx->pp[2] = 0; ry->moves[2] = 266; ry->pp[2] = 5)
SET(set_x_stage, rx->stages[st_stage] = (int8_t)st_by) SET(set_x_stage_low, rx->stages[st_stage] = (int8_t)st_by; rrow[0xF] = 50) SET(set_x_seen, rx->stages[6] = 2; rx->identified = 1)
SET(set_x_others, for (unsigned k = 0; k < 7; ++k) rx->stages[k] = k == st_stage ? 0 : 3) SET(set_y_stage, ry->stages[st_stage] = (int8_t)st_by)
SET(set_y_others, for (unsigned k = 0; k < 7; ++k) ry->stages[k] = k == st_stage ? 0 : -3)
SET(set_z_stage, rz->hp = 400; rz->stages[st_stage] = (int8_t)st_by) SET(set_z_stage_gone, rz->stages[st_stage] = (int8_t)st_by) SET(set_o_stage, ro->stages[st_stage] = (int8_t)st_by) SET(set_o_stage_gone, ro->hp = 0; ro->stages[st_stage] = (int8_t)st_by)
SET(set_y_seen, ry->stages[6] = 2; ry->identified = 1) SET(set_y_seen_blind, ry->stages[6] = 2; ry->identified = 1; rrow[5] = 0) SET(set_y_known, ry->identified = 1) SET(set_y_known_blind, ry->identified = 1; rrow[5] = 0)
SET(set_y_at4, ry->stages[6] = -2) SET(set_y_at5, ry->stages[6] = -1) SET(set_y_eva2, ry->stages[6] = 2)
/* Weather: a type or an ability on the bench, a species there, a foe out. */
SET(set_bench_type, rb.party[1][2] = *ro; rb.party_count[1] = 3; rb.party[1][2].species = 1; rb.party[1][2].hp = 1; BASE(1, 0)[0x30] = st_type)
SET(set_bench_type2, rb.party[1][2] = *ro; rb.party_count[1] = 3; rb.party[1][2].species = 1; rb.party[1][2].hp = 1; BASE(1, 0)[0x31] = st_type)
SET(set_bench_type_gone, rb.party[1][2] = *ro; rb.party_count[1] = 3; rb.party[1][2].species = 1; rb.party[1][2].hp = 0; BASE(1, 0)[0x30] = st_type)
SET(set_bench_type_blind, rrow[0xB] = 0; BASE(2, 0)[0x30] = st_type) SET(set_looks_type, ro->types[0] = st_type) SET(set_foe_type, BASE(1, 0)[0x30] = st_type)
SET(set_side_ability, ro->ability = st_ability) SET(set_side_ability_blind, ro->ability = st_ability; rrow[0xC] = 0) SET(set_side_own, ro->ability = 1; ro->own_ability = (uint8_t)(st_ability + 1)) SET(set_side_borrowed, ro->ability = st_ability; ro->own_ability = 2)
SET(set_castform, ro->species = 385) SET(set_castform_foe, ry->species = 385) SET(set_shedinja, ry->species = 303) SET(set_shedinja2, rz->hp = 400; rz->species = 303) SET(set_shedinja_gone, rz->species = 303)
static uint8_t st_sky; SET(set_sky, rb.weather = st_sky; rb.weather_turns = 5) SET(set_sky_nine, rb.weather = st_sky; rb.weather_turns = 5; ry->ability = 0x0D)
/* Species stats of the target. */
static unsigned st_a, st_d, st_sa, st_sd;
SET(set_base, p16(BASE(1, 0x86), st_a); p16(BASE(1, 0x88), st_d); p16(BASE(1, 0x8A), st_sa); p16(BASE(1, 0x8C), st_sd))
SET(set_y_fast, rate_speed(1, 51)) SET(set_o_slow, ro->species = 1; ry->species = 2; rate_speed(1, 49)) SET(set_o_slow_gone, ro->species = 1; ry->species = 2; rate_speed(1, 49); ro->hp = 0)
SET(set_x_slow, rx->species = 1; ry->species = 2; rate_speed(1, 49)) SET(set_y_two6, ry->stages[0] = ry->stages[1] = -6) SET(set_y_dull6, ry->stages[0] = ry->stages[2] = -6) SET(set_y_seen_low, ry->stages[6] = -4; ry->identified = 1)
SET(set_roll, rate_row(205, 117, 0, 30); rx->moves[2] = 205; rx->pp[2] = 0) SET(set_x_def2, rx->stages[1] = 2)
SET(set_y_psn_blind, ry->status = C3_GB_POISON; rrow[5] = 0)
SET(set_bench_sleep, rb.party[0][2].status = C3_GB_SLEEP) SET(set_bench_sleep_blind, rb.party[0][2].status = C3_GB_SLEEP; rrow[5] = 0) SET(set_bench_sleep_gone, rb.party[0][2].status = C3_GB_SLEEP; rb.party[0][2].hp = 0) SET(set_bench_par, rb.party[0][2].status = C3_GB_PARALYSIS)
SET(set_wobbuffet, ry->species = 202) SET(set_wynaut, ry->species = 360) SET(set_y_refreshed, ry->carried = 287) SET(set_y_chose_refresh, ry->last_move = 287)
SET(set_x_half, rx->hp = 200) SET(set_x_201, rx->hp = 201) SET(set_x_chesto, rx->held_item = 134) SET(set_x_ill, rx->status = C3_GB_POISON) SET(set_x_ill_blind, rx->status = C3_GB_POISON; rrow[5] = 0)
SET(set_rain_nine, rb.weather = 2; rb.weather_turns = 5; ry->ability = 0x0D) SET(set_rain_nine_blind, rb.weather = 2; rb.weather_turns = 5; ry->ability = 0x0D; rrow[0xC] = 0)
SET(set_did_hit, rate_speed(2, 51); ry->carried = 1) SET(set_did_hit_slow, ry->carried = 1) SET(set_did_status, rate_speed(2, 51); ry->carried = IDLE) SET(set_did_none, rate_speed(2, 51)) SET(set_did_first, rate_speed(2, 51); ry->last_move = 1)
SET(set_chose_status, rate_speed(2, 51); ry->last_move = IDLE) SET(set_chose_status_slow, ry->last_move = IDLE) SET(set_chose_hit, rate_speed(2, 51); ry->last_move = 1) SET(set_chose_dummy, rate_speed(2, 51); ry->last_move = 0x163) SET(set_chose_hidden, rate_speed(2, 51); ry->last_move = 0x165) SET(set_chose_nothing, rate_speed(2, 51); ry->last_move = 0xFFFF) SET(set_did_status2, rate_speed(2, 51); ry->carried = IDLE)
SET(set_y_tempo, ry->ability = 0x14) SET(set_y_tempo_blind, ry->ability = 0x14; rrow[0xC] = 0)
SET(set_y_ghost, ry->types[1] = 7) SET(set_y_ghost_blind, ry->types[1] = 7; rrow[0xB] = 0)
SET(set_did_growl, ry->carried = 2) SET(set_did_tickle, rate_row(321, 205, 0, 0); ry->carried = 321) SET(set_did_swords, rate_row(14, 50, 0, 0); ry->carried = 14) SET(set_did_icy, rate_row(196, 70, 100, 55); ry->carried = 196) SET(set_did_fall, rate_row(319, 62, 0, 0); ry->carried = 319) SET(set_did_dummy, rate_row(0x163, 18, 0, 0); ry->carried = 0x163) SET(set_did_hidden, rate_row(0x165, 18, 0, 0); ry->carried = 0x165)
SET(set_grass_par, rate_row(78, 67, 0, 0); rb.info.terrain = 0) SET(set_cave_fast, rate_row(247, 72, 100, 80); rb.info.terrain = 7) SET(set_rocks, rate_row(157, 31, 100, 75); rb.info.terrain = 6; rate_speed(2, 51))
/* For the refusals. */
SET(set_y_ability, ry->ability = st_ability) SET(set_y_ability_blind, ry->ability = st_ability; rrow[0xC] = 0) SET(set_y_type, ry->types[1] = st_type) SET(set_y_type1, ry->types[0] = st_type) SET(set_y_type_blind, ry->types[1] = st_type; rrow[0xB] = 0)
SET(set_y_par_blind, ry->status = C3_GB_PARALYSIS; rrow[5] = 0) SET(set_y_conf_blind, ry->confusion = 3; rrow[5] = 0)
SET(set_y_safe, rb.safeguard[0] = 3) SET(set_x_safe, rb.safeguard[1] = 3) SET(set_y_mist, rb.mist[0] = 3) SET(set_x_mist, rb.mist[1] = 3)
SET(set_uproar, ro->uproar = 2) SET(set_uproar_deaf, ro->uproar = 2; ry->ability = 0x2B) SET(set_uproar_deaf_blind, ro->uproar = 2; ry->ability = 0x2B; rrow[0xC] = 0) SET(set_uproar_blind, ro->uproar = 2; rrow[5] = 0) SET(set_uproar_gone, rz->uproar = 2) SET(set_uproar_tired, ro->uproar = 2; rx->hp = 9)
SET(set_y_up, ry->vanish = 1; rx->stats[5] = 300) SET(set_y_up_slow, ry->vanish = 1; ry->stats[5] = 300) SET(set_y_up_even, ry->vanish = 1; ry->stats[5] = 50) SET(set_y_up_blind, ry->vanish = 1; rx->stats[5] = 300; rrow[5] = 0) SET(set_y_up_locked, ry->vanish = 1; rx->stats[5] = 300; ry->locked_by = 3) SET(set_y_up_other, ry->vanish = 1; rx->stats[5] = 300; ry->locked_by = 4)
SET(set_y_down, ry->vanish = 2; rx->stats[5] = 300) SET(set_y_under, ry->vanish = 3; rx->stats[5] = 300)
SET(set_y_seeded, ry->seeded_by = 1) SET(set_y_seeded_blind, ry->seeded_by = 1; rrow[5] = 0)
SET(set_y_last, ry->last_move = IDLE) SET(set_y_last_nopp, ry->last_move = IDLE; ry->pp[0] = 0) SET(set_y_last_gone, ry->last_move = 1) SET(set_y_disabled, ry->last_move = IDLE; ry->disable_turns = 2; ry->disabled_move = 1) SET(set_y_disabled_blind, ry->last_move = IDLE; ry->disable_turns = 2; ry->disabled_move = 1; rrow[5] = 0)
SET(set_y_encored, ry->last_move = IDLE; ry->encore_turns = 2) SET(set_y_encored_blind, ry->last_move = IDLE; ry->encore_turns = 2; rrow[5] = 0) SET(set_y_last_up, ry->last_move = IDLE; set_y_up())
SET(set_y_struggled, ry->moves[1] = 165; ry->pp[1] = 5; ry->last_move = 165) SET(set_y_encore, ry->moves[1] = 227; ry->pp[1] = 5; ry->last_move = 227) SET(set_y_mirror, ry->moves[1] = 119; ry->pp[1] = 5; ry->last_move = 119)
SET(set_y_mean_blind, ry->trapped_by = 3; rrow[5] = 0)
SET(set_conf_atk, ry->confusion = 3; ry->stages[0] = 6) SET(set_conf_atk5, ry->confusion = 3; ry->stages[0] = 5) SET(set_atk6, ry->stages[0] = 6) SET(set_conf_atk_blind, ry->confusion = 3; ry->stages[0] = 6; rrow[5] = 0)
SET(set_conf_both, ry->confusion = 3; ry->stages[4] = 6; ry->stages[2] = 6) SET(set_conf_spa, ry->confusion = 3; ry->stages[2] = 6) SET(set_conf_spe, ry->confusion = 3; ry->stages[4] = 6) SET(set_conf_both_blind, ry->confusion = 3; ry->stages[4] = 6; ry->stages[2] = 6; rrow[5] = 0) SET(set_both6, ry->stages[4] = 6; ry->stages[2] = 6)
SET(set_pair, rx->gender = 0; ry->gender = 1) SET(set_same, rx->gender = ry->gender = 1) SET(set_x_none, rx->gender = 2; ry->gender = 1) SET(set_y_none, rx->gender = 0; ry->gender = 2) SET(set_pair_dull, set_pair(); ry->ability = 0x0C) SET(set_pair_love, set_pair(); ry->love = 1) SET(set_pair_love_blind, set_pair(); ry->love = 1; rrow[5] = 0) SET(set_pair_up, set_pair(); ry->vanish = 1; ry->stats[5] = 900)
SET(set_y_torment, ry->tormented = 1) SET(set_y_torment_blind, ry->tormented = 1; rrow[5] = 0) SET(set_y_taunt, ry->taunt = 2) SET(set_y_taunt_blind, ry->taunt = 2; rrow[5] = 0)
SET(set_y_rooted_blind, ry->rooted = 1; rrow[5] = 0) SET(set_x_pumped, rx->focus_energy = 1) SET(set_x_pumped_blind, rx->focus_energy = 1; rrow[5] = 0)
SET(set_x_399, rx->hp = 399) SET(set_x_asleep, rx->hp = 9; rx->status = C3_GB_SLEEP; rx->status_turns = 3) SET(set_x_asleep_blind, rx->hp = 9; rx->status = C3_GB_SLEEP; rx->status_turns = 3; rrow[5] = 0) SET(set_x_hurt, rx->hp = 9)
SET(set_y_first6, ry->stages[0] = -6) SET(set_y_second6, ry->stages[1] = -6) SET(set_y_two_down, ry->stages[0] = ry->stages[1] = -2) SET(set_fresh_up, rx->fresh = 1; set_y_up()) SET(set_fresh_ghost, rx->fresh = 1; ry->types[0] = ry->types[1] = 7) SET(set_y_all6, for (unsigned k = 0; k < 7; ++k) ry->stages[k] = -6)
static unsigned st_k1, st_k2; SET(set_x_max2, rx->stages[st_k1] = rx->stages[st_k2] = 6) SET(set_x_max_one, rx->stages[st_k1] = 6; rx->stages[st_k2] = 5) SET(set_x_max_two, rx->stages[st_k1] = 5; rx->stages[st_k2] = 6)
static uint16_t st_id; static uint8_t st_range;
SET(set_wide, ROW(st_id)[3] = st_range; rz->hp = 400; ry->ability = 0x1D) SET(set_narrow, set_wide(); both_up()) SET(set_narrow_other, set_wide(); both_up(); rz->level = 101) SET(set_wide_both, ROW(st_id)[3] = st_range; rz->hp = 400; ry->ability = rz->ability = 0x1D) SET(set_wide_gone, ROW(st_id)[3] = st_range; ry->ability = 0x1D)
SET(set_sound, ROW(st_id)[16] = 1; ry->ability = 0x2B) SET(set_sound_blind, ROW(st_id)[16] = 1; ry->ability = 0x2B; rrow[0xC] = 0) SET(set_quiet, ry->ability = 0x2B) SET(set_loud, ROW(st_id)[16] = 1)
SET(set_absorb, ROW(st_id)[2] = st_type; ry->ability = st_ability) SET(set_absorb_blind, ROW(st_id)[2] = st_type; ry->ability = st_ability; rrow[0xC] = 0) SET(set_absorb_frozen, ROW(st_id)[2] = st_type; ry->ability = st_ability; ry->status = C3_GB_FREEZE)
SET(set_ghost_move, ry->types[0] = ry->types[1] = 7) SET(set_nature_ghost, rate_row(129, 17, 0, 60); rb.info.terrain = 8; ry->types[0] = ry->types[1] = 7) SET(set_nature_par, rate_row(78, 67, 0, 0); rb.info.terrain = 0; ry->status = C3_GB_POISON) SET(set_nature_fine, rate_row(78, 67, 0, 0); rb.info.terrain = 0)
static unsigned st_fail(const char *what, unsigned i, Rated m, unsigned code, int value, void (*set)(void), int idle, int want)
{ return (unsigned)rate_fail(what, i, code, rate(m, code, value, set, idle), want); }
/* The move is refused (0x3D), AI +0x15 set. */
static unsigned st_no(const char *what, unsigned i, Rated m, void (*set)(void), int want)
{ hit_then = set; return (unsigned)rate_fail(what, i, 0x3D, rate(m, 0x3D, 50, set_hits, 0), want); }
static void check_statuses(void)
{
    unsigned bad = 0;
    static const struct { Rated m; uint8_t stage; uint16_t code; } rises[] = {
        {{14, 50, 0, 0}, 0, 0x1E4}, {{96, 10, 0, 0}, 0, 0x1E4}, {{106, 11, 0, 0}, 1, 0x1E8}, {{112, 51, 0, 0}, 1, 0x1E8}, {{97, 52, 0, 0}, 4, 0x1EC}, {{74, 13, 0, 0}, 2, 0x1F0}, {{294, 53, 0, 0}, 2, 0x1F0},
        {{133, 54, 0, 0}, 3, 0x1F4}, {{104, 16, 0, 0}, 6, 0x1F8}, {{107, 108, 0, 0}, 6, 0x1F8}, {{322, 206, 0, 0}, 3, 0x1FC}, {{339, 208, 0, 0}, 0, 0x200}, {{349, 212, 0, 0}, 4, 0x204}, {{347, 211, 0, 0}, 3, 0x208}};
    for (unsigned i = 0; i < sizeof rises / sizeof *rises; ++i) {
        const Rated m = rises[i].m; const unsigned c = rises[i].code; st_stage = rises[i].stage; st_by = 2;
        bad += st_fail("rise", i, m, c, 50, set_low, 0, 1) + st_fail("rise", i, m, c, 50, set_risen, 0, 0) + st_fail("rise", i, m, c + 2, 50, set_risen, 0, 1) + st_fail("rise", i, m, c + 2, 50, set_low, 0, 0);
        bad += st_fail("rise", i, m, c + 1, 50, set_follow, 0, 1) + st_fail("rise", i, m, c + 1, 50, set_follow_nopp, 0, 0) + st_fail("rise", i, m, c + 1, 50, set_follow_gone, 0, 0) + st_fail("rise", i, m, c + 1, 50, set_follow_self, 0, 0);
        bad += st_fail("rise", i, m, c + 3, 5, set_x_stage, 9, 1) + st_fail("rise", i, m, c + 3, 5, set_x_stage, 10, 0) + st_fail("rise", i, m, c + 3, 5, set_x_stage_low, 9, 1) + st_fail("rise", i, m, c + 3, 50, set_x_others, 0, 0);
        st_by = -2; bad += st_fail("fell", i, m, c + 3, 50, set_x_stage, 0, 0);
    }
    bad += st_fail("rise seen", 0, (Rated){104, 16, 0, 0}, 0x1FB, 50, set_x_seen, 0, 0);
    {   /* Defense Curl. */
        const Rated curl = {111, 156, 0, 0};
        bad += st_fail("curl", 0, curl, 0x20C, 50, set_low, 0, 1) + st_fail("curl", 1, curl, 0x20C, 50, set_risen, 0, 0) + st_fail("curl", 2, curl, 0x20E, 50, set_risen, 0, 1) + st_fail("curl", 3, curl, 0x20E, 50, set_low, 0, 0);
        bad += st_fail("curl", 4, curl, 0x20F, 5, set_x_def2, 9, 1) + st_fail("curl", 5, curl, 0x20F, 5, set_x_def2, 10, 0) + st_fail("curl", 6, curl, 0x20F, 50, NULL, 0, 0) + st_fail("curl", 7, curl, 0x20D, 50, set_roll, 0, 0);
        st_stage = 1; st_by = -2; bad += st_fail("curl", 8, curl, 0x20F, 50, set_x_stage, 0, 0);
        /* With one of them to use, that move must not win the choice: +50 on the curl alone. */
        for (unsigned i = 0; i < 2; ++i) for (uint32_t seed = 0; seed < 20; ++seed) {
            const uint16_t with = i ? 301 : 205; rate(curl, 0, 0, NULL, 0); rate_row(with, 117, 0, 30); rate_code(0x20D, 50); rx->moves[2] = with; rx->pp[2] = 5;
            C3GeneralCommand c; CHECK(c3_general_battle_choose(&rb, &pack, 2, &c) == 1 && c.slot == 1);
        }
    }
    static const struct { Rated m; uint8_t sky; uint16_t code; uint8_t types[3], by[2], harsh, not_type; } skies[] = {
        {{241, 137, 0, 0}, 1, 0x152, {10, 12, 10}, {0x22, 0x22}, 0, 11}, {{240, 136, 0, 0}, 2, 0x14E, {11, 11, 11}, {0x21, 0x2C}, 0, 10},
        {{201, 115, 0, 0}, 3, 0x15B, {5, 4, 8}, {0x08, 0x08}, 1, 15}, {{258, 164, 0, 0}, 4, 0x156, {15, 15, 15}, {0, 0}, 1, 5}};
    for (unsigned i = 0; i < 4; ++i) {
        const Rated m = skies[i].m; const unsigned c = skies[i].code, h = skies[i].harsh; st_sky = skies[i].sky;
        bad += st_fail("sky", i, m, c, 50, NULL, 0, 1) + st_fail("sky", i, m, c, 50, set_sky, 0, 0) + st_fail("sky", i, m, c, 50, set_sky_nine, 0, 0) + st_fail("sky up", i, m, c + 3 + h, 50, set_sky, 0, 1) + st_fail("sky up", i, m, c + 3 + h, 50, NULL, 0, 0);
        bad += st_fail("sky form", i, m, c + 2 + h, 50, set_castform, 0, 1) + st_fail("sky form", i, m, c + 2 + h, 50, set_castform_foe, 0, 0);
        if (!h) bad += st_fail("sky no bug", i, m, c + 2, 50, set_shedinja, 0, 0);
        if (h) bad += st_fail("sky bug", i, m, c + 2, 50, set_shedinja, 0, 1) + st_fail("sky bug", i, m, c + 2, 50, set_shedinja2, 0, 1) + st_fail("sky bug", i, m, c + 2, 50, set_shedinja_gone, 0, 0) + st_fail("sky bug", i, m, c + 2, 50, NULL, 0, 0);
        bad += st_no("sky no", i, m, set_sky, 1) + st_no("sky no", i, m, NULL, 0) + st_no("sky no", i, m, set_sky_nine, 1);
        st_sky = (uint8_t)(skies[i].sky % 4 + 1); bad += st_no("sky other", i, m, set_sky, 0) + st_fail("sky other", i, m, c, 50, set_sky, 0, 1);
    }
    /* FOE itself is a Fire type: out of the way. */
    dull = 1;
    for (unsigned i = 0; i < 4; ++i) {
        const Rated m = skies[i].m; const unsigned c = skies[i].code + 1;
        for (unsigned k = 0; k < 3; ++k) { st_type = skies[i].types[k];
            bad += st_fail("sky type", i * 3 + k, m, c, 50, set_bench_type, 0, 1) + st_fail("sky type2", i * 3 + k, m, c, 50, set_bench_type2, 0, 1) + st_fail("sky type gone", i, m, c, 50, set_bench_type_gone, 0, 0) + st_fail("sky type blind", i, m, c, 50, set_bench_type_blind, 0, 0)
                 + st_fail("sky looks", i, m, c, 50, set_looks_type, 0, 0) + st_fail("sky foe", i, m, c, 50, set_foe_type, 0, 0); }
        st_type = skies[i].not_type; bad += st_fail("sky not", i, m, c, 50, set_bench_type, 0, 0);
        for (unsigned k = 0; k < 2 && skies[i].by[k]; ++k) { st_ability = skies[i].by[k];
            bad += st_fail("sky ability", i * 2 + k, m, c, 50, set_side_ability, 0, 1) + st_fail("sky ability blind", i, m, c, 50, set_side_ability_blind, 0, 0) + st_fail("sky own", i, m, c, 50, set_side_own, 0, 1) + st_fail("sky borrowed", i, m, c, 50, set_side_borrowed, 0, 0); }
        st_ability = 0; bad += st_fail("sky plain", i, m, c, 50, set_side_ability, 0, 0);
        st_ability = 0x46; bad += st_fail("sky plain", i, m, c, 50, set_side_ability, 0, 0);
    }
    dull = 0;
    {   /* The drops: by the target's species, and a stage two down. */
        static const struct { Rated m; uint16_t code, low; uint8_t stage, base[4], even[4]; } drops[] = {
            {{45, 18, 0, 0}, 0x183, 0x184, 0, {41, 40, 40, 90}, {41, 40, 41, 40}}, {{204, 58, 0, 0}, 0x183, 0x184, 0, {41, 90, 40, 40}, {40, 40, 41, 40}},
            {{39, 19, 0, 0}, 0x185, 0x186, 1, {40, 41, 90, 40}, {90, 41, 40, 41}}, {{103, 59, 0, 0}, 0x185, 0x186, 1, {40, 41, 90, 40}, {90, 40, 40, 41}},
            {{313, 62, 0, 0}, 0x187, 0x188, 3, {90, 40, 40, 41}, {40, 41, 90, 41}}, {{319, 62, 0, 0}, 0x187, 0x188, 3, {90, 40, 40, 41}, {40, 41, 90, 40}},
            {{321, 205, 0, 0}, 0x18C, 0, 0, {41, 40, 40, 90}, {41, 90, 41, 40}}, {{321, 205, 0, 0}, 0x18D, 0, 0, {40, 41, 90, 40}, {90, 41, 40, 41}},
            {{261, 167, 0, 0}, 0x218, 0, 0, {41, 90, 40, 40}, {41, 40, 41, 40}},
            {{207, 118, 0, 0}, 0x191, 0, 0, {40, 90, 41, 40}, {41, 40, 41, 90}}, {{207, 118, 0, 0}, 0x192, 0, 0, {41, 40, 90, 90}, {41, 41, 40, 40}},
            {{260, 166, 0, 0}, 0x194, 0, 0, {41, 90, 40, 40}, {41, 40, 41, 90}}, {{260, 166, 0, 0}, 0x195, 0, 0, {41, 40, 90, 90}, {41, 41, 40, 40}}};
        for (unsigned i = 0; i < sizeof drops / sizeof *drops; ++i) {
            const Rated m = drops[i].m; st_a = drops[i].base[0]; st_d = drops[i].base[1]; st_sa = drops[i].base[2]; st_sd = drops[i].base[3];
            bad += st_fail("drop", i, m, drops[i].code, 50, set_base, 0, 1);
            st_a = drops[i].even[0]; st_d = drops[i].even[1]; st_sa = drops[i].even[2]; st_sd = drops[i].even[3];
            bad += st_fail("drop even", i, m, drops[i].code, 50, set_base, 0, 0);
            if (!drops[i].low) continue;
            st_stage = drops[i].stage; st_by = -2; bad += st_fail("drop low", i, m, drops[i].low, 50, set_y_stage, 0, 1);
            st_by = -1; bad += st_fail("drop low", i, m, drops[i].low, 50, set_y_stage, 0, 0) + st_fail("drop others", i, m, drops[i].low, 50, set_y_others, 0, 0);
        }
        const Rated flash = {148, 23, 0, 0}, scent = {230, 24, 0, 0}, tickle = {321, 205, 0, 0}, shot = {81, 20, 0, 0}, spore = {178, 60, 0, 0};
        st_stage = 5; st_by = -2; bad += st_fail("flash", 0, flash, 0x189, 50, set_y_stage, 0, 1); st_by = -1; bad += st_fail("flash", 1, flash, 0x189, 50, set_y_stage, 0, 0) + st_fail("flash", 2, flash, 0x189, 50, set_y_others, 0, 0);
        bad += st_fail("scent", 0, scent, 0x18A, 50, set_y_eva, 0, 1) + st_fail("scent", 1, scent, 0x18A, 50, NULL, 0, 0) + st_fail("scent", 2, scent, 0x18A, 50, set_y_eva_seen, 0, 0) + st_fail("scent", 3, scent, 0x18B, 50, set_y_at4, 0, 1) + st_fail("scent", 4, scent, 0x18B, 50, set_y_at5, 0, 0);
        st_stage = 0; st_by = -2; bad += st_fail("tickle", 0, tickle, 0x18E, 50, set_y_all6, 0, 1) + st_fail("tickle", 1, tickle, 0x18E, 50, set_y_stage, 0, 0); st_stage = 1; bad += st_fail("tickle", 2, tickle, 0x18E, 50, set_y_stage, 0, 0);
        bad += st_fail("tickle", 3, tickle, 0x18E, 50, set_y_two_down, 0, 1);
        for (unsigned i = 0; i < 2; ++i) { const Rated m = i ? spore : shot;
            bad += st_fail("slow", i, m, 0x181, 50, set_y_fast, 0, 1) + st_fail("slow", i, m, 0x181, 50, NULL, 0, 0) + st_fail("slow", i, m, 0x182, 50, NULL, 0, 1) + st_fail("slow", i, m, 0x182, 50, set_y_fast, 0, 0) + st_fail("slow own", i, m, 0x181, 50, set_x_slow, 0, 1) + st_fail("slow mate", i, m, 0x181, 50, set_o_slow, 0, 1) + st_fail("slow mate", i, m, 0x181, 50, set_o_slow_gone, 0, 0); }
    }
    {
        const Rated hyp = {95, 1, 0, 0}, yawn = {281, 187, 0, 0}, sporem = {147, 1, 0, 0}, gas = {139, 66, 0, 0}, toxic = {92, 33, 0, 0}, wisp = {261, 167, 0, 0}, moon = {236, 134, 0, 0}, synth = {235, 133, 0, 0}, dawn = {234, 132, 0, 0},
            recover = {105, 32, 0, 0}, soft = {135, 157, 0, 0}, rest = {156, 37, 0, 0}, disable = {50, 86, 0, 0}, encore = {227, 90, 0, 0}, swagger = {207, 118, 0, 0}, flatter = {260, 166, 0, 0}, mean = {212, 106, 0, 0}, sight = {193, 113, 0, 0},
            haze = {114, 25, 0, 0}, psych = {244, 143, 0, 0}, mist = {54, 46, 0, 0}, nature = {267, 173, 0, 0}, ray = {109, 49, 0, 0}, seed = {73, 84, 0, 0}, wave = {86, 67, 0, 0}, focus = {116, 47, 0, 0}, attract = {213, 120, 0, 0}, guard = {219, 124, 0, 0},
            torment = {259, 165, 0, 0}, taunt = {269, 175, 0, 0}, roar = {46, 28, 0, 0}, teeter = {298, 199, 0, 0}, tickle = {321, 205, 0, 0}, memento = {262, 168, 0, 0}, cosmic = {322, 206, 0, 0}, bulk = {339, 208, 0, 0}, calm = {347, 211, 0, 0}, dance = {349, 212, 0, 0},
            curl = {111, 156, 0, 0}, mini = {107, 108, 0, 0}, sword = {14, 50, 0, 0}, growl = {45, 18, 0, 0}, attack = {5, 0, 0, 40}, quake = {89, 147, 0, 100}, swift = {129, 17, 0, 60}, gust = {16, 149, 0, 40}, pursuit = {228, 128, 0, 40}, ohko = {90, 38, 0, 1}, split = {220, 91, 0, 1},
            fut = {248, 148, 0, 80}, fake = {252, 158, 0, 40}, magnitude = {222, 126, 0, 1}, surf = {57, 0, 0, 95}, sand = {28, 23, 0, 0}, kinesis = {134, 23, 0, 0}, sun = {241, 137, 0, 0}, poison = {77, 66, 0, 0};
        const struct { Rated m; uint16_t code; void (*set)(void); int want; } cases[] = {
            {hyp, 0x14C, NULL, 1}, {hyp, 0x14C, set_y_poison, 0}, {hyp, 0x14C, set_y_psn_blind, 1}, {hyp, 0x14D, set_bench_sleep, 1}, {hyp, 0x14D, set_bench_sleep_blind, 0}, {hyp, 0x14D, set_bench_sleep_gone, 0}, {hyp, 0x14D, set_bench_par, 0}, {hyp, 0x14D, set_y_asleep, 0}, {hyp, 0x3E, NULL, 0},
            {yawn, 0x14C, NULL, 1}, {yawn, 0x14D, set_bench_sleep, 1}, {sporem, 0x14C, NULL, 0}, {sporem, 0x14D, set_bench_sleep, 0}, {sporem, 0x3E, NULL, 1}, {sporem, 0x3C, NULL, 0}, {hyp, 0x3C, NULL, 1},
            {gas, 0x215, set_wobbuffet, 1}, {gas, 0x215, set_wynaut, 1}, {gas, 0x215, set_shedinja2, 1}, {gas, 0x215, set_y_shuckle, 1}, {gas, 0x215, set_shedinja_gone, 0}, {gas, 0x215, NULL, 0}, {gas, 0x216, set_y_refreshed, 1}, {gas, 0x216, set_y_chose_refresh, 0}, {gas, 0x216, NULL, 0}, {gas, 0x217, set_wobbuffet, 0}, {gas, 0x219, set_y_refreshed, 0}, {gas, 0x218, set_atk, 0},
            {toxic, 0x215, set_wobbuffet, 1}, {toxic, 0x216, set_y_refreshed, 1}, {wisp, 0x217, set_wobbuffet, 1}, {wisp, 0x217, NULL, 0}, {wisp, 0x219, set_y_refreshed, 1}, {wisp, 0x219, NULL, 0}, {wisp, 0x215, set_wobbuffet, 0}, {wisp, 0x216, set_y_refreshed, 0},
            {moon, 0x144, set_sun, 1}, {moon, 0x144, set_rain, 0}, {moon, 0x144, set_sun_nine, 0}, {moon, 0x145, set_x_half, 1}, {moon, 0x145, set_x_201, 0}, {moon, 0x146, set_rain, 1}, {moon, 0x146, set_sand, 1}, {moon, 0x146, set_hail, 1}, {moon, 0x146, set_sun, 0}, {moon, 0x146, NULL, 0}, {moon, 0x146, set_rain_nine, 0}, {moon, 0x146, set_rain_nine_blind, 1},
            {synth, 0x145, set_x_half, 1}, {dawn, 0x145, set_x_half, 1}, {recover, 0x147, set_x_half, 1}, {recover, 0x147, set_x_201, 0}, {soft, 0x147, set_x_half, 1},
            {rest, 0x148, set_x_chesto, 1}, {rest, 0x148, set_x_lum, 1}, {rest, 0x148, set_x_nolum, 0}, {rest, 0x148, set_x_persim, 0}, {rest, 0x149, set_x_half, 1}, {rest, 0x149, set_x_201, 0}, {rest, 0x14A, set_x_ill, 1}, {rest, 0x14A, set_x_ill_blind, 0}, {rest, 0x14A, NULL, 0}, {rest, 0x14B, NULL, 1},
            {disable, 0x19C, set_did_hit, 1}, {disable, 0x19C, set_did_hit_slow, 0}, {disable, 0x19C, set_did_status, 0}, {disable, 0x19C, set_did_none, 0}, {disable, 0x19C, set_did_first, 0},
            {encore, 0x190, set_chose_status, 1}, {encore, 0x190, set_chose_status_slow, 0}, {encore, 0x190, set_chose_hit, 0}, {encore, 0x190, set_did_none, 0}, {encore, 0x190, set_did_status2, 0}, {encore, 0x190, set_chose_dummy, 0}, {encore, 0x190, set_chose_hidden, 0}, {encore, 0x190, set_chose_nothing, 0},
            {swagger, 0x193, set_y_tempo, 1}, {swagger, 0x193, set_y_tempo_blind, 0}, {swagger, 0x193, NULL, 0}, {flatter, 0x196, set_y_tempo, 1}, {flatter, 0x196, NULL, 0},
            {sight, 0x167, set_y_ghost, 1}, {sight, 0x167, set_y_ghost_blind, 0}, {sight, 0x167, NULL, 0}, {sight, 0x168, set_y_eva2, 1}, {sight, 0x168, set_y_eva, 0}, {sight, 0x168, set_y_seen, 0}, {sight, 0x168, set_y_seen_blind, 1}, {sight, 0x169, set_y_known, 1}, {sight, 0x169, set_y_known_blind, 0}, {sight, 0x169, NULL, 0},
            {mist, 0x1C2, set_did_growl, 1}, {mist, 0x1C2, set_did_tickle, 1}, {mist, 0x1C2, set_did_fall, 1}, {mist, 0x1C2, set_did_swords, 0}, {mist, 0x1C2, set_did_icy, 0}, {mist, 0x1C2, set_did_dummy, 0}, {mist, 0x1C2, set_did_hidden, 0}, {mist, 0x1C2, NULL, 0},
            {nature, 0x3E, set_grass_par, 0}, {nature, 0x3C, set_grass_par, 1},
            {ray, 0x3E, NULL, 1}, {seed, 0x3E, NULL, 1}, {wave, 0x3E, NULL, 1}, {focus, 0x3E, NULL, 1}, {attract, 0x3E, NULL, 1}, {guard, 0x3E, NULL, 1}, {ray, 0x3C, NULL, 0}, {taunt, 0x3E, NULL, 0}, {mean, 0x3E, NULL, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            /* The idle move's own 0x3C counts too: give only the rated one its code. */
            if (cases[i].code == 0x3C) { bad += st_fail("plain", i, cases[i].m, 0x3C, -50, cases[i].set, 0, cases[i].want ? 0 : 1); continue; }
            bad += st_fail("status", i, cases[i].m, cases[i].code, 50, cases[i].set, 0, cases[i].want);
        }
        /* The chance over a code of 1, through Nature Power: a flinch, 100. */
        bad += st_fail("nature", 0, nature, 0xB0, 1, set_rocks, 0, 1) + st_fail("nature", 1, nature, 0xD7, 1, set_cave_fast, 0, 1);
        for (unsigned i = 0; i < 11; ++i) { static const char what[] = "ptblcaugsyz"; ill_own = 0; ill_then = NULL; ill_what = what[i];
            for (unsigned k = 0; k < 9; ++k) bad += st_fail("mean", i * 16 + k, mean, 0x19D + k, 50, set_ill, 0, k == i);
            if (i < 9) bad += st_fail("mean blind", i, mean, 0x19D + i, 50, set_ill_blind, 0, 0); }
        for (unsigned k = 0; k < 7; ++k) for (int by = -6; by <= 6; ++by) {
            const unsigned kind = by >= 4 ? 2 : by >= 2 ? 0 : by <= -4 ? 3 : by <= -2 ? 1 : 9; st_stage = k; st_by = by;
            if (k && k != 6 && by != 2 && by != -4) continue;
            /* 0x1B6..: foes 8-9, own 3-4, foes 10-12, own 0-2, own 8-9, foes 3-4, own 10-12, foes 0-2. */
            static const uint8_t foes[4] = {0, 5, 2, 7}, mine[4] = {4, 1, 6, 3};
            for (unsigned c = 0; c < 8; ++c) if (k == 0 || c == foes[kind & 3] || c == mine[kind & 3]) {
                bad += st_fail("haze foe", k * 1000 + (unsigned)(by + 6) * 10 + c, haze, 0x1B6 + c, 50, set_y_stage, 0, kind < 9 && c == foes[kind]);
                bad += st_fail("haze own", k * 1000 + (unsigned)(by + 6) * 10 + c, haze, 0x1B6 + c, 50, set_x_stage, 0, kind < 9 && c == mine[kind]); }
            static const uint8_t copied[4] = {0, 2, 1, 3};
            for (unsigned c = 0; c < 4; ++c) bad += st_fail("psych", k * 1000 + (unsigned)(by + 6) * 10 + c, psych, 0x1BE + c, 50, set_y_stage, 0, kind < 9 && c == copied[kind]);
        }
        st_stage = 1; st_by = 2; bad += st_fail("haze z", 0, haze, 0x1B6, 50, set_z_stage, 0, 1) + st_fail("haze z", 1, haze, 0x1B6, 50, set_z_stage_gone, 0, 0) + st_fail("haze o", 0, haze, 0x1BA, 50, set_o_stage, 0, 1) + st_fail("haze o", 1, haze, 0x1BA, 50, set_o_stage_gone, 0, 0) + st_fail("haze seen", 0, haze, 0x1B6, 50, set_y_seen, 0, 0) + st_fail("haze seen", 1, haze, 0x1BD, 50, set_y_seen_low, 0, 1);
        const struct { Rated m; void (*set)(void); int want; uint8_t arg; } no[] = {
            {hyp, NULL, 0, 0}, {hyp, set_y_par, 1, 0}, {hyp, set_y_par_blind, 0, 0}, {hyp, set_y_ability, 1, 0x0F}, {hyp, set_y_ability, 1, 0x48}, {hyp, set_y_ability, 0, 0x14}, {hyp, set_y_ability_blind, 0, 0x0F}, {hyp, set_uproar, 1, 0}, {hyp, set_uproar_deaf, 0, 0}, {hyp, set_uproar_deaf_blind, 1, 0}, {hyp, set_uproar_blind, 0, 0}, {hyp, set_uproar_gone, 0, 0}, {hyp, set_y_safe, 1, 0}, {hyp, set_x_safe, 0, 0}, {hyp, set_y_up, 1, 0}, {sporem, set_y_par, 1, 0},
            {ray, NULL, 0, 0}, {ray, set_y_tempo, 1, 0}, {ray, set_y_tempo_blind, 0, 0}, {ray, set_y_conf, 1, 0}, {ray, set_y_conf_blind, 0, 0}, {ray, set_y_safe, 1, 0}, {ray, set_y_up, 1, 0}, {ray, set_y_par, 0, 0},
            {teeter, NULL, 0, 0}, {teeter, set_y_tempo, 1, 0}, {teeter, set_y_conf, 1, 0}, {teeter, set_y_safe, 1, 0}, {teeter, set_y_up, 1, 0},
            {wave, NULL, 0, 0}, {wave, set_y_limber, 1, 0}, {wave, set_y_par, 1, 0}, {wave, set_y_poison, 1, 0}, {wave, set_y_par_blind, 0, 0}, {wave, set_y_safe, 1, 0}, {wave, set_y_up, 1, 0}, {wave, set_y_type, 1, 7}, {wave, set_y_type, 0, 3},
            {gas, NULL, 0, 0}, {gas, set_y_ability, 1, 0x11}, {gas, set_y_ability_blind, 0, 0x11}, {gas, set_y_par, 1, 0}, {gas, set_y_par_blind, 0, 0}, {gas, set_y_type, 1, 3}, {gas, set_y_type, 1, 8}, {gas, set_y_type1, 1, 3}, {gas, set_y_type, 0, 10}, {gas, set_y_type_blind, 0, 3}, {gas, set_y_safe, 1, 0}, {gas, set_y_up, 1, 0}, {toxic, set_y_type, 1, 8}, {poison, set_y_par, 1, 0},
            {wisp, NULL, 0, 0}, {wisp, set_y_veil, 1, 0}, {wisp, set_y_par, 1, 0}, {wisp, set_y_par_blind, 0, 0}, {wisp, set_y_type, 1, 10}, {wisp, set_y_type, 0, 3}, {wisp, set_y_safe, 1, 0}, {wisp, set_y_up, 1, 0},
            {yawn, NULL, 1, 0}, {yawn, set_bench_sleep, 1, 0},
            {seed, NULL, 0, 0}, {seed, set_y_seeded, 1, 0}, {seed, set_y_seeded_blind, 0, 0}, {seed, set_y_type, 1, 12}, {seed, set_y_type, 0, 11}, {seed, set_y_up, 1, 0}, {seed, set_y_safe, 0, 0},
            {disable, NULL, 1, 0}, {disable, set_y_last, 0, 0}, {disable, set_y_last_nopp, 1, 0}, {disable, set_y_last_gone, 1, 0}, {disable, set_y_disabled, 1, 0}, {disable, set_y_disabled_blind, 0, 0}, {disable, set_y_last_up, 1, 0}, {disable, set_y_encored, 0, 0}, {disable, set_y_struggled, 0, 0},
            {encore, NULL, 1, 0}, {encore, set_y_last, 0, 0}, {encore, set_y_last_nopp, 1, 0}, {encore, set_y_last_gone, 1, 0}, {encore, set_y_encored, 1, 0}, {encore, set_y_encored_blind, 0, 0}, {encore, set_y_last_up, 1, 0}, {encore, set_y_disabled, 0, 0}, {encore, set_y_struggled, 1, 0}, {encore, set_y_encore, 1, 0}, {encore, set_y_mirror, 1, 0},
            {mean, NULL, 0, 0}, {mean, set_y_mean, 1, 0}, {mean, set_y_mean_blind, 0, 0}, {mean, set_y_up, 0, 0}, {sight, NULL, 0, 0}, {sight, set_y_up, 1, 0}, {sight, set_y_known, 0, 0},
            {swagger, NULL, 0, 0}, {swagger, set_y_tempo, 1, 0}, {swagger, set_y_conf, 0, 0}, {swagger, set_conf_atk, 1, 0}, {swagger, set_conf_atk5, 0, 0}, {swagger, set_atk6, 0, 0}, {swagger, set_conf_atk_blind, 0, 0}, {swagger, set_y_safe, 1, 0}, {swagger, set_y_up, 1, 0},
            {flatter, NULL, 0, 0}, {flatter, set_y_tempo, 1, 0}, {flatter, set_conf_both, 1, 0}, {flatter, set_conf_spa, 0, 0}, {flatter, set_conf_spe, 0, 0}, {flatter, set_both6, 0, 0}, {flatter, set_conf_both_blind, 0, 0}, {flatter, set_y_safe, 1, 0}, {flatter, set_y_up, 1, 0},
            {attract, set_pair, 0, 0}, {attract, set_same, 1, 0}, {attract, set_x_none, 1, 0}, {attract, set_y_none, 1, 0}, {attract, set_pair_dull, 1, 0}, {attract, set_pair_love, 1, 0}, {attract, set_pair_love_blind, 0, 0}, {attract, set_pair_up, 1, 0},
            {torment, NULL, 0, 0}, {torment, set_y_torment, 1, 0}, {torment, set_y_torment_blind, 0, 0}, {torment, set_y_up, 1, 0}, {torment, set_y_taunt, 0, 0}, {taunt, NULL, 0, 0}, {taunt, set_y_taunt, 1, 0}, {taunt, set_y_taunt_blind, 0, 0}, {taunt, set_y_up, 1, 0}, {taunt, set_y_torment, 0, 0},
            {roar, NULL, 0, 0}, {roar, set_y_ability, 1, 0x15}, {roar, set_y_ability_blind, 0, 0x15}, {roar, set_y_rooted, 1, 0}, {roar, set_y_rooted_blind, 0, 0}, {roar, set_alone, 1, 0}, {roar, set_y_up, 1, 0},
            {tickle, NULL, 0, 0}, {tickle, set_y_first6, 0, 0}, {tickle, set_y_second6, 0, 0}, {tickle, set_y_all6, 1, 0}, {tickle, set_y_two6, 1, 0}, {tickle, set_y_dull6, 0, 0}, {tickle, set_y_mist, 1, 0}, {tickle, set_y_smoke, 1, 0}, {tickle, set_y_up, 0, 0}, {memento, NULL, 0, 0}, {memento, set_y_first6, 0, 0}, {memento, set_y_all6, 1, 0}, {memento, set_y_dull6, 1, 0}, {memento, set_y_two6, 0, 0}, {memento, set_y_up, 0, 0},
            {guard, NULL, 0, 0}, {guard, set_x_safe, 1, 0}, {guard, set_y_safe, 0, 0}, {mist, NULL, 0, 0}, {mist, set_x_mist, 1, 0}, {mist, set_y_mist, 0, 0}, {focus, NULL, 0, 0}, {focus, set_x_pumped, 1, 0}, {focus, set_x_pumped_blind, 0, 0},
            {recover, NULL, 1, 0}, {recover, set_x_399, 0, 0}, {soft, NULL, 1, 0}, {soft, set_x_399, 0, 0}, {moon, NULL, 1, 0}, {moon, set_x_399, 0, 0}, {synth, NULL, 1, 0}, {synth, set_x_399, 0, 0}, {dawn, NULL, 1, 0}, {dawn, set_x_399, 0, 0},
            {rest, NULL, 1, 0}, {rest, set_x_399, 0, 0}, {rest, set_x_asleep, 1, 0}, {rest, set_x_asleep_blind, 0, 0}, {rest, set_uproar_tired, 1, 0}, {rest, set_x_hurt, 0, 0}, {haze, set_y_up, 0, 0}, {psych, set_y_up, 0, 0},
            {growl, NULL, 0, 0}, {growl, set_y_first6, 1, 0}, {growl, set_y_second6, 0, 0}, {growl, set_y_mist, 1, 0}, {growl, set_x_mist, 0, 0}, {growl, set_y_smoke, 1, 0}, {growl, set_y_ability, 1, 0x1D}, {growl, set_y_ability, 1, 0x34}, {growl, set_y_ability, 0, 0x33}, {growl, set_y_ability_blind, 0, 0x1D}, {growl, set_y_up, 1, 0},
            {sand, NULL, 0, 0}, {sand, set_y_ability, 1, 0x33}, {sand, set_y_ability, 0, 0x34}, {kinesis, set_y_acc6, 1, 0}, {kinesis, set_y_acc2, 0, 0},
            /* What reaches where; who comes first. */
            {attack, NULL, 0, 0}, {attack, set_y_up, 1, 0}, {attack, set_y_up_slow, 0, 0}, {attack, set_y_up_even, 0, 0}, {attack, set_y_up_blind, 0, 0}, {attack, set_y_up_locked, 0, 0}, {attack, set_y_up_other, 1, 0}, {attack, set_y_down, 1, 0}, {attack, set_y_under, 1, 0}, {attack, set_ghost_move, 1, 0},
            {gust, set_y_up, 0, 0}, {gust, set_y_down, 1, 0}, {quake, set_y_up, 1, 0}, {quake, set_y_down, 0, 0}, {magnitude, set_y_down, 1, 0}, {surf, set_y_under, 0, 0}, {surf, set_y_down, 1, 0}, {swift, set_y_up, 1, 0},
            {pursuit, set_y_up, 0, 0}, {pursuit, set_ghost_move, 1, 0}, {ohko, set_y_up, 0, 0}, {ohko, set_ghost_move, 1, 0}, {split, set_y_up, 0, 0}, {split, set_ghost_move, 0, 0}, {fut, set_y_up, 0, 0}, {fut, set_ghost_move, 0, 0},
            {nature, set_nature_ghost, 1, 0}, {nature, set_nature_par, 1, 0}, {nature, set_nature_fine, 0, 0}};
        for (unsigned i = 0; i < sizeof no / sizeof *no; ++i) { st_type = st_ability = no[i].arg; bad += st_no("no", i, no[i].m, no[i].set, no[i].want); }
        bad += st_no("fake", 0, fake, set_fresh_up, 0) + st_no("fake", 1, fake, set_fresh_ghost, 0);
        /* AI +0x15 clear: nothing is refused. */
        bad += st_fail("free", 0, hyp, 0x3D, 50, set_y_par, 0, 0) + st_fail("free", 1, attack, 0x3D, 50, set_ghost_move, 0, 0);
        const struct { Rated m; uint8_t k1, k2; } both[] = {{cosmic, 1, 3}, {bulk, 0, 1}, {calm, 2, 3}, {dance, 0, 4}, {curl, 1, 1}, {mini, 6, 6}, {sword, 0, 0}, {{97, 52, 0, 0}, 4, 4}, {{133, 54, 0, 0}, 3, 3}, {{74, 13, 0, 0}, 2, 2}, {{104, 16, 0, 0}, 6, 6}, {{106, 11, 0, 0}, 1, 1}};
        for (unsigned i = 0; i < sizeof both / sizeof *both; ++i) { st_k1 = both[i].k1; st_k2 = both[i].k2; st_stage = both[i].k1;
            bad += st_no("both", i, both[i].m, set_x_max2, 1) + st_no("both none", i, both[i].m, set_x_others, 0) + st_no("both up", i, both[i].m, set_y_up, 0);
            if (st_k1 != st_k2) bad += st_no("both one", i, both[i].m, set_x_max_one, 0) + st_no("both two", i, both[i].m, set_x_max_two, 0); }
        /* One foe is enough for a move at several (ranges 2, 4, 6); for one at one, the target must do. */
        st_id = 45; for (unsigned i = 0; i < 8; ++i) { st_range = (uint8_t)i; const int wide = i == 2 || i == 4 || i == 6;
            bad += st_no("wide both", i, growl, set_wide_both, 1) + st_no("wide gone", i, growl, set_wide_gone, 1);
            if (wide) bad += st_no("wide", i, growl, set_wide, 0); }
        /* The first, that it fails on, is the target; then the other. */
        st_range = 0; bad += st_no("narrow", 0, growl, set_narrow, 1) + st_no("narrow", 1, growl, set_narrow_other, 0);
        /* The abilities that take the move, whatever it is. */
        bad += st_no("sound", 0, growl, set_sound, 1) + st_no("sound", 1, growl, set_sound_blind, 0) + st_no("sound", 2, growl, set_quiet, 0) + st_no("sound", 3, growl, set_loud, 0);
        const struct { Rated m; uint8_t type, ability; int want, blind, frozen; } takes[] = {
            {attack, 13, 0x0A, 1, 0, 1}, {attack, 11, 0x0A, 0, 0, 0}, {attack, 11, 0x0B, 1, 0, 1}, {attack, 13, 0x0B, 0, 0, 0}, {attack, 10, 0x12, 1, 0, 0}, {attack, 11, 0x12, 0, 0, 0}, {sun, 10, 0x12, 1, 0, 0}, {ray, 13, 0x0A, 0, 0, 0}, {ray, 11, 0x0B, 0, 0, 0}};
        for (unsigned i = 0; i < sizeof takes / sizeof *takes; ++i) { st_id = takes[i].m.id; st_type = takes[i].type; st_ability = takes[i].ability;
            bad += st_no("takes", i, takes[i].m, set_absorb, takes[i].want) + st_no("takes blind", i, takes[i].m, set_absorb_blind, takes[i].blind) + st_no("takes frozen", i, takes[i].m, set_absorb_frozen, takes[i].frozen); }
    }
    CHECK(!bad);
}
/* #120, round 120: what makes a trainer take a Pokemon back (code 1..0x18),
 * and whom the refusals keep in reserve (0x1F). The user, position 2, has
 * one move, 5 (Normal, 40): hero 0 (900 HP) is the only foe out. */
static uint8_t lv_key; static uint32_t lv_draws; static unsigned lv_code; static uint16_t lv_moves[2];   /* the one move of party[1][2] and of [3] */
static int leaves(void (*set)(void), int reserve)
{
    unsigned gone = 0; uint8_t party[6][0x138]; enum { SEEDS = 12 };
    static const struct { uint8_t code; int value; } v[] = {{1, -10}, {4, -10}, {5, 10}, {6, 20}, {7, -30}, {0xA, 10}, {0xB, 10}, {0xD, 10}, {0xE, 10}, {0x13, 10}, {0x17, 10}, {0x1F, -200}};
    for (uint32_t seed = 0; seed < SEEDS; ++seed) {
        load(1, 0, 100); rrow = pack.bytes + pack.ai_at + 40; rrow[4] = rrow[5] = rrow[0xB] = rrow[0xC] = rrow[0xE] = rrow[0x15] = 1; rrow[0xD] = 50; rrow[0xF] = 44; rrow[0x10] = 39;
        for (unsigned k = 0; k < CODES; ++k) rate_code(k, 0);
        for (unsigned k = 0; k < sizeof v / sizeof *v; ++k) rate_code(v[k].code, lv_code ? 0 : v[k].value);
        if (lv_code) rate_code(lv_code, 50);
        rate_row(IDLE, 83, 0, 0); rate_row(5, 0, 0, 40);
        make_party(party, 1, 50, 3, 0); CHECK(c3_general_battle_begin(&rb, &pack, 0, party, seed, error));
        rx = &rb.party[1][rb.active[1][0]]; ro = &rb.party[1][rb.active[1][1]]; ry = &rb.party[0][rb.active[0][0]]; rz = &rb.party[0][rb.active[0][1]];
        CHECK(rb.active[1][0] < 2 && rb.active[1][1] < 2);
        rb.party[1][2] = rb.party[1][3] = *ro; rb.party_count[1] = 4;
        for (unsigned k = 0; k < 4; ++k) { C3GeneralMon *m = k < 2 ? k ? ro : rx : &rb.party[1][k]; memset(m->moves, 0, sizeof m->moves); m->types[0] = m->types[1] = 6; m->ability = 0; m->hp = m->max_hp = 400; m->key_player = 0; m->moves[0] = 5; m->pp[0] = 10; }
        ry->types[0] = ry->types[1] = 6; ry->ability = 0; ry->hp = ry->max_hp = 900; rz->hp = 0;
        if (reserve) { rx->encore_turns = 2; rx->encore_slot = 0; for (unsigned k = 0; k < 2; ++k) rb.party[1][2 + k].moves[0] = lv_moves[k]; }
        if (set) set();
        C3GeneralBattle before = rb; C3GeneralCommand c; CHECK(c3_general_battle_choose(&rb, &pack, 2, &c) == 1);
        lv_draws += rb.rng.draws - before.rng.draws;
        CHECK(!memcmp(before.party, rb.party, sizeof rb.party) && !memcmp(before.active, rb.active, sizeof rb.active));
        if (reserve) { CHECK(c.kind == 1 && (c.slot == 2 || c.slot == 3)); gone += c.slot == 3; } else gone += c.kind == 1;
    }
    return !gone ? 0 : gone == SEEDS ? 1 : 2;
}
SET(lv_none, (void)0) SET(lv_low3, rx->stages[4] = -3) SET(lv_low2, rx->stages[4] = -2) SET(lv_low_sum, rx->stages[0] = -6; rx->stages[1] = 4) SET(lv_low_even, rx->stages[0] = -6; rx->stages[6] = 3)
SET(lv_love, rx->love = 1) SET(lv_conf_love, rx->love = 1; rx->confusion = 2) SET(lv_perish, rx->perish = 3) SET(lv_perish_low, rx->perish = 3; rx->hp = 200) SET(lv_perish_201, rx->perish = 3; rx->hp = 204) SET(lv_perish_203, rx->perish = 3; rx->hp = 203) SET(lv_perish_curse, rx->perish = 3; rx->hp = 200; rx->cursed = 1)
SET(lv_curse, rx->cursed = 1) SET(lv_yawn, rx->yawn = 1) SET(lv_encore, rx->encore_turns = 2) SET(lv_taunt, rx->taunt = 2) SET(lv_seed_yawn, rx->seeded_by = 1; rx->yawn = 1) SET(lv_lock_yawn, rx->locked_by = 1; rx->yawn = 1) SET(lv_torment_yawn, rx->tormented = 1; rx->yawn = 1) SET(lv_seen_curse, rx->identified = 1; rx->cursed = 1) SET(lv_seen_yawn, rx->identified = 1; rx->yawn = 1)
SET(lv_imprison, rx->imprison = 1; rx->encore_turns = 2) SET(lv_grudge, rx->grudge = 1; rx->encore_turns = 2) SET(lv_disabled, rx->disable_turns = 2; rx->disabled_move = 1; rx->encore_turns = 2) SET(lv_encore_taunt, rx->encore_turns = 2; rx->taunt = 2)
SET(lv_love_blind, rx->love = 1; rrow[5] = 0) SET(lv_love_key, rx->love = 1; rx->key_player = lv_key) SET(lv_love_key_blind, rx->love = 1; rx->key_player = lv_key; rrow[4] = 0) SET(lv_love_up, rx->love = 1; rx->stages[0] = 2) SET(lv_love_up1, rx->love = 1; rx->stages[0] = 1)
SET(lv_love_ko, rx->love = 1; ry->hp = 1) SET(lv_love_ko_blind, rx->love = 1; ry->hp = 1; rrow[0xE] = 0) SET(lv_ghost, ry->types[1] = 7) SET(lv_ghost_free, ry->types[1] = 7; rrow[0x15] = 0) SET(lv_ghost_ko, ry->types[1] = 7; ry->hp = 1) SET(lv_ghost_up, ry->types[1] = 7; ry->vanish = 1) SET(lv_ghost_up_blind, ry->types[1] = 7; ry->vanish = 1; rrow[5] = 0)
SET(lv_ghost_two, ry->types[1] = 7; rz->hp = 400; rz->types[0] = rz->types[1] = 6; rz->ability = 0) SET(lv_wave, rate_row(86, 67, 0, 0); rx->moves[0] = 86) SET(lv_wave_done, lv_wave(); ry->status = C3_GB_PARALYSIS) SET(lv_wave_other, lv_wave_done(); rx->moves[1] = 5; rx->pp[1] = 5) SET(lv_wave_nopp, lv_wave_done(); rx->moves[1] = 5; rx->pp[1] = 0)
SET(lv_sleep, rate_row(214, 97, 0, 0); rx->moves[0] = 214) SET(lv_love_ohko, rate_row(90, 38, 0, 1); rx->moves[0] = 90; rx->love = 1; ry->hp = 1; ry->level = rx->level)
/* 8 paralyses, 9 is Fake Out (its first turn out), 10 Sleep Talk, 11 Fire. */
SET(lv_rows, rate_row(8, 67, 0, 0); rate_row(9, 158, 0, 40); rate_row(10, 97, 0, 0); ry->status = C3_GB_PARALYSIS) SET(lv_rows_free, lv_rows(); rrow[0x15] = 0; ry->status = C3_GB_PARALYSIS) SET(lv_rows_well, lv_rows(); ry->status = 0) SET(lv_rows_asleep, lv_rows(); rx->status = C3_GB_SLEEP; rx->status_turns = 3)
SET(lv_rows_ghost, rate_row(11, 0, 0, 40); pack.bytes[128 + 11 * 56 + 2] = 10; ry->types[1] = 7) SET(lv_pp, rb.party[1][2].pp[0] = 0) SET(lv_dead, rb.party[1][2].hp = 0) SET(lv_rows_two, lv_rows(); rz->hp = 400; rz->status = 0; rz->ability = 0; rz->types[0] = rz->types[1] = 6)
SET(lv_love_focus, rate_row(264, 170, 0, 150); rx->moves[0] = 264; rx->love = 1; ry->hp = 1) SET(lv_love_over, rx->love = 1; ry->hp = 1; ry->vanish = 1; rx->stats[5] = 900)
SET(lv_hurt, rx->hp = 100) SET(lv_hurt_key, rx->hp = 100; rx->key_player = 1) SET(lv_is_key, rx->key_player = 1) SET(lv_bound_seen, rx->identified = 1) SET(lv_torment, rx->tormented = 1) SET(lv_seeded, rx->seeded_by = 1) SET(lv_locked, rx->locked_by = 1) SET(lv_jail, rx->imprison = 1) SET(lv_spite, rx->grudge = 1) SET(lv_off, rx->disable_turns = 2; rx->disabled_move = 1) SET(lv_conf, rx->confusion = 2)
/* 12 is Conversion 2, 13 Mirror Move, with something to mirror. */
SET(lv_drawn, rate_row(12, 93, 0, 0); rate_row(13, 9, 0, 0); for (unsigned k = 2; k < 4; ++k) rb.party[1][k].mirror_from[0] = 5)
static void check_leaving(void)
{
    /* Every code by itself, also those that the original's table makes 0. */
    static const struct { uint8_t code; void (*set)(void); int want; } codes[] = {
        {1, lv_is_key, 1}, {1, lv_none, 0}, {2, lv_none, 1}, {2, lv_is_key, 1}, {2, lv_hurt, 0}, {3, lv_hurt_key, 1}, {3, lv_hurt, 0}, {3, lv_is_key, 0}, {4, lv_love_up, 1}, {4, lv_love_up1, 0}, {5, lv_low3, 1}, {5, lv_low2, 0}, {6, lv_ghost, 1}, {6, lv_none, 0},
        {7, lv_love_ko, 1}, {7, lv_none, 0}, {9, lv_conf, 1}, {9, lv_conf_love, 1}, {0xA, lv_love, 1}, {0xA, lv_conf_love, 0}, {0xB, lv_perish, 1}, {0xE, lv_curse, 1}, {0xF, lv_bound_seen, 1}, {0xF, lv_seen_yawn, 1}, {0x10, lv_torment, 1}, {0x11, lv_seeded, 1}, {0x12, lv_locked, 1}, {0x13, lv_yawn, 1},
        {0x14, lv_jail, 1}, {0x15, lv_spite, 1}, {0x16, lv_off, 1}, {0x17, lv_encore, 1}, {0x17, lv_none, 0}, {0x18, lv_taunt, 1}, {0x18, lv_encore_taunt, 0}, {8, lv_hurt, 0}};
    for (unsigned i = 0; i < sizeof codes / sizeof *codes; ++i) { lv_code = codes[i].code; const int got = leaves(codes[i].set, 0); if (got != codes[i].want) fprintf(stderr, "case leaving code %x, %u: %d\n", lv_code, i, got); CHECK(got == codes[i].want); }
    lv_code = 0;
    static const struct { void (*set)(void); int want; } cases[] = {
        {lv_none, 0}, {lv_low3, 1}, {lv_low2, 0}, {lv_low_sum, 0}, {lv_low_even, 1}, {lv_love, 1}, {lv_conf_love, 0}, {lv_perish, 1}, {lv_perish_low, 0}, {lv_perish_201, 1}, {lv_perish_203, 0}, {lv_love_focus, 1}, {lv_love_over, 1}, {lv_perish_curse, 1}, {lv_curse, 1}, {lv_yawn, 1}, {lv_encore, 1}, {lv_taunt, 0},
        {lv_seed_yawn, 0}, {lv_lock_yawn, 0}, {lv_torment_yawn, 0}, {lv_seen_curse, 1}, {lv_seen_yawn, 0}, {lv_imprison, 0}, {lv_grudge, 0}, {lv_disabled, 0}, {lv_encore_taunt, 1}, {lv_love_blind, 0}, {lv_love_up, 0}, {lv_love_up1, 1}, {lv_love_ko, 0}, {lv_love_ko_blind, 1},
        {lv_ghost, 1}, {lv_ghost_free, 0}, {lv_ghost_ko, 1}, {lv_ghost_up, 0}, {lv_ghost_up_blind, 1}, {lv_ghost_two, 0}, {lv_wave, 0}, {lv_wave_done, 1}, {lv_wave_other, 0}, {lv_wave_nopp, 1}, {lv_sleep, 1}, {lv_love_ohko, 1}};
    unsigned bad = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) { const int got = leaves(cases[i].set, 0); if (got != cases[i].want) { fprintf(stderr, "case leaving %u: %d, not %d\n", i, got, cases[i].want); ++bad; } }
    for (unsigned i = 0; i < 4; ++i) { lv_key = (uint8_t)i; const int got = leaves(lv_love_key, 0), blind = leaves(lv_love_key_blind, 0); if (got != !i || blind != 1) { fprintf(stderr, "case leaving key %u: %d %d\n", i, got, blind); ++bad; } }
    /* Whether a move can do anything takes no draw, whatever its worth would
     * (Metronome's own, Conversion 2's); Mirror Move's alone takes one. */
    {
        uint32_t took[4]; static const uint16_t ask[4] = {5, IDLE, 12, 13};
        for (unsigned i = 0; i < 4; ++i) { lv_draws = 0; lv_moves[0] = lv_moves[1] = ask[i]; leaves(lv_drawn, 1); took[i] = lv_draws; }
        if (took[1] != took[0] || took[2] != took[0] || took[3] == took[0]) { fprintf(stderr, "case draws %u %u %u %u\n", took[0], took[1], took[2], took[3]); ++bad; }
    }
    /* The reserve: 0x1F for one whose moves are all refused by every foe. */
    static const struct { uint16_t m[2]; void (*set)(void); int want; } back[] = {
        {{5, 5}, lv_none, 2}, {{8, 5}, lv_rows, 1}, {{5, 8}, lv_rows, 0}, {{8, 8}, lv_rows, 2}, {{8, 5}, lv_rows_free, 2}, {{8, 5}, lv_rows_well, 2},
        {{9, 8}, lv_rows, 0}, {{10, 5}, lv_rows, 1}, {{10, 5}, lv_rows_asleep, 1}, {{5, 5}, lv_ghost, 2}, {{5, 11}, lv_rows_ghost, 1}, {{5, 5}, lv_pp, 1}, {{5, 5}, lv_dead, 1}, {{8, 5}, lv_rows_two, 2}, {{0x165, 5}, lv_none, 1}, {{5, 0x163}, lv_none, 0}};
    for (unsigned i = 0; i < sizeof back / sizeof *back; ++i) { lv_moves[0] = back[i].m[0]; lv_moves[1] = back[i].m[1]; const int got = leaves(back[i].set, 1); if (got != back[i].want) { fprintf(stderr, "case reserve %u: %d, not %d\n", i, got, back[i].want); ++bad; } }
    CHECK(!bad);
}
/* What fn_8023A740 adds for any move: its kinds, its accuracy, PP and risk.
 * KIND is the move rated, against IDLE. */
enum { KIND = 14 };
static void kind_is(unsigned a, unsigned b, unsigned c)
{ uint8_t *m = pack.bytes + 128 + KIND * 56; m[0x34] = (uint8_t)a; m[0x35] = (uint8_t)b; m[0x36] = (uint8_t)c; rrow[0x14] = 1; rx->part = 2; }
static void accurate(unsigned a, unsigned least)
{ pack.bytes[128 + KIND * 56 + 4] = (uint8_t)a; pack.bytes[128 + IDLE * 56 + 4] = 0; rrow[0x16] = (uint8_t)least; }
static void pp_is(unsigned pp, unsigned max)
{ rx->pp[1] = (uint8_t)pp; rx->pp_max[1] = (uint8_t)max; rx->pp[0] = rx->pp_max[0] = 10; rrow[0x18] = 20; }
static void own_kinds(unsigned a, unsigned x, unsigned b, unsigned y)
{ rrow[0x24] = (uint8_t)a; rrow[0x25] = (uint8_t)x; rrow[0x26] = (uint8_t)b; rrow[0x27] = (uint8_t)y; }
SET(kd_liked, kind_is(1, 0, 0)) SET(kd_disliked, kind_is(2, 0, 0)) SET(kd_plain, kind_is(4, 0, 0)) SET(kd_none, kind_is(0, 0, 0))
SET(kd_last, kind_is(0, 0, 11)) SET(kd_second, kind_is(4, 1, 0)) SET(kd_even, kind_is(1, 2, 0)) SET(kd_two, kind_is(1, 2, 1)) SET(kd_past, kind_is(12, 0, 0))
SET(kd_unseen, kind_is(1, 0, 0); rrow[0x14] = 0) SET(kd_part0, kind_is(1, 0, 0); rx->part = 0) SET(kd_no_part, kind_is(1, 0, 0); rx->part = PARTS)
SET(kd_no_table, kind_is(1, 0, 0); pack.part_count = 0) SET(kd_some, kind_is(3, 0, 0); pack.bytes[128 + IDLE * 56 + 0x34] = 1)
SET(kd_own, kind_is(5, 0, 0); own_kinds(5, 255, 6, 0)) SET(kd_own2, kind_is(0, 0, 6); own_kinds(5, 255, 6, 0)) SET(kd_own_both, kind_is(5, 6, 0); own_kinds(5, 255, 6, 0))
SET(kd_own_none, kind_is(0, 0, 0); own_kinds(0, 255, 0, 255); memset(pack.bytes + 128 + IDLE * 56 + 0x34, 7, 3))
SET(kd_own3, kind_is(0, 0, 6); own_kinds(5, 0, 6, 255)) SET(kd_own_mid, kind_is(0, 5, 0); own_kinds(5, 255, 6, 0))
SET(kd_fourth, kind_is(0, 0, 0); own_kinds(1, 255, 1, 255); pack.bytes[128 + KIND * 56 + 0x37] = 1)
static void own_type(unsigned type, unsigned a, unsigned x, unsigned b, unsigned y)
{ pack.bytes[128 + KIND * 56 + 2] = (uint8_t)type; rrow[0x20] = (uint8_t)a; rrow[0x21] = (uint8_t)x; rrow[0x22] = (uint8_t)b; rrow[0x23] = (uint8_t)y; }
SET(kd_type, own_type(12, 12, 255, 13, 0)) SET(kd_type2, own_type(13, 12, 255, 13, 0)) SET(kd_type_other, own_type(11, 12, 255, 13, 0)) SET(kd_type_none, own_type(9, 9, 255, 9, 255)) SET(kd_own_other, kind_is(4, 0, 0); own_kinds(5, 255, 6, 0))
SET(kd_acc80, accurate(80, 80)) SET(kd_acc79, accurate(79, 80)) SET(kd_acc0, accurate(0, 80)) SET(kd_rain, accurate(70, 80); rb.weather = 2) SET(kd_acc100, accurate(0, 100)) SET(kd_sun, accurate(70, 80); rb.weather = 1)
SET(kd_pp2, pp_is(2, 10)) SET(kd_pp3, pp_is(3, 14)) SET(kd_pp_more, pp_is(3, 10)) SET(kd_pp_unknown, pp_is(1, 0))
SET(kd_risk, pack.bytes[128 + KIND * 56 + 0x13] = 1; rrow[0x17] = 1) SET(kd_risk_unseen, pack.bytes[128 + KIND * 56 + 0x13] = 1) SET(kd_risk2, pack.bytes[128 + KIND * 56 + 0x13] = 2; rrow[0x17] = 1) SET(kd_no_risk, rrow[0x17] = 1)
static void check_kinds(void)
{
    static const struct { const char *name; unsigned effect, code; int value; void (*set)(void); int want; } cases[] = {
        {"liked", 83, 0x41, 20, kd_liked, 1}, {"disliked", 83, 0x41, 20, kd_disliked, -1}, {"plain", 83, 0x41, 20, kd_plain, 0}, {"no kind", 83, 0x41, 20, kd_none, 0},
        {"third kind", 83, 0x41, 20, kd_last, 1}, {"second kind", 83, 0x41, 20, kd_second, 1}, {"one of each", 83, 0x41, 20, kd_even, 0}, {"two to one", 83, 0x41, 20, kd_two, 1},
        {"kind 12", 83, 0x41, 20, kd_past, 0}, {"part not asked", 83, 0x41, 20, kd_unseen, 0}, {"part 0", 83, 0x41, 20, kd_part0, -1}, {"no such part", 83, 0x41, 20, kd_no_part, 0},
        {"no table", 83, 0x41, 20, kd_no_table, 0}, {"liked less", 83, 0x41, 20, kd_some, -1},
        {"own first", 83, 0x43, 20, kd_own, 1}, {"own second", 83, 0x43, 20, kd_own2, -1}, {"own both", 83, 0x43, 20, kd_own_both, 0}, {"own none", 83, 0x43, 20, kd_own_none, 0}, {"own other", 83, 0x43, 20, kd_own_other, 0},
        {"own second, liked", 83, 0x43, 20, kd_own3, 1}, {"own first, second kind", 83, 0x43, 20, kd_own_mid, 1}, {"a fourth kind", 83, 0x43, 20, kd_fourth, 0}, {"a fourth kind's part", 83, 0x41, 20, kd_fourth, 0},
        {"type first", 83, 0x42, 20, kd_type, 1}, {"type second", 83, 0x42, 20, kd_type2, -1}, {"type other", 83, 0x42, 20, kd_type_other, 0}, {"type none", 83, 0x42, 20, kd_type_none, 0},
        {"80 of 80", 83, 0x49, 5, kd_acc80, 1}, {"79 of 80", 83, 0x49, 5, kd_acc79, 0}, {"no accuracy", 83, 0x49, 5, kd_acc0, 0},
        {"Swift", 17, 0x49, 5, kd_acc100, 1}, {"Vital Throw", 78, 0x49, 5, kd_acc100, 1}, {"Thunder in rain", 152, 0x49, 5, kd_rain, 1}, {"Thunder in sun", 152, 0x49, 5, kd_sun, 0}, {"rain alone", 83, 0x49, 5, kd_rain, 0},
        {"PP 2 of 10", 83, 0x4B, -10, kd_pp2, -1}, {"PP 3 of 14", 83, 0x4B, -10, kd_pp3, 0}, {"PP 3 of 10", 83, 0x4B, -10, kd_pp_more, 0}, {"PP of none", 83, 0x4B, -10, kd_pp_unknown, 0},
        {"risk", 83, 0x4C, -20, kd_risk, -1}, {"risk not minded", 83, 0x4C, -20, kd_risk_unseen, 0}, {"risk 2", 83, 0x4C, -20, kd_risk2, 0}, {"no risk", 83, 0x4C, -20, kd_no_risk, 0}};
    int bad = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        int got = rate((Rated){KIND, (uint16_t)cases[i].effect, 0, 0}, cases[i].code, cases[i].value, cases[i].set, 0);
        if (got != cases[i].want) { fprintf(stderr, "case %s: %d, want %d\n", cases[i].name, got, cases[i].want); ++bad; }
    }
    CHECK(!bad);
    /* A pack without the parts loads and has none; a cut or empty section is refused. */
    size_t n; uint8_t *b = make_ai_pack(1, 1, 0, &n); const size_t part = 4 + PARTS * 12; C3BattlePack k;
    for (unsigned i = 0; i < 4; ++i) {
        const size_t size = i == 0 ? n - part : i == 1 ? n - 1 : i == 2 ? n - part + 4 : n - 12;
        uint8_t *c = malloc(size); memcpy(c, b, size); p32(c + 8, (uint32_t)size);
        if (i == 2) p32(c + size - 4, 0);
        c3_save_codec_sha1(c + 72, c + 128, size - 128);
        const int ok = c3_battle_pack_decode(&k, c, size, error);
        CHECK(ok == (i == 0)); if (ok) { CHECK(!k.part_count); c3_battle_pack_free(&k); }
        free(c);
    }
    free(b);
}

/* Whom the trainer's Pokemon at 2 aims KIND at (0 always the hero's first, 1
 * its second, 3 the partner, 9 either foe), and the draws it took. */
static uint32_t am_draws; static unsigned am_code, am_slot, am_slots; static int am_value;
static int aims(void (*set)(void))
{
    unsigned at[4] = {0}; uint8_t party[6][0x138]; enum { SEEDS = 24 }; am_slots = 0;
    for (uint32_t seed = 0; seed < SEEDS; ++seed) {
        load(1, 0, 0);
        rrow = pack.bytes + pack.ai_at + 40; rrow[4] = rrow[5] = rrow[0xC] = rrow[0x15] = 1; rrow[0xF] = 44;
        for (unsigned k = 0; k < CODES; ++k) rate_code(k, 0);
        rate_code(am_code, am_value);
        rate_row(IDLE, 83, 0, 0); rate_row(KIND, 0, 0, 40); pack.bytes[128 + KIND * 56 + 0x34] = 1;
        make_party(party, 1, 50, 3, 0);
        CHECK(c3_general_battle_begin(&rb, &pack, 0, party, seed, error));
        rx = &rb.party[1][rb.active[1][0]]; ro = &rb.party[1][rb.active[1][1]]; ry = &rb.party[0][rb.active[0][0]]; rz = &rb.party[0][rb.active[0][1]];
        C3GeneralMon *all[4] = {rx, ro, ry, rz};
        for (unsigned k = 0; k < 4; ++k) { all[k]->hp = all[k]->max_hp = all[k]->stats[0] = 400; all[k]->fresh = 0; all[k]->ability = 0; all[k]->held_item = 0; all[k]->species = 1; all[k]->level = 50;
            for (unsigned j = 1; j < 6; ++j) all[k]->stats[j] = 50;
            all[k]->types[0] = all[k]->types[1] = 6; memset(all[k]->moves, 0, sizeof all[k]->moves); all[k]->moves[0] = KIND; all[k]->pp[0] = 10; }
        if (set) set();
        C3GeneralCommand c; const uint64_t start = rb.rng.draws; C3GeneralBattle before = rb;
        CHECK(c3_general_battle_choose(&rb, &pack, 2, &c) == 1 && c.kind == 0 && c.target < 4);
        CHECK(!memcmp(before.party, rb.party, sizeof rb.party));
        am_draws = (uint32_t)(rb.rng.draws - start); am_slot = c.slot; am_slots |= 1u << c.slot; ++at[c.target];
    }
    CHECK(!at[2]);
    return at[0] == SEEDS ? 0 : at[1] == SEEDS ? 1 : at[3] == SEEDS ? 3 : at[3] ? -1 : 9;
}
static uint8_t *am_row(unsigned id) { return pack.bytes + 128 + id * 56; }
static void am_known(unsigned slot, unsigned id, unsigned effect, unsigned type)
{ rate_row(id, effect, 0, 0); am_row(id)[2] = (uint8_t)type; am_row(id)[1] = 10; rx->moves[slot] = (uint16_t)id; rx->pp[slot] = 10; }
SET(am_soft, rz->stats[2] = 40) SET(am_status, rz->stats[2] = 40; p16(am_row(KIND) + 26, 170)) SET(am_no_damage, rz->stats[2] = 40; rrow[0xE] = 0)
SET(am_ghost, ry->types[0] = ry->types[1] = 7) SET(am_ghosts, ry->types[0] = ry->types[1] = rz->types[0] = rz->types[1] = 7) SET(am_ghost_unasked, ry->types[0] = ry->types[1] = 7; rrow[0x15] = 0)
SET(am_ghost_idle, ry->types[0] = ry->types[1] = 7; rx->moves[1] = IDLE; rx->pp[1] = 10) SET(am_ghost_spent, ry->types[0] = ry->types[1] = 7; rx->moves[1] = IDLE; rx->pp[1] = 0)
SET(am_near, rz->hp = 1) SET(am_twenty, p16(am_row(KIND) + 26, 130); rz->hp = 20) SET(am_nineteen, p16(am_row(KIND) + 26, 130); rz->hp = 19)
SET(am_near_ghost, rz->hp = 1; rz->types[0] = rz->types[1] = 7) SET(am_near_absorb, rz->hp = 1; rz->ability = 0x0A; am_row(KIND)[2] = 13) SET(am_worth, rz->level = 51) SET(am_worth_species, rz->species = 2; rz->level = 100; ry->level = 41) SET(am_worth_species2, rz->species = 2; rz->level = 100; ry->level = 39)
SET(am_jitter, rz->level = 51; rrow[0x19] = 20) SET(am_little_jitter, rz->level = 51; rrow[0x19] = 2) SET(am_random, rz->level = 51; rrow[0x11] = 1) SET(am_alone, rz->hp = 0; rz->level = 51)
/* A move at both, a bit stronger on the second, against a better one at the
 * first alone. Range 4 does half to each of two. */
static void wide_is(unsigned range)
{ rate_row(IDLE, 0, 0, range == 4 ? 60 : 30); am_row(IDLE)[2] = 1; am_row(IDLE)[3] = (uint8_t)range; am_row(IDLE)[0x34] = 1; rx->moves[1] = IDLE; rx->pp[1] = 10; rz->types[0] = rz->types[1] = 7; rz->stats[2] = 45; }
SET(am_wide, wide_is(4)) SET(am_wide2, wide_is(2)) SET(am_wide6, wide_is(6)) SET(am_single, wide_is(0)) SET(am_single3, wide_is(3)) SET(am_wide_alone, wide_is(4); rrow[0xE] = 0)
SET(aid_fire, ro->ability = 0x12; am_known(1, 53, 4, 10)) SET(aid_lit, ro->ability = 0x12; ro->flash_fire = 1; am_known(1, 53, 4, 10)) SET(aid_lit_unseen, ro->ability = 0x12; ro->flash_fire = 1; am_known(1, 53, 4, 10); rrow[5] = 0)
SET(aid_fire_unseen, ro->ability = 0x12; am_known(1, 53, 4, 10); rrow[0xC] = 0) SET(aid_fire_spent, ro->ability = 0x12; am_known(1, 53, 4, 10); rx->pp[1] = 0) SET(aid_fire_dead, ro->ability = 0x12; ro->hp = 0; am_known(1, 53, 4, 10))
SET(aid_fire_own, rx->ability = 0x12; am_known(1, 53, 4, 10)) SET(aid_no_fire, ro->ability = 0x12) SET(aid_fire_random, ro->ability = 0x12; rrow[0x11] = 1; am_known(1, 53, 4, 10))
SET(aid_guts, ro->ability = 0x3E; am_known(2, 92, 33, 3)) SET(aid_scale, ro->ability = 0x3F; am_known(2, 139, 66, 3)) SET(aid_guts_ill, ro->ability = 0x3E; ro->status = C3_GB_BURN; am_known(2, 92, 33, 3)) SET(aid_guts_ill_unseen, ro->ability = 0x3E; ro->status = C3_GB_BURN; am_known(2, 92, 33, 3); rrow[5] = 0)
SET(aid_guts_fire, ro->ability = 0x3E; am_known(1, 53, 4, 10)) SET(aid_none, am_known(1, 53, 4, 10); am_known(2, 92, 33, 3))
SET(aid_truant, ro->ability = 0x36; am_known(1, 285, 191, 14)) SET(aid_boss_power, ro->ability = 0x25; ro->key_player = 2; am_known(1, 285, 191, 14)) SET(aid_boss_pure, ro->ability = 0x4A; ro->key_player = 2; am_known(1, 285, 191, 14))
SET(aid_ace_power, rx->ability = 0x25; ro->key_player = 3; am_known(1, 285, 191, 14)) SET(aid_ace_pure, rx->ability = 0x4A; ro->key_player = 3; am_known(1, 285, 191, 14)) SET(aid_ace_own, ro->ability = 0x25; ro->key_player = 3; am_known(1, 285, 191, 14))
SET(aid_boss_mine, rx->ability = 0x25; ro->key_player = 2; am_known(1, 285, 191, 14)) SET(aid_key_unseen, ro->ability = 0x25; ro->key_player = 2; am_known(1, 285, 191, 14); rrow[4] = 0)
SET(aid_tempo, ro->ability = 0x14; am_known(1, 207, 118, 0)) SET(aid_persim, ro->held_item = 140; am_known(1, 207, 118, 0)) SET(aid_lum, ro->held_item = 141; am_known(1, 207, 118, 0)) SET(aid_lum_gone, ro->held_item = 141; ro->knocked_off = 1; am_known(1, 207, 118, 0))
SET(aid_tempo_risen, ro->ability = 0x14; ro->stages[0] = 2; am_known(1, 207, 118, 0)) SET(aid_tempo_one, ro->ability = 0x14; ro->stages[0] = 1; am_known(1, 207, 118, 0)) SET(aid_swagger, am_known(1, 207, 118, 0))
SET(aid_psych, ro->stages[1] = 2; am_known(1, 244, 143, 0)) SET(aid_psych_flat, ro->stages[1] = 1; am_known(1, 244, 143, 0)) SET(aid_psych_both, ro->stages[1] = 2; rx->stages[1] = 2; am_known(1, 244, 143, 0))
SET(aid_two, ro->ability = 0x12; am_known(1, 53, 4, 10); am_known(3, 83, 42, 10)) SET(aid_hidden, ro->ability = 0x12; am_known(1, 237, 135, 0); memset(rx->ivs, 31, 6); rx->ivs[0] = 30) SET(aid_hidden_fire, ro->ability = 0x12; am_known(1, 237, 135, 0); memset(rx->ivs, 30, 6); rx->ivs[1] = rx->ivs[4] = 31)
/* What each list holds, and the order: fire or a status, then Skill Swap, then the others. */
static uint16_t am_listed;
SET(aid_listed, ro->ability = 0x12; am_known(1, am_listed, 4, 10)) SET(aid_listed_ail, ro->ability = 0x3E; am_known(1, am_listed, 33, 3))
SET(aid_swap_psych, ro->ability = 0x36; ro->stages[1] = 2; am_known(1, 244, 143, 0); am_known(2, 285, 191, 14))
SET(aid_swap_swagger, ro->ability = 0x36; ro->held_item = 140; am_known(1, 207, 118, 0); am_known(2, 285, 191, 14))
SET(aid_ail_swagger, ro->ability = 0x3E; ro->held_item = 140; am_known(1, 207, 118, 0); am_known(2, 92, 33, 3))
SET(aid_no_swap, ro->ability = 0x36; ro->held_item = 140; am_known(1, 207, 118, 0))
static void check_aims(void)
{
    static const struct { const char *name; unsigned code; int value; void (*set)(void); int want; } cases[] = {
        {"equal", 0x37, 10, NULL, 9}, {"most damage", 0x37, 10, am_soft, 1}, {"Focus Punch is none", 0x37, 10, am_status, 9}, {"no estimate", 0x37, 10, am_no_damage, 9},
        {"immune", 0x3A, -200, am_ghost, 1}, {"both immune", 0x3A, -200, am_ghosts, 9}, {"refusals unasked", 0x3A, -200, am_ghost_unasked, 9}, {"another move hits", 0x3A, -200, am_ghost_idle, 9}, {"none left", 0x3A, -200, am_ghost_spent, 1},
        {"a KO", 0x3B, 30, am_near, 1}, {"just not", 0x3B, 30, am_twenty, 9}, {"just so", 0x3B, 30, am_nineteen, 1}, {"a KO refused", 0x3B, 30, am_near_ghost, 9}, {"a KO absorbed", 0x3B, 30, am_near_absorb, 9},
        {"worth", 0x39, 5, am_worth, 1}, {"worth by species", 0x39, 5, am_worth_species, 0}, {"worth by level", 0x39, 5, am_worth_species2, 1}, {"jitter", 0x39, 5, am_jitter, 9}, {"little jitter", 0x39, 5, am_little_jitter, 1}, {"at random", 0x39, 5, am_random, 9}, {"one left", 0x39, -5, am_alone, 0},
        {"wide", 0x37, 10, am_wide, 1}, {"range 2", 0x37, 10, am_wide2, 1}, {"range 6", 0x37, 10, am_wide6, 1}, {"range 0", 0x37, 10, am_single, 0}, {"range 3", 0x37, 10, am_single3, 0}, {"wide, no estimate", 0x37, 10, am_wide_alone, 9},
        {"Flash Fire", 0x39, 5, aid_fire, 3}, {"lit already", 0x39, 5, aid_lit, 9}, {"lit unseen", 0x39, 5, aid_lit_unseen, 3}, {"Flash Fire unseen", 0x39, 5, aid_fire_unseen, 9}, {"no PP", 0x39, 5, aid_fire_spent, 9}, {"partner down", 0x39, 5, aid_fire_dead, 9},
        {"its own", 0x39, 5, aid_fire_own, 9}, {"no fire", 0x39, 5, aid_no_fire, 9}, {"random target", 0x39, 5, aid_fire_random, 9},
        {"Guts", 0x39, 5, aid_guts, 3}, {"Marvel Scale", 0x39, 5, aid_scale, 3}, {"Guts, ill", 0x39, 5, aid_guts_ill, 9}, {"Guts, ill unseen", 0x39, 5, aid_guts_ill_unseen, 3}, {"Guts, fire", 0x39, 5, aid_guts_fire, 9}, {"none of them", 0x39, 5, aid_none, 9},
        {"Truant", 0x39, 5, aid_truant, 3}, {"key 2 Huge Power", 0x39, 5, aid_boss_power, 3}, {"key 2 Pure Power", 0x39, 5, aid_boss_pure, 3}, {"key 3 from Huge Power", 0x39, 5, aid_ace_power, 3}, {"key 3 from Pure Power", 0x39, 5, aid_ace_pure, 3}, {"key 3 with it", 0x39, 5, aid_ace_own, 9}, {"key 2 from it", 0x39, 5, aid_boss_mine, 9}, {"key unseen", 0x39, 5, aid_key_unseen, 9},
        {"Own Tempo", 0x39, 5, aid_tempo, 3}, {"Persim", 0x39, 5, aid_persim, 3}, {"Lum", 0x39, 5, aid_lum, 3}, {"Lum gone", 0x39, 5, aid_lum_gone, 9}, {"raised", 0x39, 5, aid_tempo_risen, 9}, {"raised by one", 0x39, 5, aid_tempo_one, 3}, {"confused by it", 0x39, 5, aid_swagger, 9},
        {"Psych Up", 0x39, 5, aid_psych, 3}, {"nothing to copy", 0x39, 5, aid_psych_flat, 9}, {"raised itself", 0x39, 5, aid_psych_both, 9}};
    int bad = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        am_code = cases[i].code; am_value = cases[i].value;
        const int got = aims(cases[i].set);
        if (got != cases[i].want) { fprintf(stderr, "case %s: %d, want %d\n", cases[i].name, got, cases[i].want); ++bad; }
    }
    CHECK(!bad);
    /* The slots, and the draws of both its Pokemon. Each takes one for every foe
     * out, one more between equals, and one for its move: 3 or 4. One alone for
     * a move of the lists, none for a Skill Swap; 2 with the target at random.
     * The partner is between equals in the first three. */
    am_code = 0x39; am_value = 5;
    CHECK(aims(aid_fire) == 3 && am_slot == 1); const uint32_t fire = am_draws;
    CHECK(aims(aid_guts) == 3 && am_slot == 2 && am_draws == fire);
    CHECK(aims(aid_truant) == 3 && am_slot == 1 && am_draws == fire - 1u);
    CHECK(aims(am_worth) == 1 && am_slot == 0 && am_draws == fire + 1u);   /* 3 and 3, not 1 and 4 */
    CHECK(aims(am_random) == 9 && am_draws == fire - 1u);   /* 2 and 2 */
    CHECK(aims(aid_hidden_fire) == 3 && am_slot == 1); CHECK(aims(aid_hidden) == 9);
    static const uint16_t fires[] = {52, 83, 172, 53, 126, 299, 7, 315, 307, 221}, ails[] = {92, 261, 77, 139}, others[] = {241, 39, 78, 86};
    for (unsigned i = 0; i < sizeof fires / sizeof *fires; ++i) { am_listed = fires[i]; CHECK(aims(aid_listed) == 3 && am_slot == 1); CHECK(aims(aid_listed_ail) == 9); }
    for (unsigned i = 0; i < sizeof ails / sizeof *ails; ++i) { am_listed = ails[i]; CHECK(aims(aid_listed_ail) == 3 && am_slot == 1); CHECK(aims(aid_listed) == 9); }
    for (unsigned i = 0; i < sizeof others / sizeof *others; ++i) { am_listed = others[i]; CHECK(aims(aid_listed) == 9 && aims(aid_listed_ail) == 9); }
    CHECK(aims(aid_swap_psych) == 3 && am_slots == 1u << 2); CHECK(aims(aid_swap_swagger) == 3 && am_slots == 1u << 2);
    CHECK(aims(aid_ail_swagger) == 3 && am_slots == 1u << 2); CHECK(aims(aid_no_swap) == 3 && am_slots == 1u << 1);
    /* And the partner gets it when the turn is played. */
    for (unsigned i = 0; i < 2; ++i) {
        CHECK(aims(i ? aid_guts : aid_fire) == 3);
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}};
        CHECK(!ro->flash_fire && !ro->status && c3_general_battle_turn(&rb, &pack, c, error));
        CHECK(i ? ro->status != 0 && !ry->status && !rz->status : ro->flash_fire && ro->hp == 400);
    }
    /* Of two that would do, either. */
    CHECK(aims(aid_two) == 3 && am_slots == (1u << 1 | 1u << 3)); CHECK(aims(aid_fire) == 3 && am_slots == 1u << 1);
}

/* A trainer's items: which one, if any, the Pokemon at 2 is given (0 none;
 * -1 not always the same), and what it does. */
static uint16_t it_row[8]; static uint32_t it_draws; static C3GeneralCommand it_c[2]; static unsigned it_other;
static void it_know(C3GeneralBagItem *e)
{
    static const struct { uint8_t id, use, at, value; const char *name; } known[] = {
        {19, C3_GB_USE_MEDICINE, 10, 255, "FULL RESTORE"}, {21, C3_GB_USE_MEDICINE, 10, 200, "HYPER POTION"}, {23, C3_GB_USE_MEDICINE, 3, 0x3F, "FULL HEAL"}, {14, C3_GB_USE_MEDICINE, 3, 0x10, "ANTIDOTE"}, {18, C3_GB_USE_MEDICINE, 3, 0x02, "PARLYZ HEAL"},
        {74, C3_GB_USE_BATTLE, 0, 0x20, "DIRE HIT"}, {73, C3_GB_USE_BATTLE, 3, 0x80, "GUARD SPEC."}, {75, C3_GB_USE_BATTLE, 0, 0x02, "X ATTACK"}, {76, C3_GB_USE_BATTLE, 1, 0x10, "X DEFEND"}, {77, C3_GB_USE_BATTLE, 1, 0x01, "X SPEED"}, {78, C3_GB_USE_BATTLE, 2, 0x10, "X ACCURACY"}, {79, C3_GB_USE_BATTLE, 2, 0x01, "X SPECIAL"}, {80, C3_GB_USE_NONE, 10, 20, "NO USE"}, {81, C3_GB_USE_BATTLE, 5, 9, "ODD"}, {82, C3_GB_USE_BATTLE, 0, 0x04, "XX ATTACK"}};
    for (unsigned k = 0; k < sizeof known / sizeof *known; ++k) if (e->item == known[k].id) {
        e->use = known[k].use; e->param[known[k].at] = known[k].value; if (e->item == 19) e->param[3] = 0x3F; snprintf(e->name, sizeof e->name, "%s", known[k].name); }
}
static int given(void (*set)(void))
{
    int got = -2; uint8_t party[6][0x138]; it_other = 0;
    for (uint32_t seed = 0; seed < 16; ++seed) {
        load(1, 0, 0); rrow = pack.bytes + pack.ai_at + 40; rrow[8] = 100; rrow[5] = rrow[0x14] = rrow[0x15] = 1; rrow[0xD] = 50; rrow[0xF] = 44;
        static const struct { uint8_t code; int8_t value; } v[] = {{0x2E, 15}, {0x2F, 20}, {0x30, 10}, {0x31, 10}, {0x32, 15}, {0x33, -50}};
        for (unsigned k = 0; k < sizeof v / sizeof *v; ++k) rate_code(v[k].code, v[k].value);
        for (unsigned k = 0; k < 8; ++k) p16(pack.bytes + pack.entries_at + 128 + 0x14 + 2 * k, it_row[k]);
        rate_row(KIND, 0, 0, 40);
        make_party(party, 1, 50, 3, 0); CHECK(c3_general_battle_begin(&rb, &pack, 0, party, seed, error)); rb.info.use_item = 1;
        for (unsigned k = 0; k < 8; ++k) it_know(&rb.trainer_bag[1][k]);
        rx = &rb.party[1][rb.active[1][0]]; ro = &rb.party[1][rb.active[1][1]]; ry = &rb.party[0][rb.active[0][0]]; rz = &rb.party[0][rb.active[0][1]];
        C3GeneralMon *all[4] = {rx, ro, ry, rz};
        for (unsigned k = 0; k < 4; ++k) { all[k]->hp = all[k]->max_hp = all[k]->stats[0] = 400; all[k]->fresh = 0; all[k]->ability = 0; all[k]->held_item = 0; all[k]->part = 0; all[k]->shadow = 0; all[k]->types[0] = all[k]->types[1] = 6; all[k]->stats[2] = 200; memset(all[k]->moves, 0, sizeof all[k]->moves); all[k]->moves[0] = KIND; all[k]->pp[0] = 10; }
        ro->stages[0] = 2;   /* it wants no stage up */
        if (set) set();
        const C3GeneralBattle before = rb; const uint64_t from = rb.rng.draws;
        CHECK(c3_general_battle_choose(&rb, &pack, 2, &it_c[0])); it_draws = (uint32_t)(rb.rng.draws - from);
        CHECK(!memcmp(before.party, rb.party, sizeof rb.party) && !memcmp(before.trainer_bag, rb.trainer_bag, sizeof rb.trainer_bag));
        C3GeneralBattle again = before; CHECK(c3_general_battle_choose(&again, &pack, 3, &it_c[1]));
        rb = before;
        const int item = it_c[0].kind == 4 ? rb.trainer_bag[1][it_c[0].slot].item : 0;
        CHECK(it_c[0].kind != 4 || it_c[0].target == rb.active[1][0]);
        if (it_c[1].kind == 4) it_other = rb.trainer_bag[1][it_c[1].slot].item;
        got = got == -2 || got == item ? item : -1;
    }
    return got;
}
SET(it_low, rx->hp = 200) SET(it_over, rx->hp = 204) SET(it_low_shadow, rx->hp = 200; rx->shadow = 1) SET(it_ill, rx->status = C3_GB_PARALYSIS) SET(it_ill_shadow, rx->status = C3_GB_PARALYSIS; rx->shadow = 1) SET(it_ill_unseen, rx->status = C3_GB_PARALYSIS; rrow[5] = 0)
SET(it_low_ill, rx->hp = 200; rx->status = C3_GB_PARALYSIS) SET(it_confused, rx->confusion = 3) SET(it_raised, rx->stages[4] = 2) SET(it_raised_one, rx->stages[4] = 1) SET(it_top, rx->stages[0] = 6; rx->stages[1] = -6; rx->stages[2] = -6) SET(it_shadow, rx->shadow = 1)
SET(it_part2, rx->part = 2) SET(it_part2_unseen, rx->part = 2; rrow[0x14] = 0) SET(it_part2_done, rx->part = 2; rx->focus_energy = 1) SET(it_part3, rx->part = 3)
SET(it_no_roll, rx->hp = 200; rrow[8] = 0) SET(it_not_now, rx->hp = 200; rb.info.use_item = 0) SET(it_charge, rx->hp = 200; rx->charge = 1) SET(it_bide, rx->hp = 200; rx->bide = 1) SET(it_rampage, rx->hp = 200; rx->rampage = 1) SET(it_recharge, rx->hp = 200; rx->recharge = 1)
SET(it_both, rx->hp = ro->hp = 200) SET(it_unknown, rx->hp = 200; memset(rb.trainer_bag[1], 0, sizeof rb.trainer_bag[1]); rb.trainer_bag[1][0].item = 21; rb.trainer_bag[1][0].count = 1) SET(it_hero_low, ry->hp = rz->hp = 100) SET(it_other_low, ro->hp = 200) SET(it_nothing, (void)0)
SET(it_over_ill, rx->hp = 204; rx->status = C3_GB_PARALYSIS) SET(it_seldom, rx->hp = 200; rrow[8] = 25)
SET(it_leaves, rx->hp = 200; rx->stages[4] = -3; rrow[0x10] = 39; rb.party[1][2] = *ro; rb.party_count[1] = 3; rrow[7] = 100; rate_code(5, 50))
SET(it_key, rx->key_player = 2; ro->key_player = 3)
static void it_bag(unsigned a, unsigned b, unsigned c, unsigned d) { memset(it_row, 0, sizeof it_row); it_row[0] = (uint16_t)a; it_row[1] = (uint16_t)b; it_row[2] = (uint16_t)c; it_row[3] = (uint16_t)d; }
/* The n-th line with text of the turn that was played, and the event's special. */
static const C3GeneralEvent *it_line(const char *text)
{ for (uint32_t i = 0; i < rb.event_count; ++i) if (!strcmp(rb.events[i].text, text)) return &rb.events[i]; fprintf(stderr, "case no line %s\n", text); return NULL; }
static void it_play(void)
{ C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}}; CHECK(c3_general_battle_turn(&rb, &pack, c, error)); }
static void check_items(void)
{
    static const struct { const char *name; void (*set)(void); uint8_t bag[4]; int want; } cases[] = {
        {"HP low", it_low, {21}, 21}, {"HP over", it_over, {21}, 0}, {"HP low, Shadow", it_low_shadow, {21}, 0}, {"HP full", it_nothing, {21}, 0}, {"cure", it_ill, {23}, 23}, {"cure, Shadow", it_ill_shadow, {23}, 0}, {"cure, unseen", it_ill_unseen, {23}, 0}, {"another's cure", it_ill, {14}, 0}, {"its cure", it_ill, {18}, 18},
        {"confused alone", it_confused, {23}, 0}, {"restore, low", it_low, {19}, 19}, {"restore, ill", it_ill, {19}, 19}, {"restore, well", it_nothing, {19}, 0}, {"restore, over", it_over, {19}, 0}, {"potion for ill", it_ill, {21}, 0}, {"cure for low", it_low, {23}, 0}, {"potion, over and ill", it_over_ill, {21}, 0}, {"seldom", it_seldom, {21}, -1},
        {"X Attack", it_nothing, {75}, 75}, {"X Defend", it_nothing, {76}, 76}, {"X Speed", it_nothing, {77}, 77}, {"X Accuracy", it_nothing, {78}, 78}, {"X Special", it_nothing, {79}, 79}, {"X, raised", it_raised, {75}, 0}, {"X, raised by one", it_raised_one, {75}, 75}, {"X at the top", it_top, {75}, 0}, {"X, Shadow", it_shadow, {75}, 75},
        {"Dire Hit", it_part2, {74}, 74}, {"Dire Hit, other part", it_part3, {74}, 0}, {"Dire Hit, unseen", it_part2_unseen, {74}, 0}, {"Dire Hit twice", it_part2_done, {74}, 0}, {"Guard Spec", it_nothing, {73}, 0}, {"no use", it_low, {80}, 0}, {"odd", it_low, {81}, 0},
        {"no roll", it_no_roll, {21}, 0}, {"not now", it_not_now, {21}, 0}, {"charging", it_charge, {21}, 0}, {"biding", it_bide, {21}, 0}, {"rampaging", it_rampage, {21}, 0}, {"recharging", it_recharge, {21}, 0}, {"unknown", it_unknown, {21}, 0}, {"empty", it_low, {0}, 0}, {"hero low", it_hero_low, {21}, 0}, {"partner low", it_other_low, {21}, 0}, {"key", it_key, {21}, 0},
        /* The first worth something, not the best. */
        {"first", it_low_ill, {21, 19}, 21}, {"first again", it_low_ill, {19, 21}, 19}, {"first of use", it_low_ill, {14, 73, 75, 19}, 75}, {"skips", it_ill, {21, 14, 19}, 19}};
    int bad = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) { it_bag(cases[i].bag[0], cases[i].bag[1], cases[i].bag[2], cases[i].bag[3]);
        const int got = given(cases[i].set); if (got != cases[i].want) { fprintf(stderr, "case item %s: %d, not %d\n", cases[i].name, got, cases[i].want); ++bad; } }
    CHECK(!bad);
    /* One that is taken back gets none. */
    it_bag(21, 0, 0, 0); CHECK(given(it_leaves) == 0 && it_c[0].kind == 1);
    /* The roll: under AI +8 of 100. */
    { unsigned uses = 0; it_bag(21, 0, 0, 0); CHECK(given(it_seldom) == -1);
      for (uint32_t seed = 0; seed < 4000; ++seed) { C3GeneralBattle one = rb; C3GeneralCommand c; c3_battle_rng_init(&one.rng, seed * 7919u); CHECK(c3_general_battle_choose(&one, &pack, 2, &c)); uses += c.kind == 4; }
      if (uses < 920 || uses > 1080) fprintf(stderr, "case roll %u of 4000\n", uses);
      CHECK(uses >= 920 && uses <= 1080); }
    /* No draw but a tie's: 21 and 21 are one entry of two, 75 and 76 tie; worth nothing, none. */
    it_bag(0, 0, 0, 0); CHECK(given(it_low) == 0); const uint32_t none = it_draws;
    it_bag(21, 0, 0, 0); CHECK(given(it_nothing) == 0 && it_draws == none); const uint32_t move = none - 4u - 3u;   /* switch, item, combo and target rolls apart */
    CHECK(given(it_low) == 21); const uint32_t one = it_draws; CHECK(one < none);
    it_bag(75, 76, 0, 0); CHECK(given(it_nothing) == 75 && it_draws == one + 1u); it_bag(75, 14, 0, 0); CHECK(given(it_nothing) == 75 && it_draws == one); (void)move;
    /* One potion is for the first alone; of two, each has one, in one entry. */
    it_bag(21, 0, 0, 0); CHECK(given(it_both) == 21 && it_other == 0);
    it_bag(21, 14, 21, 0); CHECK(given(it_both) == 21 && it_other == 21 && rb.trainer_bag[1][0].count == 2 && rb.trainer_bag[1][1].item == 14 && !rb.trainer_bag[1][2].item);
    it_bag(21, 19, 0, 0); CHECK(given(it_both) == 21 && it_other == 19);
    /* What they do: the lines, the gauge, the specials, before any move. */
    const C3GeneralEvent *e, *f;
    it_bag(21, 21, 0, 0); CHECK(given(it_low) == 21); snprintf(rb.info.title, sizeof rb.info.title, "ADMIN"); snprintf(rb.info.trainer, sizeof rb.info.trainer, "BOB"); snprintf(rx->name, sizeof rx->name, "EX");
    it_play(); CHECK((e = it_line("ADMIN BOB\nused HYPER POTION!")) && (f = it_line("Foe EX's HYPER POTION\nrestored health!")));
    CHECK(e->kind == C3_GB_EVENT_MESSAGE && e->actor == 255 && e->target == 255);
    CHECK(e == &rb.events[0] && e[1].special == 7 && e[1].actor == 2 && !e[1].text[0] && f == e + 2 && f->kind == C3_GB_EVENT_HP && f->actor == 2 && f->hp[2] == 400 && e->hp[2] == 200 && !f->damage);
    CHECK(rb.trainer_bag[1][0].count == 1 && rb.trainer_bag[1][0].used == 1);
    for (uint32_t i = 0; i < rb.event_count; ++i) CHECK(rb.events[i].kind != C3_GB_EVENT_MOVE || rb.events[i].actor != 2);
    it_bag(19, 0, 0, 0); CHECK(given(it_ill) == 19); snprintf(rx->name, sizeof rx->name, "EX"); it_play(); CHECK(it_line("Foe EX's FULL RESTORE\nrestored health!") && !rx->status && !rb.trainer_bag[1][0].count);
    static const struct { uint8_t status; const char *line; } cures[] = {{C3_GB_SLEEP, "woke it from its sleep!"}, {C3_GB_POISON, "cured poison!"}, {C3_GB_TOXIC, "cured poison!"}, {C3_GB_BURN, "healed its burn!"}, {C3_GB_FREEZE, "defrosted it!"}, {C3_GB_PARALYSIS, "cured paralysis!"}};
    for (unsigned i = 0; i < sizeof cures / sizeof *cures; ++i) { char line[80]; it_bag(23, 0, 0, 0); CHECK(given(it_ill) == 23); rx->status = cures[i].status; rx->confusion = 2; snprintf(rx->name, sizeof rx->name, "EX");
        it_play(); snprintf(line, sizeof line, "Foe EX's FULL HEAL\n%s", cures[i].line); CHECK((e = it_line(line)) && e[-1].special == 7 && !rx->status); }
    static const struct { uint8_t item, stat; int8_t by; const char *line; } rises[] = {{75, 0, 1, "Using X ATTACK, the ATTACK\nof Foe EX rose!"}, {76, 1, 1, "Using X DEFEND, the DEFENSE\nof Foe EX rose!"}, {77, 4, 1, "Using X SPEED, the SPEED\nof Foe EX rose!"}, {78, 5, 1, "Using X ACCURACY, the accuracy\nof Foe EX rose!"}, {79, 2, 1, "Using X SPECIAL, the SP. ATK\nof Foe EX rose!"}, {82, 0, 2, "Using XX ATTACK, the ATTACK\nof Foe EX sharply rose!"}};
    for (unsigned i = 0; i < sizeof rises / sizeof *rises; ++i) { it_bag(rises[i].item, 0, 0, 0); CHECK(given(it_nothing) == rises[i].item); snprintf(rx->name, sizeof rx->name, "EX");
        it_play(); CHECK((e = it_line(rises[i].line)) && e->special == 1 && e->actor == 2 && e->stat == rises[i].stat && e->stat_delta == rises[i].by && rx->stages[rises[i].stat] == rises[i].by); }
    it_bag(74, 0, 0, 0); CHECK(given(it_part2) == 74); snprintf(rx->name, sizeof rx->name, "EX"); it_play(); CHECK((e = it_line("Foe EX used\nDIRE HIT to hustle!")) && e->special == 0x1D && rx->focus_energy);
}

/* The hero's item is used before a trainer chooses: a foe that a potion
 * takes out of reach is no knock-out (0x3B) any more. */
static void check_after_item(void)
{
    unsigned hits[2] = {0, 0}, without[2] = {0, 0};
    it_bag(0, 0, 0, 0); CHECK(given(it_nothing) == 0); rate_code(0x3B, 50); ry->hp = 1; rb.party[1][rb.active[1][1]].hp = 0;
    rb.bag_count = 1; rb.bag[0].item = 21; rb.bag[0].count = 1; it_know(&rb.bag[0]);
    const C3GeneralBattle from = rb;
    for (uint32_t seed = 0; seed < 40; ++seed) for (unsigned k = 0; k < 2; ++k) {
        rb = from; c3_battle_rng_init(&rb.rng, seed * 7919u); C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}}; if (k) { c[0].kind = 4; c[0].target = rb.active[0][0]; }
        rb.party[1][rb.active[1][0]].stats[5] = 999; CHECK(c3_general_battle_turn(&rb, &pack, c, error));
        for (uint32_t i = 0; i < rb.event_count; ++i) if (rb.events[i].kind == C3_GB_EVENT_MOVE && rb.events[i].actor == 2) { CHECK(rb.events[i].target < 2); ++(k ? hits : without)[rb.events[i].target]; break; }
    }
    CHECK(without[0] == 40 && !without[1] && hits[0] && hits[1] && hits[0] + hits[1] == 40);
}

int main(void)
{
    uint8_t party[6][0x138];
    static C3GeneralBattle b;

    {   /* Scored row: Normal TACKLE has no effect on a Ghost hero (code 0x40, -100), so the foe always uses its Fire move. */
        load(1, 1, 0);
        unsigned fire = 0;
        for (uint32_t seed = 0; seed < 50; ++seed) {
            make_party(party, 1, 50, 1, 0);
            CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
            b.party[0][0].types[0] = b.party[0][0].types[1] = 7;
            C3GeneralMon *f = &b.party[1][b.active[1][0]];
            f->moves[0] = 1; f->pp[0] = 10; f->moves[1] = 3; f->pp[1] = 10;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
            uint16_t m = foe_move(&b);
            CHECK(m == 3 || m == 0);  /* 0: it fainted or could not move first */
            fire += m == 3;
        }
        CHECK(fire > 25);
    }
    {   /* Wonder Guard, Levitate and set damage. By the estimate alone
         * (0x44, the abilities not known to the AI): a type step like the
         * engine's; by the type value alone (0x40): only what is known. */
        enum { GUARD = 0x19, LEVITATE = 0x1A, STRONG = 4, WEAK = 3 };
        static const struct { uint8_t type, ability, target, seen, knows, untyped; uint16_t effect, power; uint8_t want; } cases[] = {
            /* the estimate: STRONG's type and effect against WEAK, a strong-typed 40 */
            {0, 0, 6, 0, 0, 0, 0, 200, 4}, {0, GUARD, 6, 0, 0, 0, 0, 200, 3}, {10, GUARD, 6, 0, 0, 0, 0, 200, 4}, {4, 0, 6, 0, 0, 0, 0, 200, 4}, {4, LEVITATE, 6, 0, 0, 0, 0, 200, 3}, {0, LEVITATE, 6, 0, 0, 0, 0, 200, 4},
            {0, 0, 7, 0, 0, 1, 0, 200, 3}, {0, 0, 7, 0, 0, 1, 130, 1, 4}, {0, 0, 7, 0, 0, 1, 41, 1, 4}, {0, 0, 7, 0, 0, 1, 87, 1, 4}, {0, GUARD, 6, 0, 0, 0, 41, 1, 4}, {0, 0, 6, 0, 0, 0, 40, 1, 3},
            /* the type value: STRONG is avoided (3) or not (0) */
            {0, GUARD, 6, 0x40, 1, 0, 0, 200, 3}, {0, GUARD, 6, 0x40, 0, 0, 0, 200, 0}, {10, GUARD, 6, 0x40, 1, 0, 0, 200, 0}, {4, LEVITATE, 6, 0x40, 1, 0, 0, 200, 3}, {4, LEVITATE, 6, 0x40, 0, 0, 0, 200, 0}, {4, LEVITATE, 6, 0x40, 1, 1, 0, 200, 3},
            {0, GUARD, 6, 0x40, 1, 1, 0, 200, 0}, {0, 0, 7, 0x40, 1, 0, 0, 200, 3}, {0, 0, 7, 0x40, 1, 1, 0, 200, 0}, {0, 0, 7, 0x41, 1, 0, 0, 200, 0}, {0, GUARD, 7, 0x41, 1, 0, 0, 200, 3}, {0, 0, 7, 0x42, 1, 0, 0, 200, 3},
            /* 0x43: 0x3F instead, the Ghost's other type resisting */
            {0, 0, 7, 0x43, 1, 0, 0, 200, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0); uint8_t *m = pack.bytes + 128 + STRONG * 56, *w = pack.bytes + 128 + WEAK * 56, *chart = pack.bytes + pack.types_at, *row = pack.bytes + pack.ai_at + 40;
            memset(m, 0, 56); m[1] = 10; m[2] = cases[i].type; m[4] = 100; p16(m + 22, cases[i].power); p16(m + 26, cases[i].effect); memset(w, 0, 56); w[1] = 10; w[2] = 10; w[4] = 100; p16(w + 22, cases[i].effect == 40 || !cases[i].effect ? 20 : 1);
            p16(chart + 0 * 44 + 8 + 12, 0x3f); p16(chart + 4 * 44 + 8 + 12, 0x3f); p16(chart + 10 * 44 + 8 + 12, 0x41); p16(chart + 0 * 44 + 8 + 14, 0x43); p16(chart + 10 * 44 + 8 + 14, 0x41);
            const unsigned kind = cases[i].seen; for (unsigned k = 0; k < CODES; ++k) if (k != (kind == 0x43 ? 0x3Fu : kind ? 0x40u : 0x44u)) p32(pack.bytes + pack.ai_value_at + k * 4, 0);
            if (kind == 0x43) { p16(chart + 0 * 44 + 8 + 12, 0x42); p32(pack.bytes + pack.ai_value_at + 0x3F * 4, (uint32_t)-100); }
            if (cases[i].untyped && cases[i].ability == GUARD) w[2] = 9;   /* typeless: never avoided */
            row[0xC] = cases[i].knows; row[0xB] = !cases[i].untyped; row[5] = kind != 0x42;
            unsigned strong = 0, weak = 0;
            for (uint32_t seed = 0; seed < 24; ++seed) {
                make_party(party, 1, 50, 1, 0); CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
                C3GeneralMon *h = &b.party[0][0], *f = &b.party[1][b.active[1][0]]; h->types[0] = h->types[1] = cases[i].target; if (kind == 0x43) h->types[1] = 6; h->ability = cases[i].ability; h->identified = kind > 0x40; h->hp = h->max_hp = 900;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = STRONG; f->pp[0] = 10; f->moves[1] = WEAK; f->pp[1] = 10; f->stats[5] = 999; f->types[0] = f->types[1] = 1;
                C3GeneralCommand c[2] = {{0, 0, 2}, {0}}; CHECK(c3_general_battle_turn(&b, &pack, c, error)); const uint16_t id = foe_move(&b); strong += id == STRONG; weak += id == WEAK;
            }
            if (cases[i].want == 4 ? weak || !strong : cases[i].want == 3 ? strong || !weak : !strong || !weak) fprintf(stderr, "case guard %u: strong %u, weak %u\n", i, strong, weak);
            CHECK(cases[i].want == 4 ? !weak && strong : cases[i].want == 3 ? !strong && weak : strong && weak);
        }
    }
    {   /* Random row (+0x11, +0x12): both moves come up, the immune one included. */
        load(0, 1, 0);
        unsigned seen[2] = {0, 0};
        for (uint32_t seed = 0; seed < 60; ++seed) {
            make_party(party, 1, 50, 1, 0);
            CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
            b.party[0][0].types[0] = b.party[0][0].types[1] = 7;
            C3GeneralMon *f = &b.party[1][b.active[1][0]];
            f->moves[0] = 1; f->pp[0] = 10; f->moves[1] = 3; f->pp[1] = 10;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
            uint16_t m = foe_move(&b);
            seen[0] += m == 1; seen[1] += m == 3;
        }
        CHECK(seen[0] > 5 && seen[1] > 5);
    }
    {   /* Scored row: a move that knocks the target out (0x44, 0x46, 0x47) beats a weak one. */
        load(1, 1, 0); moves();
        unsigned ko = 0, total = 0;
        for (uint32_t seed = 0; seed < 40; ++seed) {
            make_party(party, 1, 50, 1, 0);
            CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
            C3GeneralMon *f = &b.party[1][b.active[1][0]];
            f->moves[0] = 2; f->pp[0] = 10; f->moves[1] = 4; f->pp[1] = 10; f->moves[2] = 0; f->moves[3] = 0;
            f->stats[5] = 999;                     /* it moves first */
            C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
            uint16_t m = foe_move(&b); ko += m == 4; total += m != 0;
        }
        CHECK(total > 30 && ko == total);
    }
    {   /* Switch (row 1, +7 = 100): no usable move affects the Ghost hero
         * (code 6, +20), so the foe switches to the Pokemon in reserve that
         * has the Fire move; at +7 = 0 it never switches. */
        for (unsigned pct = 0; pct <= 100; pct += 100) {
            load_switch(pct);
            unsigned switched = 0;
            for (uint32_t seed = 0; seed < 20; ++seed) {
                make_party(party, 1, 50, 1, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
                b.party[0][0].types[0] = b.party[0][0].types[1] = 7;
                unsigned act = b.active[1][0], bench = 1 - act;
                C3GeneralMon *f = &b.party[1][act], *g = &b.party[1][bench];
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 1; f->pp[0] = 10;
                memset(g->moves, 0, sizeof g->moves); g->moves[0] = 3; g->pp[0] = 10;
                C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
                CHECK(c3_general_battle_turn(&b, &pack, c, error));
                switched += b.active[1][0] == bench;
                char line[96]; snprintf(line, sizeof line, "%s %s\nwithdrew %s!", b.info.title, b.info.trainer, f->name);
                CHECK(b.active[1][0] != bench || !strcmp(b.events[0].text, line));
            }
            CHECK(pct ? switched == 20 : switched == 0);
        }
        /* #120: held by the hero's Mean Look (fn_80235BE4), it never switches. */
        load_switch(100);
        for (uint32_t seed = 0; seed < 20; ++seed) {
            make_party(party, 1, 50, 1, 0);
            CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
            b.party[0][0].types[0] = b.party[0][0].types[1] = 7;
            unsigned act = b.active[1][0], bench = 1 - act;
            C3GeneralMon *f = &b.party[1][act], *g = &b.party[1][bench];
            memset(f->moves, 0, sizeof f->moves); f->moves[0] = 1; f->pp[0] = 10; f->trapped_by = 1;
            memset(g->moves, 0, sizeof g->moves); g->moves[0] = 3; g->pp[0] = 10;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
            CHECK(b.active[1][0] == act);
        }
        /* #120 Pursuit: the hero's Pursuit (move 228) at the foe that the AI
         * switches out hits it first, x2; knocked out, it gives its
         * experience at once and the chosen Pokemon still comes in. */
        load_switch(100);
        unsigned kos = 0;
        for (uint32_t seed = 0; seed < 10; ++seed) {
            uint8_t *pm = pack.bytes + 128 + 228 * 56;
            memset(pm, 0, 56); pm[1] = 20; pm[2] = 17; pm[4] = 100; pm[6] = 1; pm[7] = 1; p16(pm + 22, 40); p16(pm + 26, 128);
            make_party(party, 1, 50, 1, 0);
            CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
            b.info.get_exp = 1;
            b.party[0][0].types[0] = b.party[0][0].types[1] = 7;
            b.party[0][0].moves[0] = 228; b.party[0][0].pp[0] = 20;
            unsigned act = b.active[1][0], bench = 1 - act;
            C3GeneralMon *f = &b.party[1][act], *g = &b.party[1][bench];
            memset(f->moves, 0, sizeof f->moves); f->moves[0] = 1; f->pp[0] = 10;
            memset(g->moves, 0, sizeof g->moves); g->moves[0] = 3; g->pp[0] = 10;
            if (seed & 1) f->hp = 1;
            uint16_t before = f->hp; uint32_t exp0 = b.party[0][0].exp;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
            unsigned uses = 0, faint = 0;
            for (uint32_t i = 0; i < b.event_count; ++i) {
                uses += b.events[i].kind == C3_GB_EVENT_MOVE && b.events[i].actor == 0;
                faint += b.events[i].kind == C3_GB_EVENT_FAINT && b.events[i].actor == 2;
            }
            CHECK(b.active[1][0] == bench && uses == 1 && f->hp < before && g->hp == g->max_hp && b.party[0][0].pp[0] == 19);
            CHECK(faint == (f->hp == 0) && (faint ? b.party[0][0].exp > exp0 : b.party[0][0].exp == exp0) && (faint || !(seed & 1)));
            kos += faint;
        }
        CHECK(kos >= 5 && kos < 10);
        /* Nor while bound by a binding move (fight_floor.c:554). */
        for (uint32_t seed = 0; seed < 20; ++seed) {
            make_party(party, 1, 50, 1, 0);
            CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
            b.party[0][0].types[0] = b.party[0][0].types[1] = 7;
            unsigned act = b.active[1][0], bench = 1 - act;
            C3GeneralMon *f = &b.party[1][act], *g = &b.party[1][bench];
            memset(f->moves, 0, sizeof f->moves); f->moves[0] = 1; f->pp[0] = 10;
            f->bound_by = 1; f->bound_move = 1; f->bound_turns = 5;
            memset(g->moves, 0, sizeof g->moves); g->moves[0] = 3; g->pp[0] = 10;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
            CHECK(b.active[1][0] == act);
        }
    }
    {   /* #120: the damage estimates (row +0xE, code 0x44 for the most).
         * Fake Out counts 0 (Damage158); Stomp (150) doubles on a minimized
         * target; Gust (149) on one in the air. Move 5: Normal 60. */
        static const struct { uint16_t effect, power; int minimized, vanish; uint16_t want; } cases[] = {
            {158, 200, 0, 0, 5}, {26, 200, 0, 0, 5}, {81, 200, 0, 0, 5}, {150, 40, 1, 0, 4}, {150, 40, 0, 0, 5}, {149, 40, 0, 1, 4}, {149, 40, 0, 0, 5},
            /* Rollout (117): Damage117 doubles after the user's Defense Curl (minimized here means curled). */
            {117, 40, 2, 0, 4}, {117, 40, 0, 0, 5},
            /* Pursuit (128): Damage128 is the normal damage << 1, always: at
             * 40 it beats the Normal 60 move, at 20 it does not. */
            {128, 40, 0, 0, 4}, {128, 20, 0, 0, 5},
            /* All that a hit goes by (fn_80232110) is known to it. Move 4 is of
             * the Fighting type, with (3) and without (4) a Black Belt; a
             * Dragon one (special), with the user's Huge Power (5), with the
             * target's Marvel Scale (6) and with neither (7). */
            {0, 58, 3, 0, 4}, {0, 58, 4, 0, 5}, {0, 90, 5, 0, 5}, {0, 90, 7, 0, 4}, {0, 50, 6, 0, 4}, {0, 50, 7, 0, 5}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            uint8_t *m4 = pack.bytes + 128 + 4 * 56, *m5 = pack.bytes + 128 + 5 * 56;
            m4[1] = 10; m4[2] = cases[i].minimized < 3 ? 0 : cases[i].minimized < 5 ? 1 : 16; m4[3] = 0; m4[4] = 100; m4[5] = 0; p16(m4 + 22, cases[i].power); p16(m4 + 26, cases[i].effect);
            m5[1] = 10; m5[2] = 0; m5[3] = 0; m5[4] = 100; m5[5] = 0; p16(m5 + 22, 60); p16(m5 + 26, 0);
            for (uint32_t seed = 0; seed < 10; ++seed) {
                make_party(party, 1, 50, 1, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
                b.party[0][0].hp = b.party[0][0].max_hp = b.party[0][0].stats[0] = 999;
                b.party[0][0].minimized = (uint8_t)(cases[i].minimized == 1); b.party[0][0].vanish = (uint8_t)cases[i].vanish;
                C3GeneralMon *f = &b.party[1][b.active[1][0]];
                f->curled = (uint8_t)(cases[i].minimized == 2);
                if (cases[i].minimized >= 3) { C3GeneralMon *t = &b.party[0][0];
                    f->types[0] = f->types[1] = t->types[0] = t->types[1] = 9; f->ability = t->ability = 0; f->held_item = 0;
                    for (unsigned k = 1; k < 5; ++k) f->stats[k] = t->stats[k] = 200;
                    if (cases[i].minimized == 3) f->held_item = 207;
                    if (cases[i].minimized == 5) f->ability = 0x25;
                    if (cases[i].minimized == 6) { t->ability = 0x3F; t->status = C3_GB_PARALYSIS; } }
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 4; f->pp[0] = 10; f->moves[1] = 5; f->pp[1] = 10;
                f->stats[5] = 999;
                C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
                CHECK(c3_general_battle_turn(&b, &pack, c, error));
                CHECK(foe_move(&b) == cases[i].want);
            }
        }
    }
    {   /* #120: the sports score +20 (0x3E), -200 (0x3D) once the user has
         * the same one, which row +0x15 and +5 let it see; Charge +10 with
         * another Electric move, -50 when charged. Moves 6 and 7 only
         * Splash (0), 7 of the Electric type. want: picks of the first
         * move, 2 always, 1 as often as not, 0 never. */
        static const struct { uint16_t move, other; uint8_t value, hit, see, on, want; } cases[] = {
            {300, 6, 1, 1, 1, 0, 2}, {346, 6, 1, 1, 1, 0, 2}, {300, 6, 1, 1, 1, 1, 0}, {346, 6, 1, 1, 1, 1, 0},
            {300, 6, 1, 0, 1, 1, 2}, {300, 6, 1, 1, 0, 1, 2}, {300, 6, 0, 1, 1, 0, 2},
            {275, 6, 1, 1, 1, 0, 2}, {275, 6, 1, 1, 1, 1, 0}, {275, 6, 1, 0, 1, 1, 2}, {275, 6, 1, 1, 0, 1, 2},
            {268, 7, 1, 1, 1, 0, 2}, {268, 6, 1, 1, 1, 0, 1}, {268, 7, 1, 1, 1, 1, 0}, {268, 7, 1, 1, 0, 1, 2}, {268, 7, 0, 1, 1, 0, 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].see;
            static const struct { uint16_t id, effect; uint8_t type; } rows[] = {{300, 201, 4}, {346, 210, 11}, {268, 174, 13}, {6, 85, 0}, {7, 85, 13}, {275, 181, 12}};
            for (unsigned k = 0; k < 6; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56;
                memset(m, 0, 56); m[1] = 10; m[2] = rows[k].type; m[3] = 5; m[4] = 100; p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 24; ++seed) {
                make_party(party, 1, 50, 1, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]];
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = cases[i].other; f->pp[1] = 10;
                f->stats[5] = 999;
                if (cases[i].on) { f->mud_sport = cases[i].move == 300; f->water_sport = cases[i].move == 346; f->charged = cases[i].move == 268 ? 2 : 0; f->rooted = cases[i].move == 275; }
                C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
                CHECK(c3_general_battle_turn(&b, &pack, c, error));
                picks += foe_move(&b) == cases[i].move;
            }
            if (cases[i].want != (picks == 24 ? 2 : picks ? 1 : 0)) fprintf(stderr, "sport score case %u: %u\n", i, picks);
            CHECK(cases[i].want == (picks == 24 ? 2 : picks ? 1 : 0));
        }
    }
    {   /* Destiny Bond (194): +30, +20, +10 at 10, 30, 50% of the user's HP,
         * against Mud Sport's +20 or a move that scores 0. */
        static const struct { uint16_t other, hp; uint8_t value, want; } cases[] = {
            {300, 10, 1, 2}, {300, 11, 1, 1}, {300, 30, 1, 1}, {300, 31, 1, 0}, {6, 50, 1, 2}, {6, 51, 1, 1}, {6, 10, 0, 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            pack.bytes[pack.ai_at + 40 + 0x13] = cases[i].value;
            static const struct { uint16_t id, effect; } rows[] = {{194, 98}, {300, 201}, {6, 85}};
            for (unsigned k = 0; k < 3; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56;
                memset(m, 0, 56); m[1] = 10; m[3] = 5; p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 24; ++seed) {
                make_party(party, 1, 50, 1, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]];
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 194; f->pp[0] = 10; f->moves[1] = cases[i].other; f->pp[1] = 10;
                f->stats[5] = 999; f->max_hp = f->stats[0] = 100; f->hp = cases[i].hp;
                C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
                CHECK(c3_general_battle_turn(&b, &pack, c, error));
                picks += foe_move(&b) == 194;
            }
            if (cases[i].want != (picks == 24 ? 2 : picks ? 1 : 0)) fprintf(stderr, "bond score case %u: %u\n", i, picks);
            CHECK(cases[i].want == (picks == 24 ? 2 : picks ? 1 : 0));
        }
    }
    {   /* Mirror Move (119) with nothing to copy and Roar (18) at a rooted
         * Pokemon score -200. When only the foes' own records are left, the
         * value (row +0x13) and the hit check (+0x15) draw once each. */
        static const struct { uint16_t move, last, from; uint8_t value, hit, see, rooted, want, draws; } cases[] = {
            {119, 0, 0, 1, 1, 1, 0, 0, 0}, {119, 0, 0, 1, 0, 1, 0, 1, 0}, {119, 1, 0, 1, 1, 1, 0, 1, 0}, {119, 1, 1, 1, 1, 1, 0, 1, 0},
            {119, 0, 1, 1, 1, 1, 0, 1, 2}, {119, 0, 1, 0, 1, 1, 0, 1, 1}, {119, 0, 1, 1, 0, 1, 0, 1, 1},
            {18, 0, 0, 1, 1, 1, 1, 0, 0}, {18, 0, 0, 1, 1, 1, 0, 1, 0}, {18, 0, 0, 1, 0, 1, 1, 1, 0}, {18, 0, 0, 1, 1, 0, 1, 1, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].see; row1[0x19] = 0;
            static const struct { uint16_t id, effect; } rows[] = {{119, 9}, {18, 28}, {6, 85}};
            for (unsigned k = 0; k < 3; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56;
                memset(m, 0, 56); m[1] = 10; m[3] = k == 1 ? 0 : 5; p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 24; ++seed) {
                make_party(party, 1, 50, 2, 0);   /* a reserve, or Roar is refused */
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]];
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10;
                f->mirror_move = cases[i].last; f->mirror_from[0] = cases[i].from; b.party[0][0].rooted = cases[i].rooted;
                C3GeneralBattle quiet = b; C3GeneralCommand k, q;
                C3GeneralMon *g = &quiet.party[1][quiet.active[1][0]];
                g->mirror_move = 1; g->mirror_from[0] = 0;
                uint64_t start = b.rng.draws;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k) && c3_general_battle_choose(&quiet, &pack, 2, &q));
                /* the hit check alone for the target, both for the choice */
                CHECK(b.rng.draws >= start && (cases[i].want != 1 || b.rng.draws - start == quiet.rng.draws - start + cases[i].draws + (cases[i].hit && cases[i].draws)));
                picks += k.slot == 0;
            }
            if (cases[i].want != (picks == 24 ? 2 : picks ? 1 : 0)) fprintf(stderr, "mirror score case %u: %u\n", i, picks);
            CHECK(cases[i].want == (picks == 24 ? 2 : picks ? 1 : 0));
        }
        /* Nor does an AI trainer switch out a rooted Pokemon, or one that the
         * hero's ability keeps in: Shadow Tag, Arena Trap, not Magnet Pull. */
        load_switch(100);
        for (uint32_t seed = 0; seed < 20; ++seed) for (unsigned rooted = 0; rooted < 5; ++rooted) {
            make_party(party, 1, 50, 1, 0);
            CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
            b.party[0][0].types[0] = b.party[0][0].types[1] = 7; b.party[0][0].ability = (const uint8_t[5]){0, 0, 0x17, 0x47, 0x2A}[rooted];
            unsigned act = b.active[1][0];
            C3GeneralMon *f = &b.party[1][act], *g = &b.party[1][1 - act];
            memset(f->moves, 0, sizeof f->moves); f->moves[0] = 1; f->pp[0] = 10; f->rooted = rooted == 1;
            memset(g->moves, 0, sizeof g->moves); g->moves[0] = 3; g->pp[0] = 10;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
            CHECK(c3_general_battle_turn(&b, &pack, c, error) && (b.active[1][0] == act) == (rooted > 0 && rooted < 4));
        }
    }
    {   /* Baton Pass (226): +30 once the stages add up to AI +0xF (42 when
         * all are 0), -200 without a reserve. */
        static const struct { int8_t atk, eva; uint8_t limit, value, hit, reserve, want; } cases[] = {
            {2, 0, 44, 1, 1, 1, 2}, {1, 0, 44, 1, 1, 1, 1}, {1, 0, 43, 1, 1, 1, 2}, {3, -2, 44, 1, 1, 1, 1}, {0, 2, 44, 1, 1, 1, 2},
            {6, 6, 44, 0, 1, 1, 1}, {6, 6, 44, 1, 1, 0, 0}, {0, 0, 44, 1, 0, 0, 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[0xF] = cases[i].limit; row1[0x19] = 0;
            static const struct { uint16_t id, effect; } rows[] = {{226, 127}, {6, 85}};
            for (unsigned k = 0; k < 2; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56;
                memset(m, 0, 56); m[1] = 10; m[3] = 5; p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 24; ++seed) {
                make_party(party, 1, 50, 1, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 226; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10;
                f->stages[0] = cases[i].atk; f->stages[6] = cases[i].eva;
                if (!cases[i].reserve) b.party[1][1 - b.active[1][0]].hp = 0;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            if (cases[i].want != (picks == 24 ? 2 : picks ? 1 : 0)) fprintf(stderr, "pass score case %u: %u\n", i, picks);
            CHECK(cases[i].want == (picks == 24 ? 2 : picks ? 1 : 0));
        }
    }
    {   /* Curse (174), Assist (274), Knock Off (282) against a move worth 0:
         * 2 always picked, 1 a tie, 0 never. */
        static const struct { uint16_t move; uint8_t value, hit, see, types, ability, limit; uint8_t ghost; uint8_t hp; int8_t atk, def, spe, y_atk, y_def, y_spe; uint8_t cursed, hidden, item, off, sticky, mates, want; } cases[] = {
            /* a Ghost: +5 from half its HP up, -5 below, +15 from a quarter down */
            {174, 1, 1, 1, 1, 0, 43, 1, 100, .want = 2}, {174, 1, 1, 1, 1, 0, 43, 1, 50, .want = 2}, {174, 1, 1, 1, 1, 0, 43, 1, 49, .want = 0},
            {174, 1, 1, 1, 1, 0, 43, 1, 26, .want = 0}, {174, 1, 1, 1, 1, 0, 43, 1, 25, .want = 2}, {174, 0, 1, 1, 1, 0, 43, 1, 25, .want = 1},
            {174, 1, 1, 1, 1, 0, 43, 1, 100, .cursed = 1, .want = 0}, {174, 1, 1, 1, 1, 0, 43, 1, 100, .hidden = 1, .want = 0},
            {174, 1, 1, 0, 1, 0, 43, 1, 100, .cursed = 1, .want = 2}, {174, 1, 0, 1, 1, 0, 43, 1, 100, .hidden = 1, .want = 2},
            {174, 1, 1, 1, 0, 0, 43, 1, 40, .want = 2},   /* its types unseen: as any other */
            /* any other: +20 while the stages add up to less than AI +0xF, else -20 */
            {174, 1, 1, 1, 1, 0, 43, 0, 100, .want = 2}, {174, 1, 1, 1, 1, 0, 42, 0, 100, .want = 0}, {174, 1, 1, 1, 1, 0, 43, 0, 100, .atk = 1, .want = 0},
            {174, 1, 1, 1, 1, 0, 43, 0, 100, .cursed = 1, .want = 2}, {174, 0, 1, 1, 1, 0, 43, 0, 100, .want = 1},
            {174, 1, 1, 1, 1, 0, 60, 0, 100, .atk = 6, .def = 6, .spe = -6, .want = 0}, {174, 1, 0, 1, 1, 0, 60, 0, 100, .atk = 6, .def = 6, .spe = -6, .want = 2},
            {174, 1, 1, 1, 1, 0, 60, 0, 100, .atk = 6, .def = 6, .spe = -5, .want = 2}, {174, 1, 1, 1, 1, 0, 60, 0, 100, .atk = 5, .def = 6, .spe = -6, .want = 2},
            {174, 1, 1, 1, 1, 0, 60, 0, 100, .atk = 6, .def = 5, .spe = -6, .want = 2},
            {174, 1, 1, 1, 1, 0, 43, 0, 100, .y_atk = 6, .y_def = 6, .y_spe = -6, .want = 0}, {174, 1, 1, 1, 1, 0, 43, 0, 100, .y_atk = 5, .y_def = 6, .y_spe = -6, .want = 2},
            {174, 1, 1, 1, 1, 0, 43, 0, 100, .y_atk = 6, .y_def = 5, .y_spe = -6, .want = 2}, {174, 1, 1, 1, 1, 0, 43, 0, 100, .y_atk = 6, .y_def = 6, .y_spe = -5, .want = 2},
            /* +5, with somebody's move to call */
            {274, 1, 1, 1, 1, 0, 43, 0, 100, .mates = 1, .want = 2}, {274, 1, 1, 1, 1, 0, 43, 0, 100, .want = 0},
            {274, 1, 0, 1, 1, 0, 43, 0, 100, .want = 2}, {274, 0, 1, 1, 1, 0, 43, 0, 100, .mates = 1, .want = 1},
            /* +10 for an item to lose, -10 for Sticky Hold (AI +0xC to see it) */
            {282, 1, 1, 1, 1, 1, 43, 0, 100, .item = 1, .want = 2}, {282, 1, 1, 1, 1, 1, 43, 0, 100, .want = 1}, {282, 1, 1, 1, 1, 1, 43, 0, 100, .item = 1, .off = 1, .want = 1},
            {282, 1, 1, 1, 1, 1, 43, 0, 100, .item = 1, .sticky = 1, .want = 1}, {282, 1, 1, 1, 1, 1, 43, 0, 100, .sticky = 1, .want = 0},
            {282, 1, 1, 1, 1, 0, 43, 0, 100, .item = 1, .sticky = 1, .want = 2}, {282, 0, 1, 1, 1, 1, 43, 0, 100, .item = 1, .want = 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].see; row1[0xB] = cases[i].types; row1[0xC] = cases[i].ability;
            row1[0xF] = cases[i].limit; row1[0x19] = 0; row1[0xE] = 0;
            /* no power: what is under test is the value, not the damage */
            static const struct { uint16_t id, effect; uint8_t type, range; } rows[] = {{174, 109, 9, 0}, {274, 180, 0, 1}, {282, 188, 17, 0}, {6, 85, 0, 5}, {5, 0, 0, 0}};
            for (unsigned k = 0; k < 5; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56;
                memset(m, 0, 56); m[1] = 10; m[2] = rows[k].type; m[3] = rows[k].range; m[14] = k == 4; p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 24; ++seed) {
                make_party(party, 1, 50, 1, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *g = &b.party[1][1 - b.active[1][0]], *y = &b.party[0][0]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10;
                memset(g->moves, 0, sizeof g->moves); g->moves[0] = cases[i].mates ? 5 : 6; g->pp[0] = 10;
                f->types[0] = 0; f->types[1] = cases[i].ghost ? 7 : 0; f->max_hp = 101; f->hp = cases[i].hp;
                f->stages[0] = cases[i].atk; f->stages[1] = cases[i].def; f->stages[4] = cases[i].spe;
                y->stages[0] = cases[i].y_atk; y->stages[1] = cases[i].y_def; y->stages[4] = cases[i].y_spe;
                y->cursed = cases[i].cursed; y->vanish = cases[i].hidden; y->held_item = cases[i].item ? 200 : 0; y->knocked_off = cases[i].off;
                y->ability = cases[i].sticky ? 0x3C : 0;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            if (cases[i].want != (picks == 24 ? 2 : picks ? 1 : 0)) fprintf(stderr, "round 87 score case %u: %u\n", i, picks);
            CHECK(cases[i].want == (picks == 24 ? 2 : picks ? 1 : 0));
        }
    }
    {   /* Perish Song (195), Spite (180), Role Play (272), the same way. */
        enum { NONE = 0, KNOWN = 9, GONE = 8, STOPPED = 0xFFFF, STRUGGLES = 165, UNREAD = 0x165, EMPTY = 0x163 };
        static const struct { uint16_t move, last; uint8_t value, hit, see, ability, base_pp, left, mine, theirs, count, deaf, hidden, wonder, pair, count2, want; } cases[] = {
            /* +20 while there is a foe it would take */
            {195, 0, 1, 1, 1, 1, .want = 2}, {195, 0, 0, 1, 1, 1, .want = 2}, {195, 0, 1, 1, 1, 1, .count = 2, .want = 0}, {195, 0, 1, 1, 0, 1, .count = 2, .want = 2},
            {195, 0, 1, 0, 1, 1, .count = 2, .want = 2}, {195, 0, 1, 1, 1, 1, .deaf = 1, .want = 0}, {195, 0, 1, 1, 1, 0, .deaf = 1, .want = 2},
            {195, 0, 1, 1, 1, 1, .count = 2, .pair = 1, .want = 2}, {195, 0, 1, 1, 1, 1, .count2 = 2, .pair = 1, .want = 2},
            {195, 0, 1, 1, 1, 1, .count = 2, .count2 = 2, .pair = 1, .want = 0},
            /* +20 up to 5 PP, +10 up to 10, for the faster species only */
            {180, KNOWN, 1, 1, 1, 1, 5, 4, 60, 50, .want = 2}, {180, KNOWN, 1, 1, 1, 1, 10, 4, 60, 50, .want = 2}, {180, KNOWN, 1, 1, 1, 1, 11, 4, 60, 50, .want = 1},
            {180, KNOWN, 0, 1, 1, 1, 5, 4, 60, 50, .want = 1}, {180, KNOWN, 1, 1, 1, 1, 5, 4, 50, 50, .want = 1}, {180, KNOWN, 1, 1, 1, 1, 5, 4, 50, 60, .want = 1},
            {180, KNOWN, 1, 1, 1, 1, 5, 1, 60, 50, .want = 2}, {180, KNOWN, 1, 1, 1, 1, 5, 0, 60, 50, .want = 0}, {180, KNOWN, 1, 0, 1, 1, 5, 0, 60, 50, .want = 2},
            {180, NONE, 1, 1, 1, 1, 5, 4, 60, 50, .want = 0}, {180, NONE, 1, 0, 1, 1, 5, 4, 60, 50, .want = 1}, {180, STOPPED, 1, 1, 1, 1, 5, 4, 60, 50, .want = 0},
            {180, STOPPED, 1, 0, 1, 1, 5, 4, 60, 50, .want = 1}, {180, STRUGGLES, 1, 1, 1, 1, 5, 4, 60, 50, .want = 0}, {180, STRUGGLES, 1, 0, 1, 1, 5, 4, 60, 50, .want = 2},
            {180, UNREAD, 1, 1, 1, 1, 5, 4, 60, 50, .want = 0}, {180, UNREAD, 1, 0, 1, 1, 5, 4, 60, 50, .want = 1}, {180, EMPTY, 1, 0, 1, 1, 5, 4, 60, 50, .want = 1},
            {180, GONE, 1, 1, 1, 1, 5, 4, 60, 50, .want = 0}, {180, KNOWN, 1, 1, 1, 1, 5, 4, 60, 50, .hidden = 1, .want = 0}, {180, KNOWN, 1, 1, 0, 1, 5, 4, 60, 50, .hidden = 1, .want = 2},
            /* 0..20 at random, never on Wonder Guard */
            {272, 0, 0, 1, 1, 1, .want = 1}, {272, 0, 1, 1, 1, 1, .wonder = 1, .want = 0}, {272, 0, 1, 1, 1, 0, .wonder = 1, .want = 3}, {272, 0, 1, 0, 1, 1, .wonder = 1, .want = 3},
            {272, 0, 1, 1, 1, 1, .want = 3}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, !cases[i].pair, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].see; row1[0xC] = cases[i].ability; row1[0x19] = 0; row1[0xE] = 0;
            static const struct { uint16_t id, effect; uint8_t range; } rows[] = {{195, 114, 5}, {180, 100, 0}, {272, 178, 0}, {6, 85, 5}, {9, 0, 0}, {8, 0, 0}, {165, 0, 0}, {UNREAD, 0, 0}, {EMPTY, 0, 0}};
            for (unsigned k = 0; k < 9; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56;
                memset(m, 0, 56); m[1] = k > 3 ? cases[i].base_pp : 10; m[3] = rows[k].range; p16(m + 26, rows[k].effect);}
            if (cases[i].base_pp == 5) p32(pack.bytes + pack.ai_value_at + 0x198 * 4, 0);   /* 0x197 alone */
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10;
                f->species = 1; y->species = 2;
                p16(pack.bytes + pack.species_at + 1 * 284 + 0x8E, cases[i].mine); p16(pack.bytes + pack.species_at + 2 * 284 + 0x8E, cases[i].theirs);
                y->moves[1] = cases[i].last == UNREAD ? UNREAD : KNOWN; y->pp[1] = cases[i].left; y->last_move = y->carried = cases[i].last;
                y->perish = cases[i].count; y->ability = cases[i].deaf ? 0x2B : cases[i].wonder ? 0x19 : 0; y->vanish = cases[i].hidden;
                if (cases[i].pair) b.party[0][b.active[0][1]].perish = cases[i].count2;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            /* 3: nearly always, a tie on a draw of 0 */
            int ok = cases[i].want == 3 ? picks > 48 : cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0) && (cases[i].want != 1 || (picks > 12 && picks < 48));
            if (!ok) fprintf(stderr, "round 88 score case %u: %u\n", i, picks);
            CHECK(ok);
        }
        /* Role Play's draw comes at the scoring, whatever it is worth. */
        uint64_t draws[2];
        for (unsigned v = 0; v < 2; ++v) {
            load(1, 1, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40; row1[0x13] = (uint8_t)v; row1[0x19] = 0; row1[0xE] = 0;
            uint8_t *m = pack.bytes + 128 + 272 * 56; memset(m, 0, 56); m[1] = 10; p16(m + 26, 178);
            make_party(party, 1, 50, 1, 0);
            CHECK(c3_general_battle_begin(&b, &pack, 0, party, 5, error));
            C3GeneralMon *f = &b.party[1][b.active[1][0]]; C3GeneralCommand k;
            memset(f->moves, 0, sizeof f->moves); f->moves[0] = 272; f->pp[0] = 10;
            const uint64_t from = b.rng.draws; CHECK(c3_general_battle_choose(&b, &pack, 2, &k)); draws[v] = b.rng.draws - from;
        }
        CHECK(draws[1] == draws[0] + 1);   /* the move's alone: the target's asks for no worth */
    }
    {   /* Spikes (191) and Roar (46), each value code alone. */
        static const struct { uint16_t move, only; uint8_t value, hit, see, laid, stat; int8_t stage; uint8_t identified, want; } cases[] = {
            {191, 0x1C4, 1, 1, 1, 0, .want = 2}, {191, 0x1C5, 1, 1, 1, 1, .want = 2}, {191, 0x1C6, 1, 1, 1, 2, .want = 2}, {191, 0x1C4, 1, 1, 1, 1, .want = 1},
            {191, 0x1C4, 0, 1, 1, 0, .want = 1}, {191, 0x1C4, 1, 1, 1, 3, .want = 0}, {191, 0x1C6, 1, 0, 1, 3, .want = 1},
            {46, 0x1AD, 1, 1, 1, 0, .want = 1}, {46, 0x1AD, 1, 1, 1, 1, .want = 2}, {46, 0x1AE, 1, 1, 1, 2, .want = 2}, {46, 0x1AF, 1, 1, 1, 3, .want = 2}, {46, 0x1AF, 0, 1, 1, 3, .want = 1},
            {46, 0x1AC, 1, 1, 1, 0, 0, 2, .want = 2}, {46, 0x1AC, 1, 1, 1, 0, 1, 2, .want = 2}, {46, 0x1AC, 1, 1, 1, 0, 2, 2, .want = 2}, {46, 0x1AC, 1, 1, 1, 0, 3, 2, .want = 2},
            {46, 0x1AC, 1, 1, 1, 0, 4, 2, .want = 2}, {46, 0x1AC, 1, 1, 1, 0, 5, 6, .want = 2}, {46, 0x1AC, 1, 1, 1, 0, 6, 2, .want = 2}, {46, 0x1AC, 1, 1, 1, 0, 0, 1, .want = 1},
            {46, 0x1AC, 1, 1, 1, 0, 6, 2, 1, .want = 1}, {46, 0x1AC, 1, 1, 0, 0, 6, 2, 1, .want = 2}, {46, 0x1AC, 1, 1, 1, 0, 5, 2, 1, .want = 2}, {46, 0x1AC, 0, 1, 1, 0, 0, 6, .want = 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            static const unsigned codes[] = {0x1AC, 0x1AD, 0x1AE, 0x1AF, 0x1C4, 0x1C5, 0x1C6};
            for (unsigned k = 0; k < 7; ++k) if (codes[k] != cases[i].only) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].see; row1[0x19] = 0; row1[0xE] = 0;
            static const struct { uint16_t id, effect; uint8_t range; } rows[] = {{191, 112, 7}, {46, 28, 0}, {6, 85, 5}};
            for (unsigned k = 0; k < 3; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[3] = rows[k].range; p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10;
                b.spikes[0] = cases[i].laid; b.spikes[1] = cases[i].laid ? 0 : 3;
                y->stages[cases[i].stat] = cases[i].stage; y->identified = cases[i].identified;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "round 89 score case %u: %u\n", i, picks);
            CHECK(ok);
        }
    }
    {   /* Snatch (289), each value code alone. */
        static const struct { uint16_t only, last; uint8_t value, at; uint16_t species, own; uint8_t want; } cases[] = {
            {0x1A9, 14, 1, 52, 0, 0, 2}, {0x1A9, 14, 1, 53, 0, 0, 2}, {0x1A9, 14, 1, 54, 0, 0, 2}, {0x1A9, 14, 1, 51, 0, 0, 1}, {0x1A9, 14, 0, 52, 0, 0, 1},
            {0x1A9, 0, 1, 52, 0, 0, 1}, {0x1A9, 0xFFFF, 1, 52, 0, 0, 1}, {0x1A9, 0x163, 1, 52, 0, 0, 1}, {0x1A9, 0x165, 1, 52, 0, 0, 1},
            {0x1AA, 0, 1, 52, 0x12E, 0, 2}, {0x1AA, 0, 1, 52, 0xD4, 0, 2}, {0x1AA, 0, 1, 52, 0x177, 0, 2}, {0x1AA, 0, 1, 52, 0x12F, 0, 1}, {0x1AA, 0, 0, 52, 0x12E, 0, 1},
            {0x1AB, 0, 1, 52, 0, 289, 0}, {0x1AB, 0, 1, 52, 0, 14, 1}, {0x1AB, 289, 1, 52, 0, 0, 1}, {0x1AB, 0, 0, 52, 0, 289, 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            for (unsigned k = 0x1A9; k <= 0x1AB; ++k) if (k != cases[i].only) p32(pack.bytes + pack.ai_value_at + k * 4, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = 1; row1[5] = 1; row1[0x19] = 0; row1[0xE] = 0;
            static const struct { uint16_t id, effect; uint8_t range; } rows[] = {{289, 195, 1}, {6, 85, 5}, {14, 50, 5}, {0x163, 0, 5}, {0x165, 0, 5}};
            for (unsigned k = 0; k < 5; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[3] = rows[k].range; p16(m + 26, rows[k].effect); if (k > 1) m[cases[i].at] = 4;}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 289; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10;
                y->last_move = y->carried = cases[i].last; f->last_move = f->carried = cases[i].own; if (cases[i].species) y->species = cases[i].species;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "round 90 score case %u: %u\n", i, picks);
            CHECK(ok);
        }
    }
    {   /* Belly Drum, the Stockpile moves, Lock-On and what follows it, each
         * value code alone: own is the user's, foe the target's state. */
        enum { L_HALF = 1, L_FULL = 2, L_ATK6 = 4, L_ATK2 = 8, L_FOLLOW = 16, L_DRY = 32, L_DOWN = 64, L_SLOW = 128, L_FAST = 256, L_GHOST = 512, L_PAR = 1024, L_CONF = 2048, L_BLIND = 4096, L_ATK1 = 8192 };
        static const struct { uint16_t move, only; uint8_t value, hit, see, stock, lock, ability; uint16_t how; uint8_t want; } cases[] = {
            {187, 0x210, 1, 1, 1, .want = 2}, {187, 0x210, 0, 1, 1, .want = 1}, {187, 0x210, 1, 1, 1, .how = L_ATK2, .want = 1}, {187, 0x210, 1, 1, 1, .how = L_ATK1, .want = 2},
            {187, 0x212, 1, 1, 1, .how = L_ATK2, .want = 0}, {187, 0x212, 1, 1, 1, .how = L_ATK1, .want = 1}, {187, 0x212, 0, 1, 1, .how = L_ATK2, .want = 1},
            {187, 0x211, 1, 1, 1, .how = L_FOLLOW, .want = 2}, {187, 0x211, 1, 1, 1, .want = 1}, {187, 0x211, 1, 1, 1, .how = L_FOLLOW | L_DRY, .want = 1}, {187, 0x211, 1, 1, 1, .how = L_FOLLOW | L_DOWN, .want = 1},
            {187, 0x213, 1, 0, 1, .how = L_HALF, .want = 0}, {187, 0x213, 1, 0, 1, .want = 1}, {187, 0, 1, 1, 1, .how = L_HALF, .want = 0}, {187, 0, 1, 1, 1, .how = L_ATK6, .want = 0}, {187, 0, 1, 0, 1, .how = L_ATK6, .want = 1},
            {254, 0x1D4, 1, 1, 1, 0, .want = 2}, {254, 0x1D4, 1, 1, 1, 1, .want = 1}, {254, 0x1D5, 1, 1, 1, 1, .want = 2}, {254, 0x1D6, 1, 1, 1, 2, .want = 2}, {254, 0x1D4, 0, 1, 1, 0, .want = 1},
            {254, 0, 1, 1, 1, 3, .want = 0}, {254, 0, 1, 0, 1, 3, .want = 1}, {254, 0x1D4, 1, 1, 0, 3, .want = 2},
            {255, 0, 1, 1, 1, 1, .want = 1}, {255, 0, 1, 1, 1, 0, .want = 0}, {255, 0, 1, 0, 1, 0, .want = 1}, {255, 0, 1, 1, 1, 1, .how = L_GHOST, .want = 0}, {255, 0, 1, 1, 0, 3, .want = 0},
            {256, 0x147, 1, 1, 1, 1, .how = L_HALF, .want = 2}, {256, 0x147, 1, 1, 1, 1, .want = 1}, {256, 0x147, 0, 1, 1, 1, .how = L_HALF, .want = 1}, {256, 0, 1, 1, 1, 0, .want = 0}, {256, 0, 1, 1, 1, 1, .how = L_FULL, .want = 0},
            {256, 0, 1, 0, 1, 0, .how = L_FULL, .want = 1},
            {199, 0x179, 1, 1, 1, .want = 2}, {199, 0x179, 1, 1, 1, .lock = 3, .want = 1}, {199, 0x179, 1, 1, 1, .lock = 4, .want = 1}, {199, 0x17A, 1, 1, 1, .lock = 3, .want = 0}, {199, 0x17A, 1, 1, 1, .lock = 4, .want = 1},
            {199, 0x17A, 1, 1, 1, .want = 1}, {199, 0x179, 0, 1, 1, .want = 1}, {199, 0x179, 1, 1, 0, .lock = 3, .want = 2},
            {192, 0x108, 1, 1, 1, .lock = 3, .want = 2}, {192, 0x108, 1, 1, 1, .lock = 4, .want = 1}, {192, 0x108, 1, 1, 0, .lock = 3, .want = 1}, {192, 0x108, 0, 1, 1, .lock = 3, .want = 1},
            {192, 0x107, 1, 1, 1, .how = L_SLOW, .want = 2}, {192, 0x107, 1, 1, 1, .want = 1}, {192, 0x107, 1, 1, 1, .how = L_FAST, .want = 1},
            {192, 0x109, 1, 1, 1, .how = L_PAR, .want = 0}, {192, 0x109, 1, 1, 0, .how = L_PAR, .want = 1}, {192, 0x109, 1, 1, 1, .ability = 7, .want = 0}, {192, 0x109, 1, 1, 1, .ability = 0x13, .want = 0},
            {192, 0x109, 1, 1, 1, .ability = 7, .how = L_BLIND, .want = 1}, {192, 0x109, 1, 1, 1, .want = 1},
            {223, 0x10A, 1, 1, 1, .lock = 3, .want = 2}, {223, 0x10A, 1, 1, 1, .want = 1}, {223, 0x10B, 1, 1, 1, .want = 2}, {223, 0x10B, 0, 1, 1, .want = 1},
            {223, 0x10C, 1, 1, 1, .how = L_CONF, .want = 0}, {223, 0x10C, 1, 1, 0, .how = L_CONF, .want = 1}, {223, 0x10C, 1, 1, 1, .ability = 0x14, .want = 0}, {223, 0x10C, 1, 1, 1, .ability = 0x14, .how = L_BLIND, .want = 1}, {223, 0x10C, 1, 1, 1, .want = 1}};
        static const uint16_t codes[] = {0x210, 0x211, 0x212, 0x213, 0x1D4, 0x1D5, 0x1D6, 0x147, 0x179, 0x17A, 0x107, 0x108, 0x109, 0x10A, 0x10B, 0x10C, 0x44, 0x45, 0x46, 0x47, 0x42};
        static const struct { uint16_t id, effect, power; uint8_t range; } rows[] = {{187, 142, 0, 5}, {254, 160, 0, 5}, {255, 161, 100, 0}, {256, 162, 0, 5}, {199, 94, 0, 0}, {192, 6, 100, 0}, {223, 76, 100, 0}, {6, 85, 0, 5}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const unsigned how = cases[i].how;
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) if (codes[k] != cases[i].only) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].see; row1[0xC] = !(how & L_BLIND); row1[0xB] = 1; row1[0xF] = 44; row1[0x19] = 0; row1[0xE] = 0;
            p32(pack.bytes + pack.ai_value_at + 0x40 * 4, 0); p32(pack.bytes + pack.ai_value_at + 0x3F * 4, 0);
            for (unsigned k = 0; k < sizeof rows / sizeof *rows; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[3] = rows[k].range; m[4] = 100; p16(m + 22, rows[k].power); p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10;
                f->max_hp = 101; f->hp = how & L_HALF ? 50 : how & L_FULL ? 101 : 51; f->stockpile = cases[i].stock;
                f->stages[0] = how & L_ATK6 ? 6 : how & L_ATK2 ? 2 : how & L_ATK1 ? 1 : 0;
                y->types[0] = y->types[1] = how & L_GHOST ? 7 : 0; y->locked_by = cases[i].lock; y->locked_turns = cases[i].lock ? 1 : 0; y->ability = cases[i].ability;
                y->status = how & L_PAR ? C3_GB_PARALYSIS : 0; y->confusion = how & L_CONF ? 3 : 0;
                if (how & (L_FOLLOW)) {
                    b.active_count = 2; b.party_count[1] = 2; b.active[1][1] = b.active[1][0] ? 0 : 1; C3GeneralMon *o = &b.party[1][b.active[1][1]];
                    *o = *f; o->hp = how & L_DOWN ? 0 : 10; o->moves[3] = 266; o->pp[3] = how & L_DRY ? 0 : 5; b.active[0][1] = 255;
                }
                f->species = how & L_FAST ? 1 : 2; y->species = how & L_SLOW ? 1 : 2;   /* base Speed 81 and 80 */
                p16(pack.bytes + pack.species_at + 1 * 284 + 0x8E, 81); p16(pack.bytes + pack.species_at + 2 * 284 + 0x8E, 80);
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "round 91 score case %u: %u\n", i, picks);
            CHECK(ok);
        }
        /* Spit Up's estimate goes by the stock the trainer sees. */
        for (unsigned i = 0; i < 4; ++i) {
            load(1, 1, 0); const uint8_t stock = i == 0 ? 1 : i == 3 ? 0 : 2; unsigned picks = 0;
            uint8_t *row1 = pack.bytes + pack.ai_at + 40; row1[0x13] = 0; row1[0x15] = 0; row1[5] = i != 2; row1[0xE] = 1; row1[0x19] = 0;
            for (unsigned k = 0; k < 2; ++k) {uint8_t *m = pack.bytes + 128 + (k ? 6 : 255) * 56; memset(m, 0, 56); m[1] = 10; m[4] = 100; p16(m + 22, k ? 150 : 100); p16(m + 26, k ? 0 : 161);}
            for (uint32_t seed = 0; seed < 30; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 255; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10; f->stockpile = stock; y->hp = y->max_hp = 9999; y->types[0] = y->types[1] = 0;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k)); picks += k.slot == 0;
            }
            CHECK(picks == (i == 1 ? 30u : 0u));
        }
    }
    {   /* Hidden Power, Pain Split, Memento, Refresh and the bells, each
         * value code alone. foe: the target's types and ability. */
        enum { H_BENCH = 1, H_DOWN = 2, H_BLIND = 4, H_MIST = 8, H_ATK = 16, H_SPA = 32, H_UNTYPED = 64, H_DARK = 128, H_DEAF = 256, H_DEAF_COPY = 512, H_FAINTED = 1024 };
        static const struct { uint16_t move, only; uint8_t value, hit, see; uint16_t own, foe; uint8_t status, type, ability; uint16_t how; uint8_t want; } cases[] = {
            {237, 0x55, 1, 1, 1, 100, 100, .want = 2}, {237, 0x55, 0, 1, 1, 100, 100, .want = 1}, {237, 0, 1, 1, 1, 100, 100, .want = 1},
            {237, 0, 1, 1, 1, 100, 100, .type = 7, .want = 0}, {237, 0, 1, 0, 1, 100, 100, .type = 7, .want = 1}, {237, 0, 1, 1, 1, 100, 100, .type = 17, .how = H_DARK, .want = 1},
            {237, 0, 1, 1, 1, 100, 100, .type = 7, .how = H_DARK, .want = 1}, {237, 0, 1, 1, 1, 100, 100, .type = 7, .how = H_UNTYPED, .want = 1},
            {237, 0x40, 1, 0, 1, 100, 100, .type = 7, .want = 0}, {237, 0x40, 1, 0, 1, 100, 100, .type = 7, .how = H_DARK, .want = 1},
            {220, 0x17D, 1, 1, 1, 30, 90, .want = 2}, {220, 0x17D, 1, 1, 1, 31, 90, .want = 1}, {220, 0x17D, 0, 1, 1, 30, 90, .want = 1}, {220, 0x17C, 1, 1, 1, 45, 90, .want = 2}, {220, 0x17C, 1, 1, 1, 46, 90, .want = 1}, {220, 0x17C, 1, 1, 1, 30, 90, .want = 1},
            {220, 0x17F, 1, 1, 1, 90, 30, .want = 0}, {220, 0x17F, 1, 1, 1, 90, 31, .want = 1}, {220, 0x17E, 1, 1, 1, 90, 45, .want = 0}, {220, 0x17E, 1, 1, 1, 90, 46, .want = 1}, {220, 0x17E, 1, 1, 1, 90, 30, .want = 1},
            {220, 0x44, 1, 1, 1, 100, 100, .want = 2}, {220, 0x40, 1, 1, 1, 100, 100, .type = 7, .want = 0}, {220, 0x40, 1, 1, 1, 100, 100, .want = 1},
            {262, 0x199, 1, 1, 1, 50, 100, .want = 2}, {262, 0x199, 1, 1, 1, 51, 100, .want = 1}, {262, 0x19A, 1, 1, 1, 30, 100, .want = 2}, {262, 0x19B, 1, 1, 1, 10, 100, .want = 2}, {262, 0x19B, 1, 1, 1, 11, 100, .want = 1}, {262, 0x199, 0, 1, 1, 50, 100, .want = 1},
            {262, 0, 1, 1, 1, 100, 100, .how = H_ATK | H_SPA, .want = 0}, {262, 0, 1, 0, 1, 100, 100, .how = H_ATK | H_SPA, .want = 1}, {262, 0, 1, 1, 1, 100, 100, .how = H_ATK, .want = 1}, {262, 0, 1, 1, 1, 100, 100, .how = H_SPA, .want = 1},
            {262, 0, 1, 1, 1, 100, 100, .how = H_MIST, .want = 0}, {262, 0, 1, 1, 1, 100, 100, .ability = 0x1D, .want = 0}, {262, 0, 1, 1, 1, 100, 100, .ability = 0x49, .want = 0}, {262, 0, 1, 1, 1, 100, 100, .ability = 0x1D, .how = H_BLIND, .want = 1},
            {262, 0, 1, 1, 1, 100, 100, .ability = 0x34, .want = 1}, {262, 0, 1, 1, 1, 100, 100, .ability = 0x34, .how = H_SPA, .want = 0}, {262, 0, 1, 1, 1, 100, 100, .ability = 0x34, .how = H_ATK, .want = 1},
            {287, 0x160, 1, 1, 1, 100, 100, C3_GB_POISON, .want = 2}, {287, 0x160, 1, 1, 1, 100, 100, C3_GB_TOXIC, .want = 2}, {287, 0x160, 1, 1, 1, 100, 100, C3_GB_BURN, .want = 2}, {287, 0x160, 1, 1, 1, 100, 100, C3_GB_PARALYSIS, .want = 2},
            {287, 0, 1, 1, 1, 100, 100, .want = 0}, {287, 0x160, 1, 1, 1, 100, 100, C3_GB_SLEEP, .want = 0}, {287, 0x160, 1, 1, 1, 100, 100, C3_GB_FREEZE, .want = 0}, {287, 0x160, 1, 0, 1, 100, 100, C3_GB_SLEEP, .want = 2}, {287, 0x160, 1, 0, 1, 100, 100, .want = 1},
            {287, 0x160, 0, 1, 1, 100, 100, C3_GB_POISON, .want = 1}, {287, 0x160, 1, 1, 0, 100, 100, C3_GB_POISON, .want = 0},
            {215, 0x161, 1, 1, 1, 100, 100, C3_GB_POISON, .want = 2}, {215, 0x161, 1, 1, 1, 100, 100, .how = H_BENCH, .want = 2}, {215, 0, 1, 1, 1, 100, 100, .want = 0}, {215, 0, 1, 0, 1, 100, 100, .want = 1}, {215, 0x161, 1, 1, 1, 100, 100, .how = H_BENCH | H_FAINTED, .want = 0},
            {215, 0x161, 0, 1, 1, 100, 100, .how = H_BENCH, .want = 1}, {215, 0x161, 1, 1, 0, 100, 100, .how = H_BENCH, .want = 0},
            {215, 0x161, 1, 1, 1, 100, 100, .how = H_BENCH | H_DEAF, .want = 0}, {215, 0x161, 1, 0, 1, 100, 100, .how = H_BENCH | H_DEAF, .want = 2}, {215, 0x161, 1, 1, 1, 100, 100, .how = H_BENCH | H_DEAF | H_BLIND, .want = 2}, {215, 0x161, 1, 1, 1, 100, 100, .how = H_BENCH | H_DEAF_COPY, .want = 2},
            {312, 0x161, 1, 1, 1, 100, 100, .how = H_BENCH | H_DEAF, .want = 2}, {312, 0x161, 1, 1, 1, 100, 100, C3_GB_SLEEP, .want = 2}, {312, 0, 1, 1, 1, 100, 100, .want = 0}};
        static const uint16_t codes[] = {0x55, 0x17C, 0x17D, 0x17E, 0x17F, 0x199, 0x19A, 0x19B, 0x160, 0x161, 0x3F, 0x40, 0x42, 0x44, 0x45, 0x46, 0x47};
        static const struct { uint16_t id, effect, power; uint8_t range; } rows[] = {{237, 135, 1, 0}, {220, 91, 0, 0}, {262, 168, 0, 0}, {287, 193, 0, 5}, {215, 102, 0, 5}, {312, 102, 0, 5}, {6, 85, 0, 5}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const unsigned how = cases[i].how;
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) if (codes[k] != cases[i].only) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].see; row1[0xC] = !(how & H_BLIND); row1[0xB] = !(how & H_UNTYPED); row1[0xF] = 44; row1[0x19] = 0; row1[0xE] = 1;
            p16(pack.bytes + pack.types_at + 1 * 44 + 8 + 7 * 2, 0x43);   /* Fighting has no effect on a Ghost */
            for (unsigned k = 0; k < sizeof rows / sizeof *rows; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[3] = rows[k].range; m[4] = 100; p16(m + 22, rows[k].power); p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][b.active[0][0]], *o = &b.party[1][3]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10;
                f->max_hp = y->max_hp = 100; f->hp = cases[i].own; y->hp = cases[i].foe; f->status = cases[i].status; f->ability = 0;
                memset(f->ivs, how & H_DARK ? 31 : 0, 6);
                y->types[0] = y->types[1] = cases[i].type; y->ability = cases[i].ability; y->stages[0] = how & H_ATK ? -6 : 0; y->stages[2] = how & H_SPA ? -6 : 0; b.mist[0] = how & H_MIST ? 5 : 0;
                b.party_count[1] = 4; *o = *f; o->status = how & H_BENCH ? C3_GB_BURN : 0; o->hp = how & H_FAINTED ? 0 : 10; o->ability = how & (H_DEAF | H_DEAF_COPY) ? 0x2B : 0; o->own_ability = how & H_DEAF_COPY ? 1 : 0;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "round 92 score case %u: %u\n", i, picks);
            CHECK(ok);
        }
    }
    {   /* Vital Throw, Flame Wheel, Snore, Imprison, Skill Swap and Magic Coat, each
         * value code alone. x: the trainer's own, y: its target. */
        enum { Q_KNOWN = 1, Q_BLIND = 2, Q_SHARED = 4, Q_SEALED = 8, Q_UNTYPED = 16, Q_SHARED_BLANK = 32, Q_DOWN = 64, Q_STALE = 128 };
        static const struct { uint16_t move, only; uint8_t value, hit, see; int8_t acc, eva; uint8_t xs, turns, ys, xa, ya, type, chance, how, want; } cases[] = {
            {233, 0x58, 1, 1, 1, .eva = 1, .want = 2}, {233, 0x58, 1, 1, 1, .want = 1}, {233, 0x58, 1, 1, 1, .acc = -1, .want = 1}, {233, 0x58, 1, 1, 1, .eva = 1, .how = Q_KNOWN, .want = 1}, {233, 0x58, 1, 1, 0, .eva = 1, .how = Q_KNOWN, .want = 2}, {233, 0x58, 0, 1, 1, .eva = 1, .want = 1},
            {233, 0x59, 1, 1, 1, .acc = -1, .want = 2}, {233, 0x59, 1, 1, 1, .want = 1}, {233, 0x59, 1, 1, 1, .eva = 1, .want = 1}, {233, 0x5A, 1, 1, 1, .want = 0}, {233, 0x5A, 0, 1, 1, .want = 1},
            {233, 0, 1, 1, 1, .type = 7, .want = 0}, {233, 0, 1, 0, 1, .type = 7, .want = 1}, {233, 0, 1, 1, 1, .type = 7, .how = Q_UNTYPED, .want = 1},
            {172, 0xF6, 1, 1, 1, .xs = C3_GB_FREEZE, .want = 2}, {172, 0xF6, 1, 1, 1, .want = 1}, {172, 0xF6, 1, 1, 1, .xs = C3_GB_BURN, .want = 1}, {172, 0xF6, 1, 1, 0, .xs = C3_GB_FREEZE, .want = 1}, {172, 0xF6, 0, 1, 1, .xs = C3_GB_FREEZE, .want = 1},
            {172, 0xF7, 1, 1, 1, .chance = 10, .want = 2}, {172, 0xF7, 1, 1, 1, .chance = 4, .want = 1}, {172, 0xF7, 0, 1, 1, .chance = 10, .want = 1},
            {172, 0xF9, 1, 1, 1, .ys = C3_GB_FREEZE, .want = 0}, {172, 0xF9, 1, 1, 1, .ys = C3_GB_BURN, .want = 1}, {172, 0xF9, 1, 1, 0, .ys = C3_GB_FREEZE, .want = 1},
            {172, 0xFA, 1, 1, 1, .ys = C3_GB_BURN, .chance = 10, .want = 0}, {172, 0xFA, 1, 1, 0, .ys = C3_GB_BURN, .chance = 10, .want = 1}, {172, 0xFA, 1, 1, 1, .chance = 10, .want = 1}, {172, 0xFA, 1, 1, 1, .ys = C3_GB_BURN, .chance = 4, .want = 1},
            {172, 0xFA, 1, 1, 1, .ya = 0x29, .chance = 10, .want = 0}, {172, 0xFA, 1, 1, 1, .ya = 0x13, .chance = 10, .want = 0}, {172, 0xFA, 1, 1, 1, .ya = 0x29, .chance = 10, .how = Q_BLIND, .want = 1}, {172, 0xFA, 1, 1, 1, .ya = 0x27, .chance = 10, .want = 1},
            {172, 0, 1, 1, 1, .type = 5, .want = 0}, {172, 0, 1, 0, 1, .type = 5, .want = 1},
            {173, 0, 1, 1, 1, .want = 0}, {173, 0, 1, 0, 1, .want = 1}, {173, 0, 1, 1, 1, .xs = C3_GB_SLEEP, .turns = 3, .want = 1}, {173, 0, 1, 1, 0, .xs = C3_GB_SLEEP, .turns = 3, .want = 0}, {173, 0, 1, 1, 1, .xs = C3_GB_BURN, .want = 0}, {173, 0, 1, 1, 1, .xs = C3_GB_SLEEP, .turns = 3, .type = 7, .want = 0},
            {173, 0x1D0, 1, 1, 1, .xs = C3_GB_SLEEP, .turns = 2, .want = 2}, {173, 0x1D0, 1, 1, 1, .xs = C3_GB_SLEEP, .turns = 1, .want = 1}, {173, 0x1D0, 1, 0, 1, .turns = 2, .want = 1}, {173, 0x1D0, 0, 1, 1, .xs = C3_GB_SLEEP, .turns = 2, .want = 1},
            {173, 0x1D1, 1, 1, 1, .xs = C3_GB_SLEEP, .turns = 1, .want = 0}, {173, 0x1D1, 1, 1, 1, .xs = C3_GB_SLEEP, .turns = 2, .want = 1}, {173, 0x1D1, 1, 1, 1, .xs = C3_GB_SLEEP, .turns = 2, .xa = 0x30, .want = 0}, {173, 0x1D1, 1, 1, 1, .xs = C3_GB_SLEEP, .turns = 3, .xa = 0x30, .want = 1}, {173, 0x1D1, 1, 1, 1, .xs = C3_GB_SLEEP, .turns = 2, .xa = 0x30, .how = Q_BLIND, .want = 1},
            {286, 0, 1, 1, 1, .how = Q_SHARED, .want = 2}, {286, 0, 1, 1, 1, .want = 0}, {286, 0, 1, 0, 1, .want = 2}, {286, 0, 1, 1, 1, .how = Q_SHARED | Q_SEALED, .want = 0}, {286, 0, 1, 1, 0, .how = Q_SHARED | Q_SEALED, .want = 2}, {286, 0, 1, 1, 0, .want = 0}, {286, 0, 1, 1, 1, .how = Q_SHARED_BLANK, .want = 0}, {286, 0, 1, 1, 1, .how = Q_DOWN, .want = 0},
            {285, 0x1E0, 1, 1, 1, .xa = 0x36, .want = 2}, {285, 0x1E0, 1, 1, 1, .xa = 0x10, .want = 2}, {285, 0x1E0, 1, 1, 1, .xa = 0x11, .want = 1}, {285, 0x1E0, 1, 1, 1, .ya = 0x36, .want = 1}, {285, 0x1E0, 1, 1, 1, .xa = 0x36, .how = Q_BLIND, .want = 1}, {285, 0x1E0, 0, 1, 1, .xa = 0x36, .want = 1},
            {285, 0x1E1, 1, 1, 1, .ya = 0x36, .want = 0}, {285, 0x1E1, 1, 1, 1, .ya = 0x10, .want = 0}, {285, 0x1E1, 1, 1, 1, .xa = 0x36, .want = 1}, {285, 0x1E1, 0, 1, 1, .ya = 0x36, .want = 1},
            {285, 0, 1, 1, 1, .xa = 0x19, .want = 0}, {285, 0, 1, 1, 1, .ya = 0x19, .want = 0}, {285, 0, 1, 0, 1, .ya = 0x19, .want = 1}, {285, 0, 1, 1, 1, .ya = 0x19, .how = Q_BLIND, .want = 1},
            {277, 0x166, 1, 1, 1, .want = 2}, {277, 0x166, 1, 1, 0, .want = 2}, {277, 0x166, 0, 1, 1, .want = 1}, {277, 0x166, 1, 1, 1, .how = Q_STALE, .want = 1}, {277, 0, 1, 1, 1, .want = 1}};
        static const uint16_t codes[] = {0x58, 0x59, 0x5A, 0xF6, 0xF7, 0xF9, 0xFA, 0x1D0, 0x1D1, 0x1E0, 0x1E1, 0x166, 0x3F, 0x40, 0x42, 0x44, 0x45, 0x46, 0x47};
        static const struct { uint16_t id, effect, power; uint8_t type, range; } rows[] = {{233, 78, 70, 1, 0}, {172, 125, 60, 10, 0}, {173, 92, 40, 0, 0}, {286, 192, 0, 14, 5}, {285, 191, 0, 14, 0}, {277, 183, 0, 14, 1}, {6, 85, 0, 0, 5}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const unsigned how = cases[i].how;
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) if (codes[k] != cases[i].only) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40, *types = pack.bytes + pack.types_at;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].see; row1[0xC] = !(how & Q_BLIND); row1[0xB] = !(how & Q_UNTYPED); row1[0xF] = 44; row1[0x19] = 0; row1[0xE] = 1;
            p16(types + 1 * 44 + 8 + 7 * 2, 0x43); p16(types + 0 * 44 + 8 + 7 * 2, 0x43); p16(types + 10 * 44 + 8 + 5 * 2, 0x43);
            for (unsigned k = 0; k < sizeof rows / sizeof *rows; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[2] = rows[k].type; m[3] = rows[k].range; m[4] = 100; m[5] = cases[i].chance; p16(m + 22, rows[k].power); p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); memset(y->moves, 0, sizeof y->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10; y->moves[0] = 7;
                f->hp = f->max_hp = y->hp = y->max_hp = 999; f->status = cases[i].xs; f->status_turns = cases[i].turns; y->status = cases[i].ys; f->ability = cases[i].xa; y->ability = cases[i].ya;
                f->stages[5] = cases[i].acc; y->stages[6] = cases[i].eva; y->identified = how & Q_KNOWN ? 1 : 0; y->types[0] = y->types[1] = cases[i].type; f->imprison = how & Q_SEALED ? 1 : 0;
                if (how & Q_SHARED) { y->moves[3] = 6; y->pp[3] = 0; }
                if (how & Q_STALE) f->fresh = 0;
                if (how & Q_SHARED_BLANK) f->moves[2] = y->moves[3] = 0x163;
                if (how & Q_DOWN) { b.active_count = 2; b.active[0][1] = b.active[0][0] ? 0 : 1; b.active[1][1] = 255; C3GeneralMon *o = &b.party[0][b.active[0][1]]; *o = *y; o->hp = 0; o->moves[0] = 6; }
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "round 93 score case %u: %u\n", i, picks);
            CHECK(ok);
        }
    }
    {   /* Dream Eater, SmellingSalt, Revenge, the one-hit KO moves, Counter,
         * Mirror Coat and Bide, each value code alone, and which of them
         * count as attacks (codes 0x40, 0x44..0x47). Moves: 33 a physical
         * hit, 52 a special one, 6 does nothing. */
        enum { W_BLIND = 1, W_UNTYPED = 2, W_ATK = 4, W_SPA = 8, W_LOW = 16, W_DOWN = 32 };
        static const struct { uint16_t move, only; uint8_t value, hit, see, ys, ya, type; uint16_t last, own, other; uint8_t how, want; } cases[] = {
            {138, 0x223, 1, 1, 1, C3_GB_SLEEP, .own = 40, .want = 2}, {138, 0x223, 1, 1, 1, C3_GB_SLEEP, .own = 9999, .want = 1}, {138, 0x223, 1, 1, 1, C3_GB_SLEEP, .own = 999, .want = 1}, {138, 0x223, 0, 1, 1, C3_GB_SLEEP, .own = 40, .want = 1},
            {138, 0, 1, 1, 1, 0, .want = 0}, {138, 0, 1, 1, 1, C3_GB_BURN, .want = 0}, {138, 0, 1, 0, 1, 0, .want = 1}, {138, 0, 1, 1, 0, C3_GB_SLEEP, .want = 0}, {138, 0, 1, 1, 1, C3_GB_SLEEP, .want = 1}, {138, 0, 1, 1, 1, C3_GB_SLEEP, .type = 17, .want = 0}, {138, 0, 1, 1, 1, C3_GB_SLEEP, .type = 17, .how = W_UNTYPED, .want = 1},
            {265, 0x143, 1, 1, 1, C3_GB_PARALYSIS, .want = 2}, {265, 0x143, 1, 1, 1, C3_GB_BURN, .want = 1}, {265, 0x143, 1, 1, 0, C3_GB_PARALYSIS, .want = 1}, {265, 0x143, 0, 1, 1, C3_GB_PARALYSIS, .want = 1}, {265, 0, 1, 1, 1, .type = 7, .want = 0}, {265, 0, 1, 0, 1, .type = 7, .want = 1},
            {265, 0x44, 1, 1, 1, C3_GB_PARALYSIS, .other = 33, .want = 2}, {265, 0x44, 1, 1, 0, C3_GB_PARALYSIS, .other = 33, .want = 1}, {265, 0x44, 1, 1, 1, C3_GB_BURN, .other = 33, .want = 1},
            {279, 0x56, 1, 1, 1, .last = 33, .want = 2}, {279, 0x56, 1, 1, 1, .last = 52, .want = 2}, {279, 0x56, 1, 1, 1, .last = 6, .want = 1}, {279, 0x56, 1, 1, 1, .last = 0, .want = 1}, {279, 0x56, 1, 1, 1, .last = 0xFFFF, .want = 1}, {279, 0x56, 1, 1, 1, .last = 0x163, .want = 1}, {279, 0x56, 1, 1, 1, .last = 12, .want = 1}, {279, 0x56, 1, 1, 1, .last = 68, .want = 1}, {279, 0x56, 0, 1, 1, .last = 33, .want = 1},
            {279, 0x57, 1, 1, 1, .last = 33, .want = 0}, {279, 0x57, 1, 1, 1, .want = 0}, {279, 0x57, 0, 1, 1, .want = 1}, {279, 0, 1, 1, 1, .type = 7, .want = 0}, {279, 0, 1, 0, 1, .type = 7, .want = 1},
            {12, 0x135, 1, 1, 1, .want = 2}, {12, 0x135, 0, 1, 1, .want = 1}, {12, 0, 1, 1, 1, .want = 1}, {12, 0, 1, 1, 1, .type = 7, .want = 0}, {12, 0, 1, 1, 1, .ya = 5, .want = 0}, {12, 0, 1, 1, 1, .ya = 5, .how = W_BLIND, .want = 1}, {12, 0, 1, 1, 1, .how = W_LOW, .want = 0}, {12, 0, 1, 0, 1, .how = W_LOW, .want = 1},
            {12, 0x44, 1, 1, 1, .want = 1}, {12, 0x46, 1, 1, 1, .want = 1}, {12, 0x47, 1, 1, 1, .want = 1}, {12, 0x40, 1, 0, 1, .type = 7, .want = 1}, {68, 0x44, 1, 1, 1, .want = 1}, {243, 0x44, 1, 1, 1, .want = 1}, {117, 0x44, 1, 1, 1, .want = 1}, {264, 0x44, 1, 1, 1, .want = 1}, {264, 0x40, 1, 0, 1, .type = 7, .want = 1}, {279, 0x44, 1, 1, 1, .want = 2}, {265, 0x44, 1, 1, 1, .want = 2}, {138, 0x44, 1, 1, 1, C3_GB_SLEEP, .want = 2}, {33, 0x44, 1, 1, 1, .want = 2}, {33, 0x40, 1, 0, 1, .type = 7, .want = 0},
            {117, 0, 1, 1, 1, .want = 1}, {117, 0, 1, 1, 1, .type = 7, .want = 0}, {264, 0, 1, 1, 1, .want = 1}, {264, 0, 1, 1, 1, .type = 7, .want = 0},
            {68, 0x162, 1, 1, 1, .how = W_ATK, .want = 2}, {68, 0x162, 1, 1, 1, .how = W_SPA, .want = 1}, {68, 0x162, 1, 1, 1, .want = 1}, {68, 0x162, 0, 1, 1, .how = W_ATK, .want = 1}, {68, 0x162, 1, 1, 1, .how = W_SPA | W_DOWN, .want = 1},
            {68, 0x163, 1, 1, 1, .last = 33, .want = 2}, {68, 0x163, 1, 1, 1, .last = 6, .want = 2}, {68, 0x163, 1, 1, 1, .last = 52, .want = 1}, {68, 0x163, 1, 1, 1, .last = 0, .want = 1}, {68, 0x163, 1, 1, 1, .last = 0x163, .want = 1}, {68, 0x163, 0, 1, 1, .last = 33, .want = 1}, {68, 0, 1, 1, 1, .type = 7, .want = 0},
            {243, 0x164, 1, 1, 1, .how = W_SPA, .want = 2}, {243, 0x164, 1, 1, 1, .how = W_ATK, .want = 1}, {243, 0x164, 1, 1, 1, .want = 1}, {243, 0x164, 1, 1, 1, .how = W_ATK | W_DOWN, .want = 1},
            {243, 0x165, 1, 1, 1, .last = 52, .want = 2}, {243, 0x165, 1, 1, 1, .last = 33, .want = 1}, {243, 0x165, 1, 1, 1, .last = 0xFFFF, .want = 1}, {243, 0x163, 1, 1, 1, .last = 33, .want = 1}, {243, 0, 1, 1, 1, .type = 17, .want = 0},
            /* Round 96: no attack at a type it cannot touch, bar Pain Split and Fake Out; Triple Kick, and two or three hits, add up. */
            {33, 0, 1, 1, 1, .type = 7, .want = 0}, {33, 0, 1, 0, 1, .type = 7, .want = 1}, {33, 0, 1, 1, 1, .type = 7, .how = W_UNTYPED, .want = 1}, {33, 0, 1, 1, 1, .want = 1}, {136, 0, 1, 1, 1, .type = 7, .want = 0}, {167, 0, 1, 1, 1, .type = 7, .want = 0}, {220, 0, 1, 1, 1, .type = 7, .want = 1}, {245, 0, 1, 1, 1, .type = 7, .want = 1},
            {167, 0x44, 1, 1, 1, .other = 21, .want = 2}, {167, 0x44, 1, 1, 1, .other = 23, .want = 2}, {167, 0x44, 1, 1, 1, .other = 22, .want = 0}, {3, 0x44, 1, 1, 1, .other = 21, .want = 2}, {3, 0x44, 1, 1, 1, .other = 22, .want = 0},
            {24, 0x44, 1, 1, 1, .other = 21, .want = 2}, {24, 0x44, 1, 1, 1, .other = 22, .want = 0}, {41, 0x44, 1, 1, 1, .other = 21, .want = 2}, {41, 0x44, 1, 1, 1, .other = 22, .want = 0}};
        static const uint16_t codes[] = {0x5B, 0x5C, 0x5D, 0x5E, 0x56, 0x57, 0x135, 0x143, 0x162, 0x163, 0x164, 0x165, 0x223, 0x3F, 0x40, 0x42, 0x44, 0x45, 0x46, 0x47};
        static const struct { uint16_t id, effect, power; uint8_t type, range; } rows[] = {{138, 8, 100, 14, 0}, {265, 171, 60, 0, 0}, {279, 185, 60, 1, 0}, {12, 38, 1, 0, 0}, {68, 89, 1, 1, 1}, {243, 144, 1, 14, 1}, {117, 26, 1, 0, 5}, {264, 170, 150, 1, 0}, {33, 0, 60, 0, 0}, {52, 0, 60, 10, 0}, {6, 85, 0, 0, 5}, {136, 45, 60, 1, 0}, {167, 104, 10, 1, 0}, {220, 91, 1, 0, 0}, {245, 158, 40, 0, 0}, {3, 29, 20, 0, 0}, {24, 44, 30, 0, 0}, {41, 77, 30, 0, 0}, {21, 0, 50, 1, 0}, {23, 0, 57, 1, 0}, {22, 0, 80, 1, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const unsigned how = cases[i].how;
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) if (codes[k] != cases[i].only) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40, *types = pack.bytes + pack.types_at;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].see; row1[0xC] = !(how & W_BLIND); row1[0xB] = !(how & W_UNTYPED); row1[0xF] = 44; row1[0x19] = 0; row1[0xE] = 1;
            p16(types + 1 * 44 + 8 + 7 * 2, 0x43); p16(types + 0 * 44 + 8 + 7 * 2, 0x43); p16(types + 14 * 44 + 8 + 17 * 2, 0x43);
            for (unsigned k = 0; k < sizeof rows / sizeof *rows; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[2] = rows[k].type; m[3] = rows[k].range; m[4] = 100; p16(m + 22, rows[k].power); p16(m + 26, rows[k].effect);}
            for (unsigned sp = 1; sp < 3; ++sp) {uint8_t *s = pack.bytes + pack.species_at + sp * 284; const int up = sp == 1 ? !(how & W_ATK) : !!(how & W_ATK), any = how & (W_ATK | W_SPA); p16(s + 0x86, any && up ? 81 : 80); p16(s + 0x8A, any && !up ? 81 : 80);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); memset(y->moves, 0, sizeof y->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = cases[i].other ? cases[i].other : 6; f->pp[1] = 10; y->moves[0] = 7; y->species = 2;
                y->hp = y->max_hp = 999; f->hp = f->max_hp = cases[i].own ? cases[i].own : 999; f->status = 0; f->ability = 0; y->status = cases[i].ys; y->status_turns = 3; y->ability = cases[i].ya; y->last_move = y->carried = cases[i].last;
                y->types[0] = y->types[1] = cases[i].type; if (how & W_LOW) f->level = y->level - 1; else f->level = y->level;
                if (how & W_DOWN) { b.active_count = 2; b.active[0][1] = b.active[0][0] ? 0 : 1; b.active[1][1] = 255; C3GeneralMon *o = &b.party[0][b.active[0][1]]; *o = *y; o->hp = 0; o->species = 1; }
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "round 95 score case %u (move %u code %x): %u\n", i, cases[i].move, cases[i].only, picks);
            CHECK(ok);
        }
    }
    {   /* Focus Punch (ValueKiaipanti) and Teeter Dance (ValueHurahuradansu,
         * Hit199), each code alone, against a move that does nothing. The
         * states are of the first hero Pokemon, the second and the partner. */
        enum { V_TWO = 1, V_NO_SECOND = 2, V_NO_PARTNER = 4, V_BLIND = 8, V_VEIL = 16, V_OWN_VEIL = 32 };
        static const struct { uint16_t move, only; uint8_t value, hit, see; uint16_t last; uint8_t s1, s2, c1, c2, a1, a2, ap, item, how, want; } cases[] = {
            {264, 0x5B, 1, 1, 1, .last = 279, .want = 2}, {264, 0x5B, 1, 1, 1, .last = 264, .want = 1}, {264, 0x5B, 1, 1, 0, .last = 279, .want = 2}, {264, 0x5B, 0, 1, 1, .last = 279, .want = 1},
            {264, 0x5C, 1, 1, 1, .s1 = C3_GB_SLEEP, .want = 2}, {264, 0x5C, 1, 1, 1, .s1 = C3_GB_FREEZE, .want = 1}, {264, 0x5C, 1, 1, 0, .s1 = C3_GB_SLEEP, .want = 1}, {264, 0x5C, 0, 1, 1, .s1 = C3_GB_SLEEP, .want = 1},
            {264, 0x5C, 1, 1, 1, .s2 = C3_GB_SLEEP, .how = V_TWO, .want = 2}, {264, 0x5C, 1, 1, 1, .s2 = C3_GB_SLEEP, .how = V_TWO | V_NO_SECOND, .want = 1},
            {264, 0x5D, 1, 1, 1, .s1 = C3_GB_FREEZE, .want = 2}, {264, 0x5D, 1, 1, 1, .s1 = C3_GB_SLEEP, .want = 1}, {264, 0x5D, 1, 1, 0, .s1 = C3_GB_FREEZE, .want = 1}, {264, 0x5D, 1, 1, 1, .s2 = C3_GB_FREEZE, .how = V_TWO, .want = 2}, {264, 0x5D, 1, 1, 1, .s2 = C3_GB_FREEZE, .how = V_TWO | V_NO_SECOND, .want = 1},
            {264, 0x5E, 1, 1, 1, .want = 2}, {264, 0x5E, 0, 1, 1, .want = 1}, {264, 0, 1, 1, 1, .last = 279, .s1 = C3_GB_SLEEP, .want = 1},
            {298, 0x1C7, 1, 1, 1, .how = V_TWO, .want = 2}, {298, 0x1C7, 1, 1, 1, .how = V_TWO | V_NO_PARTNER, .want = 2}, {298, 0x1C7, 1, 1, 1, .want = 1}, {298, 0x1C7, 0, 1, 1, .how = V_TWO, .want = 1},
            {298, 0x1C8, 1, 1, 1, .item = 140, .how = V_TWO, .want = 2}, {298, 0x1C8, 1, 1, 1, .item = 141, .how = V_TWO, .want = 2}, {298, 0x1C8, 1, 1, 1, .item = 139, .how = V_TWO, .want = 1}, {298, 0x1C8, 1, 1, 1, .item = 142, .how = V_TWO, .want = 1}, {298, 0x1C8, 1, 1, 1, .item = 140, .how = V_TWO | V_NO_PARTNER, .want = 1}, {298, 0x1C8, 1, 1, 1, .item = 140, .want = 1}, {298, 0x1C8, 0, 1, 1, .item = 140, .how = V_TWO, .want = 1},
            {298, 0x1C9, 1, 1, 1, .ap = 0x14, .how = V_TWO, .want = 2}, {298, 0x1C9, 1, 1, 1, .ap = 0x13, .how = V_TWO, .want = 1}, {298, 0x1C9, 1, 1, 1, .ap = 0x14, .how = V_TWO | V_BLIND, .want = 1}, {298, 0x1C9, 1, 1, 1, .ap = 0x14, .how = V_TWO | V_NO_PARTNER, .want = 1}, {298, 0x1C9, 1, 1, 1, .ap = 0x14, .want = 1},
            {298, 0x1CA, 1, 1, 1, .how = V_TWO, .want = 0}, {298, 0x1CA, 1, 1, 1, .how = V_TWO | V_NO_PARTNER, .want = 1}, {298, 0x1CA, 1, 1, 1, .want = 1}, {298, 0x1CA, 0, 1, 1, .how = V_TWO, .want = 1},
            {298, 0, 1, 1, 1, .want = 1}, {298, 0, 1, 1, 1, .c1 = 3, .want = 0}, {298, 0, 1, 0, 1, .c1 = 3, .want = 1}, {298, 0, 1, 1, 0, .c1 = 3, .want = 1}, {298, 0, 1, 1, 1, .a1 = 0x14, .want = 0}, {298, 0, 1, 1, 1, .a1 = 0x14, .how = V_BLIND, .want = 1},
            {298, 0, 1, 1, 1, .how = V_VEIL, .want = 0}, {298, 0, 1, 1, 0, .how = V_VEIL, .want = 0}, {298, 0, 1, 1, 1, .how = V_OWN_VEIL, .want = 1}, {298, 0, 1, 1, 1, .c1 = 3, .how = V_TWO, .want = 1}, {298, 0, 1, 1, 1, .c2 = 3, .how = V_TWO, .want = 1}, {298, 0, 1, 1, 1, .c1 = 3, .c2 = 3, .how = V_TWO, .want = 0}, {298, 0, 1, 1, 1, .c1 = 3, .a2 = 0x14, .how = V_TWO, .want = 0}, {298, 0, 1, 1, 1, .c1 = 3, .how = V_TWO | V_NO_SECOND, .want = 0}};
        static const uint16_t codes[] = {0x5B, 0x5C, 0x5D, 0x5E, 0x1C7, 0x1C8, 0x1C9, 0x1CA, 0x3F, 0x40, 0x42, 0x44, 0x45, 0x46, 0x47};
        static const struct { uint16_t id, effect, power; uint8_t type, range; } rows[] = {{264, 170, 150, 1, 0}, {298, 199, 0, 0, 6}, {6, 85, 0, 0, 5}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const unsigned how = cases[i].how;
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) if (codes[k] != cases[i].only) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].see; row1[0xC] = !(how & V_BLIND); row1[0x19] = 0; row1[0xE] = 1;
            for (unsigned k = 0; k < sizeof rows / sizeof *rows; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[2] = rows[k].type; m[3] = rows[k].range; m[4] = 100; p16(m + 22, rows[k].power); p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                const unsigned mine = b.active[1][0] ? 0 : 1, second = b.active[0][0] ? 0 : 1; C3GeneralCommand k;
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *o = &b.party[1][mine], *y = &b.party[0][b.active[0][0]], *z = &b.party[0][second];
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10; f->ability = 0; f->last_move = f->carried = cases[i].last;
                f->hp = f->max_hp = o->hp = o->max_hp = y->hp = y->max_hp = z->hp = z->max_hp = 999;
                y->status = cases[i].s1; z->status = cases[i].s2; y->status_turns = z->status_turns = 3; y->confusion = cases[i].c1; z->confusion = cases[i].c2; y->ability = cases[i].a1; z->ability = cases[i].a2;
                y->types[0] = y->types[1] = z->types[0] = z->types[1] = 0; o->ability = cases[i].ap; o->held_item = cases[i].item; o->knocked_off = 0;
                if (how & V_NO_SECOND) z->hp = 0;
                if (how & V_NO_PARTNER) o->hp = 0;
                if (how & V_VEIL) b.safeguard[0] = 5;
                if (how & V_OWN_VEIL) b.safeguard[1] = 5;
                b.active[1][1] = (uint8_t)mine; b.active[0][1] = (uint8_t)second; b.active_count = how & V_TWO ? 2 : 1;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "round 97 score case %u (move %u code %x): %u\n", i, cases[i].move, cases[i].only, picks);
            CHECK(ok);
        }
    }
    {   /* Wish (Hit179) and Future Sight, Doom Desire (Hit148, Damage148),
         * whose value function is a name alone: 0x3E, or 0x3D while one waits. */
        enum { U_UNTYPED = 1, U_DARK = 2, U_STAB = 4, U_HELPED = 8, U_WONDER = 16, U_WEAK = 32 };
        static const struct { uint16_t move, only, other; uint8_t hit, see, wish, future, how, want; } cases[] = {
            {273, 0x3E, 6, 1, 1, .want = 2}, {273, 0, 6, 1, 1, .want = 1}, {273, 0x3E, 6, 1, 1, .wish = 4, .want = 0}, {273, 0x3E, 6, 0, 1, .wish = 4, .want = 2}, {273, 0x3E, 6, 1, 0, .wish = 4, .want = 2}, {273, 0x3E, 6, 1, 1, .wish = 11, .future = 15, .want = 2},
            {248, 0x3E, 6, 1, 1, .want = 2}, {353, 0x3E, 6, 1, 1, .want = 2}, {248, 0, 6, 1, 1, .want = 1}, {248, 0x3E, 6, 1, 1, .future = 1, .want = 0}, {353, 0x3E, 6, 1, 1, .future = 1, .want = 0}, {248, 0x3E, 6, 0, 1, .future = 1, .want = 2}, {248, 0x3E, 6, 1, 0, .future = 1, .want = 2}, {248, 0x3E, 6, 1, 1, .wish = 15, .future = 14, .want = 2},
            {248, 0x3E, 6, 1, 1, .how = U_DARK, .want = 2}, {248, 0x3E, 6, 1, 1, .how = U_WONDER | U_UNTYPED, .want = 2}, {248, 0x40, 6, 1, 1, .how = U_DARK, .want = 1},
            {248, 0x44, 33, 1, 1, .want = 0}, {248, 0x44, 34, 1, 1, .want = 2}, {248, 0x44, 34, 1, 1, .how = U_DARK, .want = 2}, {248, 0x44, 33, 1, 1, .how = U_STAB, .want = 0}, {248, 0x44, 33, 1, 1, .how = U_WEAK, .want = 0}, {248, 0x44, 33, 1, 1, .how = U_HELPED, .want = 2}};
        static const uint16_t codes[] = {0x3E, 0x3F, 0x40, 0x42, 0x44, 0x45, 0x46, 0x47};
        static const struct { uint16_t id, effect, power; uint8_t type, range; } rows[] = {{273, 179, 0, 0, 5}, {248, 148, 80, 14, 0}, {353, 148, 120, 8, 0}, {6, 85, 0, 0, 5}, {33, 0, 100, 10, 0}, {34, 0, 60, 10, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const unsigned how = cases[i].how;
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, codes[k] == cases[i].only ? codes[k] == 0x40 ? (uint32_t)-100 : 20 : 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40, *types = pack.bytes + pack.types_at;
            row1[0x13] = 1; row1[0x15] = cases[i].hit; row1[5] = cases[i].see; row1[0xC] = 1; row1[0xB] = !(how & U_UNTYPED); row1[0x19] = 0; row1[0xE] = 1;
            for (unsigned d = 0; d < 18; ++d) { p16(types + 14 * 44 + 8 + d * 2, d == 17 ? 0x43 : d == 1 ? 0x41 : 0x3F); p16(types + 10 * 44 + 8 + d * 2, 0x3F); }
            for (unsigned k = 0; k < sizeof rows / sizeof *rows; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[2] = rows[k].type; m[3] = rows[k].range; m[4] = 100; p16(m + 22, rows[k].power); p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = cases[i].other; f->pp[1] = 10; f->ability = 0; f->hp = f->max_hp = y->hp = y->max_hp = 999;
                f->types[0] = f->types[1] = how & U_STAB ? 14 : 3; f->helping = !!(how & U_HELPED); y->types[0] = y->types[1] = how & U_DARK ? 17 : how & U_WEAK ? 1 : 3; y->ability = how & U_WONDER ? 0x19 : 0;
                f->stats[1] = f->stats[3] = 200; y->stats[2] = y->stats[4] = 100;
                for (unsigned q = 0; q < 4; ++q) { b.wish[q] = cases[i].wish >> q & 1; b.future[q] = cases[i].future >> q & 1; }
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "round 98 score case %u (move %u code %x): %u\n", i, cases[i].move, cases[i].only, picks);
            CHECK(ok);
        }
    }
    {   /* Camouflage (one draw % 21, Hit213) and Grudge (ValueMitizure, Hit194). */
        enum { G_FIRST = 1, G_SECOND = 2, G_UNTYPED = 4, G_NOVALUE = 8, G_NOHIT = 16, G_BLIND = 32, G_HELD = 64 };
        static const struct { uint16_t move, only, hp; uint8_t how, want; } cases[] = {
            {293, 0x1CB, 999, 0, 3}, {293, 0x1CB, 999, G_NOVALUE, 1}, {293, 0, 999, 0, 1}, {293, 0x3D, 999, 0, 1}, {293, 0x3D, 999, G_FIRST, 0}, {293, 0x3D, 999, G_SECOND, 0}, {293, 0x3D, 999, G_FIRST | G_UNTYPED, 1}, {293, 0x3D, 999, G_FIRST | G_NOHIT, 1},
            {288, 0x199, 499, 0, 2}, {288, 0x199, 500, 0, 1}, {288, 0x19A, 299, 0, 2}, {288, 0x19A, 300, 0, 1}, {288, 0x19B, 99, 0, 2}, {288, 0x19B, 100, 0, 1}, {288, 0x19B, 99, G_NOVALUE, 1}, {288, 0x3D, 999, 0, 1}, {288, 0x3D, 999, G_HELD, 0}, {288, 0x3D, 999, G_HELD | G_BLIND, 1}, {288, 0x3D, 999, G_HELD | G_NOHIT, 1}};
        static const uint16_t codes[] = {0x3D, 0x3E, 0x3F, 0x40, 0x42, 0x1CB, 0x199, 0x19A, 0x19B};
        static const struct { uint16_t id, effect; uint8_t type; } rows[] = {{293, 213, 0}, {288, 194, 7}, {6, 85, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const unsigned how = cases[i].how;
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, codes[k] != cases[i].only ? 0 : codes[k] == 0x3D ? (uint32_t)-200 : 20);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = !(how & G_NOVALUE); row1[0x15] = !(how & G_NOHIT); row1[5] = !(how & G_BLIND); row1[0xC] = 1; row1[0xB] = !(how & G_UNTYPED); row1[0x19] = 0; row1[0xE] = 1;
            for (unsigned k = 0; k < sizeof rows / sizeof *rows; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[2] = rows[k].type; m[3] = 5; m[4] = 100; p16(m + 26, rows[k].effect);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]]; C3GeneralCommand k; b.info.terrain = 6;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10; f->ability = 0; f->max_hp = 999; f->hp = cases[i].hp;
                f->types[0] = how & G_FIRST ? 5 : 3; f->types[1] = how & G_SECOND ? 5 : 3; f->grudge = !!(how & G_HELD);
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            int ok = cases[i].want == 3 ? picks > 50 : cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0) && picks < (cases[i].want == 1 ? 45u : 61u);
            if (!ok) fprintf(stderr, "round 99 score case %u (move %u code %x): %u\n", i, cases[i].move, cases[i].only, picks);
            CHECK(ok);
        }
    }
    {   /* Metronome 0x55; Sleep Talk as Snore, 0x1D0 or, waking, 0x1D1, and
         * refused awake or with nothing to call that has PP. Against a move
         * worth nothing: 2 always, 1 as often, 0 never. */
        static const struct { uint16_t id, effect; uint8_t turns, early, callable, pp, value, hit, sees, knows, want; } cases[] = {
            {118, 83, 0, 0, 1, 10, 1, 1, 1, 1, 2}, {118, 83, 0, 0, 1, 10, 0, 1, 1, 1, 1}, {214, 97, 3, 0, 1, 10, 1, 1, 1, 1, 2}, {214, 97, 1, 0, 1, 10, 1, 1, 1, 1, 0}, {214, 97, 2, 0, 1, 10, 1, 1, 1, 1, 2},
            {214, 97, 2, 1, 1, 10, 1, 1, 1, 1, 0}, {214, 97, 2, 1, 1, 10, 1, 1, 1, 0, 2}, {214, 97, 0, 0, 1, 10, 1, 1, 1, 1, 0}, {214, 97, 0, 0, 1, 10, 1, 0, 1, 1, 1}, {214, 97, 3, 0, 0, 10, 1, 1, 1, 1, 0},
            {214, 97, 3, 0, 1, 0, 1, 1, 1, 1, 0}, {214, 97, 3, 0, 1, 10, 1, 1, 0, 1, 0}, {214, 97, 3, 0, 1, 10, 0, 1, 1, 1, 1}};
        static const uint16_t codes[] = {0x3D, 0x3E, 0x3F, 0x40, 0x42, 0x55, 0x1D0, 0x1D1};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, codes[k] == 0x3D ? (uint32_t)-200 : codes[k] == 0x55 || codes[k] == 0x1D0 ? 20 : codes[k] == 0x1D1 ? (uint32_t)-10 : 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = cases[i].sees; row1[0xC] = cases[i].knows; row1[0xB] = 1; row1[0x19] = 0; row1[0xE] = 1;
            const uint16_t ids[3] = {cases[i].id, 6, 7};
            for (unsigned k = 0; k < 3; ++k) {uint8_t *m = pack.bytes + 128 + ids[k] * 56; memset(m, 0, 56); m[1] = 10; m[3] = 5; m[4] = 100; p16(m + 26, k ? 85 : cases[i].effect); m[15] = k == 2 && cases[i].callable;}
            unsigned picks = 0, others = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); for (unsigned z = 0; z < 3; ++z) { f->moves[z] = ids[z]; f->pp[z] = z == 2 ? cases[i].pp : 10; } f->ability = cases[i].early ? 0x30 : 0;
                f->status = cases[i].turns ? C3_GB_SLEEP : 0; f->status_turns = cases[i].turns;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0; others += k.slot != 0;
            }
            int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0) && picks + others == 60;
            if (!ok) fprintf(stderr, "round 102 score case %u: %u\n", i, picks);
            CHECK(ok);
        }
    }
    {   /* Follow Me: a foe's type against the partner 0x1A6, a key partner
         * of kind 2 0x1A7, a listed foe 0x1A8. 2 always, 1 as often, 0 never. */
        enum { F_WEAK = 1, F_KEY = 2, F_KEY1 = 4, F_LISTED = 8, F_NOVALUE = 16, F_UNTYPED = 32, F_NOKEY = 64, F_GONE = 128 };
        static const struct { uint16_t only, species; uint8_t how, want; } cases[] = {
            {0x1A6, 1, F_WEAK, 2}, {0x1A6, 1, 0, 1}, {0x1A6, 1, F_WEAK | F_NOVALUE, 1}, {0x1A6, 1, F_WEAK | F_UNTYPED, 1}, {0x1A6, 1, F_WEAK | F_GONE, 1}, {0x1A6, 0x12E, F_KEY, 1},
            {0x1A7, 1, F_KEY, 2}, {0x1A7, 1, F_KEY1, 1}, {0x1A7, 1, F_KEY | F_NOKEY, 1}, {0x1A7, 1, F_KEY | F_GONE, 1}, {0x1A7, 1, F_WEAK, 1},
            {0x1A8, 0x12E, 0, 0}, {0x1A8, 0xD4, 0, 0}, {0x1A8, 0x177, 0, 0}, {0x1A8, 0x176, 0, 1}, {0x1A8, 0x12E, F_NOVALUE, 1}};
        static const uint16_t codes[] = {0x3D, 0x3E, 0x3F, 0x40, 0x42, 0x1A6, 0x1A7, 0x1A8};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const unsigned how = cases[i].how; load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, codes[k] != cases[i].only ? 0 : codes[k] == 0x1A8 ? (uint32_t)-10 : 20);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40, *types = pack.bytes + pack.types_at;
            row1[0x13] = !(how & F_NOVALUE); row1[0x15] = row1[5] = row1[0xC] = row1[0xE] = 1; row1[0xB] = !(how & F_UNTYPED); row1[4] = !(how & F_NOKEY); row1[0x19] = 0;
            for (unsigned d = 0; d < 18; ++d) { p16(types + 14 * 44 + 8 + d * 2, d == 1 ? 0x41 : 0x3F); p16(types + 3 * 44 + 8 + d * 2, 0x3F); }
            for (unsigned k = 0; k < 2; ++k) {uint8_t *m = pack.bytes + 128 + (k ? 6 : 266) * 56; memset(m, 0, 56); m[1] = 10; m[3] = 5; m[4] = 100; p16(m + 26, k ? 85 : 172);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                b.active_count = 2; b.party_count[1] = 2; b.active[1][1] = b.active[1][0] ? 0 : 1; b.active[0][1] = 255;
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *o = &b.party[1][b.active[1][1]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k; *o = *f;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 266; f->moves[1] = 6; f->pp[0] = f->pp[1] = 10; f->ability = 0; f->types[0] = f->types[1] = 1; f->key_player = 2;
                memset(o->moves, 0, sizeof o->moves); o->moves[0] = 6; o->pp[0] = 10; o->ability = 0; o->types[0] = o->types[1] = how & F_WEAK ? 1 : 3; o->key_player = how & F_KEY ? 2 : how & F_KEY1 ? 1 : 0; if (how & F_GONE) o->hp = 0;
                y->types[0] = 3; y->types[1] = 14; y->species = cases[i].species;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            const int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "round 103 score case %u: %u\n", i, picks);
            CHECK(ok);
        }
    }
    {   /* Protect (ValueMamoru) and Endure (ValueKoraeru), each value code
         * alone against a move worth 0: 20 is always picked, -10 never. */
        enum { HAS = 1, PICKS = 2, FOLLOW = 4, GONE = 8, NOVALUE = 16, UNTYPED = 32, UNABLE = 64, BLIND = 128, EMPTY = 256, SLOW = 512, STUCK = 1024 };
        static const struct { uint16_t only; uint8_t move, id; uint16_t how, last; uint8_t shield, type, ability, status, weather, hp, want; } cases[] = {
            {0x1D7, 182, 89, HAS, 0, 0, 1, 0, 0, 0, 0, 1}, {0x1D7, 182, 222, HAS, 0, 0, 1, 0, 0, 0, 0, 1}, {0x1D7, 182, 120, HAS, 0, 0, 1, 0, 0, 0, 0, 1}, {0x1D7, 197, 153, HAS, 0, 0, 1, 0, 0, 0, 0, 1}, {0x1D7, 182, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0}, {0x1D7, 182, 89, PICKS, 0, 0, 1, 0, 0, 0, 0, 1},
            {0x1D7, 182, 89, HAS | GONE, 0, 0, 1, 0, 0, 0, 0, 0}, {0x1D7, 182, 89, HAS | EMPTY, 0, 0, 1, 0, 0, 0, 0, 0}, {0x1D7, 182, 89, HAS | NOVALUE, 0, 0, 1, 0, 0, 0, 0, 0}, {0x1D7, 203, 89, HAS, 0, 0, 1, 0, 0, 0, 0, 0},
            {0x1D8, 182, 89, PICKS, 0, 0, 1, 0, 0, 0, 0, 1}, {0x1D8, 182, 153, PICKS, 0, 0, 1, 0, 0, 0, 0, 1}, {0x1D8, 182, 89, HAS, 0, 0, 1, 0, 0, 0, 0, 0}, {0x1D8, 182, 89, PICKS | SLOW, 0, 0, 1, 0, 0, 0, 0, 0}, {0x1D8, 182, 89, PICKS | STUCK, 0, 0, 1, 0, 0, 0, 0, 0},
            {0x1D9, 182, 0, 0, 14, 0, 1, 3, 0, 0, 0, 1}, {0x1D9, 182, 0, 0, 6, 0, 1, 3, 0, 0, 0, 0}, {0x1D9, 182, 0, 0, 14, 0, 1, 0, 0, 0, 0, 0}, {0x1D9, 182, 0, UNABLE, 14, 0, 1, 3, 0, 0, 0, 0}, {0x1D9, 182, 0, 0, 0xFFFF, 0, 1, 3, 0, 0, 0, 0},
            {0x1DA, 182, 0, 0, 182, 1, 1, 0, 0, 0, 0, 1}, {0x1DA, 182, 0, 0, 197, 3, 1, 0, 0, 0, 0, 1}, {0x1DA, 182, 0, 0, 203, 1, 1, 0, 0, 0, 0, 0}, {0x1DA, 182, 0, 0, 182, 0, 1, 0, 0, 0, 0, 0}, {0x1DA, 182, 0, 0, 14, 2, 1, 0, 0, 0, 0, 0},
            {0x1DB, 182, 153, HAS, 0, 0, 7, 0, 0, 0, 0, 1}, {0x1DB, 182, 153, HAS, 0, 0, 1, 0, 0, 0, 0, 0}, {0x1DB, 182, 89, HAS, 0, 0, 7, 0, 0, 0, 0, 0}, {0x1DB, 182, 153, HAS | UNTYPED, 0, 0, 7, 0, 0, 0, 0, 0},
            {0x1DC, 182, 120, PICKS, 0, 0, 7, 0, 0, 0, 0, 1}, {0x1DC, 182, 89, PICKS, 0, 0, 7, 0, 0, 0, 0, 0}, {0x1DC, 182, 120, PICKS, 0, 0, 2, 0, 0, 0, 0, 0},
            {0x1DD, 182, 89, HAS, 0, 0, 2, 0, 0, 0, 0, 1}, {0x1DD, 182, 89, HAS, 0, 0, 1, 0x1A, 0, 0, 0, 1}, {0x1DD, 182, 89, HAS, 0, 0, 1, 0x19, 0, 0, 0, 1}, {0x1DD, 182, 89, HAS | UNABLE, 0, 0, 1, 0x1A, 0, 0, 0, 0}, {0x1DD, 182, 89, HAS | UNTYPED, 0, 0, 2, 0, 0, 0, 0, 0}, {0x1DD, 182, 153, HAS, 0, 0, 2, 0, 0, 0, 0, 0}, {0x1DD, 182, 89, HAS, 0, 0, 7, 0, 0, 0, 0, 0},
            {0x1DE, 182, 222, PICKS, 0, 0, 2, 0, 0, 0, 0, 1}, {0x1DE, 182, 153, PICKS, 0, 0, 2, 0, 0, 0, 0, 0}, {0x1DE, 182, 222, PICKS, 0, 0, 1, 0, 0, 0, 0, 0},
            {0x1DF, 182, 0, FOLLOW, 0, 0, 1, 0, 0, 0, 0, 1}, {0x1DF, 182, 0, FOLLOW | GONE, 0, 0, 1, 0, 0, 0, 0, 0}, {0x1DF, 182, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0},
            {0x16A, 203, 0, 0, 0, 0, 5, 0, 0, 0, 0, 1}, {0x16A, 203, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0}, {0x16A, 203, 0, UNTYPED, 0, 0, 5, 0, 0, 0, 0, 0}, {0x16A, 182, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0},
            {0x16B, 203, 0, 0, 0, 0, 1, 0, 0, 0, 50, 1}, {0x16B, 203, 0, 0, 0, 0, 1, 0, 0, 0, 51, 0}, {0x16C, 203, 89, HAS, 0, 0, 1, 0, 0, 0, 0, 1}, {0x16C, 203, 153, HAS, 0, 0, 1, 0, 0, 0, 0, 1}, {0x16C, 203, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0},
            {0x16D, 203, 153, PICKS, 0, 0, 1, 0, 0, 0, 0, 1}, {0x16D, 203, 153, HAS, 0, 0, 1, 0, 0, 0, 0, 0},
            {0x16E, 203, 0, 0, 0, 0, 1, 0, C3_GB_POISON, 0, 0, 1}, {0x16E, 203, 0, 0, 0, 0, 1, 0, C3_GB_BURN, 0, 0, 1}, {0x16E, 203, 0, 0, 0, 0, 1, 0, C3_GB_PARALYSIS, 0, 0, 1}, {0x16E, 203, 0, 0, 0, 0, 1, 0, 0xC, 0, 0, 1}, {0x16E, 203, 0, 0, 0, 0, 1, 0, 0xD, 0, 0, 1},
            {0x16E, 203, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0}, {0x16E, 203, 0, BLIND, 0, 0, 1, 0, C3_GB_BURN, 0, 0, 0}, {0x16E, 203, 0, 0, 0, 0, 1, 0, C3_GB_SLEEP, 0, 0, 0}, {0x16E, 203, 0, 0, 0, 0, 1, 0, C3_GB_FREEZE, 0, 0, 0},
            {0x16F, 203, 0, 0, 203, 1, 1, 0, 0, 0, 0, 1}, {0x16F, 203, 0, 0, 182, 1, 1, 0, 0, 0, 0, 0}, {0x16F, 203, 0, 0, 203, 0, 1, 0, 0, 0, 0, 0}, {0x171, 203, 0, 0, 0, 0, 1, 0, 0, 0, 1, 1}, {0x171, 203, 0, 0, 0, 0, 1, 0, 0, 0, 2, 0},
            {0x172, 203, 0, 0, 0, 0, 1, 0, 0, 3, 0, 1}, {0x172, 203, 0, 0, 0, 0, 1, 0, 0, 4, 0, 1}, {0x172, 203, 0, 0, 0, 0, 1, 0, 0, 2, 0, 0}, {0x172, 203, 0, 0, 0, 0, 1, 0x4D, 0, 3, 0, 0}, {0x172, 203, 0, UNABLE, 0, 0, 1, 0x4D, 0, 3, 0, 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) for (int good = 0; good < 2; ++good) {
            const unsigned how = cases[i].how; load(1, 1, 0); for (unsigned k = 0; k < CODES; ++k) p32(pack.bytes + pack.ai_value_at + k * 4, k == cases[i].only ? good ? 20 : (uint32_t)-10 : 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40, *types = pack.bytes + pack.types_at;
            row1[0x13] = !(how & NOVALUE); row1[0x15] = row1[0xE] = 1; row1[5] = !(how & BLIND); row1[0xC] = !(how & UNABLE); row1[0xB] = !(how & UNTYPED); row1[0x19] = 0;
            for (unsigned d = 0; d < 18; ++d) p16(types + 14 * 44 + 8 + d * 2, d == 5 ? 0x41 : 0x3F);
            static const struct { uint8_t id, effect; } made[] = {{182, 111}, {197, 111}, {203, 116}, {6, 85}, {14, 50}, {89, 85}, {222, 85}, {120, 85}, {153, 85}};
            for (unsigned k = 0; k < sizeof made / sizeof *made; ++k) { uint8_t *m = pack.bytes + 128 + made[k].id * 56; memset(m, 0, 56); m[1] = 10; m[3] = 5; m[4] = 100; p16(m + 26, made[k].effect); if (made[k].id == 14) m[53] = 4; }
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 30; ++seed) {
                make_party(party, 1, 50, 2, 0); CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                b.active_count = 2; b.party_count[1] = 2; b.active[1][1] = b.active[1][0] ? 0 : 1; b.active[0][1] = 255; b.weather = cases[i].weather; b.weather_turns = 5;
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *o = &b.party[1][b.active[1][1]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k; f->ability = 0; *o = *f;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = cases[i].move; f->moves[1] = 6; f->pp[0] = f->pp[1] = 10; f->max_hp = f->hp = 100; if (cases[i].hp) f->hp = cases[i].hp;
                f->ability = cases[i].ability; f->types[0] = f->types[1] = cases[i].type; f->last_move = f->carried = cases[i].last; f->shielded = cases[i].shield; if (cases[i].status == 0xC) f->cursed = 1; else if (cases[i].status == 0xD) f->seeded_by = 1; else f->status = cases[i].status;
                memset(o->moves, 0, sizeof o->moves); o->moves[0] = 6; o->pp[0] = 10; if (how & (HAS | PICKS)) { o->moves[1] = cases[i].id; o->pp[1] = how & EMPTY ? 0 : 10; } if (how & PICKS) o->pp[0] = 0;
                if (how & HAS) { o->stats[5] = 1; f->stats[5] = 100; } if (how & PICKS) { o->stats[5] = how & SLOW ? 1 : 100; f->stats[5] = how & SLOW ? 100 : 1; } if (how & FOLLOW) { o->moves[1] = 266; o->pp[1] = 10; } if (how & STUCK) o->recharge = 1; if (how & GONE) o->hp = 0;
                y->types[0] = 3; y->types[1] = 14; y->ability = 0; CHECK(c3_general_battle_choose(&b, &pack, 2, &k)); picks += k.slot == 0;
            }
            const int ok = cases[i].want ? picks == (good ? 30u : 0u) : picks && picks < 30;
            if (!ok) fprintf(stderr, "case shield %u (good %d): %u\n", i, good, picks);
            CHECK(ok);
        }
    }
    {   /* Beat Up counts as every living member of the side, 3 each here
         * (40 x 10 x 22 / 100 / 50 + 2), against an attack worth 5 or 7. */
        static const struct { uint8_t attack, how, want; } cases[] = {{18, 0, 2}, {29, 0, 0}, {18, 1, 0}, {18, 2, 2}, {18, 4, 2}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            static const uint16_t codes[] = {0x3E, 0x3F, 0x40, 0x42, 0x44, 0x45, 0x46, 0x47};
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, codes[k] == 0x44 ? 20 : 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40; row1[0x13] = row1[0x15] = row1[5] = row1[0xC] = row1[0xB] = row1[0xE] = 1; row1[0x19] = 0;
            for (unsigned k = 0; k < 2; ++k) {uint8_t *m = pack.bytes + 128 + (k ? 33 : 251) * 56; memset(m, 0, 56); m[1] = 10; m[2] = k ? 9 : 17; m[4] = 100; p16(m + 22, k ? 40 : 10); p16(m + 26, k ? 0 : 154); memcpy(m + 52, pack.bytes + 128 + 1 * 56 + 52, 3);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *o = &b.party[1][b.active[1][0] ^ 1]; C3GeneralCommand k;
                CHECK(b.party_count[1] == 2);
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 251; f->pp[0] = 10; f->moves[1] = 33; f->pp[1] = 10; f->ability = 0; f->level = o->level = 50; f->types[0] = f->types[1] = 3;
                f->stats[1] = f->stats[3] = cases[i].attack; for (unsigned q = 0; q < 2; ++q) { C3GeneralMon *y = &b.party[0][q]; y->hp = y->max_hp = 999; y->stats[2] = y->stats[4] = 100; y->types[0] = y->types[1] = 3; y->ability = 0; }
                if (cases[i].how == 1) o->hp = 0;
                if (cases[i].how == 2) o->status = C3_GB_POISON;
                if (cases[i].how == 4) f->status = C3_GB_POISON;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0;
            }
            int ok = cases[i].want == (picks == 60 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "round 101 score case %u: %u\n", i, picks);
            CHECK(ok);
        }
    }
    {   /* Conversion 2: Role Play's draw, and never refused, whatever landed. */
        static const struct { uint8_t value, hit; uint16_t only, landed, want; } cases[] = {{1, 1, 0x1CB, 0, 3}, {1, 1, 0x1CB, 1, 3}, {0, 1, 0x1CB, 0, 1}, {1, 1, 0, 0, 1}, {1, 1, 0x3D, 0, 1}, {1, 1, 0x3D, 0xFFFFu, 1}};
        static const uint16_t codes[] = {0x3D, 0x3E, 0x3F, 0x40, 0x42, 0x1CB};
        static const struct { uint16_t id, effect; } rows[] = {{176, 93}, {6, 85}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, codes[k] != cases[i].only ? 0 : codes[k] == 0x3D ? (uint32_t)-200 : 20);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = row1[0xC] = row1[0xB] = 1; row1[0x19] = 0; row1[0xE] = 1;
            for (unsigned k = 0; k < sizeof rows / sizeof *rows; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[3] = 5; m[4] = 100; p16(m + 26, rows[k].effect);}
            unsigned picks = 0; uint64_t draws = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 176; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10; f->ability = 0; f->landed_move = cases[i].landed;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0; draws += b.rng.draws;
            }
            int ok = cases[i].want == 3 ? picks > 50 && picks < 60 : picks && picks < 45;
            if (!ok) fprintf(stderr, "round 100 score case %u: %u\n", i, picks);
            CHECK(ok && draws);
        }
    }
    {   /* Mimic: the same draw, twice; refused for a last move it cannot
         * learn, one it knows without PP too. */
        static const struct { uint8_t value, hit; uint16_t only, last, want; } cases[] = {{1, 1, 0x1CB, 7, 3}, {0, 1, 0x1CB, 7, 1}, {1, 1, 0, 7, 1}, {1, 1, 0x3D, 7, 1},
            {1, 1, 0x3D, 0, 0}, {1, 1, 0x3D, 0xFFFFu, 0}, {1, 1, 0x3D, 8, 0}, {1, 1, 0x3D, 6, 0}, {1, 1, 0x3D, 9, 0}, {1, 0, 0x3D, 0, 1}};
        static const uint16_t codes[] = {0x3D, 0x3E, 0x3F, 0x40, 0x42, 0x1CB};
        static const struct { uint16_t id, effect; } rows[] = {{102, 82}, {6, 85}, {7, 0}, {8, 0}, {9, 0}};
        uint64_t spent[2] = {0};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, codes[k] != cases[i].only ? 0 : codes[k] == 0x3D ? (uint32_t)-200 : 20);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = cases[i].value; row1[0x15] = cases[i].hit; row1[5] = row1[0xC] = row1[0xB] = 1; row1[0x19] = 0; row1[0xE] = 1;
            for (unsigned k = 0; k < sizeof rows / sizeof *rows; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[3] = rows[k].id == 6 ? 5 : 0; m[4] = 100; m[13] = rows[k].id != 8; p16(m + 26, rows[k].effect);}
            unsigned picks = 0; uint64_t draws = 0;
            for (uint32_t seed = 0; seed < 60; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 102; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10; f->moves[2] = 9; f->pp[2] = 0; f->ability = 0;
                for (unsigned q = 0; q < 2; ++q) b.party[0][q].last_move = cases[i].last;
                const uint64_t from = b.rng.draws; CHECK(c3_general_battle_choose(&b, &pack, 2, &k));
                picks += k.slot == 0; draws += b.rng.draws - from;
            }
            if (i < 2) spent[i] = draws;
            int ok = cases[i].want == 3 ? picks > 50 && picks < 60 : cases[i].want == 0 ? !picks : picks && picks < 45;
            if (!ok) fprintf(stderr, "round 104 score case %u: %u\n", i, picks);
            CHECK(ok);
        }
        CHECK(spent[0] > spent[1]);
    }
    {   /* Sketch: refused for a last picked move it cannot take. */
        static const struct { uint8_t hit; uint16_t picked, can; } cases[] = {{1, 7, 1}, {1, 0, 0}, {1, 0xFFFFu, 0}, {1, 6, 0}, {1, 165, 0}, {0, 0, 1}};
        static const uint16_t codes[] = {0x3D, 0x3E, 0x3F, 0x40, 0x42};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, codes[k] == 0x3D ? (uint32_t)-200 : 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = row1[5] = row1[0xC] = row1[0xB] = 1; row1[0x15] = cases[i].hit; row1[0x19] = 0; row1[0xE] = 1;
            static const uint16_t rows[][2] = {{166, 95}, {6, 85}, {7, 0}};
            for (unsigned k = 0; k < 3; ++k) {uint8_t *m = pack.bytes + 128 + rows[k][0] * 56; memset(m, 0, 56); m[1] = 10; m[3] = k == 1 ? 5 : 0; m[4] = 100; p16(m + 26, rows[k][1]);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 40; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 166; f->pp[0] = 1; f->moves[1] = 6; f->pp[1] = 10; f->ability = 0; memcpy(f->own_moves, f->moves, sizeof f->own_moves);
                for (unsigned q = 0; q < 2; ++q) { b.party[0][q].picked = cases[i].picked; b.party[0][q].last_move = 7; }
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k)); picks += k.slot == 0;
            }
            if (cases[i].can ? !picks : picks) fprintf(stderr, "round 135 score case %u: %u\n", i, picks);
            CHECK(cases[i].can ? picks : !picks);
        }
    }
    {   /* Explosion is refused while a Damp the trainer sees is out, its own
         * side's too. */
        static const struct { uint8_t hit, sees, side, slot, dead, refused; } cases[] = {{1, 1, 0, 0, 0, 1}, {1, 1, 0, 1, 0, 1}, {1, 1, 1, 0, 0, 1}, {1, 1, 1, 1, 0, 1}, {1, 1, 0, 1, 1, 0}, {0, 1, 0, 0, 0, 0}, {1, 0, 0, 0, 0, 0}, {1, 1, 2, 0, 0, 0}};
        static const uint16_t codes[] = {0x3D, 0x3E, 0x3F, 0x40, 0x42};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 0, 0);
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, codes[k] == 0x3D ? (uint32_t)-200 : 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40;
            row1[0x13] = row1[5] = row1[0xB] = 1; row1[0x15] = cases[i].hit; row1[0xC] = cases[i].sees; row1[0x19] = 0; row1[0xE] = 1;
            for (unsigned k = 0; k < 2; ++k) {uint8_t *m = pack.bytes + 128 + (k ? 6 : 153) * 56; memset(m, 0, 56); m[1] = 10; m[3] = k ? 5 : 6; m[4] = 100; p16(m + 22, k ? 0 : 100); p16(m + 26, k ? 85 : 7);}
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 40; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 153; f->pp[0] = 10; f->moves[1] = 6; f->pp[1] = 10;
                for (unsigned q = 0; q < 4; ++q) b.party[q / 2][b.active[q / 2][q % 2]].ability = 0;
                if (cases[i].side < 2) { C3GeneralMon *m = &b.party[cases[i].side][b.active[cases[i].side][cases[i].slot]]; m->ability = 6; if (cases[i].dead) m->hp = 0; }
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k)); picks += k.slot == 0;
            }
            if (cases[i].refused ? picks : !picks) fprintf(stderr, "round 105 score case %u: %u\n", i, picks);
            CHECK(cases[i].refused ? !picks : picks);
        }
    }
    {   /* The trainer knows what a Hidden Power is: its power in the estimate
         * (against a Dark 50), its type for Charge, for switching out, and
         * for the Pokemon it sends in (0x1F, 0x22 and the hero's, 0x23). */
        static const uint8_t dark[6] = {31, 31, 31, 31, 31, 31}, fight[6] = {0}, fire[6] = {2, 2, 3, 2, 3, 2}, spark[6] = {23, 22, 22, 23, 23, 24};
        static const uint16_t codes[] = {0x55, 0x3F, 0x40, 0x42, 0x44, 0x45, 0x46, 0x47, 0x1D2, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24};
        static const struct { uint8_t what; const uint8_t *ivs, *other; uint16_t only; int value; uint8_t want; } cases[] = {
            {0, dark, fight, 0x44, 15, 2}, {0, fight, fight, 0x44, 15, 0}, {1, spark, fight, 0x1D2, 10, 2}, {1, fight, fight, 0x1D2, 10, 1},
            {2, fight, fight, 0, 0, 2}, {2, dark, fight, 0, 0, 0}, {3, fire, fight, 0x22, 40, 2}, {3, fight, fight, 0x22, 40, 1}, {4, dark, fight, 0x1F, -40, 2}, {4, dark, dark, 0x1F, -40, 1},
            {5, fire, fight, 0x23, -60, 2}, {5, fight, fight, 0x23, -60, 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const unsigned what = cases[i].what;
            load(1, 1, what == 2 ? 100 : 0);
            uint8_t *r = pack.bytes + pack.entries_at, *row1 = pack.bytes + pack.ai_at + 40, *types = pack.bytes + pack.types_at;
            for (unsigned k = 0; k < sizeof codes / sizeof *codes; ++k) p32(pack.bytes + pack.ai_value_at + codes[k] * 4, codes[k] == cases[i].only ? (uint32_t)cases[i].value : 0);
            row1[5] = row1[0xB] = row1[0xC] = row1[0x13] = row1[0x15] = row1[0xE] = 1; row1[0x19] = 0;
            p16(types + 1 * 44 + 8 + 7 * 2, 0x43);
            static const struct { uint16_t id, effect, power; uint8_t type, range; } rows[] = {{237, 135, 1, 0, 0}, {5, 0, 50, 17, 0}, {268, 174, 0, 13, 5}};
            for (unsigned k = 0; k < 3; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56; memset(m, 0, 56); m[1] = 10; m[2] = rows[k].type; m[3] = rows[k].range; m[4] = 100; p16(m + 22, rows[k].power); p16(m + 26, rows[k].effect);}
            if (what > 2) { r[2] = 3; memcpy(r + 192 + 2 * 80, r + 192, 80); }
            unsigned picks = 0;
            for (uint32_t seed = 0; seed < 40; ++seed) {
                make_party(party, 1, 50, 1, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][0]; C3GeneralCommand k, c[2] = {{0, 0, 2}, {0}};
                for (unsigned q = 0; q < b.party_count[1]; ++q) {C3GeneralMon *m = &b.party[1][q]; for (unsigned j = 1; j < 6; ++j) m->stats[j] = 300; m->types[0] = m->types[1] = 3; m->ability = 0;
                    memset(m->moves, 0, sizeof m->moves); m->moves[0] = 237; m->pp[0] = 10; memcpy(m->ivs, cases[i].other, 6);}
                y->hp = y->max_hp = 9999; y->types[0] = y->types[1] = what == 2 || what == 4 ? 7 : 0; y->ability = 0; y->stats[2] = y->stats[4] = 100;
                if (what < 2) {
                    memcpy(f->ivs, cases[i].ivs, 6); f->moves[what] = 237; f->pp[what] = 10; f->moves[1 - what] = what ? 268 : 5; f->pp[1 - what] = 10;
                    CHECK(c3_general_battle_choose(&b, &pack, 2, &k)); picks += k.slot == 0;
                } else if (what == 2) {
                    const unsigned act = b.active[1][0]; memcpy(f->ivs, cases[i].ivs, 6); b.party[1][1 - act].moves[0] = 3;
                    CHECK(c3_general_battle_turn(&b, &pack, c, error)); picks += b.active[1][0] != act;
                } else {
                    b.party[1][0].hp = 1; y->stats[5] = 999;
                    if (what == 5) { memset(y->moves, 0, sizeof y->moves); y->moves[0] = 237; y->pp[0] = 10; memcpy(y->ivs, cases[i].ivs, 6); b.party[1][1].types[0] = b.party[1][1].types[1] = 0; }
                    else memcpy(b.party[1][2].ivs, cases[i].ivs, 6);
                    CHECK(c3_general_battle_turn(&b, &pack, c, error));
                    CHECK(!b.party[1][0].hp && b.active[1][0] != 255);
                    picks += b.active[1][0] == 2;
                }
            }
            int ok = cases[i].want == (picks == 40 ? 2 : picks ? 1 : 0);
            if (!ok) fprintf(stderr, "hidden power knowledge case %u: %u\n", i, picks);
            CHECK(ok);
        }
    }
    {   /* Pain Split's estimate, what the target would lose, against a plain
         * attack's: the greater alone has code 0x44, and it may be negative. */
        static const struct { uint16_t own, foe; uint8_t want; } cases[] = {{1, 9999, 2}, {9999, 200, 0}, {200, 200, 0}};
        for (unsigned i = 0; i < 3; ++i) {
            load(1, 1, 0); unsigned picks = 0;
            uint8_t *row1 = pack.bytes + pack.ai_at + 40; row1[0x13] = row1[0x15] = 0; row1[0xE] = 1; row1[0x19] = 0;
            for (unsigned k = 0x45; k <= 0x47; ++k) p32(pack.bytes + pack.ai_value_at + k * 4, 0);
            for (unsigned k = 0; k < 2; ++k) {uint8_t *m = pack.bytes + 128 + (k ? 5 : 220) * 56; memset(m, 0, 56); m[1] = 10; m[4] = 100; p16(m + 22, k ? 50 : 0); p16(m + 26, k ? 0 : 91);}
            for (uint32_t seed = 0; seed < 40; ++seed) {
                make_party(party, 1, 50, 2, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 1u, error));
                C3GeneralMon *f = &b.party[1][b.active[1][0]], *y = &b.party[0][b.active[0][0]]; C3GeneralCommand k;
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 220; f->pp[0] = 10; f->moves[1] = 5; f->pp[1] = 10;
                f->max_hp = y->max_hp = 9999; f->hp = cases[i].own; y->hp = cases[i].foe; y->types[0] = y->types[1] = 0;
                CHECK(c3_general_battle_choose(&b, &pack, 2, &k)); picks += k.slot == 0;
            }
            CHECK(cases[i].want == (picks == 40 ? 2 : picks ? 1 : 0));
        }
    }
    {   /* Whom the trainer passes to: one draw among the first group with
         * anyone in it (key player 3, 1, 0, then any; part 2 first). */
        static const struct { uint8_t kind[4], part[4], see_kind, see_part, any, want; } cases[] = {
            {{0, 3, 1, 3}, {1, 1, 2, 2}, 1, 1, 0, 8}, {{0, 3, 1, 3}, {1, 1, 2, 1}, 1, 1, 0, 10}, {{0, 1, 1, 0}, {1, 1, 2, 1}, 1, 1, 0, 4},
            {{0, 1, 1, 2}, {1, 1, 1, 1}, 1, 1, 0, 6}, {{0, 2, 0, 0}, {1, 1, 2, 1}, 1, 1, 0, 4}, {{0, 2, 2, 0}, {1, 1, 1, 1}, 1, 1, 0, 9},
            {{2, 2, 2, 2}, {1, 1, 1, 1}, 1, 1, 0, 15}, {{0, 3, 1, 3}, {1, 1, 1, 1}, 0, 1, 0, 15}, {{0, 3, 1, 3}, {1, 1, 2, 2}, 1, 0, 0, 10},
            {{0, 3, 1, 3}, {1, 1, 2, 2}, 1, 1, 1, 15}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            uint8_t *row1 = pack.bytes + pack.ai_at + 40, seen = 0;
            row1[0] = cases[i].any; row1[4] = cases[i].see_kind; row1[0x14] = cases[i].see_part;
            static const struct { uint16_t id, effect; } rows[] = {{226, 127}, {6, 85}};
            for (unsigned k = 0; k < 2; ++k) {uint8_t *m = pack.bytes + 128 + rows[k].id * 56;
                memset(m, 0, 56); m[1] = 10; m[3] = 5; p16(m + 26, rows[k].effect);}
            for (uint32_t seed = 0; seed < 60; ++seed) {
                uint64_t draws[2];
                for (unsigned splash = 0; splash < 2; ++splash) {
                    make_party(party, 1, 50, 1, 0);
                    CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed * 7919u + 3u, error));
                    b.active[1][0] = 0; b.party_count[1] = 5;
                    for (unsigned k = 1; k < 5; ++k) { b.party[1][k] = b.party[1][0]; b.party[1][k].hp = 90;
                        b.party[1][k].key_player = cases[i].kind[k - 1]; b.party[1][k].part = cases[i].part[k - 1]; }
                    C3GeneralMon *f = &b.party[1][0];
                    memset(f->moves, 0, sizeof f->moves); f->moves[0] = splash ? 6 : 226; f->pp[0] = 10;
                    b.party[0][0].moves[0] = 6; b.party[0][0].pp[0] = 10;
                    C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
                    CHECK(c3_general_battle_turn(&b, &pack, c, error));
                    draws[splash] = b.rng.draws;
                    if (!splash) { CHECK(b.active[1][0] >= 1 && b.active[1][0] <= 4); seen |= (uint8_t)(1u << (b.active[1][0] - 1)); }
                }
                CHECK(draws[0] == draws[1] + 1);
            }
            if (seen != cases[i].want) fprintf(stderr, "pass group case %u: %u\n", i, seen);
            CHECK(seen == cases[i].want);
        }
    }
    {   /* The estimates count them: move 4 against a Ground 40 (move 5). */
        static const struct { uint8_t type, power, mud, water, charged; uint16_t want; } cases[] = {
            {13, 60, 0, 0, 0, 4}, {13, 60, 1, 0, 0, 5}, {13, 60, 0, 1, 0, 4}, {10, 20, 0, 0, 0, 4}, {10, 20, 0, 1, 0, 5},
            {13, 30, 0, 0, 0, 5}, {13, 30, 0, 0, 2, 4}, {4, 30, 0, 0, 2, 5}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            load(1, 1, 0);
            uint8_t *m4 = pack.bytes + 128 + 4 * 56, *m5 = pack.bytes + 128 + 5 * 56;
            memset(m4, 0, 56); memset(m5, 0, 56);
            m4[1] = 10; m4[2] = cases[i].type; m4[4] = 100; p16(m4 + 22, cases[i].power);
            m5[1] = 10; m5[2] = 4; m5[4] = 100; p16(m5 + 22, 40);
            for (uint32_t seed = 0; seed < 10; ++seed) {
                make_party(party, 1, 50, 1, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
                b.party[0][0].hp = b.party[0][0].max_hp = b.party[0][0].stats[0] = 999;
                b.party[0][0].mud_sport = cases[i].mud; b.party[0][0].water_sport = cases[i].water;
                C3GeneralMon *f = &b.party[1][b.active[1][0]];
                memset(f->moves, 0, sizeof f->moves); f->moves[0] = 4; f->pp[0] = 10; f->moves[1] = 5; f->pp[1] = 10;
                f->charged = cases[i].charged; f->stats[5] = 999; f->stats[1] = f->stats[3] = 500; /* the +2 counts for little */
                C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
                CHECK(c3_general_battle_turn(&b, &pack, c, error));
                if (foe_move(&b) != cases[i].want) fprintf(stderr, "sport estimate case %u\n", i);
                CHECK(foe_move(&b) == cases[i].want);
            }
        }
    }
    {   /* fightTrainerAiSelectIrekaeDasuFightPokemon after a faint: three foes,
         * the lead knocked out. Scored (row 1): the fastest reserve (0x21,
         * +50) comes in, not the next in party order; a reserve weak to the
         * hero's Fire move (0x23, -60) loses that lead; PokemonDataOrderOut
         * (+2) sends party order; PokemonSelectRandom (+0) draws either. */
        static const struct { uint8_t order, random, weak; } modes[] = {{0, 0, 0}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}};
        for (unsigned mode = 0; mode < 4; ++mode) {
            load(1, 1, 0);
            uint8_t *r = pack.bytes + pack.entries_at, *row1 = pack.bytes + pack.ai_at + 40;
            r[2] = 3; memcpy(r + 192 + 2 * 80, r + 192, 80);
            row1[2] = modes[mode].order; row1[0] = modes[mode].random;
            unsigned seen[3] = {0, 0, 0};
            for (uint32_t seed = 0; seed < 24; ++seed) {
                make_party(party, 1, 50, 1, 0);
                CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
                CHECK(b.party_count[1] == 3 && b.active[1][0] == 0);
                b.party[1][0].hp = 1; b.party[1][0].stats[5] = 1;
                b.party[1][1].stats[5] = modes[mode].weak ? 200 : 10;
                b.party[1][2].stats[5] = modes[mode].weak ? 10 : 200;
                if (modes[mode].weak) b.party[1][1].types[0] = b.party[1][1].types[1] = 0; /* Fire is 2x on Normal */
                b.party[0][0].stats[5] = 999;
                C3GeneralCommand c[2] = {{0, 0, 2}, {0}};
                CHECK(c3_general_battle_turn(&b, &pack, c, error));
                CHECK(b.party[1][0].hp == 0 && b.active[1][0] != 255);
                ++seen[b.active[1][0]];
            }
            if (mode == 0 || mode == 1) CHECK(seen[2] == 24);
            if (mode == 2) CHECK(seen[1] == 24);
            if (mode == 3) CHECK(seen[1] > 3 && seen[2] > 3);
        }
    }
    {   /* Both fell at once: the trainer picks before the hero's next one is
         * out (fn_802230BC, then fn_80222EF0), so its Fire move does not
         * keep the faster Normal one (+50) in its ball. */
        for (unsigned fire = 0; fire < 2; ++fire) for (uint32_t seed = 0; seed < 8; ++seed) {
            load(1, 1, 0); moves(); uint8_t *r = pack.bytes + pack.entries_at, *boom = pack.bytes + 128 + 4 * 56; r[2] = 3; memcpy(r + 192 + 2 * 80, r + 192, 80);
            p16(boom + 26, 7); boom[3] = 6;
            make_party(party, 1, 50, 2, 0); CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
            for (unsigned k = 0; k < 4; ++k) { b.party[0][0].moves[k] = 4; b.party[0][0].pp[k] = 5; b.party[0][1].moves[k] = fire ? 3 : 1; b.party[0][1].pp[k] = 5; }
            b.party[1][0].hp = 1; b.party[0][0].stats[5] = 999; b.party[1][1].stats[5] = 200; b.party[1][2].stats[5] = 10; b.party[1][1].types[0] = b.party[1][1].types[1] = 0;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0}}; CHECK(c3_general_battle_turn(&b, &pack, c, error));
            CHECK(!b.party[0][0].hp && !b.party[1][0].hp && b.active[0][0] == 1 && b.active[1][0] == 1);
        }
    }
    {   /* A spectator battle (side-0 CPU trainer) and an old pack keep working:
         * a version-2 pack has no AI rows and falls back to the uniform policy. */
        size_t n; uint8_t *bytes = make_pack(2, 50, &n); C3BattlePack old = {0};
        CHECK(c3_battle_pack_decode(&old, bytes, n, error) && !old.ai_count);
        make_party(party, 1, 50, 2, 0);
        CHECK(c3_general_battle_begin(&b, &old, 0, party, 3, error));
        C3GeneralCommand c; CHECK(c3_general_battle_choose(&b, &old, 2, &c) && c.kind == 0);
        c3_battle_pack_free(&old); free(bytes);
    }
    check_ratings();
    check_ratings_more(); check_statuses(); check_leaving(); check_kinds(); check_aims(); check_items(); check_after_item();
    c3_battle_pack_free(&pack);
    puts("battle-trainer-ai: scored moves, random rows, KO preference, switching and replacement choice ok");
    return 0;
}
