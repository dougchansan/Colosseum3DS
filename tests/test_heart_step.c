/* The heart gauge step callback fn_801ED3B8 (src/heart_step.c) and the
 * gauge formula pokemonAddDpFormPokemonDpFilterId (heart_gauge.h), on the
 * synthetic game-state fixture with synthetic tables: no original data. */
#define main c3_heart_game_state_fixture_main
#include "test_game_state.c"
#undef main
#include "colosseum3ds/heart_gauge.h"
#include "colosseum3ds/heart_step.h"
#include "colosseum3ds/relive.h"

#define DAYCARE 0x8168u
#define SHADOW_BLOCK 0x1b014u

static int32_t dp_of(const uint8_t *r) { return (int32_t)r32(r + 0xdc); }
static void set_dp(uint8_t *r, int32_t dp) { w32(r + 0xdc, (unsigned)dp); }
static void set_nature(uint8_t *r, unsigned nature) { w32(r + 4, nature); }

static void synthetic_tables(C3HeartTables *t)
{
    memset(t, 0, sizeof *t);
    t->nature_count = 25; t->rate_count = 8; t->filter_count = 6;
    for (unsigned i = 0; i < 25; ++i) memset(t->nature[i], 1, 10); /* rate row 1 everywhere */
    t->nature[0][C3_HEART_WALK] = 6;     /* x3/2 */
    t->nature[0][C3_HEART_DAYCARE] = 2;  /* x9/10 */
    t->nature[0][C3_HEART_FIGHTOUT] = 3; /* waru 0: no change */
    t->nature[3][C3_HEART_WALK] = 9;     /* no such row: no change */
    t->nature[4][C3_HEART_WALK] = 7;     /* x11/10 */
    static const uint8_t rates[16] = {0, 0, 1, 1, 9, 10, 5, 0, 1, 1, 1, 1, 3, 2, 11, 10};
    memcpy(t->rates, rates, sizeof rates);
    for (unsigned i = 0; i < 6; ++i) t->filter[i] = (int8_t)-(int)(i + 1); /* -1 .. -6 */
}

static uint16_t steps_of(C3GameState *s, unsigned id)
{
    uint16_t v = 0xffff;CHECK(c3_game_state_shadow_steps(s, id, &v));return v;
}

static void step(C3GameState *s, const C3HeartTables *t, C3HeartStepReport *r)
{
    C3HeartStepReport local;CHECK(c3_heart_step(s, t, r ? r : &local));
}

static void put_member(C3GameState *s, unsigned slot, uint8_t *r, unsigned condition, unsigned hp, unsigned friendship)
{
    w16(r + 0x64, condition); w16(r + 0x8a, hp); w16(r + 0xb0, friendship); w16(r + 0x8c, 20);
    memcpy((uint8_t *)c3_game_state_body(s, NULL) + PARTY + slot * 0x138, r, 0x138);   /* any species */
}
static unsigned member(const C3GameState *s, unsigned slot, unsigned at)
{
    uint8_t r[0x138];CHECK(c3_game_state_pokemon(s, slot, r));return r16(r + at);
}
/* How often friendship rises by `by` in `rolls` rolls over of the counter. */
static unsigned gains(C3GameState *s, const C3HeartTables *t, uint8_t *r, unsigned start, unsigned by, unsigned rolls)
{
    unsigned n = 0;
    for (unsigned i = 0; i < rolls; ++i) {
        C3WalkCounters w = {0, 0xff};
        put_member(s, 0, r, 0, 10, start);CHECK(c3_walk_friendship(s, t, &w) && !w.friendship);
        unsigned now = member(s, 0, 0xb0);CHECK(now == start || now == start + by);n += now != start;
    }
    return n;
}
/* cbPoison and cbTsureFriend (hero_move.c). */
static void check_walk(C3GameState *s, C3HeartTables *t, const uint8_t starter[0x138])
{
    static const uint8_t fifth[3] = {1, 2, 3}, seventh[3] = {(uint8_t)-5, (uint8_t)-6, (uint8_t)-10};
    memcpy(t->friend_row[5], fifth, 3); memcpy(t->friend_row[7], seventh, 3); t->soothe_bell = 184;
    uint8_t a[0x138], b[0x138]; memcpy(a, starter, sizeof a); memcpy(b, starter, sizeof b);
    a[0x0f] = b[0x0f] = 4; w16(a + 0x88, 0); w16(b + 0x88, 0); w16(a + 0xd8, 0); w16(b + 0xd8, 0);
    C3WalkCounters w = {0, 0}; C3WalkPoison p;
    /* Three steps do nothing, the fourth takes 1 HP from both kinds of poison. */
    put_member(s, 0, a, 3, 5, 70); put_member(s, 1, b, 4, 2, 70);
    for (unsigned i = 0; i < 3; ++i) CHECK(c3_walk_poison(s, t, &w, &p) && !p.hurt && !p.living && member(s, 0, 0x8a) == 5);
    CHECK(c3_walk_poison(s, t, &w, &p) && p.hurt == 3 && !p.fainted && p.living == 2 && !w.poison);
    CHECK(member(s, 0, 0x8a) == 4 && member(s, 1, 0x8a) == 1 && member(s, 1, 0xb0) == 70);
    /* The last HP: it faints, keeps its condition and loses friendship. */
    w.poison = 3; CHECK(c3_walk_poison(s, t, &w, &p) && p.hurt == 3 && p.fainted == 2 && p.living == 1);
    CHECK(member(s, 1, 0x8a) == 0 && member(s, 1, 0x64) == 4 && member(s, 1, 0xb0) == 65 && member(s, 0, 0xb0) == 70);
    /* One that has fainted loses no more; with the last one nobody is left. */
    put_member(s, 0, a, 3, 1, 250);
    w.poison = 3; CHECK(c3_walk_poison(s, t, &w, &p) && p.hurt == 1 && p.fainted == 1 && !p.living);
    CHECK(member(s, 0, 0xb0) == 240 && member(s, 1, 0xb0) == 65);
    /* No other condition hurts; whoever has HP counts as left. */
    for (unsigned id = 0; id < 10; ++id) {
        put_member(s, 0, a, id, 9, 70); w.poison = 3; CHECK(c3_walk_poison(s, t, &w, &p));
        int hurts = id == 3 || id == 4;
        CHECK(p.hurt == hurts && p.living == 1 && member(s, 0, 0x8a) == 9u - (unsigned)hurts);
    }
    /* Marked as an illegal one: no member at all. */
    a[0xcd] = 1; put_member(s, 0, a, 3, 9, 70); w.poison = 3;
    CHECK(c3_walk_poison(s, t, &w, &p) && !p.hurt && !p.living && member(s, 0, 0x8a) == 9); a[0xcd] = 0;

    /* An Egg that loses its last HP keeps its friendship. */
    a[0xcb] = 1; put_member(s, 0, a, 3, 1, 70); w.poison = 3;
    CHECK(c3_walk_poison(s, t, &w, &p) && p.fainted == 1 && member(s, 0, 0xb0) == 70); a[0xcb] = 0;

    /* Friendship: every 0x100th step, one time in two. */
    put_member(s, 1, b, 0, 0, 70); put_member(s, 0, a, 0, 10, 70); w.friendship = 0;
    for (unsigned i = 0; i < 0xff; ++i) CHECK(c3_walk_friendship(s, t, &w) && member(s, 0, 0xb0) == 70);
    CHECK(w.friendship == 0xff);
    unsigned half = gains(s, t, a, 70, 1, 400); CHECK(half > 150 && half < 250);
    CHECK(member(s, 1, 0xb0) == 70); /* fainted: never */
    CHECK(gains(s, t, a, 100, 2, 40) && gains(s, t, a, 200, 3, 40) && gains(s, t, a, 99, 1, 40) && gains(s, t, a, 199, 2, 40));
    t->soothe_bell = 0; CHECK(gains(s, t, a, 150, 2, 40)); t->soothe_bell = 184; /* no item is no bell */
    w16(a + 0x88, 184); CHECK(gains(s, t, a, 150, 3, 40)); /* Soothe Bell x1.5 */
    a[0x0f] = 11; CHECK(gains(s, t, a, 150, 4, 40));       /* and a Luxury Ball */
    w16(a + 0x88, 0); CHECK(gains(s, t, a, 254, 1, 40)); a[0x0f] = 4;
    a[0xcb] = 1; CHECK(!gains(s, t, a, 70, 1, 40)); a[0xcb] = 0;
    a[0xcd] = 1; CHECK(!gains(s, t, a, 70, 1, 40)); a[0xcd] = 0;
    unsigned species = r16(a); w16(a, 0x19c); CHECK(!gains(s, t, a, 70, 1, 40)); w16(a, species);

    /* A Shadow Pokemon: its own friendship at +0xE4, only below 60% of the
     * gauge it began with; both count for the row. */
    uint8_t *initial = (uint8_t *)c3_game_state_body(s, NULL) + 0x1b014 + 5 * 24 + 0x4a6;
    unsigned was = r16(initial); w16(initial, 100); w16(a + 0xd8, 5); w16(a + 0xe4, 40);
    for (unsigned i = 0; i < 40; ++i) {
        set_dp(a, 6000); put_member(s, 0, a, 0, 10, 70); w.friendship = 0xff;
        CHECK(c3_walk_friendship(s, t, &w) && member(s, 0, 0xe4) == 40 && member(s, 0, 0xb0) == 70);
    }
    unsigned rose = 0; set_dp(a, 5999);
    for (unsigned i = 0; i < 40; ++i) {
        put_member(s, 0, a, 0, 10, 70); w.friendship = 0xff;CHECK(c3_walk_friendship(s, t, &w));
        unsigned pool = member(s, 0, 0xe4);CHECK((pool == 40 || pool == 42) && member(s, 0, 0xb0) == 70); rose += pool == 42;
    }
    CHECK(rose);
    put_member(s, 0, a, 3, 1, 70); w.poison = 3;
    CHECK(c3_walk_poison(s, t, &w, &p) && p.fainted == 1 && member(s, 0, 0xe4) == 34 && member(s, 0, 0xb0) == 70);
    set_dp(a, 6000); put_member(s, 0, a, 3, 1, 70); w.poison = 3;
    CHECK(c3_walk_poison(s, t, &w, &p) && p.fainted == 1 && member(s, 0, 0xe4) == 40 && member(s, 0, 0xb0) == 70);
    set_dp(a, -100); CHECK(gains(s, t, a, 70, 1, 40) && member(s, 0, 0xe4) == 40); /* purified: an ordinary one */
    w16(initial, was); w16(a + 0xd8, 0); w16(a + 0xe4, 0);

    /* The glow: up in an eighth of a second, held to a quarter, gone at half. */
    CHECK(c3_walk_poison_glow(-1.0f) == 0.0f && c3_walk_poison_glow(0.0f) == 0.0f && c3_walk_poison_glow(0.0625f) == 0.5f);
    CHECK(c3_walk_poison_glow(0.125f) == 1.0f && c3_walk_poison_glow(0.25f) == 1.0f && c3_walk_poison_glow(0.375f) == 0.5f);
    CHECK(c3_walk_poison_glow(0.5f) == 0.0f && c3_walk_poison_glow(9.0f) == 0.0f);
    /* Its clock: a long frame cannot skip it, and it ends by itself. */
    CHECK(c3_walk_poison_glow_next(-1.0f, 0.02f) == -1.0f && c3_walk_poison_glow_next(0.0f, 0.02f) == 0.02f);
    CHECK(c3_walk_poison_glow_next(0.0f, 0.8f) == 0.05f && c3_walk_poison_glow_next(0.1f, -1.0f) == 0.1f);
    CHECK(c3_walk_poison_glow_next(0.49f, 0.02f) == -1.0f);
    CHECK(!c3_walk_poison(NULL, t, &w, &p) && !c3_walk_friendship(s, NULL, &w) && !c3_walk_poison(s, t, NULL, NULL));
}

int main(void)
{
    /* ---- the formula, single precision as the original ---------------- */
    CHECK(c3_heart_dp_apply(12900, -1.0f, 1, 1) == 12800);
    CHECK(c3_heart_dp_apply(12900, -2.0f, 3, 2) == 12600);
    CHECK(c3_heart_dp_apply(12900, -1.0f, 11, 10) == 12790);
    CHECK(c3_heart_dp_apply(13000, -1.0f, 11, 10) == 12889); /* f32 truncation, not 12890 */
    CHECK(c3_heart_dp_apply(5800, -3.0f, 9, 10) == 5530);
    CHECK(c3_heart_dp_apply(150, -2.0f, 3, 2) == 0);          /* never below 0 */
    CHECK(c3_heart_dp_apply(0, -1.0f, 1, 1) == 0);

    C3HeartTables t;synthetic_tables(&t);
    unsigned kake = 0, waru = 0;
    CHECK(c3_heart_rate(t.nature[0], t.rates, 8, C3_HEART_WALK, &kake, &waru) && kake == 3 && waru == 2);
    CHECK(c3_heart_rate(t.nature[0], t.rates, 8, C3_HEART_DAYCARE, &kake, &waru) && kake == 9 && waru == 10);
    CHECK(!c3_heart_rate(t.nature[0], t.rates, 8, C3_HEART_FIGHTOUT, &kake, &waru)); /* waru 0 */
    CHECK(!c3_heart_rate(t.nature[3], t.rates, 8, C3_HEART_WALK, &kake, &waru));     /* row 9 */
    CHECK(!c3_heart_rate(t.nature[0], t.rates, 8, 5, &kake, &waru));

    /* ---- proc1Step's accumulator: one step per whole 7.0 units -------- */
    C3HeartWalk walk = {0};
    CHECK(c3_heart_walk(&walk, 6.5f) == 0);
    CHECK(c3_heart_walk(&walk, 0.5f) == 1);
    CHECK(c3_heart_walk(&walk, 21.0f) == 3);
    CHECK(c3_heart_walk(&walk, -5.0f) == 0 && c3_heart_walk(&walk, 6.99f) == 0);

    /* ---- a game state: party slot 0 Shadow (ID 5), slot 1 Shadow at 0 -- */
    char directory[] = "/tmp/c3-heart-XXXXXX", path[1024], error[C3_GAME_ERROR_SIZE];
    CHECK(mkdtemp(directory) != NULL);
    unsigned char *pack = synthetic_pack();
    /* Flag 0xD1 counts steps: 16 bits wide, as retail (bits stay contiguous). */
    for (unsigned i = 0, bit = 0; i < 3593; ++i) {
        unsigned width = i == 31 ? 32u : i == 0xD1 ? 16u : 1u;
        pack[FLAGS + i * 8] = (unsigned char)(0xc0 | width); w16(pack + FLAGS + i * 8 + 4, bit); bit += width;
    }
    sign_pack(pack);
    snprintf(path, sizeof path, "%s/game.c3g", directory); write_file(path, pack, PACK_SIZE); free(pack);
    C3GameState s = {0};CHECK(c3_game_state_new(&s, "WES", 7, path, error));
    uint8_t *body = (uint8_t *)c3_game_state_body(&s, NULL);
    uint8_t a[0x138], b[0x138], r[0x138];
    CHECK(c3_game_state_pokemon(&s, 0, a) && r16(a) && c3_game_state_pokemon(&s, 1, b) && r16(b));
    uint8_t starter[0x138];memcpy(starter, b, sizeof starter);
    w16(a + 0xd8, 5); set_dp(a, 12900); set_nature(a, 0); CHECK(c3_game_state_set_pokemon(&s, 0, a));
    w16(b + 0xd8, 6); set_dp(b, 0); set_nature(b, 0); CHECK(c3_game_state_set_pokemon(&s, 1, b));
    CHECK(steps_of(&s, 5) == 0 && steps_of(&s, 6) == 0);
    /* The counter is save status 0xF row id*0xC + 6. */
    CHECK(r16(body + SHADOW_BLOCK + 5 * 12 + 6) == 0);

    /* 0x100 steps only count; step 0x101 drops the gauge and resets. */
    C3HeartStepReport rep;
    for (unsigned i = 0; i < 0x100; ++i) { step(&s, &t, &rep); CHECK(rep.counted == 1 && !rep.dropped); }
    CHECK(steps_of(&s, 5) == 0x100 && r16(body + SHADOW_BLOCK + 5 * 12 + 6) == 0x100);
    CHECK(steps_of(&s, 6) == 0); /* a gauge at 0 does not count */
    CHECK(c3_game_state_pokemon(&s, 0, r) && dp_of(r) == 12900);
    step(&s, &t, &rep);
    CHECK(rep.dropped == 1 && !rep.counted && steps_of(&s, 5) == 0);
    CHECK(c3_game_state_pokemon(&s, 0, r) && dp_of(r) == 12600); /* -2 x 3/2 gauge units */
    for (unsigned i = 0; i < 0x101; ++i) step(&s, &t, NULL);
    CHECK(c3_game_state_pokemon(&s, 0, r) && dp_of(r) == 12300 && steps_of(&s, 5) == 0);

    /* Another nature's rate: x11/10 and the f32 truncation. */
    set_dp(a, 13000); set_nature(a, 4); CHECK(c3_game_state_set_pokemon(&s, 0, a));
    CHECK(c3_game_state_set_shadow_steps(&s, 5, 0x100));
    step(&s, &t, &rep); CHECK(rep.dropped == 1 && c3_game_state_pokemon(&s, 0, r) && dp_of(r) == 12780);
    set_dp(a, 6620); CHECK(c3_game_state_set_pokemon(&s, 0, a));
    CHECK(c3_game_state_set_shadow_steps(&s, 5, 0x100));
    step(&s, &t, &rep); CHECK(rep.dropped == 1 && c3_game_state_pokemon(&s, 0, r) && dp_of(r) == 6399); /* not 6400 */

    /* No rate row: the counter still resets, the gauge stays. */
    set_dp(a, 5000); set_nature(a, 3); CHECK(c3_game_state_set_pokemon(&s, 0, a));
    CHECK(c3_game_state_set_shadow_steps(&s, 5, 0x100));
    step(&s, &t, &rep); CHECK(!rep.dropped && steps_of(&s, 5) == 0 && c3_game_state_pokemon(&s, 0, r) && dp_of(r) == 5000);

    /* The floor at 0, after which the counter stops. */
    set_dp(a, 150); set_nature(a, 0); CHECK(c3_game_state_set_pokemon(&s, 0, a));
    CHECK(c3_game_state_set_shadow_steps(&s, 5, 0x100));
    step(&s, &t, &rep); CHECK(rep.dropped == 1 && c3_game_state_pokemon(&s, 0, r) && dp_of(r) == 0);
    step(&s, &t, &rep); CHECK(!rep.counted && steps_of(&s, 5) == 0);

    /* A purified Shadow ID (its purify flag set) does not count. */
    set_dp(a, 5000); CHECK(c3_game_state_set_pokemon(&s, 0, a));
    CHECK(c3_game_state_set_flag(&s, c3_relive_purify_flag(5), 1));
    step(&s, &t, &rep); CHECK(!rep.counted && steps_of(&s, 5) == 0);
    CHECK(c3_game_state_set_flag(&s, c3_relive_purify_flag(5), 0));
    step(&s, &t, &rep); CHECK(rep.counted == 1 && steps_of(&s, 5) == 1);

    /* A purified record (gauge -100, ID kept, flag clear) counts, as the
     * original's dp != 0 test does, but its gauge never changes. */
    set_dp(a, -100); CHECK(c3_game_state_set_pokemon(&s, 0, a));
    CHECK(c3_game_state_set_shadow_steps(&s, 5, 0x100));
    step(&s, &t, &rep); CHECK(!rep.dropped && steps_of(&s, 5) == 0 && c3_game_state_pokemon(&s, 0, r) && dp_of(r) == -100);

    /* Not Shadow, and an ID past the table: nothing stored. */
    w16(a + 0xd8, 0); set_dp(a, 5000); CHECK(c3_game_state_set_pokemon(&s, 0, a));
    step(&s, &t, &rep); CHECK(!rep.counted && !rep.dropped);
    w16(a + 0xd8, 0x61); CHECK(c3_game_state_set_pokemon(&s, 0, a));
    for (unsigned i = 0; i < 0x200; ++i) step(&s, &t, &rep);
    CHECK(!rep.dropped && c3_game_state_pokemon(&s, 0, r) && dp_of(r) == 5000 && steps_of(&s, 0x61) == 0);
    w16(a + 0xd8, 0); CHECK(c3_game_state_set_pokemon(&s, 0, a));

    /* ---- flags 0xD0 / 0xD1 ------------------------------------------- */
    uint32_t v = 1;
    CHECK(c3_game_state_get_flag(&s, 0xD1, &v) && v == 0); /* 0xD0 clear: no count */
    CHECK(c3_game_state_set_flag(&s, 0xD0, 1));
    step(&s, &t, NULL); step(&s, &t, NULL);
    CHECK(c3_game_state_get_flag(&s, 0xD1, &v) && v == 2);
    CHECK(c3_game_state_set_flag(&s, 0xD1, 9999));
    step(&s, &t, NULL); CHECK(c3_game_state_get_flag(&s, 0xD1, &v) && v == 10000);
    step(&s, &t, NULL); CHECK(c3_game_state_get_flag(&s, 0xD1, &v) && v == 10000);
    CHECK(c3_game_state_set_flag(&s, 0xD0, 0));
    step(&s, &t, NULL); CHECK(c3_game_state_get_flag(&s, 0xD1, &v) && v == 10000);

    /* ---- the Day Care: a Shadow Pokemon (ID 7) ----------------------- */
    uint8_t d[0x138];memcpy(d, starter, sizeof d);
    w16(d + 0xd8, 7); set_dp(d, 1000); set_nature(d, 0);
    body[DAYCARE] = 1; memcpy(body + DAYCARE + 8, d, sizeof d); w16(body + DAYCARE + 2, 0x1234);
    CHECK(c3_game_state_daycare_occupied(&s));
    step(&s, &t, &rep); CHECK(rep.daycare == 1 && steps_of(&s, 7) == 1);
    CHECK(r16(body + DAYCARE + 2) == 0x1234); /* 0xD0 clear: the halfword is left */
    CHECK(c3_game_state_set_shadow_steps(&s, 7, 0x100));
    CHECK(c3_game_state_set_flag(&s, 0xD0, 1) && c3_game_state_set_flag(&s, 0xD1, 50));
    step(&s, &t, &rep);
    CHECK((rep.daycare & 2) && steps_of(&s, 7) == 0);
    CHECK(c3_game_state_daycare_pokemon(&s, r) && dp_of(r) == 640); /* -4 x 9/10 */
    CHECK(r16(body + DAYCARE + 2) == 51);                             /* flag 0xD1's count */

    /* ---- the Day Care: any other Pokemon gains 1 experience a step ---- */
    memcpy(d, starter, sizeof d);
    set_nature(d, 0); d[0x60] = 5; w32(d + 0x5c, 48);
    for (unsigned i = 0; i < 4; ++i) { w16(d + 0x78 + i * 4, 1 + i); d[0x7a + i * 4] = 10; d[0x7b + i * 4] = 1; }
    memcpy(body + DAYCARE + 8, d, sizeof d);
    step(&s, &t, &rep); CHECK(rep.daycare == 16); /* no rows for its species: skipped */
    t.daycare_species = (uint16_t)r16(d);
    t.species_row[0] = 0; /* growth group 0: level L needs (L - 1) x 10 */
    for (unsigned i = 0; i < 6; ++i) w16(t.species_row + 0x84 + i * 2, 50);
    for (unsigned level = 1; level <= 100; ++level) w32(t.growth + level * 4, (level - 1) * 10);
    t.species_row[0xBA] = 7; w16(t.species_row + 0xBA + 2, 40); t.learn_pp[0] = 20;   /* a level-7 move first */
    t.species_row[0xBE] = 6; w16(t.species_row + 0xBE + 2, 33); t.learn_pp[1] = 35;   /* the first level-6 move */
    t.species_row[0xC2] = 6; w16(t.species_row + 0xC2 + 2, 34); t.learn_pp[2] = 30;   /* not reached */
    step(&s, &t, &rep); /* 49: still level 5 */
    CHECK(rep.daycare == 4 && c3_game_state_daycare_pokemon(&s, r) && r32(r + 0x5c) == 49 && r[0x60] == 5);
    CHECK(r16(r + 0x8c) > 0 && r16(r + 0x8a) <= r16(r + 0x8c));
    uint16_t max5 = (uint16_t)r16(r + 0x8c);
    step(&s, &t, &rep); /* 50: level 6, learns move 33 with a full list */
    CHECK(rep.daycare == (4 | 8) && rep.daycare_move == 33);
    CHECK(c3_game_state_daycare_pokemon(&s, r) && r32(r + 0x5c) == 50 && r[0x60] == 6 && r16(r + 0x8c) >= max5);
    CHECK(r16(r + 0x78) == 2 && r16(r + 0x7c) == 3 && r16(r + 0x80) == 4 && r16(r + 0x84) == 33);
    CHECK(r[0x7a] == 10 && r[0x7b] == 1 && r[0x86] == 35 && r[0x87] == 0);
    step(&s, &t, &rep); /* known already: nothing learned */
    CHECK(rep.daycare == 4 && c3_game_state_daycare_pokemon(&s, r) && r32(r + 0x5c) == 51 && r16(r + 0x84) == 33);
    /* An empty slot takes the move instead of shifting. */
    memcpy(d, r, sizeof d); w16(d + 0x84, 0); d[0x86] = d[0x87] = 0; w32(d + 0x5c, 49); d[0x60] = 5;
    memcpy(body + DAYCARE + 8, d, sizeof d);
    step(&s, &t, &rep); CHECK(rep.daycare == (4 | 8) && c3_game_state_daycare_pokemon(&s, r) && r16(r + 0x78) == 2 && r16(r + 0x84) == 33);
    /* Level 100 gains nothing. */
    memcpy(d, r, sizeof d); d[0x60] = 100; w32(d + 0x5c, 990);
    memcpy(body + DAYCARE + 8, d, sizeof d);
    step(&s, &t, &rep); CHECK(rep.daycare == 0 && c3_game_state_daycare_pokemon(&s, r) && r32(r + 0x5c) == 990);
    /* The party is untouched by the Day Care half. */
    CHECK(c3_game_state_pokemon(&s, 1, r) && dp_of(r) == 0);

    check_walk(&s, &t, starter);
    c3_game_state_free(&s);
    printf("heart step checks: %u\n", checks);
    return 0;
}
