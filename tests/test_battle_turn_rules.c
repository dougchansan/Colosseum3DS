#include "colosseum3ds/battle_general.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Original turn rules in the general battle (src/battle_general.c), on the
 * synthetic pack (no original data):
 * - fightFloorSortFightOutPokemonPtrArySub / ...CmpfightOutPokemonNimbleness:
 *   action bracket (item < switch < move), move priority, effective speed,
 *   a coin (one draw) for exact ties;
 * - fightOutPokemonGetNowNimbleness: paralysis >>2, Macho Brace >>1, Quick
 *   Claw against the turn's shared roll;
 * - fn_8022B2CC range IDs (3 random foe, 4 both foes) and fn_80232110's
 *   both-foes halving and screens;
 * - fn_80213270: screens wear off first, then poison/bad poison per
 *   Pokemon in speed order. */

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #x, error); exit(1); } } while (0)
static char error[256];
#include "battle_pack_fixture.h"

static C3BattlePack pack;
static uint8_t party[6][0x138];

static void move_row(unsigned id, int priority, unsigned range, unsigned power)
{
    uint8_t *m = pack.bytes + 128 + id * 56;
    memset(m, 0, 56);
    m[0] = (uint8_t)(int8_t)priority; m[1] = 30; m[2] = 0; m[3] = (uint8_t)range; m[4] = power ? 100 : 0;
    p16(m + 22, power); p16(m + 26, power ? 0 : 18);
}

/* A double battle, every Pokemon with the same sturdy stats: HP 999, Atk,
 * Def, SpA, SpD 100, Speed by position; no critical hits. */
static void setup(C3GeneralBattle *b, uint32_t seed, const unsigned speed[4], unsigned party_count)
{
    make_party(party, 1, 50, party_count, 0);
    CHECK(c3_general_battle_begin(b, &pack, 0, party, seed, error));
    b->info.critical = 0;
    for (unsigned s = 0; s < 2; ++s)
        for (unsigned i = 0; i < b->party_count[s]; ++i) {
            C3GeneralMon *m = &b->party[s][i];
            m->hp = m->max_hp = m->stats[0] = 999;
            for (unsigned j = 1; j < 5; ++j) m->stats[j] = 100;
            m->stats[5] = 50; m->types[0] = m->types[1] = 0;
            for (unsigned k = 0; k < 4; ++k) { m->moves[k] = (uint16_t)(k + 1); m->pp[k] = m->pp_max[k] = 30; }
        }
    for (unsigned pos = 0; pos < 4; ++pos) b->party[pos / 2][b->active[pos / 2][pos % 2]].stats[5] = (uint16_t)speed[pos];
}

/* Positions in the order their action began (a move, a ball, a switch,
 * or a "can't move" message). */
static unsigned order_of(const C3GeneralBattle *b, uint8_t out[4])
{
    unsigned n = 0, seen = 0;
    for (uint32_t i = 0; i < b->event_count; ++i) {
        const C3GeneralEvent *e = &b->events[i];
        int begins = e->kind == C3_GB_EVENT_MOVE || strstr(e->text, "can't move") || strstr(e->text, "come back");
        if (begins && e->actor < 4 && !(seen >> e->actor & 1u)) { seen |= 1u << e->actor; out[n++] = e->actor; }
    }
    return n;
}

/* Every position uses move `slot` at foe/hero position `target`. */
static void turn_all(C3GeneralBattle *b, unsigned slot, unsigned hero_target)
{
    C3GeneralCommand c[2] = {{0, (uint8_t)slot, (uint8_t)hero_target}, {0, (uint8_t)slot, (uint8_t)hero_target}};
    /* The foes use the trainer policy; give them only `slot`. */
    for (unsigned i = 0; i < b->party_count[1]; ++i)
        for (unsigned k = 0; k < 4; ++k) b->party[1][i].pp[k] = k == slot ? 30 : 0;
    CHECK(c3_general_battle_turn(b, &pack, c, error));
}

static unsigned hp_lost(const C3GeneralBattle *b, unsigned pos)
{
    unsigned total = 0;
    for (uint32_t i = 0; i < b->event_count; ++i) {
        if (b->events[i].kind == C3_GB_EVENT_HP && b->events[i].target == pos) total += b->events[i].damage;
    }
    return total;
}

/* The hero's send-outs in a log: positions and party indices, in order. */
static unsigned hero_sends(const C3GeneralBattle *b, uint8_t pos[4], uint8_t mon[4])
{
    unsigned n = 0;
    for (uint32_t i = 0; i < b->event_count && n < 4; ++i) {
        const C3GeneralEvent *e = &b->events[i];
        if (e->kind == C3_GB_EVENT_SWITCH && e->actor < 2 && strstr(e->text, "Go, ")) { pos[n] = e->actor; mon[n] = e->mon[e->actor]; ++n; }
    }
    return n;
}
/* A hero Pokemon at `pos` faints at the end of the turn (poison at 1 HP). */
static void doom(C3GeneralBattle *b, unsigned pos)
{
    C3GeneralMon *m = &b->party[0][b->active[0][pos]];
    m->hp = 1; m->status = C3_GB_POISON;
}
/* fn_80222C44 / fn_802230BC: the forced replacement after a faint. */
static void check_replacement(C3GeneralBattle *b)
{
    const unsigned sp[4] = {10, 20, 30, 40};
    static C3GeneralBattle a;
    uint8_t pos[4], mon[4];
    {   /* One faint, two in reserve: the turn stops with position 0 pending
         * and nobody sent out; the hero takes the second reserve (3). */
        setup(b, 21, sp, 4); b->choose_replace = 1; doom(b, 0);
        turn_all(b, 0, 2);
        CHECK(b->outcome == C3_GB_RUNNING && b->replace_pending == 1u && b->active[0][0] == 0 && !b->party[0][0].hp);
        CHECK(hero_sends(b, pos, mon) == 0);
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}};
        CHECK(!c3_general_battle_turn(b, &pack, c, error) && strstr(error, "send out"));
        CHECK(c3_general_battle_can_replace(b, 0, 2, 255) && c3_general_battle_can_replace(b, 0, 3, 255));
        CHECK(!c3_general_battle_can_replace(b, 0, 0, 255));  /* fainted */
        CHECK(!c3_general_battle_can_replace(b, 0, 1, 255));  /* already out */
        CHECK(!c3_general_battle_can_replace(b, 1, 2, 255));  /* position 1 is not asked */
        CHECK(!c3_general_battle_can_replace(b, 0, 4, 255));  /* no such member */
        const uint8_t dead[2] = {0, 255}, out[2] = {1, 255};
        uint32_t turn = b->turn;
        CHECK(!c3_general_battle_replace(b, &pack, dead, error) && b->replace_pending == 1u);
        CHECK(!c3_general_battle_replace(b, &pack, out, error) && b->replace_pending == 1u);
        const uint8_t pick[2] = {3, 255};
        CHECK(c3_general_battle_replace(b, &pack, pick, error));
        CHECK(b->replace_pending == 0 && b->active[0][0] == 3 && b->active[0][1] == 1 && b->turn == turn);
        CHECK(hero_sends(b, pos, mon) == 1 && pos[0] == 0 && mon[0] == 3 && b->events[0].kind == C3_GB_EVENT_SWITCH);
        CHECK(!c3_general_battle_replace(b, &pack, pick, error)); /* nothing waits now */
        turn_all(b, 0, 2);
        CHECK(b->turn == turn + 1 && b->replace_pending == 0);
    }
    {   /* Choosing what the automatic path takes (the first reserve) gives
         * the same battle as that path: same RNG, positions and HP. */
        setup(&a, 22, sp, 4); doom(&a, 0); turn_all(&a, 0, 2);
        CHECK(a.replace_pending == 0 && a.active[0][0] == 2);
        setup(b, 22, sp, 4); b->choose_replace = 1; doom(b, 0); turn_all(b, 0, 2);
        const uint8_t pick[2] = {2, 255};
        CHECK(b->replace_pending == 1u && c3_general_battle_replace(b, &pack, pick, error));
        CHECK(b->rng.draws == a.rng.draws && b->rng.seed == a.rng.seed && !memcmp(b->active, a.active, sizeof a.active));
        for (unsigned i = 0; i < 4; ++i) CHECK(b->party[0][i].hp == a.party[0][i].hp && b->party[1][i].hp == a.party[1][i].hp);
        CHECK(!strcmp(b->events[b->event_count - 1].text, a.events[a.event_count - 1].text));
    }
    {   /* Both faint in one turn: positions 0 then 1 are asked, each choice
         * taking one reserve; the send-outs follow in position order. */
        setup(b, 23, sp, 4); b->choose_replace = 1; doom(b, 0); doom(b, 1);
        turn_all(b, 0, 2);
        CHECK(b->replace_pending == 3u && hero_sends(b, pos, mon) == 0);
        CHECK(c3_general_battle_can_replace(b, 1, 2, 3) && !c3_general_battle_can_replace(b, 1, 3, 3));
        const uint8_t twice[2] = {2, 2}, pick[2] = {3, 2};
        CHECK(!c3_general_battle_replace(b, &pack, twice, error) && b->replace_pending == 3u);
        CHECK(c3_general_battle_replace(b, &pack, pick, error));
        CHECK(b->active[0][0] == 3 && b->active[0][1] == 2 && b->replace_pending == 0);
        CHECK(hero_sends(b, pos, mon) == 2 && pos[0] == 0 && mon[0] == 3 && pos[1] == 1 && mon[1] == 2);
    }
    {   /* Both faint with one reserve: only position 0 is asked; 1 stays empty. */
        setup(b, 24, sp, 3); b->choose_replace = 1; doom(b, 0); doom(b, 1);
        turn_all(b, 0, 2);
        CHECK(b->replace_pending == 1u);
        const uint8_t pick[2] = {2, 255};
        CHECK(c3_general_battle_replace(b, &pack, pick, error));
        CHECK(b->active[0][0] == 2 && b->active[0][1] == 255 && hero_sends(b, pos, mon) == 1);
        turn_all(b, 0, 2); /* the battle goes on with one Pokemon */
        CHECK(b->replace_pending == 0);
    }
    {   /* No reserve: nothing is asked and the position stays empty. */
        setup(b, 25, sp, 2); b->choose_replace = 1; doom(b, 0);
        turn_all(b, 0, 2);
        CHECK(b->outcome == C3_GB_RUNNING && b->replace_pending == 0 && b->active[0][0] == 255 && b->active[0][1] == 1);
        turn_all(b, 0, 2);
    }
    {   /* A foe faints the same turn: its experience is paid in the turn's
         * log, before the menu, not with the send-outs. */
        setup(b, 26, sp, 4); b->choose_replace = 1; doom(b, 0);
        C3GeneralMon *foe = &b->party[1][b->active[1][0]];
        foe->hp = 1; foe->status = C3_GB_POISON;
        turn_all(b, 0, 2);
        CHECK(b->replace_pending == 1u && !foe->hp);
        int exp = 0;
        for (uint32_t i = 0; i < b->event_count; ++i) exp |= strstr(b->events[i].text, "EXP. Points") != NULL;
        CHECK(exp);
        const uint8_t pick[2] = {2, 255};
        CHECK(c3_general_battle_replace(b, &pack, pick, error));
        for (uint32_t i = 0; i < b->event_count; ++i) CHECK(!strstr(b->events[i].text, "EXP. Points"));
    }
}

static unsigned count_text(const C3GeneralBattle *b, const char *s, int target)
{
    unsigned n = 0;
    for (uint32_t i = 0; i < b->event_count; ++i)
        if (strstr(b->events[i].text, s) && (target < 0 || b->events[i].target == (unsigned)target)) ++n;
    return n;
}
/* #107: Levitate (fn_802274F0) and Intimidate (fn_8022DCB8 case 0x16,
 * WS_IKAKU) in the general battle. */
static void check_abilities(C3GeneralBattle *b)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    uint8_t *hero_ability = pack.bytes + 128 + MOVES * 56 + 1 * 284 + 0x32;
    uint8_t *move4_type = pack.bytes + 128 + 4 * 56 + 2;
    {   /* A Ground move on both foes: the Levitate foe is missed, the other is hit. */
        setup(b, 31, sp, 2);
        b->party[1][b->active[1][0]].ability = 0x1A;
        *move4_type = 4;
        C3GeneralCommand c[2] = {{0, 3, 2}, {0, 0, 0}};
        for (unsigned i = 0; i < 2; ++i) for (unsigned k = 0; k < 4; ++k) b->party[1][i].pp[k] = k == 0 ? 30 : 0;
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        *move4_type = 0;
        CHECK(count_text(b, "makes Ground moves miss with Levitate!", 2) == 1);
        CHECK(hp_lost(b, 2) == 0 && hp_lost(b, 3) > 0);
    }
    {   /* At the start both hero leads intimidate both foes: -2 each, four lines after the send-outs. */
        *hero_ability = 0x16;
        setup(b, 32, sp, 2);
        *hero_ability = 0;
        CHECK(b->party[1][b->active[1][0]].stages[0] == -2 && b->party[1][b->active[1][1]].stages[0] == -2);
        CHECK(b->party[0][b->active[0][0]].stages[0] == 0 && b->party[0][b->active[0][1]].stages[0] == 0);
        CHECK(count_text(b, "'s Intimidate cuts ", -1) == 4);
        int last_send = -1, first_cut = -1;
        for (uint32_t i = 0; i < b->event_count; ++i) {
            if (b->events[i].kind == C3_GB_EVENT_SWITCH) last_send = (int)i;
            if (strstr(b->events[i].text, "Intimidate cuts") && first_cut < 0) first_cut = (int)i;
        }
        CHECK(first_cut > last_send);
        for (uint32_t i = 0; i < b->event_count; ++i)
            if (strstr(b->events[i].text, "Intimidate cuts")) CHECK(b->events[i].stat == 0 && b->events[i].stat_delta == -1 && b->events[i].actor >= 2);
    }
    {   /* Switched in mid-battle: Clear Body stops it with a message, the other foe falls one stage. */
        setup(b, 33, sp, 3);
        b->party[0][2].ability = 0x16;
        b->party[1][b->active[1][0]].ability = 0x1D;
        C3GeneralCommand c[2] = {{1, 2, 0}, {0, 0, 2}};
        for (unsigned i = 0; i < 2; ++i) for (unsigned k = 0; k < 4; ++k) b->party[1][i].pp[k] = k == 0 ? 30 : 0;
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(b->active[0][0] == 2);
        CHECK(b->party[1][b->active[1][0]].stages[0] == 0 && b->party[1][b->active[1][1]].stages[0] == -1);
        CHECK(count_text(b, "'s Clear Body prevented HERO's Intimidate from working!", 2) == 1);
        CHECK(count_text(b, "HERO's Intimidate cuts Foe FOE's Attack!", 3) == 1);
    }
    {   /* A foe already at -6 is passed over without a line. */
        setup(b, 34, sp, 3);
        b->party[0][2].ability = 0x16;
        b->party[1][b->active[1][1]].stages[0] = -6;
        C3GeneralCommand c[2] = {{1, 2, 0}, {0, 0, 2}};
        for (unsigned i = 0; i < 2; ++i) for (unsigned k = 0; k < 4; ++k) b->party[1][i].pp[k] = k == 0 ? 30 : 0;
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(b->party[1][b->active[1][1]].stages[0] == -6 && b->party[1][b->active[1][0]].stages[0] == -1);
        CHECK(count_text(b, "Intimidate cuts", 3) == 0 && count_text(b, "Intimidate cuts", 2) == 1);
    }
}

/* #102: two-turn moves. The charge turn spends the PP; the attack turn runs
 * the stored move with no command (fn_80216874 hides Fly / Dig users);
 * fightTrainerAiCheckJoutaiKieWazaHitWazaDataId says what reaches a hidden
 * Pokemon and fightTrainerAiWazaDamage149 doubles Gust on one in the air. */
static void effect_row(unsigned id, unsigned effect, unsigned power)
{
    uint8_t *m = pack.bytes + 128 + id * 56;
    memset(m, 0, 56);
    m[1] = 30; m[4] = 100; p16(m + 22, power); p16(m + 26, effect);
}
static void foes_use(C3GeneralBattle *b, uint16_t move)
{
    for (unsigned i = 0; i < b->party_count[1]; ++i) {
        b->party[1][i].moves[0] = move;
        for (unsigned k = 0; k < 4; ++k) b->party[1][i].pp[k] = k == 0 ? 30 : 0;
    }
}
static void check_two_turn(C3GeneralBattle *b)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    effect_row(76, 151, 40);  /* SOLARBEAM */
    effect_row(19, 155, 40);  /* FLY */
    effect_row(91, 155, 40);  /* DIG */
    effect_row(130, 145, 40); /* SKULL BASH */
    effect_row(16, 149, 40);  /* GUST */
    {   /* Solar Beam: charge, then the attack turn ignores the command given (a switch). */
        setup(b, 41, sp, 2);
        C3GeneralMon *h = &b->party[0][b->active[0][0]];
        h->moves[0] = 76;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        foes_use(b, 1);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "HERO took in sunlight!", 0) == 1);
        CHECK(hp_lost(b, 2) == 0 && h->charge == 1 && h->charge_target == 2 && h->pp[0] == 29 && !h->vanish);
        C3GeneralCommand bogus = {1, 5, 0};
        CHECK(c3_general_battle_command_valid(b, &pack, 0, bogus));
        C3GeneralCommand c2[2] = {bogus, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c2, error));
        CHECK(count_text(b, "took in sunlight", -1) == 0 && count_text(b, "come back", -1) == 0);
        CHECK(hp_lost(b, 2) > 0 && h->charge == 0 && h->pp[0] == 29 && b->active[0][0] == 0);
    }
    {   /* Fly: the foes' ordinary moves miss the Pokemon in the air; next turn it lands its hit. */
        setup(b, 42, sp, 2);
        C3GeneralMon *h = &b->party[0][b->active[0][0]];
        h->moves[0] = 19; b->party[0][b->active[0][1]].hp = 0;
        C3GeneralCommand c[2] = {{0, 0, 3}, {0, 0, 0}};
        foes_use(b, 1);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "HERO flew up high!", 0) == 1 && h->vanish == 1);
        CHECK(count_text(b, "attack missed!", 0) == 2 && hp_lost(b, 0) == 0);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(hp_lost(b, 3) > 0 && !h->vanish && !h->charge && hp_lost(b, 0) > 0);
    }
    {   /* Gust reaches the Pokemon in the air at double power: 40 -> 80,
         * 100*80*22/100/50 = 35, +2, STAB x1.5 = 55, 85..100% = 46..55. */
        for (uint32_t seed = 43; seed < 53; ++seed) {
            setup(b, seed, sp, 2);
            C3GeneralMon *h = &b->party[0][b->active[0][0]];
            h->moves[0] = 19; b->party[0][b->active[0][1]].hp = 0;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 0}};
            foes_use(b, 16);
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            CHECK(count_text(b, "attack missed!", 0) == 0);
            unsigned hits = 0;
            for (uint32_t i = 0; i < b->event_count; ++i)
                if (b->events[i].kind == C3_GB_EVENT_HP && b->events[i].target == 0 && b->events[i].damage) {
                    CHECK(b->events[i].damage >= 46 && b->events[i].damage <= 55); ++hits;
                }
            CHECK(hits == 2);
        }
    }
    {   /* Dig: Gust does not reach underground. */
        setup(b, 54, sp, 2);
        C3GeneralMon *h = &b->party[0][b->active[0][0]];
        h->moves[0] = 91; b->party[0][b->active[0][1]].hp = 0;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 0}};
        foes_use(b, 16);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "HERO dug a hole!", 0) == 1 && h->vanish == 2);
        CHECK(count_text(b, "attack missed!", 0) == 2 && hp_lost(b, 0) == 0);
    }
    {   /* Razor Wind (range 4): charges, then hits both foes. */
        effect_row(13, 39, 40); pack.bytes[128 + 13 * 56 + 3] = 4;
        setup(b, 56, sp, 2);
        C3GeneralMon *h = &b->party[0][b->active[0][0]];
        h->moves[0] = 13;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        foes_use(b, 1);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "HERO whipped up a whirlwind!", 0) == 1 && hp_lost(b, 2) == 0 && hp_lost(b, 3) == 0);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(hp_lost(b, 2) > 0 && hp_lost(b, 3) > 0 && !h->charge);
        move_row(13, 0, 0, 1);
    }
    {   /* Skull Bash raises Defense on the charge turn; sleep on the attack turn loses the move. */
        setup(b, 55, sp, 2);
        C3GeneralMon *h = &b->party[0][b->active[0][0]];
        h->moves[0] = 130;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        foes_use(b, 1);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "HERO lowered its head!", 0) == 1 && h->stages[1] == 1 && h->charge == 1);
        h->status = C3_GB_SLEEP; h->status_turns = 3;
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "is fast asleep", 0) == 1 && hp_lost(b, 2) == 0 && !h->charge);
    }
    move_row(16, 0, 0, 1); move_row(19, 0, 0, 1); move_row(76, 0, 0, 1); move_row(91, 0, 0, 1); move_row(130, 0, 0, 1);
}

int main(void)
{
    size_t n; uint8_t *bytes = make_pack(2, 50, &n);
    CHECK(c3_battle_pack_decode(&pack, bytes, n, error));
    move_row(1, 0, 0, 1);    /* TACKLE stand-in: power 1 so nobody faints */
    move_row(2, 0, 0, 1);
    move_row(3, 1, 0, 1);    /* priority +1 */
    move_row(4, 0, 4, 40);   /* both foes, power 40 */
    static C3GeneralBattle b;
    uint8_t o[4];

    {   /* Speed: higher first. */
        const unsigned sp[4] = {10, 20, 30, 40};
        setup(&b, 1, sp, 2); turn_all(&b, 0, 2);
        CHECK(order_of(&b, o) == 4 && o[0] == 3 && o[1] == 2 && o[2] == 1 && o[3] == 0);
    }
    {   /* Paralysis quarters speed: 40 -> 10 falls behind 20 and 30, ahead of 5. */
        const unsigned sp[4] = {5, 20, 30, 40};
        setup(&b, 2, sp, 2); b.party[1][b.active[1][1]].status = C3_GB_PARALYSIS;
        turn_all(&b, 0, 2);
        CHECK(order_of(&b, o) == 4 && o[0] == 2 && o[1] == 1 && o[2] == 3 && o[3] == 0);
    }
    {   /* Move priority beats speed (the slowest uses the +1 move). */
        const unsigned sp[4] = {10, 20, 30, 40};
        setup(&b, 3, sp, 2);
        C3GeneralCommand c[2] = {{0, 2, 2}, {0, 0, 2}};
        for (unsigned i = 0; i < 2; ++i) for (unsigned k = 0; k < 4; ++k) b.party[1][i].pp[k] = k == 0 ? 30 : 0;
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
        CHECK(order_of(&b, o) == 4 && o[0] == 0 && o[1] == 3 && o[2] == 2 && o[3] == 1);
    }
    {   /* Quick Claw: under 20*0xFFFF/100 (13107) on the turn's roll it acts first; not otherwise. */
        const unsigned sp[4] = {10, 20, 30, 40};
        setup(&b, 4, sp, 2); b.party[0][b.active[0][0]].held_item = 183; b.quick_claw_roll = 13106;
        turn_all(&b, 0, 2);
        CHECK(order_of(&b, o) == 4 && o[0] == 0);
        setup(&b, 4, sp, 2); b.party[0][b.active[0][0]].held_item = 183; b.quick_claw_roll = 13107;
        turn_all(&b, 0, 2);
        CHECK(order_of(&b, o) == 4 && o[3] == 0);
    }
    {   /* Macho Brace halves: 41 -> 20 falls behind 21. */
        const unsigned sp[4] = {5, 21, 10, 41};
        setup(&b, 5, sp, 2); b.party[1][b.active[1][1]].held_item = 181;
        turn_all(&b, 0, 2);
        CHECK(order_of(&b, o) == 4 && o[0] == 1 && o[1] == 3 && o[2] == 2 && o[3] == 0);
    }
    {   /* A switch (bracket 3) goes before even a priority move (bracket 4). */
        const unsigned sp[4] = {10, 1, 30, 40};
        setup(&b, 6, sp, 3);
        C3GeneralCommand c[2] = {{0, 2, 2}, {1, 2, 0}};
        for (unsigned i = 0; i < 2; ++i) for (unsigned k = 0; k < 4; ++k) b.party[1][i].pp[k] = k == 0 ? 30 : 0;
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
        CHECK(order_of(&b, o) >= 2 && o[0] == 1 && o[1] == 0);
    }
    {   /* Exact ties: a coin per comparison, deterministic per seed, both ways over seeds. */
        const unsigned sp[4] = {50, 50, 50, 50};
        unsigned first[4] = {0}; static C3GeneralBattle again;
        for (uint32_t seed = 0; seed < 64; ++seed) {
            setup(&b, seed, sp, 2); again = b;
            turn_all(&b, 0, 2); turn_all(&again, 0, 2);
            CHECK(!memcmp(&b, &again, sizeof b));
            CHECK(order_of(&b, o) == 4); ++first[o[0]];
        }
        for (unsigned pos = 0; pos < 4; ++pos) CHECK(first[pos] > 0);
    }
    {   /* Both-foes move: halved while two foes stand, full against one.
         * base = 100*40*22/100/50 = 17; halved 8; +2; STAB x1.5; 85..100%. */
        const unsigned sp[4] = {90, 1, 2, 3};
        unsigned lo = 999, hi = 0;
        for (uint32_t seed = 0; seed < 40; ++seed) {
            setup(&b, seed, sp, 2);
            C3GeneralCommand c[2] = {{0, 3, 2}, {0, 0, 0}}; /* the partner taps its ally */
            for (unsigned i = 0; i < 2; ++i) for (unsigned k = 0; k < 4; ++k) b.party[1][i].pp[k] = k == 0 ? 30 : 0;
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
            for (unsigned pos = 2; pos < 4; ++pos) { unsigned v = hp_lost(&b, pos); if (v < lo) lo = v; if (v > hi) hi = v; }
        }
        CHECK(lo >= 12 && hi <= 15);
        lo = 999; hi = 0;
        for (uint32_t seed = 0; seed < 40; ++seed) {
            setup(&b, seed, sp, 2); b.party[1][b.active[1][1]].hp = 0;
            C3GeneralCommand c[2] = {{0, 3, 2}, {0, 0, 0}};
            for (unsigned i = 0; i < 2; ++i) for (unsigned k = 0; k < 4; ++k) b.party[1][i].pp[k] = k == 0 ? 30 : 0;
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
            unsigned v = hp_lost(&b, 2); if (v < lo) lo = v; if (v > hi) hi = v;
        }
        CHECK(lo >= 23 && hi <= 28);
    }
    {   /* Reflect against a power-40 physical hit: /3*2 with two defenders, /2 with one. */
        move_row(1, 0, 0, 40);
        const unsigned sp[4] = {90, 1, 2, 3};
        unsigned two_hi = 0, two_lo = 999, one_hi = 0, one_lo = 999;
        for (uint32_t seed = 0; seed < 40; ++seed) for (unsigned alone = 0; alone < 2; ++alone) {
            setup(&b, seed, sp, 2); b.screens[1][0] = 5;
            if (alone) b.party[1][b.active[1][1]].hp = 0;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            for (unsigned i = 0; i < 2; ++i) for (unsigned k = 0; k < 4; ++k) b.party[1][i].pp[k] = k == 1 ? 30 : 0;
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
            unsigned v = 0;
            for (uint32_t i = 0; i < b.event_count; ++i)
                if (b.events[i].kind == C3_GB_EVENT_HP && b.events[i].target == 2 && b.events[i].damage) { v = b.events[i].damage; break; }
            if (alone) { if (v < one_lo) one_lo = v; if (v > one_hi) one_hi = v; }
            else { if (v < two_lo) two_lo = v; if (v > two_hi) two_hi = v; }
        }
        /* base 17: two defenders 17/3*2 = 10 (+2, x1.5 = 18: 15..18); one 17/2 = 8 (+2, x1.5 = 15: 12..15). */
        printf("battle-turn-rules: reflect two %u..%u one %u..%u\n", two_lo, two_hi, one_lo, one_hi);
        CHECK(two_lo >= 15 && two_hi <= 18 && one_lo >= 12 && one_hi <= 15 && two_hi > one_hi);
        move_row(1, 0, 0, 1);
    }
    {   /* End of turn: Reflect wears off before poison; poison in speed order;
         * bad poison max/16 x count (999/16 = 62, then 124). */
        const unsigned sp[4] = {10, 20, 30, 40};
        setup(&b, 9, sp, 2);
        b.screens[0][0] = 1;
        b.party[0][b.active[0][0]].status = C3_GB_POISON;
        b.party[1][b.active[1][1]].status = C3_GB_TOXIC;
        turn_all(&b, 0, 2);
        int wore = -1, slow = -1, fast = -1;
        for (uint32_t i = 0; i < b.event_count; ++i) {
            const C3GeneralEvent *e = &b.events[i];
            if (strstr(e->text, "wore off") && wore < 0) wore = (int)i;
            if (strstr(e->text, "hurt by") && e->actor == 0 && slow < 0) slow = (int)i;
            if (strstr(e->text, "hurt by") && e->actor == 3 && fast < 0) fast = (int)i;
        }
        CHECK(wore >= 0 && fast > wore && slow > fast);
        CHECK(b.party[1][b.active[1][1]].hp == 999 - 62);
    }
    check_replacement(&b);
    check_abilities(&b);
    check_two_turn(&b);
    c3_battle_pack_free(&pack); free(bytes);
    puts("battle-turn-rules: order, priority, speed items, ties, targeting, damage, end of turn, replacement, abilities and two-turn moves ok");
    return 0;
}
