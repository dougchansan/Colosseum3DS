#include "colosseum3ds/battle_general.h"
#include "colosseum3ds/battle_general_view.h"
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
/* The hero's four ways to send one out, whatever the foes' HP. */
static int goes(const char *s)
{ return !strncmp(s, "Go! ", 4) || !strncmp(s, "Do it! ", 7) || !strncmp(s, "Go for it, ", 11) || !strncmp(s, "Your foe's weak!\n", 17); }
static int goes_at(const C3GeneralBattle *b)
{ for (uint32_t i = 0; i < b->event_count; ++i) if (goes(b->events[i].text)) return (int)i; return -1; }

static char error[256];
#define C3_FIXTURE_MOVES 357 /* Weather Ball (311), Shadow Rush (356) */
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
/* Every turn of this file: a move whose first consequence is HP lost plays
 * its animation there; one that comes to nothing at once plays none
 * (attackanimation, fn_80226FD4). Explosion's user goes off either way. */
static void check_log(const C3GeneralBattle *b, const C3BattlePack *p)
{
    /* The target's half is one that the move's user has started, but for a
     * Future Sight that lands; the critical line follows the bar. */
    for (uint32_t i = 0; i < b->event_count; ++i) {
        const C3GeneralEvent *e = &b->events[i]; int from = 0;
        if (strstr(e->text, "critical hit")) CHECK(i && e[-1].kind == C3_GB_EVENT_HP);
        /* The strike's own lines are told beside the half, and only they; the
         * count comes after the result (0x8037652D). */
        const int count = !strncmp(e->text, "Hit ", 4);
        CHECK(e->beside == (!strcmp(e->text, "A critical hit!") || count || !strcmp(e->text, "It's super effective!") || !strcmp(e->text, "It's not very effective...") || !strcmp(e->text, "It's a one-hit KO!") || strstr(e->text, " ENDURED the hit!") || strstr(e->text, " hung on by\nusing its ")));
        if (count && i + 1 < b->event_count) CHECK(!strstr(e[1].text, "effective"));
        if (!e->part_by) { CHECK(!e->part_move && !e->part_at); continue; }
        CHECK(e->part_by <= 4 && e->part_at < 4 && e->part_move);
        for (uint32_t k = 0; k <= i; ++k) if (b->events[k].play_by) from = b->events[k].play_by == e->part_by && b->events[k].play_move == e->part_move;
        CHECK(from || strstr(e->text, " took\n"));
    }
    for (uint32_t i = 0; i + 1 < b->event_count; ++i) {
        const C3GeneralEvent *e = &b->events[i], *n = e + 1; int lost = 0;
        if (e->play_by) CHECK(e->play_by <= 4 && e->play_move && e->text[0]);
        if (e->kind != C3_GB_EVENT_MOVE) continue;
        const uint8_t *row = p->bytes + 128 + e->move * 56; if ((row[26] << 8 | row[27]) == 7) continue;
        for (uint32_t k = i + 1; k < b->event_count && b->events[k].kind != C3_GB_EVENT_MOVE; ++k) lost |= b->events[k].damage != 0;
        if (strstr(n->text, "critical") && i + 2 < b->event_count) ++n;
        if (n->kind == C3_GB_EVENT_HP && n->damage && n->actor != e->actor) {
            CHECK(e->play_by == e->actor + 1 && e->play_at == n->actor && e->play_move == e->move);
            CHECK(n->part_by == e->play_by && n->part_at == n->actor && n->part_move == e->move);
        }
        if (!lost && b->active_count < 3 && row[3] != 4 && row[3] != 6 && (strstr(n->text, "missed!") || strstr(n->text, "doesn't affect") || strstr(n->text, "it failed!"))) CHECK(!e->play_by);
    }
}
static int logged_turn(C3GeneralBattle *b, const C3BattlePack *p, const C3GeneralCommand c[2], char *e)
{
    const int ok = c3_general_battle_turn(b, p, c, e);
    if (ok) check_log(b, p);
    return ok;
}
#define c3_general_battle_turn logged_turn
static void setup(C3GeneralBattle *b, uint32_t seed, const unsigned speed[4], unsigned party_count)
{
    make_party(party, 1, 50, party_count, 0);
    CHECK(c3_general_battle_begin(b, &pack, 0, party, seed, error));
    /* The turns draw from the seed on, whatever the start took. */
    c3_battle_rng_init(&b->rng, seed); CHECK(c3_battle_rng_next16(&b->rng, &b->quick_claw_roll));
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
        int begins = e->kind == C3_GB_EVENT_MOVE || strstr(e->text, "can't move") || strstr(e->text, "ome back");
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
        if (e->kind == C3_GB_EVENT_SWITCH && e->actor < 2 && goes(e->text)) { pos[n] = e->actor; mon[n] = e->mon[e->actor]; ++n; }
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
#define IDLE_FOES() for (unsigned i = 0; i < b->party_count[1]; ++i) b->party[1][i].stats[3] = b->party[1][i].stats[1] = 1, b->party[1][i].moves[0] = 150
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
        setup(b, 23, sp, 4); b->choose_replace = 1; doom(b, 0); doom(b, 1); IDLE_FOES();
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
        setup(b, 24, sp, 3); b->choose_replace = 1; doom(b, 0); doom(b, 1); IDLE_FOES();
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
        foe->hp = 1; foe->status = C3_GB_POISON; IDLE_FOES();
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
        CHECK(count_text(b, "HERO's Intimidate cuts Foe FOE's ATTACK!", 3) == 1);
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
        CHECK(count_text(b, "took in sunlight", -1) == 0 && count_text(b, "ome back", -1) == 0);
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
    {   /* Gust reaches the Pokemon in the air for double damage (the
         * script's multiplier, fightWaza 0x2C, after the +2): 100*40*22/100/50
         * = 17, +2 = 19, x2 = 38, STAB x1.5 = 57, 85..100% = 48..57. */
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
                    CHECK(b->events[i].damage >= 48 && b->events[i].damage <= 57); ++hits;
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

/* #102: weather. fn_80232110 (rain / sun on Water and Fire, Solar Beam
 * halved), fn_802128D0 (Solar Beam in sun), fn_80229B70 (Thunder in rain),
 * fightOutPokemonGetNowNimbleness (Swift Swim), fn_802317E4 (the end-of-turn
 * countdown and sandstorm / hail damage), fn_8022E410 (Drizzle),
 * fn_8022DF08 (Rain Dish) and fightFloorGetNowTenkouDataId (Cloud Nine). */
static void typed_row(unsigned id, unsigned effect, unsigned power, unsigned type, unsigned range, unsigned accuracy)
{
    effect_row(id, effect, power);
    uint8_t *m = pack.bytes + 128 + id * 56;
    m[2] = (uint8_t)type; m[3] = (uint8_t)range; m[4] = (uint8_t)accuracy;
}
/* The hero lead hits the lone foe at position 2 with `move`; HP it took. */
static unsigned lone_hit(C3GeneralBattle *b, uint32_t seed, uint16_t move, unsigned weather)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    setup(b, seed, sp, 2);
    b->weather = (uint8_t)weather; b->weather_turns = 5;
    b->party[0][b->active[0][0]].moves[0] = move;
    b->party[1][b->active[1][1]].hp = 0;
    C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
    foes_use(b, 1);
    CHECK(c3_general_battle_turn(b, &pack, c, error));
    return hp_lost(b, 2);
}
/* Solar Beam in rain: it still charges, then hits halved; the hit's HP. */
static unsigned lone_solar(C3GeneralBattle *b, uint32_t seed)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    setup(b, seed, sp, 2);
    b->weather = 2; b->weather_turns = 5;
    b->party[0][b->active[0][0]].moves[0] = 76;
    b->party[1][b->active[1][1]].hp = 0;
    C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
    foes_use(b, 1);
    CHECK(c3_general_battle_turn(b, &pack, c, error));
    CHECK(count_text(b, "HERO took in sunlight!", 0) == 1 && hp_lost(b, 2) == 0);
    CHECK(c3_general_battle_turn(b, &pack, c, error));
    return hp_lost(b, 2);
}
static void check_weather(C3GeneralBattle *b)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    uint8_t *hero_ability = pack.bytes + 128 + MOVES * 56 + 1 * 284 + 0x32;
    typed_row(150, 136, 0, 11, 5, 0);   /* RAIN DANCE (stand-in id) */
    typed_row(151, 115, 0, 5, 5, 0);    /* SANDSTORM (stand-in id) */
    typed_row(5, 0, 40, 11, 0, 100);    /* a Water hit */
    typed_row(6, 0, 40, 10, 0, 100);    /* a Fire hit */
    typed_row(76, 151, 40, 12, 0, 100); /* SOLARBEAM */
    typed_row(87, 152, 40, 13, 0, 1);   /* THUNDER at accuracy 1 */
    typed_row(152, 132, 0, 0, 5, 0);    /* MORNING SUN (stand-in id) */
    {   /* Rain Dance: rain for 5 turns (4 "continues", then it stops); a second one fails. */
        setup(b, 61, sp, 2);
        b->party[0][b->active[0][0]].moves[0] = 150;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        foes_use(b, 1);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "It started to rain!", 0) == 1 && count_text(b, "Rain continues to fall.", -1) == 1);
        CHECK(b->weather == 2 && b->weather_turns == 4 && !b->weather_permanent);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "But it failed!", 0) == 1 && b->weather_turns == 3);
        C3GeneralCommand t[2] = {{0, 1, 2}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, t, error) && b->weather == 2);
        CHECK(c3_general_battle_turn(b, &pack, t, error) && b->weather == 2 && b->weather_turns == 1);
        CHECK(c3_general_battle_turn(b, &pack, t, error));
        CHECK(count_text(b, "The rain stopped.", -1) == 1 && count_text(b, "continues", -1) == 0 && b->weather == 0);
    }
    {   /* Damage: base 100*40*22/100/50 = 17, no STAB. Rain: Water 17*1.5 = 25 +2 = 27
         * (22..27), Fire 8 +2 = 10, x2 (the fixture's Fire vs Normal) 17..20; clear Water 19 (16..19);
         * sun: Water 10 (8..10), Fire 27 x2 = 54 (45..54).
         * Solar Beam (charged) in rain: 8 +2 = 10. */
        unsigned lo[6], hi[6];
        for (unsigned k = 0; k < 6; ++k) { lo[k] = 999; hi[k] = 0; }
        for (uint32_t seed = 62; seed < 82; ++seed) {
            unsigned v[6] = {lone_hit(b, seed, 5, 2), lone_hit(b, seed, 6, 2), lone_hit(b, seed, 5, 0),
                             lone_hit(b, seed, 5, 1), lone_hit(b, seed, 6, 1), lone_solar(b, seed)};
            for (unsigned k = 0; k < 6; ++k) { if (v[k] < lo[k]) lo[k] = v[k]; if (v[k] > hi[k]) hi[k] = v[k]; }
        }
        printf("battle-turn-rules: weather water/rain %u..%u fire/rain %u..%u water %u..%u water/sun %u..%u fire/sun %u..%u solar/rain %u..%u\n",
               lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], lo[3], hi[3], lo[4], hi[4], lo[5], hi[5]);
        CHECK(lo[0] >= 22 && hi[0] <= 27 && lo[1] >= 17 && hi[1] <= 20 && lo[2] >= 16 && hi[2] <= 19);
        CHECK(lo[3] >= 8 && hi[3] <= 10 && lo[4] >= 45 && hi[4] <= 54 && lo[5] >= 8 && hi[5] <= 10);
    }
    {   /* Sun: Solar Beam fires the same turn. */
        CHECK(lone_hit(b, 83, 76, 1) > 0);
        CHECK(count_text(b, "took in sunlight", -1) == 0 && !b->party[0][b->active[0][0]].charge);
    }
    {   /* Cloud Nine on the field: no rain boost (16..19). */
        for (uint32_t seed = 84; seed < 94; ++seed) {
            setup(b, seed, sp, 2);
            b->weather = 2; b->weather_turns = 5;
            b->party[0][b->active[0][0]].moves[0] = 5;
            b->party[0][b->active[0][1]].ability = 0x0D;
            b->party[1][b->active[1][1]].hp = 0;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            foes_use(b, 1);
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            CHECK(hp_lost(b, 2) >= 16 && hp_lost(b, 2) <= 19);
        }
    }
    {   /* Thunder at accuracy 1 never misses in rain, and its paralysis
         * (secondary chance 0 = always) lands. */
        for (uint32_t seed = 95; seed < 105; ++seed) {
            CHECK(lone_hit(b, seed, 87, 2) > 0);
            CHECK(b->party[1][b->active[1][0]].status == C3_GB_PARALYSIS);
        }
        unsigned missed = 0;
        for (uint32_t seed = 95; seed < 105; ++seed) missed += lone_hit(b, seed, 87, 0) == 0;
        CHECK(missed >= 8);
    }
    {   /* Sandstorm: Rock is spared, the others lose 999/16 = 62 after the
         * "rages" line; the move itself starts it for 5 turns. */
        setup(b, 106, sp, 2);
        b->party[0][b->active[0][0]].moves[0] = 151;
        b->party[1][b->active[1][1]].types[0] = b->party[1][b->active[1][1]].types[1] = 5;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        foes_use(b, 1);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "A sandstorm brewed!", 0) == 1 && count_text(b, "The sandstorm rages.", -1) == 1);
        CHECK(count_text(b, "is buffeted by the sandstorm!", -1) == 3 && count_text(b, "buffeted", 3) == 0);
        unsigned buffet = 0;
        for (uint32_t i = 0; i < b->event_count; ++i)
            if (b->events[i].kind == C3_GB_EVENT_HP && b->events[i].damage == 62) ++buffet;
        CHECK(buffet == 3);
    }
    {   /* Hail spares Ice. */
        setup(b, 107, sp, 2);
        b->weather = 4; b->weather_turns = 5;
        b->party[1][b->active[1][0]].types[0] = 15;
        turn_all(b, 1, 2);
        CHECK(count_text(b, "Hail continues to fall.", -1) == 1 && count_text(b, "is stricken by HAIL!", -1) == 3 && count_text(b, "stricken", 2) == 0);
    }
    {   /* Swift Swim doubles Speed in rain: 30 -> 60 passes 40 and 50. */
        const unsigned s2[4] = {30, 1, 40, 50};
        setup(b, 108, s2, 2);
        b->party[0][b->active[0][0]].ability = 0x21;
        turn_all(b, 1, 2);
        uint8_t o[4];
        CHECK(order_of(b, o) == 4 && o[0] == 3);
        setup(b, 108, s2, 2);
        b->party[0][b->active[0][0]].ability = 0x21; b->weather = 2; b->weather_turns = 5;
        turn_all(b, 1, 2);
        CHECK(order_of(b, o) == 4 && o[0] == 0);
    }
    {   /* Drizzle at the start: permanent rain that never stops. */
        *hero_ability = 0x02;
        setup(b, 109, sp, 2);
        *hero_ability = 0;
        /* Both leads have it; the second finds the rain already up and stays quiet. */
        CHECK(b->weather == 2 && b->weather_permanent && count_text(b, "HERO's Drizzle made it rain!", -1) == 1);
        for (unsigned t = 0; t < 7; ++t) { turn_all(b, 1, 2); CHECK(count_text(b, "Rain continues to fall.", -1) == 1); }
        CHECK(b->weather == 2);
    }
    {   /* Rain Dish restores 999/16 = 62 in rain before the turn's poison. */
        setup(b, 110, sp, 2);
        C3GeneralMon *h = &b->party[0][b->active[0][0]];
        h->ability = 0x2C; h->hp = 500; h->status = C3_GB_POISON;
        b->weather = 2; b->weather_turns = 5;
        turn_all(b, 1, 2);
        int dish = -1, poison = -1;
        for (uint32_t i = 0; i < b->event_count; ++i) {
            if (strstr(b->events[i].text, "HERO's Rain Dish restored its HP a little!") && dish < 0) dish = (int)i;
            if (strstr(b->events[i].text, "hurt by its poison") && b->events[i].actor == 0 && poison < 0) poison = (int)i;
        }
        CHECK(dish >= 0 && poison > dish);
        CHECK(h->hp <= 500 + 62 - 124 && h->hp >= 500 + 62 - 124 - 12);
    }
    {   /* Morning Sun: 2/3 in sun (666), a quarter in rain (249). */
        setup(b, 111, sp, 2);
        C3GeneralMon *h = &b->party[0][b->active[0][0]];
        h->moves[0] = 152; h->hp = 1; b->weather = 1; b->weather_turns = 5;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 2}};
        foes_use(b, 1);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(h->hp >= 667 - 12 && h->hp <= 667);
        setup(b, 111, sp, 2);
        h = &b->party[0][b->active[0][0]];
        h->moves[0] = 152; h->hp = 1; b->weather = 2; b->weather_turns = 5;
        foes_use(b, 1);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(h->hp >= 250 - 12 && h->hp <= 250);
    }
    {   /* Weather Ball: Normal 50 in clear weather (22 +2, STAB 36: 30..36), Water at
         * 100 in rain (44 x1.5 = 66 +2 = 68: 57..68), Normal again under Cloud Nine. */
        typed_row(311, 203, 50, 0, 0, 100);
        unsigned lo[3] = {999, 999, 999}, hi[3] = {0, 0, 0};
        for (uint32_t seed = 113; seed < 123; ++seed) for (unsigned k = 0; k < 3; ++k) {
            setup(b, seed, sp, 2);
            b->weather = k ? 2 : 0; b->weather_turns = 5;
            b->party[0][b->active[0][0]].moves[0] = 311;
            if (k == 2) b->party[0][b->active[0][1]].ability = 0x0D;
            b->party[1][b->active[1][1]].hp = 0;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            foes_use(b, 1);
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            unsigned v = hp_lost(b, 2); if (v < lo[k]) lo[k] = v; if (v > hi[k]) hi[k] = v;
        }
        CHECK(lo[0] >= 30 && hi[0] <= 36 && lo[1] >= 57 && hi[1] <= 68 && lo[2] >= 30 && hi[2] <= 36);
        move_row(311, 0, 0, 1);
    }
    {   /* Chlorophyll doubles Speed in sun, not in rain. */
        const unsigned s2[4] = {30, 1, 40, 50};
        uint8_t o[4];
        setup(b, 124, s2, 2);
        b->party[0][b->active[0][0]].ability = 0x22; b->weather = 1; b->weather_turns = 5;
        turn_all(b, 1, 2);
        CHECK(order_of(b, o) == 4 && o[0] == 0);
        setup(b, 124, s2, 2);
        b->party[0][b->active[0][0]].ability = 0x22; b->weather = 2; b->weather_turns = 5;
        turn_all(b, 1, 2);
        CHECK(order_of(b, o) == 4 && o[0] == 3);
    }
    {   /* Sand Veil: a 100-accuracy hit misses some of the time in a sandstorm, never without it. */
        unsigned veiled = 0, plain = 0;
        for (uint32_t seed = 125; seed < 165; ++seed) for (unsigned k = 0; k < 2; ++k) {
            setup(b, seed, sp, 2);
            b->weather = 3; b->weather_turns = 5;
            b->party[0][b->active[0][0]].moves[0] = 5;
            if (k) b->party[1][b->active[1][0]].ability = 0x08;
            b->party[1][b->active[1][1]].hp = 0;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            foes_use(b, 1);
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            unsigned m = count_text(b, "HERO's attack missed!", 2);
            if (k) veiled += m; else plain += m;
        }
        CHECK(plain == 0 && veiled >= 2 && veiled <= 20);
    }
    {   /* Another weather replaces the current one with a fresh 5 turns. */
        setup(b, 166, sp, 2);
        b->weather = 2; b->weather_turns = 2;
        b->party[0][b->active[0][0]].moves[0] = 151;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        foes_use(b, 1);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "A sandstorm brewed!", 0) == 1 && b->weather == 3 && b->weather_turns == 4);
        CHECK(count_text(b, "rain", -1) == 0);
    }
    {   /* The weather is part of the battle's hash. */
        setup(b, 112, sp, 2);
        uint32_t h = c3_general_battle_hash(b);
        b->weather = 2; CHECK(c3_general_battle_hash(b) != h);
        b->weather = 0; CHECK(c3_general_battle_hash(b) == h);
    }
    move_row(5, 0, 0, 1); move_row(6, 0, 0, 1); move_row(76, 0, 0, 1); move_row(87, 0, 0, 1);
    move_row(150, 0, 0, 1); move_row(151, 0, 0, 1); move_row(152, 0, 0, 1);
}

/* #107: the abilities fn_80232110 (damage), WS_CRITICAL_CHECK, the hit
 * check (fn_802284B0) and fn_8022DCB8 (Volt Absorb, Water Absorb, Flash
 * Fire) read. Stand-in moves at power 40 and accuracy 0 (never misses)
 * unless stated; base damage 100*40*22/100/50 = 17, +2 = 19 (16..19). */
typedef void (*Prep)(C3GeneralBattle *);
static C3GeneralMon *lead(C3GeneralBattle *b) { return &b->party[0][b->active[0][0]]; }
static C3GeneralMon *mark(C3GeneralBattle *b) { return &b->party[1][b->active[1][0]]; }
/* The first damage the foe at position 2 took this turn. */
static unsigned first_damage(const C3GeneralBattle *b)
{
    for (uint32_t i = 0; i < b->event_count; ++i)
        if (b->events[i].kind == C3_GB_EVENT_HP && b->events[i].target == 2 && b->events[i].damage) return b->events[i].damage;
    return 0;
}
static unsigned hit_with(C3GeneralBattle *b, uint32_t seed, uint16_t move, Prep prep)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    setup(b, seed, sp, 2);
    lead(b)->moves[0] = move;
    b->party[1][b->active[1][1]].hp = 0;
    if (prep) prep(b);
    C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
    foes_use(b, 1);
    CHECK(c3_general_battle_turn(b, &pack, c, error));
    return first_damage(b);
}
static void range_with(C3GeneralBattle *b, uint16_t move, Prep prep, unsigned *lo, unsigned *hi)
{
    *lo = 999; *hi = 0;
    for (uint32_t seed = 200; seed < 230; ++seed) {
        unsigned v = hit_with(b, seed, move, prep);
        if (v < *lo) *lo = v;
        if (v > *hi) *hi = v;
    }
}
static int in(unsigned lo, unsigned hi, unsigned a, unsigned z) { return lo >= a && hi <= z && lo <= hi; }
static void p_huge(C3GeneralBattle *b) { lead(b)->ability = 0x25; }
static void p_hustle(C3GeneralBattle *b) { lead(b)->ability = 0x37; }
static void p_guts_burn(C3GeneralBattle *b) { lead(b)->ability = 0x3E; lead(b)->status = C3_GB_BURN; }
static void p_burn(C3GeneralBattle *b) { lead(b)->status = C3_GB_BURN; }
static void p_marvel(C3GeneralBattle *b) { mark(b)->ability = 0x3F; mark(b)->status = C3_GB_PARALYSIS; }
static void p_thick(C3GeneralBattle *b) { mark(b)->ability = 0x2F; }
static void p_torrent(C3GeneralBattle *b) { lead(b)->ability = 0x43; lead(b)->hp = 333; }
static void p_torrent_high(C3GeneralBattle *b) { lead(b)->ability = 0x43; lead(b)->hp = 334; }
static void p_plus(C3GeneralBattle *b) { lead(b)->ability = 0x39; b->party[0][b->active[0][1]].ability = 0x3A; }
static void p_plus_alone(C3GeneralBattle *b) { lead(b)->ability = 0x39; }
static void p_plus_foe(C3GeneralBattle *b) { lead(b)->ability = 0x39; mark(b)->ability = 0x3A; }
static void p_boosted(C3GeneralBattle *b) { lead(b)->flash_fire = 1; }
static void p_crit(C3GeneralBattle *b) { b->info.critical = 1; }
/* Every Pokemon out has the armour, so no hit this turn rolls. */
static void armour_all(C3GeneralBattle *b, uint8_t ability)
{
    b->info.critical = 1;
    for (unsigned s = 0; s < 2; ++s) for (unsigned i = 0; i < 2; ++i) b->party[s][b->active[s][i]].ability = ability;
}
static void p_armor(C3GeneralBattle *b) { armour_all(b, 0x04); }
static void p_shell(C3GeneralBattle *b) { armour_all(b, 0x4B); }
static void p_eyes(C3GeneralBattle *b) { lead(b)->ability = 0x0E; }
static void p_volt(C3GeneralBattle *b) { mark(b)->ability = 0x0A; mark(b)->hp = 500; }
static void p_volt_full(C3GeneralBattle *b) { mark(b)->ability = 0x0A; }
static void p_water(C3GeneralBattle *b) { mark(b)->ability = 0x0B; mark(b)->hp = 998; }
static void p_flash(C3GeneralBattle *b) { mark(b)->ability = 0x12; }
static void p_flash_frozen(C3GeneralBattle *b) { mark(b)->ability = 0x12; mark(b)->status = C3_GB_FREEZE; }
static void check_damage_abilities(C3GeneralBattle *b)
{
    unsigned lo, hi;
    typed_row(153, 0, 40, 1, 0, 0);    /* a Fighting hit (physical, neutral, no STAB) */
    typed_row(154, 0, 40, 11, 0, 0);   /* a Water hit (special) */
    typed_row(155, 0, 40, 15, 0, 0);   /* an Ice hit */
    typed_row(156, 0, 40, 10, 0, 0);   /* a Fire hit (x2 on the fixture's Normal) */
    typed_row(157, 0, 40, 13, 0, 0);   /* an Electric hit */
    typed_row(158, 67, 0, 13, 0, 0);   /* THUNDER WAVE stand-in (no power) */
    typed_row(159, 7, 40, 1, 0, 0);    /* EXPLOSION stand-in (effect 7) */
    typed_row(160, 0, 40, 1, 0, 77);   /* a Fighting hit at accuracy 77 */
    typed_row(161, 0, 40, 1, 0, 100);  /* a Fighting hit at accuracy 100 */
    typed_row(162, 0, 40, 11, 0, 100); /* a Water hit at accuracy 100 */
    range_with(b, 153, NULL, &lo, &hi); CHECK(in(lo, hi, 16, 19));
    /* Huge Power: Attack 200 -> 35 +2 = 37 (31..37). */
    range_with(b, 153, p_huge, &lo, &hi); CHECK(in(lo, hi, 31, 37));
    /* Hustle: Attack 150 -> 26 +2 = 28 (23..28); no effect on a special move. */
    range_with(b, 153, p_hustle, &lo, &hi); CHECK(in(lo, hi, 23, 28));
    range_with(b, 154, p_hustle, &lo, &hi); CHECK(in(lo, hi, 16, 19));
    /* Guts with a burn: Attack 150 and no burn halving (23..28); a plain burn halves: 8 +2 = 10 (8..10). */
    range_with(b, 153, p_guts_burn, &lo, &hi); CHECK(in(lo, hi, 23, 28));
    range_with(b, 153, p_burn, &lo, &hi); CHECK(in(lo, hi, 8, 10));
    /* Marvel Scale with a status: Defense 150 -> 11 +2 = 13 (11..13); not on a special move. */
    range_with(b, 153, p_marvel, &lo, &hi); CHECK(in(lo, hi, 11, 13));
    range_with(b, 154, p_marvel, &lo, &hi); CHECK(in(lo, hi, 16, 19));
    /* Thick Fat halves an Ice attacker's Sp. Atk: 8 +2 = 10 (8..10); Water is untouched. */
    range_with(b, 155, p_thick, &lo, &hi); CHECK(in(lo, hi, 8, 10));
    range_with(b, 154, p_thick, &lo, &hi); CHECK(in(lo, hi, 16, 19));
    /* Torrent at max HP/3 (333 of 999): power 60 -> 26 +2 = 28 (23..28); at 334 nothing; not on Fighting. */
    range_with(b, 154, p_torrent, &lo, &hi); CHECK(in(lo, hi, 23, 28));
    range_with(b, 154, p_torrent_high, &lo, &hi); CHECK(in(lo, hi, 16, 19));
    range_with(b, 153, p_torrent, &lo, &hi); CHECK(in(lo, hi, 16, 19));
    /* Plus with a Minus out: Sp. Atk 150 (23..28), the partner's or a foe's
     * (the original counts every Pokemon out); alone nothing. */
    range_with(b, 154, p_plus, &lo, &hi); CHECK(in(lo, hi, 23, 28));
    range_with(b, 154, p_plus_foe, &lo, &hi); CHECK(in(lo, hi, 23, 28));
    range_with(b, 154, p_plus_alone, &lo, &hi); CHECK(in(lo, hi, 16, 19));
    /* Flash Fire's boost: 17 x1.5 = 25 +2 = 27, x2 = 54 (45..54); plain Fire 19 x2 = 38 (32..38). */
    range_with(b, 156, p_boosted, &lo, &hi); CHECK(in(lo, hi, 45, 54));
    range_with(b, 156, NULL, &lo, &hi); CHECK(in(lo, hi, 32, 38));
    /* Explosion halves the Defense: 35 +2 = 37 (31..37). */
    range_with(b, 159, NULL, &lo, &hi); CHECK(in(lo, hi, 31, 37));
    {   /* Battle Armor / Shell Armor: never a critical hit, and the roll is not drawn
         * (the same draws and damage as a battle kind without critical hits). */
        unsigned crits = 0;
        for (uint32_t seed = 200; seed < 260; ++seed) { hit_with(b, seed, 153, p_crit); crits += count_text(b, "A critical hit!", -1); }
        CHECK(crits > 0);
        for (uint32_t seed = 200; seed < 260; ++seed) {
            unsigned plain = hit_with(b, seed, 153, NULL); unsigned long long draws = b->rng.draws;
            CHECK(hit_with(b, seed, 153, p_armor) == plain && b->rng.draws == draws && count_text(b, "critical", -1) == 0);
            CHECK(hit_with(b, seed, 153, p_shell) == plain && b->rng.draws == draws && count_text(b, "critical", -1) == 0);
        }
    }
    {   /* Compound Eyes: accuracy 77 x1.3 = 100, never misses; without it some misses.
         * Hustle: a 100-accuracy physical move misses some of the time (80), a special one never. */
        unsigned plain = 0, eyes = 0, hustle = 0, hustle_special = 0;
        for (uint32_t k = 0; k < 100; ++k) {
            uint32_t seed = k * 2654435761u + 300u; /* spread: neighbouring seeds draw alike */
            plain += hit_with(b, seed, 160, NULL) == 0;
            eyes += hit_with(b, seed, 160, p_eyes) == 0;
            hustle += hit_with(b, seed, 161, p_hustle) == 0;
            hustle_special += hit_with(b, seed, 162, p_hustle) == 0;
        }
        printf("battle-turn-rules: misses acc77 %u compound-eyes %u hustle %u hustle-special %u (of 100)\n", plain, eyes, hustle, hustle_special);
        CHECK(plain >= 8 && plain <= 40 && eyes == 0 && hustle >= 6 && hustle <= 36 && hustle_special == 0);
    }
    {   /* Volt Absorb: an Electric hit restores 999/4 = 249 and does no damage. */
        hit_with(b, 400, 157, p_volt);
        CHECK(mark(b)->hp == 749 && first_damage(b) == 0);
        CHECK(count_text(b, "Foe FOE restored HP using its Volt Absorb!", 2) == 1);
        /* At full HP: only the message. */
        hit_with(b, 401, 157, p_volt_full);
        CHECK(mark(b)->hp == 999 && count_text(b, "Foe FOE's Volt Absorb made ", 2) == 1);
        /* A move with no power is not taken in: Thunder Wave paralyses. */
        hit_with(b, 402, 158, p_volt);
        CHECK(mark(b)->status == C3_GB_PARALYSIS && count_text(b, "Volt Absorb", -1) == 0);
        /* Water Absorb: a Water hit tops it up from 998 to 999. */
        hit_with(b, 403, 154, p_water);
        CHECK(mark(b)->hp == 999 && count_text(b, "Foe FOE restored HP using its Water Absorb!", 2) == 1);
    }
    {   /* Flash Fire: the first Fire move raises its power, the next is ineffective; no damage. */
        hit_with(b, 404, 156, p_flash);
        CHECK(mark(b)->flash_fire && mark(b)->hp == 999 && count_text(b, "Foe FOE's Flash Fire raised its Fire power!", 2) == 1);
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(mark(b)->hp == 999 && count_text(b, "Foe FOE's Flash Fire made ", 2) == 1 && count_text(b, " ineffective!", 2) == 1);
        /* The boost is part of the hash and ends when it is switched out. */
        uint32_t h = c3_general_battle_hash(b);
        mark(b)->flash_fire = 0; CHECK(c3_general_battle_hash(b) != h);
        const unsigned sp[4] = {90, 1, 2, 3};
        setup(b, 405, sp, 3);
        lead(b)->flash_fire = 1;
        C3GeneralCommand s[2] = {{1, 2, 0}, {0, 1, 0}};
        foes_use(b, 1);
        CHECK(c3_general_battle_turn(b, &pack, s, error));
        CHECK(b->active[0][0] == 2 && !b->party[0][0].flash_fire);
        /* A frozen holder takes the hit. */
        CHECK(hit_with(b, 406, 156, p_flash_frozen) > 0 && count_text(b, "Flash Fire", -1) == 0);
    }
    for (unsigned id = 153; id <= 162; ++id) move_row(id, 0, 0, 1);
}

/* #107: the status, stat-drop, contact and end-of-turn abilities
 * (fn_802249B8, fn_8021B910, fn_80224820, fn_8022D6BC, fn_8022D20C /
 * fn_8022D2CC, fn_8022DF08, fn_80214C04) and recoil. guard/other set the
 * foe's and the hero's ability for the next hit_with. */
static uint8_t guard, other;
static void p_pair(C3GeneralBattle *b) { mark(b)->ability = guard; lead(b)->ability = other; }
static uint32_t spread(uint32_t k) { return k * 2654435761u + 300u; }
static void secondary_row(unsigned id, unsigned effect, unsigned chance, int contact)
{
    typed_row(id, effect, 1, 1, 0, 0);
    pack.bytes[128 + id * 56 + 5] = (uint8_t)chance; pack.bytes[128 + id * 56 + 6] = (uint8_t)contact;
}
/* #120: status moves the engine used to answer with "But nothing
 * happened!" (fight_common texts; fn_802249B8 case 32, fn_8021B484,
 * WS_CRITICAL_CHECK, WS_MIYABURU, WS_JIKOANJI, fn_802178F4, fn_8021A764,
 * fn_802317E4, fn_80232D28). */
static void p_reserves(C3GeneralBattle *b)
{
    b->party_count[1] = 4;
    for (unsigned i = 2; i < 4; ++i) { b->party[1][i] = b->party[1][0]; b->party[1][i].hp = 999; b->party[1][i].party_slot = (uint8_t)i; }
}
static void p_suction(C3GeneralBattle *b) { p_reserves(b); mark(b)->ability = 0x15; }
static void p_boosting(C3GeneralBattle *b) { p_reserves(b); for (unsigned i = 2; i < 4; ++i) b->party[1][i].ability = 0x03; }
static void p_low(C3GeneralBattle *b) { p_reserves(b); lead(b)->level = 10; mark(b)->level = 100; }
static void p_held(C3GeneralBattle *b) { p_reserves(b); lead(b)->trapped_by = 3; }
static void p_blind(C3GeneralBattle *b) { lead(b)->stages[5] = -6; }
static void p_focus(C3GeneralBattle *b) { b->info.critical = 1; lead(b)->focus_energy = 1; }
static void p_ghost(C3GeneralBattle *b) { mark(b)->types[0] = mark(b)->types[1] = 7; }
static void p_seen_ghost(C3GeneralBattle *b) { p_ghost(b); mark(b)->identified = 1; }
static void p_dodgy(C3GeneralBattle *b) { mark(b)->stages[6] = 6; }
static void p_seen_dodgy(C3GeneralBattle *b) { p_dodgy(b); mark(b)->identified = 1; }
static void p_staged(C3GeneralBattle *b) { static const int8_t s[7] = {2, -1, 3, 0, -2, 1, 6}; memcpy(mark(b)->stages, s, 7); }
static void p_maxed(C3GeneralBattle *b) { mark(b)->stages[0] = 6; }
static void p_maxed_confused(C3GeneralBattle *b) { mark(b)->stages[0] = 6; mark(b)->confusion = 3; }
static void p_tempo(C3GeneralBattle *b) { mark(b)->ability = 0x14; }
static void p_foe_guard(C3GeneralBattle *b) { b->safeguard[1] = 5; }
static void p_foe_mist(C3GeneralBattle *b) { b->mist[1] = 5; }
static unsigned moves_by(const C3GeneralBattle *b, unsigned pos)
{
    unsigned n = 0;
    for (uint32_t i = 0; i < b->event_count; ++i) n += b->events[i].kind == C3_GB_EVENT_MOVE && b->events[i].actor == pos;
    return n;
}
static int text_index(const C3GeneralBattle *b, const char *s)
{
    for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, s)) return (int)i;
    return -1;
}
static void check_status_moves(C3GeneralBattle *b)
{
    typed_row(200, 106, 0, 0, 0, 100);  /* Mean Look */
    typed_row(201, 28, 0, 0, 0, 100);   /* Roar */
    typed_row(202, 47, 0, 0, 5, 0);     /* Focus Energy */
    typed_row(203, 156, 0, 0, 5, 0);    /* Defense Curl */
    typed_row(204, 108, 0, 0, 5, 0);    /* Minimize */
    typed_row(205, 113, 0, 0, 0, 100);  /* Foresight */
    typed_row(206, 143, 0, 0, 0, 0);    /* Psych Up */
    typed_row(207, 118, 0, 0, 0, 0);    /* Swagger */
    typed_row(208, 166, 0, 0, 0, 0);    /* Flatter */
    typed_row(209, 124, 0, 0, 5, 0);    /* Safeguard */
    typed_row(210, 46, 0, 0, 5, 0);     /* Mist */
    typed_row(211, 0, 40, 0, 0, 0);     /* a Normal hit, never misses */
    typed_row(212, 0, 40, 0, 0, 100);   /* a Normal hit, accuracy 100 */
    typed_row(213, 43, 40, 0, 0, 0);    /* a high-critical hit */
    typed_row(214, 1, 0, 0, 0, 0);      /* sleep */
    secondary_row(215, 6, 100, 0);      /* a certain paralysis side effect */
    typed_row(216, 18, 0, 0, 0, 0);     /* Attack -1 */
    secondary_row(217, 68, 100, 0);     /* a hit's certain Attack drop */
    {   /* Mean Look holds the foe (no accuracy roll: never misses even at -6
         * accuracy), a second one fails, a held Pokemon can't switch, and
         * the hold ends when its user leaves. */
        for (uint32_t k = 0; k < 20; ++k) {
            hit_with(b, spread(k), 200, p_blind);
            CHECK(mark(b)->trapped_by == 1 && count_text(b, "Foe FOE can't escape now!", 2) == 1);
        }
        CHECK(c3_general_battle_trapped(b, 2) && !c3_general_battle_trapped(b, 0));
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "But it failed!", -1) == 1 && mark(b)->trapped_by == 1);
        /* The hero's lead held by the foe at 2: no switch while held. */
        hit_with(b, 600, 211, p_held);
        CHECK(c3_general_battle_trapped(b, 0));
        C3GeneralCommand hero_sw = {1, 2, 0};
        b->party_count[0] = 3; b->party[0][2] = b->party[0][0]; b->party[0][2].trapped_by = 0;
        CHECK(!c3_general_battle_command_valid(b, &pack, 0, hero_sw));
        lead(b)->trapped_by = 0; CHECK(c3_general_battle_command_valid(b, &pack, 0, hero_sw));
        /* The holder is dragged out by Roar: the hold ends. */
        lead(b)->trapped_by = 3; lead(b)->moves[0] = 201;
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "was dragged out!", -1) == 1 && lead(b)->trapped_by == 0 && !c3_general_battle_trapped(b, 0));
        /* A switch by the holder lets the held one go. */
        hit_with(b, 601, 200, NULL);
        CHECK(mark(b)->trapped_by == 1);
        b->party_count[0] = 3; b->party[0][2] = b->party[0][0]; b->party[0][2].trapped_by = 0;
        unsigned old = b->active[0][0];
        b->party[0][old].focus_energy = 1; b->party[0][old].identified = 1;
        C3GeneralCommand go[2] = {{1, 2, 0}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, go, error));
        CHECK(mark(b)->trapped_by == 0 && !b->party[0][old].focus_energy && !b->party[0][old].identified);
    }
    {   /* Roar drags a random reserve in; the newcomer takes no turn of its
         * own; Suction Cups holds; without a reserve it fails; a lower-level
         * user needs the level roll. */
        unsigned seen[4] = {0};
        for (uint32_t k = 0; k < 30; ++k) {
            hit_with(b, spread(k), 201, p_reserves);
            unsigned in = b->active[1][0];
            CHECK(in == 2 || in == 3);
            ++seen[in];
            CHECK(count_text(b, "Foe FOE was dragged out!", -1) == 1 && moves_by(b, 2) == 0);
        }
        CHECK(seen[2] && seen[3]);
        /* Speed Boost passes over a Pokemon dragged in this turn. */
        hit_with(b, 612, 201, p_boosting);
        CHECK(b->active[1][0] >= 2 && mark(b)->stages[4] == 0);
        hit_with(b, 610, 201, p_suction);
        CHECK(b->active[1][0] == 0 && count_text(b, "Foe FOE anchors itself with Suction Cups!", 2) == 1);
        hit_with(b, 611, 201, NULL);
        CHECK(b->active[1][0] == 0 && count_text(b, "But it failed!", 0) == 1);
        unsigned won = 0;
        for (uint32_t k = 0; k < 60; ++k) { hit_with(b, spread(k), 201, p_low); won += b->active[1][0] != 0; }
        CHECK(won > 20 && won < 60);
    }
    {   /* Focus Energy: the message, a second one fails; +2 critical stages
         * (1/16 -> 1/4), and with a high-critical move stage 3 (1/3). */
        hit_with(b, 620, 202, NULL);
        CHECK(lead(b)->focus_energy && count_text(b, "HERO is getting pumped!", -1) == 1);
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "But it failed!", 0) == 1);
        unsigned plain = 0, focus = 0, high = 0;
        for (uint32_t k = 0; k < 240; ++k) {
            hit_with(b, spread(k), 211, p_crit); plain += count_text(b, "A critical hit!", 2);
            hit_with(b, spread(k), 211, p_focus); focus += count_text(b, "A critical hit!", 2);
            hit_with(b, spread(k), 213, p_focus); high += count_text(b, "A critical hit!", 2);
        }
        printf("battle-turn-rules: critical hits plain %u focus %u focus+high %u of 240\n", plain, focus, high);
        CHECK(plain < 35 && focus > 40 && focus < 90 && high > 55 && high < 110);
    }
    {   /* Defense Curl and Minimize: their flags and +1. */
        hit_with(b, 630, 203, NULL); CHECK(lead(b)->curled && lead(b)->stages[1] == 1 && count_text(b, "HERO's DEFENSE rose!", -1) == 1);
        hit_with(b, 631, 204, NULL); CHECK(lead(b)->minimized && lead(b)->stages[6] == 1 && count_text(b, "HERO's evasiveness rose!", -1) == 1);
    }
    {   /* Foresight: the flag and message; a Normal move then hits a Ghost,
         * and the target's evasion is ignored. */
        hit_with(b, 640, 205, NULL);
        CHECK(mark(b)->identified && count_text(b, "HERO identified Foe FOE!", -1) == 1);
        CHECK(hit_with(b, 641, 211, p_ghost) == 0 && hit_with(b, 641, 211, p_seen_ghost) > 0);
        unsigned missed = 0, hit = 0;
        for (uint32_t k = 0; k < 30; ++k) {
            hit_with(b, spread(k), 212, p_dodgy); missed += count_text(b, "attack missed", -1);
            hit_with(b, spread(k), 212, p_seen_dodgy); hit += count_text(b, "attack missed", -1) == 0;
        }
        CHECK(missed > 10 && hit == 30);
    }
    {   /* Psych Up copies all seven stages. */
        hit_with(b, 650, 206, p_staged);
        CHECK(!memcmp(lead(b)->stages, mark(b)->stages, 7) && lead(b)->stages[6] == 6);
        CHECK(count_text(b, "HERO copied Foe FOE's stat changes!", -1) == 1);
    }
    {   /* Swagger / Flatter: the raise, then the confusion; at +6 the raise is
         * silent and the confusion still lands; confused at +6 fails; Own
         * Tempo and Safeguard stop only the confusion. */
        hit_with(b, 660, 207, NULL);
        CHECK(mark(b)->stages[0] == 2 && mark(b)->confusion && count_text(b, "Foe FOE's ATTACK sharply rose!", 2) == 1 &&
              text_index(b, "sharply rose") < text_index(b, "Foe FOE became confused!"));
        hit_with(b, 661, 208, NULL);
        CHECK(mark(b)->stages[2] == 1 && mark(b)->confusion && count_text(b, "Foe FOE's SP. ATK rose!", 2) == 1);
        hit_with(b, 662, 207, p_maxed);
        CHECK(mark(b)->confusion && count_text(b, "won't go", -1) == 0 && count_text(b, "became confused!", 2) == 1);
        hit_with(b, 663, 207, p_maxed_confused);
        CHECK(count_text(b, "But it failed!", 2) == 1 && count_text(b, "rose", -1) == 0);
        hit_with(b, 664, 207, p_tempo);
        CHECK(mark(b)->stages[0] == 2 && !mark(b)->confusion && count_text(b, "Foe FOE's Own Tempo prevents confusion!", 2) == 1);
        hit_with(b, 665, 207, p_foe_guard);
        CHECK(mark(b)->stages[0] == 2 && !mark(b)->confusion && count_text(b, "Foe FOE is protected by SAFEGUARD!", 2) == 1);
    }
    {   /* Safeguard: the veil and a second one failing; it stops a status
         * move with a message and a side effect in silence; it lasts 5
         * turns' ends. Mist likewise for foe-caused drops. */
        hit_with(b, 670, 209, NULL);
        CHECK(b->safeguard[0] == 4 && count_text(b, "Ally covered by a veil!", -1) == 1);
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "But it failed!", 0) == 1);
        hit_with(b, 671, 214, p_foe_guard);
        CHECK(!mark(b)->status && count_text(b, "Foe FOE is protected by SAFEGUARD!", 2) == 1);
        hit_with(b, 672, 215, p_foe_guard);
        CHECK(!mark(b)->status && count_text(b, "SAFEGUARD", -1) == 0);
        hit_with(b, 673, 215, NULL); CHECK(mark(b)->status == C3_GB_PARALYSIS);
        hit_with(b, 674, 210, NULL);
        CHECK(b->mist[0] == 4 && count_text(b, "Ally became shrouded in MIST!", -1) == 1);
        {   C3GeneralCommand again[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, again, error));
            CHECK(b->mist[0] == 3 && count_text(b, "But it failed!", 0) == 1); }
        hit_with(b, 675, 216, p_foe_mist);
        CHECK(!mark(b)->stages[0] && count_text(b, "Foe FOE is protected by MIST!", 2) == 1);
        hit_with(b, 676, 217, p_foe_mist);
        CHECK(!mark(b)->stages[0] && count_text(b, "MIST", -1) == 0);
        hit_with(b, 677, 217, NULL); CHECK(mark(b)->stages[0] == -1);
    }
    {   /* The side counters end in fn_802317E4's order: Reflect, Light Screen, Mist, Safeguard. */
        hit_with(b, 680, 211, NULL);
        b->screens[1][0] = 1; b->screens[0][1] = 1; b->safeguard[1] = 1; b->mist[0] = 1;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        int r = text_index(b, "Foe's REFLECT wore off!"), l = text_index(b, "Ally's LIGHT SCREEN wore off!"),
            m = text_index(b, "Ally's MIST wore off!"), s = text_index(b, "Foe's SAFEGUARD faded!");
        CHECK(r >= 0 && l > r && m > l && s > m);
        CHECK(!b->screens[1][0] && !b->screens[0][1] && !b->mist[0] && !b->safeguard[1]);
    }
    {   /* The state is part of the hash, and the mirror flips the holder. */
        hit_with(b, 690, 200, NULL);
        uint32_t h = c3_general_battle_hash(b);
        static C3GeneralBattle m;
        c3_general_battle_mirror(b, &m);
        CHECK(m.party[0][m.active[0][0]].trapped_by == 3);
        mark(b)->trapped_by = 2; CHECK(c3_general_battle_hash(b) != h);
        mark(b)->trapped_by = 1; b->safeguard[1] = 3; CHECK(c3_general_battle_hash(b) != h);
        b->safeguard[1] = 0; b->mist[0] = 2; CHECK(c3_general_battle_hash(b) != h);
    }
}
/* #120, second batch: Leech Seed, Disable, Encore, Attract, Torment, Taunt,
 * Helping Hand, Yawn (fight_range_8021CA00, _candidate_80219838,
 * _candidate_802192B4, _exact_8021A6CC, _80211A00_exact_80214450, the
 * attack canceller at 80211A00 :18096-18360, the per-Pokemon end of turn
 * at 80211A00 7136-7534, fn_801FFEC8's move checks). The foes use move 1
 * unless a prep says otherwise (preps run after foes_use here). */
static unsigned vol_hit(C3GeneralBattle *b, uint32_t seed, uint16_t move, Prep prep)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    setup(b, seed, sp, 2);
    lead(b)->moves[0] = move;
    b->party[1][b->active[1][1]].hp = 0;
    foes_use(b, 1);
    if (prep) prep(b);
    C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
    CHECK(c3_general_battle_turn(b, &pack, c, error));
    return first_damage(b);
}
static void vol_again(C3GeneralBattle *b, unsigned slot)
{
    C3GeneralCommand c[2] = {{0, (uint8_t)slot, 2}, {0, 1, 0}};
    CHECK(c3_general_battle_turn(b, &pack, c, error));
}
static C3GeneralMon *partner(C3GeneralBattle *b) { return &b->party[0][b->active[0][1]]; }
static unsigned foe_move_used(const C3GeneralBattle *b)
{
    for (uint32_t i = 0; i < b->event_count; ++i)
        if (b->events[i].kind == C3_GB_EVENT_MOVE && b->events[i].actor == 2) return b->events[i].move;
    return 0;
}
static void p_hurt_lead(C3GeneralBattle *b) { lead(b)->hp = 500; }
static void p_grass(C3GeneralBattle *b) { mark(b)->types[1] = 12; }
static void p_seeded(C3GeneralBattle *b) { mark(b)->seeded_by = 1; }
static void p_seeded_gone(C3GeneralBattle *b) { mark(b)->seeded_by = 2; partner(b)->hp = 0; }
static void p_ooze(C3GeneralBattle *b) { mark(b)->seeded_by = 1; mark(b)->ability = 0x40; }
static void p_used1(C3GeneralBattle *b) { mark(b)->last_move = 1; }
static void p_used_none(C3GeneralBattle *b) { mark(b)->last_move = 0; }
static void p_used_dry(C3GeneralBattle *b) { mark(b)->last_move = 2; mark(b)->moves[1] = 2; mark(b)->pp[1] = 0; }
static void p_disabled(C3GeneralBattle *b) { mark(b)->last_move = 1; mark(b)->disabled_move = 1; mark(b)->disable_turns = 4; }
static void p_disable_ends(C3GeneralBattle *b) { mark(b)->disabled_move = 1; mark(b)->disable_turns = 1; }
static void p_disable_gone(C3GeneralBattle *b) { mark(b)->disabled_move = 99; mark(b)->disable_turns = 3; }
static void p_two_moves(C3GeneralBattle *b) { mark(b)->moves[1] = 2; mark(b)->pp[1] = 30; }
static void p_encore_two(C3GeneralBattle *b) { p_two_moves(b); mark(b)->last_move = 2; }
static void p_used_struggle(C3GeneralBattle *b) { mark(b)->last_move = 165; mark(b)->moves[2] = 165; mark(b)->pp[2] = 5; }
static void p_encore_dry(C3GeneralBattle *b) { mark(b)->encore_move = 1; mark(b)->encore_slot = 0; mark(b)->encore_turns = 4; mark(b)->pp[0] = 1; mark(b)->hidden = 0; }
static void p_encored(C3GeneralBattle *b) { mark(b)->last_move = 1; mark(b)->encore_move = 1; mark(b)->encore_turns = 3; }
static void p_encore_ends(C3GeneralBattle *b) { mark(b)->encore_move = 1; mark(b)->encore_slot = 0; mark(b)->encore_turns = 1; }
static void p_encore_partner(C3GeneralBattle *b) { mark(b)->moves[0] = 222; partner(b)->last_move = 1; }
static void p_lovers(C3GeneralBattle *b) { lead(b)->gender = 0; mark(b)->gender = 1; }
static void p_same(C3GeneralBattle *b) { lead(b)->gender = 1; mark(b)->gender = 1; }
static void p_neuter(C3GeneralBattle *b) { lead(b)->gender = 0; mark(b)->gender = 2; }
static void p_oblivious(C3GeneralBattle *b) { p_lovers(b); mark(b)->ability = 0x0C; }
static void p_in_love(C3GeneralBattle *b) { p_lovers(b); mark(b)->love = 1; }
static void p_tormented(C3GeneralBattle *b) { mark(b)->tormented = 1; }
static void p_status_foe(C3GeneralBattle *b) { mark(b)->moves[0] = 202; }
static void p_taunted(C3GeneralBattle *b) { mark(b)->taunt = 2; }
static void p_helper(C3GeneralBattle *b) { partner(b)->moves[1] = 226; }
static void p_alone(C3GeneralBattle *b) { partner(b)->hp = 0; }
static void p_insomnia(C3GeneralBattle *b) { mark(b)->ability = 0x0F; }
static void p_yawn_guard(C3GeneralBattle *b) { b->safeguard[1] = 5; }
static void p_yawn_status(C3GeneralBattle *b) { mark(b)->status = C3_GB_POISON; }
static void p_drowsy(C3GeneralBattle *b) { mark(b)->yawn = 2; }
static void p_yawn_blind(C3GeneralBattle *b) { lead(b)->stages[5] = -6; }
static void p_all_states(C3GeneralBattle *b)
{
    p_reserves(b); p_lovers(b);
    C3GeneralMon *m = mark(b);
    m->seeded_by = 1; m->love = 1; m->tormented = 1; m->taunt = 2; m->yawn = 2; m->last_move = 1;
    m->disabled_move = 2; m->disable_turns = 3; m->encore_move = 1; m->encore_turns = 3;
}
static void check_volatile_moves(C3GeneralBattle *b)
{
    typed_row(202, 47, 0, 0, 5, 0);     /* Focus Energy: a move with no power */
    typed_row(211, 0, 40, 0, 0, 0);     /* a Normal hit, never misses */
    typed_row(220, 84, 0, 12, 0, 90);   /* Leech Seed */
    typed_row(221, 86, 0, 0, 0, 0);     /* Disable */
    typed_row(222, 90, 0, 0, 0, 0);     /* Encore */
    typed_row(223, 120, 0, 0, 0, 0);    /* Attract */
    typed_row(224, 165, 0, 17, 0, 0);   /* Torment */
    typed_row(225, 175, 0, 17, 0, 0);   /* Taunt */
    typed_row(226, 176, 0, 0, 5, 0);    /* Helping Hand, priority +5 */
    pack.bytes[128 + 226 * 56] = 5;
    typed_row(227, 187, 0, 0, 0, 100);  /* Yawn (accuracy 100, never rolled) */
    typed_row(201, 28, 0, 0, 0, 100);   /* Roar */
    {   /* Leech Seed: the foe is seeded and at the end of the turn loses
         * 999/8 = 124 to the hero's lead, which gains it. */
        vol_hit(b, 700, 220, p_hurt_lead);
        CHECK(mark(b)->seeded_by == 1 && count_text(b, "Foe FOE was seeded!", 2) == 1);
        CHECK(count_text(b, "Foe FOE's health is sapped by LEECH SEED!", 0) == 1);
        CHECK(mark(b)->hp == 999 - 124 && lead(b)->hp >= 500 + 124 - 10 && lead(b)->hp <= 500 + 124);
        int sap = text_index(b, "sapped"), hurt = -1;
        for (uint32_t i = (uint32_t)sap; i < b->event_count; ++i) if (b->events[i].kind == C3_GB_EVENT_HP && b->events[i].target == 2) { hurt = (int)i; break; }
        CHECK(hurt > sap && b->events[hurt].damage == 124);
        /* Missed: "evaded"; seeded already: "evaded"; a Grass target is not affected. */
        unsigned evaded = 0, seeded = 0;
        for (uint32_t k = 0; k < 60; ++k) {
            vol_hit(b, spread(k), 220, NULL);
            evaded += count_text(b, "Foe FOE evaded the attack!", 2);
            seeded += mark(b)->seeded_by == 1;
            CHECK(count_text(b, "attack missed", -1) == 0);
        }
        CHECK(evaded + seeded == 60 && evaded > 0 && evaded < 15);
        vol_hit(b, 701, 220, p_seeded);
        CHECK(count_text(b, "Foe FOE evaded the attack!", 2) == 1 && count_text(b, "was seeded", -1) == 0);
        vol_hit(b, 702, 220, p_grass);
        CHECK(!mark(b)->seeded_by && count_text(b, "It doesn't affect Foe FOE...", 2) == 1);
        /* The planter's position empty: no drain, the seed stays. */
        vol_hit(b, 703, 211, p_seeded_gone);
        CHECK(count_text(b, "sapped", -1) == 0 && mark(b)->seeded_by == 2 && mark(b)->hp < 999);
        /* Liquid Ooze: the planter is hurt by what it would have gained. */
        vol_hit(b, 704, 211, p_ooze);
        CHECK(count_text(b, "It sucked up the LIQUID OOZE!", 0) == 1 && lead(b)->hp <= 999 - 124);
    }
    {   /* Disable: the foe's last move (move 1, its only one with PP) for
         * 3..5 turns; the foe, slower, is stopped before its move this turn
         * and spends no PP; it then has only Struggle. */
        unsigned seen[6] = {0};
        for (uint32_t k = 0; k < 40; ++k) {
            vol_hit(b, spread(k) + 7, 221, p_used1);
            CHECK(count_text(b, "was disabled!", 2) == 1 && count_text(b, "is disabled!", 2) == 1 && moves_by(b, 2) == 0);
            CHECK(mark(b)->disabled_move == 1 && mark(b)->disable_turns >= 2 && mark(b)->disable_turns <= 4 && mark(b)->pp[0] == 30);
            ++seen[mark(b)->disable_turns + 1];
        }
        CHECK(seen[3] && seen[4] && seen[5]);
        CHECK(c3_general_battle_legal_moves(b, &pack, 2) == 0);
        CHECK(c3_general_battle_move_refusal(b, &pack, 2, 0, NULL, 0) == 1);
        vol_hit(b, 710, 221, p_used_none); CHECK(count_text(b, "But it failed!", 0) == 1 && !mark(b)->disable_turns);
        vol_hit(b, 711, 221, p_used_dry); CHECK(count_text(b, "But it failed!", 0) == 1 && !mark(b)->disable_turns);
        vol_hit(b, 712, 221, p_disabled); CHECK(count_text(b, "But it failed!", 0) == 1 && mark(b)->disable_turns == 3);
        /* The last turn: still stopped, then 0x75B6; a move gone from its slot ends quietly. */
        vol_hit(b, 713, 211, p_disable_ends);
        CHECK(count_text(b, "Foe FOE is disabled no more!", 2) == 1 && !mark(b)->disable_turns && !mark(b)->disabled_move);
        CHECK(text_index(b, "is disabled!") < text_index(b, "is disabled no more!"));
        vol_hit(b, 714, 211, p_disable_gone);
        CHECK(!mark(b)->disable_turns && count_text(b, "disabled", -1) == 0 && moves_by(b, 2) == 1);
    }
    {   /* Encore: the foe's last move (2, in slot 1) for 3..6 turns; chosen
         * before the Encore, its move this turn becomes move 2 all the same. */
        unsigned seen[7] = {0}, other = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            vol_hit(b, spread(k) + 11, 222, p_encore_two);
            CHECK(count_text(b, "Foe FOE got an ENCORE!", 2) == 1 && foe_move_used(b) == 2);
            CHECK(mark(b)->encore_move == 2 && mark(b)->encore_slot == 1 && mark(b)->encore_turns >= 2 && mark(b)->encore_turns <= 5);
            ++seen[mark(b)->encore_turns + 1];
            CHECK(c3_general_battle_legal_moves(b, &pack, 2) == 2 && c3_general_battle_encore_slot(b, 2) == 2);
            vol_hit(b, spread(k) + 11, 211, p_two_moves);
            other += foe_move_used(b) == 1;
        }
        CHECK(seen[3] && seen[4] && seen[5] && seen[6] && other > 5);
        /* The hero's partner, aimed at its own lead with move 2, is Encored
         * into move 1 by the faster foe first: that goes at a foe instead. */
        unsigned landed = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            vol_hit(b, spread(k) + 23, 211, p_encore_partner);
            if (!partner(b)->encore_turns) continue;
            ++landed;
            for (uint32_t i = 0; i < b->event_count; ++i)
                if (b->events[i].kind == C3_GB_EVENT_MOVE && b->events[i].actor == 1) CHECK(b->events[i].move == 1 && b->events[i].target == 2);
        }
        CHECK(landed > 3);
        vol_hit(b, 720, 222, p_used_none); CHECK(count_text(b, "But it failed!", 0) == 1 && !mark(b)->encore_turns);
        vol_hit(b, 721, 222, p_used_struggle); CHECK(count_text(b, "But it failed!", 0) == 1 && !mark(b)->encore_turns);
        vol_hit(b, 722, 222, p_used_dry); CHECK(count_text(b, "But it failed!", 0) == 1 && !mark(b)->encore_turns);
        vol_hit(b, 723, 222, p_encored); CHECK(count_text(b, "But it failed!", 0) == 1 && mark(b)->encore_turns == 2);
        vol_hit(b, 724, 211, p_encore_ends);
        CHECK(count_text(b, "Foe FOE's ENCORE ended!", 2) == 1 && !mark(b)->encore_turns && !c3_general_battle_encore_slot(b, 2));
        /* Its slot out of PP ends it too; the hero's encored lead is held to that slot. */
        vol_hit(b, 726, 211, p_encore_dry);
        CHECK(mark(b)->pp[0] == 0 && count_text(b, "Foe FOE's ENCORE ended!", 2) == 1 && !mark(b)->encore_turns);
        vol_hit(b, 725, 211, p_encore_ends);
        lead(b)->encore_move = 2; lead(b)->encore_slot = 1; lead(b)->encore_turns = 3; lead(b)->moves[1] = 2;
        CHECK(c3_general_battle_legal_moves(b, &pack, 0) == 2);
        C3GeneralCommand bad = {0, 0, 2}, good = {0, 1, 2};
        CHECK(!c3_general_battle_command_valid(b, &pack, 0, bad) && c3_general_battle_command_valid(b, &pack, 0, good));
        lead(b)->pp[1] = 0;
        CHECK(c3_general_battle_legal_moves(b, &pack, 0) == 0);
    }
    {   /* Attract: the foe falls in love and, every move after, half the
         * time is immobilized (one draw, rand & 1). */
        unsigned stuck = 0;
        for (uint32_t k = 0; k < 60; ++k) {
            vol_hit(b, spread(k) + 13, 223, p_lovers);
            CHECK(mark(b)->love == 1 && count_text(b, "Foe FOE fell in love!", 2) == 1);
            CHECK(count_text(b, "Foe FOE is in love with HERO!", -1) == 1);
            stuck += count_text(b, "Foe FOE is immobilized by love!", -1);
            CHECK(moves_by(b, 2) + count_text(b, "immobilized", -1) == 1);
        }
        CHECK(stuck > 15 && stuck < 45);
        vol_hit(b, 730, 223, p_same); CHECK(count_text(b, "But it failed!", 0) == 1 && !mark(b)->love);
        vol_hit(b, 731, 223, p_neuter); CHECK(count_text(b, "But it failed!", 0) == 1 && !mark(b)->love);
        vol_hit(b, 732, 223, p_in_love); CHECK(count_text(b, "But it failed!", 0) == 1);
        vol_hit(b, 733, 223, p_oblivious);
        CHECK(count_text(b, "Foe FOE's Oblivious prevents romance!", 2) == 1 && !mark(b)->love);
        /* It ends when the one it loves leaves the field. */
        vol_hit(b, 734, 223, p_lovers);
        b->party_count[0] = 3; b->party[0][2] = b->party[0][0]; b->party[0][2].love = 0;
        C3GeneralCommand sw[2] = {{1, 2, 0}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, sw, error));
        CHECK(!mark(b)->love && count_text(b, "in love", -1) == 0);
    }
    {   /* Torment: the last move can't be chosen again (Struggle can). */
        vol_hit(b, 740, 224, p_two_moves);
        CHECK(mark(b)->tormented && count_text(b, "Foe FOE was subjected to TORMENT!", 2) == 1);
        unsigned used = foe_move_used(b);
        CHECK((used == 1 || used == 2) && mark(b)->last_move == used);
        CHECK(c3_general_battle_legal_moves(b, &pack, 2) == (used == 1 ? 2 : 1));
        vol_again(b, 0);
        CHECK(count_text(b, "But it failed!", 0) == 1 && foe_move_used(b) != used);
        vol_hit(b, 741, 224, p_tormented); CHECK(count_text(b, "But it failed!", 0) == 1 && mark(b)->tormented);
        mark(b)->last_move = 165; mark(b)->moves[2] = 165; mark(b)->pp[2] = 5;
        CHECK(c3_general_battle_legal_moves(b, &pack, 2) & 4);
        char text[128];
        lead(b)->tormented = 1; lead(b)->last_move = lead(b)->moves[1];
        CHECK(c3_general_battle_move_refusal(b, &pack, 0, 1, text, sizeof text) == 2);
        CHECK(!strcmp(text, "HERO can't use the same move twice in a row due to the TORMENT!"));
    }
    {   /* Taunt: 2 turns; a move with no power is stopped at its use
         * (the foe chose it before) and can't be chosen. */
        vol_hit(b, 750, 225, p_status_foe);
        CHECK(count_text(b, "Foe FOE fell for the TAUNT!", 2) == 1 && mark(b)->taunt == 1);
        CHECK(count_text(b, "after the TAUNT!", 2) == 1 && count_text(b, "pumped", -1) == 0 && moves_by(b, 2) == 0 && mark(b)->pp[0] == 30);
        CHECK(mark(b)->last_move == 0xFFFFu);   /* stopped before its move: no last move */
        CHECK(c3_general_battle_legal_moves(b, &pack, 2) == 0 && c3_general_battle_move_refusal(b, &pack, 2, 0, NULL, 0) == 3);
        vol_again(b, 0);
        CHECK(mark(b)->taunt == 0 && c3_general_battle_legal_moves(b, &pack, 2) == 1);
        vol_hit(b, 751, 225, p_taunted); CHECK(count_text(b, "But it failed!", 0) == 1);
        /* The menu's lines, and the code order: no PP wins over Taunt. */
        char text[128];
        vol_hit(b, 752, 211, NULL);
        lead(b)->taunt = 1; lead(b)->moves[1] = 202;
        CHECK(c3_general_battle_move_refusal(b, &pack, 0, 1, text, sizeof text) == 3 && strstr(text, "HERO can't use ") && strstr(text, " after the TAUNT!"));
        CHECK(c3_general_battle_move_refusal(b, &pack, 0, 0, text, sizeof text) == 0 && !text[0]);
        lead(b)->pp[1] = 0; CHECK(c3_general_battle_move_refusal(b, &pack, 0, 1, text, sizeof text) == 6 && !strcmp(text, "There's no PP left for this move!"));
        lead(b)->pp[1] = 5; lead(b)->disabled_move = 202; lead(b)->disable_turns = 2;
        CHECK(c3_general_battle_move_refusal(b, &pack, 0, 1, text, sizeof text) == 3);
        lead(b)->taunt = 0; CHECK(c3_general_battle_move_refusal(b, &pack, 0, 1, text, sizeof text) == 1 && strstr(text, " is disabled!"));
    }
    {   /* Helping Hand: the partner (priority +5) goes first; the lead's
         * hit has x1.5 power (40 -> 60). Alone, it fails; it lasts the turn. */
        unsigned lo = 999, hi = 0, hlo = 999, hhi = 0;
        for (uint32_t k = 0; k < 30; ++k) {
            unsigned v = vol_hit(b, spread(k) + 17, 211, NULL);
            if (v < lo) lo = v;
            if (v > hi) hi = v;
            v = vol_hit(b, spread(k) + 17, 211, p_helper);
            CHECK(count_text(b, "HERO is ready to help HERO!", 0) == 1);
            CHECK(partner(b)->helping == 0 && b->events[0].actor == 1);
            if (v < hlo) hlo = v;
            if (v > hhi) hhi = v;
            for (unsigned i = 0; i < 2; ++i) CHECK(!b->party[0][i].helping);
        }
        /* 23..28 with STAB; power 60: 35..42. */
        CHECK(lo >= 23 && hi <= 28 && hlo >= 35 && hhi <= 42);
        vol_hit(b, 760, 226, p_alone);
        CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "ready to help", -1) == 0);
    }
    {   /* Yawn: no accuracy roll; at the second end of turn the foe falls
         * asleep for 2..5 turns. */
        for (uint32_t k = 0; k < 20; ++k) {
            vol_hit(b, spread(k) + 19, 227, p_yawn_blind);
            CHECK(count_text(b, "HERO made Foe FOE drowsy!", 2) == 1 && mark(b)->yawn == 1 && !mark(b)->status);
        }
        vol_again(b, 1);
        CHECK(mark(b)->status == C3_GB_SLEEP && !mark(b)->yawn && count_text(b, "Foe FOE fell asleep!", 2) == 1);
        CHECK(mark(b)->status_turns >= 2 && mark(b)->status_turns <= 5);
        vol_hit(b, 770, 227, p_insomnia);
        CHECK(count_text(b, "Foe FOE's Insomnia made it ineffective!", 2) == 1 && !mark(b)->yawn);
        vol_hit(b, 771, 227, p_yawn_guard);
        CHECK(count_text(b, "Foe FOE is protected by SAFEGUARD!", 2) == 1 && !mark(b)->yawn);
        vol_hit(b, 772, 227, p_yawn_status); CHECK(count_text(b, "But it failed!", 2) == 1 && !mark(b)->yawn);
        vol_hit(b, 773, 227, p_drowsy); CHECK(count_text(b, "But it failed!", 2) == 1 && mark(b)->yawn == 1 && !mark(b)->status);
        /* Statused before it comes due: no sleep. */
        vol_hit(b, 774, 211, p_drowsy);
        mark(b)->status = C3_GB_POISON; vol_again(b, 1);
        CHECK(mark(b)->status == C3_GB_POISON && !mark(b)->yawn && count_text(b, "fell asleep", -1) == 0);
    }
    {   /* Leaving the field (Roar) clears them all; the newcomer has none. */
        vol_hit(b, 780, 201, p_all_states);
        CHECK(count_text(b, "was dragged out!", -1) == 1);
        const C3GeneralMon *old = &b->party[1][0];
        CHECK(!old->seeded_by && !old->love && !old->tormented && !old->taunt && !old->yawn && !old->last_move &&
              !old->disable_turns && !old->disabled_move && !old->encore_turns && !old->encore_move);
        CHECK(!mark(b)->seeded_by && !mark(b)->love && count_text(b, "sapped", -1) == 0);
    }
    {   /* Hash and mirror. */
        vol_hit(b, 790, 211, p_lovers);
        mark(b)->love = 1; mark(b)->seeded_by = 1;
        uint32_t h = c3_general_battle_hash(b);
        static C3GeneralBattle m;
        c3_general_battle_mirror(b, &m);
        CHECK(m.party[0][m.active[0][0]].seeded_by == 3 && m.party[0][m.active[0][0]].love == 3);
        C3GeneralMon *y = mark(b);
        y->love = 2; CHECK(c3_general_battle_hash(b) != h); y->love = 1;
        y->taunt = 1; CHECK(c3_general_battle_hash(b) != h); y->taunt = 0;
        y->encore_move = 9; CHECK(c3_general_battle_hash(b) != h); y->encore_move = 0;
        y->last_move ^= 1; CHECK(c3_general_battle_hash(b) != h); y->last_move ^= 1;
        y->gender ^= 1; CHECK(c3_general_battle_hash(b) != h); y->gender ^= 1;
        CHECK(c3_general_battle_hash(b) == h);
    }
}
/* #120, third batch: moves with their own damage rule. Counter / Mirror
 * Coat (fightSeqAimStoredTarget, datahpupdate), Flail / Reversal
 * (fn_80218A6C), Low Kick (fn_802151C0), Magnitude (fn_802177E4), Psywave
 * (fn_80219CF4), Present (fn_8021799C), Endeavor (fn_80215808), Eruption /
 * Water Spout (fn_80215720). The hero's lead (speed 90) uses `move` at the
 * foe at 2 (alone on its side); the partner gives `second`. */
static void own_turn(C3GeneralBattle *b, uint32_t seed, uint16_t move, uint16_t foe_move, Prep prep, C3GeneralCommand second)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    setup(b, seed, sp, 2);
    lead(b)->moves[0] = move;
    b->party[1][b->active[1][1]].hp = 0;
    foes_use(b, foe_move);
    if (prep) prep(b);
    C3GeneralCommand c[2] = {{0, 0, 2}, second};
    CHECK(c3_general_battle_turn(b, &pack, c, error));
}
static const C3GeneralCommand idle = {0, 1, 0};   /* the partner's move 2 */
static unsigned in_range(unsigned v, unsigned lo, unsigned hi) { return v >= lo && v <= hi; }
static unsigned lost_by(const C3GeneralBattle *b, unsigned pos, unsigned from)
{
    /* HP the Pokemon at pos lost to moves by the one at from. */
    unsigned total = 0, actor = 255;
    for (uint32_t i = 0; i < b->event_count; ++i) {
        if (b->events[i].kind == C3_GB_EVENT_MOVE) actor = b->events[i].actor;
        if (b->events[i].kind == C3_GB_EVENT_HP && b->events[i].target == pos && actor == from) total += b->events[i].damage;
    }
    return total;
}
static int first_hp_index(const C3GeneralBattle *b, unsigned pos)
{
    for (uint32_t i = 0; i < b->event_count; ++i) if (b->events[i].kind == C3_GB_EVENT_HP && b->events[i].target == pos) return (int)i;
    return 1 << 30;
}
static void p_low_foe(C3GeneralBattle *b) { mark(b)->hp = 1; }
static void p_ghost_foe(C3GeneralBattle *b) { mark(b)->types[0] = mark(b)->types[1] = 7; }
static void p_dark_foe(C3GeneralBattle *b) { mark(b)->types[0] = mark(b)->types[1] = 17; }
static void p_ghost_alone(C3GeneralBattle *b) { p_ghost_foe(b); p_alone(b); }
static void p_dark_alone(C3GeneralBattle *b) { p_dark_foe(b); p_alone(b); }
static void p_doomed_foe(C3GeneralBattle *b) { p_alone(b); p_reserves(b); foes_use(b, 165); mark(b)->hp = 1; }
static void p_roaring_partner(C3GeneralBattle *b) { p_reserves(b); partner(b)->moves[0] = 201; }
static void p_strong(C3GeneralBattle *b) { lead(b)->stats[1] = 200; }
static void p_hurt_foe(C3GeneralBattle *b) { mark(b)->hp = 500; }
static void p_ghost_hurt(C3GeneralBattle *b) { p_ghost_foe(b); mark(b)->hp = 500; }
static void p_dug(C3GeneralBattle *b) { mark(b)->vanish = 2; }
static void p_lead100(C3GeneralBattle *b) { lead(b)->hp = 100; }
static void p_lead999(C3GeneralBattle *b) { lead(b)->hp = 999; mark(b)->hp = 999; }
static void p_ghost100(C3GeneralBattle *b) { lead(b)->hp = 100; p_ghost_foe(b); }
static unsigned lead_hp_set;
static void p_lead_hp(C3GeneralBattle *b) { lead(b)->hp = (uint16_t)lead_hp_set; }
static void check_damage_rules(C3GeneralBattle *b)
{
    uint8_t *types = pack.bytes + 128 + MOVES * 56 + SPECIES * 284;
    uint8_t *weight = pack.bytes + 128 + MOVES * 56 + 2 * 284 + 0x0C;
    p16(types + 1 * 44 + 8 + 7 * 2, 0x43);    /* Fighting vs Ghost: immune */
    p16(types + 14 * 44 + 8 + 17 * 2, 0x43);  /* Psychic vs Dark: immune */
    typed_row(230, 89, 1, 1, 1, 100);   /* Counter, priority -5 */
    pack.bytes[128 + 230 * 56] = (uint8_t)-5;
    typed_row(231, 144, 1, 14, 1, 100); /* Mirror Coat, priority -5 */
    pack.bytes[128 + 231 * 56] = (uint8_t)-5;
    typed_row(232, 99, 1, 0, 0, 0);     /* Flail (Normal stand-in) */
    typed_row(233, 196, 1, 0, 0, 0);    /* Low Kick (Normal stand-in) */
    typed_row(234, 126, 1, 0, 6, 0);    /* Magnitude (Normal stand-in), all others */
    typed_row(235, 88, 1, 14, 0, 0);    /* Psywave */
    typed_row(236, 122, 1, 0, 0, 0);    /* Present */
    typed_row(237, 189, 1, 0, 0, 0);    /* Endeavor */
    typed_row(238, 190, 150, 0, 4, 0);  /* Eruption (Normal stand-in), both foes */
    typed_row(239, 0, 40, 10, 0, 0);    /* a Fire (special) hit */
    typed_row(202, 47, 0, 0, 5, 0);     /* Focus Energy: no hit */
    typed_row(240, 0, 40, 9, 0, 0);     /* a "???" hit: neither physical nor special */
    {   /* Counter: the foe's Tackle comes first (priority -5) and is paid
         * back twice, with no scaling or "super effective" (Fighting on
         * Normal is neutral here anyway; the amount is exact). */
        own_turn(b, 801, 230, 1, p_alone, idle);
        unsigned took = lost_by(b, 0, 2);
        CHECK(took > 0 && lost_by(b, 2, 0) == 2 * took);
        CHECK(lead(b)->hit_physical == took && lead(b)->hit_physical_by == 3 && !lead(b)->hit_special);
        CHECK(mark(b)->hit_physical == 2 * took && mark(b)->hit_physical_by == 1);
        CHECK(count_text(b, "super effective", -1) == 0 && count_text(b, "critical", -1) == 0);
        CHECK(text_index(b, "Foe FOE used TACKLE!") < text_index(b, "HERO used"));
        /* Next turn the record is gone: the foe only pumps up, Counter fails. */
        mark(b)->moves[0] = 202;
        vol_again(b, 0);
        CHECK(count_text(b, "But it failed!", 0) == 1 && lost_by(b, 2, 0) == 0);
        /* Not hit at all; hit by a special move: Counter fails. */
        own_turn(b, 802, 230, 202, p_alone, idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && mark(b)->hp == 999);
        own_turn(b, 803, 230, 239, p_alone, idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && lead(b)->hit_special && lead(b)->hit_special_by == 3 && mark(b)->hp == 999);
        /* Mirror Coat pays the special hit back twice, and fails on a physical one. */
        own_turn(b, 804, 231, 239, p_alone, idle);
        took = lost_by(b, 0, 2);
        CHECK(took > 0 && lost_by(b, 2, 0) == 2 * took && count_text(b, "But it failed!", -1) == 0);
        own_turn(b, 805, 231, 1, p_alone, idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && mark(b)->hp == 999);
        /* Ghost against Counter, Dark against Mirror Coat: no effect. */
        own_turn(b, 806, 230, 1, p_ghost_alone, idle);
        CHECK(count_text(b, "It doesn't affect Foe FOE...", -1) == 1 && mark(b)->hp == 999);
        own_turn(b, 807, 231, 239, p_dark_alone, idle);
        CHECK(count_text(b, "It doesn't affect Foe FOE...", -1) == 1 && mark(b)->hp == 999);
        /* A "???" hit is not recorded. */
        own_turn(b, 811, 230, 240, p_alone, idle);
        CHECK(lost_by(b, 0, 2) > 0 && !lead(b)->hit_physical_by && !lead(b)->hit_special_by && count_text(b, "But it failed!", 0) == 1);
        /* The hitter fainted (Struggle's recoil) before the Counter: whoever
         * came in for it, already there, takes it. */
        own_turn(b, 812, 230, 165, p_doomed_foe, idle);
        CHECK(lost_by(b, 0, 2) > 0 && !b->party[1][0].hp && b->active[1][0] == 2 && 999u - mark(b)->hp == 2 * lost_by(b, 0, 2) && count_text(b, "But it failed!", 0) == 0);
        /* The ally hit last: fails though nothing else did. */
        C3GeneralCommand ally = {0, 0, 0};
        own_turn(b, 808, 230, 202, NULL, ally);
        CHECK(lead(b)->hit_physical_by == 2 && count_text(b, "But it failed!", 0) == 1 && mark(b)->hp == 999);
        /* The one that hit is gone (fainted by the partner first): fails. */
        C3GeneralCommand finish = {0, 0, 2};
        own_turn(b, 809, 230, 1, p_low_foe, finish);
        if (lost_by(b, 0, 2)) CHECK(!mark(b)->hp && count_text(b, "But it failed!", 0) == 1);
        /* The record is part of the hash; the mirror flips the hitter. */
        own_turn(b, 801, 230, 1, p_alone, idle);
        uint32_t h = c3_general_battle_hash(b);
        static C3GeneralBattle m;
        c3_general_battle_mirror(b, &m);
        /* The hero's lead (hit from 2) is now on side 1, hit from 0; the foe (hit from 0) the reverse. */
        CHECK(m.party[1][m.active[1][0]].hit_physical_by == 1 && m.party[0][m.active[0][0]].hit_physical_by == 3);
        lead(b)->hit_physical_by = 4; CHECK(c3_general_battle_hash(b) != h);
        lead(b)->hit_physical_by = 3; lead(b)->hit_special = 7; CHECK(c3_general_battle_hash(b) != h);
        lead(b)->hit_special = 0; CHECK(c3_general_battle_hash(b) == h);
        /* Leaving the field clears it: the foe the lead hits is roared out
         * by the partner the same turn, and keeps no record. */
        {   C3GeneralCommand roar = {0, 0, 2};
            own_turn(b, 810, 1, 202, p_roaring_partner, roar);
            unsigned gone = 0;
            for (unsigned i = 0; i < b->party_count[1]; ++i) if (b->party[1][i].hp < 999 && b->party[1][i].hp) gone = i + 1;
            CHECK(gone && b->active[1][0] != gone - 1 && lost_by(b, 2, 0) > 0);
            const C3GeneralMon *o = &b->party[1][gone - 1];
            CHECK(!o->hit_physical && !o->hit_physical_by);
        }
    }
    {   /* Flail: HP*48/max HP against 1/4/9/16/32/48 gives 200/150/100/80/40/20,
         * then the normal hit (here 22*power/50+2, x1.5 STAB, x0.85-1). */
        static const unsigned row[][3] = {{1, 114, 135}, {41, 114, 135}, {42, 86, 102}, {104, 86, 102}, {105, 58, 69},
            {208, 58, 69}, {209, 46, 55}, {353, 46, 55}, {354, 23, 28}, {686, 23, 28}, {687, 12, 15}, {999, 12, 15}};
        for (unsigned i = 0; i < sizeof row / sizeof *row; ++i) {
            lead_hp_set = row[i][0];
            own_turn(b, 820 + i, 232, 202, p_lead_hp, idle);
            CHECK(in_range(first_damage(b), row[i][1], row[i][2]));
        }
    }
    {   /* Low Kick: the foe species' weight (0.1 kg) under 100/250/500/1000/2000
         * gives 20/40/60/80/100, else 120 (Attack 200 here). */
        static const unsigned row[][3] = {{0, 23, 28}, {99, 23, 28}, {100, 46, 55}, {249, 46, 55}, {250, 68, 81},
            {499, 68, 81}, {500, 91, 108}, {999, 91, 108}, {1000, 114, 135}, {1999, 114, 135}, {2000, 136, 160}, {9999, 136, 160}};
        for (unsigned i = 0; i < sizeof row / sizeof *row; ++i) {
            p16(weight, row[i][0]);
            own_turn(b, 840 + i, 233, 202, p_strong, idle);
            CHECK(in_range(first_damage(b), row[i][1], row[i][2]));
        }
        p16(weight, 0);
    }
    {   /* Magnitude: one draw % 100 for the use, "MAGNITUDE N!" once before
         * the hits, powers 10..110 and 150; it also hits the partner. */
        static const unsigned lo[11] = {0, 0, 0, 0, 7, 18, 30, 40, 51, 63, 86}, hi[11] = {0, 0, 0, 0, 9, 22, 36, 48, 61, 75, 102};
        unsigned seen[11] = {0};
        for (uint32_t k = 0; k < 2000; ++k) {
            own_turn(b, spread(k) + 7, 234, 202, NULL, idle);
            unsigned n = 0, said = 0;
            for (unsigned g = 4; g <= 10; ++g) {
                char t[24]; snprintf(t, sizeof t, "MAGNITUDE %u!", g);
                if (count_text(b, t, -1)) { n = g; ++said; CHECK(count_text(b, t, -1) == 1); }
            }
            CHECK(said == 1);
            if (n) { ++seen[n]; CHECK(in_range(first_damage(b), lo[n], hi[n]) && lost_by(b, 1, 0) > 0);
                     CHECK(text_index(b, "MAGNITUDE") < first_hp_index(b, 2)); }
        }
        /* 5, 10, 20, 30, 20, 10, 5 % of 2000, within about 3.5 standard deviations. */
        static const unsigned want[11] = {0, 0, 0, 0, 100, 200, 400, 600, 400, 200, 100}, tol[11] = {0, 0, 0, 0, 35, 48, 63, 72, 63, 48, 35};
        for (unsigned g = 4; g <= 10; ++g) CHECK(seen[g] + tol[g] >= want[g] && seen[g] <= want[g] + tol[g]);
        for (unsigned g = 4; g <= 10; ++g) CHECK(seen[g] > 0);
        /* Dug in: it reaches the foe for double damage (x2 after the +2,
         * before STAB): power 10 gives 4 + 2 = 6, x2 = 12, x1.5 = 18, 15..18. */
        static const unsigned dlo[11] = {0, 0, 0, 0, 15, 38, 61, 81, 104, 127, 173}, dhi[11] = {0, 0, 0, 0, 18, 45, 72, 96, 123, 150, 204};
        for (uint32_t k = 0; k < 30; ++k) {
            own_turn(b, spread(k) + 9, 234, 202, p_dug, idle);
            CHECK(count_text(b, "attack missed", -1) == 0);
            for (unsigned g = 4; g <= 10; ++g) {
                char t[24]; snprintf(t, sizeof t, "MAGNITUDE %u!", g);
                if (count_text(b, t, -1)) CHECK(in_range(first_damage(b), dlo[g], dhi[g]));
            }
        }
    }
    {   /* Psywave: level 50 x (draw % 11 x 10 + 50) / 100 = 25, 30 .. 75; no
         * effectiveness line; a Dark foe is not affected. */
        unsigned seen = 0;
        for (uint32_t k = 0; k < 200; ++k) {
            own_turn(b, spread(k) + 11, 235, 202, NULL, idle);
            unsigned v = first_damage(b);
            CHECK(v >= 25 && v <= 75 && v % 5 == 0);
            seen |= 1u << ((v - 25) / 5);
            CHECK(count_text(b, "effective", -1) == 0 && count_text(b, "critical", -1) == 0);
        }
        CHECK(seen == 0x7FFu);
        own_turn(b, 860, 235, 202, p_dark_foe, idle);
        CHECK(count_text(b, "It doesn't affect Foe FOE...", -1) == 1 && mark(b)->hp == 999);
    }
    {   /* Present: a draw & 255 under 102 / 178 / 204 is power 40 / 80 / 120,
         * else the foe heals max HP/4 (249), or at full HP is told so. */
        unsigned heals = 0, p40 = 0, p80 = 0, p120 = 0;
        for (uint32_t k = 0; k < 300; ++k) {
            own_turn(b, spread(k) + 13, 236, 202, p_hurt_foe, idle);
            if (count_text(b, "Foe FOE regained health!", 2)) { ++heals; CHECK(mark(b)->hp == 500 + 249 && !first_damage(b)); continue; }
            unsigned v = first_damage(b);
            p40 += in_range(v, 23, 28); p80 += in_range(v, 46, 55); p120 += in_range(v, 68, 81);
            CHECK(in_range(v, 23, 28) || in_range(v, 46, 55) || in_range(v, 68, 81));
        }
        CHECK(heals > 35 && heals < 90 && p40 > 90 && p40 < 155 && p80 > 60 && p80 < 120 && p120 > 15 && p120 < 50);
        unsigned full = 0, ghost_heal = 0, ghost_none = 0;
        for (uint32_t k = 0; k < 120; ++k) {
            own_turn(b, spread(k) + 15, 236, 202, NULL, idle);
            full += count_text(b, "Foe FOE's HP is full!", 2);
            CHECK(count_text(b, "regained health", -1) == 0);
            own_turn(b, spread(k) + 15, 236, 202, p_ghost_hurt, idle);
            ghost_heal += mark(b)->hp == 749;
            ghost_none += count_text(b, "It doesn't affect Foe FOE...", -1);
            CHECK(mark(b)->hp == 749 || mark(b)->hp == 500);
        }
        CHECK(full > 10 && ghost_heal == full && ghost_none == 120 - full);
    }
    {   /* Endeavor: the foe drops to the user's HP; not when it has no more
         * (fails before the accuracy roll); a Ghost is not affected. */
        own_turn(b, 870, 237, 202, p_lead100, idle);
        CHECK(mark(b)->hp == 100 && count_text(b, "effective", -1) == 0);
        own_turn(b, 871, 237, 202, p_lead999, idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && mark(b)->hp == 999);
        own_turn(b, 872, 237, 202, p_ghost100, idle);
        CHECK(count_text(b, "It doesn't affect Foe FOE...", -1) == 1 && mark(b)->hp == 999);
    }
    {   /* Eruption: 150 x HP / max HP, at least 1. */
        static const unsigned row[][3] = {{999, 86, 102}, {500, 44, 52}, {1, 2, 3}};
        for (unsigned i = 0; i < 3; ++i) {
            lead_hp_set = row[i][0];
            own_turn(b, 880 + i, 238, 202, p_lead_hp, idle);
            CHECK(in_range(first_damage(b), row[i][1], row[i][2]));
        }
    }
    p16(types + 1 * 44 + 8 + 7 * 2, 0x3f);
    p16(types + 14 * 44 + 8 + 17 * 2, 0x3f);
}/* #120, fourth batch: damaging moves' side effects. Stomp, Astonish, Needle
 * Arm, Extrasensory (effect 150), Twister (146), Tri Attack (36), Brick Break
 * (186, fn_80214450), Fake Out (158, WS_NEKODAMASHI), the binding moves (42,
 * fn_802249B8 case 13, fn_80230568) and Rapid Spin (129, fn_80217220). */
static void p_minimized(C3GeneralBattle *b) { mark(b)->minimized = 1; }
static void p_shield_dust(C3GeneralBattle *b) { mark(b)->ability = 0x13; }
static void p_inner_focus(C3GeneralBattle *b) { mark(b)->ability = 0x27; }
static void p_foe_fire(C3GeneralBattle *b) { mark(b)->types[0] = mark(b)->types[1] = 10; }
static void p_foe_guarded(C3GeneralBattle *b) { b->safeguard[1] = 5; }
static void p_foe_burnt(C3GeneralBattle *b) { mark(b)->status = C3_GB_BURN; }
static void p_walls(C3GeneralBattle *b) { b->screens[1][0] = b->screens[1][1] = 5; }
static void p_walls_ghost(C3GeneralBattle *b) { p_walls(b); p_ghost_foe(b); }
static void p_walls_blind(C3GeneralBattle *b) { p_walls(b); lead(b)->stages[5] = -6; }
static void p_bound_lead(C3GeneralBattle *b)
{
    lead(b)->bound_by = 3; lead(b)->bound_move = 20; lead(b)->bound_turns = 5; lead(b)->seeded_by = 3;
}
static void p_bound_lead_ghost(C3GeneralBattle *b) { p_bound_lead(b); p_ghost_foe(b); }
static void p_foe_low(C3GeneralBattle *b) { mark(b)->hp = 30; }
static void p_burnt_focus(C3GeneralBattle *b) { mark(b)->status = C3_GB_BURN; mark(b)->ability = 0x27; }
static void p_foe_one(C3GeneralBattle *b) { p_reserves(b); mark(b)->hp = 1; }
static unsigned flinches(const C3GeneralBattle *b) { return count_text(b, "Foe FOE flinched!", -1); }
static void check_side_effects(C3GeneralBattle *b)
{
    typed_row(241, 150, 40, 0, 0, 0);   pack.bytes[128 + 241 * 56 + 5] = 30;   /* Stomp (Normal 40 stand-in) */
    typed_row(242, 146, 40, 16, 0, 0);  pack.bytes[128 + 242 * 56 + 5] = 20;   /* Twister */
    typed_row(243, 36, 40, 0, 0, 0);    pack.bytes[128 + 243 * 56 + 5] = 20;   /* Tri Attack */
    typed_row(244, 186, 40, 0, 0, 100); /* Brick Break (Normal stand-in) */
    typed_row(245, 158, 40, 0, 0, 0);   pack.bytes[128 + 245 * 56] = 1;        /* Fake Out, priority +1 */
    typed_row(246, 42, 15, 0, 0, 0);    pack.bytes[128 + 246 * 56 + 5] = 100;  /* a binding move: Sand Tomb's text */
    typed_row(20, 42, 15, 0, 0, 0);     pack.bytes[128 + 20 * 56 + 5] = 100;   /* Bind */
    typed_row(35, 42, 15, 0, 0, 0);     pack.bytes[128 + 35 * 56 + 5] = 100;   /* Wrap */
    typed_row(83, 42, 15, 0, 0, 0);     pack.bytes[128 + 83 * 56 + 5] = 100;   /* Fire Spin (Normal stand-in) */
    typed_row(128, 42, 15, 0, 0, 0);    pack.bytes[128 + 128 * 56 + 5] = 100;  /* Clamp */
    typed_row(247, 129, 20, 0, 0, 0);   /* Rapid Spin */
    typed_row(202, 47, 0, 0, 5, 0);     /* Focus Energy: no hit */
    {   /* Stomp: a 30% flinch (draw % 100 <= 30) on a foe yet to act;
         * Shield Dust and Inner Focus stop it silently; x2 on a minimized foe. */
        unsigned n = 0;
        for (uint32_t k = 0; k < 200; ++k) { own_turn(b, spread(k) + 21, 241, 1, p_alone, idle); n += flinches(b); }
        CHECK(n > 40 && n < 85);
        for (uint32_t k = 0; k < 40; ++k) {
            own_turn(b, spread(k) + 23, 241, 1, p_shield_dust, idle); CHECK(!flinches(b));
            own_turn(b, spread(k) + 23, 241, 1, p_inner_focus, idle); CHECK(!flinches(b) && count_text(b, "Inner Focus", -1) == 0);
        }
        own_turn(b, 901, 241, 202, NULL, idle); CHECK(in_range(first_damage(b), 23, 28));
        for (uint32_t k = 0; k < 20; ++k) { own_turn(b, spread(k) + 902, 241, 202, p_minimized, idle); CHECK(in_range(first_damage(b), 48, 57)); }
        /* The foe acted first (Stomp at priority -1 here): no flinch to carry over. */
        pack.bytes[128 + 241 * 56] = (uint8_t)-1;
        for (uint32_t k = 0; k < 40; ++k) { own_turn(b, spread(k) + 25, 241, 1, p_alone, idle); CHECK(!mark(b)->flinch && !flinches(b)); }
        pack.bytes[128 + 241 * 56] = 0;
    }
    {   /* Twister: a 20% flinch. */
        unsigned n = 0;
        for (uint32_t k = 0; k < 200; ++k) { own_turn(b, spread(k) + 27, 242, 1, p_alone, idle); n += flinches(b); }
        CHECK(n > 22 && n < 65);
    }
    {   /* Tri Attack: 20%, then a draw % 3 for burn, freeze or paralysis;
         * nothing on a statused foe; Safeguard and a Fire type stop it in silence. */
        unsigned burn = 0, freeze = 0, para = 0;
        for (uint32_t k = 0; k < 400; ++k) {
            own_turn(b, spread(k) + 29, 243, 202, NULL, idle);
            burn += mark(b)->status == C3_GB_BURN; freeze += mark(b)->status == C3_GB_FREEZE; para += mark(b)->status == C3_GB_PARALYSIS;
            CHECK(mark(b)->status != C3_GB_BURN || count_text(b, "Foe FOE was burned!", -1) == 1);
            CHECK(mark(b)->status != C3_GB_FREEZE || count_text(b, "Foe FOE was frozen solid!", -1) == 1);
        }
        CHECK(burn + freeze + para > 55 && burn + freeze + para < 115 && burn > 10 && freeze > 10 && para > 10);
        unsigned fire = 0;
        for (uint32_t k = 0; k < 200; ++k) {
            own_turn(b, spread(k) + 29, 243, 202, p_foe_guarded, idle);
            CHECK(!mark(b)->status && count_text(b, "SAFEGUARD", -1) == 0);
            own_turn(b, spread(k) + 29, 243, 202, p_foe_burnt, idle);
            CHECK(mark(b)->status == C3_GB_BURN);
            own_turn(b, spread(k) + 29, 243, 202, p_foe_fire, idle);
            CHECK(mark(b)->status != C3_GB_BURN && count_text(b, "burn", -1) == 0);
            fire += mark(b)->status != 0;
        }
        CHECK(fire > 10);
        /* A statused foe: no % 3 draw (the same draws as a flinch hit that Inner Focus stops). */
        typed_row(248, 31, 40, 0, 0, 0); pack.bytes[128 + 248 * 56 + 5] = 100;
        pack.bytes[128 + 243 * 56 + 5] = 100;
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 30, 243, 202, p_burnt_focus, idle); uint64_t tri = b->rng.draws;
            own_turn(b, spread(k) + 30, 248, 202, p_burnt_focus, idle); CHECK(b->rng.draws == tri);
        }
        pack.bytes[128 + 243 * 56 + 5] = 20;
    }
    {   /* Brick Break: the foes' Reflect and Light Screen go before the damage
         * (not halved), against a Ghost too; a miss leaves them. */
        own_turn(b, 911, 244, 202, p_walls, idle);
        CHECK(count_text(b, "The wall shattered!", -1) == 1 && !b->screens[1][0] && !b->screens[1][1]);
        CHECK(text_index(b, "The wall shattered!") < first_hp_index(b, 2) && in_range(first_damage(b), 23, 28));
        own_turn(b, 912, 244, 202, NULL, idle);
        CHECK(count_text(b, "shattered", -1) == 0);
        own_turn(b, 913, 244, 202, p_walls_ghost, idle);
        CHECK(count_text(b, "The wall shattered!", -1) == 1 && !b->screens[1][0] && count_text(b, "It doesn't affect Foe FOE...", -1) == 1);
        unsigned missed = 0;
        for (uint32_t k = 0; k < 30; ++k) {
            own_turn(b, spread(k) + 31, 244, 202, p_walls_blind, idle);
            if (count_text(b, "attack missed", -1)) { ++missed; CHECK(b->screens[1][0] == 4 && b->screens[1][1] == 4 && !count_text(b, "shattered", -1)); }
        }
        CHECK(missed > 5);
    }
    {   /* Fake Out: on the user's first turn out, a certain flinch (no draw);
         * after it "But it failed!" with no accuracy roll; Inner Focus says so. */
        for (uint32_t k = 0; k < 20; ++k) { own_turn(b, spread(k) + 920, 245, 1, p_alone, idle); CHECK(flinches(b) == 1); }
        own_turn(b, 921, 245, 1, p_alone, idle);
        CHECK(flinches(b) == 1 && lost_by(b, 0, 2) == 0 && !lead(b)->fresh);
        /* A foe that already acted (Fake Out at priority -1 here) is not left flinching. */
        pack.bytes[128 + 245 * 56] = (uint8_t)-1;
        for (uint32_t k = 0; k < 10; ++k) { own_turn(b, spread(k) + 925, 245, 1, p_alone, idle); CHECK(!mark(b)->flinch && !flinches(b)); }
        pack.bytes[128 + 245 * 56] = 1;
        lead(b)->stages[5] = -6;   /* no accuracy roll: never a miss, always the failure */
        vol_again(b, 0);
        CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "missed", -1) == 0 && lost_by(b, 2, 0) == 0 && !flinches(b));
        CHECK(text_index(b, "HERO used") < text_index(b, "But it failed!"));
        own_turn(b, 922, 245, 1, p_inner_focus, idle);
        CHECK(count_text(b, "Foe FOE's Inner Focus prevents flinching!", 2) == 1 && !flinches(b));
        /* The certain flinch takes no draw: the same draws as a plain hit (Inner Focus keeps the foe moving). */
        typed_row(249, 0, 40, 0, 0, 0);
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 928, 245, 1, p_inner_focus, idle); uint64_t fo = b->rng.draws;
            own_turn(b, spread(k) + 928, 249, 1, p_inner_focus, idle); CHECK(b->rng.draws == fo);
        }
        own_turn(b, 923, 245, 1, p_shield_dust, idle);
        CHECK(!flinches(b) && count_text(b, "Shield Dust", -1) == 0);
        /* Sent in during turn 1, the partner may Fake Out in turn 2 only. */
        const unsigned sp[4] = {90, 1, 2, 3};
        setup(b, 924, sp, 3);
        lead(b)->moves[0] = 202; b->party[1][b->active[1][1]].hp = 0; foes_use(b, 1);
        CHECK(lead(b)->fresh == 1 && b->party[0][2].fresh == 0);
        C3GeneralCommand c1[2] = {{0, 0, 2}, {1, 2, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c1, error));
        CHECK(b->active[0][1] == 2 && b->party[0][2].fresh == 1 && lead(b)->fresh == 0);
        b->party[0][2].moves[0] = 245;
        C3GeneralCommand c2[2] = {{0, 0, 2}, {0, 0, 2}};
        CHECK(c3_general_battle_turn(b, &pack, c2, error));
        CHECK(lost_by(b, 2, 1) > 0 && flinches(b) == 1 && b->party[0][2].fresh == 0);
        CHECK(c3_general_battle_turn(b, &pack, c2, error));
        CHECK(count_text(b, "But it failed!", 1) == 1 && lost_by(b, 2, 1) == 0);
        /* A foe sent in after a faint may Fake Out in the next turn only. */
        own_turn(b, 926, 1, 1, p_foe_one, idle);
        CHECK(mark(b)->hp == 999 && mark(b)->fresh == 1);
        for (unsigned i = 0; i < b->party_count[1]; ++i) b->party[1][i].moves[0] = 245;
        vol_again(b, 1);
        CHECK(count_text(b, "But it failed!", -1) == 0 && count_text(b, "Foe FOE used", -1) >= 1);   /* both foe positions refilled */
        vol_again(b, 1);
        CHECK(count_text(b, "But it failed!", 2) == 1);
        /* So may one dragged in by Roar. */
        {   C3GeneralCommand roar = {0, 0, 2};
            own_turn(b, 927, 202, 202, p_roaring_partner, roar);
            CHECK(count_text(b, "dragged out", -1) == 1 && mark(b)->fresh == 1);
            for (unsigned i = 0; i < b->party_count[1]; ++i) b->party[1][i].moves[0] = 245;
            vol_again(b, 1);
            CHECK(count_text(b, "But it failed!", 2) == 0); }
    }
    {   /* Binding: 2..5 turns from one draw % 4, the move's own line, max HP/16
         * each end of turn for those turns, then freed the turn after; the
         * bound Pokemon can't switch; a second bind does nothing. */
        unsigned seen = 0;
        for (uint32_t k = 0; k < 60; ++k) {
            own_turn(b, spread(k) + 33, 246, 202, NULL, idle);
            CHECK(mark(b)->bound_by == 1 && mark(b)->bound_move == 246 && in_range(mark(b)->bound_turns, 2, 5));
            seen |= 1u << mark(b)->bound_turns;
        }
        CHECK(seen == 0x3Cu);
        /* Shield Dust does not stop a bind (0x0D is not below 0x0A). */
        own_turn(b, 930, 246, 202, p_shield_dust, idle);
        CHECK(mark(b)->bound_by == 1 && count_text(b, "trapped by SAND TOMB!", -1) == 1);
        own_turn(b, 931, 246, 202, p_reserves, idle);
        CHECK(count_text(b, "Foe FOE was trapped by SAND TOMB!", 2) == 1 && count_text(b, "Foe FOE is hurt by", 2) == 1);
        CHECK(mark(b)->hp == 999 - lost_by(b, 2, 0) - 62 && mark(b)->bound_count == 1);
        CHECK(c3_general_battle_trapped(b, 2));
        {   C3GeneralCommand sw = {1, 3, 0}; CHECK(b->party[1][3].hp && !c3_general_battle_command_valid(b, &pack, 2, sw));
            mark(b)->bound_by = 0; CHECK(c3_general_battle_command_valid(b, &pack, 2, sw)); mark(b)->bound_by = 1; }
        unsigned turns = mark(b)->bound_turns, hurt = 1, freed = 0, lim = 0;
        lead(b)->moves[1] = 246;
        while (!freed && ++lim < 10) {
            uint8_t before = mark(b)->bound_turns;
            vol_again(b, 1);   /* binding again does nothing */
            CHECK(mark(b)->bound_turns == before || !mark(b)->bound_by);
            CHECK(count_text(b, "trapped by", -1) == 0);
            hurt += count_text(b, "is hurt by", 2); freed += count_text(b, "Foe FOE was freed from", 2);
        }
        CHECK(freed == 1 && hurt == turns && !mark(b)->bound_by && !c3_general_battle_trapped(b, 2));
        /* Each move's line. */
        own_turn(b, 932, 20, 202, NULL, idle); CHECK(count_text(b, "Foe FOE was squeezed by HERO's BIND!", -1) == 1);
        own_turn(b, 933, 35, 202, NULL, idle); CHECK(count_text(b, "Foe FOE was WRAPPED by HERO!", -1) == 1);
        own_turn(b, 934, 83, 202, NULL, idle); CHECK(count_text(b, "Foe FOE was trapped in the vortex!", -1) == 1);
        own_turn(b, 935, 128, 202, NULL, idle); CHECK(count_text(b, "HERO CLAMPED Foe FOE!", -1) == 1);
        /* A bind that faints the foe at the end of the turn. */
        own_turn(b, 936, 246, 202, p_foe_low, idle);
        CHECK(mark(b)->hp == 0 && text_index(b, "Foe FOE is hurt by") >= 0 && text_index(b, "Foe FOE is hurt by") < text_index(b, "Foe FOE fainted!"));
        /* The binder leaving frees the foe in silence; so does the foe leaving. */
        { const unsigned sp_bind[4] = {90, 1, 2, 3}; setup(b, 937, sp_bind, 3); }
        lead(b)->moves[0] = 246; b->party[1][b->active[1][1]].hp = 0; foes_use(b, 202);
        {   C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error)); }
        CHECK(mark(b)->bound_by == 1);
        {   C3GeneralCommand c[2] = {{1, 2, 0}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error)); }
        CHECK(!mark(b)->bound_by && count_text(b, "freed", -1) == 0 && count_text(b, "is hurt by", -1) == 0);
        {   C3GeneralCommand roar = {0, 0, 2};
            own_turn(b, 938, 246, 202, p_roaring_partner, roar);
            for (unsigned i = 0; i < b->party_count[1]; ++i) CHECK(!b->party[1][i].bound_by);
            CHECK(count_text(b, "trapped by SAND TOMB", -1) == 1 && count_text(b, "dragged out", -1) == 1); }
    }
    {   /* Rapid Spin on a hit frees its user: the bind (0x75CD), then Leech
         * Seed (0x75CE); not against a Ghost. */
        own_turn(b, 941, 247, 202, p_bound_lead, idle);
        int got = text_index(b, "HERO got free of Foe FOE's "), shed = text_index(b, "HERO shed LEECH SEED!");
        CHECK(got >= 0 && shed > got && !lead(b)->bound_by && !lead(b)->seeded_by && count_text(b, "is hurt by", -1) == 0);
        own_turn(b, 942, 247, 202, p_bound_lead_ghost, idle);
        CHECK(lead(b)->bound_by == 3 && lead(b)->seeded_by == 3 && count_text(b, "got free", -1) == 0);
    }
    {   /* The new state is in the hash; the mirror flips the binder. */
        own_turn(b, 951, 246, 202, NULL, idle);
        uint32_t h = c3_general_battle_hash(b);
        static C3GeneralBattle m;
        c3_general_battle_mirror(b, &m);
        CHECK(m.party[0][m.active[0][0]].bound_by == 3);
        mark(b)->bound_count ^= 1; CHECK(c3_general_battle_hash(b) != h); mark(b)->bound_count ^= 1;
        lead(b)->fresh = 1; CHECK(c3_general_battle_hash(b) != h); lead(b)->fresh = 0;
        CHECK(c3_general_battle_hash(b) == h);
    }
}/* #120, fifth batch: Thrash / Petal Dance / Outrage (effect 27, WS_ABARERU,
 * SetMoveEffect case 53, the turn end at fight_range 80211A00 :7343). */
static unsigned uses_of(const C3GeneralBattle *b, unsigned pos, uint16_t id)
{
    unsigned n = 0;
    for (uint32_t i = 0; i < b->event_count; ++i)
        if (b->events[i].kind == C3_GB_EVENT_MOVE && b->events[i].actor == pos && b->events[i].move == id) ++n;
    return n;
}
static void p_own_tempo(C3GeneralBattle *b) { p_alone(b); lead(b)->ability = 0x14; }
static void p_foe_ghost_alone(C3GeneralBattle *b) { p_alone(b); p_ghost_foe(b); }
static void p_alone_focus(C3GeneralBattle *b) { p_alone(b); mark(b)->ability = 0x27; }
static void check_rampage(C3GeneralBattle *b)
{
    typed_row(250, 27, 40, 0, 3, 100); pack.bytes[128 + 250 * 56 + 5] = 100; pack.bytes[128 + 250 * 56 + 7] = 1;   /* Thrash (Normal 40 stand-in) */
    typed_row(251, 111, 0, 0, 7, 0);   pack.bytes[128 + 251 * 56] = 3;                                               /* Protect */
    typed_row(252, 1, 0, 0, 0, 100);   /* a sleep move */
    {   /* The first hit locks the user for 2 or 3 uses (one draw % 2), PP once. */
        unsigned seen = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            own_turn(b, spread(k) + 51, 250, 202, p_alone, idle);
            uint8_t pp = lead(b)->pp[0];
            CHECK(lead(b)->rampage == 1 && in_range(lead(b)->rampage_turns, 2, 3) && lead(b)->rampage_count == 1);
            seen |= 1u << lead(b)->rampage_turns;
            /* The locked turns: the same move whatever the command, no PP; then
             * confusion out of fatigue (2..5 turns). */
            unsigned turns = lead(b)->rampage_turns, used = 1, tired = 0, lim = 0;
            while (lead(b)->rampage && ++lim < 6) {
                vol_again(b, 1);
                used += uses_of(b, 0, 250); tired += count_text(b, "HERO became confused out of fatigue!", 0);
                CHECK(lead(b)->pp[0] == pp);
            }
            CHECK(used == turns && tired == 1 && in_range(lead(b)->confusion, 2, 5) && !lead(b)->rampage_turns);
        }
        CHECK(seen == 0xCu);
    }
    {   /* First turn's draws: the secondary draw, the length draw and one more
         * draw % 100 (the script reruns seteffectwithchance): two more than a
         * one-draw side effect (a Stomp that Inner Focus ignores; both with
         * an accuracy roll). */
        pack.bytes[128 + 241 * 56 + 4] = 100;
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 53, 241, 202, p_alone_focus, idle); uint64_t stomp = b->rng.draws;
            own_turn(b, spread(k) + 53, 250, 202, p_alone_focus, idle);
            CHECK(b->rng.draws == stomp + 2);
        }
        pack.bytes[128 + 241 * 56 + 4] = 0;
    }
    {   /* Own Tempo: the lock ends with no confusion and no line. */
        own_turn(b, 961, 250, 202, p_own_tempo, idle);
        for (unsigned i = 0; i < 4 && lead(b)->rampage; ++i) vol_again(b, 1);
        CHECK(!lead(b)->rampage && !lead(b)->confusion && count_text(b, "fatigue", -1) == 0);
    }
    {   /* No lock on a Ghost (no hit); a Ghost met on a locked turn ends it, no confusion. */
        own_turn(b, 962, 250, 202, p_foe_ghost_alone, idle);
        CHECK(!lead(b)->rampage && !lead(b)->rampage_turns);
        own_turn(b, 963, 250, 202, p_alone, idle);
        CHECK(lead(b)->rampage);
        p_ghost_foe(b); vol_again(b, 1);
        CHECK(!lead(b)->rampage && !lead(b)->rampage_turns && !lead(b)->confusion && count_text(b, "fatigue", -1) == 0);
    }
    {   /* Protect on a locked turn ends it, no confusion. */
        own_turn(b, 964, 250, 202, p_alone, idle);
        CHECK(lead(b)->rampage);
        foes_use(b, 251); vol_again(b, 1);
        CHECK(count_text(b, "Foe FOE protected itself!", 2) == 2 && uses_of(b, 0, 250) == 1 && !lead(b)->rampage && !lead(b)->confusion && count_text(b, "fatigue", -1) == 0);
    }
    {   /* Put to sleep on a locked turn: it ends. */
        own_turn(b, 965, 250, 202, p_alone, idle);
        CHECK(lead(b)->rampage);
        foes_use(b, 252); vol_again(b, 1);
        CHECK(lead(b)->status == C3_GB_SLEEP && !lead(b)->rampage && !lead(b)->rampage_turns && count_text(b, "fatigue", -1) == 0);
    }
    {   /* Fully paralyzed on a locked turn: it ends; a miss does not end it. */
        unsigned stopped = 0, missed = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            own_turn(b, spread(k) + 55, 250, 202, p_alone, idle);
            if (lead(b)->rampage_turns < 3) continue;
            lead(b)->status = C3_GB_PARALYSIS; lead(b)->stages[5] = -6;
            vol_again(b, 1);
            if (count_text(b, "It can't move!", 0)) { ++stopped; CHECK(!lead(b)->rampage && !lead(b)->confusion); }
            else if (count_text(b, "missed", -1)) { ++missed; CHECK(lead(b)->rampage == 1 && lead(b)->rampage_count == 2); }
        }
        CHECK(stopped > 0 && missed > 0);
    }
    {   /* A knocked-out target still locks the user (the effect is the user's). */
        own_turn(b, 966, 250, 202, p_foe_one, idle);
        CHECK(count_text(b, "Foe FOE fainted!", -1) >= 1 && lead(b)->rampage == 1);
    }
    {   /* Shield Dust on the target does not stop the lock (it is the user's). */
        own_turn(b, 969, 250, 202, p_shield_dust, idle);
        CHECK(lead(b)->rampage == 1);
        /* A switch command on a locked turn: it still thrashes. */
        C3GeneralCommand c[2] = {{1, 1, 0}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(uses_of(b, 0, 250) == 1 && count_text(b, "ome back", -1) == 0);
    }
    {   /* Dragged out by Roar: the lock ends with the Pokemon's time out. */
        const unsigned sp[4] = {90, 1, 2, 3};
        unsigned dragged = 0;
        for (uint32_t k = 0; k < 12; ++k) {
            setup(b, spread(k) + 968, sp, 3);
            lead(b)->moves[0] = 250; partner(b)->moves[0] = 202; b->party[1][b->active[1][1]].hp = 0; foes_use(b, 202);
            C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            if (b->party[0][0].rampage_turns < 3) continue;
            foes_use(b, 201);
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            if (b->active[0][0] == 0) continue;   /* Roar took the partner */
            ++dragged;
            CHECK(count_text(b, "dragged out", -1) == 1 && !b->party[0][0].rampage && !b->party[0][0].rampage_turns && !lead(b)->rampage);
        }
        CHECK(dragged > 0);
    }
    {   /* No command is needed while it is locked; the new state is in the hash. */
        own_turn(b, 967, 250, 202, p_alone, idle);
        C3GeneralCommand sw = {1, 5, 0};
        CHECK(c3_general_battle_command_valid(b, &pack, 0, sw));
        uint32_t h = c3_general_battle_hash(b);
        lead(b)->rampage_count ^= 1; CHECK(c3_general_battle_hash(b) != h); lead(b)->rampage_count ^= 1;
        CHECK(c3_general_battle_hash(b) == h);
    }
}/* #120, fifth batch: Rollout / Ice Ball (effect 117, fn_80217E20) and Fury
 * Cutter (119, fn_80217C04); a locked Thrash's miss spends PP. */
static void p_curled(C3GeneralBattle *b) { p_alone(b); lead(b)->curled = 1; }
static void check_lock_moves(C3GeneralBattle *b)
{
    typed_row(253, 117, 30, 0, 0, 0);   /* Rollout (Normal stand-in, never misses) */
    typed_row(254, 119, 10, 0, 0, 0);   /* Fury Cutter (Normal stand-in, never misses) */
    pack.bytes[128 + 253 * 56 + 7] = pack.bytes[128 + 254 * 56 + 7] = 1;   /* Protect stops them */
    /* Power 30 << (hits - 1): 30, 60, 120, 240, 480, then the lock ends. */
    static const unsigned rlo[5] = {18, 35, 68, 136, 271}, rhi[5] = {22, 42, 81, 160, 319};
    {   own_turn(b, 971, 253, 202, p_alone, idle);
        uint8_t pp = lead(b)->pp[0];
        CHECK(in_range(lost_by(b, 2, 0), rlo[0], rhi[0]) && lead(b)->rampage == 1 && lead(b)->rollout == 1 && lead(b)->lock_target == 2);
        for (unsigned k = 1; k < 5; ++k) {
            vol_again(b, 1);
            CHECK(uses_of(b, 0, 253) == 1 && in_range(lost_by(b, 2, 0), rlo[k], rhi[k]) && lead(b)->pp[0] == pp);
        }
        CHECK(!lead(b)->rampage && !lead(b)->rollout);
        vol_again(b, 0);   /* a new run: 30 again, PP again */
        CHECK(in_range(lost_by(b, 2, 0), rlo[0], rhi[0]) && lead(b)->pp[0] == pp - 1 && lead(b)->rollout == 1);
    }
    {   /* Defense Curl doubles it. */
        own_turn(b, 972, 253, 202, p_curled, idle);
        CHECK(in_range(lost_by(b, 2, 0), 35, 42));
    }
    {   /* A miss ends the run, with no PP on a locked turn; Protect ends it
         * and the blocked locked turn spends PP; a confusion self-hit keeps it. */
        pack.bytes[128 + 253 * 56 + 4] = 100;
        unsigned missed = 0, hurt = 0;
        for (uint32_t k = 0; k < 30; ++k) {
            own_turn(b, spread(k) + 973, 253, 202, p_alone, idle);
            if (!lead(b)->rampage) continue;
            uint8_t pp = lead(b)->pp[0];
            lead(b)->stages[5] = -6; vol_again(b, 1);
            if (count_text(b, "missed", -1)) { ++missed; CHECK(!lead(b)->rampage && !lead(b)->rollout && lead(b)->pp[0] == pp); }
        }
        for (uint32_t k = 0; k < 30; ++k) {
            own_turn(b, spread(k) + 974, 253, 202, p_alone, idle);
            if (!lead(b)->rampage) continue;
            lead(b)->confusion = 5; vol_again(b, 1);
            if (count_text(b, "hurt itself", -1)) { ++hurt; CHECK(lead(b)->rampage == 1 && lead(b)->rollout == 1); }
        }
        CHECK(missed > 0 && hurt > 0);
        pack.bytes[128 + 253 * 56 + 4] = 0;
        own_turn(b, 975, 253, 202, p_alone, idle);
        uint8_t pp = lead(b)->pp[0];
        foes_use(b, 251); vol_again(b, 1);
        CHECK(!lead(b)->rampage && !lead(b)->rollout && lead(b)->pp[0] == pp - 1);
        /* Immune: the run ends. */
        own_turn(b, 976, 253, 202, p_alone, idle);
        p_ghost_foe(b); vol_again(b, 1);
        CHECK(!lead(b)->rampage && !lead(b)->rollout);
    }
    {   /* Fury Cutter: 10, 20, 40, 80, 160 and 160 again; another move
         * between does not reset it (no turn-start clear in Colosseum); a
         * miss does; PP every use. */
        static const unsigned flo[6] = {7, 12, 23, 46, 91, 91}, fhi[6] = {9, 15, 28, 55, 108, 108};
        own_turn(b, 981, 254, 202, p_alone, idle);
        uint8_t pp = lead(b)->pp[0];
        CHECK(in_range(lost_by(b, 2, 0), flo[0], fhi[0]) && lead(b)->fury == 1 && !lead(b)->rampage);
        for (unsigned k = 1; k < 6; ++k) { vol_again(b, 0); CHECK(in_range(lost_by(b, 2, 0), flo[k], fhi[k]) && lead(b)->pp[0] == pp - k); }
        lead(b)->moves[1] = 202; lead(b)->pp[1] = 10;
        vol_again(b, 1); CHECK(lead(b)->fury == 5);
        vol_again(b, 0); CHECK(in_range(lost_by(b, 2, 0), flo[5], fhi[5]));
        pack.bytes[128 + 254 * 56 + 4] = 100;
        unsigned missed = 0;
        for (uint32_t k = 0; k < 20 && !missed; ++k) {
            lead(b)->stages[5] = -6; vol_again(b, 0);
            if (count_text(b, "missed", -1)) { ++missed; CHECK(!lead(b)->fury); }
        }
        CHECK(missed);
        lead(b)->stages[5] = 0;
        for (unsigned k = 0; k < 10 && !lost_by(b, 2, 0); ++k) vol_again(b, 0);
        CHECK(in_range(lost_by(b, 2, 0), flo[0], fhi[0]));
        pack.bytes[128 + 254 * 56 + 4] = 0;
        /* Immune: reset. */
        own_turn(b, 982, 254, 202, p_alone, idle);
        vol_again(b, 0); CHECK(lead(b)->fury == 2);
        p_ghost_foe(b); vol_again(b, 0); CHECK(!lead(b)->fury);
    }
    {   /* A locked Thrash that misses spends its PP; one Protect blocks also does. */
        pack.bytes[128 + 250 * 56 + 4] = 100;
        unsigned missed = 0;
        for (uint32_t k = 0; k < 30; ++k) {
            own_turn(b, spread(k) + 985, 250, 202, p_alone, idle);
            if (lead(b)->rampage_turns < 3) continue;
            uint8_t pp = lead(b)->pp[0];
            lead(b)->stages[5] = -6; vol_again(b, 1);
            if (count_text(b, "missed", -1)) { ++missed; CHECK(lead(b)->rampage == 1 && lead(b)->pp[0] == pp - 1); }
            else CHECK(lead(b)->pp[0] == pp);
        }
        CHECK(missed > 0);
        own_turn(b, 986, 250, 202, p_alone, idle);
        uint8_t pp = lead(b)->pp[0];
        foes_use(b, 251); vol_again(b, 1);
        CHECK(!lead(b)->rampage && lead(b)->pp[0] == pp - 1);
    }
    {   /* The canceller's stops end a Rollout run and Fury Cutter's count:
         * a flinch, Disable, full paralysis, infatuation; Protect resets Fury Cutter. */
        for (unsigned way = 0; way < 4; ++way) {
            unsigned seen = 0;
            for (uint32_t k = 0; k < 40 && !seen; ++k) {
                own_turn(b, spread(k) + 992 + way * 50, 253, 202, p_alone, idle);
                lead(b)->fury = 3;
                if (way == 0) lead(b)->flinch = 1;
                if (way == 1) { lead(b)->disable_turns = 3; lead(b)->disabled_move = 253; }
                if (way == 2) lead(b)->status = C3_GB_PARALYSIS;
                if (way == 3) lead(b)->love = 3;
                vol_again(b, 1);
                if (uses_of(b, 0, 253)) continue;
                ++seen; CHECK(!lead(b)->rampage && !lead(b)->rollout && !lead(b)->fury);
            }
            CHECK(seen);
        }
        own_turn(b, 993, 254, 202, p_alone, idle);
        foes_use(b, 251); vol_again(b, 0);
        CHECK(count_text(b, "Foe FOE protected itself!", 2) == 2 && !lead(b)->fury);
    }
    {   /* A Thrash user that hurts itself in confusion loses the lock, with no fatigue. */
        unsigned hurt = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            own_turn(b, spread(k) + 994, 250, 202, p_alone, idle);
            lead(b)->confusion = 5; vol_again(b, 1);
            if (!count_text(b, "hurt itself", -1)) continue;
            ++hurt; CHECK(!lead(b)->rampage && !lead(b)->rampage_turns && count_text(b, "fatigue", -1) == 0);
        }
        CHECK(hurt > 0);
    }
    {   /* Locked turns' targets, drawn as the action is built: Rollout keeps
         * its target while two foes are up; Thrash draws one foe each turn
         * (one draw, used as is): 3 draws more than a plain never-miss hit
         * (target, accuracy, the secondary draw). */
        const unsigned sp[4] = {90, 1, 2, 3};
        for (uint32_t k = 0; k < 6; ++k) {
            setup(b, spread(k) + 995, sp, 2);
            lead(b)->moves[0] = 253; partner(b)->hp = 0; foes_use(b, 202);
            C3GeneralCommand c[2] = {{0, 0, 3}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            CHECK(lead(b)->lock_target == 3);
            for (unsigned t = 0; t < 3; ++t) { vol_again(b, 1); CHECK(lost_by(b, 3, 0) > 0 && lost_by(b, 2, 0) == 0); }
        }
        static C3GeneralBattle snap;
        unsigned checked = 0;
        for (uint32_t k = 0; k < 20; ++k) {
            setup(b, spread(k) + 996, sp, 2);
            lead(b)->moves[0] = 250; lead(b)->moves[1] = 249; lead(b)->pp[1] = 10; partner(b)->hp = 0; foes_use(b, 202);
            C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            if (lead(b)->rampage_turns != 3) continue;
            snap = *b;
            uint64_t d0 = b->rng.draws; vol_again(b, 0); uint64_t thrash = b->rng.draws - d0;
            *b = snap; lead(b)->rampage = 0; lead(b)->rampage_turns = 0; lead(b)->rampage_count = 0;
            d0 = b->rng.draws; vol_again(b, 1); uint64_t plain = b->rng.draws - d0;
            CHECK(thrash == plain + 3); ++checked;
        }
        CHECK(checked > 0);
    }
    {   /* The new state is in the hash; the mirror flips the stored target. */
        own_turn(b, 991, 253, 202, p_alone, idle);
        uint32_t h = c3_general_battle_hash(b);
        static C3GeneralBattle m;
        c3_general_battle_mirror(b, &m);
        CHECK(m.party[1][m.active[1][0]].lock_target == 0);
        lead(b)->rollout ^= 2; CHECK(c3_general_battle_hash(b) != h); lead(b)->rollout ^= 2;
        lead(b)->fury ^= 1; CHECK(c3_general_battle_hash(b) != h); lead(b)->fury ^= 1;
        lead(b)->lock_target ^= 1; CHECK(c3_general_battle_hash(b) != h); lead(b)->lock_target ^= 1;
        CHECK(c3_general_battle_hash(b) == h);
    }
}
/* #120, sixth batch: Uproar (effect 159; SetMoveEffect case 10, the turn
 * end at fn_80230568, the sleep checks of fn_8021C638) and Soundproof
 * (0x2B) against sound moves (row byte 16). */
static void p_tough(C3GeneralBattle *b) { p_alone(b); lead(b)->hp = lead(b)->max_hp = 999; mark(b)->hp = mark(b)->max_hp = 999; }
static void p_tough_soundproof(C3GeneralBattle *b) { p_tough(b); mark(b)->ability = 0x2B; }
static void p_tough_dust(C3GeneralBattle *b) { p_tough(b); mark(b)->ability = 0x13; }
static void p_tough_drowsy(C3GeneralBattle *b) { p_tough(b); mark(b)->yawn = 1; }
static void p_tough_napping(C3GeneralBattle *b) { p_tough(b); mark(b)->status = C3_GB_SLEEP; mark(b)->status_turns = 5; }
static void p_tough_quiet_lead(C3GeneralBattle *b) { p_tough(b); lead(b)->ability = 0x2B; }
static void p_noisy_partner(C3GeneralBattle *b) { p_pair(b); partner(b)->uproar = 5; }
static void uproar_pair(C3GeneralBattle *b, uint32_t seed, unsigned foe_speed)
{
    const unsigned sp[4] = {90, 1, foe_speed, 3};
    setup(b, seed, sp, 2);
    lead(b)->moves[0] = 255; b->party[1][b->active[1][1]].hp = 0; foes_use(b, 202);
    mark(b)->hp = mark(b)->max_hp = 999;
    partner(b)->moves[1] = 202; partner(b)->pp[1] = 10;
}
static void check_uproar(C3GeneralBattle *b)
{
    typed_row(255, 159, 50, 0, 3, 100);
    pack.bytes[128 + 255 * 56 + 5] = 100; pack.bytes[128 + 255 * 56 + 7] = 1; pack.bytes[128 + 255 * 56 + 16] = 1;   /* Uproar: a sound move */
    typed_row(256, 37, 0, 0, 7, 0);   /* Rest */
    {   /* 2..5 uses (one draw % 4), the first included; PP on the first only;
         * 0x75A1 at each turn's end, 0x75A2 at the last. */
        unsigned lens = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            own_turn(b, spread(k) + 1001, 255, 202, p_tough, idle);
            CHECK(count_text(b, "caused an UPROAR!", 0) == 1 && lead(b)->rampage == 1 && lead(b)->uproar_count == 1);
            CHECK(count_text(b, "is making an UPROAR!", 0) == 1);
            unsigned len = lead(b)->uproar; uint8_t pp = lead(b)->pp[0];
            CHECK(len >= 2 && len <= 5); lens |= 1u << len;
            for (unsigned t = 2; t <= len; ++t) {
                vol_again(b, 1);
                CHECK(uses_of(b, 0, 255) == 1 && lead(b)->pp[0] == pp && count_text(b, "caused an UPROAR", -1) == 0);
                if (t < len) CHECK(count_text(b, "is making an UPROAR!", 0) == 1 && lead(b)->rampage == 1);
                else CHECK(count_text(b, "calmed down.", 0) == 1 && !lead(b)->uproar && !lead(b)->rampage);
            }
        }
        CHECK(lens == 0x3C);
    }
    {   /* A KO'd target still starts it (AFFECTS_USER); Shield Dust does not stop it. */
        own_turn(b, 1002, 255, 165, p_doomed_foe, idle);
        CHECK(count_text(b, "caused an UPROAR!", 0) == 1 && lead(b)->uproar);
        own_turn(b, 1003, 255, 202, p_tough_dust, idle);
        CHECK(count_text(b, "caused an UPROAR!", 0) == 1 && lead(b)->uproar);
    }
    {   /* Sleepers wake: at the turn's end (0x759F) one that slept through its
         * turn; at once, one about to act, which then moves; not a
         * Soundproof one. */
        uproar_pair(b, 1011, 200); partner(b)->hp = 0;
        mark(b)->status = C3_GB_SLEEP; mark(b)->status_turns = 5;
        vol_again(b, 0);
        CHECK(count_text(b, "is fast asleep.", 2) == 1 && count_text(b, "woke up due to the UPROAR!", 2) == 1 && !mark(b)->status);
        own_turn(b, 1012, 255, 202, p_tough_napping, idle);
        CHECK(count_text(b, "woke up due to the UPROAR!", 2) == 1 && uses_of(b, 2, 202) == 1 && count_text(b, "fast asleep", -1) == 0);
        uproar_pair(b, 1013, 2);
        partner(b)->status = C3_GB_SLEEP; partner(b)->status_turns = 5;
        vol_again(b, 0);
        CHECK(count_text(b, "woke up due to the UPROAR!", 1) == 1 && uses_of(b, 1, 202) == 1 && !partner(b)->status);
        uproar_pair(b, 1014, 2);
        partner(b)->status = C3_GB_SLEEP; partner(b)->status_turns = 5; partner(b)->ability = 0x2B;
        vol_again(b, 0);
        CHECK(lead(b)->uproar && count_text(b, "woke up", -1) == 0 && partner(b)->status == C3_GB_SLEEP && uses_of(b, 1, 202) == 0);
    }
    {   /* Sleep moves fail before accuracy: 0x75A6 on the uproarer, 0x75A7
         * on another (Rest, its PP spent); a Soundproof Pokemon falls asleep
         * and its uproar ends. Yawn fails plainly; a drowsy Pokemon stays
         * awake; Effect Spore's sleep is silent. */
        own_turn(b, 1021, 255, 252, p_tough, idle);
        CHECK(count_text(b, "But HERO can't sleep in an UPROAR!", 0) == 1 && !lead(b)->status && lead(b)->uproar);
        own_turn(b, 1022, 255, 252, p_tough_quiet_lead, idle);
        CHECK(lead(b)->status == C3_GB_SLEEP && !lead(b)->uproar && !lead(b)->rampage);
        uproar_pair(b, 1023, 2);
        partner(b)->moves[1] = 256; partner(b)->hp = 10;
        uint8_t pp = partner(b)->pp[1];
        vol_again(b, 0);
        CHECK(count_text(b, "But the UPROAR kept", 1) == 1 && !partner(b)->status && partner(b)->hp == 10 && partner(b)->pp[1] == pp - 1);
        /* A foe's uproar keeps the hero's side awake too. */
        own_turn(b, 1026, 256, 255, p_tough, idle);
        CHECK(mark(b)->uproar);
        lead(b)->hp = 100; vol_again(b, 0);
        CHECK(count_text(b, "But the UPROAR kept HERO awake!", 0) == 1 && !lead(b)->status && lead(b)->hp <= 100);
        own_turn(b, 1024, 255, 227, p_tough, idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && !lead(b)->yawn);
        own_turn(b, 1025, 255, 202, p_tough_drowsy, idle);
        CHECK(!mark(b)->status && !mark(b)->yawn && count_text(b, "fell asleep", -1) == 0);
        unsigned kinds = 0;
        secondary_row(186, 0, 0, 1);   /* a contact hit */
        guard = 0x1B;
        for (uint32_t k = 0; k < 400; ++k) {
            hit_with(b, spread(k), 186, p_noisy_partner);
            if (lead(b)->status) kinds |= 1u << lead(b)->status;
            CHECK(count_text(b, " sleep.", -1) == 0 && count_text(b, "woke up", -1) == 0);
        }
        CHECK(kinds == ((1u << C3_GB_POISON) | (1u << C3_GB_PARALYSIS)));
        guard = 0;
    }
    {   /* Soundproof blocks it (0x7613): a first turn spends its PP and starts
         * nothing; a locked turn spends none and goes on. */
        own_turn(b, 1031, 255, 202, p_tough, idle);
        uint8_t pp = lead(b)->pp[0];
        own_turn(b, 1031, 255, 202, p_tough_soundproof, idle);
        CHECK(count_text(b, "Soundproof blocks", 2) == 1 && !lead(b)->uproar && lead(b)->pp[0] == pp && mark(b)->hp == 999);
        unsigned seen = 0;
        for (uint32_t k = 0; k < 20 && !seen; ++k) {
            own_turn(b, spread(k) + 1032, 255, 202, p_tough, idle);
            if (lead(b)->uproar < 3) continue;
            ++seen; pp = lead(b)->pp[0]; mark(b)->ability = 0x2B;
            vol_again(b, 1);
            CHECK(count_text(b, "Soundproof blocks", 2) == 1 && lead(b)->pp[0] == pp && lead(b)->uproar && count_text(b, "is making an UPROAR!", 0) == 1);
        }
        CHECK(seen);
    }
    {   /* What ends it: Protect (no text, PP spent); a confusion self-hit or an
         * immune target, calmed down at the turn's end; full paralysis, no
         * text; a miss spends PP and goes on. */
        unsigned seen[5] = {0, 0, 0, 0, 0};
        for (uint32_t k = 0; k < 72; ++k) {
            own_turn(b, spread(k) + 1041, 255, 202, p_tough, idle);
            if (lead(b)->uproar < 3) continue;
            uint8_t pp = lead(b)->pp[0];
            switch (k % 6) {
            case 5: lead(b)->flinch = 1; vol_again(b, 1); ++seen[4];
                CHECK(count_text(b, "flinched!", 0) == 1 && !lead(b)->uproar && !lead(b)->rampage && count_text(b, "calmed down", -1) == 0); break;
            case 0: foes_use(b, 251); vol_again(b, 1);
                CHECK(count_text(b, "protected itself!", 2) == 2 && !lead(b)->uproar && !lead(b)->rampage && lead(b)->pp[0] == pp - 1);
                CHECK(count_text(b, "calmed down", -1) == 0 && count_text(b, "UPROAR", -1) == 0); break;
            case 1: lead(b)->confusion = 5; vol_again(b, 1);
                if (count_text(b, "hurt itself", -1)) { ++seen[0]; CHECK(!lead(b)->uproar && !lead(b)->rampage && count_text(b, "calmed down.", 0) == 1); }
                else CHECK(lead(b)->uproar && count_text(b, "is making an UPROAR!", 0) == 1);
                break;
            case 2: p_ghost_foe(b); vol_again(b, 1);
                CHECK(count_text(b, "doesn't affect", -1) == 1 && count_text(b, "calmed down.", 0) == 1 && !lead(b)->uproar && !lead(b)->rampage); ++seen[1]; break;
            case 3: lead(b)->status = C3_GB_PARALYSIS; vol_again(b, 1);
                if (count_text(b, "can't move", -1)) { ++seen[2]; CHECK(!lead(b)->uproar && !lead(b)->rampage && count_text(b, "calmed down", -1) == 0); }
                break;
            case 4: lead(b)->stages[5] = -6; vol_again(b, 1);
                if (count_text(b, "attack missed", -1)) { ++seen[3]; CHECK(lead(b)->uproar && lead(b)->pp[0] == pp - 1 && count_text(b, "is making an UPROAR!", 0) == 1); }
                else CHECK(lead(b)->pp[0] == pp);
                break;
            }
        }
        CHECK(seen[0] && seen[1] && seen[2] && seen[3] && seen[4]);
    }
    {   /* The new state is in the hash. */
        own_turn(b, 1051, 255, 202, p_tough, idle);
        uint32_t h = c3_general_battle_hash(b);
        lead(b)->uproar ^= 1; CHECK(c3_general_battle_hash(b) != h); lead(b)->uproar ^= 1;
        lead(b)->uproar_count ^= 1; CHECK(c3_general_battle_hash(b) != h); lead(b)->uproar_count ^= 1;
        lead(b)->uproar_stop ^= 1; CHECK(c3_general_battle_hash(b) != h); lead(b)->uproar_stop ^= 1;
        CHECK(c3_general_battle_hash(b) == h);
    }
}static void check_status_abilities(C3GeneralBattle *b)
{
    typed_row(171, 1, 0, 0, 0, 0);    /* sleep */
    typed_row(172, 66, 0, 3, 0, 0);   /* poison */
    typed_row(173, 33, 0, 3, 0, 0);   /* bad poison */
    typed_row(174, 67, 0, 13, 0, 0);  /* paralysis */
    typed_row(175, 167, 0, 10, 0, 0); /* Will-O-Wisp */
    typed_row(176, 49, 0, 0, 0, 0);   /* confusion */
    other = 0;
    {   /* Each status move, plain and against the ability that stops it. */
        static const struct { uint16_t move; uint8_t ability, status; const char *text; } row[] = {
            {171, 0x0F, C3_GB_SLEEP, "Foe FOE stayed awake using its Insomnia!"},
            {171, 0x48, C3_GB_SLEEP, "Foe FOE stayed awake using its Vital Spirit!"},
            {172, 0x11, C3_GB_POISON, "Foe FOE's Immunity prevents poisoning!"},
            {173, 0x11, C3_GB_TOXIC, "Foe FOE's Immunity prevents poisoning!"},
            {174, 0x07, C3_GB_PARALYSIS, "Foe FOE's Limber prevents paralysis!"},
            {175, 0x29, C3_GB_BURN, "Foe FOE's Water Veil prevents burns!"}};
        for (unsigned i = 0; i < sizeof row / sizeof row[0]; ++i) {
            guard = 0; hit_with(b, 500 + i, row[i].move, p_pair);
            CHECK(mark(b)->status == row[i].status);
            guard = row[i].ability; hit_with(b, 500 + i, row[i].move, p_pair);
            CHECK(mark(b)->status == 0 && count_text(b, row[i].text, 2) == 1);
        }
        guard = 0; hit_with(b, 510, 176, p_pair); CHECK(mark(b)->confusion);
        guard = 0x14; hit_with(b, 510, 176, p_pair);
        CHECK(!mark(b)->confusion && count_text(b, "Foe FOE's Own Tempo prevents confusion!", 2) == 1);
    }
    {   /* Side effects: chance 100 is certain and tells what stops it; 99 is
         * stopped in silence, and Shield Dust stops both in silence. */
        secondary_row(177, 6, 100, 0); secondary_row(178, 6, 99, 0);   /* paralysis */
        secondary_row(179, 31, 100, 0);                                 /* flinch */
        secondary_row(180, 5, 100, 0);                                  /* freeze */
        guard = 0; hit_with(b, 520, 177, p_pair); CHECK(mark(b)->status == C3_GB_PARALYSIS);
        guard = 0x07; hit_with(b, 520, 177, p_pair); CHECK(!mark(b)->status && count_text(b, "Limber prevents paralysis!", 2) == 1);
        for (uint32_t k = 0; k < 20; ++k) { hit_with(b, spread(k), 178, p_pair); CHECK(!mark(b)->status && count_text(b, "Limber", -1) == 0); }
        guard = 0x13; hit_with(b, 520, 177, p_pair); CHECK(!mark(b)->status && count_text(b, "Shield Dust", -1) == 0);
        guard = 0; hit_with(b, 521, 179, p_pair); CHECK(count_text(b, "Foe FOE flinched!", -1) == 1);
        guard = 0x27; hit_with(b, 521, 179, p_pair); CHECK(count_text(b, "flinched!", -1) == 0);
        guard = 0; hit_with(b, 522, 180, p_pair); CHECK(mark(b)->status == C3_GB_FREEZE);
        guard = 0x28; hit_with(b, 522, 180, p_pair); CHECK(!mark(b)->status && count_text(b, "Magma Armor", -1) == 0);
    }
    {   /* Serene Grace doubles a side effect's chance (50 is then certain); the
         * draw meets the chance inclusively, so 99 always lands. */
        secondary_row(181, 6, 50, 0);
        unsigned plain = 0, grace = 0, high = 0;
        guard = 0;
        for (uint32_t k = 0; k < 100; ++k) {
            other = 0; hit_with(b, spread(k), 181, p_pair); plain += mark(b)->status == C3_GB_PARALYSIS;
            hit_with(b, spread(k), 178, p_pair); high += mark(b)->status == C3_GB_PARALYSIS;
            other = 0x20; hit_with(b, spread(k), 181, p_pair); grace += mark(b)->status == C3_GB_PARALYSIS;
        }
        other = 0;
        CHECK(plain >= 30 && plain <= 72 && grace == 100 && high == 100);
    }
    {   /* Foe-caused drops: Attack -1 (18), Attack -2 (58), accuracy -1 (23), a hit's Attack drop (68). */
        typed_row(182, 18, 0, 0, 0, 0); typed_row(183, 58, 0, 0, 0, 0); typed_row(184, 23, 0, 0, 0, 0);
        secondary_row(185, 68, 100, 0);
        guard = 0; hit_with(b, 530, 183, p_pair);
        CHECK(mark(b)->stages[0] == -2 && count_text(b, "Foe FOE's ATTACK harshly fell!", 2) == 1);
        guard = 0x1D; hit_with(b, 530, 182, p_pair);
        CHECK(!mark(b)->stages[0] && count_text(b, "Foe FOE's Clear Body prevents stat loss!", 2) == 1);
        guard = 0x49; hit_with(b, 530, 184, p_pair);
        CHECK(!mark(b)->stages[5] && count_text(b, "Foe FOE's White Smoke prevents stat loss!", 2) == 1);
        guard = 0x34; hit_with(b, 530, 182, p_pair);
        CHECK(!mark(b)->stages[0] && count_text(b, "Foe FOE's Hyper Cutter prevents ATTACK loss!", 2) == 1);
        hit_with(b, 530, 184, p_pair); CHECK(mark(b)->stages[5] == -1);
        guard = 0x33; hit_with(b, 530, 184, p_pair);
        CHECK(!mark(b)->stages[5] && count_text(b, "Foe FOE's Keen Eye prevents accuracy loss!", 2) == 1);
        hit_with(b, 530, 182, p_pair); CHECK(mark(b)->stages[0] == -1);
        /* A hit's drop is stopped without a message. */
        guard = 0; hit_with(b, 531, 185, p_pair); CHECK(mark(b)->stages[0] == -1);
        guard = 0x1D; hit_with(b, 531, 185, p_pair); CHECK(!mark(b)->stages[0] && count_text(b, "Clear Body", -1) == 0);
        guard = 0x13; hit_with(b, 531, 185, p_pair); CHECK(!mark(b)->stages[0] && count_text(b, "ATTACK", -1) == 0);
        /* The sum is clamped: -2 at -5 lands on -6 and still says "harshly". */
        guard = 0; hit_with(b, 532, 183, p_pair); mark(b)->stages[0] = -5;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(mark(b)->stages[0] == -6 && count_text(b, "ATTACK harshly fell!", 2) == 1);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(mark(b)->stages[0] == -6 && count_text(b, "ATTACK won't go lower!", 2) == 1);
        /* A hit's drop at the floor is silent. */
        lead(b)->moves[0] = 185;
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(mark(b)->stages[0] == -6 && count_text(b, "ATTACK", 2) == 0);
    }
    {   /* Contact: 186 touches, 187 does not. */
        secondary_row(186, 0, 0, 1); secondary_row(187, 0, 0, 0);
        guard = 0x18; hit_with(b, 540, 186, p_pair);
        CHECK(hp_lost(b, 0) >= 62 && lead(b)->hp <= 937 && count_text(b, "Foe FOE's Rough Skin hurt HERO!", 0) == 1);
        hit_with(b, 540, 187, p_pair); CHECK(count_text(b, "Rough Skin", -1) == 0);
        /* A double hit touches twice; the user fainting on the first strike ends the move. */
        typed_row(190, 44, 1, 1, 0, 0); pack.bytes[128 + 190 * 56 + 6] = 1;
        hit_with(b, 541, 190, p_pair); CHECK(count_text(b, "Rough Skin hurt HERO!", 0) == 2);
        guard = 0; hit_with(b, 542, 187, p_pair); mark(b)->ability = 0x18; lead(b)->hp = 5; lead(b)->moves[0] = 190;
        {   C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            CHECK(count_text(b, "Rough Skin hurt HERO!", 0) == 1 && count_text(b, "HERO fainted!", 0) == 1 && count_text(b, "Hit 1 time(s)!", 2) == 1); }
        static const struct { uint8_t ability, status; const char *text; } row[] = {
            {0x26, C3_GB_POISON, "Foe FOE's Poison Point poisoned HERO!"},
            {0x09, C3_GB_PARALYSIS, "Foe FOE's Static paralyzed HERO! It may be unable to move!"},
            {0x31, C3_GB_BURN, "Foe FOE's Flame Body burned HERO!"}};
        for (unsigned i = 0; i < 3; ++i) {
            unsigned got = 0;
            guard = row[i].ability;
            for (uint32_t k = 0; k < 90; ++k) {
                hit_with(b, spread(k), 186, p_pair);
                CHECK(lead(b)->status == 0 || lead(b)->status == row[i].status);
                CHECK((lead(b)->status != 0) == (count_text(b, row[i].text, 0) == 1));
                got += lead(b)->status != 0;
                hit_with(b, spread(k), 187, p_pair); CHECK(!lead(b)->status);
            }
            CHECK(got >= 15 && got <= 48); /* one in three */
        }
        /* Limber stops Static in silence. */
        guard = 0x09; other = 0x07;
        for (uint32_t k = 0; k < 30; ++k) { hit_with(b, spread(k), 186, p_pair); CHECK(!lead(b)->status && count_text(b, "Limber", -1) == 0); }
        other = 0;
        unsigned kinds = 0, spored = 0;
        guard = 0x1B;
        for (uint32_t k = 0; k < 400; ++k) { hit_with(b, spread(k), 186, p_pair); if (lead(b)->status) { ++spored; kinds |= 1u << lead(b)->status; } }
        CHECK(spored >= 16 && spored <= 72); /* one in ten */
        CHECK(kinds == ((1u << C3_GB_SLEEP) | (1u << C3_GB_POISON) | (1u << C3_GB_PARALYSIS)));
    }
    {   /* Synchronize passes the status back, bad poison as plain poison; never sleep. */
        guard = 0x1C; hit_with(b, 550, 174, p_pair);
        CHECK(mark(b)->status == C3_GB_PARALYSIS && lead(b)->status == C3_GB_PARALYSIS);
        CHECK(count_text(b, "Foe FOE's Synchronize paralyzed HERO! It may be unable to move!", 0) == 1);
        hit_with(b, 550, 173, p_pair); CHECK(mark(b)->status == C3_GB_TOXIC && lead(b)->status == C3_GB_POISON);
        hit_with(b, 550, 171, p_pair); CHECK(mark(b)->status == C3_GB_SLEEP && !lead(b)->status);
        /* Rest fails on an Insomnia holder. */
        typed_row(191, 37, 0, 0, 7, 0); guard = 0; other = 0x0F; hit_with(b, 551, 191, p_pair); lead(b)->hp = 500;
        {   C3GeneralCommand c[2] = {{0, 0, 0}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            CHECK(!lead(b)->status && lead(b)->hp <= 500 && count_text(b, "HERO stayed awake using its Insomnia!", 0) == 1); }
        guard = 0x1C; other = 0x07; hit_with(b, 550, 174, p_pair);
        CHECK(!lead(b)->status && count_text(b, "HERO's Limber prevents Foe FOE's Synchronize from working!", 0) == 1);
        other = 0;
        /* A status it already had when hit is not passed on. */
        hit_with(b, 551, 187, p_pair); mark(b)->status = C3_GB_BURN;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(!lead(b)->status);
        /* The user's own Synchronize answers Static. */
        guard = 0x09; other = 0x1C; unsigned both = 0;
        for (uint32_t k = 0; k < 40; ++k) { hit_with(b, spread(k), 186, p_pair); CHECK(lead(b)->status == mark(b)->status); both += lead(b)->status != 0; }
        CHECK(both > 0); other = 0;
    }
    {   /* Sturdy stops a one-hit KO move outright. */
        typed_row(188, 38, 1, 1, 0, 30);
        guard = 0x05;
        for (uint32_t k = 0; k < 30; ++k) { hit_with(b, spread(k), 188, p_pair); CHECK(mark(b)->hp > 900 && count_text(b, "Foe FOE was protected by Sturdy!", 2) == 1); }
        guard = 0; unsigned ko = 0;
        for (uint32_t k = 0; k < 30; ++k) { hit_with(b, spread(k), 188, p_pair); ko += b->party[1][0].hp == 0; }
        CHECK(ko > 0);
    }
    {   /* Recoil: a quarter of the damage; Rock Head stops it, but not Shadow
         * Rush's (0x164), which is max HP/16 -1..+1 (999: 61..63). */
        typed_row(189, 48, 200, 1, 0, 0);
        guard = 0; other = 0; hit_with(b, 560, 189, p_pair); CHECK(count_text(b, "HERO is hit with recoil!", 0) == 1);
        other = 0x45; hit_with(b, 560, 189, p_pair); CHECK(count_text(b, "recoil", -1) == 0);
        typed_row(0x164, 48, 200, 1, 0, 0);
        unsigned seen = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            other = k & 1u ? 0x45 : 0; hit_with(b, spread(k), 0x164, p_pair);
            unsigned taken = 0;
            for (uint32_t i = 0; i + 1 < b->event_count; ++i)
                if (strstr(b->events[i].text, "HERO is hit with recoil!")) taken = b->events[i + 1].damage;
            CHECK(taken >= 61 && taken <= 63); seen |= 1u << (taken - 61);
        }
        CHECK(seen == 7);
        move_row(0x164, 0, 0, 1);
        other = 0;
    }
    {   /* End of turn: Speed Boost, Shed Skin one time in three. */
        guard = 0x03; hit_with(b, 570, 187, p_pair);
        CHECK(mark(b)->stages[4] == 1 && count_text(b, "Foe FOE's Speed Boost raised its SPEED!", 2) == 1);
        guard = 0x3D; unsigned cured = 0;
        for (uint32_t k = 0; k < 90; ++k) {
            hit_with(b, spread(k), 172, p_pair);
            CHECK((mark(b)->status == 0) == (count_text(b, "Foe FOE's Shed Skin cured its poison problem!", 2) == 1));
            if (!mark(b)->status) { ++cured; CHECK(mark(b)->hp == 999); }
        }
        CHECK(cured >= 15 && cured <= 48);
        guard = 0;
    }
    {   /* Early Bird: 4 turns of sleep pass in two; asleep one turn, up the next. */
        const unsigned sp[4] = {90, 1, 2, 3};
        for (unsigned bird = 0; bird < 2; ++bird) {
            setup(b, 580, sp, 3); foes_use(b, 1);
            lead(b)->ability = bird ? 0x30 : 0; lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 4;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(lead(b)->status == C3_GB_SLEEP);
            CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK((lead(b)->status == 0) == (bird == 1));
        }
        /* Natural Cure on a switch; a Pokemon that came in gets no Speed Boost that turn. */
        for (unsigned cure = 0; cure < 2; ++cure) {
            setup(b, 581, sp, 3); foes_use(b, 1);
            lead(b)->ability = cure ? 0x1E : 0; lead(b)->status = C3_GB_BURN;
            b->party[0][2].ability = 0x03;
            C3GeneralCommand c[2] = {{1, 2, 0}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            CHECK(b->active[0][0] == 2 && b->party[0][0].status == (cure ? 0 : C3_GB_BURN) && b->party[0][2].stages[4] == 0);
            C3GeneralCommand d[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, d, error)); CHECK(b->party[0][2].stages[4] == 1);
        }
    }
    for (unsigned id = 171; id <= 191; ++id) move_row(id, 0, 0, 1);
}

/* #120, seventh batch: the battle terrain's moves, by the battle floor's
 * tikeiDataId (encounter record +64; tikeiData 0x80363C00). Secret Power
 * (effect 197, WS_HIMITUNOTIKARA then EffectHit) and Nature Power (effect
 * 173, callterrainattack fn_80216410). */
static void set_terrain(unsigned t) { pack.bytes[128 + MOVES * 56 + SPECIES * 284 + 18 * 44 + 8 * 0x194 + 64] = (uint8_t)t; }
static void t_foe_dust(C3GeneralBattle *b) { p_alone(b); mark(b)->ability = 0x13; }
static void t_foe_clear(C3GeneralBattle *b) { p_alone(b); mark(b)->ability = 0x1D; }
static void t_foe_floor(C3GeneralBattle *b) { p_alone(b); mark(b)->stages[5] = -6; }
static void t_foe_paralyzed(C3GeneralBattle *b) { p_alone(b); mark(b)->status = C3_GB_PARALYSIS; }
static void t_foe_guarded(C3GeneralBattle *b) { p_alone(b); b->safeguard[1] = 5; }
static void t_serene(C3GeneralBattle *b) { p_alone(b); lead(b)->ability = 0x20; }
static void t_lead_taunted(C3GeneralBattle *b) { p_alone(b); lead(b)->taunt = 2; }
/* Which Secret Power side effects the lone foe shows, one bit per terrain row. */
static unsigned sp_marks(const C3GeneralBattle *b)
{
    const C3GeneralMon *m = &b->party[1][b->active[1][0]];
    unsigned v = 0;
    if (m->status == C3_GB_POISON) v |= 1u << 0;
    if (m->status == C3_GB_SLEEP) v |= 1u << 1;
    if (m->stages[5] == -1) v |= 1u << 2;
    if (m->stages[1] == -1) v |= 1u << 3;
    if (m->stages[0] == -1) v |= 1u << 4;
    if (m->stages[4] == -1) v |= 1u << 5;
    if (count_text(b, "became confused!", 2)) v |= 1u << 6;
    if (count_text(b, "Foe FOE flinched!", -1)) v |= 1u << 7;
    if (m->status == C3_GB_PARALYSIS) v |= 1u << 8;
    return v;
}
static unsigned sp_texts(const C3GeneralBattle *b)
{
    return count_text(b, "poisoned", -1) + count_text(b, "asleep", -1) + count_text(b, "fell", -1) + count_text(b, "lower", -1) +
           count_text(b, "confused", -1) + count_text(b, "flinch", -1) + count_text(b, "may be unable", -1) +
           count_text(b, "prevents", -1) + count_text(b, "SAFEGUARD", -1);
}
static void check_terrain_moves(C3GeneralBattle *b)
{
    uint8_t *terrain_byte = pack.bytes + 128 + MOVES * 56 + SPECIES * 284 + 18 * 44 + 8 * 0x194 + 64, saved = *terrain_byte;
    typed_row(290, 197, 70, 0, 0, 0); pack.bytes[128 + 290 * 56 + 5] = 30;   /* Secret Power, no accuracy roll */
    typed_row(267, 173, 0, 0, 1, 1);   /* Nature Power: accuracy 1 that is never rolled */
    typed_row(129, 17, 40, 0, 4, 0);  pack.bytes[128 + 129 * 56 + 7] = 1;    /* Swift (building) */
    typed_row(56, 0, 40, 11, 0, 0);   pack.bytes[128 + 56 * 56 + 7] = 1;     /* Hydro Pump (underwater) */
    typed_row(89, 147, 40, 4, 6, 0);  pack.bytes[128 + 89 * 56 + 7] = 1;     /* Earthquake (sand) */
    typed_row(78, 67, 0, 12, 0, 0);   pack.bytes[128 + 78 * 56 + 7] = 1;     /* Stun Spore (grass) */
    typed_row(251, 111, 0, 0, 7, 0);  pack.bytes[128 + 251 * 56] = 3;        /* Protect */
    {   /* The terrain is the encounter's battle floor byte. */
        C3BattleEncounterInfo info;
        set_terrain(7);
        CHECK(c3_battle_pack_info(&pack, 0, &info) && info.terrain == 7);
        own_turn(b, 1100, 202, 202, p_alone, idle);
        CHECK(b->info.terrain == 7);
    }
    {   /* Each terrain's side effect, and no other; never certain. Past the
         * table reads as building (paralysis). */
        for (unsigned t = 0; t < 10; ++t) {
            unsigned want = 1u << (t < 9 ? t : 8), seen = 0, landed = 0;
            set_terrain(t);
            for (uint32_t k = 0; k < 60; ++k) {
                own_turn(b, spread(k) + 1101 + t * 97, 290, 202, p_alone, idle);
                unsigned v = sp_marks(b);
                CHECK((v & ~want) == 0);
                seen |= v; landed += v != 0;
                CHECK(uses_of(b, 0, 290) == 1 && hp_lost(b, 2) > 0);
            }
            CHECK(seen == want && landed < 60);
        }
    }
    {   /* One draw % 100 met at <= 30 (31%); Serene Grace 60 (61%). */
        unsigned plain = 0, serene = 0;
        set_terrain(8);
        for (uint32_t k = 0; k < 200; ++k) {
            own_turn(b, spread(k) + 1301, 290, 202, p_alone, idle);
            plain += sp_marks(b) != 0;
            own_turn(b, spread(k) + 1302, 290, 202, t_serene, idle);
            serene += sp_marks(b) != 0;
        }
        CHECK(plain >= 40 && plain <= 85 && serene >= 95 && serene <= 150);
    }
    {   /* Silent failures: Shield Dust stops every row; Clear Body a drop; a
         * stage at -6; a foe already paralyzed; Safeguard the status rows
         * but not the drops. */
        for (unsigned t = 0; t < 9; ++t) {
            set_terrain(t);
            for (uint32_t k = 0; k < 20; ++k) {
                own_turn(b, spread(k) + 1401 + t * 31, 290, 202, t_foe_dust, idle);
                CHECK(sp_marks(b) == 0 && sp_texts(b) == 0);
            }
        }
        unsigned drops = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            set_terrain(3);
            own_turn(b, spread(k) + 1501, 290, 202, t_foe_clear, idle);
            CHECK(mark(b)->stages[1] == 0 && sp_texts(b) == 0);
            set_terrain(2);
            own_turn(b, spread(k) + 1502, 290, 202, t_foe_floor, idle);
            CHECK(mark(b)->stages[5] == -6 && sp_texts(b) == 0);
            set_terrain(8);
            own_turn(b, spread(k) + 1503, 290, 202, t_foe_paralyzed, idle);
            CHECK(count_text(b, "may be unable", -1) == 0);
            set_terrain(0);
            own_turn(b, spread(k) + 1504, 290, 202, t_foe_guarded, idle);
            CHECK(!mark(b)->status && sp_texts(b) == 0);
            set_terrain(1);
            own_turn(b, spread(k) + 1506, 290, 202, t_foe_guarded, idle);
            CHECK(!mark(b)->status && sp_texts(b) == 0);
            set_terrain(3);
            own_turn(b, spread(k) + 1505, 290, 202, t_foe_guarded, idle);
            drops += mark(b)->stages[1] == -1;
        }
        CHECK(drops > 0);
    }
    {   /* Nature Power: its name, 0x75D7, then the terrain's move used in
         * full; no accuracy roll of its own; one PP from its own slot; the
         * last move stays Nature Power. */
        set_terrain(8);
        for (uint32_t k = 0; k < 30; ++k) {
            own_turn(b, spread(k) + 1601, 267, 202, p_alone, idle);
            int first = -1, turned = -1, called = -1;
            for (uint32_t i = 0; i < b->event_count; ++i) {
                const C3GeneralEvent *e = &b->events[i];
                if (e->kind == C3_GB_EVENT_MOVE && e->actor == 0 && e->move == 267 && first < 0) first = (int)i;
                if (strstr(e->text, " turned into ") && turned < 0) turned = (int)i;
                if (e->kind == C3_GB_EVENT_MOVE && e->actor == 0 && e->move == 129 && called < 0) called = (int)i;
            }
            CHECK(first >= 0 && turned == first + 1 && called == turned + 1);
            CHECK(uses_of(b, 0, 267) == 1 && uses_of(b, 0, 129) == 1 && count_text(b, " turned into ", -1) == 1);
            CHECK(hp_lost(b, 2) > 0 && count_text(b, "missed", -1) == 0);
            CHECK(lead(b)->last_move == 267 && lead(b)->pp[0] == 29 && lead(b)->pp[1] == 30 && lead(b)->pp[2] == 30 && lead(b)->pp[3] == 30);
        }
    }
    {   /* The called move's own accuracy (Hydro Pump at 1) and its status
         * effect (Stun Spore). */
        unsigned missed = 0;
        set_terrain(3);
        pack.bytes[128 + 56 * 56 + 4] = 1;
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 1701, 267, 202, p_alone, idle);
            missed += count_text(b, "attack missed!", -1);
        }
        pack.bytes[128 + 56 * 56 + 4] = 0;
        CHECK(missed >= 15);
        set_terrain(0);
        own_turn(b, 1702, 267, 202, p_alone, idle);
        CHECK(uses_of(b, 0, 78) == 1 && mark(b)->status == C3_GB_PARALYSIS);
        /* Taunt sees Nature Power, a status move: the menu refuses it. */
        set_terrain(8);
        own_turn(b, 1703, 1, 202, t_lead_taunted, idle);
        lead(b)->moves[1] = 267; lead(b)->pp[1] = 10;
        CHECK(!(c3_general_battle_legal_moves(b, &pack, 0) >> 1 & 1u));
    }
    {   /* Protect is checked against the called move (Swift's flag), though
         * Nature Power's own row has none. */
        set_terrain(8);
        own_turn(b, 1801, 267, 251, p_alone, idle);
        CHECK(count_text(b, "protected itself!", 2) == 2 && hp_lost(b, 2) == 0 && uses_of(b, 0, 129) == 1);
    }
    {   /* A one-target move goes to a random foe whatever was chosen; one
         * draw even against a lone foe. Spread moves draw none and reach
         * as their range says (Earthquake: the partner too). */
        const unsigned sp[4] = {90, 1, 2, 3};
        unsigned hit2 = 0, hit3 = 0;
        set_terrain(3);
        for (uint32_t k = 0; k < 40; ++k) {
            setup(b, spread(k) + 1901, sp, 2);
            lead(b)->moves[0] = 267; foes_use(b, 202);
            C3GeneralCommand c[2] = {{0, 0, 2}, idle};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            for (uint32_t i = 0; i < b->event_count; ++i)
                if (b->events[i].kind == C3_GB_EVENT_MOVE && b->events[i].move == 56) { hit2 += b->events[i].target == 2; hit3 += b->events[i].target == 3; }
        }
        CHECK(hit2 && hit3 && hit2 + hit3 == 40);
        for (unsigned t = 3; t <= 8; t += 5) {
            uint16_t direct = t == 3 ? 56 : 129;
            own_turn(b, 1902, 267, 202, p_alone, idle);
            uint64_t via = b->rng.draws;
            own_turn(b, 1902, direct, 202, p_alone, idle);
            CHECK(via == b->rng.draws + (t == 3 ? 1u : 0u));
            set_terrain(8);
        }
        set_terrain(2);
        setup(b, 1903, sp, 2);
        lead(b)->moves[0] = 267; foes_use(b, 202);
        {C3GeneralCommand c[2] = {{0, 0, 2}, idle};
         CHECK(c3_general_battle_turn(b, &pack, c, error));}
        CHECK(uses_of(b, 0, 89) == 1 && lost_by(b, 1, 0) > 0 && lost_by(b, 2, 0) > 0 && lost_by(b, 3, 0) > 0);
    }
    *terrain_byte = saved;
}

/* #120, eighth batch: Pursuit (effect 128) at a chosen switch
 * (BattleScript_ActionSwitch 0x8037889D, fn_802175A8, sub 0x80378902).
 * Link turns give every position its command; Battle Armor on the
 * Pokemon hit keeps critical hits out. */
static C3GeneralMon *hero_at(C3GeneralBattle *b, unsigned i) { return &b->party[0][i]; }
static void chase_setup(C3GeneralBattle *b, uint32_t seed)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    setup(b, seed, sp, 3);
    p_reserves(b);
    b->link = 1;
    for (unsigned i = 0; i < 3; ++i) hero_at(b, i)->ability = 0x04;
    for (unsigned i = 0; i < b->party_count[1]; ++i) { b->party[1][i].moves[0] = 228; b->party[1][i].moves[1] = 202; b->party[1][i].ability = 0x04; b->party[1][i].hidden = 0; }
}
static void chase_turn(C3GeneralBattle *b, C3GeneralCommand c0, C3GeneralCommand c1, C3GeneralCommand c2, C3GeneralCommand c3)
{
    C3GeneralCommand c[4] = {c0, c1, c2, c3};
    CHECK(c3_general_battle_turn_link(b, &pack, c, error));
}
static const C3GeneralCommand go2 = {1, 2, 0}, stay = {0, 1, 2}, chase0 = {0, 0, 0}, chase1 = {0, 0, 1}, rest_foe = {0, 1, 2};
static int event_at(const C3GeneralBattle *b, unsigned kind, unsigned actor, unsigned from)
{
    for (uint32_t i = from; i < b->event_count; ++i) if (b->events[i].kind == kind && b->events[i].actor == actor) return (int)i;
    return -1;
}
static void check_pursuit(C3GeneralBattle *b)
{
    typed_row(228, 128, 40, 17, 0, 100);
    pack.bytes[128 + 228 * 56 + 6] = 1; pack.bytes[128 + 228 * 56 + 7] = 1;   /* Pursuit: Dark, contact, Protect */
    {   /* The switcher is hit before it goes: "ome back" as a message, the
         * hit at x2 (19 x 2 = 38, 32..38), a silent recall, then "Go". One
         * PP; the pursuer does not move again. Its ordinary use: 16..19. */
        unsigned lo = 999, hi = 0, nlo = 999, nhi = 0;
        for (uint32_t k = 0; k < 30; ++k) {
            chase_setup(b, spread(k) + 2001);
            chase_turn(b, go2, stay, chase0, rest_foe);
            int back = -1, used, hp, recall;
            for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, "ome back!")) { back = (int)i; break; }
            CHECK(back >= 0 && b->events[back].kind == C3_GB_EVENT_MESSAGE && b->events[back].actor == 0);
            used = event_at(b, C3_GB_EVENT_MOVE, 2, (unsigned)back);
            hp = event_at(b, C3_GB_EVENT_HP, 0, (unsigned)back);
            recall = event_at(b, C3_GB_EVENT_SWITCH, 0, (unsigned)back);
            CHECK(used == back + 1 && b->events[used].move == 228 && b->events[used].target == 0 && hp == used + 1);
            CHECK(recall > hp && !b->events[recall].text[0] && b->events[recall + 1].kind == C3_GB_EVENT_SWITCH &&
                  b->events[recall + 1].actor == 0 && goes(b->events[recall + 1].text));
            CHECK(!c3_general_view_send_out(b, (uint32_t)recall, NULL, NULL) && c3_general_view_send_out(b, (uint32_t)recall + 1, NULL, NULL));
            unsigned d = 999u - hero_at(b, 0)->hp;
            if (d < lo) lo = d;
            if (d > hi) hi = d;
            CHECK(uses_of(b, 2, 228) == 1 && b->party[1][b->active[1][0]].pp[0] == 29 && b->active[0][0] == 2 && hero_at(b, 2)->hp == 999);
            chase_setup(b, spread(k) + 2002);
            chase_turn(b, stay, stay, chase0, rest_foe);
            d = 999u - hero_at(b, 0)->hp;
            if (d < nlo) nlo = d;
            if (d > nhi) nhi = d;
            CHECK(count_text(b, "ome back", -1) == 0);
        }
        CHECK(in(lo, hi, 32, 38) && hi > lo && in(nlo, nhi, 16, 19));
    }
    {   /* No accuracy roll: +6 evasion is always hit at a switch. */
        unsigned missed = 0;
        for (uint32_t k = 0; k < 20; ++k) {
            chase_setup(b, spread(k) + 2101);
            hero_at(b, 0)->stages[6] = 6;
            chase_turn(b, go2, stay, chase0, rest_foe);
            CHECK(hero_at(b, 0)->hp < 999 && count_text(b, "missed", -1) == 0);
            chase_setup(b, spread(k) + 2102);
            hero_at(b, 0)->stages[6] = 6;
            chase_turn(b, stay, stay, chase0, rest_foe);
            missed += count_text(b, "missed", -1);
        }
        CHECK(missed > 0);
    }
    {   /* Not when the pursuer sleeps or is frozen, nor when it aims at the
         * partner: the switch is the plain one, and the pursuer acts later. */
        chase_setup(b, 2201);
        b->party[1][b->active[1][0]].status = C3_GB_SLEEP; b->party[1][b->active[1][0]].status_turns = 5;
        chase_turn(b, go2, stay, chase0, rest_foe);
        CHECK(hero_at(b, 0)->hp == 999 && uses_of(b, 2, 228) == 0);
        CHECK(b->events[event_at(b, C3_GB_EVENT_SWITCH, 0, 0)].text[0] && strstr(b->events[event_at(b, C3_GB_EVENT_SWITCH, 0, 0)].text, "ome back!"));
        chase_setup(b, 2202);
        b->party[1][b->active[1][0]].status = C3_GB_FREEZE;
        chase_turn(b, go2, stay, chase0, rest_foe);
        CHECK(hero_at(b, 0)->hp == 999 && uses_of(b, 2, 228) == 0);
        chase_setup(b, 2204);
        b->party[1][b->active[1][0]].recharge = 1;
        chase_turn(b, go2, stay, chase0, rest_foe);
        CHECK(hero_at(b, 0)->hp == 999 && uses_of(b, 2, 228) == 0);

        chase_setup(b, 2206);
        {   C3GeneralMon *f = &b->party[1][b->active[1][0]];
            f->encore_turns = 3; f->encore_slot = 0; f->encore_move = 228; }
        chase_turn(b, go2, stay, chase0, rest_foe);
        CHECK(hero_at(b, 0)->hp < 999 && uses_of(b, 2, 228) == 1);
        /* Nor an ally's Pursuit at its switching partner, nor a foe that is
         * switching itself (its command's slot is a party index). */
        chase_setup(b, 2207);
        hero_at(b, 1)->moves[0] = 228;
        chase_turn(b, go2, chase0, rest_foe, rest_foe);
        CHECK(uses_of(b, 1, 228) == 0 || event_at(b, C3_GB_EVENT_MOVE, 1, 0) > event_at(b, C3_GB_EVENT_SWITCH, 0, 1));
        CHECK(b->active[0][0] == 2 && count_text(b, "ome back!", -1) == 1 && b->events[event_at(b, C3_GB_EVENT_SWITCH, 0, 0)].text[0]);
        chase_setup(b, 2208);
        b->party[1][b->active[1][0]].moves[2] = 228;
        {   const C3GeneralCommand foe_go = {1, 2, 0};
            chase_turn(b, go2, stay, foe_go, rest_foe); }
        CHECK(hero_at(b, 0)->hp == 999 && uses_of(b, 2, 228) == 0 && count_text(b, "ome back!", -1) == 1 && count_text(b, " withdrew\nFOE!", -1) == 1);
        chase_setup(b, 2203);
        chase_turn(b, go2, stay, chase1, rest_foe);
        CHECK(hero_at(b, 0)->hp == 999 && uses_of(b, 2, 228) == 1 && lost_by(b, 1, 2) > 0 && count_text(b, "ome back!", -1) == 1);
    }
    {   /* Two pursuers hit in field order (2, then 3). When the first knocks
         * the switcher out, the second does not: the chosen Pokemon still
         * comes in, with no recall, and the second's own Pursuit hits it. */
        chase_setup(b, 2301);
        chase_turn(b, go2, stay, chase0, chase0);
        int first = event_at(b, C3_GB_EVENT_MOVE, 2, 0), second = event_at(b, C3_GB_EVENT_MOVE, 3, 0);
        CHECK(first >= 0 && second > first && second < event_at(b, C3_GB_EVENT_SWITCH, 0, (unsigned)first));
        CHECK(lost_by(b, 0, 2) > 0 && lost_by(b, 0, 3) > 0 && uses_of(b, 2, 228) == 1 && uses_of(b, 3, 228) == 1);
        chase_setup(b, 2302);
        hero_at(b, 0)->hp = 20;
        chase_turn(b, go2, stay, chase0, chase0);
        int faint = event_at(b, C3_GB_EVENT_FAINT, 0, 0);
        CHECK(!hero_at(b, 0)->hp && faint >= 0 && b->events[faint + 1].kind == C3_GB_EVENT_SWITCH && goes(b->events[faint + 1].text));
        CHECK(b->active[0][0] == 2 && hero_at(b, 2)->hp < 999 && uses_of(b, 2, 228) == 1 && uses_of(b, 3, 228) == 1);
        CHECK(event_at(b, C3_GB_EVENT_MOVE, 3, 0) > faint && b->outcome == C3_GB_RUNNING);
    }
    {   /* The hit's own lines: a critical hit (rate 1/16 without Battle
         * Armor) and the effectiveness (Dark on a Psychic switcher). */
        unsigned crits = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            chase_setup(b, spread(k) + 2501);
            b->info.critical = 1; hero_at(b, 0)->ability = 0;
            chase_turn(b, go2, stay, chase0, rest_foe);
            unsigned c = count_text(b, "A critical hit!", -1);
            crits += c;
            CHECK(c ? 999u - hero_at(b, 0)->hp >= 64 : 999u - hero_at(b, 0)->hp <= 38);
        }
        CHECK(crits > 0 && crits < 20);
        uint8_t *dark = pack.bytes + 128 + MOVES * 56 + SPECIES * 284 + 17 * 44 + 8;
        p16(dark + 14 * 2, 0x41); p16(dark + 8 * 2, 0x42);   /* Dark: 2x on Psychic, 1/2 on Steel */
        chase_setup(b, 2502);
        hero_at(b, 0)->types[0] = hero_at(b, 0)->types[1] = 14;
        chase_turn(b, go2, stay, chase0, rest_foe);
        CHECK(count_text(b, "It's super effective!", -1) == 1 && 999u - hero_at(b, 0)->hp >= 64);
        chase_setup(b, 2503);
        hero_at(b, 0)->types[0] = hero_at(b, 0)->types[1] = 8;
        chase_turn(b, go2, stay, chase0, rest_foe);
        CHECK(count_text(b, "It's not very effective...", -1) == 1 && 999u - hero_at(b, 0)->hp <= 19);
        p16(dark + 14 * 2, 0x3f); p16(dark + 8 * 2, 0x3f);
    }
    {   /* The switcher's contact abilities answer the hit (Static, 1 in 3). */
        unsigned stuck = 0;
        for (uint32_t k = 0; k < 30; ++k) {
            chase_setup(b, spread(k) + 2401);
            hero_at(b, 0)->ability = 0x09;
            chase_turn(b, go2, stay, chase0, rest_foe);
            stuck += b->party[1][b->active[1][0]].status == C3_GB_PARALYSIS;
        }
        CHECK(stuck > 0 && stuck < 30);
    }

}
/* #120, ninth batch: Thief and Covet (effect 105; SetMoveEffect case 31,
 * script 0x8037958A). The hero's lead uses move 168 on the lone foe. */
static void t_loot(C3GeneralBattle *b) { b->info.hero_steals = 1; mark(b)->held_item = 205; strcpy(mark(b)->item_name, "MIRACLE SEED"); }
static void t_loot_unnamed(C3GeneralBattle *b) { t_loot(b); mark(b)->item_name[0] = 0; }
static void t_loot_last_hp(C3GeneralBattle *b) { t_loot(b); mark(b)->hp = 1; }
static void t_loot_full(C3GeneralBattle *b) { t_loot(b); lead(b)->held_item = 183; }
static void t_loot_enigma(C3GeneralBattle *b) { t_loot(b); mark(b)->held_item = 175; }
static void t_loot_ghost(C3GeneralBattle *b) { t_loot(b); mark(b)->types[1] = 7; }
static void t_loot_none(C3GeneralBattle *b) { b->info.hero_steals = 1; }
static void t_loot_dust(C3GeneralBattle *b) { t_loot(b); mark(b)->ability = 0x13; }
static void t_loot_sticky(C3GeneralBattle *b) { t_loot(b); mark(b)->ability = 0x3C; }
static void t_loot_sticky_full(C3GeneralBattle *b) { t_loot_full(b); mark(b)->ability = 0x3C; }
static void t_loot_sticky_none(C3GeneralBattle *b) { t_loot_none(b); mark(b)->ability = 0x3C; }
static void t_robbed(C3GeneralBattle *b) { b->info.hero_steals = 1; lead(b)->held_item = 205; strcpy(lead(b)->item_name, "MIRACLE SEED"); }
static void t_robbed_free(C3GeneralBattle *b) { t_robbed(b); b->info.hero_steals = 0; }
static void t_loot_cpu(C3GeneralBattle *b) { t_loot(b); b->info.cpu_side0 = 1; for (unsigned k = 1; k < 4; ++k) lead(b)->pp[k] = 0; }
static int text_at(const C3GeneralBattle *b, const char *s)
{
    for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, s)) return (int)i;
    return -1;
}
static void check_thief(C3GeneralBattle *b)
{
    typed_row(168, 105, 40, 17, 0, 100);
    pack.bytes[128 + 168 * 56 + 5] = 100;
    {   /* The kind's byte 0x13 reaches the battle. */
        uint8_t *k = pack.bytes + 128 + MOVES * 56 + SPECIES * 284 + 18 * 44 + 8 * 0x194 + 88 + 0x13;
        C3BattleEncounterInfo info;
        CHECK(c3_battle_pack_info(&pack, 0, &info) && !info.hero_steals);
        *k = 1; CHECK(c3_battle_pack_info(&pack, 0, &info) && info.hero_steals == 1); *k = 0;
    }
    {   /* The hit, then the item changes hands with its name; Shield Dust
         * does not stop it. */
        static const Prep preps[2] = {t_loot, t_loot_dust};
        for (unsigned i = 0; i < 2; ++i) {
            own_turn(b, 3001 + i, 168, 1, preps[i], idle);
            int hp = event_at(b, C3_GB_EVENT_HP, 2, 0), line = text_at(b, " stole ");
            CHECK(hp >= 0 && line > hp && !strcmp(b->events[line].text, "HERO stole Foe FOE's MIRACLE SEED!"));
            CHECK(lead(b)->held_item == 205 && !strcmp(lead(b)->item_name, "MIRACLE SEED"));
            CHECK(!mark(b)->held_item && !mark(b)->item_name[0] && count_text(b, " stole ", -1) == 1);
        }
        own_turn(b, 3003, 168, 1, t_loot_unnamed, idle);
        CHECK(text_at(b, "HERO stole Foe FOE's ITEM 205!") >= 0);
    }
    {   /* A Pokemon knocked out is robbed, before its faint is told. */
        own_turn(b, 3010, 168, 1, t_loot_last_hp, idle);
        int line = text_at(b, " stole "), faint = event_at(b, C3_GB_EVENT_FAINT, 2, 0);
        CHECK(line >= 0 && faint > line && lead(b)->held_item == 205);
    }
    {   /* Silent: a user that holds something, an Enigma Berry, no item. */
        own_turn(b, 3020, 168, 1, t_loot_full, idle);
        CHECK(lead(b)->held_item == 183 && mark(b)->held_item == 205 && count_text(b, " stole ", -1) == 0 && hp_lost(b, 2) > 0);
        own_turn(b, 3021, 168, 1, t_loot_enigma, idle);
        CHECK(!lead(b)->held_item && mark(b)->held_item == 175 && count_text(b, " stole ", -1) == 0);
        own_turn(b, 3022, 168, 1, t_loot_none, idle);
        CHECK(!lead(b)->held_item && count_text(b, " stole ", -1) == 0);
    }
    {   /* Sticky Hold keeps the item and says so, even when the user could
         * not take it; with no item there is nothing to say. */
        static const Prep preps[2] = {t_loot_sticky, t_loot_sticky_full};
        for (unsigned i = 0; i < 2; ++i) {
            own_turn(b, 3030 + i, 168, 1, preps[i], idle);
            CHECK(mark(b)->held_item == 205 && lead(b)->held_item == (i ? 183 : 0) && count_text(b, " stole ", -1) == 0);
            CHECK(count_text(b, "Foe FOE's Sticky Hold made ", 2) == 1 && count_text(b, " ineffective!", -1) == 1 && hp_lost(b, 2) > 0);
        }
        own_turn(b, 3032, 168, 1, t_loot_sticky_none, idle);
        CHECK(count_text(b, "Sticky Hold", -1) == 0);
    }
    {   /* Covet is the same effect, Normal type: a Ghost is not hit and
         * keeps its item. */
        typed_row(343, 105, 40, 0, 0, 100);
        own_turn(b, 3035, 343, 1, t_loot, idle);
        CHECK(lead(b)->held_item == 205 && !mark(b)->held_item && count_text(b, " stole ", -1) == 1);
        own_turn(b, 3035, 343, 1, t_loot_ghost, idle);
        CHECK(!lead(b)->held_item && mark(b)->held_item == 205 && count_text(b, " stole ", -1) == 0 && !lost_by(b, 2, 0));
        own_turn(b, 3036, 168, 1, t_loot_ghost, idle);
        CHECK(lead(b)->held_item == 205);
    }
    {   /* A miss steals nothing. */
        unsigned hits = 0;
        typed_row(168, 105, 40, 17, 0, 50);
        for (uint32_t k = 0; k < 30; ++k) {
            own_turn(b, spread(k) + 3040, 168, 1, t_loot, idle);
            unsigned hit = lost_by(b, 2, 0) > 0; hits += hit;
            CHECK((lead(b)->held_item == 205) == hit && (mark(b)->held_item == 0) == hit);
        }
        CHECK(hits > 3 && hits < 27);
        typed_row(168, 105, 40, 17, 0, 100);
    }
    {   /* Where the kind keeps it for the hero, a foe's is a plain hit, and
         * so is a CPU partner's side; elsewhere a foe steals too. */
        unsigned taken = 0, spared = 0;
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 3060, 1, 168, t_robbed, idle);
            spared += lost_by(b, 0, 2) > 0;
            CHECK(uses_of(b, 2, 168) == 1 && lead(b)->held_item == 205 && !mark(b)->held_item && count_text(b, " stole ", -1) == 0);
        }
        CHECK(spared > 0);
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 3060, 1, 168, t_robbed_free, idle);
            if (!lost_by(b, 0, 2)) continue;
            ++taken;
            CHECK(mark(b)->held_item == 205 && !lead(b)->held_item && text_at(b, "Foe FOE stole HERO's MIRACLE SEED!") >= 0);
        }
        CHECK(taken > 0);
        own_turn(b, 3090, 168, 1, t_loot_cpu, idle);
        CHECK(uses_of(b, 0, 168) == 1 && mark(b)->held_item == 205 && count_text(b, " stole ", -1) == 0);
    }
    {   /* One draw more than a plain hit of the same power and type. */
        own_turn(b, 3100, 168, 1, t_loot, idle);
        uint64_t with = b->rng.draws;
        typed_row(168, 0, 40, 17, 0, 100);
        own_turn(b, 3100, 168, 1, t_loot, idle);
        CHECK(with == b->rng.draws + 1 && mark(b)->held_item == 205);
    }
}

/* #120, tenth batch: Mud Sport (201), Water Sport (210), fn_802149B8, and
 * Charge (174), WS_JUUDEN. Their halving is in fn_80232110, on the power;
 * Charge's x2 and Helping Hand's x15/10 are in fightSeqDamageCalc, on the
 * damage. Move 85 is Electric and 53 Fire (x2 on the foe). */
static void s_mud(C3GeneralBattle *b) { lead(b)->mud_sport = 1; }
static void s_water(C3GeneralBattle *b) { lead(b)->water_sport = 1; }
static void s_mud_ally(C3GeneralBattle *b) { partner(b)->mud_sport = 1; }
static void s_mud_foe(C3GeneralBattle *b) { mark(b)->mud_sport = 1; }
static void s_mud_both(C3GeneralBattle *b) { s_mud(b); s_mud_foe(b); }
static void s_mud_down(C3GeneralBattle *b) { s_mud_ally(b); partner(b)->hp = 0; }
static void s_blaze(C3GeneralBattle *b) { s_water(b); lead(b)->ability = 0x42; lead(b)->hp = 1; lead(b)->stats[5] = 999; }
static void s_sun(C3GeneralBattle *b) { b->weather = 1; b->weather_turns = 5; }
static void s_sun_water(C3GeneralBattle *b) { s_sun(b); s_water(b); }
static void s_charged(C3GeneralBattle *b) { lead(b)->charged = 2; }
static void s_charged1(C3GeneralBattle *b) { lead(b)->charged = 1; }
static void s_charged_mud(C3GeneralBattle *b) { s_charged(b); s_mud(b); }
static void s_charged_foe(C3GeneralBattle *b) { mark(b)->charged = 2; }
static void s_all_three(C3GeneralBattle *b) { s_mud(b); s_water(b); s_charged(b); }
/* The range `move` hits for over 80 seeds; hi is the top roll. */
static void sport_range(C3GeneralBattle *b, uint16_t move, Prep prep, unsigned *lo, unsigned *hi)
{
    *lo = 999; *hi = 0;
    for (uint32_t k = 0; k < 80; ++k) {
        own_turn(b, spread(k) + 4000, move, 1, prep, idle);
        unsigned v = first_damage(b);
        if (v < *lo) *lo = v;
        if (v > *hi) *hi = v;
    }
}
static void check_sports(C3GeneralBattle *b)
{
    unsigned lo, hi;
    CHECK(c3_general_effect_modelled(201) && c3_general_effect_modelled(210) && c3_general_effect_modelled(174) && c3_general_effect_modelled(105));
    typed_row(300, 201, 0, 4, 5, 100);
    typed_row(346, 210, 0, 11, 5, 100);
    typed_row(268, 174, 0, 13, 5, 100);
    typed_row(85, 0, 40, 13, 0, 100);
    typed_row(53, 0, 40, 10, 0, 100);
    typed_row(89, 0, 40, 4, 0, 100);
    {   /* The lines and flags; again on the same user it fails, PP spent. */
        static const struct { uint16_t move; const char *line; } sports[2] = {
            {300, "Electricity's power was weakened!"}, {346, "Fire's power was weakened!"}};
        for (unsigned i = 0; i < 2; ++i) {
            own_turn(b, 4500 + i, sports[i].move, 1, NULL, idle);
            CHECK(count_text(b, sports[i].line, 0) == 1 && lead(b)->mud_sport == !i && lead(b)->water_sport == i);
            unsigned pp = lead(b)->pp[0];
            vol_again(b, 0);
            CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "weakened!", -1) == 0 && lead(b)->pp[0] == pp - 1);
            CHECK(lead(b)->mud_sport == !i && lead(b)->water_sport == i);
        }
        /* The other sport, or another Pokemon's, does not stop it. */
        own_turn(b, 4502, 346, 1, s_mud, idle);
        CHECK(lead(b)->mud_sport && lead(b)->water_sport && count_text(b, "But it failed!", 0) == 0);
        own_turn(b, 4503, 300, 1, s_mud_ally, idle);
        CHECK(lead(b)->mud_sport && count_text(b, "Electricity's power was weakened!", 0) == 1);
        own_turn(b, 4504, 300, 1, s_mud_foe, idle);
        CHECK(lead(b)->mud_sport && count_text(b, "But it failed!", 0) == 0);
    }
    {   /* Electric 40: 17 + 2 = 19 (16..19); halved 8 + 2 = 10 (8..10),
         * whichever side the user is on and however many there are; not
         * once it is down. Only its own type. */
        static const struct { uint16_t move; Prep prep; unsigned lo, hi; } cases[] = {
            {85, NULL, 16, 19}, {85, s_mud, 8, 10}, {85, s_mud_ally, 8, 10}, {85, s_mud_foe, 8, 10},
            {85, s_mud_both, 8, 10}, {85, s_mud_down, 16, 19}, {85, s_water, 16, 19}, {89, s_mud, 16, 19},
            {53, NULL, 32, 38}, {53, s_water, 17, 20}, {53, s_mud, 32, 38},
            /* Charge: x2 after the +2, Electric only, the user's only. */
            {85, s_charged, 32, 38}, {85, s_charged1, 32, 38}, {85, s_charged_mud, 17, 20},
            {89, s_charged, 16, 19}, {85, s_charged_foe, 16, 19}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            sport_range(b, cases[i].move, cases[i].prep, &lo, &hi);
            if (lo != cases[i].lo || hi != cases[i].hi) fprintf(stderr, "sport case %u: %u..%u\n", i, lo, hi);
            CHECK(lo == cases[i].lo && hi == cases[i].hi);
        }
    }
    {   /* Water Sport comes before Blaze: 95 -> 47 -> 70, 30 + 2, x2 = 64
         * (the other way round 71 gives 66). */
        typed_row(53, 0, 95, 10, 0, 100);
        sport_range(b, 53, s_blaze, &lo, &hi);
        CHECK(hi == 64);
        typed_row(53, 0, 40, 10, 0, 100);
    }
    {   /* Helping Hand multiplies the damage: 55 gives 24 + 2 = 26, 39 (on
         * the power 82 would give 38). */
        typed_row(85, 0, 55, 13, 0, 100);
        sport_range(b, 85, p_helper, &lo, &hi);
        CHECK(hi == 39);
        typed_row(85, 0, 40, 13, 0, 100);
    }
    {   /* The least damage of 1 before the +2 is for physical moves. */
        typed_row(85, 0, 1, 13, 0, 100); typed_row(89, 0, 1, 4, 0, 100);
        sport_range(b, 85, NULL, &lo, &hi); CHECK(lo == 1 && hi == 2);
        sport_range(b, 89, NULL, &lo, &hi); CHECK(lo == 2 && hi == 3);
        typed_row(85, 0, 40, 13, 0, 100); typed_row(89, 0, 40, 4, 0, 100);
    }
    {   /* Weather Ball is Fire in the sun, so Water Sport halves it:
         * 100 -> 50, 22 * 1.5 + 2 = 35, x2 = 70. */
        typed_row(311, 203, 50, 0, 0, 100);
        sport_range(b, 311, s_sun, &lo, &hi); CHECK(hi == 136);
        sport_range(b, 311, s_sun_water, &lo, &hi); CHECK(hi == 70);
    }
    {   /* Charge: this turn and the next, not used up by attacking; used
         * again it starts over. */
        own_turn(b, 4600, 268, 1, NULL, idle);
        CHECK(count_text(b, "HERO began charging\npower!", 0) == 1 && lead(b)->charged == 1);
        lead(b)->moves[1] = 85;
        vol_again(b, 1);
        CHECK(first_damage(b) >= 32 && !lead(b)->charged);
        vol_again(b, 1);
        CHECK(first_damage(b) >= 16 && first_damage(b) <= 19);
        own_turn(b, 4601, 268, 1, s_charged1, idle);
        CHECK(count_text(b, "But it failed!", 0) == 0 && lead(b)->charged == 1);
        own_turn(b, 4602, 85, 1, s_charged, idle);
        CHECK(lead(b)->charged == 1);
    }
    {   /* Haze leaves all three; leaving the field ends them. */
        typed_row(114, 25, 0, 15, 7, 100);
        own_turn(b, 4610, 114, 1, s_all_three, idle);
        CHECK(lead(b)->mud_sport && lead(b)->water_sport && lead(b)->charged == 1);
        const unsigned sp[4] = {90, 1, 2, 3};
        setup(b, 4611, sp, 3); foes_use(b, 1); s_all_three(b);
        unsigned was = b->active[0][0];
        C3GeneralCommand c[2] = {{1, 2, 0}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error) && b->active[0][0] == 2);
        CHECK(!b->party[0][was].mud_sport && !b->party[0][was].water_sport && !b->party[0][was].charged);
    }
    {   /* No random draw of their own: as many as a move that only fails. */
        own_turn(b, 4620, 300, 1, NULL, idle);
        uint64_t used = b->rng.draws;
        own_turn(b, 4620, 300, 1, s_mud, idle);
        CHECK(used == b->rng.draws);
        /* The link hash sees each of them. */
        uint32_t h = c3_general_battle_hash(b);
        C3GeneralMon *m = lead(b);
        m->mud_sport ^= 1; CHECK(c3_general_battle_hash(b) != h); m->mud_sport ^= 1;
        m->water_sport ^= 1; CHECK(c3_general_battle_hash(b) != h); m->water_sport ^= 1;
        m->charged ^= 1; CHECK(c3_general_battle_hash(b) != h); m->charged ^= 1;
        CHECK(c3_general_battle_hash(b) == h);
    }
}

/* #120, eleventh batch: Bide (26), Destiny Bond (98), Rage (81), both sides
 * out at once, recoil told before the target's faint. Move 150 does nothing. */
static uint16_t d_store; static uint8_t d_count, d_by;
static void d_biding(C3GeneralBattle *b) { p_alone(b); C3GeneralMon *m = lead(b); m->bide = 1; m->bide_count = d_count; m->bide_damage = d_store; m->bide_by = d_by; }
static void d_biding_pair(C3GeneralBattle *b) { d_biding(b); partner(b)->hp = 999; }
static void d_bide_flinch(C3GeneralBattle *b) { d_biding(b); lead(b)->flinch = 1; }
static void d_bide_disabled(C3GeneralBattle *b) { d_biding(b); lead(b)->disabled_move = 117; lead(b)->disable_turns = 3; }
static void d_bide_taunt(C3GeneralBattle *b) { d_biding(b); lead(b)->taunt = 2; }
static void d_bide_confused(C3GeneralBattle *b) { d_biding(b); lead(b)->confusion = 5; }
static void d_bide_ghost(C3GeneralBattle *b) { d_biding(b); p_ghost_foe(b); }
static void d_bide_evade(C3GeneralBattle *b) { d_biding(b); mark(b)->stages[6] = 6; }
static void d_bide_crit(C3GeneralBattle *b) { d_biding(b); b->info.critical = 1; }
static void d_poisoned(C3GeneralBattle *b) { p_alone(b); lead(b)->status = C3_GB_POISON; }
static void d_last_hp(C3GeneralBattle *b) { p_alone(b); lead(b)->hp = 1; }
static void d_last_hp_draws(C3GeneralBattle *b) { d_last_hp(b); b->info.draws = 1; }
static void d_last_hp_pair(C3GeneralBattle *b) { lead(b)->hp = 1; }
static void d_last_hp_poison(C3GeneralBattle *b) { d_last_hp_pair(b); lead(b)->status = C3_GB_POISON; }
static void d_bonded(C3GeneralBattle *b) { d_last_hp_pair(b); lead(b)->bond = 1; }
static void d_bonded_slow(C3GeneralBattle *b) { d_bonded(b); lead(b)->stats[5] = 0; }
static void d_bonded_asleep(C3GeneralBattle *b) { d_bonded(b); lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 4; }
static void d_boosted(C3GeneralBattle *b) { d_last_hp_pair(b); lead(b)->stats[5] = 0; mark(b)->stages[0] = 2; }
static void d_boosted_bond(C3GeneralBattle *b) { d_boosted(b); lead(b)->bond = 1; }
static void d_bonded_frail(C3GeneralBattle *b) { d_bonded_slow(b); mark(b)->hp = 1; }
static void d_foe_bonded(C3GeneralBattle *b) { mark(b)->bond = 1; mark(b)->hp = 1; }
static void d_foe_bonded_high(C3GeneralBattle *b)
{ d_foe_bonded(b); b->info.friendship = 1; b->party[0][0].friendship = 70; b->party[1][1].level = 100; }
static void d_rage(C3GeneralBattle *b) { p_alone(b); lead(b)->rage = 1; }
static void d_rage_slow(C3GeneralBattle *b) { d_rage(b); lead(b)->stats[5] = 0; }
static void d_rage_top(C3GeneralBattle *b) { d_rage(b); lead(b)->stages[0] = 6; }
static void d_rage_poison(C3GeneralBattle *b) { d_rage(b); lead(b)->status = C3_GB_POISON; }
static void d_foe_one(C3GeneralBattle *b) { p_alone(b); mark(b)->hp = 1; }
static void check_bide(C3GeneralBattle *b)
{
    typed_row(117, 26, 1, 0, 5, 100); pack.bytes[128 + 117 * 56 + 6] = pack.bytes[128 + 117 * 56 + 7] = 1;
    typed_row(150, 85, 0, 0, 5, 0);
    typed_row(1, 0, 40, 0, 0, 100);
    typed_row(182, 111, 0, 0, 5, 0); pack.bytes[128 + 182 * 56] = 3;   /* Protect, priority +3 */
    typed_row(79, 1, 0, 0, 0, 0);     /* a sure sleep move */
    CHECK(c3_general_effect_modelled(26) && c3_general_effect_modelled(98) && c3_general_effect_modelled(81));
    {   /* Use, store, release: one PP, no command, twice the foe's hits. */
        own_turn(b, 5000, 117, 1, p_alone, idle);
        unsigned one = lost_by(b, 0, 2);
        CHECK(uses_of(b, 0, 117) == 1 && lead(b)->bide == 1 && one > 0 && lead(b)->bide_damage == one && lead(b)->bide_by == 3 && lead(b)->pp[0] == 29);
        CHECK(hp_lost(b, 2) == 0);
        C3GeneralCommand away[2] = {{1, 5, 0}, {0, 1, 0}};   /* whatever is given */
        CHECK(c3_general_battle_turn(b, &pack, away, error));
        unsigned two = lost_by(b, 0, 2);
        CHECK(count_text(b, "HERO is storing energy!", 0) == 1 && two > 0 && lead(b)->bide_damage == one + two && uses_of(b, 0, 117) == 0);
        vol_again(b, 2);
        CHECK(count_text(b, "HERO unleashed energy!", 2) == 1 && uses_of(b, 0, 117) == 1 && first_damage(b) == 2 * (one + two));
        CHECK(!lead(b)->bide && !lead(b)->bide_damage && lead(b)->pp[0] == 29 && count_text(b, " used BIDE", -1) == 0 && count_text(b, "effective", -1) == 0);
        vol_again(b, 1);
        CHECK(uses_of(b, 0, 2) == 1);
    }
    {   /* Poison is not stored; the partner's hits are, and it is then the
         * one hit; nothing stored fails. */
        own_turn(b, 5010, 117, 1, d_poisoned, idle);
        CHECK((int)lead(b)->bide_damage == (int)b->events[first_hp_index(b, 0)].damage && lost_by(b, 0, 2) == lead(b)->bide_damage + 124u);
        own_turn(b, 5011, 117, 150, NULL, idle);
        CHECK(lead(b)->bide_by == 2 && lead(b)->bide_damage > 0);
        vol_again(b, 0); vol_again(b, 0);
        CHECK(count_text(b, "HERO unleashed energy!", 1) == 1 && lost_by(b, 1, 0) > 0 && hp_lost(b, 2) == 0);
        d_count = 1; d_store = 0; d_by = 0;
        own_turn(b, 5012, 117, 150, d_biding, idle);
        CHECK(count_text(b, "HERO unleashed energy!", 0) == 1 && count_text(b, "But it failed!", 0) == 1 && !lead(b)->bide);
        d_by = 3;   /* a hit of 0 */
        own_turn(b, 5012, 117, 150, d_biding, idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && hp_lost(b, 2) == 0);
    }
    {   /* The last hitter gone: a foe, with a partner beside it or alone. */
        d_store = 50; d_by = 4;
        own_turn(b, 5020, 117, 150, d_biding_pair, idle);
        CHECK(first_damage(b) == 100);
        d_by = 2;
        own_turn(b, 5021, 117, 150, d_biding, idle);
        CHECK(first_damage(b) == 100);
        d_by = 1;   /* itself, after a confusion hit */
        own_turn(b, 5022, 117, 150, d_biding, idle);
        CHECK(lead(b)->hp == 899 && hp_lost(b, 2) == 0);
    }
    {   /* Protect, a Ghost and a miss spend it; no critical hit. */
        d_by = 3;
        own_turn(b, 5030, 117, 182, d_biding, idle);
        CHECK(count_text(b, "Foe FOE protected itself!", 2) >= 1 && hp_lost(b, 2) == 0 && !lead(b)->bide);
        own_turn(b, 5031, 117, 150, d_bide_ghost, idle);
        CHECK(count_text(b, "It doesn't affect Foe FOE...", 2) == 1 && hp_lost(b, 2) == 0);
        unsigned miss = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            own_turn(b, spread(k) + 5040, 117, 150, d_bide_evade, idle);
            miss += count_text(b, "HERO's attack missed!", 2);
            CHECK(!lead(b)->bide);
            own_turn(b, spread(k) + 5040, 117, 150, d_bide_crit, idle);
            CHECK(first_damage(b) == 100);
        }
        CHECK(miss > 5 && miss < 40);
    }
    {   /* What ends it, and what does not. */
        d_count = 0; d_store = 50;
        own_turn(b, 5050, 117, 79, d_biding, idle); CHECK(lead(b)->status == C3_GB_SLEEP && !lead(b)->bide && !lead(b)->bide_damage);
        own_turn(b, 5051, 117, 150, d_bide_flinch, idle); CHECK(!lead(b)->bide && count_text(b, "energy", -1) == 0);
        own_turn(b, 5052, 117, 150, d_bide_disabled, idle); CHECK(!lead(b)->bide && count_text(b, " is disabled!", 0) == 1);
        own_turn(b, 5053, 117, 150, d_bide_taunt, idle); CHECK(lead(b)->bide == 1 && count_text(b, "is storing energy!", 0) == 1);
        unsigned self = 0;
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 5060, 117, 150, d_bide_confused, idle);
            unsigned hurt = count_text(b, "It hurt itself", 0); self += hurt;
            CHECK(lead(b)->bide == 1 && lead(b)->bide_count == (hurt ? 0 : 1));
            CHECK(hurt ? lead(b)->bide_by == 1 && lead(b)->bide_damage == 50 + 999 - lead(b)->hp : lead(b)->bide_damage == 50);
        }
        CHECK(self > 3 && self < 17);
        d_store = 0x7FF0;
        own_turn(b, 5080, 117, 1, d_biding, idle); CHECK(lead(b)->bide_damage == 0x7FFF);
    }
    {   /* The link view turns the position over; the hash sees each field. */
        static C3GeneralBattle m; const unsigned sp[4] = {90, 1, 2, 3};
        setup(b, 5090, sp, 2); d_store = 50; d_by = 3; d_biding(b); lead(b)->bide = 1;
        c3_general_battle_mirror(b, &m);
        CHECK(m.party[1][b->active[0][0]].bide_by == 1);
        uint32_t h = c3_general_battle_hash(b); C3GeneralMon *l = lead(b);
        ++l->bide; CHECK(c3_general_battle_hash(b) != h); --l->bide;
        ++l->bide_count; CHECK(c3_general_battle_hash(b) != h); --l->bide_count;
        ++l->bide_by; CHECK(c3_general_battle_hash(b) != h); --l->bide_by;
        ++l->bide_damage; CHECK(c3_general_battle_hash(b) != h); --l->bide_damage;
        ++l->bond; CHECK(c3_general_battle_hash(b) != h); --l->bond;
        ++l->rage; CHECK(c3_general_battle_hash(b) != h); --l->rage;
        CHECK(c3_general_battle_hash(b) == h);
    }
}
static int taken(const C3GeneralBattle *b) { return text_at(b, "HERO took\nFoe FOE with it!"); }
static void check_bond(C3GeneralBattle *b)
{
    /* A fainted Pokemon has left its slot: the party entries are read. */
    typed_row(194, 98, 0, 7, 5, 0);
    typed_row(36, 48, 40, 0, 0, 100);    /* a recoil hit */
    typed_row(153, 7, 100, 0, 0, 100);   /* Explosion at one target */
    typed_row(4, 0, 40, 0, 4, 100);      /* both foes */
    {   /* The hit, the line, the foe's faint, the user's. With both sides
         * out the hero has lost, unless the kind has draws. */
        own_turn(b, 5100, 194, 1, d_last_hp, idle);
        CHECK(count_text(b, "HERO is trying to take its\nfoe with it!", 0) == 1);
        int line = taken(b), foe = event_at(b, C3_GB_EVENT_FAINT, 2, 0), own = event_at(b, C3_GB_EVENT_FAINT, 0, 0);
        CHECK(line >= 0 && foe > line && own > foe && !b->party[1][0].hp && !b->party[0][0].hp);
        CHECK(b->outcome == C3_GB_LOST && count_text(b, "whited out!", -1) == 1);
        own_turn(b, 5100, 194, 1, d_last_hp_draws, idle);
        CHECK(taken(b) >= 0 && b->outcome == C3_GB_DRAW);
        C3BattleEncounterInfo info; uint8_t *k = pack.bytes + pack.entries_at + 88 + 7;
        CHECK(c3_battle_pack_info(&pack, 0, &info) && !info.draws);
        *k = 1; CHECK(c3_battle_pack_info(&pack, 0, &info) && info.draws == 1); *k = 0;
    }
    {   /* Only a foe's move: not the partner's, not poison. */
        own_turn(b, 5110, 194, 150, d_last_hp_pair, idle);
        CHECK(!b->party[0][0].hp && b->party[0][1].hp && b->party[1][0].hp && count_text(b, " took\n", -1) == 0);
        const C3GeneralCommand away = {0, 1, 2};
        own_turn(b, 5111, 194, 150, d_last_hp_poison, away);
        CHECK(!b->party[0][0].hp && b->party[1][0].hp && count_text(b, " took\n", -1) == 0);
    }
    {   /* It holds until the user acts, even if only to sleep. */
        const C3GeneralCommand away = {0, 1, 2};
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 5120, 2, 1, d_bonded_slow, away);
            CHECK((b->party[0][0].hp == 0) == (taken(b) >= 0) && b->party[0][0].bond == (b->party[0][0].hp != 0 && uses_of(b, 0, 2) == 0));
            own_turn(b, spread(k) + 5120, 2, 1, d_bonded, away);
            CHECK(taken(b) < 0 && b->party[1][0].hp);
            own_turn(b, spread(k) + 5120, 2, 1, d_bonded_asleep, away);
            CHECK(taken(b) < 0 && !b->party[0][0].bond);
        }
    }
    {   /* A spread move goes on to its other target, as strong as before. */
        const C3GeneralCommand away = {0, 1, 2};
        own_turn(b, 5140, 2, 4, d_boosted, away);
        unsigned plain = lost_by(b, 1, 2);
        CHECK(!b->party[0][0].hp && b->party[1][0].hp && plain > 0);
        own_turn(b, 5140, 2, 4, d_boosted_bond, away);
        CHECK(taken(b) >= 0 && !b->party[1][0].hp && lost_by(b, 1, 2) == plain && !b->party[1][0].stages[0]);
        CHECK(event_at(b, C3_GB_EVENT_FAINT, 2, 0) > 0 && event_at(b, C3_GB_EVENT_FAINT, 2, (unsigned)event_at(b, C3_GB_EVENT_FAINT, 2, 0) + 1) < 0);
    }
    {   /* Recoil comes before the target's faint: a foe it kills is not
         * taken as well; Explosion's user is down already. */
        const C3GeneralCommand away = {0, 1, 2};
        unsigned seen = 0;
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 5150, 2, 36, d_bonded_frail, away);
            if (b->party[0][0].hp) continue;
            ++seen;
            int recoil = text_at(b, "Foe FOE is hit with recoil!"), own = event_at(b, C3_GB_EVENT_FAINT, 0, 0);
            CHECK(recoil >= 0 && own > recoil && !b->party[1][0].hp && taken(b) < 0);
        }
        CHECK(seen > 3);
        seen = 0;
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 5170, 2, 153, d_bonded_slow, away);
            if (b->party[0][0].hp) continue;
            ++seen; CHECK(taken(b) < 0 && !b->party[1][0].hp);
        }
        CHECK(seen > 3);
    }
    {   /* The hero's Pokemon taken so gets no experience. */
        const C3GeneralCommand away = {0, 1, 0};
        own_turn(b, 5190, 1, 150, d_foe_bonded_high, away);
        CHECK(b->party[0][0].friendship == 65);   /* and loses friendship to the higher level */
        own_turn(b, 5190, 1, 150, d_foe_bonded, away);
        CHECK(text_at(b, "Foe FOE took\nHERO with it!") >= 0 && !b->party[0][0].hp && !b->party[1][0].hp);
        CHECK(b->party[0][0].exp == 125000u && b->party[0][1].exp > 125000u);
    }
    {   /* A switch, or a ball, ends it first. */
        chase_setup(b, 5200); b->party[0][0].bond = 1; b->party[0][0].hp = 1;
        C3GeneralCommand go = {1, 2, 0}, hit = {0, 0, 0}, rest = {0, 1, 0};
        chase_turn(b, go, rest, hit, rest);
        CHECK(uses_of(b, 2, 228) == 1 && count_text(b, " took\n", -1) == 0 && count_text(b, "HERO fainted!", 0) == 1);
        const unsigned sp[4] = {90, 1, 2, 3};
        setup(b, 5201, sp, 2); foes_use(b, 150); b->party[1][b->active[1][1]].hp = 0;
        b->snag = 1; b->balls[4] = 5; b->party[1][0].shadow = 1; b->party[0][0].bond = 1;
        C3GeneralCommand c[2] = {{2, 4, 2}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error) && !b->party[0][0].bond);
    }
}
static unsigned builds(const C3GeneralBattle *b) { return count_text(b, "HERO's RAGE is building!", 0); }
static void check_rage(C3GeneralBattle *b)
{
    typed_row(99, 81, 20, 0, 0, 100);
    typed_row(3, 44, 10, 0, 0, 100);     /* a double hit */
    {   /* A plain hit, then +1 for the foe's; chosen again it holds. */
        own_turn(b, 5300, 99, 1, p_alone, idle);
        CHECK(hp_lost(b, 2) > 0 && b->party[0][0].rage && builds(b) == 1 && b->party[0][0].stages[0] == 1);
        CHECK(text_at(b, "RAGE is building!") > event_at(b, C3_GB_EVENT_HP, 0, 0));
        own_turn(b, 5301, 99, 1, d_rage_slow, idle);
        CHECK(builds(b) == 1 && b->party[0][0].rage);
        own_turn(b, 5302, 2, 1, d_rage_slow, idle);
        CHECK(builds(b) == 0 && !b->party[0][0].rage && !b->party[0][0].stages[0]);
    }
    {   /* Each strike of two; silent at +6; not from the partner, poison or
         * a knock-out. */
        own_turn(b, 5310, 99, 3, p_alone, idle); CHECK(builds(b) == 2 && b->party[0][0].stages[0] == 2);
        own_turn(b, 5311, 99, 1, d_rage_top, idle); CHECK(builds(b) == 0 && b->party[0][0].stages[0] == 6);
        own_turn(b, 5312, 99, 150, NULL, idle); CHECK(lost_by(b, 0, 1) > 0 && builds(b) == 0);
        own_turn(b, 5313, 99, 150, d_rage_poison, idle); CHECK(hp_lost(b, 0) > 0 && builds(b) == 0);
        own_turn(b, 5314, 99, 1, d_last_hp, idle); CHECK(!b->party[0][0].hp && builds(b) == 0 && !b->party[0][0].rage);
    }
    {   /* Set when the hit check passes, a Ghost's too; a miss neither sets
         * nor ends it. */
        own_turn(b, 5320, 99, 150, p_foe_ghost_alone, idle);
        CHECK(b->party[0][0].rage && hp_lost(b, 2) == 0);
        typed_row(99, 81, 20, 0, 0, 50);
        unsigned miss = 0;
        for (uint32_t k = 0; k < 30; ++k) {
            own_turn(b, spread(k) + 5330, 99, 150, p_alone, idle);
            CHECK(b->party[0][0].rage == (hp_lost(b, 2) > 0)); miss += !b->party[0][0].rage;
            own_turn(b, spread(k) + 5330, 99, 150, d_rage, idle);
            CHECK(b->party[0][0].rage);
        }
        CHECK(miss > 5 && miss < 25);
    }
    {   /* False Swipe never takes the last HP. */
        typed_row(206, 101, 40, 0, 0, 100);
        own_turn(b, 5370, 206, 150, d_foe_one, idle);
        CHECK(b->party[1][0].hp == 1 && b->outcome == C3_GB_RUNNING);
    }
}

/* #120, twelfth batch: Ingrain (181) and Mirror Move (9). Row byte 10 lets
 * Mirror Move copy a move; byte 11 is King's Rock's and does not. */
static void flagged_row(unsigned id, unsigned effect, unsigned power, unsigned type, unsigned range)
{
    typed_row(id, effect, power, type, range, 100);
    pack.bytes[128 + id * 56 + 10] = 1; pack.bytes[128 + id * 56 + 11] = 0;
}
static uint16_t m_last, m_from[2];
static void m_alone(C3GeneralBattle *b) { p_alone(b); lead(b)->mirror_move = m_last; lead(b)->mirror_from[0] = m_from[0]; lead(b)->mirror_from[1] = m_from[1]; }
static void m_stale(C3GeneralBattle *b) { p_alone(b); lead(b)->called_move = 1; }
static void m_pair(C3GeneralBattle *b) { m_alone(b); b->party[1][b->active[1][1]].hp = 999; }
static void m_ghost(C3GeneralBattle *b) { p_alone(b); lead(b)->types[0] = lead(b)->types[1] = 7; }
static void g_rooted(C3GeneralBattle *b) { p_alone(b); lead(b)->rooted = 1; lead(b)->hp = 500; }
static void g_rooted_most(C3GeneralBattle *b) { g_rooted(b); lead(b)->hp = 980; }
static void g_rooted_small(C3GeneralBattle *b) { g_rooted(b); lead(b)->max_hp = 10; lead(b)->hp = 5; }
static void g_rooted_ill(C3GeneralBattle *b) { g_rooted(b); lead(b)->status = C3_GB_POISON; }
static void g_rooted_rain(C3GeneralBattle *b) { g_rooted(b); lead(b)->ability = 0x2C; b->weather = 2; b->weather_turns = 5; }
static void g_foe_rooted(C3GeneralBattle *b) { p_reserves(b); mark(b)->rooted = 1; lead(b)->stages[5] = -6; }
static void g_foe_rooted_cups(C3GeneralBattle *b) { g_foe_rooted(b); mark(b)->ability = 0x15; }
static void g_rooted_dying(C3GeneralBattle *b) { p_alone(b); lead(b)->rooted = 1; lead(b)->hp = 1; lead(b)->mirror_move = lead(b)->mirror_from[0] = 1; }
static void check_ingrain(C3GeneralBattle *b)
{
    typed_row(275, 181, 0, 12, 5, 100);
    typed_row(150, 85, 0, 0, 5, 0);
    typed_row(1, 0, 40, 0, 0, 100);
    typed_row(201, 28, 0, 0, 0, 100);
    CHECK(c3_general_effect_modelled(181) && c3_general_effect_modelled(9));
    {   /* Once; the command to switch is refused from then on. */
        own_turn(b, 5400, 275, 150, p_alone, idle);
        CHECK(count_text(b, "HERO planted its roots!", 0) == 1 && lead(b)->rooted == 1 && lead(b)->pp[0] == 29);
        CHECK(c3_general_battle_trapped(b, 0) && count_text(b, "nutrients", -1) == 0);
        vol_again(b, 0);
        CHECK(count_text(b, "But it failed!", 0) == 1 && lead(b)->rooted == 1 && lead(b)->pp[0] == 28);
        const unsigned sp[4] = {90, 1, 2, 3};
        setup(b, 5401, sp, 3);
        C3GeneralCommand away = {1, 2, 0};
        CHECK(c3_general_battle_command_valid(b, &pack, 0, away));
        lead(b)->rooted = 1;
        CHECK(!c3_general_battle_command_valid(b, &pack, 0, away) && c3_general_battle_command_valid(b, &pack, 1, away));
    }
    {   /* max HP/16 at the end of the turn, at least 1, up to the maximum,
         * the bar before the text, before Rain Dish and poison. */
        own_turn(b, 5410, 150, 150, g_rooted, idle);
        int text = text_at(b, "HERO absorbed nutrients\nwith its roots!");
        CHECK(lead(b)->hp == 562 && text > 0 && b->events[text - 1].kind == C3_GB_EVENT_HP && b->events[text - 1].hp[0] == 562);
        own_turn(b, 5411, 150, 150, g_rooted_most, idle); CHECK(lead(b)->hp == 999);
        own_turn(b, 5412, 150, 150, g_rooted_small, idle); CHECK(lead(b)->hp == 6);
        own_turn(b, 5413, 150, 150, g_rooted_ill, idle);
        CHECK(lead(b)->hp == 562 - 124 && text_at(b, "nutrients") < text_at(b, "is hurt by its poison!"));
        own_turn(b, 5414, 150, 150, g_rooted_rain, idle);
        CHECK(lead(b)->hp == 624 && text_at(b, "nutrients") < text_at(b, "Rain Dish restored"));
    }
    for (uint32_t k = 0; k < 10; ++k) {   /* Roar: after Suction Cups, before accuracy */
        own_turn(b, spread(k) + 5420, 201, 150, g_foe_rooted, idle);
        CHECK(count_text(b, "Foe FOE anchored itself with\nits roots!", 2) == 1 && count_text(b, "dragged", -1) == 0);
        own_turn(b, spread(k) + 5420, 201, 150, g_foe_rooted_cups, idle);
        CHECK(count_text(b, "anchors itself with", 2) == 1 && count_text(b, "its roots", -1) == 0);
    }
    own_turn(b, 5440, 150, 1, g_rooted_dying, idle);
    CHECK(!b->party[0][0].hp && !b->party[0][0].rooted && !b->party[0][0].mirror_move && !b->party[0][0].mirror_from[0]);
}
/* What a status move leaves for Mirror Move: kept when it counts as a hit,
 * stopped by an ability or already so included; not when it failed. */
static void k_floor(C3GeneralBattle *b) { mark(b)->stages[0] = -6; }
static void k_floor_mist(C3GeneralBattle *b) { k_floor(b); b->mist[1] = 5; }
static void k_floor_clear(C3GeneralBattle *b) { k_floor(b); mark(b)->ability = 0x1D; }
static void k_floor_smoke(C3GeneralBattle *b) { k_floor(b); mark(b)->ability = 0x49; }
static void k_floor_cutter(C3GeneralBattle *b) { k_floor(b); mark(b)->ability = 0x34; }
static void k_floor_keen(C3GeneralBattle *b) { k_floor(b); mark(b)->ability = 0x33; }
static void k_blind_keen(C3GeneralBattle *b) { mark(b)->stages[5] = -6; mark(b)->ability = 0x33; }
static void k_blind_cutter(C3GeneralBattle *b) { mark(b)->stages[5] = -6; mark(b)->ability = 0x34; }
static void k_near(C3GeneralBattle *b) { mark(b)->stages[0] = -5; }
static void k_floor_defense(C3GeneralBattle *b) { mark(b)->stages[1] = -6; }
static void k_poisoned(C3GeneralBattle *b) { mark(b)->status = C3_GB_POISON; }
static void k_burnt(C3GeneralBattle *b) { mark(b)->status = C3_GB_BURN; }
static void k_asleep(C3GeneralBattle *b) { mark(b)->status = C3_GB_SLEEP; mark(b)->status_turns = 3; }
static void k_paralyzed(C3GeneralBattle *b) { mark(b)->status = C3_GB_PARALYSIS; }
static void k_limber(C3GeneralBattle *b) { mark(b)->ability = 7; }
static void k_steel(C3GeneralBattle *b) { mark(b)->types[1] = 8; }
static void k_fire(C3GeneralBattle *b) { mark(b)->types[1] = 10; }
static void k_guard(C3GeneralBattle *b) { b->safeguard[1] = 5; }
static void k_confused(C3GeneralBattle *b) { mark(b)->confusion = 4; }
static void k_tempo(C3GeneralBattle *b) { mark(b)->ability = 0x14; }
static void k_trapped(C3GeneralBattle *b) { mark(b)->trapped_by = 1; }
static void k_grass(C3GeneralBattle *b) { mark(b)->types[1] = 12; }
static void k_seeded(C3GeneralBattle *b) { mark(b)->seeded_by = 1; }
static void k_taunted(C3GeneralBattle *b) { mark(b)->taunt = 2; }
static void k_tormented(C3GeneralBattle *b) { mark(b)->tormented = 1; }
static void k_raged(C3GeneralBattle *b) { mark(b)->stages[0] = 6; }
static void k_raged_tempo(C3GeneralBattle *b) { k_raged(b); k_tempo(b); }
static void k_raged_confused(C3GeneralBattle *b) { k_raged(b); k_confused(b); }
static void k_drowsy(C3GeneralBattle *b) { mark(b)->yawn = 2; }
static void k_awake(C3GeneralBattle *b) { mark(b)->ability = 0x0F; }
static void k_cups(C3GeneralBattle *b) { p_reserves(b); mark(b)->ability = 0x15; }
static void k_roots(C3GeneralBattle *b) { p_reserves(b); mark(b)->rooted = 1; }
static void k_love(C3GeneralBattle *b) { lead(b)->gender = 0; mark(b)->gender = 1; }
static void k_same(C3GeneralBattle *b) { lead(b)->gender = mark(b)->gender = 0; }
static void k_oblivious(C3GeneralBattle *b) { k_love(b); mark(b)->ability = 0x0C; }
static void k_shield(C3GeneralBattle *b) { mark(b)->protect = 1; }
static void k_moved(C3GeneralBattle *b) { mark(b)->last_move = 150; }
static void k_unseen(C3GeneralBattle *b) { lead(b)->stages[5] = -6; mark(b)->stages[6] = 6; }
static void check_mirror_kept(C3GeneralBattle *b)
{
    static const struct { uint16_t id, effect; uint8_t type; Prep prep; uint8_t kept; } t[] = {
        {45, 18, 0, NULL, 1}, {45, 18, 0, k_near, 1}, {45, 18, 0, k_floor, 0}, {45, 18, 0, k_floor_mist, 1},
        {45, 18, 0, k_floor_clear, 1}, {45, 18, 0, k_floor_smoke, 1}, {45, 18, 0, k_floor_cutter, 1},
        {45, 18, 0, k_floor_keen, 0}, {45, 18, 0, k_floor_defense, 1},
        {28, 23, 0, NULL, 1}, {28, 23, 0, k_blind_keen, 1}, {28, 23, 0, k_blind_cutter, 0},
        {321, 205, 0, NULL, 1}, {321, 205, 0, k_floor, 0}, {321, 205, 0, k_floor_defense, 0}, {321, 205, 0, k_floor_mist, 1},
        {47, 1, 0, NULL, 1}, {47, 1, 0, k_asleep, 1}, {47, 1, 0, k_awake, 1}, {47, 1, 0, k_burnt, 0}, {47, 1, 0, k_guard, 0},
        {77, 66, 3, NULL, 1}, {77, 66, 3, k_poisoned, 1}, {77, 66, 3, k_steel, 0}, {77, 66, 3, k_burnt, 0},
        {86, 67, 13, NULL, 1}, {86, 67, 13, k_paralyzed, 1}, {86, 67, 13, k_limber, 1}, {86, 67, 13, k_burnt, 0}, {86, 67, 13, k_guard, 0}, {137, 67, 0, NULL, 1}, {137, 67, 0, p_ghost, 0},   /* Glare */
        {261, 167, 10, NULL, 1}, {261, 167, 10, k_burnt, 1}, {261, 167, 10, k_fire, 0},
        {109, 49, 7, NULL, 1}, {109, 49, 7, k_confused, 1}, {109, 49, 7, k_tempo, 1}, {109, 49, 7, k_guard, 0},
        {212, 106, 0, NULL, 1}, {212, 106, 0, k_trapped, 0},
        {73, 84, 12, NULL, 1}, {73, 84, 12, k_grass, 0}, {73, 84, 12, k_seeded, 0},
        {50, 86, 0, NULL, 0}, {227, 90, 0, NULL, 0},   /* nothing used yet */
        {50, 86, 0, k_moved, 1}, {227, 90, 0, k_moved, 1},
        {213, 120, 0, k_love, 1}, {213, 120, 0, k_same, 0}, {213, 120, 0, k_oblivious, 1},
        {259, 165, 17, NULL, 1}, {259, 165, 17, k_tormented, 0}, {269, 175, 17, NULL, 1}, {269, 175, 17, k_taunted, 0},
        {193, 113, 0, NULL, 1},
        {207, 118, 0, NULL, 1}, {207, 118, 0, k_raged, 0}, {207, 118, 0, k_guard, 0}, {207, 118, 0, k_tempo, 1}, {207, 118, 0, k_raged_tempo, 0}, {207, 118, 0, k_raged_confused, 0},
        {281, 187, 0, NULL, 1}, {281, 187, 0, k_drowsy, 0}, {281, 187, 0, k_awake, 1}, {281, 187, 0, k_guard, 0},
        {46, 28, 0, p_reserves, 1}, {46, 28, 0, NULL, 0}, {46, 28, 0, k_cups, 1}, {46, 28, 0, k_roots, 1},
        {45, 18, 0, k_shield, 0}, {86, 67, 13, k_shield, 0}, {77, 66, 3, k_shield, 0},
    };
    for (unsigned i = 0; i < sizeof t / sizeof *t; ++i) {
        flagged_row(t[i].id, t[i].effect, 0, t[i].type, 0);
        pack.bytes[128 + t[i].id * 56 + 7] = 1;
        own_turn(b, 5700 + i, t[i].id, 150, t[i].prep, idle);
        unsigned want = t[i].kept ? t[i].id : 0;
        if (mark(b)->mirror_move != want || mark(b)->mirror_from[0] != want)
            printf("mirror kept row %u: move %u left %u\n", i, t[i].id, mark(b)->mirror_move);
        CHECK(mark(b)->mirror_move == want && mark(b)->mirror_from[0] == want);
        pack.bytes[128 + t[i].id * 56 + 10] = 0; pack.bytes[128 + t[i].id * 56 + 11] = 1;
        own_turn(b, 5700 + i, t[i].id, 150, t[i].prep, idle);
        CHECK(!mark(b)->mirror_move && !mark(b)->mirror_from[0]);
    }
    /* A miss is not kept; the one dragged out keeps Roar, not the one gone. */
    flagged_row(45, 18, 0, 0, 0);
    unsigned missed = 0;
    for (uint32_t k = 0; k < 20; ++k) {
        own_turn(b, spread(k) + 5780, 45, 150, k_unseen, idle);
        unsigned miss = count_text(b, "attack missed!", -1) == 1; missed += miss;
        CHECK(mark(b)->mirror_move == (miss ? 0u : 45u));
    }
    CHECK(missed > 3);
    flagged_row(46, 28, 0, 0, 0);
    own_turn(b, 5790, 46, 150, p_reserves, idle);
    CHECK(b->active[1][0] != 0 && mark(b)->mirror_move == 46 && !b->party[1][0].mirror_move);
}
static void check_mirror_move(C3GeneralBattle *b)
{
    typed_row(119, 9, 0, 2, 1, 0);
    typed_row(182, 111, 0, 0, 5, 0); pack.bytes[128 + 182 * 56] = 3;   /* Protect */
    flagged_row(1, 0, 40, 0, 0); pack.bytes[128 + 56 + 7] = 1;   /* Protect stops it */
    flagged_row(2, 0, 40, 0, 0);
    flagged_row(4, 0, 40, 0, 4);
    flagged_row(19, 155, 40, 2, 0);      /* Fly */
    flagged_row(37, 27, 40, 0, 3);       /* Thrash */
    flagged_row(253, 159, 40, 0, 3);     /* Uproar */
    flagged_row(205, 117, 20, 5, 0);     /* Rollout */
    typed_row(117, 26, 1, 0, 5, 100);    /* Bide: only a call from elsewhere */
    flagged_row(165, 254, 50, 0, 0);     /* Struggle */
    flagged_row(321, 205, 0, 0, 0);      /* Tickle */
    typed_row(36, 0, 40, 0, 0, 100);     /* not copyable: King's Rock's byte alone */
    pack.bytes[128 + 36 * 56 + 11] = 1;
    m_from[0] = m_from[1] = 0; m_last = 0;
    {   /* The foe's last move comes back, with its own attack string, a
         * draw for the lone foe and one PP of Mirror Move. */
        own_turn(b, 5500, 150, 1, p_alone, idle);
        CHECK(lead(b)->mirror_move == 1 && lead(b)->mirror_from[0] == 1 && !lead(b)->mirror_from[1]);
        lead(b)->moves[1] = 119;
        vol_again(b, 1);
        CHECK(uses_of(b, 0, 119) == 1 && uses_of(b, 0, 1) == 1 && lost_by(b, 2, 0) > 0);
        CHECK(lead(b)->pp[1] == 29 && lead(b)->last_move == 119 && !mark(b)->mirror_move);
        uint64_t plain, copied;
        own_turn(b, 5501, 1, 150, p_alone, idle); plain = b->rng.draws;
        m_last = 1; own_turn(b, 5501, 119, 150, m_alone, idle); copied = b->rng.draws;
        CHECK(copied == plain + 1);
        m_last = 0; m_from[0] = 1; own_turn(b, 5501, 119, 150, m_alone, idle);
        CHECK(uses_of(b, 0, 1) == 1 && b->rng.draws == plain + 2);
        m_from[0] = 0; own_turn(b, 5502, 119, 150, m_alone, idle);
        CHECK(count_text(b, "The MIRROR MOVE failed!", 0) == 1 && lead(b)->pp[0] == 29 && hp_lost(b, 2) == 0);
    }
    {   /* What is kept: a hit by a flagged move, the partner's too; not a
         * blocked or useless one, not another move, not a called one. */
        m_last = 2;
        own_turn(b, 5510, 150, 36, m_alone, idle); CHECK(hp_lost(b, 0) > 0 && lead(b)->mirror_move == 2 && !lead(b)->mirror_from[0]);
        own_turn(b, 5511, 182, 1, p_alone, idle); CHECK(!lead(b)->mirror_move);
        own_turn(b, 5512, 150, 1, m_ghost, idle); CHECK(hp_lost(b, 0) == 0 && !lead(b)->mirror_move);
        own_turn(b, 5513, 150, 321, p_alone, idle); CHECK(lead(b)->mirror_move == 321 && lead(b)->mirror_from[0] == 321);
        own_turn(b, 5514, 150, 150, NULL, idle); CHECK(lead(b)->mirror_move == 2 && !lead(b)->mirror_from[0] && !lead(b)->mirror_from[1]);
        own_turn(b, 5515, 1, 150, p_alone, idle); CHECK(mark(b)->mirror_move == 1 && mark(b)->mirror_from[0] == 1);
    }
    {   /* A foe leaves: the last record goes, whoever's it was, and that
         * foe's own; the other foe's is used. A partner's leaving is nothing. */
        const unsigned sp[4] = {90, 80, 2, 3};
        const C3GeneralCommand rest = {0, 0, 2}, kill = {0, 1, 2}, copy = {0, 1, 2};
        setup(b, 5520, sp, 2); foes_use(b, 150);
        lead(b)->moves[0] = 150; lead(b)->moves[1] = 119; partner(b)->status = C3_GB_POISON; partner(b)->hp = 1;
        lead(b)->mirror_move = 2; lead(b)->mirror_from[0] = 2; lead(b)->mirror_from[1] = 1;
        C3GeneralCommand c[2] = {rest, {0, 2, 0}};
        typed_row(3, 85, 0, 0, 5, 0);
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(!b->party[0][1].hp && lead(b)->mirror_move == 2 && lead(b)->mirror_from[0] == 2 && lead(b)->mirror_from[1] == 1);
        setup(b, 5521, sp, 2); foes_use(b, 150);
        lead(b)->moves[0] = 150; lead(b)->moves[1] = 119; mark(b)->hp = 1;
        lead(b)->mirror_move = 2; lead(b)->mirror_from[0] = 2; lead(b)->mirror_from[1] = 1;
        c[0] = rest; c[1] = kill;
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(!b->party[1][0].hp && !lead(b)->mirror_move && !lead(b)->mirror_from[0] && lead(b)->mirror_from[1] == 1);
        c[0] = copy; c[1].slot = 2;
        CHECK(c3_general_battle_turn(b, &pack, c, error) && uses_of(b, 0, 1) == 1 && lost_by(b, 3, 0) > 0);
    }
    {   /* A one-target move goes at either foe, whatever was chosen; a move
         * at both foes hits both; one of the two foes' records is drawn. */
        unsigned at2 = 0, at3 = 0, one = 0, two = 0;
        for (uint32_t k = 0; k < 30; ++k) {
            m_last = 1; m_from[0] = m_from[1] = 0;
            own_turn(b, spread(k) + 5530, 119, 150, m_pair, idle);
            at2 += lost_by(b, 2, 0) > 0; at3 += lost_by(b, 3, 0) > 0;
            m_last = 4;
            own_turn(b, spread(k) + 5530, 119, 150, m_pair, idle);
            CHECK(lost_by(b, 2, 0) > 0 && lost_by(b, 3, 0) > 0);
            m_last = 0; m_from[0] = 1; m_from[1] = 2;
            own_turn(b, spread(k) + 5530, 119, 150, m_pair, idle);
            one += uses_of(b, 0, 1); two += uses_of(b, 0, 2);
        }
        CHECK(at2 + at3 == 30 && at2 > 5 && at3 > 5 && one + two == 30 && one > 5 && two > 5);
        m_from[0] = m_from[1] = 0;
    }
    {   /* A called two-turn move: the stored move strikes, no PP, past a
         * Taunt or Disable on Mirror Move; its hit can be copied. */
        m_last = 19;
        own_turn(b, 5570, 119, 150, m_alone, idle);
        CHECK(count_text(b, "HERO flew up high!", 0) == 1 && lead(b)->charge == 1 && lead(b)->called_move == 19 && lead(b)->last_move == 119);
        lead(b)->taunt = 2; lead(b)->disabled_move = 119; lead(b)->disable_turns = 3;
        vol_again(b, 1);
        CHECK(uses_of(b, 0, 19) == 1 && uses_of(b, 0, 119) == 0 && hp_lost(b, 2) > 0 && lead(b)->pp[0] == 29);
        CHECK(lead(b)->last_move == 19 && mark(b)->mirror_move == 19 && !lead(b)->charge);
        own_turn(b, 5571, 19, 150, m_alone, idle);
        CHECK(lead(b)->charge == 1 && !lead(b)->called_move);   /* its own Fly */
        /* One left from an earlier lock is not used again. */
        own_turn(b, 5572, 2, 150, m_stale, idle); CHECK(uses_of(b, 0, 2) == 1 && uses_of(b, 0, 1) == 0);
        own_turn(b, 5573, 19, 150, m_stale, idle); CHECK(lead(b)->charge == 1 && !lead(b)->called_move);
        vol_again(b, 1); CHECK(uses_of(b, 0, 19) == 1);
    }
    {   /* The other locks. */
        static const uint16_t locks[3] = {37, 253, 205};
        for (unsigned i = 0; i < 3; ++i) {
            m_last = locks[i];
            own_turn(b, 5580 + i, 119, 150, m_alone, idle);
            CHECK(uses_of(b, 0, locks[i]) == 1 && lead(b)->rampage == 1 && lead(b)->called_move == locks[i]);
            vol_again(b, 1);
            CHECK(uses_of(b, 0, locks[i]) == 1 && uses_of(b, 0, 119) == 0 && hp_lost(b, 2) > 0 && lead(b)->pp[0] == 29);
        }
        m_last = 117;
        own_turn(b, 5590, 119, 1, m_alone, idle);
        CHECK(lead(b)->bide == 1 && lead(b)->called_move == 117 && uses_of(b, 0, 117) == 1);
        vol_again(b, 1); CHECK(count_text(b, "HERO is storing energy!", 0) == 1);
        vol_again(b, 1); CHECK(uses_of(b, 0, 117) == 1 && lost_by(b, 2, 0) > 0 && lead(b)->last_move == 117);
        d_count = 1; d_store = 0; d_by = 0;
        own_turn(b, 5591, 119, 150, d_biding, idle); lead(b)->called_move = 0;
        own_turn(b, 5592, 119, 150, m_alone, idle); vol_again(b, 1); vol_again(b, 1);
        CHECK(count_text(b, "But it failed!", 0) == 1 && lead(b)->last_move == 117);
        /* A random-foe move: one draw for the target, not two. */
        uint64_t near;
        m_last = 1; own_turn(b, 5595, 119, 150, m_pair, idle); near = b->rng.draws;
        flagged_row(5, 0, 40, 0, 3);
        m_last = 5; own_turn(b, 5595, 119, 150, m_pair, idle);
        CHECK(b->rng.draws == near && lost_by(b, 2, 0) + lost_by(b, 3, 0) > 0);
        m_last = 165; own_turn(b, 5596, 119, 150, m_alone, idle);
        CHECK(uses_of(b, 0, 165) == 1 && count_text(b, "HERO is hit with recoil!", 0) == 1);
    }
    {   uint32_t h = c3_general_battle_hash(b); C3GeneralMon *l = lead(b);
        ++l->mirror_move; CHECK(c3_general_battle_hash(b) != h); --l->mirror_move;
        ++l->mirror_from[0]; CHECK(c3_general_battle_hash(b) != h); --l->mirror_from[0];
        ++l->mirror_from[1]; CHECK(c3_general_battle_hash(b) != h); --l->mirror_from[1];
        ++l->called_move; CHECK(c3_general_battle_hash(b) != h); --l->called_move;
        ++l->rooted; CHECK(c3_general_battle_hash(b) != h); --l->rooted;
        CHECK(c3_general_battle_hash(b) == h);
    }
}

/* #120, thirteenth batch: Baton Pass (127, script 0x803775BE). The hero's
 * party is `n` strong, the lead at 90 speed passes; a lone foe acts after. */
static void bp_setup(C3GeneralBattle *b, uint32_t seed, unsigned n, uint16_t foe_move, int choose)
{
    const unsigned sp[4] = {90, 1, 20, 3};
    setup(b, seed, sp, n);
    lead(b)->moves[0] = 226; lead(b)->moves[1] = 150; partner(b)->moves[1] = 150;
    b->party[1][b->active[1][1]].hp = 0;
    foes_use(b, foe_move); b->choose_replace = (uint8_t)choose;
}
static void bp_turn(C3GeneralBattle *b)
{
    const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
    CHECK(c3_general_battle_turn(b, &pack, c, error));
}
static unsigned moved_by(const C3GeneralBattle *b, unsigned pos)
{
    unsigned n = 0;
    for (uint32_t i = 0; i < b->event_count; ++i) n += b->events[i].kind == C3_GB_EVENT_MOVE && b->events[i].actor == pos;
    return n;
}
static void check_baton_pass(C3GeneralBattle *b)
{
    static C3GeneralBattle a;
    static const C3GeneralTurnRun none;
    typed_row(226, 127, 0, 0, 5, 0);
    typed_row(150, 85, 0, 0, 5, 0);
    typed_row(1, 0, 40, 0, 0, 0);
    CHECK(c3_general_effect_modelled(127));
    {   /* What goes over and what does not. */
        bp_setup(b, 6000, 4, 150, 0);
        C3GeneralMon *o = lead(b);
        const int8_t st[7] = {3, -2, 1, -1, 2, -3, 1};
        memcpy(o->stages, st, sizeof st);
        o->focus_energy = 1; o->confusion = 0; o->trapped_by = 3; o->seeded_by = 3; o->rooted = 1; o->mud_sport = 1; o->water_sport = 1;
        o->curled = o->minimized = o->identified = o->flash_fire = o->tormented = 1; o->charged = 2; o->yawn = 2;
        o->rage = 0; o->mirror_move = 1; o->mirror_from[0] = 1; o->called_move = 1; o->bound_by = 3; o->bound_move = 1; o->bound_turns = 4; o->fury = 3;
        o->status = C3_GB_TOXIC; o->toxic_count = 5; o->encore_move = 226; o->encore_turns = 3; o->disabled_move = 4; o->disable_turns = 3;
        b->party[0][2].hp = 500;
        bp_turn(b);
        C3GeneralMon *n = &b->party[0][2]; o = &b->party[0][0];
        CHECK(b->active[0][0] == 2 && b->active[0][1] == 1 && !b->replace_pending && !b->passing);
        CHECK(!memcmp(n->stages, st, sizeof st) && n->focus_energy && n->trapped_by == 3 && n->seeded_by == 3 && n->rooted && n->mud_sport && n->water_sport);
        CHECK(!n->curled && !n->minimized && !n->identified && !n->flash_fire && !n->tormented && !n->charged && !n->yawn && !n->status && !n->toxic_count);
        CHECK(!n->mirror_move && !n->mirror_from[0] && !n->called_move && !n->bound_by && !n->bound_turns && !n->fury && !n->encore_turns && !n->disable_turns && !n->last_move);
        CHECK(!o->stages[0] && !o->focus_energy && !o->trapped_by && !o->seeded_by && !o->rooted && !o->mud_sport && !o->water_sport && !o->last_move);
        CHECK(o->pp[0] == 29 && o->status == C3_GB_TOXIC && !o->toxic_count && o->hp == 999);
        /* Its first end of turn: Ingrain 62 more, Leech Seed 124 less. */
        CHECK(count_text(b, "nutrients", 0) == 1 && n->hp == 500 + 62 - 124 && n->fresh == 1);
        CHECK(c3_general_battle_trapped(b, 0));
        /* No "ome back": a silent recall, then "Go". */
        int go = goes_at(b);
        CHECK(count_text(b, "ome back", -1) == 0 && go > 1 && b->events[go - 1].kind == C3_GB_EVENT_SWITCH && !b->events[go - 1].text[0]);
        CHECK(b->events[go - 1].mon[0] == 0 && b->events[go].mon[0] == 2 && b->events[go - 2].kind == C3_GB_EVENT_MOVE && b->events[go - 2].move == 226);
        CHECK(!c3_general_view_send_out(b, (uint32_t)go - 1, NULL, NULL) && c3_general_view_send_out(b, (uint32_t)go, NULL, NULL));
        bp_setup(b, 6001, 4, 150, 0); lead(b)->confusion = 4;
        for (uint32_t k = 0; k < 20 && b->active[0][0] == 0; ++k) { bp_setup(b, 6001 + k, 4, 150, 0); lead(b)->confusion = 4; bp_turn(b); }
        CHECK(b->active[0][0] == 2 && b->party[0][2].confusion == 3 && !b->party[0][0].confusion);
    }
    {   /* Only an empty bench fails it: no reserve, or a fainted one. */
        bp_setup(b, 6010, 2, 150, 1); bp_turn(b);
        CHECK(count_text(b, "But it failed!", 0) == 1 && !b->replace_pending && b->active[0][0] == 0 && lead(b)->pp[0] == 29 && lead(b)->last_move == 226);
        bp_setup(b, 6011, 3, 150, 1); b->party[0][2].hp = 0; bp_turn(b);
        CHECK(count_text(b, "But it failed!", 0) == 1 && !b->replace_pending && b->active[0][0] == 0);
    }
    {   /* The hero's choice: the turn stops at the move, before the foe and
         * the turn's end; the choice then plays the rest of it. */
        bp_setup(b, 6020, 4, 1, 1); lead(b)->rooted = 1; b->party[0][3].hp = 500;
        uint32_t turn = b->turn + 1;
        bp_turn(b);
        CHECK(b->replace_pending == 1 && b->passing && b->outcome == C3_GB_RUNNING && b->active[0][0] == 0 && b->turn == turn);
        CHECK(b->events[b->event_count - 1].kind == C3_GB_EVENT_MOVE && moved_by(b, 2) == 0 && moved_by(b, 1) == 0 && lead(b)->pp[0] == 29);
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        CHECK(!c3_general_battle_turn(b, &pack, c, error) && strstr(error, "send out"));
        CHECK(!c3_general_battle_can_replace(b, 0, 0, 255) && !c3_general_battle_can_replace(b, 0, 1, 255) && !c3_general_battle_can_replace(b, 1, 2, 255));
        CHECK(c3_general_battle_can_replace(b, 0, 2, 255) && c3_general_battle_can_replace(b, 0, 3, 255));
        const uint8_t self[2] = {0, 255}, pick[2] = {3, 255};
        CHECK(!c3_general_battle_replace(b, &pack, self, error) && b->passing && b->replace_pending == 1);
        CHECK(c3_general_battle_replace(b, &pack, pick, error));
        CHECK(!b->passing && !b->replace_pending && b->active[0][0] == 3 && b->turn == turn && !memcmp(&b->run, &none, sizeof none));
        CHECK(b->events[0].kind == C3_GB_EVENT_SWITCH && !b->events[0].text[0] && goes(b->events[1].text) && b->log_start_mon[0] == 0);
        CHECK(moved_by(b, 2) == 1 && moved_by(b, 1) == 1 && moved_by(b, 0) == 0);
        CHECK(lost_by(b, 0, 2) > 0 && b->party[0][0].hp == 999 && b->party[0][3].hp == 500 - lost_by(b, 0, 2) + 62);
        CHECK(!c3_general_battle_replace(b, &pack, pick, error));
        bp_turn(b); CHECK(b->turn == turn + 1);
    }
    for (uint32_t k = 0; k < 12; ++k) {   /* The automatic pick, chosen by hand, gives the same battle; whoever is faster. */
        const uint8_t pick[2] = {2, 255};
        bp_setup(&a, spread(k) + 6030, 4, 1, 0); bp_setup(b, spread(k) + 6030, 4, 1, 1);
        if (k & 1u) mark(&a)->stats[5] = mark(b)->stats[5] = 200;
        if (k & 2u) partner(&a)->stats[5] = partner(b)->stats[5] = 150;
        bp_turn(&a); bp_turn(b);
        unsigned foe = moved_by(b, 2), mate = moved_by(b, 1);
        CHECK(foe == (k & 1u) && mate == (k >> 1 & 1u) && b->passing);
        CHECK(c3_general_battle_replace(b, &pack, pick, error) && c3_general_battle_hash(b) == c3_general_battle_hash(&a));
        CHECK(foe + moved_by(b, 2) == 1 && mate + moved_by(b, 1) == 1 && b->active[0][0] == 2);
    }
    {   /* Both pass in one turn: the second may bring the first back. */
        const uint8_t one[2] = {2, 255}, two[2] = {255, 0};
        bp_setup(b, 6040, 4, 150, 1); partner(b)->moves[1] = 226; partner(b)->stats[5] = 80; lead(b)->stages[0] = 2; partner(b)->stages[1] = 1;
        bp_turn(b);
        CHECK(b->replace_pending == 1 && c3_general_battle_replace(b, &pack, one, error));
        CHECK(b->replace_pending == 2 && b->passing && b->active[0][0] == 2 && b->active[0][1] == 1 && moved_by(b, 2) == 0);
        CHECK(c3_general_battle_can_replace(b, 1, 0, 255) && c3_general_battle_can_replace(b, 1, 3, 255) && !c3_general_battle_can_replace(b, 1, 2, 255));
        CHECK(c3_general_battle_replace(b, &pack, two, error) && !b->replace_pending && !b->passing);
        CHECK(b->active[0][0] == 2 && b->active[0][1] == 0 && b->party[0][2].stages[0] == 2 && b->party[0][0].stages[1] == 1 && !b->party[0][0].stages[0]);
        CHECK(moved_by(b, 2) == 1);
    }
    {   /* The passer's own holds: Mean Look stays, Attract, a bind and the
         * foe's Mirror Move record end. An ordinary switch frees them all. */
        for (unsigned swap = 0; swap < 2; ++swap) {
            bp_setup(b, 6050, 4, 150, 0);
            mark(b)->trapped_by = 1; mark(b)->love = 1; mark(b)->bound_by = 1; mark(b)->bound_turns = 5; mark(b)->bound_move = 1; mark(b)->mirror_move = 1; mark(b)->seeded_by = 1;
            const C3GeneralCommand c[2] = {{(uint8_t)swap, (uint8_t)(swap ? 2 : 0), 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error) && b->active[0][0] == 2);
            CHECK(mark(b)->trapped_by == !swap && !mark(b)->love && !mark(b)->bound_by && !mark(b)->mirror_move && mark(b)->seeded_by == 1);
        }
        /* A reserve foe is never held by it. */
        bp_setup(b, 6051, 4, 150, 0); p_reserves(b); bp_turn(b);
        CHECK(!mark(b)->trapped_by && !b->party[1][2].trapped_by);
    }
    {   /* An ordinary switch starts bad poison's count again too. */
        bp_setup(b, 6055, 4, 150, 0); lead(b)->status = C3_GB_TOXIC; lead(b)->toxic_count = 6;
        const C3GeneralCommand c[2] = {{1, 2, 0}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error) && b->party[0][0].status == C3_GB_TOXIC && !b->party[0][0].toxic_count);
        bp_setup(b, 6056, 4, 150, 0); lead(b)->status = C3_GB_TOXIC; lead(b)->status_turns = 2; lead(b)->ability = 0x1E;
        bp_turn(b); CHECK(!b->party[0][0].status && !b->party[0][0].status_turns);
    }
    {   /* Pursuit does not catch it: an ordinary hit on the newcomer. */
        typed_row(228, 128, 40, 17, 0, 0);
        for (uint32_t k = 0; k < 12; ++k) {
            bp_setup(b, spread(k) + 6060, 4, 228, 0); partner(b)->hp = 0; bp_turn(b);
            CHECK(b->party[0][0].hp == 999 && b->party[0][2].hp >= 999 - 19 && b->party[0][2].hp <= 999 - 16);
            CHECK(event_at(b, C3_GB_EVENT_MOVE, 2, 0) > goes_at(b));
        }
    }
    {   /* The newcomer: its entry ability, its share of the experience, no
         * Speed Boost on the turn it comes in. */
        bp_setup(b, 6070, 4, 150, 0); b->party[0][2].ability = 0x16; bp_turn(b);
        CHECK(mark(b)->stages[0] == -1 && (b->party[1][b->active[1][0]].participated >> 2 & 1u));
        bp_setup(b, 6071, 4, 150, 0); b->party[0][2].ability = 0x03; lead(b)->stages[4] = 2; bp_turn(b);
        CHECK(b->party[0][2].stages[4] == 2);
        bp_turn(b); CHECK(b->party[0][2].stages[4] == 3);
    }
    {   /* The rest of the turn may end the battle, or need a replacement. */
        const uint8_t pick[2] = {2, 255}, next3[2] = {3, 255};
        bp_setup(b, 6080, 4, 150, 1); mark(b)->hp = 1; partner(b)->moves[1] = 1;
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 2}};
        CHECK(c3_general_battle_turn(b, &pack, c, error) && b->passing && c3_general_battle_replace(b, &pack, pick, error));
        CHECK(b->outcome == C3_GB_WON && count_text(b, "You defeated", -1) == 1 && !b->replace_pending);
        CHECK(b->party[0][2].exp > b->party[0][3].exp);   /* the newcomer shares in it */
        bp_setup(b, 6081, 4, 1, 1); b->party[0][2].hp = 1; bp_turn(b);
        for (uint32_t k = 0; k < 12; ++k) {
            bp_setup(b, spread(k) + 6081, 4, 1, 1); b->party[0][2].hp = 1; bp_turn(b);
            CHECK(c3_general_battle_replace(b, &pack, pick, error) && b->passing == (b->party[0][2].hp ? 0 : 2));
            if (!b->party[0][2].hp) break;
        }
        CHECK(!b->party[0][2].hp && b->replace_pending == 1 && b->passing == 2);
        CHECK(c3_general_battle_replace(b, &pack, next3, error) && b->active[0][0] == 3 && !b->replace_pending && !b->passing && moved_by(b, 0) == 0);
    }
    {   /* A foe passes at once, and nobody waits in a link battle or for a
         * computer trainer on the hero's side. */
        bp_setup(b, 6090, 4, 226, 1); p_reserves(b); b->party[1][1].hp = 999; b->party[1][1].moves[0] = 150; lead(b)->moves[0] = 150; mark(b)->stages[2] = 4;
        bp_turn(b);
        CHECK(b->active[1][0] == 2 && !b->replace_pending && b->party[1][2].stages[2] == 4 && b->events[text_at(b, "sent out")].mon[2] == 2);
        bp_setup(b, 6091, 4, 150, 1); b->link = 1;
        const C3GeneralCommand c[4] = {{0, 0, 2}, {0, 1, 0}, {0, 0, 0}, {0, 0, 0}};
        CHECK(c3_general_battle_turn_link(b, &pack, c, error) && b->active[0][0] == 2 && !b->replace_pending && !b->passing);
        bp_setup(b, 6092, 4, 150, 1); b->link = 1; b->owner_split = 1; b->owner[0][1] = b->owner[0][2] = 1;
        CHECK(c3_general_battle_turn_link(b, &pack, c, error) && b->active[0][0] == 3);
        bp_setup(b, 6093, 4, 150, 1); b->link = 1; b->owner_split = 1; b->owner[0][1] = b->owner[0][3] = 1;
        lead(b)->moves[0] = 150; partner(b)->moves[1] = 226;
        CHECK(c3_general_battle_turn_link(b, &pack, c, error) && b->active[0][0] == 0 && b->active[0][1] == 3);
    }
}

/* #120, fourteenth batch: Curse (109), Knock Off (188), Assist (180). Row
 * byte 14 lets Assist call a move. */
static void assist_row(unsigned id, unsigned effect, unsigned power, unsigned type, unsigned range)
{
    typed_row(id, effect, power, type, range, 0);
    pack.bytes[128 + id * 56 + 14] = 1;
}
static void u_ghost(C3GeneralBattle *b) { lead(b)->types[1] = 7; }
static void u_ghost_low(C3GeneralBattle *b) { u_ghost(b); lead(b)->hp = 499; }
static void u_ghost_above(C3GeneralBattle *b) { u_ghost(b); lead(b)->hp = 500; }
static void u_ghost_tiny(C3GeneralBattle *b) { u_ghost(b); lead(b)->max_hp = 1; lead(b)->hp = 1; }
static void u_ghost_cursed(C3GeneralBattle *b) { u_ghost(b); mark(b)->cursed = 1; }
static void u_ghost_hidden(C3GeneralBattle *b) { u_ghost(b); mark(b)->vanish = 1; }
static void u_ghost_shield(C3GeneralBattle *b) { u_ghost(b); k_shield(b); }
static void u_ghost_unseen(C3GeneralBattle *b) { u_ghost(b); k_unseen(b); }
static void u_slow(C3GeneralBattle *b) { lead(b)->stages[4] = -6; }
static void u_slow_strong(C3GeneralBattle *b) { u_slow(b); lead(b)->stages[0] = 6; }
static void u_slow_firm(C3GeneralBattle *b) { u_slow(b); lead(b)->stages[1] = 6; }
static void u_limits(C3GeneralBattle *b) { u_slow_strong(b); lead(b)->stages[1] = 6; }
static void u_quick_max(C3GeneralBattle *b) { lead(b)->stages[0] = lead(b)->stages[1] = 6; }
static void u_misty(C3GeneralBattle *b) { b->mist[0] = 5; lead(b)->ability = 0x1D; }
static void u_cursed(C3GeneralBattle *b) { mark(b)->cursed = 1; }
static void u_cursed_burnt(C3GeneralBattle *b) { u_cursed(b); mark(b)->status = C3_GB_BURN; mark(b)->bound_by = 1; mark(b)->bound_move = 1; mark(b)->bound_turns = 4; }
static void u_cursed_dying(C3GeneralBattle *b) { u_cursed_burnt(b); mark(b)->status = 0; mark(b)->hp = 249; }
static void u_cursed_tiny(C3GeneralBattle *b) { u_cursed(b); mark(b)->max_hp = 3; mark(b)->hp = 3; }
static void u_cursed_reserves(C3GeneralBattle *b) { p_reserves(b); u_cursed(b); mark(b)->knocked_off = 1; mark(b)->held_item = 200; }
static void check_curse(C3GeneralBattle *b)
{
    typed_row(174, 109, 0, 9, 0, 0);
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0);   /* the partner idles */
    typed_row(1, 0, 40, 0, 0, 0);
    typed_row(46, 28, 0, 0, 0, 100);
    typed_row(226, 127, 0, 0, 5, 0);
    CHECK(c3_general_effect_modelled(109) && c3_general_effect_modelled(188) && c3_general_effect_modelled(180));
    own_turn(b, 6100, 150, 150, NULL, idle);
    const uint64_t rest = b->rng.draws;
    {   /* Not a Ghost: Speed, Attack, Defense in that order, on itself,
         * no draw, past Mist and Clear Body. */
        for (unsigned k = 0; k < 2; ++k) {
            own_turn(b, 6100, 174, 150, k ? u_misty : NULL, idle);
            int s = text_at(b, "HERO's SPEED fell!"), a = text_at(b, "HERO's ATTACK rose!"), d = text_at(b, "HERO's DEFENSE rose!");
            CHECK(s > 0 && a > s && d > a && b->rng.draws == rest && lead(b)->pp[0] == 29);
            CHECK(lead(b)->stages[4] == -1 && lead(b)->stages[0] == 1 && lead(b)->stages[1] == 1 && !lead(b)->cursed && !mark(b)->cursed && lead(b)->hp == 999);
            int used = event_at(b, C3_GB_EVENT_MOVE, 0, 0);
            CHECK(used >= 0 && b->events[used].target == 0);
        }
        own_turn(b, 6101, 174, 150, u_slow, idle);
        CHECK(count_text(b, "SPEED won't go lower!", 0) == 1 && lead(b)->stages[0] == 1 && lead(b)->stages[1] == 1 && lead(b)->stages[4] == -6);
        own_turn(b, 6102, 174, 150, u_slow_strong, idle);
        CHECK(count_text(b, "ATTACK won't go higher!", 0) == 1 && lead(b)->stages[1] == 1);
        own_turn(b, 6102, 174, 150, u_slow_firm, idle);
        CHECK(count_text(b, "DEFENSE won't go higher!", 0) == 1 && lead(b)->stages[0] == 1 && count_text(b, "failed", -1) == 0);
        own_turn(b, 6103, 174, 150, u_quick_max, idle);
        CHECK(lead(b)->stages[4] == -1 && count_text(b, "won't go higher!", 0) == 2 && count_text(b, "failed", -1) == 0);
        own_turn(b, 6104, 174, 150, u_limits, idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "won't go", -1) == 0 && lead(b)->pp[0] == 29);
    }
    {   /* A Ghost: half its max HP, a quarter of the target's at the end of
         * the turn; no roll to hit, no draw, Protect does not stop it. */
        static const Prep preps[3] = {u_ghost, u_ghost_shield, u_ghost_unseen};
        for (unsigned k = 0; k < 3; ++k) {
            own_turn(b, 6100, 174, 150, preps[k], idle);
            int t = text_at(b, "HERO cut its own HP and\nlaid a CURSE on Foe FOE!"), e = text_at(b, "Foe FOE is afflicted by\nthe CURSE!");
            CHECK(t > 0 && b->events[t - 1].kind == C3_GB_EVENT_HP && b->events[t - 1].hp[0] == 500 && b->events[t].actor == 0 && b->events[t].target == 2);
            CHECK(e > t && b->events[e - 1].kind == C3_GB_EVENT_HP && b->events[e - 1].hp[2] == 999 - 249);
            CHECK(lead(b)->hp == 500 && mark(b)->hp == 999 - 249 && mark(b)->cursed == 1 && !lead(b)->cursed && b->rng.draws == rest);
            CHECK(!lead(b)->stages[0] && !lead(b)->stages[4] && lead(b)->pp[0] == 29);
        }
        vol_again(b, 1);
        CHECK(mark(b)->hp < 999 - 2 * 249 + 1 && count_text(b, "afflicted", 2) == 1);
        static const Prep fails[2] = {u_ghost_cursed, u_ghost_hidden};
        for (unsigned k = 0; k < 2; ++k) {
            own_turn(b, 6110 + k, 174, 150, fails[k], idle);
            CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "missed", -1) == 0 && lead(b)->hp == 999 && lead(b)->pp[0] == 29);
            CHECK(mark(b)->cursed == (k ? 0 : 1));
        }
        own_turn(b, 6115, 174, 150, u_ghost_above, idle);
        CHECK(lead(b)->hp == 1 && mark(b)->cursed);
        /* No HP check: the user faints and the curse lands. */
        own_turn(b, 6116, 174, 150, u_ghost_low, idle);
        int t = text_at(b, "laid a CURSE on"), f = text_at(b, "HERO fainted!");
        CHECK(!b->party[0][0].hp && t > 0 && f > t && count_text(b, "HERO fainted!", -1) == 1 && mark(b)->cursed && mark(b)->hp == 999 - 249);
        own_turn(b, 6117, 174, 150, u_ghost_tiny, idle);
        CHECK(!b->party[0][0].hp && mark(b)->cursed);
        /* Its first target is gone: the other foe. */
        const unsigned sp[4] = {90, 1, 2, 3};
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        setup(b, 6118, sp, 2); foes_use(b, 150); u_ghost(b);
        lead(b)->moves[0] = 174; b->party[1][0].hp = 0;
        CHECK(c3_general_battle_turn(b, &pack, c, error) && b->party[1][1].cursed && !b->party[1][0].cursed);
        /* With both there, the chosen one, every time. */
        for (uint32_t k = 0; k < 16; ++k) {
            const C3GeneralCommand at[2] = {{0, 0, (uint8_t)(2 + k % 2)}, {0, 1, 0}};
            setup(b, spread(k) + 6119, sp, 2); foes_use(b, 150); u_ghost(b); lead(b)->moves[0] = 174;
            CHECK(c3_general_battle_turn(b, &pack, at, error));
            CHECK(b->party[1][b->active[1][k % 2]].cursed == 1 && !b->party[1][b->active[1][1 - k % 2]].cursed);
        }
    }
    {   /* The end of the turn: after a burn, before a bind; at least 1; a
         * faint ends it for that Pokemon. */
        own_turn(b, 6120, 150, 150, u_cursed_burnt, idle);
        int burn = text_at(b, "hurt by its burn"), c = text_at(b, "afflicted by"), bind = text_at(b, "Foe FOE is hurt by ");
        for (int i = c; i >= 0 && i < (int)b->event_count; ++i) if (strstr(b->events[i].text, "Foe FOE is hurt by ")) { bind = i; break; }
        CHECK(burn > 0 && c > burn && bind > c && mark(b)->hp == 999 - 124 - 249 - 62);
        own_turn(b, 6121, 150, 150, u_cursed_dying, idle);
        CHECK(!b->party[1][0].hp && !b->party[1][0].cursed && count_text(b, "Foe FOE fainted!", -1) == 1 && count_text(b, "is hurt by", -1) == 0);
        CHECK(text_at(b, "afflicted by") < text_at(b, "Foe FOE fainted!"));
        own_turn(b, 6122, 150, 150, u_cursed_tiny, idle);
        CHECK(mark(b)->hp == 2);
    }
    {   /* It ends when the Pokemon leaves the field, but Baton Pass hands it
         * on; a knocked-off item stays with its Pokemon in both. */
        own_turn(b, 6130, 46, 150, u_cursed_reserves, idle);
        CHECK(b->active[1][0] != 0 && !b->party[1][0].cursed && b->party[1][0].knocked_off && b->party[1][0].held_item == 200);
        CHECK(!mark(b)->cursed && !mark(b)->knocked_off && count_text(b, "afflicted", -1) == 0);
        bp_setup(b, 6131, 3, 150, 0); lead(b)->cursed = 1; lead(b)->knocked_off = 1; lead(b)->held_item = 200;
        bp_turn(b);
        CHECK(b->active[0][0] == 2 && lead(b)->cursed == 1 && !b->party[0][0].cursed && lead(b)->hp == 999 - 249);
        CHECK(b->party[0][0].knocked_off && !lead(b)->knocked_off);
    }
    {   uint32_t h = c3_general_battle_hash(b); C3GeneralMon *l = lead(b);
        ++l->cursed; CHECK(c3_general_battle_hash(b) != h); --l->cursed;
        ++l->knocked_off; CHECK(c3_general_battle_hash(b) != h); --l->knocked_off;
        CHECK(c3_general_battle_hash(b) == h);
    }
}
static void n_item(C3GeneralBattle *b) { mark(b)->held_item = 200; strcpy(mark(b)->item_name, "LEFTOVERS"); }
static void n_unnamed(C3GeneralBattle *b) { mark(b)->held_item = 200; mark(b)->item_name[0] = 0; }
static void n_item_ko(C3GeneralBattle *b) { n_item(b); mark(b)->hp = 1; }
static void n_item_sticky(C3GeneralBattle *b) { n_item(b); mark(b)->ability = 0x3C; }
static void n_sticky(C3GeneralBattle *b) { mark(b)->ability = 0x3C; }
static void n_item_off(C3GeneralBattle *b) { n_item(b); mark(b)->knocked_off = 1; }
static void n_sticky_off(C3GeneralBattle *b) { n_item_off(b); mark(b)->ability = 0x3C; }
static void n_item_shield(C3GeneralBattle *b) { n_item(b); k_shield(b); }
static void n_mine(C3GeneralBattle *b) { p_alone(b); lead(b)->held_item = 200; strcpy(lead(b)->item_name, "LEFTOVERS"); b->info.hero_steals = 1; }
static void n_thief_off(C3GeneralBattle *b) { n_item(b); lead(b)->held_item = 201; lead(b)->knocked_off = 1; }
static void n_thief_story(C3GeneralBattle *b) { n_thief_off(b); b->info.hero_steals = 1; }
static void n_thief_sticky(C3GeneralBattle *b) { n_thief_story(b); mark(b)->ability = 0x3C; }
static void n_thief_off_sticky(C3GeneralBattle *b) { n_thief_off(b); mark(b)->ability = 0x3C; }
static unsigned first_mover(const C3GeneralBattle *b)
{
    for (uint32_t i = 0; i < b->event_count; ++i) if (b->events[i].kind == C3_GB_EVENT_MOVE) return b->events[i].actor;
    return 255;
}
static void check_knock_off(C3GeneralBattle *b)
{
    typed_row(282, 188, 20, 17, 0, 0); pack.bytes[128 + 282 * 56 + 5] = 100; pack.bytes[128 + 282 * 56 + 7] = 1;
    typed_row(283, 0, 20, 17, 0, 0);     /* the same hit without the effect */
    typed_row(168, 105, 40, 17, 0, 0);   /* Thief */
    typed_row(2, 85, 0, 0, 5, 0);
    static const struct { Prep prep; uint8_t off; const char *line; } t[] = {
        {n_item, 1, "HERO knocked off\nFoe FOE's LEFTOVERS!"}, {n_unnamed, 1, "HERO knocked off\nFoe FOE's ITEM 200!"},
        {NULL, 0, NULL}, {n_item_ko, 0, NULL}, {n_item_sticky, 0, "Foe FOE's Sticky Hold made"}, {n_sticky, 0, NULL},
        {n_item_off, 1, NULL}, {n_sticky_off, 1, NULL}};
    for (unsigned i = 0; i < sizeof t / sizeof *t; ++i) {
        own_turn(b, 6200, 283, 150, t[i].prep, idle);
        const uint64_t plain = b->rng.draws; const unsigned hit = hp_lost(b, 2);
        own_turn(b, 6200, 282, 150, t[i].prep, idle);
        const C3GeneralMon *m = &b->party[1][0];
        CHECK(m->knocked_off == t[i].off && count_text(b, "knocked off", -1) == (t[i].line && t[i].off));
        CHECK(!t[i].line || count_text(b, t[i].line, 2) == 1);
        CHECK(t[i].line || count_text(b, "Sticky", -1) == 0);
        CHECK(m->held_item == (t[i].prep && t[i].prep != n_sticky ? 200 : 0));
        /* One draw on every hit, whatever comes of it. */
        CHECK(b->rng.draws == plain + 1 && hp_lost(b, 2) == hit);
    }
    own_turn(b, 6200, 282, 150, n_item_ko, idle);
    CHECK(!b->party[1][0].hp && count_text(b, "Foe FOE fainted!", -1) == 1);
    own_turn(b, 6201, 282, 150, n_item_shield, idle);
    CHECK(!mark(b)->knocked_off && hp_lost(b, 2) == 0);
    /* A foe's, on the hero's item, where Thief would be a plain hit. */
    own_turn(b, 6202, 150, 282, n_mine, idle);
    CHECK(lead(b)->knocked_off == 1 && lead(b)->held_item == 200 && count_text(b, "Foe FOE knocked off\nHERO's LEFTOVERS!", 0) == 1);
    /* Nothing for a thief to take. */
    own_turn(b, 6203, 168, 150, n_item_off, idle);
    CHECK(count_text(b, "stole", -1) == 0 && mark(b)->held_item == 200 && !lead(b)->held_item);
    /* A thief whose own item is off: refused in the kinds that keep the item
     * for the hero, before Sticky Hold is asked; elsewhere it takes the item
     * for its own, which stays off. */
    static const Prep story[2] = {n_thief_story, n_thief_sticky};
    for (unsigned i = 0; i < 2; ++i) {
        own_turn(b, 6203, 168, 150, story[i], idle);
        CHECK(hp_lost(b, 2) > 0 && count_text(b, "stole", -1) == 0 && count_text(b, "Sticky", -1) == 0);
        CHECK(mark(b)->held_item == 200 && lead(b)->held_item == 201);
    }
    own_turn(b, 6203, 168, 150, n_thief_off, idle);
    CHECK(count_text(b, "HERO stole Foe FOE's LEFTOVERS!", 2) == 1 && !mark(b)->held_item && lead(b)->held_item == 200 && lead(b)->knocked_off == 1);
    own_turn(b, 6203, 168, 150, n_thief_off_sticky, idle);
    CHECK(count_text(b, "stole", -1) == 0 && count_text(b, "Sticky", -1) == 1 && lead(b)->held_item == 201);
    {   /* The items the battle reads are off: Macho Brace, Quick Claw, Amulet Coin. */
        const unsigned sp[4] = {90, 1, 60, 3};
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        for (unsigned off = 0; off < 2; ++off) {
            setup(b, 6210, sp, 2); foes_use(b, 150); lead(b)->moves[0] = 150; partner(b)->moves[1] = 150;
            lead(b)->held_item = 181; lead(b)->knocked_off = (uint8_t)off;
            CHECK(c3_general_battle_turn(b, &pack, c, error) && first_mover(b) == (off ? 0u : 2u));
            unsigned claw = 0;
            for (uint32_t k = 0; k < 60; ++k) {
                setup(b, spread(k) + 6211, sp, 2); foes_use(b, 150); lead(b)->moves[0] = 150; partner(b)->moves[1] = 150;
                mark(b)->held_item = 183; mark(b)->knocked_off = (uint8_t)off;
                CHECK(c3_general_battle_turn(b, &pack, c, error)); claw += first_mover(b) == 2;
            }
            CHECK(off ? claw == 0 : claw > 3);
            bp_setup(b, 6212, 3, 150, 0); b->party[0][2].held_item = 189; b->party[0][2].knocked_off = (uint8_t)off;
            bp_turn(b);
            CHECK(b->active[0][0] == 2 && b->okane_bai == (off ? 1 : 2));
        }
    }
}
static uint16_t s_pool[2];
static void s_team(C3GeneralBattle *b) { memset(partner(b)->moves, 0, sizeof partner(b)->moves); partner(b)->moves[0] = s_pool[0]; partner(b)->moves[1] = 150; partner(b)->moves[2] = s_pool[1]; }
static void s_team_spent(C3GeneralBattle *b) { s_team(b); memset(partner(b)->pp, 0, 4); partner(b)->pp[1] = 5; }
static void s_none(C3GeneralBattle *b) { s_team(b); p_alone(b); }
static void s_bench(C3GeneralBattle *b)
{
    s_none(b); b->party_count[0] = 4;
    for (unsigned i = 2; i < 4; ++i) { b->party[0][i] = b->party[0][0]; b->party[0][i].party_slot = (uint8_t)i; memset(b->party[0][i].moves, 0, 8); }
    b->party[0][2].moves[3] = 4; b->party[0][3].moves[0] = 1; b->party[0][3].hp = 0;
}
static void s_split(C3GeneralBattle *b) { s_team(b); b->owner_split = 1; b->owner[0][0] = 0; b->owner[0][1] = 1; }
static void s_ghost(C3GeneralBattle *b) { s_team(b); u_ghost(b); }
static void s_two(C3GeneralBattle *b) { s_team(b); b->party[1][b->active[1][1]].hp = 999; }
static void check_assist(C3GeneralBattle *b)
{
    uint8_t *terrain_byte = pack.bytes + 128 + MOVES * 56 + SPECIES * 284 + 18 * 44 + 8 * 0x194 + 64, saved = *terrain_byte;
    typed_row(274, 180, 0, 0, 1, 100);
    typed_row(150, 85, 0, 0, 5, 0);      /* not in the pool */
    assist_row(1, 0, 40, 0, 0); assist_row(2, 0, 40, 0, 0); assist_row(4, 0, 40, 0, 4);
    assist_row(174, 109, 0, 9, 0); assist_row(19, 155, 40, 2, 0); assist_row(226, 127, 0, 0, 5); assist_row(267, 173, 0, 0, 1);
    pack.bytes[128 + 2 * 56 + 10] = 1;   /* Mirror Move could copy it, had it been chosen */
    s_pool[0] = 2; s_pool[1] = 0;
    own_turn(b, 6300, 150, 150, s_team, idle); const uint64_t rest = b->rng.draws;
    own_turn(b, 6300, 2, 150, s_team, idle); const uint64_t hit = b->rng.draws;
    {   /* A team mate's move, one draw for it and one for its target. */
        own_turn(b, 6300, 274, 150, s_team, idle);
        int u = event_at(b, C3_GB_EVENT_MOVE, 0, 0);
        CHECK(u >= 0 && b->events[u].move == 274 && b->events[u + 1].kind == C3_GB_EVENT_MOVE && b->events[u + 1].move == 2 && b->events[u + 1].target == 2);
        CHECK(hp_lost(b, 2) > 0 && b->rng.draws == hit + 2 && lead(b)->pp[0] == 29 && partner(b)->pp[0] == 30);
        CHECK(lead(b)->last_move == 274 && !mark(b)->mirror_move && !lead(b)->called_move);
        /* PP does not count; the user's own moves and an excluded one are out. */
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 6301, 274, 150, s_team_spent, idle);
            CHECK(uses_of(b, 0, 2) == 1);
        }
        unsigned one = 0, four = 0, at2 = 0;
        s_pool[1] = 1;
        for (uint32_t k = 0; k < 40; ++k) {
            own_turn(b, spread(k) + 6302, 274, 150, s_two, idle);
            one += uses_of(b, 0, 1); four += uses_of(b, 0, 2); at2 += lost_by(b, 2, 0) > 0;
        }
        CHECK(one + four == 40 && one > 8 && four > 8 && at2 > 8 && at2 < 32);
        s_pool[1] = 0;
    }
    {   /* Nobody to ask: it fails, the PP is spent, nothing is drawn. */
        own_turn(b, 6300, 274, 150, s_none, idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && lead(b)->pp[0] == 29 && lead(b)->last_move == 274 && uses_of(b, 0, 274) == 1);
        s_pool[0] = 150;
        own_turn(b, 6300, 274, 150, s_team, idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && b->rng.draws == rest);
        s_pool[0] = 2;
        own_turn(b, 6303, 274, 150, s_split, idle);
        CHECK(count_text(b, "But it failed!", 0) == 1);
        /* The bench counts, its fainted do not. */
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k) + 6304, 274, 150, s_bench, idle);
            CHECK(uses_of(b, 0, 4) == 1);
        }
        own_turn(b, 6305, 150, 274, s_team, idle);   /* a foe asks its own side */
        CHECK(count_text(b, "But it failed!", 2) == 1);
    }
    {   /* Curse: the user, without a draw, unless it is a Ghost. */
        s_pool[0] = 174;
        own_turn(b, 6300, 274, 150, s_team, idle);
        int u = event_at(b, C3_GB_EVENT_MOVE, 0, 0);
        CHECK(b->events[u + 1].move == 174 && b->events[u + 1].target == 0 && b->rng.draws == rest + 1 && lead(b)->stages[0] == 1 && !mark(b)->cursed);
        own_turn(b, 6300, 274, 150, s_ghost, idle);
        CHECK(b->rng.draws == rest + 2 && mark(b)->cursed == 1 && lead(b)->hp == 500 && !lead(b)->stages[0]);
    }
    {   /* Fly locks as the called move; Nature Power calls on. */
        s_pool[0] = 19;
        own_turn(b, 6310, 274, 150, s_team, idle);
        CHECK(lead(b)->charge == 1 && lead(b)->called_move == 19 && lead(b)->last_move == 274);
        vol_again(b, 1);
        CHECK(uses_of(b, 0, 19) == 1 && uses_of(b, 0, 274) == 0 && hp_lost(b, 2) > 0 && lead(b)->pp[0] == 29 && !lead(b)->charge);
        s_pool[0] = 267; set_terrain(8); typed_row(129, 17, 60, 0, 4, 0);
        char *names = (char *)pack.bytes + pack.names_at + (pack.species + 267) * C3_GB_NAME, had[C3_GB_NAME];
        memcpy(had, names, sizeof had); strcpy(names, "NATURE POWER");   /* its own name, not Assist's */
        own_turn(b, 6311, 274, 150, s_team, idle);
        CHECK(uses_of(b, 0, 274) == 1 && uses_of(b, 0, 267) == 1 && uses_of(b, 0, 129) == 1 && count_text(b, "NATURE POWER turned into ", -1) == 1);
        CHECK(hp_lost(b, 2) > 0 && lead(b)->last_move == 274 && lead(b)->pp[0] == 29);
        *terrain_byte = saved; memcpy(names, had, sizeof had);
    }
    {   /* Baton Pass from Assist stops for the choice as its own does. */
        bp_setup(b, 6320, 3, 150, 1); lead(b)->moves[0] = 274; lead(b)->stages[2] = 2;
        memset(partner(b)->moves, 0, 8); partner(b)->moves[0] = 226; partner(b)->moves[1] = 150; memset(b->party[0][2].moves, 0, 8);
        bp_turn(b);
        CHECK(b->passing && b->replace_pending == 1);
        const uint8_t pick[2] = {2, 255};
        CHECK(c3_general_battle_replace(b, &pack, pick, error) && b->active[0][0] == 2 && lead(b)->stages[2] == 2 && !b->passing);
    }
}

/* #120, fifteenth batch: Spite (100), Role Play (178), Perish Song (114). */
static void v_chose(C3GeneralBattle *b, uint16_t id, uint8_t pp) { mark(b)->moves[1] = id; mark(b)->pp[1] = pp; mark(b)->last_move = id; mark(b)->recharge = 1; }
static void v_spent(C3GeneralBattle *b) { v_chose(b, 4, 20); }
static void v_two(C3GeneralBattle *b) { v_chose(b, 4, 2); }
static void v_one(C3GeneralBattle *b) { v_chose(b, 4, 1); }
static void v_none(C3GeneralBattle *b) { v_chose(b, 4, 20); mark(b)->last_move = 0; }
static void v_stopped(C3GeneralBattle *b) { v_chose(b, 4, 20); mark(b)->last_move = 0xFFFF; }
static void v_struggle(C3GeneralBattle *b) { v_chose(b, 4, 20); mark(b)->last_move = 165; }
static void v_rush(C3GeneralBattle *b) { v_chose(b, 0x164, 20); }
static void v_unread(C3GeneralBattle *b) { v_chose(b, 0x165, 20); }
static void v_lost(C3GeneralBattle *b) { v_chose(b, 4, 20); mark(b)->last_move = 5; }
static void v_hidden(C3GeneralBattle *b) { v_spent(b); mark(b)->vanish = 1; }
static void v_shield(C3GeneralBattle *b) { v_spent(b); k_shield(b); }
static void v_normal(C3GeneralBattle *b) { v_spent(b); mark(b)->types[0] = mark(b)->types[1] = 0; }
static void v_locked(C3GeneralBattle *b) { v_chose(b, 19, 2); mark(b)->charge = 2; mark(b)->charge_target = 0; mark(b)->rampage = 2; mark(b)->rampage_turns = 3; }
static void check_spite(C3GeneralBattle *b)
{
    flagged_row(180, 100, 0, 7, 0); pack.bytes[128 + 180 * 56 + 7] = 1; pack.bytes[128 + 180 * 56 + 4] = 100;
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0); typed_row(1, 0, 40, 0, 0, 0); typed_row(4, 0, 40, 0, 0, 0);
    CHECK(c3_general_effect_modelled(100) && c3_general_effect_modelled(114) && c3_general_effect_modelled(178));
    char *names = (char *)pack.bytes + pack.names_at + (pack.species + 4) * C3_GB_NAME, had[C3_GB_NAME];
    memcpy(had, names, sizeof had); snprintf(names, C3_GB_NAME, "COMET PUNCH");
    char mn[C3_GB_NAME], line[80]; c3_battle_pack_move_name(&pack, 4, mn);
    own_turn(b, 6400, 150, 150, v_spent, idle);
    const uint64_t rest = b->rng.draws;
    unsigned seen = 0;
    for (uint32_t k = 0; k < 60; ++k) {   /* 2..5, two draws: accuracy, the amount */
        own_turn(b, spread(k) + 6401, 150, 150, v_spent, idle);
        const uint64_t base = b->rng.draws;
        own_turn(b, spread(k) + 6401, 180, 150, k % 2 ? v_normal : v_spent, idle);
        unsigned off = 20u - mark(b)->pp[1];
        CHECK(off >= 2 && off <= 5 && b->rng.draws == base + 2 && lead(b)->pp[0] == 29); seen |= 1u << off;
        snprintf(line, sizeof line, "Reduced Foe FOE's\n%s by %u!", mn, off);
        CHECK(count_text(b, line, 2) == 1 && mark(b)->mirror_move == 180);
    }
    CHECK(seen == 0x3Cu);
    for (uint32_t k = 0; k < 12; ++k) {   /* no more than it has */
        own_turn(b, spread(k) + 6402, 180, 150, v_two, idle);
        snprintf(line, sizeof line, "%s by 2!", mn);
        CHECK(mark(b)->pp[1] == 0 && count_text(b, line, 2) == 1);
    }
    memcpy(names, had, sizeof had);
    static const Prep fails[] = {v_one, v_none, v_stopped, v_struggle, v_lost, v_rush, v_unread};
    for (unsigned i = 0; i < sizeof fails / sizeof *fails; ++i) {
        own_turn(b, 6400, 180, 150, fails[i], idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "Reduced", -1) == 0 && b->rng.draws == rest + 1);
        CHECK(mark(b)->pp[1] == (i ? 20 : 1) && !mark(b)->mirror_move && lead(b)->pp[0] == 29);
    }
    own_turn(b, 6403, 180, 150, v_shield, idle);
    CHECK(count_text(b, "protected itself!", 2) == 1 && mark(b)->pp[1] == 20);
    own_turn(b, 6403, 180, 150, v_hidden, idle);
    CHECK(count_text(b, "attack missed!", 2) == 1 && mark(b)->pp[1] == 20);
    unsigned missed = 0;
    pack.bytes[128 + 180 * 56 + 4] = 50;
    for (uint32_t k = 0; k < 40; ++k) {
        own_turn(b, spread(k) + 6404, 180, 150, v_spent, idle);
        unsigned m = count_text(b, "attack missed!", 2); missed += m;
        CHECK((mark(b)->pp[1] == 20) == (m == 1) && (mark(b)->mirror_move == 180) == !m);
    }
    CHECK(missed > 8 && missed < 32); pack.bytes[128 + 180 * 56 + 4] = 100;
    /* An emptied slot ends the lock on it. */
    const unsigned sp[4] = {90, 1, 2, 3};
    const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
    typed_row(19, 155, 40, 2, 0, 0);
    setup(b, 6405, sp, 2); lead(b)->moves[0] = 180; b->party[1][b->active[1][1]].hp = 0; foes_use(b, 150); v_locked(b);
    CHECK(c3_general_battle_turn(b, &pack, c, error) && !mark(b)->charge && !mark(b)->rampage && !mark(b)->rampage_turns && mark(b)->pp[1] == 0);
    setup(b, 6405, sp, 2); lead(b)->moves[0] = 180; b->party[1][b->active[1][1]].hp = 0; foes_use(b, 150); v_locked(b); mark(b)->recharge = 0; mark(b)->rampage = mark(b)->rampage_turns = 0;
    CHECK(c3_general_battle_turn(b, &pack, c, error));
    /* It had yet to act: its stored move is named, has no PP and fails. */
    CHECK(count_text(b, "But there was no PP left\nfor the move!", 2) == 1 && count_text(b, "Foe FOE used ", -1) == 1 && lead(b)->hp == lead(b)->max_hp);
    CHECK(!mark(b)->charge && !mark(b)->vanish && mark(b)->pp[1] == 0 && mark(b)->last_move == 0xFFFF);
    /* So does one just chosen; one PP kept back is spent as usual. */
    for (unsigned left = 0; left < 2; ++left) {
        setup(b, 6405, sp, 2); lead(b)->moves[0] = 180; b->party[1][b->active[1][1]].hp = 0; foes_use(b, 1);
        mark(b)->last_move = 1; mark(b)->pp[0] = left ? 6 : 2;
        lead(b)->hp = lead(b)->max_hp = partner(b)->hp = partner(b)->max_hp = 999;
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "But there was no PP left", 2) == !left && (lead(b)->hp + partner(b)->hp < 1998) == left);
        CHECK(count_text(b, "recoil", -1) == 0 && mark(b)->last_move == (left ? 1 : 0xFFFF));
        CHECK(left || mark(b)->pp[0] == 0);
    }
    /* A rampage (its turns cost no PP) ends with its slot's last PP and
     * goes on while there is any. */
    typed_row(37, 27, 40, 0, 3, 0);
    for (unsigned left = 0; left < 2; ++left) {
        setup(b, 6407, sp, 2); lead(b)->moves[0] = 180; b->party[1][b->active[1][1]].hp = 0; foes_use(b, 150);
        mark(b)->moves[1] = 37; mark(b)->pp[1] = left ? 20 : 2; mark(b)->last_move = 37; mark(b)->rampage = 2; mark(b)->rampage_turns = 3;
        CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(count_text(b, "But there was no PP left", 2) == !left && (mark(b)->rampage != 0) == left);
        CHECK((lead(b)->hp + partner(b)->hp < lead(b)->max_hp + partner(b)->max_hp) == left && (!left || mark(b)->pp[1] >= 15));
    }
    /* After Assist, it is Assist that pays. */
    typed_row(274, 180, 0, 0, 1, 0);
    own_turn(b, 6406, 150, 150, NULL, idle);
    mark(b)->moves[1] = 274; mark(b)->pp[1] = 20; mark(b)->moves[2] = 4; mark(b)->pp[2] = 20; mark(b)->last_move = 274; mark(b)->called_move = 4; mark(b)->recharge = 1;
    lead(b)->moves[0] = 180;
    CHECK(c3_general_battle_turn(b, &pack, c, error) && mark(b)->pp[1] < 19 && mark(b)->pp[2] == 20);
}
static void w_ability(C3GeneralBattle *b, unsigned mine, unsigned theirs) { lead(b)->ability = (uint8_t)mine; mark(b)->ability = (uint8_t)theirs; }
static void w_levitate(C3GeneralBattle *b) { w_ability(b, 0x41, 0x1A); }
static void w_shielded(C3GeneralBattle *b) { w_levitate(b); k_shield(b); }
static void w_unseen(C3GeneralBattle *b) { w_levitate(b); k_unseen(b); }
static void w_hidden(C3GeneralBattle *b) { w_levitate(b); mark(b)->vanish = 1; }
static void w_wonder(C3GeneralBattle *b) { w_ability(b, 0x41, 0x19); }
static void w_no_ability(C3GeneralBattle *b) { w_ability(b, 0x41, 0); }
static void w_scary(C3GeneralBattle *b) { w_ability(b, 0x41, 0x16); }
static void w_same(C3GeneralBattle *b) { w_ability(b, 0x1A, 0x1A); }
static void check_role_play(C3GeneralBattle *b)
{
    flagged_row(272, 178, 0, 14, 0); pack.bytes[128 + 272 * 56 + 4] = 100; pack.bytes[128 + 272 * 56 + 10] = 0;
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0); typed_row(226, 127, 0, 0, 5, 0);
    typed_row(89, 0, 40, 4, 0, 0); typed_row(1, 0, 40, 0, 0, 0);
    own_turn(b, 6500, 150, 150, w_levitate, idle);
    const uint64_t rest = b->rng.draws;
    static const Prep works[] = {w_levitate, w_shielded, w_unseen, w_same, w_scary};
    for (unsigned i = 0; i < sizeof works / sizeof *works; ++i) {   /* no roll, past Protect; the ability does not make its entrance */
        own_turn(b, 6500, 272, 150, works[i], idle);
        unsigned got = i == 4 ? 0x16u : 0x1Au;
        CHECK(lead(b)->ability == got && mark(b)->ability == got && b->rng.draws == rest && lead(b)->pp[0] == 29);
        CHECK(count_text(b, i == 4 ? "HERO copied\nFoe FOE's Intimidate!" : "HERO copied\nFoe FOE's Levitate!", 2) == 1);
        CHECK(!mark(b)->stages[0] && !mark(b)->mirror_move);
        CHECK(lead(b)->own_ability == (i == 3 ? 0x1Bu : 0x42u));
    }
    static const Prep fails[] = {w_hidden, w_wonder, w_no_ability};
    for (unsigned i = 0; i < 3; ++i) {
        own_turn(b, 6500, 272, 150, fails[i], idle);
        CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "missed", -1) == 0 && lead(b)->ability == 0x41 && !lead(b)->own_ability);
    }
    /* It works at once: a slower foe's Ground move misses; a second copy
     * still remembers the first ability. */
    own_turn(b, 6501, 272, 89, w_levitate, idle);
    CHECK(!lost_by(b, 0, 2));
    mark(b)->ability = 0x12; vol_again(b, 0);
    CHECK(lead(b)->ability == 0x12 && lead(b)->own_ability == 0x42);
    /* Cured by what it copied. */
    static const struct { uint8_t ability, status, love, confusion, cured; const char *line; } cures[] = {
        {0x11, C3_GB_POISON, 0, 0, 1, "HERO's Immunity\ncured its poison problem!"}, {0x11, C3_GB_TOXIC, 0, 0, 1, "Immunity\ncured its poison"},
        {0x07, C3_GB_PARALYSIS, 0, 0, 1, "Limber\ncured its paralysis"}, {0x29, C3_GB_BURN, 0, 0, 1, "Water Veil\ncured its burn"},
        {0x0C, 0, 3, 0, 1, "Oblivious\ncured its love"}, {0x14, 0, 0, 5, 1, "Own Tempo\ncured its confusion"},
        {0x11, C3_GB_BURN, 0, 0, 0, "cured"}, {0x07, C3_GB_BURN, 0, 0, 0, "cured"}, {0x29, C3_GB_POISON, 0, 0, 0, "cured"}, {0x14, C3_GB_POISON, 0, 0, 0, "cured"},
        {0x0C, C3_GB_POISON, 0, 0, 0, "cured"}, {0x1A, C3_GB_POISON, 3, 5, 0, "cured"}};
    for (unsigned i = 0; i < sizeof cures / sizeof *cures; ++i) {
        unsigned ran = 0;
        for (uint32_t k = 0; k < 40 && !ran; ++k) {   /* until paralysis, love and confusion let it move */
            own_turn(b, spread(k) + 6502, 150, 150, w_levitate, idle);
            C3GeneralMon *l = lead(b); l->moves[0] = 272; l->status = cures[i].status; l->love = cures[i].love; l->confusion = cures[i].confusion; mark(b)->ability = cures[i].ability;
            l->toxic_count = cures[i].status == C3_GB_TOXIC;
            const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error)); ran = count_text(b, " copied\n", 2);
        }
        CHECK(ran == 1 && count_text(b, cures[i].line, -1) == cures[i].cured);
        if (cures[i].cured) CHECK(!lead(b)->status && !lead(b)->love && !lead(b)->confusion && !lead(b)->toxic_count);
        else CHECK(lead(b)->status == cures[i].status && (!cures[i].love || (lead(b)->love && lead(b)->confusion)));
    }
    /* It ends when the Pokemon leaves, by Baton Pass, a switch or Roar;
     * Natural Cure counts while it is there. */
    for (unsigned natural = 0; natural < 3; ++natural) {
        bp_setup(b, 6510, 3, 150, 0);
        lead(b)->ability = natural == 1 ? 0x1E : 0x41; lead(b)->own_ability = natural == 1 ? 0x42 : 0x1F; lead(b)->status = C3_GB_BURN;
        if (natural == 2) { const C3GeneralCommand away[2] = {{1, 2, 0}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, away, error)); } else bp_turn(b);
        const C3GeneralMon *o = &b->party[0][0];
        CHECK(b->active[0][0] == 2 && o->ability == (natural == 1 ? 0x41 : 0x1E) && !o->own_ability && !lead(b)->own_ability);
        CHECK(o->status == (natural == 1 ? 0 : C3_GB_BURN));
    }
    {   /* A copied Rough Skin still hurts the one that felled its holder;
         * then the Pokemon has its own again when it is sent out. */
        typed_row(1, 0, 200, 0, 0, 0); pack.bytes[128 + 1 * 56 + 6] = 1;
        own_turn(b, 6520, 150, 150, NULL, idle);
        C3GeneralMon *l = lead(b); l->hp = 1; l->ability = 0x18; l->own_ability = 0x42; foes_use(b, 1); mark(b)->ability = 0x41; unsigned before = mark(b)->hp;
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        partner(b)->hp = partner(b)->max_hp = 999;
        for (uint32_t k = 0; k < 30 && b->party[0][0].hp; ++k) CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(!b->party[0][0].hp && mark(b)->hp < before);
        typed_row(1, 0, 40, 0, 0, 0);
    }
    {   /* Revived with the copy still on it, it is sent out as itself. */
        bp_setup(b, 6521, 3, 150, 0);
        b->party[0][2].ability = 0x1A; b->party[0][2].own_ability = 0x42;
        const C3GeneralCommand in[2] = {{1, 2, 0}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, in, error) && b->active[0][0] == 2 && lead(b)->ability == 0x41 && !lead(b)->own_ability);
    }
    {   uint32_t h = c3_general_battle_hash(b); C3GeneralMon *l = &b->party[0][0];
        ++l->ability; CHECK(c3_general_battle_hash(b) != h); --l->ability;
        ++l->own_ability; CHECK(c3_general_battle_hash(b) != h); --l->own_ability;
        ++l->perish; CHECK(c3_general_battle_hash(b) != h); --l->perish;
        CHECK(c3_general_battle_hash(b) == h);
    }
}
static void s_alone_foe(C3GeneralBattle *b) { (void)b; }
static void s_all(C3GeneralBattle *b) { b->party[1][b->active[1][1]].hp = 999; }
static void s_deaf_foe(C3GeneralBattle *b) { s_all(b); mark(b)->ability = 0x2B; }
static void s_deaf_gone(C3GeneralBattle *b) { b->party[1][b->active[1][1]].ability = 0x2B; }
static void s_order(C3GeneralBattle *b) { s_all(b); b->party[1][b->active[1][1]].stats[5] = 200; partner(b)->stats[5] = 40; mark(b)->stats[5] = 2; }
static void s_deaf_self(C3GeneralBattle *b) { s_all(b); lead(b)->ability = 0x2B; }
static void s_deaf_all(C3GeneralBattle *b) { for (unsigned s = 0; s < 2; ++s) for (unsigned i = 0; i < 2; ++i) b->party[s][i].ability = 0x2B; s_all(b); }
static void s_counting(C3GeneralBattle *b) { lead(b)->perish = 2; partner(b)->perish = 3; mark(b)->perish = 3; }
static void s_some(C3GeneralBattle *b) { s_counting(b); mark(b)->perish = 0; mark(b)->vanish = 1; }
static void check_perish(C3GeneralBattle *b)
{
    typed_row(195, 114, 0, 0, 5, 0); typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0); typed_row(1, 0, 40, 0, 0, 0);
    typed_row(46, 28, 0, 0, 0, 100);
    own_turn(b, 6600, 150, 150, s_all, idle);
    const uint64_t rest = b->rng.draws;
    own_turn(b, 6600, 195, 150, s_all, idle);
    CHECK(b->rng.draws == rest && lead(b)->pp[0] == 29 && count_text(b, "All affected POK\xC3\xA9MON will faint in\nthree turns!", 0) == 1);
    CHECK(count_text(b, "'s PERISH count fell\nto 3!", -1) == 4 && count_text(b, "PERISH", -1) == 4 && lead(b)->perish == 3 && partner(b)->perish == 3 && mark(b)->perish == 3);
    vol_again(b, 1); CHECK(count_text(b, "fell\nto 2!", -1) == 4);
    vol_again(b, 1); CHECK(count_text(b, "fell\nto 1!", -1) == 4 && lead(b)->hp == 999);
    vol_again(b, 1);
    {   /* The bar, the count, the faint, one Pokemon after the other; both
         * sides gone is the hero's loss, for a kind without draws. */
        int zero = text_at(b, "fell\nto 0!");
        CHECK(count_text(b, "fell\nto 0!", -1) == 4 && b->events[zero - 1].kind == C3_GB_EVENT_HP && b->events[zero + 1].kind == C3_GB_EVENT_FAINT);
        CHECK(b->events[zero].actor == b->events[zero + 1].actor && b->events[zero + 2].kind == C3_GB_EVENT_HP);
        CHECK(!b->party[0][0].hp && !b->party[0][1].hp && !b->party[1][0].hp && !b->party[1][1].hp && b->outcome == C3_GB_LOST);
    }
    for (unsigned draws = 0; draws < 2; ++draws) {
        own_turn(b, 6601, 150, 150, s_alone_foe, idle); b->info.draws = (uint8_t)draws;
        lead(b)->perish = partner(b)->perish = mark(b)->perish = 1; vol_again(b, 1);
        CHECK(b->outcome == (draws ? C3_GB_DRAW : C3_GB_LOST));
    }
    own_turn(b, 6602, 195, 150, s_deaf_foe, idle);
    CHECK(!mark(b)->perish && lead(b)->perish == 3 && count_text(b, "Foe FOE's Soundproof\nblocks ", 2) == 1 && count_text(b, "PERISH", -1) == 3);
    CHECK(text_at(b, "Soundproof") == text_at(b, "All affected") + 1);
    own_turn(b, 6602, 195, 150, s_deaf_gone, idle);   /* a fainted one says nothing */
    CHECK(count_text(b, "Soundproof", -1) == 0 && count_text(b, "PERISH count", -1) == 3);
    own_turn(b, 6602, 195, 150, s_order, idle);   /* the counts go by speed */
    {   static const uint8_t by[4] = {3, 0, 1, 2}; unsigned n = 0;
        for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, "PERISH count")) { CHECK(n < 4 && b->events[i].actor == by[n]); ++n; }
        CHECK(n == 4);
    }
    own_turn(b, 6602, 195, 150, s_deaf_self, idle);
    CHECK(!lead(b)->perish && mark(b)->perish == 3 && count_text(b, "HERO's Soundproof\nblocks ", 0) == 1);
    own_turn(b, 6602, 195, 150, s_deaf_all, idle);
    CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "Soundproof", -1) == 0 && count_text(b, "All affected", -1) == 0 && lead(b)->pp[0] == 29);
    own_turn(b, 6603, 195, 150, s_counting, idle);
    CHECK(count_text(b, "But it failed!", 0) == 1 && lead(b)->perish == 1 && partner(b)->perish == 2 && mark(b)->perish == 2);
    own_turn(b, 6603, 195, 150, s_some, idle);   /* the old counts go on; a hidden Pokemon hears it */
    CHECK(count_text(b, "All affected", 0) == 1 && lead(b)->perish == 1 && partner(b)->perish == 2 && mark(b)->perish == 3);
    {   /* After everything else of the turn's end; a Soundproof newcomer
         * that was passed the count keeps counting; a switch ends it. */
        bp_setup(b, 6610, 3, 150, 0); lead(b)->perish = 2; b->party[0][2].ability = 0x2B; b->party[0][2].status = C3_GB_BURN; mark(b)->status = C3_GB_BURN;
        bp_turn(b);
        CHECK(b->active[0][0] == 2 && lead(b)->perish == 1 && !b->party[0][0].perish && count_text(b, "HERO's PERISH count fell\nto 1!", 0) == 1);
        int count = text_at(b, "PERISH"), last = -1;
        for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, "hurt by its burn")) last = (int)i;
        CHECK(last > 0 && count > last);
        own_turn(b, 6611, 46, 150, p_reserves, idle);
        own_turn(b, 6612, 150, 150, p_reserves, idle); mark(b)->perish = 3; lead(b)->moves[0] = 46; lead(b)->level = 100; vol_again(b, 1);
        lead(b)->moves[0] = 46; const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        uint8_t was = b->active[1][0]; b->party[1][was].perish = 3; b->party[1][b->active[1][1]].hp = 0;
        CHECK(c3_general_battle_turn(b, &pack, c, error) && b->active[1][0] != was && !b->party[1][was].perish && !mark(b)->perish);
    }
    {   /* Its faint is nobody's doing: no Destiny Bond. The count runs even
         * though a burn has already ended the battle. */
        own_turn(b, 6620, 150, 150, s_alone_foe, idle); b->info.draws = 1;
        lead(b)->perish = partner(b)->perish = 1; mark(b)->hp = 1; mark(b)->status = C3_GB_BURN; vol_again(b, 1);
        CHECK(!b->party[0][0].hp && !b->party[0][1].hp && !b->party[1][0].hp && b->outcome == C3_GB_DRAW);
    }
}

/* #120, sixteenth batch: Spikes (112) and Rapid Spin's third part. */
static C3GeneralMon *bench(C3GeneralBattle *b, unsigned s, unsigned i) { return &b->party[s][i]; }
static void z_layers(C3GeneralBattle *b) { b->spikes[0] = 3; b->spikes[1] = 2; }
static void z_full(C3GeneralBattle *b) { b->spikes[1] = 3; }
static void z_guarded(C3GeneralBattle *b) { k_shield(b); mark(b)->vanish = 1; mark(b)->recharge = 1; }
static void z_weak(C3GeneralBattle *b) { z_layers(b); mark(b)->hp = 1; }
static void z_bound(C3GeneralBattle *b) { p_bound_lead(b); b->spikes[0] = 2; }
static void z_bound_weak(C3GeneralBattle *b) { z_bound(b); mark(b)->hp = 1; }
static unsigned spiked(const C3GeneralBattle *b) { return count_text(b, "is hurt by SPIKES!", -1); }
static void check_spikes(C3GeneralBattle *b)
{
    static C3GeneralBattle a;
    uint8_t pos[4], mon[4];
    const unsigned sp[4] = {90, 1, 20, 3};
    typed_row(191, 112, 0, 4, 7, 0); typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0); typed_row(1, 0, 40, 0, 0, 0);
    typed_row(226, 127, 0, 0, 5, 0); typed_row(46, 28, 0, 0, 0, 100); typed_row(247, 129, 20, 0, 0, 0);
    CHECK(c3_general_effect_modelled(112));
    own_turn(b, 6700, 150, 150, NULL, idle);
    const uint64_t rest = b->rng.draws;
    own_turn(b, 6700, 191, 150, NULL, idle);   /* no roll; the other side's ground */
    CHECK(b->rng.draws == rest && b->spikes[1] == 1 && !b->spikes[0] && lead(b)->pp[0] == 29 && !mark(b)->mirror_move);
    CHECK(count_text(b, "Foe\nteam had SPIKES scattered around it!", 0) == 1 && spiked(b) == 0);
    vol_again(b, 1); vol_again(b, 1); CHECK(b->spikes[1] == 1);
    for (unsigned n = 2; n <= 4; ++n) { vol_again(b, 0); CHECK(b->spikes[1] == (n > 3 ? 3 : n) && count_text(b, "But it failed!", 0) == (n > 3) && count_text(b, "scattered", -1) == (n < 4)); }
    own_turn(b, 6701, 191, 150, z_guarded, idle);   /* nobody's guard or absence stops it */
    CHECK(b->spikes[1] == 1);
    own_turn(b, 6702, 150, 191, NULL, idle);
    CHECK(b->spikes[0] == 1 && !b->spikes[1] && count_text(b, "Ally\nteam had SPIKES scattered around it!", 2) == 1);
    own_turn(b, 6703, 191, 150, z_full, idle);
    CHECK(count_text(b, "But it failed!", 0) == 1 && b->spikes[1] == 3);
    /* A switch: max HP / 8, 6, 4 of its own, told after the send-out line
     * and before the entrance ability. */
    static const struct { uint8_t layers, type0, type1, ability; unsigned lost; } hits[] = {
        {0, 0, 0, 0, 0}, {1, 0, 0, 0, 124}, {2, 0, 0, 0, 166}, {3, 0, 0, 0, 249}, {3, 2, 0, 0, 0}, {3, 0, 2, 0, 0}, {3, 0, 0, 0x1A, 0}, {3, 4, 4, 0x16, 249}};
    for (unsigned i = 0; i < sizeof hits / sizeof *hits; ++i) {
        bp_setup(b, 6710, 3, 150, 0); b->spikes[0] = hits[i].layers; b->spikes[1] = 3;
        C3GeneralMon *m = bench(b, 0, 2); snprintf(m->name, sizeof m->name, "THIRD"); m->types[0] = hits[i].type0; m->types[1] = hits[i].type1; m->ability = hits[i].ability;
        const C3GeneralCommand in[2] = {{1, 2, 0}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, in, error) && b->active[0][0] == 2);
        CHECK(m->hp == 999 - hits[i].lost && spiked(b) == (hits[i].lost != 0) && lead(b) == m && count_text(b, "THIRD is hurt by SPIKES!", 0) == spiked(b));
        if (hits[i].lost) {
            int told = text_at(b, "is hurt by SPIKES!"), sent = goes_at(b);
            CHECK(sent >= 0 && told == sent + 2 && b->events[told - 1].kind == C3_GB_EVENT_HP && b->events[told - 1].damage == hits[i].lost && b->events[told].target == 0);
            CHECK(i != 7 || text_at(b, "Intimidate") > told);
        }
        CHECK(b->spikes[0] == hits[i].layers && b->spikes[1] == 3);
    }
    {   /* Never less than 1; one it fells brings nothing in with it. */
        bp_setup(b, 6711, 3, 150, 0); b->spikes[0] = 1;
        C3GeneralMon *m = bench(b, 0, 2); m->hp = m->max_hp = 7; m->ability = 0x16; m->held_item = 189;
        const C3GeneralCommand in[2] = {{1, 2, 0}, {0, 1, 0}};
        a = *b; CHECK(c3_general_battle_turn(&a, &pack, in, error) && a.party[0][2].hp == 6 && text_at(&a, "Intimidate") > 0 && a.okane_bai == 2);
        b->party[0][2].hp = 1; unsigned party = b->party_count[0];
        CHECK(c3_general_battle_turn(b, &pack, in, error) && !m->hp && text_at(b, "Intimidate") < 0 && b->okane_bai == 1);
        int told = text_at(b, "is hurt by SPIKES!");
        CHECK(told > 0 && b->events[told + 1].kind == C3_GB_EVENT_FAINT && b->outcome == C3_GB_RUNNING && party == 3);
        /* its place is filled at the turn's end by the one that left */
        CHECK(b->active[0][0] == 0 && b->party[0][0].hp && spiked(b) == 2);
    }
    {   /* Baton Pass and Roar lead onto them too. */
        bp_setup(b, 6712, 3, 150, 0); b->spikes[0] = 1; lead(b)->stages[0] = 2; bp_turn(b);
        CHECK(b->active[0][0] == 2 && spiked(b) == 1 && lead(b)->hp == 999 - 124 && lead(b)->stages[0] == 2);
        bp_setup(b, 6713, 3, 150, 0); b->spikes[0] = 1; bench(b, 0, 2)->hp = 5; bp_turn(b);
        CHECK(!b->party[0][2].hp && spiked(b) == 2 && b->active[0][0] == 0);
        for (unsigned weak = 0; weak < 2; ++weak) {
            setup(b, 6714, sp, 2); C3GeneralMon *f = bench(b, 1, b->party_count[1]); *f = *bench(b, 1, 0); f->hp = weak ? 9 : 999; f->max_hp = 999; f->participated = 0; f->held_item = 189; ++b->party_count[1];
            b->party[1][b->active[1][1]].hp = 0; lead(b)->moves[0] = 46; lead(b)->level = 100; b->spikes[1] = 2; foes_use(b, 150); f->moves[0] = f->moves[1] = f->moves[2] = f->moves[3] = 150;
            uint8_t was = b->active[1][0]; const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error) && f->hp == (weak ? 0 : 999 - 166) && text_at(b, "dragged out!") >= 0);
            CHECK(b->okane_bai == 1);   /* a foe's Amulet Coin is no use to the hero */
            CHECK(text_at(b, "is hurt by SPIKES!") == text_at(b, "dragged out!") + 2 && spiked(b) == 2);   /* and the one sent away, back in an empty place */
            CHECK(weak ? b->active[1][0] == was && count_text(b, "EXP. Points", -1) > 0 : b->active[1][0] == b->party_count[1] - 1u && b->active[1][1] == was);
        }
    }
    {   /* The hero's forced choice: one that falls to them is asked for again. */
        setup(b, 6720, sp, 4); b->choose_replace = 1; doom(b, 0); b->spikes[0] = 1; bench(b, 0, 3)->hp = 100; foes_use(b, 150); lead(b)->moves[0] = 150;
        turn_all(b, 0, 2); CHECK(b->replace_pending == 1u);
        const uint8_t third[2] = {3, 255}, second[2] = {2, 255};
        uint32_t turn = b->turn;
        CHECK(c3_general_battle_replace(b, &pack, third, error) && !b->party[0][3].hp && b->replace_pending == 1u && b->outcome == C3_GB_RUNNING && spiked(b) == 1);
        CHECK(!c3_general_battle_can_replace(b, 0, 3, 255) && c3_general_battle_can_replace(b, 0, 2, 255));
        CHECK(c3_general_battle_replace(b, &pack, second, error) && !b->replace_pending && b->active[0][0] == 2 && b->party[0][2].hp == 999 - 124 && b->turn == turn);
        /* Without a choice the next one comes by itself. */
        setup(b, 6720, sp, 4); doom(b, 0); b->spikes[0] = 1; bench(b, 0, 2)->hp = 100; foes_use(b, 150); lead(b)->moves[0] = 150;
        turn_all(b, 0, 2); CHECK(b->active[0][0] == 3 && spiked(b) == 2 && hero_sends(b, pos, mon) == 2 && mon[0] == 2 && mon[1] == 3 && !b->replace_pending);
        /* Both places: the second still gets its own choice. */
        setup(b, 6721, sp, 5); b->choose_replace = 1; doom(b, 0); doom(b, 1); b->spikes[0] = 1; bench(b, 0, 3)->hp = 100; foes_use(b, 150); lead(b)->moves[0] = 150;
        turn_all(b, 0, 2); CHECK(b->replace_pending == 3u);
        const uint8_t both[2] = {3, 2};
        CHECK(c3_general_battle_replace(b, &pack, both, error) && b->replace_pending == 1u && b->active[0][1] == 2 && b->party[0][2].hp == 999 - 124);
        /* With nobody left behind it the place stays empty. */
        setup(b, 6722, sp, 3); b->choose_replace = 1; doom(b, 0); b->spikes[0] = 1; bench(b, 0, 2)->hp = 100; foes_use(b, 150); lead(b)->moves[0] = 150;
        turn_all(b, 0, 2);
        CHECK(c3_general_battle_replace(b, &pack, second, error) && !b->replace_pending && b->outcome == C3_GB_RUNNING && !lead(b)->hp);
        turn_all(b, 1, 2);
        CHECK(b->outcome == C3_GB_RUNNING);
    }
    {   /* The hero's last falls to them: lost, with the lines a loss has. */
        setup(b, 6723, sp, 3); b->choose_replace = 1; doom(b, 0); doom(b, 1); b->spikes[0] = 3; bench(b, 0, 2)->hp = 100; foes_use(b, 150); lead(b)->moves[0] = 150;
        turn_all(b, 0, 2); CHECK(b->replace_pending == 1u);
        const uint8_t last[2] = {2, 255};
        CHECK(c3_general_battle_replace(b, &pack, last, error) && b->outcome == C3_GB_LOST && !b->replace_pending);
        CHECK(count_text(b, "whited out!", -1) == 1 && text_at(b, "whited out!") > text_at(b, "is hurt by SPIKES!"));
    }
    {   /* The foe's: experience for each, the next at once, then the win; the
         * second foe of the battle is sent into a decided one no more. */
        setup(b, 6724, sp, 2); unsigned n = b->party_count[1]; b->choose_replace = 1;
        for (unsigned i = 0; i < 3; ++i) { C3GeneralMon *f = bench(b, 1, n + i); *f = *bench(b, 1, 0); f->hp = 50; f->participated = 0; ++b->party_count[1]; }
        for (unsigned i = 0; i < n; ++i) bench(b, 1, i)->hp = 0;
        mark(b)->hp = 1; mark(b)->status = C3_GB_POISON; b->spikes[1] = 1; foes_use(b, 150); lead(b)->moves[0] = 150;
        turn_all(b, 0, 2);
        CHECK(b->outcome == C3_GB_WON && spiked(b) == 3 && !b->replace_pending && count_text(b, "You defeated", -1) == 1);
        int first = text_at(b, "is hurt by SPIKES!"), exp = -1, second = -1;
        for (uint32_t i = 0; i < b->event_count; ++i) { if ((int)i > first && exp < 0 && strstr(b->events[i].text, "EXP. Points")) exp = (int)i; if ((int)i > first && second < 0 && strstr(b->events[i].text, "sent out ")) second = (int)i; }
        CHECK(exp > first && second > exp);
    }
    {   /* Rapid Spin: every layer on its own side, last of the three; a
         * target it knocks out frees nothing. */
        own_turn(b, 941, 247, 150, z_layers, idle);
        CHECK(!b->spikes[0] && b->spikes[1] == 2 && count_text(b, "HERO blew away SPIKES!", 0) == 1);
        own_turn(b, 941, 247, 150, NULL, idle); CHECK(count_text(b, "blew away", -1) == 0);
        own_turn(b, 941, 247, 150, z_weak, idle); CHECK(!mark(b)->hp && b->spikes[0] == 3 && count_text(b, "blew away", -1) == 0);
        own_turn(b, 941, 247, 202, z_bound, idle);
        CHECK(!b->spikes[0] && !lead(b)->bound_by && !lead(b)->seeded_by && text_at(b, "blew away") > text_at(b, "shed LEECH SEED!") && text_at(b, "shed LEECH") > text_at(b, "got free"));
        own_turn(b, 941, 247, 202, z_bound_weak, idle);
        CHECK(!mark(b)->hp && b->spikes[0] == 2 && count_text(b, "got free", -1) == 0 && count_text(b, "shed LEECH", -1) == 0);
        own_turn(b, 6730, 150, 247, z_layers, idle); CHECK(b->spikes[0] == 3 && !b->spikes[1]);
    }
    {   own_turn(b, 6731, 191, 150, NULL, idle); uint32_t h = c3_general_battle_hash(b);
        ++b->spikes[0]; CHECK(c3_general_battle_hash(b) != h); --b->spikes[0]; ++b->spikes[1]; CHECK(c3_general_battle_hash(b) != h); --b->spikes[1];
        CHECK(c3_general_battle_hash(b) == h);
        c3_general_battle_mirror(b, &a); CHECK(a.spikes[0] == 1 && !a.spikes[1]);
    }
}

/* #120, seventeenth batch: Snatch (195, fn_80214DB0 / fn_8022A504). */
static void n_row(unsigned id, unsigned effect, unsigned range) { typed_row(id, effect, 0, 0, range, 0); pack.bytes[128 + id * 56 + 9] = 1; pack.bytes[128 + id * 56 + 10] = 0; }
static void n_last(C3GeneralBattle *b) { p_alone(b); pack.bytes[128 + 150 * 56] = 5; }
static void n_asleep(C3GeneralBattle *b) { mark(b)->status = C3_GB_SLEEP; mark(b)->status_turns = 5; }
static void n_partner(C3GeneralBattle *b) { partner(b)->moves[1] = 14; partner(b)->last_move = 77; }
static void n_called(C3GeneralBattle *b) { partner(b)->moves[1] = 119; partner(b)->mirror_move = 14; partner(b)->last_move = 77; }
static void n_known(C3GeneralBattle *b) { mark(b)->last_move = 77; }
static void n_stages(C3GeneralBattle *b) { mark(b)->stages[1] = 3; mark(b)->stages[4] = -2; lead(b)->stages[1] = -1; mark(b)->last_move = 77; }
static void n_pair(C3GeneralBattle *b) { partner(b)->moves[1] = 244; partner(b)->stages[1] = 4; mark(b)->stages[1] = -3; }
static void n_two(C3GeneralBattle *b) { partner(b)->moves[1] = 14; }
static void n_hurt(C3GeneralBattle *b) { lead(b)->hp = 400; mark(b)->hp = 300; }
static void n_foe_hurt(C3GeneralBattle *b) { mark(b)->hp = 300; }
static void n_dozing(C3GeneralBattle *b) { lead(b)->snatch = 1; lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 5; lead(b)->hp = 400; }
static void n_second_foe(C3GeneralBattle *b) { mark(b)->hp = 0; b->party[1][b->active[1][1]].hp = 999; }
static unsigned dragged_at(const C3GeneralBattle *b, unsigned pos)
{
    unsigned n = 0;
    for (uint32_t i = 0; i < b->event_count; ++i) n += b->events[i].actor == pos && strstr(b->events[i].text, "dragged out!") != NULL;
    return n;
}
static void check_snatch(C3GeneralBattle *b)
{
    typed_row(289, 195, 0, 17, 1, 100); pack.bytes[128 + 289 * 56] = 4; pack.bytes[128 + 289 * 56 + 10] = 1;
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0); typed_row(119, 9, 0, 2, 1, 0);
    n_row(14, 50, 5); n_row(105, 32, 5); n_row(115, 65, 5); n_row(156, 37, 5); n_row(275, 181, 5); n_row(244, 143, 0);
    CHECK(c3_general_effect_modelled(195));
    {   /* The move, its PP and its line are the foe's; what it does is not. */
        own_turn(b, 6800, 150, 14, n_known, idle);
        const uint64_t draws = b->rng.draws;
        CHECK(mark(b)->stages[0] == 2 && mark(b)->last_move == 14);
        own_turn(b, 6800, 289, 14, n_known, idle);
        CHECK(b->rng.draws == draws && lead(b)->stages[0] == 2 && !mark(b)->stages[0] && mark(b)->own_pp[0] == 29 && lead(b)->pp[0] == 29);   /* a Shadow foe: a stand-in slot */
        int waits = text_at(b, "HERO waits for its target\nto make a move!"), took = text_at(b, "HERO SNATCHED\nFoe FOE's move!");
        CHECK(waits > 0 && b->events[waits].target == 0 && took > waits && b->events[took].actor == 0 && b->events[took].target == 2);
        CHECK(b->events[took - 1].kind == C3_GB_EVENT_MOVE && b->events[took - 1].actor == 2 && moved_by(b, 0) == 1 && moved_by(b, 2) == 1);
        CHECK(!lead(b)->snatch && mark(b)->last_move == 77 && lead(b)->last_move == 289 && mark(b)->mirror_move == 289);
        CHECK(count_text(b, "ATTACK", 0) == 1 && count_text(b, "ATTACK", 2) == 0);
        vol_again(b, 1);   /* one move, and only this turn's */
        CHECK(mark(b)->stages[0] == 2 && lead(b)->stages[0] == 2 && count_text(b, "SNATCHED", -1) == 0);
    }
    {   /* A move without the flag is left alone, and the wait ends with the turn. */
        own_turn(b, 6801, 289, 150, NULL, idle);
        CHECK(count_text(b, "SNATCHED", -1) == 0 && !lead(b)->snatch && count_text(b, "waits for", 0) == 1);
        mark(b)->moves[0] = 14; vol_again(b, 1);
        CHECK(mark(b)->stages[0] == 2 && !lead(b)->stages[0]);
    }
    {   /* Nobody left to act: it fails, its PP spent, nothing for Mirror Move. */
        own_turn(b, 6802, 289, 150, n_last, idle); pack.bytes[128 + 150 * 56] = 0;
        CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "waits for", -1) == 0 && lead(b)->pp[0] == 29 && !mark(b)->mirror_move);
        pack.bytes[128 + 150 * 56] = 5; own_turn(b, 6802, 289, 150, NULL, idle); pack.bytes[128 + 150 * 56] = 0;
        CHECK(count_text(b, "waits for", 0) == 1);   /* the partner still is */
        own_turn(b, 6803, 289, 14, n_asleep, idle);  /* so is a sleeper, whose move never comes */
        CHECK(count_text(b, "waits for", 0) == 1 && count_text(b, "fast asleep", 2) == 1 && count_text(b, "SNATCHED", -1) == 0);
        own_turn(b, 6804, 289, 150, n_second_foe, idle);
        CHECK(b->party[1][b->active[1][1]].mirror_move == 289);
    }
    {   /* Somebody Roar has just brought in has no turn left. */
        const unsigned sp[4] = {90, 1, 2, 3}; unsigned seen = 0;
        typed_row(46, 28, 0, 0, 0, 0); pack.bytes[128 + 46 * 56] = 5;
        for (uint32_t seed = 1; seed < 40; ++seed) {
            setup(b, seed, sp, 3); lead(b)->moves[0] = 289; b->party[1][b->active[1][1]].hp = 0; foes_use(b, 46);
            const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            if (dragged_at(b, 1) != 1 || b->active[0][0] != 0) continue;
            ++seen; CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "waits for", -1) == 0);
        }
        CHECK(seen > 5);
        /* A thief sent away and brought back in the same turn waits no more. */
        pack.bytes[128 + 46 * 56] = 0; seen = 0;
        const unsigned fast[4] = {2, 1, 90, 80};
        for (uint32_t seed = 1; seed < 200; ++seed) {
            setup(b, seed, fast, 3); lead(b)->moves[0] = 289; partner(b)->moves[1] = 14; foes_use(b, 46);
            const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            if (dragged_at(b, 0) != 2 || b->active[0][0] != 0) continue;
            ++seen; CHECK(moved_by(b, 1) == 1 && count_text(b, "SNATCHED", -1) == 0 && partner(b)->stages[0] == 2);
        }
        CHECK(seen > 5);
    }
    {   /* The partner's move goes too; so does one another move called. */
        own_turn(b, 6805, 289, 150, n_partner, idle);
        CHECK(lead(b)->stages[0] == 2 && !partner(b)->stages[0] && count_text(b, "HERO SNATCHED", 1) == 1 && partner(b)->last_move == 77);
        own_turn(b, 6806, 289, 150, n_called, idle);
        CHECK(lead(b)->stages[0] == 2 && !partner(b)->stages[0] && count_text(b, "HERO SNATCHED", 1) == 1 && partner(b)->last_move == 77);
        /* Snatch is itself what a foe's Mirror Move copies. */
        own_turn(b, 6806, 289, 119, n_partner, idle);
        CHECK(count_text(b, "Foe FOE waits for", 2) == 1 && lead(b)->stages[0] == 0 && mark(b)->stages[0] == 2 && count_text(b, "SNATCHED", 1) == 2);
    }
    {   /* Psych Up copies the one it was taken from, whoever it was aimed at. */
        own_turn(b, 6807, 289, 244, n_stages, idle);
        CHECK(lead(b)->stages[1] == 3 && lead(b)->stages[4] == -2 && mark(b)->stages[1] == 3 && mark(b)->last_move == 244 && count_text(b, "SNATCHED", 2) == 1);
        const C3GeneralCommand at_foe = {0, 1, 2};
        own_turn(b, 6808, 289, 150, n_pair, at_foe);
        CHECK(lead(b)->stages[1] == 4 && partner(b)->stages[1] == 4 && mark(b)->stages[1] == -3);
    }
    {   /* One Snatch takes one move: the next one the same turn goes through. */
        own_turn(b, 6817, 289, 14, n_two, idle);
        CHECK(lead(b)->stages[0] == 2 && !mark(b)->stages[0] && partner(b)->stages[0] == 2 && count_text(b, "SNATCHED", -1) == 1);
    }
    {   /* Two thieves: both have their line in the order they acted, the
         * last of them has the move. */
        const unsigned sp[2][4] = {{90, 1, 20, 3}, {20, 1, 90, 3}};
        for (unsigned i = 0; i < 2; ++i) {
            setup(b, 6809, sp[i], 2); lead(b)->moves[0] = 289; b->party[1][b->active[1][1]].hp = 0; foes_use(b, 289); n_two(b);
            const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            int hero = text_at(b, "HERO SNATCHED"), foe = text_at(b, "Foe FOE SNATCHED");
            CHECK(hero > 0 && foe == (i ? hero - 1 : hero + 1) && !lead(b)->snatch && !mark(b)->snatch);
            CHECK(lead(b)->stages[0] == (i ? 2 : 0) && mark(b)->stages[0] == (i ? 0 : 2) && !partner(b)->stages[0]);
        }
    }
    {   /* HP, a side's screen, roots and sleep all go to the thief; what
         * fails, fails for the thief. */
        own_turn(b, 6810, 289, 105, n_hurt, idle); CHECK(lead(b)->hp == 899 && mark(b)->hp == 300);
        own_turn(b, 6810, 289, 105, n_foe_hurt, idle); CHECK(mark(b)->hp == 300 && count_text(b, "HERO's HP is full!", 0) == 1);
        own_turn(b, 6811, 289, 115, NULL, idle); CHECK(b->screens[0][0] && !b->screens[1][0]);
        own_turn(b, 6812, 289, 275, NULL, idle); CHECK(lead(b)->rooted && !mark(b)->rooted);
        own_turn(b, 6813, 289, 156, n_hurt, idle); CHECK(lead(b)->hp == 999 && lead(b)->status == C3_GB_SLEEP && !mark(b)->status && mark(b)->hp == 300);
        own_turn(b, 6814, 150, 156, n_dozing, idle);   /* put to sleep while it waited */
        CHECK(count_text(b, "HERO SNATCHED", 2) == 1 && count_text(b, "HERO is already asleep!", 0) == 1 && lead(b)->hp == 400 && lead(b)->status_turns == 4 && !mark(b)->status);
    }
    {   /* A thief that has fainted takes nothing. */
        const unsigned sp[4] = {90, 1, 50, 20};
        typed_row(57, 0, 40, 0, 4, 0);
        setup(b, 6815, sp, 2); lead(b)->moves[0] = 289; lead(b)->hp = 1; foes_use(b, 57);
        C3GeneralMon *other = &b->party[1][b->active[1][1]]; other->moves[0] = 14;
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        CHECK(c3_general_battle_turn(b, &pack, c, error) && !b->party[0][0].hp && other->stages[0] == 2 && count_text(b, "SNATCHED", -1) == 0);
    }
    {   own_turn(b, 6816, 289, 150, NULL, idle); uint32_t h = c3_general_battle_hash(b);
        ++lead(b)->snatch; CHECK(c3_general_battle_hash(b) != h); --lead(b)->snatch; CHECK(c3_general_battle_hash(b) == h);
    }
}

/* #120, eighteenth batch: Belly Drum (142), Stockpile (160), Spit Up (161),
 * Swallow (162), Lock-On and Mind Reader (94), and what one-hit KO moves
 * (38) had wrong. */
static unsigned l_stock, l_hp, l_max, l_from, l_turns, l_hidden, l_level;
static int l_stage;
static void l_lead(C3GeneralBattle *b)
{
    lead(b)->stockpile = (uint8_t)l_stock; lead(b)->max_hp = (uint16_t)l_max; lead(b)->hp = (uint16_t)l_hp; lead(b)->stages[0] = (int8_t)l_stage;
}
static void l_ghost(C3GeneralBattle *b) { l_lead(b); p_ghost(b); }
static void l_burnt(C3GeneralBattle *b) { l_lead(b); lead(b)->status = C3_GB_BURN; }
static void l_screen(C3GeneralBattle *b) { l_lead(b); b->screens[1][0] = 5; }
static void l_helped(C3GeneralBattle *b) { l_lead(b); partner(b)->moves[1] = 225; }
static void l_lucky(C3GeneralBattle *b) { l_lead(b); b->info.critical = 1; }
static void l_frail(C3GeneralBattle *b) { l_lead(b); mark(b)->hp = 20; }
static void l_mark(C3GeneralBattle *b) { mark(b)->locked_by = (uint8_t)l_from; mark(b)->locked_turns = (uint8_t)l_turns; lead(b)->moves[1] = 60; partner(b)->moves[2] = 60; }
static void l_dodgy(C3GeneralBattle *b) { l_mark(b); mark(b)->stages[6] = 6; lead(b)->stages[5] = -6; }
static void l_hide(C3GeneralBattle *b) { l_mark(b); mark(b)->vanish = (uint8_t)l_hidden; mark(b)->charge = 1; mark(b)->charge_target = 0; mark(b)->moves[0] = 19; mark(b)->ability = 0x0C; }
static void l_hide_ghost(C3GeneralBattle *b) { l_hide(b); lead(b)->types[0] = 7; }
static void l_hide_two(C3GeneralBattle *b) { p_reserves(b); l_hide(b); }
static C3BattleRng l_rng;
static void l_levels(C3GeneralBattle *b) { l_mark(b); lead(b)->level = (uint8_t)l_level; mark(b)->ability = guard; l_rng = b->rng; }
static void l_levels_ghost(C3GeneralBattle *b) { l_levels(b); p_ghost(b); }
static void l_levels_hidden(C3GeneralBattle *b) { l_levels(b); mark(b)->vanish = 1; mark(b)->charge = 1; mark(b)->moves[0] = 19; }
static void l_levels_dodgy(C3GeneralBattle *b) { l_levels(b); mark(b)->stages[6] = 6; lead(b)->ability = 0x37; }
static unsigned own_draws(C3GeneralBattle *b, uint32_t seed, uint16_t move, uint16_t foe, Prep prep)
{
    /* What the hero's move draws: the turn's count over the same turn with nothing used. */
    own_turn(b, seed, 150, foe, prep, idle); const uint64_t none = b->rng.draws;
    own_turn(b, seed, move, foe, prep, idle); return (unsigned)(b->rng.draws - none);
}
static void l_stat(unsigned stock, unsigned hp, unsigned max, int stage) { l_stock = stock; l_hp = hp; l_max = max; l_stage = stage; }
static void check_stock_and_aim(C3GeneralBattle *b)
{
    static C3GeneralBattle a;
    static const uint16_t made[5] = {142, 160, 161, 162, 94};
    for (unsigned i = 0; i < 5; ++i) CHECK(c3_general_effect_modelled(made[i]));
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0); typed_row(182, 111, 0, 0, 5, 0); pack.bytes[128 + 182 * 56] = 3;
    n_row(187, 142, 5); n_row(254, 160, 5); n_row(256, 162, 5); typed_row(255, 161, 100, 0, 0, 100); pack.bytes[128 + 255 * 56 + 7] = 1;
    typed_row(289, 195, 0, 17, 1, 100); pack.bytes[128 + 289 * 56] = 4;
    typed_row(114, 25, 0, 15, 7, 0); typed_row(225, 176, 0, 0, 5, 0); pack.bytes[128 + 225 * 56] = 5;
    flagged_row(199, 94, 0, 0, 0); pack.bytes[128 + 199 * 56 + 7] = 1;
    typed_row(60, 0, 40, 0, 0, 1); pack.bytes[128 + 60 * 56 + 7] = 1; typed_row(61, 0, 40, 0, 0, 100); typed_row(19, 155, 40, 2, 0, 0);
    typed_row(46, 28, 0, 0, 0, 100); typed_row(212, 106, 0, 0, 0, 100); typed_row(281, 187, 0, 0, 0, 100); typed_row(272, 178, 0, 14, 0, 100); typed_row(174, 109, 0, 9, 0, 0);
    typed_row(12, 38, 1, 0, 0, 30); typed_row(90, 38, 1, 4, 0, 30); typed_row(226, 127, 0, 0, 5, 0);
    pack.bytes[128 + 12 * 56 + 7] = 1;
    for (unsigned k = 0; k < 2; ++k) {const unsigned q[2] = {212, 281}; pack.bytes[128 + q[k] * 56 + 7] = 1;}
    guard = 0;

    {   /* Belly Drum: strictly more than half its HP, any stage under +6. */
        static const struct { unsigned hp, max; int stage; unsigned left; } cases[] = {
            {999, 999, 0, 500}, {500, 999, 0, 1}, {499, 999, 0, 0}, {500, 1000, 0, 0}, {501, 1000, 0, 1}, {999, 999, -6, 500}, {999, 999, 5, 500},
            {999, 999, 6, 0}, {1, 1, 0, 0}, {2, 2, 0, 1}, {3, 3, 0, 2}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            l_stat(0, cases[i].hp, cases[i].max, cases[i].stage);
            CHECK(own_draws(b, 6900 + i, 187, 150, l_lead) == 0 && lead(b)->pp[0] == 29);
            if (!cases[i].left) { CHECK(lead(b)->hp == cases[i].hp && lead(b)->stages[0] == cases[i].stage && count_text(b, "But it failed!", 0) == 1); continue; }
            CHECK(lead(b)->hp == cases[i].left && lead(b)->stages[0] == 6 && count_text(b, "ATTACK", 0) == 1);
            int said = text_at(b, "HERO cut its own HP and\nmaximized ATTACK!");
            CHECK(said > 0 && b->events[said - 1].kind == C3_GB_EVENT_HP && b->events[said - 1].target == 0 && b->events[said].stat == 0 && b->events[said].stat_delta == 6 - cases[i].stage);
        }
        /* Stolen, the thief pays and gains; one at half its HP fails. */
        l_stat(0, 999, 999, 0); own_turn(b, 6915, 289, 187, l_lead, idle);
        CHECK(lead(b)->hp == 500 && lead(b)->stages[0] == 6 && mark(b)->hp == 999 && !mark(b)->stages[0]);
        l_stat(0, 499, 999, 0); own_turn(b, 6915, 289, 187, l_lead, idle);
        CHECK(lead(b)->hp == 499 && !lead(b)->stages[0] && mark(b)->hp == 999 && count_text(b, "But it failed!", 0) == 1);
    }
    {   /* Stockpile: three at most; it outlasts turns and Haze, and moves no stage. */
        static const char *const said[3] = {"HERO STOCKPILED 1!", "HERO STOCKPILED 2!", "HERO STOCKPILED 3!"};
        l_stat(0, 999, 999, 0); CHECK(own_draws(b, 6920, 254, 150, l_lead) == 0 && !lead(b)->stages[1] && !lead(b)->stages[3]);
        lead(b)->moves[1] = 114;
        for (unsigned i = 0; i < 3; ++i) {
            CHECK(lead(b)->stockpile == i + 1 && count_text(b, said[i], 0) == 1);
            vol_again(b, 1); CHECK(count_text(b, "eliminated", -1) == 1 && lead(b)->stockpile == i + 1);
            vol_again(b, 0);
        }
        CHECK(lead(b)->stockpile == 3 && count_text(b, "HERO can't STOCKPILE\nany more!", 0) == 1 && lead(b)->pp[0] == 26 && !lead(b)->stages[1] && !lead(b)->stages[3]);
        own_turn(b, 6921, 289, 254, NULL, idle); CHECK(lead(b)->stockpile == 1 && !mark(b)->stockpile);
    }
    {   /* Swallow: 1/4, 1/2 or all, used up at full HP too. */
        static const struct { unsigned stock, hp, max, left; } cases[] = {{1, 100, 999, 349}, {2, 100, 999, 599}, {3, 100, 999, 999}, {1, 990, 999, 999}, {1, 1, 3, 2}, {2, 999, 999, 999}, {0, 100, 999, 100}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            l_stat(cases[i].stock, cases[i].hp, cases[i].max, 0);
            CHECK(own_draws(b, 6930 + i, 256, 150, l_lead) == 0 && lead(b)->hp == cases[i].left && !lead(b)->stockpile && lead(b)->pp[0] == 29);
            CHECK(count_text(b, "But it failed to SWALLOW a thing!", 0) == (cases[i].stock == 0) && count_text(b, "HERO's HP is full!", 0) == (cases[i].hp == cases[i].max));
        }
        l_stat(2, 100, 999, 0); own_turn(b, 6938, 289, 256, l_lead, idle); CHECK(lead(b)->hp == 599 && !lead(b)->stockpile);   /* stolen: the thief's stock */
    }
    {   /* Spit Up: (44 + 2) x stock x STAB, the same on every seed, never critical. */
        for (unsigned stock = 1; stock < 4; ++stock) for (uint32_t seed = 0; seed < 12; ++seed) {
            l_stat(stock, 999, 999, 0); own_turn(b, 6940 + seed, 255, 150, l_lucky, idle);
            CHECK(lost_by(b, 2, 0) == 46 * stock * 3 / 2 && !lead(b)->stockpile && count_text(b, "critical", -1) == 0);
        }
        l_stat(3, 999, 999, 0);
        own_turn(b, 6952, 255, 150, l_burnt, idle); CHECK(lost_by(b, 2, 0) == 24 * 3 * 3 / 2);
        own_turn(b, 6952, 255, 150, l_screen, idle); CHECK(lost_by(b, 2, 0) == 24 * 3 * 3 / 2);
        own_turn(b, 6952, 255, 150, l_helped, idle); CHECK(lost_by(b, 2, 0) == 46 * 3 * 15 / 10 * 3 / 2);
        own_turn(b, 6952, 255, 150, l_frail, idle); CHECK(!b->party[1][0].hp && count_text(b, "FOE fainted", -1) == 1);
        /* The draws: accuracy and the empty side effect. */
        CHECK(own_draws(b, 6953, 255, 150, l_lead) == 2 && own_draws(b, 6953, 255, 150, l_lucky) == 2);
        CHECK(own_draws(b, 6953, 255, 150, l_ghost) == 1 && !lead(b)->stockpile && count_text(b, "It doesn't affect", 2) == 1 && lost_by(b, 2, 0) == 0);
        CHECK(own_draws(b, 6953, 255, 182, l_lead) == 0 && !lead(b)->stockpile && lead(b)->pp[0] == 29 && lost_by(b, 2, 0) == 0 && count_text(b, "FOE protected itself!", 2) == 2);
        l_stat(0, 999, 999, 0);
        CHECK(own_draws(b, 6953, 255, 150, l_lead) == 1 && count_text(b, "But it failed to SPIT UP a thing!", 0) == 1 && lost_by(b, 2, 0) == 0 && lead(b)->pp[0] == 29);
        CHECK(own_draws(b, 6953, 255, 182, l_lead) == 0 && count_text(b, "SPIT UP a thing", 0) == 1 && count_text(b, "FOE protected itself!", 2) == 1);
        /* A miss keeps the stock, and comes before the want of one. */
        pack.bytes[128 + 255 * 56 + 4] = 1; unsigned misses = 0;
        for (uint32_t seed = 0; seed < 20; ++seed) {
            l_stat(2, 999, 999, 0); own_turn(b, 6960 + seed, 255, 150, l_lead, idle);
            if (count_text(b, "attack missed!", 2) != 1) continue;
            ++misses; CHECK(lead(b)->stockpile == 2 && lost_by(b, 2, 0) == 0);
            l_stat(0, 999, 999, 0); own_turn(b, 6960 + seed, 255, 150, l_lead, idle); CHECK(count_text(b, "attack missed!", 2) == 1 && count_text(b, "SPIT UP a", -1) == 0);
        }
        CHECK(misses > 15); pack.bytes[128 + 255 * 56 + 4] = 100;
    }
    {   /* Lock-On: that user's moves at that target land to the end of the next turn. */
        unsigned late = 0, mates = 0;
        for (uint32_t seed = 0; seed < 20; ++seed) {
            l_from = l_turns = 0; own_turn(b, 6980 + seed, 199, 150, l_mark, idle);
            CHECK(count_text(b, "HERO took aim at\nFoe FOE!", 2) == 1 && mark(b)->locked_by == 1 && mark(b)->locked_turns == 1 && mark(b)->mirror_move == 199 && mark(b)->hp == 999);
            const C3GeneralCommand both[2] = {{0, 1, 2}, {0, 2, 2}};
            CHECK(c3_general_battle_turn(b, &pack, both, error) && lost_by(b, 2, 0) > 0 && !mark(b)->locked_by && !mark(b)->locked_turns);
            mates += lost_by(b, 2, 1) > 0;
            vol_again(b, 1); late += lost_by(b, 2, 0) > 0;
        }
        CHECK(late < 4 && mates < 4);
        l_turns = 2;
        for (uint32_t seed = 0; seed < 10; ++seed) {
            l_from = 1; own_turn(b, 7000 + seed, 60, 150, l_dodgy, idle); CHECK(lost_by(b, 2, 0) > 0);
            unsigned with = own_draws(b, 7000 + seed, 61, 150, l_mark); l_from = 0; CHECK(own_draws(b, 7000 + seed, 61, 150, l_mark) == with + 1);
        }
        /* Used again it starts over; another's is replaced; a Ghost is no bar. */
        for (l_from = 1; l_from < 3; ++l_from) { l_turns = 1; own_turn(b, 7010, 199, 150, l_mark, idle); CHECK(mark(b)->locked_by == 1 && mark(b)->locked_turns == 1); }
        own_turn(b, 7010, 199, 150, p_ghost, idle); CHECK(mark(b)->locked_by == 1);
        l_from = 0; CHECK(own_draws(b, 7011, 199, 150, l_mark) == 1);
        /* Protect stops it, and what it has aimed. */
        CHECK(own_draws(b, 7012, 199, 182, l_mark) == 0 && !mark(b)->locked_by && !mark(b)->mirror_move);
        l_from = 1; l_turns = 2; own_turn(b, 7012, 60, 182, l_mark, idle); CHECK(lost_by(b, 2, 0) == 0 && count_text(b, "FOE protected itself!", 2) == 2);
    }
    {   /* A hidden target: found by whoever has locked on, by most moves. */
        for (l_hidden = 1; l_hidden < 4; ++l_hidden) for (l_from = 0; l_from < 3; ++l_from) {
            l_turns = 2; const unsigned on = l_from == 1;
            own_turn(b, 7020, 61, 150, l_hide, idle); CHECK((unsigned)(lost_by(b, 2, 0) > 0) == on && count_text(b, "HERO's attack missed!", 2) == !on);
            own_turn(b, 7021, 199, 150, l_hide, idle); CHECK((unsigned)(mark(b)->locked_by == 1) == on && count_text(b, "took aim", 2) == on);
            own_turn(b, 7022, 212, 150, l_hide, idle); CHECK(!mark(b)->trapped_by && count_text(b, "HERO's attack missed!", 2) == 1);
            own_turn(b, 7023, 281, 150, l_hide, idle); CHECK(count_text(b, "drowsy", 2) == on);
            own_turn(b, 7024, 272, 150, l_hide, idle); CHECK(count_text(b, "But it failed!", 0) == !on && count_text(b, "copied", 2) == on);
            own_turn(b, 7025, 174, 150, l_hide_ghost, idle); CHECK(count_text(b, "laid a CURSE", 2) == on && count_text(b, "But it failed!", 0) == !on);
            own_turn(b, 7026, 46, 150, l_hide_two, idle); CHECK(count_text(b, "dragged out!", -1) == on);
        }
    }
    {   /* One-hit KO: under 30 + the levels' difference from 1..100, whatever
         * the stages and abilities; a higher level is unaffected. */
        unsigned hits = 0, edge = 0;
        l_from = l_turns = 0;
        for (uint32_t seed = 0; seed < 400; ++seed) {
            l_level = seed & 1 ? 50 : 60; own_turn(b, spread(seed), 150, 150, l_levels, idle);
            uint64_t before = b->rng.draws - l_rng.draws;   /* the foe's choice, ahead of the move, and one draw as it acts */
            own_turn(b, spread(seed), 12, 150, seed & 2 ? l_levels_dodgy : l_levels, idle);
            uint16_t v; do CHECK(c3_battle_rng_next16(&l_rng, &v)); while (--before); const unsigned r = v % 100u, need = l_level == 50 ? 29 : 39;
            const unsigned hit = r < need; hits += hit; edge |= r == need ? 1u : r == need - 1 ? 2u : 0u;
            CHECK((unsigned)(b->party[1][0].hp == 0) == hit && count_text(b, "It's a one-hit KO!", 2) == hit && count_text(b, "HERO's attack missed!", 2) == !hit);
        }
        CHECK(hits > 80 && edge == 3);
        l_level = 49; CHECK(own_draws(b, 7600, 12, 150, l_levels) == 1);
        for (uint32_t seed = 0; seed < 20; ++seed) { own_turn(b, spread(seed), 12, 150, l_levels, idle); CHECK(mark(b)->hp == 999 && count_text(b, "Foe FOE is unaffected!", 2) == 1 && count_text(b, "missed", -1) == 0); }
        l_level = 100; CHECK(own_draws(b, 7601, 12, 150, l_levels_ghost) == 0 && count_text(b, "It doesn't affect", 2) == 1);
        guard = 0x1A; CHECK(own_draws(b, 7601, 90, 150, l_levels) == 0 && count_text(b, "with Levitate!", 2) == 1);
        guard = 0x05; CHECK(own_draws(b, 7601, 12, 150, l_levels) == 0 && count_text(b, "protected by Sturdy!", 2) == 1);
        own_turn(b, 7601, 12, 150, l_levels_ghost, idle); CHECK(count_text(b, "It doesn't affect", 2) == 1 && count_text(b, "Sturdy", -1) == 0);
        own_turn(b, 7601, 12, 150, l_levels_hidden, idle); CHECK(count_text(b, "HERO's attack missed!", 2) == 1 && count_text(b, "Sturdy", -1) == 0);
        /* Locked on: no roll, but the level, Sturdy and Protect still count. */
        l_from = 1; l_turns = 2; CHECK(own_draws(b, 7602, 12, 150, l_levels) == 0 && count_text(b, "protected by Sturdy!", 2) == 1);
        guard = 0; l_level = 50;
        for (uint32_t seed = 0; seed < 10; ++seed) { own_turn(b, 7610 + seed, 12, 150, l_levels, idle); CHECK(!b->party[1][0].hp); own_turn(b, 7610 + seed, 12, 150, l_levels_hidden, idle); CHECK(!b->party[1][0].hp); }
        own_turn(b, 7611, 12, 182, l_levels, idle); CHECK(mark(b)->hp == 999);
        l_level = 49; CHECK(own_draws(b, 7612, 12, 150, l_levels) == 0 && mark(b)->hp == 999 && count_text(b, "is unaffected!", 2) == 1);
    }
    {   /* Leaving the field: the stock goes, and the aim both ways. */
        const C3GeneralCommand away[2] = {{1, 2, 0}, {0, 1, 0}};
        bp_setup(b, 7700, 3, 150, 0); lead(b)->stockpile = 2; mark(b)->locked_by = 1; mark(b)->locked_turns = 2; partner(b)->locked_by = 3; partner(b)->locked_turns = 2;
        b->party[0][b->active[0][0]].locked_by = 3; b->party[0][b->active[0][0]].locked_turns = 2;
        C3GeneralMon *was = lead(b);
        CHECK(c3_general_battle_turn(b, &pack, away, error) && !was->stockpile && !was->locked_by && !was->locked_turns && !lead(b)->locked_by && !mark(b)->locked_by && !mark(b)->locked_turns);
        CHECK(partner(b)->locked_by == 3 && partner(b)->locked_turns == 1);
        /* Baton Pass hands on the aim taken (its count kept) and the aim
         * held (a foe's count starts over, the partner's goes on). */
        bp_setup(b, 7701, 3, 150, 0); lead(b)->stockpile = 2; mark(b)->locked_by = 1; mark(b)->locked_turns = 1; lead(b)->locked_by = 3; lead(b)->locked_turns = 2;
        partner(b)->locked_by = 1; partner(b)->locked_turns = 1;
        bp_turn(b); CHECK(b->active[0][0] == 2 && !lead(b)->stockpile && !b->party[0][0].stockpile && lead(b)->locked_by == 3 && lead(b)->locked_turns == 1 && !b->party[0][0].locked_by);
        CHECK(mark(b)->locked_by == 1 && mark(b)->locked_turns == 1 && !partner(b)->locked_by && !partner(b)->locked_turns);
        bp_setup(b, 7702, 3, 150, 0); partner(b)->locked_by = 1; partner(b)->locked_turns = 2; bp_turn(b); CHECK(partner(b)->locked_by == 1 && partner(b)->locked_turns == 1);
        bp_setup(b, 7703, 3, 150, 0); mark(b)->locked_by = 2; mark(b)->locked_turns = 2; bp_turn(b); CHECK(mark(b)->locked_by == 2 && mark(b)->locked_turns == 1 && !lead(b)->locked_by);
    }
    {   own_turn(b, 7710, 254, 150, NULL, idle); mark(b)->locked_by = 1; mark(b)->locked_turns = 1; lead(b)->locked_by = 4; lead(b)->locked_turns = 2; uint32_t h = c3_general_battle_hash(b);
        ++lead(b)->stockpile; CHECK(c3_general_battle_hash(b) != h); --lead(b)->stockpile; ++mark(b)->locked_by; CHECK(c3_general_battle_hash(b) != h); --mark(b)->locked_by;
        ++mark(b)->locked_turns; CHECK(c3_general_battle_hash(b) != h); --mark(b)->locked_turns; CHECK(c3_general_battle_hash(b) == h);
        c3_general_battle_mirror(b, &a); CHECK(lead(&a)->locked_by == 3 && mark(&a)->locked_by == 2);
    }
}

/* #120, nineteenth batch: Hidden Power (135), Pain Split (91), Memento
 * (168), Refresh (193), Heal Bell and Aromatherapy (102). */
static uint8_t h_ivs[6];
static unsigned h_own, h_max, h_foe, h_foe_max, h_status;
static int h_atk, h_spa, h_mist, h_guard;
static Prep h_more;
static void h_iv(C3GeneralBattle *b) { memcpy(lead(b)->ivs, h_ivs, 6); if (h_more) h_more(b); }
static void h_level(C3GeneralBattle *b) { mark(b)->ability = 0x1A; }
static void h_rain(C3GeneralBattle *b) { b->weather = 2; b->weather_turns = 5; }
static void h_stab(C3GeneralBattle *b) { lead(b)->types[0] = 1; lead(b)->types[1] = 10; }
static void h_burnt(C3GeneralBattle *b) { lead(b)->status = C3_GB_BURN; }
static void h_hustle(C3GeneralBattle *b) { lead(b)->ability = 0x37; }
static void h_mirror(C3GeneralBattle *b) { static const uint8_t foe[6] = {31, 31, 31, 31, 31, 31}; memcpy(mark(b)->ivs, foe, 6); lead(b)->mirror_move = lead(b)->moves[1]; }
static void h_split(C3GeneralBattle *b)
{
    lead(b)->max_hp = (uint16_t)h_max; lead(b)->hp = (uint16_t)h_own; mark(b)->max_hp = (uint16_t)h_foe_max; mark(b)->hp = (uint16_t)h_foe;
    if (h_more) h_more(b);
}
static void h_bide(C3GeneralBattle *b) { mark(b)->bide = 1; mark(b)->bide_count = 0; mark(b)->moves[0] = 117; }
static void h_aim(C3GeneralBattle *b) { mark(b)->locked_by = 1; mark(b)->locked_turns = 2; mark(b)->vanish = 1; }
static void h_gone(C3GeneralBattle *b) { mark(b)->vanish = 1; }
static void h_memento(C3GeneralBattle *b)
{
    mark(b)->stages[0] = (int8_t)h_atk; mark(b)->stages[2] = (int8_t)h_spa; mark(b)->ability = guard; b->mist[1] = (uint8_t)h_mist;
    if (h_guard) mark(b)->protect = 1;
    if (h_more) h_more(b);
}
static void h_ill(C3GeneralBattle *b) { lead(b)->status = (uint8_t)h_status; lead(b)->toxic_count = 5; lead(b)->confusion = 0; lead(b)->yawn = 0; }
static void h_ill_thief(C3GeneralBattle *b) { h_ill(b); mark(b)->status = C3_GB_POISON; }
static void h_nap_thief(C3GeneralBattle *b) { lead(b)->snatch = 1; lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 5; }
/* Everyone is ill, a third hero too, a fourth has fainted. */
static void h_ward(C3GeneralBattle *b)
{
    b->party_count[0] = 4; p_reserves(b);
    for (unsigned i = 2; i < 4; ++i) { b->party[0][i] = b->party[0][0]; b->party[0][i].party_slot = (uint8_t)i; }
    b->party[0][3].hp = 0;
    for (unsigned s = 0; s < 2; ++s) for (unsigned i = 0; i < 4; ++i) { b->party[s][i].status = C3_GB_TOXIC; b->party[s][i].toxic_count = 3; }
    lead(b)->status = C3_GB_BURN; partner(b)->status = C3_GB_SLEEP; partner(b)->status_turns = 5; bench(b, 0, 2)->status = C3_GB_FREEZE;
    if (h_more) h_more(b);
}
static void h_deaf_lead(C3GeneralBattle *b) { lead(b)->ability = 0x2B; }
static void h_deaf_partner(C3GeneralBattle *b) { partner(b)->ability = 0x2B; }
static void h_deaf_bench(C3GeneralBattle *b) { bench(b, 0, 2)->ability = 0x2B; }
static void h_deaf_copied(C3GeneralBattle *b) { partner(b)->ability = 0x2B; partner(b)->own_ability = 0x0C + 1; }
static void h_deaf_lost(C3GeneralBattle *b) { partner(b)->ability = 0x0C; partner(b)->own_ability = 0x2B + 1; }
static void check_shares_and_cures(C3GeneralBattle *b)
{
    static C3GeneralBattle a;
    static const uint16_t made[5] = {91, 102, 135, 168, 193};
    for (unsigned i = 0; i < 5; ++i) CHECK(c3_general_effect_modelled(made[i]));
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0);
    flagged_row(237, 135, 1, 0, 0); flagged_row(220, 91, 0, 0, 0); flagged_row(262, 168, 0, 17, 0);
    pack.bytes[128 + 237 * 56 + 7] = pack.bytes[128 + 220 * 56 + 7] = pack.bytes[128 + 262 * 56 + 7] = 1;
    n_row(287, 193, 5); n_row(215, 102, 5); n_row(312, 102, 5);
    typed_row(68, 89, 1, 1, 1, 100); typed_row(243, 144, 1, 14, 1, 100); typed_row(119, 9, 0, 2, 1, 0); typed_row(117, 26, 1, 0, 5, 100);
    typed_row(289, 195, 0, 17, 1, 100); pack.bytes[128 + 289 * 56] = 4;
    guard = 0; h_more = NULL;

    {   /* Hidden Power is in all things the plain move its IVs make it. */
        static const struct { uint8_t ivs[6], type, power; } sets[] = {   /* HP, Attack, Defense, Sp. Atk, Sp. Def, Speed */
            {{0, 0, 0, 0, 0, 0}, 1, 30}, {{31, 31, 31, 31, 31, 31}, 17, 70}, {{1, 0, 1, 0, 1, 0}, 10, 30}, {{1, 0, 1, 0, 0, 0}, 2, 30},
            {{3, 3, 3, 2, 2, 3}, 4, 70}, {{2, 2, 3, 2, 3, 2}, 10, 70}, {{23, 22, 22, 23, 23, 24}, 13, 64},
            {{0, 0, 0, 0, 0, 1}, 2, 30}, {{0, 0, 0, 1, 0, 0}, 4, 30}, {{0, 0, 0, 0, 1, 0}, 8, 30}, {{0, 0, 0, 0, 0, 2}, 1, 35}, {{0, 0, 0, 2, 0, 0}, 1, 40}, {{0, 0, 0, 0, 2, 0}, 1, 50}, {{2, 0, 0, 0, 0, 0}, 1, 30}, {{0, 2, 0, 0, 0, 0}, 1, 31}, {{0, 0, 2, 0, 0, 0}, 1, 32}};
        static const Prep preps[] = {NULL, p_ghost, h_level, p_volt, p_flash, p_water, h_rain, h_stab, h_burnt, p_thick, s_mud, s_charged, p_walls, h_hustle};
        static const uint16_t foes[3] = {150, 68, 243};
        uint8_t *chart = pack.bytes + 128 + MOVES * 56 + SPECIES * 284;
        unsigned hits = 0, none = 0, back = 0;
        p16(chart + 1 * 44 + 8 + 7 * 2, 0x43);    /* Fighting has no effect on a Ghost */
        for (unsigned i = 0; i < sizeof sets / sizeof *sets; ++i) for (unsigned k = 0; k < sizeof preps / sizeof *preps; ++k) for (unsigned f = 0; f < 3; ++f) {
            const uint32_t seed = spread(i * 100 + k * 3 + f);
            flagged_row(33, 0, sets[i].power, sets[i].type, 0); pack.bytes[128 + 33 * 56 + 7] = 1;
            memcpy(h_ivs, sets[i].ivs, 6); h_more = preps[k];
            own_turn(&a, seed, 33, foes[f], h_iv, idle); own_turn(b, seed, 237, foes[f], h_iv, idle);
            int same = a.rng.draws == b->rng.draws && a.event_count == b->event_count && lead(&a)->hp == lead(b)->hp && mark(&a)->hp == mark(b)->hp && mark(b)->flash_fire == mark(&a)->flash_fire;
            for (uint32_t e = 0; same && e < a.event_count; ++e) same = a.events[e].kind == b->events[e].kind && a.events[e].damage == b->events[e].damage && (a.events[e].kind == C3_GB_EVENT_MOVE || !strcmp(a.events[e].text, b->events[e].text));
            if (!same) fprintf(stderr, "hidden power set %u prep %u foe %u\n", i, k, f);
            CHECK(same);
            hits += mark(b)->hp < 999; none += count_text(b, "It doesn't affect", -1); back += f && lead(b)->hp < 999;
        }
        CHECK(hits > 300 && none > 20 && back > 150);
        p16(chart + 1 * 44 + 8 + 7 * 2, 0x3f);
        /* Called by Mirror Move it goes by its user's IVs. */
        for (unsigned i = 0; i < 7; ++i) {
            flagged_row(33, 0, sets[i].power, sets[i].type, 0); pack.bytes[128 + 33 * 56 + 7] = 1;
            memcpy(h_ivs, sets[i].ivs, 6); h_more = h_mirror;
            const unsigned sp[4] = {90, 1, 2, 3}; const C3GeneralCommand c[2] = {{0, 0, 2}, idle};
            for (unsigned k = 0; k < 2; ++k) {C3GeneralBattle *w = k ? b : &a;
                setup(w, 7000 + i, sp, 2); lead(w)->moves[0] = 119; lead(w)->moves[1] = k ? 237 : 33; foes_use(w, 150); w->party[1][w->active[1][1]].hp = 0; h_iv(w);
                CHECK(c3_general_battle_turn(w, &pack, c, error));}
            CHECK(mark(&a)->hp == mark(b)->hp && mark(b)->hp < 999 && a.rng.draws == b->rng.draws && moved_by(b, 0) == 2);
        }
        h_more = NULL;
    }
    {   /* Pain Split: half of both together, no roll, no type. */
        static const struct { unsigned own, max, foe, foe_max, left, foe_left; } cases[] = {
            {100, 999, 41, 999, 70, 70}, {41, 999, 100, 999, 70, 70}, {100, 120, 900, 999, 120, 500}, {900, 999, 100, 120, 500, 120}, {5, 999, 4, 999, 4, 4}, {1, 999, 1, 999, 1, 1}, {500, 999, 500, 999, 500, 500}, {1, 999, 999, 999, 500, 500}};
        static const Prep preps[] = {NULL, p_ghost, p_dodgy};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) for (unsigned k = 0; k < 3; ++k) {
            h_own = cases[i].own; h_max = cases[i].max; h_foe = cases[i].foe; h_foe_max = cases[i].foe_max; h_more = preps[k];
            CHECK(own_draws(b, 7010 + i, 220, 150, h_split) == 0);
            CHECK(lead(b)->hp == cases[i].left && mark(b)->hp == cases[i].foe_left && mark(b)->mirror_move == 220 && mark(b)->mirror_from[0] == 220);
            int said = text_at(b, "The battlers shared their pain!"); CHECK(said > 1 && count_text(b, "The battlers shared", 2) == 1 && count_text(b, "regained", -1) == 0);
            const C3GeneralEvent *u = &b->events[said - 2], *t = &b->events[said - 1];
            CHECK(u->kind == C3_GB_EVENT_HP && u->target == 0 && t->kind == C3_GB_EVENT_HP && t->target == 2 && !u->text[0] && !t->text[0]);
            CHECK(u->damage == (cases[i].own > cases[i].left ? cases[i].own - cases[i].left : 0) && t->damage == (cases[i].foe > cases[i].foe_left ? cases[i].foe - cases[i].foe_left : 0));
        }
        h_own = 100; h_max = 999; h_foe = 900; h_foe_max = 999;
        h_more = k_shield; own_turn(b, 7020, 220, 150, h_split, idle); CHECK(lead(b)->hp == 100 && mark(b)->hp == 900 && count_text(b, "protected itself!", 2) == 1 && !mark(b)->mirror_move);
        h_more = h_gone; own_turn(b, 7021, 220, 150, h_split, idle); CHECK(lead(b)->hp == 100 && mark(b)->hp == 900 && count_text(b, "But it failed!", 0) == 1 && count_text(b, "missed", -1) == 0 && !mark(b)->mirror_move);
        h_more = h_aim; own_turn(b, 7022, 220, 150, h_split, idle); CHECK(lead(b)->hp == 500 && mark(b)->hp == 500);
        /* Counter and Mirror Coat do not see it, Bide does; only a loss. */
        h_more = NULL;
        for (unsigned k = 0; k < 2; ++k) { own_turn(b, 7023, 220, k ? 243 : 68, h_split, idle); CHECK(lead(b)->hp == 500 && mark(b)->hp == 500 && count_text(b, "But it failed!", 2) == 1); }
        h_more = h_bide; own_turn(b, 7024, 220, 117, h_split, idle); CHECK(mark(b)->hp == 500 && mark(b)->bide_damage == 400 && mark(b)->bide_by == 1);
        h_own = 900; h_foe = 100; own_turn(b, 7025, 220, 117, h_split, idle); CHECK(mark(b)->hp == 500 && mark(b)->bide && mark(b)->bide_damage == 0);
        h_more = NULL;
    }
    {   /* Memento: the user faints but when both stages are at their floor. */
        static const struct { int atk, spa; uint8_t ability, mist, guard; Prep more; uint8_t lives; int atk_left, spa_left; uint8_t lines, record; const char *said; } cases[] = {
            {0, 0, 0, 0, 0, NULL, 0, -2, -2, 2, 1, "ATTACK harshly fell!"}, {-5, 3, 0, 0, 0, NULL, 0, -6, 1, 2, 1, "SP. ATK harshly fell!"},
            {-6, 0, 0, 0, 0, NULL, 0, -6, -2, 1, 0, "SP. ATK harshly fell!"}, {0, -6, 0, 0, 0, NULL, 0, -2, -6, 1, 0, "ATTACK harshly fell!"},
            {-6, -6, 0, 0, 0, NULL, 1, -6, -6, 0, 0, "But it failed!"}, {-6, -6, 0x1D, 0, 0, NULL, 1, -6, -6, 0, 0, "But it failed!"}, {-6, -6, 0, 5, 0, NULL, 1, -6, -6, 0, 0, "But it failed!"},
            {0, 0, 0, 0, 1, NULL, 0, 0, 0, 0, 0, "protected itself!"}, {-6, -6, 0, 0, 1, NULL, 0, -6, -6, 0, 0, "protected itself!"},
            {0, 0, 0, 5, 0, NULL, 0, 0, 0, 0, 1, "is protected by MIST!"}, {0, 0, 0x1D, 0, 0, NULL, 0, 0, 0, 0, 1, "prevents stat loss!"}, {0, 0, 0x49, 0, 0, NULL, 0, 0, 0, 0, 1, "prevents stat loss!"},
            {0, 0, 0x34, 0, 0, NULL, 0, 0, -2, 1, 1, "prevents ATTACK loss!"}, {0, 0, 0, 0, 0, h_gone, 0, -2, -2, 2, 1, "ATTACK harshly fell!"}, {0, 0, 0, 0, 0, p_dodgy, 0, -2, -2, 2, 1, "ATTACK harshly fell!"}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            h_atk = cases[i].atk; h_spa = cases[i].spa; guard = cases[i].ability; h_mist = cases[i].mist; h_guard = cases[i].guard; h_more = cases[i].more;
            CHECK(own_draws(b, 7030 + i, 262, 150, h_memento) == 0);
            int ok = !!b->party[0][0].hp == cases[i].lives && mark(b)->stages[0] == cases[i].atk_left && mark(b)->stages[2] == cases[i].spa_left && count_text(b, "harshly fell!", 2) == cases[i].lines &&
                     count_text(b, cases[i].said, -1) == 1 && count_text(b, "won't go", -1) == 0 && count_text(b, "missed", -1) == 0 && count_text(b, "fainted!", 0) == !cases[i].lives &&
                     mark(b)->mirror_move == (cases[i].record ? 262 : 0) && !mark(b)->mirror_from[0] && mark(b)->hp == 999;
            if (!ok) fprintf(stderr, "memento case %u\n", i);
            CHECK(ok);
            if (cases[i].lives) continue;
            /* Its bar, the lines, then its faint. */
            int said = text_at(b, cases[i].said), faint = text_at(b, "HERO fainted!"), bar = -1;
            for (uint32_t e = 0; e < b->event_count && bar < 0; ++e) if (b->events[e].kind == C3_GB_EVENT_HP && b->events[e].target == 0) bar = (int)e;
            CHECK(bar > 0 && b->events[bar - 1].kind == C3_GB_EVENT_MOVE && b->events[bar].damage == 999 && bar < said && said < faint && b->events[faint].kind == C3_GB_EVENT_FAINT);
        }
        h_atk = h_spa = h_mist = h_guard = 0; guard = 0; h_more = p_alone;
        own_turn(b, 7050, 262, 150, h_memento, idle); CHECK(b->outcome == C3_GB_LOST);
        own_turn(b, 7051, 150, 262, NULL, idle); CHECK(b->outcome == C3_GB_WON && !b->party[1][0].hp + !b->party[1][1].hp == 2 && lead(b)->stages[0] + partner(b)->stages[0] == -2);
        h_more = NULL;
    }
    {   /* Refresh: poison, burn and paralysis, the thief's own if stolen. */
        static const struct { uint8_t status, cured; } cases[] = {{C3_GB_POISON, 1}, {C3_GB_TOXIC, 1}, {C3_GB_BURN, 1}, {C3_GB_PARALYSIS, 1}, {0, 0}};
        for (unsigned i = 0; i < 5; ++i) {
            uint32_t seed = 7060; h_status = cases[i].status;
            do own_turn(b, ++seed, 287, 150, h_ill, idle); while (count_text(b, "is paralyzed!", 0));   /* one in four cannot move */
            CHECK(!lead(b)->status && count_text(b, "HERO's status returned\nto normal!", 0) == cases[i].cured && count_text(b, "But it failed!", 0) == !cases[i].cured && lead(b)->hp == 999);
            CHECK(lead(b)->toxic_count == (cases[i].cured ? 0 : 5));
        }
        h_status = C3_GB_BURN; own_turn(b, 7070, 289, 287, h_ill_thief, idle); CHECK(!lead(b)->status && mark(b)->status == C3_GB_POISON && count_text(b, "status returned", 0) == 1);
        h_status = 0; own_turn(b, 7071, 289, 287, h_ill_thief, idle); CHECK(mark(b)->status == C3_GB_POISON && count_text(b, "But it failed!", 0) == 1);
        own_turn(b, 7072, 150, 287, h_nap_thief, idle); CHECK(lead(b)->status == C3_GB_SLEEP && count_text(b, "But it failed!", 0) == 1);
    }
    {   /* The bells: the whole side, and Soundproof for Heal Bell alone. */
        static const struct { uint16_t move; Prep more; uint8_t left, lead_says, partner_says; } cases[] = {   /* left: bits of who stays ill */
            {215, NULL, 0, 0, 0}, {312, NULL, 0, 0, 0}, {215, h_deaf_lead, 1, 1, 0}, {215, h_deaf_partner, 2, 0, 1}, {215, h_deaf_bench, 4, 0, 0},
            {312, h_deaf_lead, 0, 0, 0}, {312, h_deaf_partner, 0, 0, 0}, {312, h_deaf_bench, 0, 0, 0}, {215, h_deaf_copied, 0, 0, 1}, {215, h_deaf_lost, 0, 0, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            h_more = cases[i].more; CHECK(own_draws(b, 7080 + i, cases[i].move, 150, h_ward) == 0);
            const C3GeneralMon *m[3] = {lead(b), partner(b), bench(b, 0, 2)}; unsigned left = 0;
            for (unsigned k = 0; k < 3; ++k) { left |= (unsigned)!!m[k]->status << k; CHECK(m[k]->status || (!m[k]->toxic_count && !m[k]->status_turns)); }
            const char *line = cases[i].move == 215 ? "A bell chimed!" : "A soothing aroma wafted through\nthe area!";
            if (left != cases[i].left) fprintf(stderr, "bell case %u: %u\n", i, left);
            CHECK(left == cases[i].left && count_text(b, line, 0) == 1 && bench(b, 0, 3)->status == C3_GB_TOXIC);
            CHECK(count_text(b, "'s Soundproof\nblocks", 0) == cases[i].lead_says && count_text(b, "'s Soundproof\nblocks", 1) == cases[i].partner_says);
            for (unsigned k = 0; k < 4; ++k) CHECK(b->party[1][k].status == C3_GB_TOXIC || !b->party[1][k].hp);
        }
        h_more = NULL;
        own_turn(b, 7095, 215, 150, NULL, idle); CHECK(count_text(b, "A bell chimed!", 0) == 1 && count_text(b, "failed", -1) == 0);
        own_turn(b, 7096, 289, 215, h_ward, idle); CHECK(!lead(b)->status && !partner(b)->status && !bench(b, 0, 2)->status && mark(b)->status == C3_GB_TOXIC && count_text(b, "A bell chimed!", 0) == 1);
    }
}
/* Vital Throw, Flame Wheel and the thaw by Fire moves, Snore, Imprison,
 * Skill Swap (#120). */
static uint8_t q_status, q_turns, q_own, q_foe;
static void q_state(C3GeneralBattle *b) { lead(b)->status = q_status; lead(b)->status_turns = q_turns; if (h_more) h_more(b); }
static void q_blind(C3GeneralBattle *b) { lead(b)->stages[5] = -6; mark(b)->stages[6] = 6; }
static void q_ice(C3GeneralBattle *b) { mark(b)->status = C3_GB_FREEZE; mark(b)->stats[5] = 200; if (h_more) h_more(b); }
static void q_shield(C3GeneralBattle *b) { mark(b)->protect = 1; }
static void q_flinch(C3GeneralBattle *b) { lead(b)->flinch = 1; }
static void q_early(C3GeneralBattle *b) { lead(b)->ability = 0x30; }
static void q_din(C3GeneralBattle *b) { partner(b)->uproar = 1; partner(b)->uproar_count = 3; }
static void q_deaf(C3GeneralBattle *b) { mark(b)->ability = 0x2B; }
static void q_focus(C3GeneralBattle *b) { mark(b)->ability = 0x27; }
static void q_dust(C3GeneralBattle *b) { mark(b)->ability = 0x13; }
static void q_veil(C3GeneralBattle *b) { b->safeguard[1] = 5; }
static void q_weak(C3GeneralBattle *b) { mark(b)->hp = 1; }
static void q_fire_iv(C3GeneralBattle *b) { static const uint8_t iv[6] = {1, 0, 1, 0, 1, 0}; memcpy(lead(b)->ivs, iv, 6); }
static void q_alone_moves(C3GeneralBattle *b) { for (unsigned k = 1; k < 4; ++k) lead(b)->moves[k] = 0; }
static void q_unshared(C3GeneralBattle *b)
{
    /* Only the fainted foe, and the user's partner, know its moves. */
    q_alone_moves(b); lead(b)->moves[1] = 2;
    for (unsigned k = 1; k < 4; ++k) mark(b)->moves[k] = 0;
}
static void q_shared(C3GeneralBattle *b) { q_unshared(b); mark(b)->moves[3] = 2; mark(b)->pp[3] = 0; }
static void q_blank(C3GeneralBattle *b) { q_unshared(b); lead(b)->moves[1] = 0x163; mark(b)->moves[3] = 0x163; }
static void q_twice(C3GeneralBattle *b) { q_shared(b); lead(b)->imprison = 1; }
static void q_known(C3GeneralBattle *b) { lead(b)->moves[1] = mark(b)->moves[0]; }
static void q_rolling(C3GeneralBattle *b) { q_known(b); mark(b)->fury = 2; }
static void q_swap(C3GeneralBattle *b) { lead(b)->ability = q_own; mark(b)->ability = q_foe; if (h_more) h_more(b); }
static void q_ill(C3GeneralBattle *b)
{
    lead(b)->status = C3_GB_TOXIC; lead(b)->toxic_count = 3; mark(b)->status = C3_GB_BURN;
    partner(b)->ability = 0x11; partner(b)->status = C3_GB_POISON;
}
/* The hero's plain copy of a hit, for what a new effect shares with it. */
static int same_turn(const C3GeneralBattle *a, const C3GeneralBattle *b)
{
    int same = a->rng.draws == b->rng.draws && a->event_count == b->event_count;
    for (uint32_t e = 0; same && e < a->event_count; ++e)
        same = a->events[e].kind == b->events[e].kind && a->events[e].damage == b->events[e].damage && (a->events[e].kind == C3_GB_EVENT_MOVE || !strcmp(a->events[e].text, b->events[e].text));
    return same;
}
static void check_sleep_and_seals(C3GeneralBattle *b)
{
    static C3GeneralBattle a;
    static const uint16_t made[5] = {78, 92, 125, 191, 192};
    uint8_t *rows = pack.bytes + 128;
    for (unsigned i = 0; i < 5; ++i) CHECK(c3_general_effect_modelled(made[i]));
    typed_row(150, 85, 0, 0, 5, 0); typed_row(33, 0, 60, 0, 0, 100); rows[33 * 56 + 7] = 1;
    h_more = NULL; guard = 0;

    {   /* Vital Throw: last, and it finds anything in sight. */
        flagged_row(233, 78, 70, 1, 0); rows[233 * 56] = 0xff; rows[233 * 56 + 7] = 1;
        for (uint32_t i = 0; i < 40; ++i) {
            own_turn(b, spread(i), 233, 150, q_blind, idle);
            CHECK(mark(b)->hp < 999 && count_text(b, "missed", -1) == 0);
            int foe = -1, own = -1;
            for (uint32_t e = 0; e < b->event_count; ++e) if (b->events[e].kind == C3_GB_EVENT_MOVE) { if (b->events[e].actor == 2) foe = (int)e; if (b->events[e].actor == 0) own = (int)e; }
            CHECK(foe >= 0 && foe < own);
        }
        rows[150 * 56] = 0xfa; own_turn(b, 7200, 233, 150, h_gone, idle); rows[150 * 56] = 0; CHECK(mark(b)->hp == 999 && count_text(b, "attack missed!", 2) == 1);
        own_turn(b, 7201, 233, 150, q_shield, idle); CHECK(mark(b)->hp == 999 && count_text(b, "protected itself!", 2) == 1);
    }
    {   /* Flame Wheel is a burning hit, and more when its user is frozen. */
        static const Prep preps[] = {NULL, q_dust, q_veil, q_shield, p_flash, p_ghost, p_water, h_burnt};
        unsigned burns = 0;
        for (unsigned i = 0; i < 8; ++i) for (uint32_t k = 0; k < 40; ++k) {
            const uint8_t chance = k & 1 ? 100 : 30;
            flagged_row(33, 4, 60, 10, 0); flagged_row(172, 125, 60, 10, 0);
            rows[33 * 56 + 5] = rows[172 * 56 + 5] = chance; rows[33 * 56 + 7] = rows[172 * 56 + 7] = 1;
            own_turn(&a, spread(k), 33, 150, preps[i], idle); own_turn(b, spread(k), 172, 150, preps[i], idle);
            if (!same_turn(&a, b)) fprintf(stderr, "flame wheel prep %u seed %u\n", i, k);
            CHECK(same_turn(&a, b) && mark(&a)->status == mark(b)->status); burns += mark(b)->status == C3_GB_BURN;
        }
        CHECK(burns > 60);
        unsigned chance = 0, move = 0, solid = 0;
        h_more = NULL; q_status = C3_GB_FREEZE; q_turns = 0;
        for (uint32_t k = 0; k < 60; ++k) {
            own_turn(b, spread(k), 172, 150, q_state, idle);
            const unsigned by = count_text(b, "HERO was defrosted by\n", 0), alone = count_text(b, "HERO was defrosted!", 0);
            CHECK(!lead(b)->status && by + alone == 1 && moved_by(b, 0) == 1 && count_text(b, "frozen solid", -1) == 0 && mark(b)->hp < 999);
            CHECK(!by || text_at(b, "HERO was defrosted by\n") == 0);
            chance += alone; move += by;
            own_turn(b, spread(k), 33, 150, q_state, idle);   /* another Fire move is not enough */
            const unsigned stuck = count_text(b, "HERO is frozen solid!", 0);
            CHECK(stuck == alone * 0 + by && stuck == (lead(b)->status == C3_GB_FREEZE) && moved_by(b, 0) == !stuck); solid += stuck;
        }
        CHECK(chance > 3 && chance < 25 && move > 35 && solid == move);
        /* Whatever stops the move before that leaves its user frozen. */
        h_more = q_flinch; solid = 0;
        for (uint32_t k = 0; k < 20; ++k) {
            own_turn(b, spread(k), 172, 150, q_state, idle);
            CHECK(count_text(b, "flinched!", 0) == 1 && moved_by(b, 0) == 0 && count_text(b, "defrosted by", -1) == 0); solid += lead(b)->status == C3_GB_FREEZE;
        }
        CHECK(solid > 10);
        h_more = NULL;
    }
    {   /* A frozen target a Fire move hurt thaws. */
        static const struct { uint16_t effect, power; uint8_t type; Prep more; uint8_t thaws; } cases[] = {
            {0, 40, 10, NULL, 1}, {0, 40, 0, NULL, 0}, {0, 40, 11, NULL, 0}, {125, 40, 10, NULL, 1}, {4, 40, 10, NULL, 1}, {0, 40, 10, q_shield, 0}, {0, 40, 10, p_flash, 1},
            {0, 40, 10, q_weak, 0}, {135, 1, 0, q_fire_iv, 0}, {135, 1, 10, q_fire_iv, 1}, {167, 0, 10, NULL, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            unsigned seen = 0; h_more = cases[i].more;
            flagged_row(34, cases[i].effect, cases[i].power, cases[i].type, 0); rows[34 * 56 + 5] = 100; rows[34 * 56 + 7] = 1;
            for (uint32_t k = 0; k < 60 && seen < 12; ++k) {
                own_turn(b, spread(k), 34, 150, q_ice, idle);   /* the foe tried first */
                if (count_text(b, "is frozen solid!", 2) != 1 || count_text(b, "critical", -1)) continue;
                ++seen;
                int ok = count_text(b, "was defrosted!", 2) == cases[i].thaws && (cases[i].more == q_weak || mark(b)->status == (cases[i].thaws ? 0 : C3_GB_FREEZE));
                if (!ok) fprintf(stderr, "thaw case %u\n", i);
                CHECK(ok);
            }
            CHECK(seen == 12);
        }
        /* Both foes: each at its own exchange's end. */
        h_more = NULL; typed_row(34, 0, 40, 10, 4, 100); unsigned both = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            const unsigned sp[4] = {90, 1, 200, 201}; const C3GeneralCommand c[2] = {{0, 0, 2}, idle};
            setup(b, spread(k), sp, 2); lead(b)->moves[0] = 34; foes_use(b, 150);
            for (unsigned q = 0; q < 2; ++q) bench(b, 1, q)->status = C3_GB_FREEZE;
            CHECK(c3_general_battle_turn(b, &pack, c, error) && !bench(b, 1, 0)->status && !bench(b, 1, 1)->status);
            if (count_text(b, "is frozen solid!", -1) != 2) continue;
            ++both; int first = -1, second = -1, hit = -1;
            for (uint32_t e = 0; e < b->event_count; ++e) {
                if (strstr(b->events[e].text, "was defrosted!")) { if (first < 0) first = (int)e; else second = (int)e; }
                if (b->events[e].kind == C3_GB_EVENT_HP) hit = (int)e;
            }
            CHECK(first >= 0 && first < hit && hit < second && b->events[first].target != b->events[second].target);
        }
        CHECK(both > 10);
    }
    {   /* Snore: only in its user's sleep. */
        static const struct { uint8_t status, turns; Prep more; uint8_t left, turns_left; const char *said; uint8_t asleep, hits; } cases[] = {
            {C3_GB_SLEEP, 5, NULL, C3_GB_SLEEP, 4, "HERO is fast asleep.", 1, 1}, {C3_GB_SLEEP, 2, NULL, C3_GB_SLEEP, 1, "HERO is fast asleep.", 1, 1}, {C3_GB_SLEEP, 1, NULL, 0, 0, "HERO woke up!", 0, 0},
            {0, 0, NULL, 0, 0, "But it failed!", 0, 0}, {C3_GB_SLEEP, 3, q_early, C3_GB_SLEEP, 1, "HERO is fast asleep.", 1, 1}, {C3_GB_SLEEP, 2, q_early, 0, 0, "But it failed!", 0, 0},
            {C3_GB_SLEEP, 5, q_din, 0, 0, "HERO woke up due to the UPROAR!", 0, 0}, {C3_GB_SLEEP, 5, q_shield, C3_GB_SLEEP, 4, "protected itself!", 1, 0}, {0, 0, q_shield, 0, 0, "But it failed!", 0, 0},
            {C3_GB_SLEEP, 5, q_deaf, C3_GB_SLEEP, 4, "Soundproof blocks", 0, 0}, {0, 0, q_deaf, 0, 0, "Soundproof blocks", 0, 0}, {C3_GB_SLEEP, 5, h_gone, C3_GB_SLEEP, 4, "attack missed!", 1, 0}};
        flagged_row(173, 92, 40, 0, 0); rows[173 * 56 + 5] = 30; rows[173 * 56 + 7] = rows[173 * 56 + 16] = 1;
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            q_status = cases[i].status; q_turns = cases[i].turns; h_more = cases[i].more;
            own_turn(b, 7300 + i, 173, 150, q_state, idle);
            const int failed = !cases[i].hits && cases[i].more != q_deaf && !cases[i].left;
            int ok = lead(b)->status == cases[i].left && lead(b)->status_turns == cases[i].turns_left && count_text(b, cases[i].said, -1) == 1 && count_text(b, "is fast asleep.", 0) == cases[i].asleep &&
                     (mark(b)->hp < 999) == cases[i].hits && count_text(b, "But it failed!", 0) == (unsigned)failed && moved_by(b, 0) == 1 && lead(b)->pp[0] == 29;
            if (!ok) fprintf(stderr, "snore case %u\n", i);
            CHECK(ok);
            if (cases[i].asleep) { int at = text_at(b, "HERO is fast asleep."); CHECK(b->events[at + 1].kind == C3_GB_EVENT_MOVE && b->events[at + 1].actor == 0); }
        }
        /* Another move of the same slot stays asleep; the flinch. */
        h_more = NULL; q_status = C3_GB_SLEEP; q_turns = 5;
        own_turn(b, 7320, 34, 150, q_state, idle); CHECK(moved_by(b, 0) == 0 && count_text(b, "is fast asleep.", 0) == 1 && lead(b)->pp[0] == 30);
        static const Prep preps[] = {NULL, q_focus, q_dust}; unsigned n[3] = {0};
        for (unsigned i = 0; i < 3; ++i) for (uint32_t k = 0; k < 200; ++k) { h_more = preps[i]; own_turn(b, spread(k), 173, 150, q_state, idle); n[i] += count_text(b, "flinched!", 2); }
        CHECK(n[0] > 40 && n[0] < 85 && !n[1] && !n[2]);
        h_more = NULL;
    }
    {   /* Imprison: when it takes. */
        static const struct { Prep prep; uint8_t works, up; } cases[] = {{NULL, 1, 1}, {q_unshared, 0, 0}, {q_shared, 1, 1}, {q_blank, 0, 0}, {q_twice, 0, 1}};
        n_row(286, 192, 5); rows[286 * 56 + 9] = 0;
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            CHECK(own_draws(b, 7400 + i, 286, 150, cases[i].prep) == 0 || cases[i].prep == q_twice);   /* there the plain turn is sealed */
            int ok = lead(b)->imprison == cases[i].up && count_text(b, "HERO sealed the\nopponent's move!", 0) == cases[i].works && count_text(b, "But it failed!", 0) == !cases[i].works;
            if (!ok) fprintf(stderr, "imprison case %u\n", i);
            CHECK(ok);
        }
        /* The same turn: the foe's choice comes to nothing and costs no PP. */
        own_turn(b, 7410, 286, 33, q_rolling, idle);
        CHECK(count_text(b, "can't use the\nsealed ", 2) == 1 && moved_by(b, 2) == 0 && mark(b)->pp[0] == 30 && lead(b)->hp == 999 && !mark(b)->fury && mark(b)->last_move == 0xFFFFu);
        /* Then its menu: the moves the user knows (now 286, 33, 3, 4). */
        char text[128]; unsigned legal;
        for (unsigned k = 0; k < 4; ++k) mark(b)->pp[k] = 30;
        mark(b)->moves[2] = 3; mark(b)->moves[1] = 2; mark(b)->moves[3] = 0;
        legal = c3_general_battle_legal_moves(b, &pack, 2); CHECK(legal == 2);
        CHECK(c3_general_battle_move_refusal(b, &pack, 2, 0, text, sizeof text) == 4 && strstr(text, " can't use the\nsealed ") && strchr(text, '!'));
        mark(b)->taunt = 2; p16(rows + 3 * 56 + 22, 0); CHECK(c3_general_battle_move_refusal(b, &pack, 2, 2, text, sizeof text) == 4);
        mark(b)->pp[2] = 0; CHECK(c3_general_battle_move_refusal(b, &pack, 2, 2, text, sizeof text) == 6); mark(b)->taunt = 0;
        CHECK(c3_general_battle_legal_moves(b, &pack, 0) == 15 && c3_general_battle_legal_moves(b, &pack, 1) == 15);   /* not its own side */
        mark(b)->moves[1] = 0; CHECK(c3_general_battle_legal_moves(b, &pack, 2) == 0);
        lead(b)->moves[1] = 0; CHECK(c3_general_battle_legal_moves(b, &pack, 2) == 1); lead(b)->moves[1] = 33; mark(b)->pp[2] = 30;
        {   /* Struggle is never sealed; a fainted or switched user seals nothing. */
            C3GeneralCommand c[2] = {{0, 2, 2}, idle};
            lead(b)->hp = 0; CHECK(c3_general_battle_legal_moves(b, &pack, 2) == 5); lead(b)->hp = 999;
            CHECK(c3_general_battle_legal_moves(b, &pack, 2) == 0 && c3_general_battle_turn(b, &pack, c, error) && moved_by(b, 2) == 1 && count_text(b, "sealed", -1) == 0 && lead(b)->imprison);
        }
        const unsigned sp[4] = {90, 1, 2, 3}; const C3GeneralCommand go[2] = {{0, 0, 2}, idle}, away[2] = {{1, 2, 0}, idle};
        setup(b, 7411, sp, 4); lead(b)->moves[0] = 286; foes_use(b, 150); CHECK(c3_general_battle_turn(b, &pack, go, error) && lead(b)->imprison);
        const uint32_t before = c3_general_battle_hash(b); lead(b)->imprison = 0; CHECK(c3_general_battle_hash(b) != before); lead(b)->imprison = 1;
        const unsigned was = b->active[0][0];
        CHECK(c3_general_battle_turn(b, &pack, away, error) && b->active[0][0] != was && !b->party[0][was].imprison && !lead(b)->imprison);
    }
    {   /* Skill Swap. */
        static const struct { uint8_t own, foe; Prep more; uint8_t works; const char *said; } cases[] = {
            {0x0C, 0x14, NULL, 1, "HERO swapped abilities\nwith its target!"}, {0, 0x14, NULL, 1, "swapped abilities"}, {0x0C, 0, NULL, 1, "swapped abilities"}, {0, 0, NULL, 0, "But it failed!"},
            {0x19, 0x14, NULL, 0, "But it failed!"}, {0x0C, 0x19, NULL, 0, "But it failed!"}, {0x0C, 0x14, q_blind, 1, "swapped abilities"}, {0x0C, 0x14, h_gone, 0, "But it failed!"}, {0x0C, 0x14, h_aim, 1, "swapped abilities"},
            {0x0C, 0x14, q_shield, 0, "protected itself!"}, {0x0C, 0x14, p_ghost, 1, "swapped abilities"}, {0x0C, 0x16, NULL, 1, "swapped abilities"}, {0x07, 0x07, NULL, 1, "swapped abilities"}};
        flagged_row(285, 191, 0, 14, 0); rows[285 * 56 + 7] = 1;
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            q_own = cases[i].own; q_foe = cases[i].foe; h_more = cases[i].more;
            CHECK(own_draws(b, 7500 + i, 285, 150, q_swap) == 0);
            const uint8_t w = cases[i].works;
            int ok = lead(b)->ability == (w ? q_foe : q_own) && mark(b)->ability == (w ? q_own : q_foe) && lead(b)->own_ability == (w ? q_own + 1 : 0) && mark(b)->own_ability == (w ? q_foe + 1 : 0) &&
                     count_text(b, cases[i].said, -1) == 1 && count_text(b, "missed", -1) == 0 && !mark(b)->stages[0] && !lead(b)->stages[0] && count_text(b, "swapped", 2) == w;
            if (!ok) fprintf(stderr, "skill swap case %u\n", i);
            CHECK(ok && mark(b)->mirror_move == (w ? 285 : 0));
        }
        /* A Role Play that failed is no more copied than a failed Skill Swap. */
        flagged_row(272, 178, 0, 14, 0); h_more = NULL; q_own = 0x0C;
        for (unsigned k = 0; k < 2; ++k) { q_foe = k ? 0x14 : 0x19; own_turn(b, 7515 + k, 272, 150, q_swap, idle); CHECK(mark(b)->mirror_move == (k ? 272 : 0) && count_text(b, "But it failed!", 0) == !k); }
        /* Swapped back, each still knows its own; switching out restores it. */
        const unsigned sp[4] = {90, 1, 2, 3}; const C3GeneralCommand go[2] = {{0, 0, 2}, idle}, away[2] = {{1, 2, 0}, idle};
        h_more = NULL; q_own = 0x0C; q_foe = 0x14; setup(b, 7520, sp, 4); lead(b)->moves[0] = 285; foes_use(b, 150); q_swap(b);
        CHECK(c3_general_battle_turn(b, &pack, go, error) && lead(b)->ability == 0x14 && c3_general_battle_turn(b, &pack, go, error) && lead(b)->ability == 0x0C && mark(b)->ability == 0x14);
        CHECK(lead(b)->own_ability == 0x0D && mark(b)->own_ability == 0x15 && c3_general_battle_turn(b, &pack, go, error) && lead(b)->ability == 0x14);
        CHECK(c3_general_battle_turn(b, &pack, away, error) && b->party[0][0].ability == 0x0C && !b->party[0][0].own_ability && mark(b)->ability == 0x0C);
        /* All out are cured by the ability they have now. */
        q_own = 0x29; q_foe = 0x11; h_more = q_ill; own_turn(b, 7530, 285, 150, q_swap, idle);
        CHECK(!lead(b)->status && !lead(b)->toxic_count && !mark(b)->status && !partner(b)->status);
        CHECK(count_text(b, "Immunity\ncured its poison problem!", 0) == 1 && count_text(b, "Immunity\ncured its poison problem!", 1) == 1 && count_text(b, "Water Veil\ncured its burn problem!", 2) == 1);
        h_more = NULL;
    }
}

/* Magic Coat (183, fn_80214E50 / fight_range_80229C28.c:277) (#120). */
static uint16_t g_partner;
static void g_known(C3GeneralBattle *b) { p_alone(b); mark(b)->last_move = 77; if (h_more) h_more(b); }
static void g_with(C3GeneralBattle *b) { partner(b)->moves[1] = g_partner; partner(b)->last_move = 77; if (h_more) h_more(b); }
static void g_worn(C3GeneralBattle *b) { lead(b)->coat = 1; if (h_more) h_more(b); }
static void g_foe_guard(C3GeneralBattle *b) { p_alone(b); mark(b)->ability = guard; if (h_more) h_more(b); }
static void g_foe_mist(C3GeneralBattle *b) { b->mist[1] = 5; }
static void g_foe_veil(C3GeneralBattle *b) { b->safeguard[1] = 5; }
static void g_foe_dodgy(C3GeneralBattle *b) { p_alone(b); mark(b)->stages[6] = 6; }
static void g_foe_sharp(C3GeneralBattle *b) { p_alone(b); mark(b)->stages[5] = -6; lead(b)->stages[6] = 6; }
static void g_foe_mirror(C3GeneralBattle *b) { p_alone(b); mark(b)->mirror_move = 92; mark(b)->last_move = 77; }
static C3GeneralMon *other_foe(C3GeneralBattle *b) { return &b->party[1][b->active[1][1]]; }
static void check_magic_coat(C3GeneralBattle *b)
{
    static C3GeneralBattle a;
    uint8_t *rows = pack.bytes + 128;
    CHECK(c3_general_effect_modelled(183));
    typed_row(277, 183, 0, 14, 1, 100); rows[277 * 56] = 4;
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0); typed_row(119, 9, 0, 2, 1, 0);
    flagged_row(92, 33, 0, 3, 0); flagged_row(45, 18, 0, 0, 4); flagged_row(43, 19, 0, 0, 4); flagged_row(207, 118, 0, 0, 0); flagged_row(269, 175, 0, 17, 0); flagged_row(212, 106, 0, 0, 0);
    flagged_row(281, 187, 0, 0, 0); flagged_row(73, 84, 0, 12, 0); flagged_row(47, 1, 0, 0, 0); flagged_row(109, 49, 0, 7, 0); flagged_row(261, 167, 0, 10, 0);
    static const uint16_t back[] = {92, 45, 43, 207, 212, 281, 73, 47, 109, 261};
    for (unsigned i = 0; i < sizeof back / sizeof *back; ++i) rows[back[i] * 56 + 7] = rows[back[i] * 56 + 8] = 1;
    rows[47 * 56 + 16] = rows[45 * 56 + 16] = 1; rows[269 * 56 + 7] = 1;
    h_more = NULL; guard = 0;

    {   /* The move, its PP and its line are the foe's; it falls on the foe. */
        own_turn(b, 7600, 277, 92, g_known, idle);
        int up = text_at(b, "HERO shrouded itself\nin "), sent = text_at(b, "Foe FOE's ");
        CHECK(up > 0 && b->events[up].target == 0 && sent > up && strstr(b->events[sent].text, "\nwas bounced back by MAGIC COAT!") && b->events[sent].actor == 2 && b->events[sent].target == 0);
        CHECK(b->events[sent - 1].kind == C3_GB_EVENT_MOVE && b->events[sent - 1].actor == 2 && moved_by(b, 0) == 1 && moved_by(b, 2) == 1);
        CHECK(!lead(b)->status && mark(b)->status == C3_GB_TOXIC && mark(b)->own_pp[0] == 29 && lead(b)->pp[0] == 29 && !lead(b)->coat);
        CHECK(lead(b)->last_move == 92 && mark(b)->last_move == 77 && mark(b)->mirror_move == 92 && mark(b)->mirror_from[0] == 92 && !lead(b)->mirror_move);
        vol_again(b, 1); CHECK(count_text(b, "bounced back", -1) == 0 && !lead(b)->status == !count_text(b, "HERO is badly", -1));
    }
    {   /* The 40 are named by row byte 8: Taunt goes through, coat kept up. */
        own_turn(b, 7601, 277, 269, g_known, idle);
        CHECK(lead(b)->taunt && !mark(b)->taunt && count_text(b, "bounced back", -1) == 0 && !lead(b)->coat && mark(b)->last_move == 269);
        /* The turn's end takes it off. */
        mark(b)->moves[0] = 92; mark(b)->own_moves[0] = 92; lead(b)->taunt = 0; vol_again(b, 1); CHECK(lead(b)->status == C3_GB_TOXIC && count_text(b, "bounced back", -1) == 0);
    }
    {   /* Nobody left to act: it fails. */
        own_turn(b, 7602, 277, 150, n_last, idle); rows[150 * 56] = 0; CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "shrouded", -1) == 0 && lead(b)->pp[0] == 29);
        rows[150 * 56] = 5; own_turn(b, 7602, 277, 150, NULL, idle); rows[150 * 56] = 0; CHECK(count_text(b, "shrouded", 0) == 1);
        CHECK(own_draws(b, 7603, 277, 150, NULL) == 0 && !mark(b)->mirror_move);
    }
    {   /* Somebody Roar has just brought in has no turn left. */
        const unsigned sp[4] = {90, 1, 2, 3}; unsigned seen = 0;
        typed_row(46, 28, 0, 0, 0, 0); rows[46 * 56] = 5;
        for (uint32_t seed = 1; seed < 40; ++seed) {
            setup(b, seed, sp, 3); lead(b)->moves[0] = 277; other_foe(b)->hp = 0; foes_use(b, 46);
            const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            if (dragged_at(b, 1) != 1 || b->active[0][0] != 0) continue;
            ++seen; CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "shrouded", -1) == 0);
        }
        CHECK(seen > 5);
    }
    {   /* Everything after the return asks about the new pair. */
        static const struct { uint16_t move; uint8_t ability; Prep more; const char *said; int8_t hits; } cases[] = {
            {92, 0, NULL, "badly poisoned", 1}, {47, 0, NULL, "fell asleep", 1}, {109, 0, NULL, "became confused", 1}, {261, 0, NULL, "was burned", 1}, {73, 0, NULL, "was seeded", 1}, {281, 0, NULL, "drowsy", 1}, {207, 0, NULL, "became confused", 1}, {212, 0, NULL, "escape", 1},
            {92, 0x11, NULL, "Immunity", 0}, {47, 0x2B, NULL, "Soundproof blocks", 0}, {92, 0, g_foe_veil, "SAFEGUARD", 0}, {45, 0, g_foe_mist, "MIST", 0}, {45, 0x1D, NULL, "prevents stat loss", 0}, {92, 0, q_shield, "protected itself!", 0}, {92, 0, h_gone, "bounced back", 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            guard = cases[i].ability; h_more = cases[i].more;
            own_turn(b, 7610 + i, 277, cases[i].move, g_foe_guard, idle);
            C3GeneralMon *m = mark(b); unsigned got = m->status || m->confusion || m->seeded_by || m->yawn || m->trapped_by || m->stages[0];
            const C3GeneralMon *l = lead(b); unsigned self = l->status || l->confusion || l->seeded_by || l->yawn || l->trapped_by || l->stages[0];
            int ok = got == (unsigned)cases[i].hits && !self && count_text(b, cases[i].said, -1) == 1 && count_text(b, "bounced back", 0) == 1 && (!got || m->mirror_move == cases[i].move);
            if (!ok) { fprintf(stderr, "coat case %u: got %u self %u mirror %u\n", i, got, self, m->mirror_move); for (uint32_t e = 0; e < b->event_count; ++e) fprintf(stderr, "case ev %u>%u %s\n", b->events[e].actor, b->events[e].target, b->events[e].text); }
            CHECK(ok);
        }
        guard = 0; h_more = NULL;
        /* The holder's Soundproof still comes first, and keeps the coat. */
        h_more = h_deaf_lead; own_turn(b, 7630, 277, 47, g_known, idle); h_more = NULL; CHECK(count_text(b, "Soundproof blocks", 0) == 1 && count_text(b, "bounced back", -1) == 0);
        /* One accuracy roll, with the holder's accuracy and the foe's evasion. */
        unsigned miss = 0;
        for (uint32_t k = 0; k < 60; ++k) {
            own_turn(&a, spread(k), 150, 92, p_alone, idle); own_turn(b, spread(k), 277, 92, p_alone, idle);
            CHECK(a.rng.draws == b->rng.draws && lead(&a)->status == mark(b)->status);
            h_more = NULL; own_turn(b, spread(k), 277, 92, g_foe_dodgy, idle); miss += count_text(b, "HERO's attack missed!", 2);
            own_turn(b, spread(k), 277, 92, g_foe_sharp, idle); CHECK(mark(b)->status == C3_GB_TOXIC);
        }
        CHECK(miss > 25 && miss < 55);
    }
    {   /* A called move goes back by its own name; its chooser's last move
         * stays the one before. */
        own_turn(b, 7640, 277, 119, g_foe_mirror, idle);
        CHECK(mark(b)->status == C3_GB_TOXIC && lead(b)->last_move == 92 && mark(b)->last_move == 77 && mark(b)->mirror_from[0] == 92 && count_text(b, "bounced back", 0) == 1);
        /* A partner's move is sent back too. */
        g_partner = 207; const C3GeneralCommand at_lead = {0, 1, 0};
        own_turn(b, 7641, 277, 150, g_with, at_lead);
        CHECK(partner(b)->confusion && partner(b)->stages[0] == 2 && !lead(b)->confusion && !lead(b)->stages[0] && partner(b)->last_move == 77 && lead(b)->last_move == 207 && partner(b)->mirror_move == 207 && !partner(b)->mirror_from[0]);
    }
    {   /* A move at both foes: who it reaches in the end. coat: bits of the
         * positions that wear one; the foe at 2 growls. */
        static const struct { uint8_t coat; int8_t atk[4]; uint8_t sent, moved; } cases[] = {
            {0, {-1, -1, 0, 0}, 0, 0}, {1, {0, 0, -1, -1}, 1, 0}, {2, {-1, 0, -1, 0}, 1, 1}, {3, {0, 0, -1, -1}, 1, 0}, {1 | 8, {-1, 0, -1, 0}, 2, 2}, {2 | 8, {-1, 0, -1, 0}, 1, 1}, {8, {-1, -1, 0, 0}, 0, 0}};
        const unsigned sp[4] = {1, 2, 90, 3}; const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            setup(b, 7650 + i, sp, 2); foes_use(b, 45); lead(b)->moves[0] = 150; mark(b)->last_move = 77; other_foe(b)->moves[0] = 150;
            C3GeneralMon *m[4] = {lead(b), partner(b), mark(b), other_foe(b)};
            for (unsigned q = 0; q < 4; ++q) { m[q]->coat = cases[i].coat >> q & 1u; m[q]->stats[5] = (uint16_t)(q == 2 ? 200 : 10 + q); }
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            int ok = count_text(b, "bounced back", -1) == cases[i].sent;
            for (unsigned q = 0; q < 4; ++q) ok &= m[q]->stages[0] == cases[i].atk[q];
            ok &= m[2]->last_move == (cases[i].sent && cases[i].moved != 1 ? 77 : 45);
            if (!ok) { fprintf(stderr, "both-foes case %u: %d %d %d %d last %u\n", i, m[0]->stages[0], m[1]->stages[0], m[2]->stages[0], m[3]->stages[0], m[2]->last_move); for (uint32_t e = 0; e < b->event_count; ++e) fprintf(stderr, "case ev %u>%u %s\n", b->events[e].actor, b->events[e].target, b->events[e].text); }
            CHECK(ok);
        }
    }
    {   /* State: the hash, and leaving the field. */
        own_turn(b, 7660, 150, 150, NULL, idle); const uint32_t h = c3_general_battle_hash(b); lead(b)->coat = 1; CHECK(c3_general_battle_hash(b) != h);
        const unsigned sp[4] = {90, 1, 2, 3}; const C3GeneralCommand away[2] = {{1, 2, 0}, {0, 1, 0}};
        setup(b, 7661, sp, 4); foes_use(b, 92); mark(b)->pp[0] = 30; g_worn(b); const unsigned was = b->active[0][0];
        CHECK(c3_general_battle_turn(b, &pack, away, error) && b->active[0][0] != was && !b->party[0][was].coat && count_text(b, "bounced back", -1) == 0);
    }
}

/* Dream Eater (8, 0x80376202), SmellingSalt (171, 0x80377E4A), Revenge (185,
 * fn_80215954), and Absorb's two lines (3, 0x80376091) (#120). */
static uint8_t w_status, w_first; static uint16_t w_other;
static void w_state(C3GeneralBattle *b)
{
    p_alone(b); mark(b)->status = w_status; mark(b)->status_turns = w_status == C3_GB_SLEEP ? 5 : 0; mark(b)->minimized = 1;
    if (h_more) h_more(b);
}
static void w_paid(C3GeneralBattle *b)
{
    p_alone(b); mark(b)->minimized = 1; C3GeneralMon *o = other_foe(b);
    if (w_other) { o->hp = 999; o->moves[0] = w_other; }
    if (w_first) mark(b)->stats[5] = 50;
}
static void w_faint(C3GeneralBattle *b) { mark(b)->hp = 1; }
static void w_floor(C3GeneralBattle *b) { lead(b)->stages[5] = -6; mark(b)->stages[6] = 6; }
static void w_dark(C3GeneralBattle *b) { mark(b)->types[0] = mark(b)->types[1] = 17; }
static void w_hurt(C3GeneralBattle *b) { lead(b)->hp = 500; }
static void w_ooze(C3GeneralBattle *b) { lead(b)->hp = 500; mark(b)->ability = 0x40; }
static void w_ooze_last(C3GeneralBattle *b) { lead(b)->hp = 1; mark(b)->hp = 1; mark(b)->ability = 0x40; }
static void w_grain(C3GeneralBattle *b) { lead(b)->hp = 500; mark(b)->hp = 1; }
static int gain_of(C3GeneralBattle *b) { return (int)lead(b)->hp - 500; }
static void check_dream_eater_and_payback(C3GeneralBattle *b)
{
    static C3GeneralBattle a;
    uint8_t *rows = pack.bytes + 128;
    CHECK(c3_general_effect_modelled(8) && c3_general_effect_modelled(171) && c3_general_effect_modelled(185));
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0);
    h_more = NULL; guard = 0;

    {   /* SmellingSalt: a plain hit, twice as hard on a paralysed target (as
         * Stomp is on a small one), which it cures. */
        flagged_row(33, 0, 60, 0, 0); flagged_row(23, 150, 60, 0, 0); flagged_row(265, 171, 60, 0, 0); rows[33 * 56 + 7] = rows[265 * 56 + 7] = 1;
        static const uint8_t others[] = {0, C3_GB_POISON, C3_GB_BURN};
        for (uint32_t k = 0; k < 60; ++k) {
            w_status = others[k % 3];
            own_turn(&a, spread(k), 33, 150, w_state, idle); own_turn(b, spread(k), 265, 150, w_state, idle);
            CHECK(same_turn(&a, b) && mark(b)->status == w_status);
            w_status = C3_GB_PARALYSIS; h_more = k % 3 == 1 ? q_dust : k % 3 == 2 ? q_veil : NULL;
            own_turn(&a, spread(k), 23, 150, w_state, idle); own_turn(b, spread(k), 265, 150, w_state, idle); h_more = NULL;
            const int cured = text_at(b, "Foe FOE was healed of\nparalysis!");
            CHECK(first_damage(b) > 60 && first_damage(b) == first_damage(&a) && !mark(b)->status && mark(&a)->status == C3_GB_PARALYSIS && cured > 0 && b->events[cured].target == 2);
        }
        static const struct { Prep more; int hurt; const char *said; } not[] = {{q_shield, 0, "protected itself!"}, {p_ghost, 0, "It doesn't affect"}, {h_gone, 0, "missed!"}, {w_floor, 0, "missed!"}, {w_faint, 1, "Foe FOE fainted!"}};
        for (unsigned i = 0; i < 5; ++i) {
            h_more = not[i].more; own_turn(b, 7731, 265, 150, w_state, idle);
            CHECK(count_text(b, "was healed of", -1) == 0 && count_text(b, not[i].said, -1) == 1 && !first_damage(b) == !not[i].hurt);
        }
        h_more = NULL;
    }
    {   /* Revenge: twice as hard on the position that hit its user last, by
         * either kind of move. */
        flagged_row(279, 185, 60, 1, 0); flagged_row(23, 150, 60, 1, 0); flagged_row(33, 0, 60, 1, 0); flagged_row(44, 0, 40, 0, 0); flagged_row(52, 0, 40, 10, 0);
        rows[279 * 56] = rows[23 * 56] = rows[33 * 56] = 0xfc;
        /* The target's move, the other foe's, and whether the target goes first. */
        static const struct { uint16_t its, other; uint8_t first, twice; } cases[] = {{150, 0, 0, 0}, {44, 0, 0, 1}, {52, 0, 0, 1}, {150, 44, 0, 0}, {150, 52, 0, 0}, {44, 44, 0, 1}, {44, 44, 1, 0}, {52, 52, 0, 1}, {52, 52, 1, 0}, {44, 52, 1, 1}, {52, 44, 1, 1}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) for (uint32_t k = 0; k < 8; ++k) {
            w_other = cases[i].other; w_first = cases[i].first;
            own_turn(&a, spread(k), cases[i].twice ? 23 : 33, cases[i].its, w_paid, idle); own_turn(b, spread(k), 279, cases[i].its, w_paid, idle);
            if (first_damage(&a) != first_damage(b)) fprintf(stderr, "revenge case %u: %u for %u\n", i, first_damage(b), first_damage(&a));
            CHECK(first_damage(b) && first_damage(&a) == first_damage(b));
        }
        w_other = 0; w_first = 0;
        for (unsigned i = 0; i < 2; ++i) for (uint32_t k = 0; k < 8; ++k) {   /* the foe's own move does it, and only for that turn */
            own_turn(&a, spread(k), 23, i ? 52 : 44, w_paid, idle); own_turn(b, spread(k), 279, i ? 52 : 44, w_paid, idle);
            CHECK(lead(b)->hp < 999 && first_damage(b) == first_damage(&a) && first_damage(b) > 45);
            mark(b)->moves[0] = 150; vol_again(b, 0); CHECK(first_damage(b) && first_damage(b) < 30);
        }
    }
    {   /* Dream Eater: a plain hit on a sleeper, half of it given back. */
        flagged_row(33, 0, 100, 14, 0); flagged_row(138, 8, 100, 14, 0); rows[33 * 56 + 7] = rows[138 * 56 + 7] = 1; w_status = C3_GB_SLEEP;
        for (uint32_t k = 0; k < 40; ++k) {
            h_more = w_hurt; own_turn(&a, spread(k), 33, 150, w_state, idle); own_turn(b, spread(k), 138, 150, w_state, idle);
            CHECK(first_damage(b) && first_damage(b) == first_damage(&a) && a.rng.draws == b->rng.draws && gain_of(b) == (int)first_damage(b) / 2 && gain_of(&a) == 0);
            const int line = text_at(b, "Foe FOE's dream was eaten!"); CHECK(line > 0 && b->events[line - 1].kind == C3_GB_EVENT_HP && b->events[line - 1].target == 0 && !b->events[line - 1].text[0]);
        }
        h_more = NULL; own_turn(b, 7740, 138, 150, w_state, idle); CHECK(count_text(b, "dream was eaten!", -1) == 1 && lead(b)->hp == lead(b)->max_hp);
        h_more = w_ooze; own_turn(b, 7741, 138, 150, w_state, idle); CHECK(gain_of(b) > 10 && count_text(b, "LIQUID OOZE", -1) == 0);
        h_more = w_grain; own_turn(b, 7742, 138, 150, w_state, idle);
        CHECK(lead(b)->hp == 501 && text_at(b, "dream was eaten!") > 0 && text_at(b, "dream was eaten!") < text_at(b, "Foe FOE fainted!"));
        uint8_t *dark = pack.bytes + pack.types_at + 14 * 44 + 8 + 17 * 2; const uint8_t was[2] = {dark[0], dark[1]}; dark[0] = 0; dark[1] = 0x43;
        h_more = w_dark; own_turn(b, 7743, 138, 150, w_state, idle); CHECK(count_text(b, "It doesn't affect", -1) == 1 && count_text(b, "dream", -1) == 0);
        dark[0] = was[0]; dark[1] = was[1];
        h_more = q_shield; own_turn(b, 7744, 138, 150, w_state, idle); CHECK(count_text(b, "protected itself!", 2) == 1 && count_text(b, "dream", -1) == 0);
        /* Awake: no draw, whatever hides or guards it, and Mirror Move has it. */
        static const Prep guards[] = {NULL, q_shield, h_gone, w_dark, w_floor};
        for (unsigned i = 0; i < 5; ++i) for (unsigned s = 0; s < 2; ++s) {
            w_status = s ? C3_GB_PARALYSIS : 0; h_more = guards[i];
            CHECK(own_draws(b, 7745 + i, 138, 150, w_state) == 0);
            CHECK(count_text(b, "Foe FOE wasn't affected!", 2) == 1 && !first_damage(b) && lead(b)->pp[0] == 29 && mark(b)->mirror_move == 138 && count_text(b, "missed", -1) + count_text(b, "protected itself", -1) == 0);
        }
        h_more = NULL;
    }
    {   /* Absorb: its own line, and Liquid Ooze turns it round. */
        flagged_row(71, 3, 40, 12, 0); w_status = 0;
        h_more = w_hurt; own_turn(&a, 7750, 71, 150, w_state, idle); h_more = w_ooze; own_turn(b, 7750, 71, 150, w_state, idle);
        CHECK(gain_of(&a) == (int)first_damage(&a) / 2 && gain_of(&a) > 3 && gain_of(b) == -gain_of(&a) && a.rng.draws == b->rng.draws);
        CHECK(count_text(&a, "Foe FOE had its energy\ndrained!", 2) == 1 && count_text(&a, "LIQUID OOZE", -1) == 0 && count_text(&a, "regained health", -1) == 0);
        const int suck = text_at(b, "It sucked up the LIQUID OOZE!"); CHECK(suck > 0 && b->events[suck - 1].kind == C3_GB_EVENT_HP && b->events[suck - 1].target == 0 && count_text(b, "drained!", -1) == 0);
        h_more = w_ooze_last; own_turn(b, 7751, 71, 150, w_state, idle);
        const int own = text_at(b, "HERO fainted!"), foe = text_at(b, "Foe FOE fainted!"); CHECK(own > text_at(b, "LIQUID OOZE!") && foe > own && count_text(b, "fainted!", -1) == 2);
        h_more = NULL; own_turn(b, 7752, 71, 150, w_state, idle); CHECK(count_text(b, "drained!", 2) == 1 && lead(b)->hp == lead(b)->max_hp);
    }
}

/* The jump kicks' crash (effect 45, 0x803768FE, fn_8021C900), Triple Kick
 * (104, 0x80377092) and what a missed roll says (fn_802284B0, fn_8022631C)
 * (#120). */
static Prep y_more; static unsigned y_hp;
static void y_armor(C3GeneralBattle *b) { p_alone(b); b->info.critical = 1; mark(b)->ability = 4; if (y_more) y_more(b); }
static void y_plain(C3GeneralBattle *b) { p_alone(b); b->info.critical = 1; if (y_more) y_more(b); }
static void y_ghost_shield(C3GeneralBattle *b) { p_ghost(b); q_shield(b); }
static void y_ghost_gone(C3GeneralBattle *b) { p_ghost(b); h_gone(b); }
static void y_ghost_floor(C3GeneralBattle *b) { p_ghost(b); w_floor(b); }
static void y_air_floor(C3GeneralBattle *b) { mark(b)->ability = 0x1A; w_floor(b); }
static void y_small(C3GeneralBattle *b) { q_shield(b); mark(b)->hp = mark(b)->max_hp = 21; }
static void y_tiny(C3GeneralBattle *b) { q_shield(b); mark(b)->hp = mark(b)->max_hp = 1; }
static void y_last(C3GeneralBattle *b) { q_shield(b); lead(b)->hp = 1; }
static void y_endures(C3GeneralBattle *b) { h_gone(b); mark(b)->protect = 2; mark(b)->hp = (uint16_t)y_hp; }
static void y_holds(C3GeneralBattle *b) { mark(b)->protect = 2; mark(b)->hp = 2; }
static void y_rough(C3GeneralBattle *b) { mark(b)->ability = 0x18; lead(b)->hp = 1; }
static void y_rage(C3GeneralBattle *b) { mark(b)->rage = 1; }
static void y_aimed(C3GeneralBattle *b) { mark(b)->locked_by = 1; mark(b)->locked_turns = 2; }
static void y_single(C3GeneralBattle *b) { b->active_count = 1; w_floor(b); }
static void y_banded(C3GeneralBattle *b) { q_shield(b); mark(b)->held_item = 196; mark(b)->hp = (uint16_t)y_hp; }
static void y_soft(C3GeneralBattle *b) { mark(b)->types[0] = mark(b)->types[1] = 13; }
static unsigned y_kicks(const C3GeneralBattle *b, unsigned hit[3])
{
    unsigned n = 0;
    for (uint32_t i = 0; i < b->event_count; ++i)
        if (b->events[i].kind == C3_GB_EVENT_HP && b->events[i].target == 2 && b->events[i].damage && n < 3) hit[n++] = b->events[i].damage;
    return n;
}
static void check_kicks(C3GeneralBattle *b)
{
    static C3GeneralBattle a;
    uint8_t *rows = pack.bytes + 128, *chart = pack.bytes + pack.types_at + 1 * 44 + 8; uint8_t was[36]; memcpy(was, chart, sizeof was);
    CHECK(c3_general_effect_modelled(45) && c3_general_effect_modelled(104));
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0);
    h_more = NULL; guard = 0; y_more = NULL;
    chart[7 * 2] = 0; chart[7 * 2 + 1] = 0x43; chart[13 * 2] = 0; chart[13 * 2 + 1] = 0x41;

    flagged_row(33, 0, 100, 1, 0); flagged_row(136, 45, 100, 1, 0); rows[33 * 56 + 7] = rows[136 * 56 + 7] = 1;
    for (uint32_t k = 0; k < 40; ++k) {   /* a hit is a plain one */
        own_turn(&a, spread(k), 33, 150, y_plain, idle); own_turn(b, spread(k), 136, 150, y_plain, idle);
        CHECK(first_damage(b) && same_turn(&a, b) && lead(b)->hp == 999);
    }
    unsigned missed = 0, most = 0, least = 999;
    for (uint32_t k = 0; k < 60; ++k) {
        /* Guarded or hidden: one draw, the damage roll; a critical hit is
         * not asked for (Battle Armor spares the plain hit its draw). */
        rows[33 * 56 + 4] = 0; y_more = NULL; own_turn(&a, spread(k), 33, 150, y_armor, idle); const unsigned half = first_damage(&a) / 2;
        for (unsigned i = 0; i < 2; ++i) {
            y_more = i ? h_gone : q_shield; own_turn(b, spread(k), 136, 150, y_plain, idle);
            const int line = text_at(b, "HERO kept going and\ncrashed!");
            CHECK(half > 15 && lead(b)->hp + half == 999 && !first_damage(b) && line > text_at(b, i ? "HERO's attack missed!" : "Foe FOE protected itself!") && b->events[line - 1].kind == C3_GB_EVENT_HP && b->events[line - 1].target == 0);
        }
        if (half > most) most = half;
        if (half < least) least = half;
        /* Missed by the roll: one draw more. */
        rows[33 * 56 + 4] = 100; y_more = NULL; own_turn(&a, spread(k), 33, 150, y_armor, idle);
        y_more = w_floor; own_turn(b, spread(k), 136, 150, y_plain, idle);
        if (first_damage(b)) { CHECK(count_text(b, "crashed!", -1) == 0 && lead(b)->hp == 999); continue; }
        ++missed; CHECK(lead(b)->hp + first_damage(&a) / 2 == 999 && count_text(b, "attack missed!", 2) == 1 && count_text(b, "crashed!", 0) == 1);
    }
    CHECK(missed > 20 && most > least);
    y_more = q_shield; CHECK(own_draws(b, 7760, 136, 150, y_plain) == 1); y_more = h_gone; CHECK(own_draws(b, 7761, 136, 150, y_plain) == 1);
    y_more = y_small; own_turn(b, 7762, 136, 150, y_plain, idle); CHECK(lead(b)->hp == 999 - 10 && count_text(b, "crashed!", -1) == 1);
    y_more = y_tiny; own_turn(b, 7763, 136, 150, y_plain, idle); CHECK(lead(b)->hp == 999 && count_text(b, "crashed!", -1) == 1);
    y_more = y_last; own_turn(b, 7764, 136, 150, y_plain, idle); CHECK(!lead(b)->hp && text_at(b, "crashed!") > 0 && text_at(b, "HERO fainted!") > text_at(b, "crashed!") && count_text(b, "fainted!", -1) == 1);
    y_more = y_endures; y_hp = 21; own_turn(b, 7765, 136, 150, y_plain, idle); CHECK(lead(b)->hp == 999 - 10);
    y_hp = 1; own_turn(b, 7766, 136, 150, y_plain, idle); CHECK(lead(b)->hp == 999 - 1);
    /* Op 07 (0x80376944) asks a Focus Band too: a second draw, and one time
     * in ten the kick is held to 20, half of it 10. */
    y_more = y_banded; y_hp = 21; CHECK(own_draws(b, 7767, 136, 150, y_plain) == 2);
    {   unsigned held = 0;
        for (uint32_t k = 0; k < 200; ++k) { own_turn(b, spread(k), 136, 150, y_plain, idle); held += lead(b)->hp == 999 - 10; }
        CHECK(held >= 8 && held <= 36);
    }
    /* A Ghost: guarded or hidden the line alone; missed or not, no crash. */
    static const Prep pale[] = {y_ghost_shield, y_ghost_gone, p_ghost, y_ghost_floor};
    for (unsigned i = 0; i < 4; ++i) for (uint32_t k = 0; k < 12; ++k) {
        y_more = pale[i]; own_turn(b, spread(k), 136, 150, y_plain, idle);
        CHECK(lead(b)->hp == 999 && !first_damage(b) && count_text(b, "crashed!", -1) == (i < 2) && count_text(b, "It doesn't affect", 2) == (i > 1) && count_text(b, "missed!", -1) == (i == 1));
    }

    {   /* What a miss says. */
        flagged_row(91, 0, 40, 4, 0); flagged_row(157, 0, 40, 5, 4); flagged_row(39, 19, 0, 1, 0); flagged_row(45, 18, 0, 0, 4); flagged_row(57, 0, 40, 5, 6); flagged_row(165, 0, 50, 0, 0);
        static const struct { uint16_t move; Prep more; const char *said; int always; } lines[] = {{91, y_air_floor, "makes Ground moves miss with Levitate!", 1}, {33, y_ghost_floor, "It doesn't affect", 1}, {33, w_floor, "HERO's attack missed!", 0},
            {39, y_ghost_floor, "HERO's attack missed!", 0}, {157, w_floor, "Foe FOE avoided the attack!", 0}, {45, w_floor, "Foe FOE avoided the attack!", 0}, {57, w_floor, "Foe FOE avoided the attack!", 0},
            {157, y_single, "HERO's attack missed!", 0}, {165, y_ghost_floor, "HERO's attack missed!", 0}};
        for (unsigned i = 0; i < sizeof lines / sizeof *lines; ++i) {unsigned n = 0, other = 0;
            for (uint32_t k = 0; k < 40; ++k) {
                y_more = lines[i].more; own_turn(b, spread(k), lines[i].move, 150, y_plain, idle);
                n += count_text(b, lines[i].said, 2); other += count_text(b, "missed!", -1) + count_text(b, "avoided", -1) + count_text(b, "doesn't affect", -1) + count_text(b, "with Levitate", -1);
            }
            if (lines[i].always ? n != 40 : n < 15 || n > 38) fprintf(stderr, "miss line %u: %u\n", i, n);
            CHECK(n == other && (lines[i].always ? n == 40 : n >= 15 && n <= 38));
        }
    }
    {   /* A chance rounded down to none never hits. */
        flagged_row(91, 0, 40, 4, 0); rows[91 * 56 + 4] = 1; y_more = w_floor;
        for (uint32_t k = 0; k < 500; ++k) {own_turn(b, spread(k), 91, 150, y_plain, idle); CHECK(!first_damage(b));}
    }
    {   /* Triple Kick: 10, 20, 30, each with its own rolls. */
        unsigned lo[3], hi[3], hit[3]; flagged_row(167, 104, 10, 1, 0); rows[167 * 56 + 4] = 0; rows[33 * 56 + 4] = 0; y_more = NULL;
        for (unsigned h = 0; h < 3; ++h) {lo[h] = 999; hi[h] = 0; rows[33 * 56 + 23] = (uint8_t)(10 * (h + 1));
            for (uint32_t k = 0; k < 120; ++k) {
                own_turn(&a, spread(k), 33, 150, y_armor, idle); const unsigned v = first_damage(&a); if (v < lo[h]) lo[h] = v; if (v > hi[h]) hi[h] = v;
                if (h) continue;
                own_turn(b, spread(k), 167, 150, y_armor, idle); CHECK(first_damage(b) == v);
            }}
        CHECK(hi[0] < lo[1] && hi[1] < lo[2]);
        unsigned seen[3] = {0};
        for (uint32_t k = 0; k < 60; ++k) {
            own_turn(b, spread(k), 167, 150, y_armor, idle); CHECK(y_kicks(b, hit) == 3 && count_text(b, "Hit 3 time(s)!", 2) == 1);
            for (unsigned h = 0; h < 3; ++h) {CHECK(hit[h] >= lo[h] && hit[h] <= hi[h]); seen[h] |= 1u << (hit[h] - lo[h]);}
        }
        CHECK((seen[1] & (seen[1] - 1u)) && (seen[2] & (seen[2] - 1u)));
        CHECK(own_draws(b, 7770, 167, 150, y_armor) == 4 && own_draws(b, 7771, 167, 150, y_plain) == 7);
        rows[167 * 56 + 4] = 100; CHECK(own_draws(b, 7772, 167, 150, y_armor) == 7);
        unsigned crits = 0; for (uint32_t k = 0; k < 60; ++k) {own_turn(b, spread(k), 167, 150, y_plain, idle); crits += count_text(b, "A critical hit!", -1);}
        CHECK(crits > 3 && crits < 30);
        rows[167 * 56 + 4] = 50; unsigned ends[4] = {0};
        for (uint32_t k = 0; k < 80; ++k) {
            const unsigned drawn = own_draws(b, spread(k), 167, 150, y_armor), n = y_kicks(b, hit); char line[24]; snprintf(line, sizeof line, "Hit %u time(s)!", n);
            ++ends[n]; CHECK(drawn == (n == 0 ? 1u : n == 3 ? 7u : 2 * n + 2) && count_text(b, "time(s)!", -1) == (n > 0) && count_text(b, line, 2) == (n > 0) && count_text(b, "missed!", -1) == (n == 0) && lead(b)->pp[0] == 29);
        }
        CHECK(ends[0] && ends[1] && ends[2] && ends[3]);
        rows[167 * 56 + 4] = 1; y_more = y_aimed; own_turn(b, 7773, 167, 150, y_armor, idle); CHECK(y_kicks(b, hit) == 3);
        rows[167 * 56 + 4] = 0;
        y_more = y_soft; own_turn(b, 7774, 167, 150, y_armor, idle); CHECK(text_at(b, "super effective!") > 0 && text_at(b, "Hit 3 time(s)!") == text_at(b, "super effective!") + 1 && count_text(b, "super effective!", -1) == 1);
        y_more = y_holds; own_turn(b, 7775, 167, 150, y_armor, idle); CHECK(mark(b)->hp == 1 && count_text(b, "Hit 1 time(s)!", -1) == 1);
        y_more = w_faint; own_turn(b, 7776, 167, 150, y_armor, idle); CHECK(count_text(b, "Hit 1 time(s)!", -1) == 1 && text_at(b, "Foe FOE fainted!") > text_at(b, "Hit 1 time(s)!"));
        typed_row(99, 81, 20, 0, 0, 0); y_more = y_rage; own_turn(b, 7777, 167, 99, y_armor, idle); CHECK(count_text(b, "RAGE is building", -1) == 3);
        rows[167 * 56 + 6] = 1; y_more = y_rough; own_turn(b, 7778, 167, 150, y_plain, idle); CHECK(!lead(b)->hp && y_kicks(b, hit) == 1 && count_text(b, "Hit 1 time(s)!", -1) == 1);
        rows[167 * 56 + 6] = 0; y_more = p_ghost; own_turn(b, 7779, 167, 150, y_armor, idle); CHECK(!y_kicks(b, hit) && count_text(b, "It doesn't affect", 2) == 1 && count_text(b, "time(s)!", -1) == 0);
    }
    y_more = NULL; memcpy(chart, was, sizeof was);
}

/* Teeter Dance (199, 0x803782C6) and Focus Punch (170, 0x80377E2D,
 * fn_80211A78) (#120). The dancer's company sleeps, so nothing else draws
 * and its confusion is not counted. */
static Prep z_more; static uint8_t z_pos;
static C3GeneralMon *z_mon(C3GeneralBattle *b) { return &b->party[z_pos / 2][b->active[z_pos / 2][z_pos % 2]]; }
static void z_floor_all(C3GeneralBattle *b)
{
    other_foe(b)->hp = 999;
    for (unsigned q = 1; q < 4; ++q) { C3GeneralMon *m = &b->party[q / 2][b->active[q / 2][q % 2]]; m->status = C3_GB_SLEEP; m->status_turns = 5; }
    if (z_more) z_more(b);
}
static void z_tempo(C3GeneralBattle *b) { z_mon(b)->ability = 0x14; }
static void z_dizzy(C3GeneralBattle *b) { z_mon(b)->confusion = 9; }
static void z_shield(C3GeneralBattle *b) { z_mon(b)->protect = 1; }
static void z_gone(C3GeneralBattle *b) { z_mon(b)->vanish = 1; }
static void z_aimed(C3GeneralBattle *b) { z_mon(b)->vanish = 1; z_mon(b)->locked_by = 1; z_mon(b)->locked_turns = 2; }
static void z_aimed_else(C3GeneralBattle *b) { z_aimed(b); z_mon(b)->locked_by = 2; }
static void z_ghost(C3GeneralBattle *b) { z_mon(b)->types[0] = z_mon(b)->types[1] = 7; }
static void z_down(C3GeneralBattle *b) { z_mon(b)->hp = 0; }
static void z_tempo_shield(C3GeneralBattle *b) { z_tempo(b); z_shield(b); }
static void z_dizzy_shield(C3GeneralBattle *b) { z_dizzy(b); z_shield(b); }
static void z_shield_gone(C3GeneralBattle *b) { z_shield(b); z_gone(b); }
static void z_veil(C3GeneralBattle *b) { b->safeguard[z_pos / 2] = 5; }
static void z_veil_shield(C3GeneralBattle *b) { z_veil(b); z_shield(b); }
static void z_blind(C3GeneralBattle *b) { lead(b)->stages[5] = -6; }
static void z_blind_veil(C3GeneralBattle *b) { z_blind(b); z_veil(b); }
static void z_single(C3GeneralBattle *b) { b->active_count = 1; z_blind(b); }
static void z_assist(C3GeneralBattle *b) { memset(partner(b)->moves, 0, sizeof partner(b)->moves); partner(b)->moves[0] = 298; partner(b)->moves[1] = 2; }
static void z_foe_blind(C3GeneralBattle *b) { p_alone(b); mark(b)->stages[5] = -6; lead(b)->stages[6] = 6; }
static void z_foe_poor(C3GeneralBattle *b) { p_alone(b); mark(b)->hp = 500; }
static void z_holds(C3GeneralBattle *b) { p_alone(b); lead(b)->protect = 2; lead(b)->hp = 1; }
static void z_partner_wave(C3GeneralBattle *b) { partner(b)->moves[1] = 57; }
static void z_asleep(C3GeneralBattle *b) { p_alone(b); lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 5; }
static void z_wakes(C3GeneralBattle *b) { z_asleep(b); lead(b)->status_turns = 1; }
static void z_numb(C3GeneralBattle *b) { p_alone(b); lead(b)->status = C3_GB_PARALYSIS; }
static void z_iced(C3GeneralBattle *b) { p_alone(b); lead(b)->status = C3_GB_FREEZE; }
static void z_tired(C3GeneralBattle *b) { p_alone(b); lead(b)->recharge = 1; }
static void z_two(C3GeneralBattle *b) { partner(b)->moves[1] = 264; }
static void z_two_back(C3GeneralBattle *b) { z_two(b); partner(b)->stats[5] = 95; }
static void check_teeter_and_focus(C3GeneralBattle *b)
{
    static C3GeneralBattle a;
    uint8_t *rows = pack.bytes + 128;
    CHECK(c3_general_effect_modelled(170) && c3_general_effect_modelled(199));
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0);
    flagged_row(298, 199, 0, 0, 6); rows[298 * 56 + 7] = 1; rows[298 * 56 + 10] = 0; rows[298 * 56 + 14] = 1;
    z_more = NULL; unsigned seen[4] = {0};
    for (uint32_t k = 0; k < 80; ++k) {   /* Everyone, by slot, then side: 2, 1, 3. */
        static const uint8_t want[3] = {2, 1, 3}; unsigned n = 0;
        own_turn(b, spread(k), 298, 150, z_floor_all, idle);
        for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, "became confused!")) {CHECK(n < 3 && b->events[i].target == want[n]); ++n;}
        CHECK(n == 3 && !lead(b)->confusion && lead(b)->pp[0] == 29 && lead(b)->last_move == 298 && !mark(b)->mirror_move);
        for (z_pos = 1; z_pos < 4; ++z_pos) {const unsigned c = z_mon(b)->confusion; CHECK(c >= 2 && c <= 5); if (c >= 2 && c <= 5) seen[z_pos] |= 1u << (c - 2);}
    }
    CHECK(seen[1] == 15 && seen[2] == 15 && seen[3] == 15 && own_draws(b, 7800, 298, 150, z_floor_all) == 6);
    static const struct { Prep more; const char *said; uint8_t draws, hit; } each[] = {   /* one of them at a time */
        {z_tempo, "prevents confusion!", 4, 0}, {z_dizzy, "is already confused!", 4, 0}, {z_shield, "protected itself!", 4, 0}, {z_gone, "HERO's attack missed!", 4, 0},
        {z_aimed, "became confused!", 5, 1}, {z_aimed_else, "HERO's attack missed!", 4, 0}, {z_ghost, "became confused!", 6, 1}, {z_down, "", 4, 0},
        {z_tempo_shield, "prevents confusion!", 4, 0}, {z_dizzy_shield, "is already confused!", 4, 0}, {z_shield_gone, "protected itself!", 4, 0}, {z_veil_shield, "protected itself!", 0, 0}, {z_veil, "is protected by SAFEGUARD!", 0, 0}};
    for (unsigned i = 0; i < sizeof each / sizeof *each; ++i) for (z_pos = 1; z_pos < 4; ++z_pos) {
        z_more = each[i].more; const unsigned drawn = own_draws(b, 7810 + i, 298, 150, z_floor_all); const uint8_t me = z_pos;
        /* Safeguard is asked after the accuracy draw, for the whole side. */
        const unsigned veiled = each[i].more == z_veil || each[i].more == z_veil_shield ? me == 1 ? 1 : 2 : 0;
        const unsigned want = each[i].more == z_veil ? 6 - veiled : each[i].more == z_veil_shield ? 5 - veiled : each[i].draws;
        if (drawn != want || (each[i].said[0] && count_text(b, each[i].said, me) != 1)) fprintf(stderr, "dance case %u at %u: %u draws\n", i, me, drawn);
        CHECK(drawn == want && (!each[i].said[0] || count_text(b, each[i].said, me) == 1) && count_text(b, "became confused!", me) == each[i].hit);
        CHECK(count_text(b, "became confused!", -1) == (veiled ? 3 - veiled : 2u + each[i].hit));
    }
    {   /* The roll, each its own; a miss is told before Safeguard is asked. */
        unsigned hit[4] = {0}, mixed = 0, veil = 0;
        for (uint32_t k = 0; k < 80; ++k) {
            z_more = z_blind; own_turn(b, spread(k), 298, 150, z_floor_all, idle); unsigned n = 0;
            for (unsigned q = 1; q < 4; ++q) {const unsigned h = count_text(b, "became confused!", (int)q); hit[q] += h; n += h; CHECK(h + count_text(b, "avoided the attack!", (int)q) == 1);}
            mixed += n && n < 3; CHECK(count_text(b, "missed!", -1) == 0);
            z_pos = 2; z_more = z_blind_veil; own_turn(b, spread(k), 298, 150, z_floor_all, idle);
            veil += count_text(b, "SAFEGUARD!", 2); CHECK(count_text(b, "SAFEGUARD!", 2) + count_text(b, "avoided the attack!", 2) == 1 && count_text(b, "SAFEGUARD!", 1) == 0);
            z_more = z_single; own_turn(b, spread(k), 298, 150, z_floor_all, idle); CHECK(count_text(b, "became confused!", 2) + count_text(b, "HERO's attack missed!", 2) == 1 && count_text(b, "avoided", -1) == 0 && count_text(b, "became confused!", -1) <= 1);
        }
        for (unsigned q = 1; q < 4; ++q) CHECK(hit[q] > 10 && hit[q] < 50);
        CHECK(mixed > 20 && veil > 10 && veil < 50);
    }
    typed_row(274, 180, 0, 0, 5, 0); z_more = z_assist; own_turn(b, 7830, 274, 150, z_floor_all, idle);
    CHECK(count_text(b, "became confused!", -1) == 3 && !lead(b)->confusion && lead(b)->last_move == 274);
    {   /* A foe's: 0, 1, 3; the hero's partner's: 0, 2, 3. */
        static const uint8_t order[2][3] = {{0, 1, 3}, {0, 2, 3}};
        for (unsigned i = 0; i < 2; ++i) {
            const unsigned sp[4] = {1, 2, 3, 4}; setup(b, 7840 + i, sp, 2); b->link = 1; const unsigned from = i ? 1 : 2; unsigned n = 0;
            for (unsigned q = 0; q < 4; ++q) {C3GeneralMon *m = &b->party[q / 2][b->active[q / 2][q % 2]]; m->moves[0] = q == from ? 298 : 150; if (q != from) { m->status = C3_GB_SLEEP; m->status_turns = 5; }}
            C3GeneralCommand c[4] = {{0, 0, 2}, {0, 0, 2}, {0, 0, 0}, {0, 0, 0}};
            CHECK(c3_general_battle_turn_link(b, &pack, c, error));
            for (uint32_t e = 0; e < b->event_count; ++e) if (strstr(b->events[e].text, "became confused!")) {CHECK(n < 3 && b->events[e].target == order[i][n]); ++n;}
            CHECK(n == 3);
        }
    }

    flagged_row(264, 170, 150, 1, 0); flagged_row(33, 0, 150, 1, 0); rows[264 * 56] = rows[33 * 56] = 253; rows[264 * 56 + 7] = rows[33 * 56 + 7] = 1;
    flagged_row(1, 0, 40, 0, 0); flagged_row(52, 0, 40, 10, 0); flagged_row(49, 130, 1, 0, 0); flagged_row(220, 91, 0, 0, 0); flagged_row(57, 0, 40, 5, 6); flagged_row(45, 18, 0, 0, 4);
    for (uint32_t k = 0; k < 20; ++k) {   /* The line first, then the plain hit, last of all. */
        own_turn(&a, spread(k), 33, 150, p_alone, idle); own_turn(b, spread(k), 264, 150, p_alone, idle);
        CHECK(first_damage(b) && first_damage(b) == first_damage(&a) && b->rng.draws == a.rng.draws && b->event_count == a.event_count + 1);
        CHECK(text_at(b, "HERO is tightening its\nfocus!") == 0 && b->events[0].actor == 0 && count_text(b, "focus", -1) == 1 && lead(b)->last_move == 264 && lead(b)->pp[0] == 29);
    }
    static const struct { uint16_t foe; Prep prep; uint8_t broken; } hurt[] = {{1, p_alone, 1}, {52, p_alone, 1}, {49, p_alone, 1}, {150, z_partner_wave, 1}, {45, p_alone, 0}, {1, z_foe_blind, 0}, {220, z_foe_poor, 0}, {1, z_holds, 0}};
    for (unsigned i = 0; i < sizeof hurt / sizeof *hurt; ++i) {unsigned lost = 0, went = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            const uint64_t before = 0; (void)before; own_turn(b, spread(k), 264, hurt[i].foe, hurt[i].prep, idle);
            const unsigned l = count_text(b, "HERO lost its focus and\ncouldn't move!", 0), u = count_text(b, "HERO used", 2); lost += l; went += u;
            CHECK(l + u == 1 && lead(b)->pp[0] == 29 && lead(b)->last_move == (l ? 0xFFFF : 264) && count_text(b, "tightening", 0) == 1 && (l || lost_by(b, 2, 0)));
        }
        if (hurt[i].broken ? went : i == 5 ? lost > 30 || went < 5 : lost) fprintf(stderr, "focus case %u: %u lost\n", i, lost);
        CHECK(hurt[i].broken ? !went : i == 5 ? lost < 30 && went > 5 : !lost);
    }
    own_turn(&a, 7850, 150, 1, p_alone, idle); own_turn(b, 7850, 264, 1, p_alone, idle); CHECK(a.rng.draws == b->rng.draws);
    /* Asleep it says nothing, nor does it on the turn it wakes and strikes; ice and paralysis do not hush it. */
    own_turn(b, 7851, 264, 150, z_asleep, idle); CHECK(count_text(b, "tightening", -1) == 0 && !first_damage(b));
    own_turn(b, 7852, 264, 150, z_wakes, idle); CHECK(count_text(b, "tightening", -1) == 0 && count_text(b, "woke up!", 0) == 1 && first_damage(b));
    own_turn(b, 7853, 264, 150, z_numb, idle); CHECK(text_at(b, "tightening") == 0);
    own_turn(b, 7854, 264, 150, z_iced, idle); CHECK(text_at(b, "tightening") == 0);
    own_turn(b, 7855, 264, 150, z_tired, idle); CHECK(count_text(b, "tightening", -1) == 0 && count_text(b, "must recharge!", 0) == 1);
    own_turn(b, 7856, 150, 264, p_alone, idle); CHECK(text_at(b, "Foe FOE is tightening its\nfocus!") == 0 && b->events[0].actor == 2 && count_text(b, "Foe FOE used", 0) == 1);
    for (unsigned i = 0; i < 2; ++i) {   /* Two of them, as they will act. */
        const C3GeneralCommand too = {0, 1, 2}; own_turn(b, 7857, 264, 150, i ? z_two_back : z_two, too);
        CHECK(strstr(b->events[0].text, "tightening") && strstr(b->events[1].text, "tightening") && b->events[0].actor == i && b->events[1].actor == 1 - i && count_text(b, "tightening", -1) == 2);
        int first = -1; for (uint32_t e = 0; first < 0 && e < b->event_count; ++e) if (b->events[e].kind == C3_GB_EVENT_MOVE && b->events[e].actor < 2) first = b->events[e].actor;
        CHECK(first == (int)i);
    }
    {   /* Before a switch as well; the one that switches says nothing. */
        const unsigned sp[4] = {90, 1, 2, 3};
        for (unsigned i = 0; i < 2; ++i) {
            setup(b, 7860, sp, 4); lead(b)->moves[0] = partner(b)->moves[0] = partner(b)->moves[2] = 264; foes_use(b, 150);
            C3GeneralCommand c[2] = {{0, 0, 2}, {1, 2, 0}}; if (i) c[0].slot = 1;
            CHECK(c3_general_battle_turn(b, &pack, c, error));
            CHECK(count_text(b, "tightening", -1) == !i && text_at(b, "ome back!") == !i);
        }
    }
    z_more = NULL;
}

/* Wish (179, fn_80215AEC, fn_80232024) and Future Sight / Doom Desire (148,
 * fn_80216D9C, fn_80230318) (#120): what waits at a position. */
static void wf_next(C3GeneralBattle *b, uint16_t move)
{
    lead(b)->moves[0] = move; C3GeneralCommand c[2] = {{0, 0, 2}, idle};
    CHECK(c3_general_battle_turn(b, &pack, c, error));
}
static void wf_low(C3GeneralBattle *b) { p_alone(b); lead(b)->hp = 100; }
static void wf_second(C3GeneralBattle *b) { partner(b)->moves[1] = 273; snprintf(partner(b)->name, sizeof partner(b)->name, "BETA"); }
static void wf_two(C3GeneralBattle *b) { other_foe(b)->hp = 999; }
static void wf_neutral(C3GeneralBattle *b)
{
    p_alone(b);
    for (unsigned q = 0; q < 4; ++q) { C3GeneralMon *m = &b->party[q / 2][b->active[q / 2][q % 2]]; m->types[0] = m->types[1] = 3; m->ability = 0; }
    lead(b)->stats[1] = 210; lead(b)->stats[3] = 190; mark(b)->stats[2] = 120; mark(b)->stats[4] = 140;
}
static void wf_screened(C3GeneralBattle *b) { wf_neutral(b); b->screens[1][0] = 5; b->screens[1][1] = 5; }
static void wf_burnt(C3GeneralBattle *b) { wf_neutral(b); lead(b)->status = C3_GB_BURN; }
static void wf_raised(C3GeneralBattle *b) { wf_neutral(b); lead(b)->stages[0] = 2; lead(b)->stages[2] = 3; mark(b)->stages[1] = -1; mark(b)->stages[3] = -2; }
static void wf_huge(C3GeneralBattle *b) { wf_neutral(b); lead(b)->ability = 0x25; }
static void wf_stab(C3GeneralBattle *b) { wf_neutral(b); lead(b)->types[0] = 14; lead(b)->types[1] = 8; }
static void wf_dark(C3GeneralBattle *b) { wf_neutral(b); mark(b)->types[0] = mark(b)->types[1] = 17; }
static void wf_wonder(C3GeneralBattle *b) { wf_neutral(b); mark(b)->ability = 0x19; }
static void wf_crit(C3GeneralBattle *b) { wf_neutral(b); b->info.critical = 1; lead(b)->focus_energy = 1; }
static void wf_guard(C3GeneralBattle *b) { wf_neutral(b); mark(b)->protect = 1; }
static void wf_hidden(C3GeneralBattle *b) { wf_neutral(b); mark(b)->vanish = 1; }
static void wf_helped(C3GeneralBattle *b) { wf_neutral(b); partner(b)->hp = 999; partner(b)->moves[1] = 270; }
static void wf_assist(C3GeneralBattle *b) { wf_neutral(b); partner(b)->hp = 999; memset(partner(b)->moves, 0, sizeof partner(b)->moves); partner(b)->moves[0] = 248; partner(b)->moves[1] = 2; }
/* The turn a waiting Future Sight of damage v from `by` strikes position 2. */
static void wf_wait(C3GeneralBattle *b, unsigned at, unsigned by, uint16_t id, uint32_t v)
{
    b->future[at] = 1; b->future_by[at] = (uint8_t)by; b->future_move[at] = id; b->future_damage[at] = v;
}
static uint8_t wf_case;
static void wf_due(C3GeneralBattle *b)
{
    wf_neutral(b); if (wf_case) wf_wait(b, 2, 0, 248, 200);
    switch (wf_case) {
    case 3: mark(b)->locked_by = 1; mark(b)->locked_turns = 3; break;   /* 2, 3, 4: it flew up this turn */
    case 4: mark(b)->locked_by = 2; mark(b)->locked_turns = 3; break;
    case 5: mark(b)->types[0] = mark(b)->types[1] = 17; break;
    case 6: mark(b)->protect = 1; b->screens[1][1] = 5; break;
    case 7: mark(b)->hp = 1; mark(b)->protect = 2; break;
    case 8: partner(b)->hp = 999; b->future_by[2] = 1; lead(b)->stages[5] = 6; partner(b)->stages[5] = -6; break;
    default: break;
    }
}
static void check_wish_and_future(C3GeneralBattle *b)
{
    static C3GeneralBattle a, m;
    uint8_t *rows = pack.bytes + 128; static uint8_t was[18 * 44]; uint8_t *chart = pack.bytes + pack.types_at; memcpy(was, chart, sizeof was);
    CHECK(c3_general_effect_modelled(179) && c3_general_effect_modelled(148));
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0);
    flagged_row(273, 179, 0, 0, 5); flagged_row(248, 148, 80, 14, 0); flagged_row(353, 148, 120, 8, 0); rows[248 * 56 + 14] = 1;

    CHECK(own_draws(b, 7900, 273, 150, wf_low) == 0);
    CHECK(lead(b)->hp == 100 && lead(b)->pp[0] == 29 && count_text(b, "WISH", -1) == 0 && count_text(b, "fail", -1) == 0 && b->wish[0] == 1);
    own_turn(&a, 7900, 150, 150, wf_low, idle); CHECK(a.event_count == b->event_count + 1);   /* 150 has a line, Wish none. */
    wf_next(b, 273);   /* Again while it waits: no. */
    CHECK(count_text(b, "But it failed!", 0) == 1 && text_at(b, "HERO's WISH came true!") > text_at(b, "But it failed!") && text_at(b, "HERO regained health!") == text_at(b, "HERO's WISH came true!") + 2);
    CHECK(lead(b)->hp == 599 && !b->wish[0]);
    wf_next(b, 273); CHECK(count_text(b, "fail", -1) == 0 && b->wish[0] == 1 && lead(b)->hp == 599);
    wf_next(b, 150); CHECK(lead(b)->hp == 999 && count_text(b, "regained health!", 0) == 1);
    own_turn(b, 7901, 273, 150, p_alone, idle); wf_next(b, 150);
    CHECK(text_at(b, "HERO's HP is full!") == text_at(b, "WISH came true!") + 1 && count_text(b, "regained", -1) == 0 && !b->wish[0]);
    own_turn(b, 7902, 150, 273, p_alone, idle); mark(b)->hp = 10; wf_next(b, 150);
    CHECK(mark(b)->hp == 509 && b->events[text_at(b, "WISH came true!")].text[0] == 'F' && !strncmp(b->events[text_at(b, "WISH came true!")].text, "FOE's WISH", 10) && count_text(b, "Foe FOE regained health!", 2) == 1);
    {   /* The newcomer gets half its own; the name stays the wisher's. */
        const unsigned sp[4] = {90, 1, 2, 3};
        setup(b, 7903, sp, 4); lead(b)->moves[0] = 273; foes_use(b, 150); snprintf(lead(b)->name, sizeof lead(b)->name, "ALPHA");
        C3GeneralCommand c[2] = {{0, 0, 2}, idle}; CHECK(c3_general_battle_turn(b, &pack, c, error));
        unsigned to = 0; while (to == b->active[0][0] || to == b->active[0][1]) ++to;
        b->party[0][to].hp = 10; b->party[0][to].max_hp = 301; snprintf(b->party[0][to].name, sizeof b->party[0][to].name, "BRAVO");
        c[0] = (C3GeneralCommand){1, (uint8_t)to, 0}; CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(b->party[0][to].hp == 160 && count_text(b, "ALPHA's WISH came true!", 0) == 1 && count_text(b, "BRAVO regained health!", 0) == 1);
    }
    {
        const C3GeneralCommand too = {0, 1, 2}; own_turn(b, 7906, 150, 150, wf_second, too); CHECK(!b->wish[0] && b->wish[1] == 1 && b->wish_by[1] == b->active[0][1] && b->active[0][1]);
        wf_next(b, 150); CHECK(count_text(b, "BETA's WISH came true!", 1) == 1);
    }
    own_turn(b, 7904, 273, 150, NULL, idle); const uint8_t slot = b->active[0][0]; lead(b)->hp = 0; { C3GeneralCommand c[2] = {{0, 0, 2}, idle}; CHECK(c3_general_battle_turn(b, &pack, c, error)); }   /* Nobody there: it waits. */
    CHECK(b->wish[0] == 1 && count_text(b, "WISH", -1) == 0 && b->active[0][0] == 255); b->active[0][0] = slot; lead(b)->hp = 50; wf_next(b, 150); CHECK(lead(b)->hp == 549 && !b->wish[0]);
    {   /* In speed order, after the screens and before the weather. */
        own_turn(b, 7905, 150, 150, NULL, idle); unsigned n = 0; static const uint8_t want[3] = {0, 2, 1};
        for (unsigned q = 0; q < 4; ++q) b->wish[q] = 1;
        b->screens[0][0] = 1; b->safeguard[1] = 1; b->weather = 3; b->weather_turns = 4; wf_next(b, 150);
        for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, "WISH came true!")) {CHECK(n < 3 && b->events[i].target == want[n]); ++n;}
        CHECK(n == 3 && b->wish[3] == 1 && text_at(b, "SAFEGUARD faded!") < text_at(b, "WISH came true!") && text_at(b, "SAFEGUARD faded!") > 0 && text_at(b, "sandstorm rages") > text_at(b, "WISH came true!"));
    }

    /* Used: nothing is drawn, asked or hurt; what is kept is the plain
     * hit's best roll without STAB, types or a critical hit. */
    flagged_row(60, 0, 80, 14, 0); flagged_row(211, 0, 120, 8, 0); typed_row(270, 176, 0, 0, 5, 0); rows[270 * 56] = 5; typed_row(19, 155, 70, 2, 0, 100);
    static const struct { Prep prep, plain; } base[] = {{wf_neutral, wf_neutral}, {wf_screened, wf_screened}, {wf_burnt, wf_burnt}, {wf_raised, wf_raised}, {wf_huge, wf_huge}, {wf_helped, wf_helped},
        {wf_stab, wf_neutral}, {wf_dark, wf_neutral}, {wf_wonder, wf_neutral}, {wf_crit, wf_neutral}, {wf_guard, wf_neutral}, {wf_hidden, wf_neutral}};
    unsigned neutral[2] = {0};
    for (unsigned i = 0; i < sizeof base / sizeof *base; ++i) for (unsigned steel = 0; steel < 2; ++steel) {
        const uint16_t id = steel ? 353 : 248; unsigned best = 0;
        for (unsigned d = 0; d < 18; ++d) { p16(chart + 14 * 44 + 8 + d * 2, d == 17 ? 0x43 : 0x3F); p16(chart + 8 * 44 + 8 + d * 2, d == 17 ? 0x41 : 0x3F); }
        for (uint32_t k = 0; k < 120; ++k) {own_turn(&a, spread(k), steel ? 211 : 60, 150, base[i].plain, idle); if (first_damage(&a) > best) best = first_damage(&a);}
        CHECK(own_draws(b, 7910 + i, id, 150, base[i].prep) == 0);
        if (b->future_damage[2] != best || best <= 20 || b->future[2] != 2) fprintf(stderr, "future base %u/%u: %u, plain %u, %u to go\n", i, steel, (unsigned)b->future_damage[2], best, b->future[2]);
        if (!i) neutral[steel] = best;
        if (i == 5) CHECK(best == neutral[steel] * 15 / 10);
        CHECK(best > 20 && b->future_damage[2] == best && b->future[2] == 2 && b->future_by[2] == 0 && b->future_move[2] == id && mark(b)->hp == 999 && lead(b)->pp[0] == 29);
        CHECK(count_text(b, steel ? "as its destiny!" : "HERO foresaw an attack!", 2) == 1 && count_text(b, steel ? "foresaw" : "destiny", -1) == 0 && count_text(b, "fail", -1) == 0 && count_text(b, "missed", -1) == 0);
    }
    own_turn(b, 7930, 248, 150, wf_neutral, idle);
    {   /* It strikes at the end of the second turn after; till then another fails. */
        const uint32_t v = b->future_damage[2]; mark(b)->stages[3] = 6;
        wf_next(b, 353); CHECK(count_text(b, "But it failed!", 0) == 1 && b->future[2] == 1 && b->future_move[2] == 248 && b->future_damage[2] == v && mark(b)->hp == 999);
        wf_next(b, 150); const unsigned lost = 999u - mark(b)->hp;
        CHECK(!b->future[2] && lost >= v * 85 / 100 && lost <= v && count_text(b, "Foe FOE took\n", 2) == 1 && count_text(b, "effective", -1) == 0 && first_damage(b) == lost);
        wf_next(b, 248); CHECK(count_text(b, "foresaw", 2) == 1 && b->future[2] == 2);
    }
    {   /* The landing: one accuracy draw, one for the damage, all sixteen. */
        unsigned seen = 0, bad = 0;
        for (uint32_t k = 0; k < 160; ++k) {
            wf_case = 0; own_turn(&a, spread(k), 150, 150, wf_due, idle); wf_case = 1; own_turn(b, spread(k), 150, 150, wf_due, idle);
            const unsigned lost = 999u - mark(b)->hp; CHECK(b->rng.draws == a.rng.draws + 2 && lost >= 170 && lost <= 200 && lost % 2 == 0);
            if (lost >= 170 && lost <= 200) seen |= 1u << (lost - 170) / 2;
        }
        CHECK(seen == 0xFFFF);
        static const struct { uint8_t what, acc, draws, hit; } land[] = {{1, 100, 2, 1}, {1, 1, 1, 0}, {1, 0, 1, 1}, {2, 100, 0, 0}, {3, 1, 1, 1}, {4, 100, 0, 0}, {5, 100, 2, 1}, {5, 1, 1, 0}, {6, 100, 2, 1}, {7, 100, 2, 1}};
        for (unsigned i = 0; i < sizeof land / sizeof *land; ++i) {
            rows[248 * 56 + 4] = land[i].acc; const uint16_t up = land[i].what >= 2 && land[i].what <= 4 ? 19 : 150;
            wf_case = 0; own_turn(&a, 7940, 150, up, wf_due, idle); wf_case = land[i].what; own_turn(b, 7940, 150, up, wf_due, idle); CHECK(!mark(b)->vanish == (up == 150));
            const unsigned fell = land[i].what == 7, hit = !!first_damage(b);
            if (hit != land[i].hit || (!fell && b->rng.draws - a.rng.draws != land[i].draws)) fprintf(stderr, "landing %u: hit %u draws %d\n", i, hit, (int)(b->rng.draws - a.rng.draws));
            CHECK(hit == land[i].hit && (fell || b->rng.draws - a.rng.draws == land[i].draws) && !b->future[2] && count_text(b, "Foe FOE took\n", 2) == 1);
            CHECK(count_text(b, "But it failed!", 2) == !hit && count_text(b, "affect", -1) == 0 && count_text(b, "missed", -1) == 0 && count_text(b, "Foe FOE fainted!", 2) == fell && (!fell || b->outcome == C3_GB_WON));
        }
        /* By the one at the user's position, or its partner when that is down. */
        rows[248 * 56 + 4] = 40; wf_case = 8;
        for (uint32_t k = 0; k < 60; ++k) {own_turn(b, spread(k), 150, 150, wf_due, idle); bad += !first_damage(b);}
        CHECK(bad > 40); bad = 0;
        for (uint32_t k = 0; k < 60; ++k) {
            wf_case = 0; own_turn(b, spread(k), 150, 150, wf_due, idle); wf_wait(b, 2, 1, 248, 200); lead(b)->stages[5] = 6; CHECK(b->active[0][1] == 255); wf_next(b, 150); bad += !first_damage(b);
        }
        CHECK(!bad); rows[248 * 56 + 4] = 100;
    }
    for (unsigned i = 0; i < 2; ++i) {   /* Both of the user's side fall first: it lands all the same, by either. */
        const unsigned sp[4] = {90, 1, 2, 3}; setup(b, 7945, sp, 4); foes_use(b, 150); lead(b)->moves[0] = 150; wf_wait(b, 2, i, 248, 200);
        lead(b)->hp = partner(b)->hp = 1; lead(b)->status = partner(b)->status = C3_GB_POISON; wf_next(b, 150);
        CHECK(count_text(b, "hurt by its poison!", -1) == 2 && count_text(b, "Foe FOE took\n", 2) == 1 && first_damage(b) >= 170 && !b->future[2] && b->outcome == C3_GB_RUNNING);
    }
    {   /* Position by position; one with nobody there waits. */
        static const uint8_t want[4] = {0, 2, 1, 3}; unsigned n = 0;
        own_turn(b, 7950, 150, 150, wf_two, idle); for (unsigned q = 0; q < 4; ++q) wf_wait(b, q, q ^ 2, 248, 50); wf_next(b, 150);
        for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, " took\n")) {CHECK(n < 4 && b->events[i].target == want[n]); ++n;}
        CHECK(n == 4);
        own_turn(b, 7951, 150, 150, wf_neutral, idle); wf_wait(b, 3, 0, 248, 50); wf_next(b, 150); CHECK(b->future[3] == 1 && count_text(b, "took", -1) == 0);
        b->active[1][1] = b->active[1][0] ^ 1; other_foe(b)->hp = 500; wf_next(b, 150); CHECK(!b->future[3] && other_foe(b)->hp < 500);
        own_turn(b, 7952, 248, 150, wf_two, idle); lead(b)->moves[0] = 353; C3GeneralCommand c[2] = {{0, 0, 3}, idle}; CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(b->future[2] == 1 && b->future[3] == 2 && b->future_move[3] == 353 && count_text(b, "fail", -1) == 0);
    }
    own_turn(b, 7953, 150, 248, wf_neutral, idle); CHECK(b->future[0] + b->future[1] == 2 && b->future_by[b->future[1] ? 1 : 0] == 2 && count_text(b, "Foe FOE foresaw an attack!", -1) == 1);
    own_turn(b, 7954, 274, 150, wf_assist, idle); CHECK(b->future[2] == 2 && b->future_move[2] == 248);
    /* Rage builds; everyone's own effects come first, Perish Song last, the
     * experience of each before what follows. */
    typed_row(99, 81, 20, 0, 0, 0); own_turn(b, 7955, 150, 99, wf_neutral, idle); wf_wait(b, 2, 0, 248, 50); wf_next(b, 150); CHECK(count_text(b, "RAGE is building", 2) == 1 && mark(b)->stages[0] == 1);
    own_turn(b, 7956, 150, 150, wf_two, idle); wf_wait(b, 2, 0, 248, 50); other_foe(b)->hp = 1; other_foe(b)->status = C3_GB_POISON; mark(b)->perish = 1; wf_next(b, 150);
    CHECK(text_at(b, "hurt by its poison!") >= 0 && text_at(b, "EXP. Points!") > text_at(b, "hurt by its poison!") && text_at(b, " took\n") > text_at(b, "EXP. Points!") && text_at(b, "PERISH count") > text_at(b, " took\n"));
    own_turn(b, 7957, 150, 150, wf_two, idle); wf_wait(b, 2, 0, 248, 5000); lead(b)->perish = 3; wf_next(b, 150);
    CHECK(text_at(b, "Foe FOE fainted!") > text_at(b, " took\n") && text_at(b, "EXP. Points!") > text_at(b, "Foe FOE fainted!") && text_at(b, "PERISH count") > text_at(b, "EXP. Points!"));

    own_turn(b, 7960, 150, 150, wf_two, idle); const uint32_t h = c3_general_battle_hash(b);
    for (unsigned q = 0; q < 4; ++q) {
        b->wish[q] = 1; CHECK(c3_general_battle_hash(b) != h); b->wish[q] = 0; b->wish_by[q] ^= 1; CHECK(c3_general_battle_hash(b) != h); b->wish_by[q] ^= 1;
        b->future[q] = 1; CHECK(c3_general_battle_hash(b) != h); b->future[q] = 0; b->future_by[q] ^= 1; CHECK(c3_general_battle_hash(b) != h); b->future_by[q] ^= 1;
        b->future_move[q] ^= 256; CHECK(c3_general_battle_hash(b) != h); b->future_move[q] ^= 256; b->future_damage[q] ^= 65536; CHECK(c3_general_battle_hash(b) != h); b->future_damage[q] ^= 65536;
    }
    CHECK(c3_general_battle_hash(b) == h);
    b->wish[1] = 2; b->wish_by[1] = 1; b->wish[2] = 1; wf_wait(b, 0, 3, 353, 77); wf_wait(b, 3, 1, 248, 99); b->future[3] = 2;
    c3_general_battle_mirror(b, &m);
    CHECK(m.wish[3] == 2 && m.wish_by[3] == 1 && m.wish[0] == 1 && !m.wish[1] && !m.wish[2] && m.future[2] == 1 && m.future_by[2] == 1 && m.future_move[2] == 353 && m.future_damage[2] == 77);
    CHECK(m.future[1] == 2 && m.future_by[1] == 3 && m.future_move[1] == 248 && m.future_damage[1] == 99 && !m.future[0] && !m.future[3]);
    c3_general_battle_mirror(&m, &m); CHECK(c3_general_battle_hash(&m) == c3_general_battle_hash(b));
    memcpy(chart, was, sizeof was); wf_case = 0;
}

static unsigned gc_terrain; static uint8_t gc_types[2];
static void gc_low(C3GeneralBattle *b) { p_alone(b); lead(b)->hp = 1; mark(b)->hidden = 0; }
static void gc_low_pair(C3GeneralBattle *b) { lead(b)->hp = 1; mark(b)->hidden = 0; }
static void gc_both(C3GeneralBattle *b) { gc_low(b); lead(b)->bond = 1; lead(b)->grudge = 1; lead(b)->stats[5] = 0; }
static void gc_held_pair(C3GeneralBattle *b) { gc_low_pair(b); lead(b)->grudge = 1; lead(b)->stats[5] = 0; }
static void gc_held(C3GeneralBattle *b) { gc_held_pair(b); p_alone(b); }
static void gc_strong(C3GeneralBattle *b) { gc_held(b); lead(b)->hp = 999; }
static void gc_held_fast(C3GeneralBattle *b) { gc_low(b); lead(b)->grudge = 1; }
static void gc_asleep(C3GeneralBattle *b) { gc_held_fast(b); lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 4; }
static void gc_poison(C3GeneralBattle *b) { gc_low(b); lead(b)->status = C3_GB_POISON; }
static void gc_struggle(C3GeneralBattle *b) { gc_low(b); mark(b)->pp[0] = 0; mark(b)->pp[2] = 7; mark(b)->disabled_move = mark(b)->moves[2]; mark(b)->disable_turns = 4; }
static void gc_due(C3GeneralBattle *b) { gc_low(b); wf_wait(b, 0, 2, 248, 500); }
static void gc_assist(C3GeneralBattle *b)
{
    gc_low(b); C3GeneralMon *o = other_foe(b);
    o->hp = 999; o->stats[5] = 0; memset(o->moves, 0, sizeof o->moves); o->moves[0] = 150; o->moves[1] = 2; o->pp[0] = 30;
}
static void gc_flown(C3GeneralBattle *b) { gc_held(b); C3GeneralMon *m = mark(b); m->moves[0] = 119; m->moves[1] = 2; m->pp[1] = 9; m->charge = 1; m->called_move = 19; m->charge_target = 0; m->vanish = 1; }
static void gc_frail(C3GeneralBattle *b) { gc_held(b); mark(b)->hp = 1; }
static void gc_ground(C3GeneralBattle *b)
{
    p_alone(b); b->info.terrain = (uint8_t)gc_terrain;
    lead(b)->types[0] = mark(b)->types[0] = gc_types[0]; lead(b)->types[1] = mark(b)->types[1] = gc_types[1];
}
static void gc_name(uint16_t id, char *out, size_t n)
{
    char name[C3_GB_NAME]; CHECK(c3_battle_pack_move_name(&pack, id, name));
    snprintf(out, n, "Foe FOE's %s\nlost all its PP due to the GRUDGE!", name);
}
static void check_grudge_and_camouflage(C3GeneralBattle *b)
{
    const C3GeneralCommand away = {0, 1, 2};
    char line[160]; static C3GeneralBattle m;
    CHECK(c3_general_effect_modelled(194) && c3_general_effect_modelled(213));
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 0, 40, 0, 0, 100); typed_row(1, 0, 40, 0, 0, 100); typed_row(4, 0, 40, 0, 4, 100);
    typed_row(288, 194, 0, 7, 5, 100); typed_row(293, 213, 0, 0, 5, 100); pack.bytes[128 + 293 * 56 + 9] = 1;
    typed_row(289, 195, 0, 17, 1, 100); pack.bytes[128 + 289 * 56] = 4;
    typed_row(165, 48, 50, 0, 0, 100); typed_row(0x164, 48, 90, 0, 0, 0); typed_row(153, 7, 100, 0, 0, 100); typed_row(36, 48, 40, 0, 0, 100);
    typed_row(274, 180, 0, 0, 1, 100); typed_row(19, 155, 40, 2, 0, 100); typed_row(119, 9, 0, 0, 1, 0); typed_row(37, 27, 40, 0, 0, 100);

    CHECK(own_draws(b, 8000, 288, 150, p_alone) == 0);
    CHECK(lead(b)->grudge == 1 && lead(b)->pp[0] == 29 && count_text(b, "HERO wants the opponent\nto bear a GRUDGE!", 0) == 1 && count_text(b, "fail", -1) == 0);
    {   /* It outlasts the turn, and a second use in a row does not fail. */
        C3GeneralCommand c[2] = {{0, 0, 2}, idle}; CHECK(c3_general_battle_turn(b, &pack, c, error));
        CHECK(lead(b)->grudge == 1 && count_text(b, "to bear a GRUDGE!", 0) == 1 && count_text(b, "fail", -1) == 0);
        lead(b)->hp = 1; lead(b)->stats[5] = 0; mark(b)->moves[0] = 1; mark(b)->pp[0] = 17; gc_name(1, line, sizeof line);
        CHECK(c3_general_battle_turn(b, &pack, c, error) && count_text(b, line, 2) == 1 && !b->party[1][0].pp[0] && b->party[1][0].hp);
    }
    /* The line, Destiny Bond's, the foe's faint, the holder's. */
    own_turn(b, 8001, 2, 1, gc_both, away); gc_name(1, line, sizeof line);
    {
        int g = text_at(b, line), took = taken(b), foe = event_at(b, C3_GB_EVENT_FAINT, 2, 0), own = event_at(b, C3_GB_EVENT_FAINT, 0, 0);
        CHECK(g > 0 && took > g && foe > took && own > foe && b->events[g].actor == 0 && b->events[g].target == 2 && !b->party[1][0].pp[0]);
    }
    own_turn(b, 8002, 2, 1, gc_held, away);
    CHECK(text_at(b, line) >= 0 && event_at(b, C3_GB_EVENT_FAINT, 0, 0) > text_at(b, line) && b->party[1][0].hp && !b->party[1][0].pp[0] && !b->party[0][0].grudge);
    own_turn(b, 8002, 2, 1, gc_strong, away); CHECK(b->party[0][0].hp < 999 && b->party[0][0].hp && b->party[1][0].pp[0] == 29 && count_text(b, "GRUDGE", -1) == 0);
    /* Not once it has acted, slept, or when nobody's move or no foe's did it. */
    own_turn(b, 8003, 2, 1, gc_held_fast, away); CHECK(!b->party[0][0].hp && count_text(b, "GRUDGE", -1) == 0 && b->party[1][0].pp[0] == 29);
    own_turn(b, 8003, 2, 1, gc_asleep, away); CHECK(!b->party[0][0].hp && count_text(b, "GRUDGE", -1) == 0 && b->party[1][0].pp[0] == 29);
    own_turn(b, 8004, 288, 150, gc_low_pair, idle); CHECK(!b->party[0][0].hp && count_text(b, "lost all", -1) == 0 && partner(b)->pp[1] == 29);
    own_turn(b, 8005, 288, 150, gc_poison, idle); CHECK(!b->party[0][0].hp && count_text(b, "to bear", -1) == 1 && count_text(b, "lost all", -1) == 0 && b->party[1][0].pp[0] == 29);
    typed_row(248, 148, 80, 14, 0, 100); own_turn(b, 8006, 288, 150, gc_due, idle); CHECK(!b->party[0][0].hp && count_text(b, " took\n", -1) == 1 && count_text(b, "lost all", -1) == 0 && b->party[1][0].pp[0] == 29);
    /* Neither Struggle nor Shadow Rush; Explosion's and recoil's victims are down. */
    own_turn(b, 8007, 288, 1, gc_struggle, idle); CHECK(!b->party[0][0].hp && uses_of(b, 2, 165) == 1 && b->party[1][0].hp && count_text(b, "lost all", -1) == 0 && b->party[1][0].pp[2] == 7);
    own_turn(b, 8008, 288, 0x164, gc_low, idle); CHECK(!b->party[0][0].hp && uses_of(b, 2, 0x164) == 1 && b->party[1][0].hp && count_text(b, "lost all", -1) == 0 && b->party[1][0].pp[0] == 30);   /* Shadow Rush takes no PP */
    own_turn(b, 8009, 288, 153, gc_low, idle); CHECK(!b->party[0][0].hp && count_text(b, "lost all", -1) == 0 && b->party[1][0].pp[0] == 29);
    own_turn(b, 8010, 2, 36, gc_frail, away); CHECK(!b->party[0][0].hp && !b->party[1][0].hp && count_text(b, "hit with recoil!", -1) == 1 && count_text(b, "lost all", -1) == 0 && b->party[1][0].pp[0] == 29);
    own_turn(b, 8010, 2, 36, gc_held, away); gc_name(36, line, sizeof line); CHECK(text_at(b, line) > text_at(b, "hit with recoil!") && !b->party[1][0].pp[0]);
    /* The move chosen, not the one it called; called and stored: the slot. */
    pack.bytes[128 + 2 * 56 + 14] = 1; own_turn(b, 8011, 288, 274, gc_assist, idle); gc_name(274, line, sizeof line); CHECK(uses_of(b, 2, 2) == 1 && count_text(b, line, 2) == 1 && !b->party[1][0].pp[0]);
    own_turn(b, 8012, 2, 1, gc_flown, away); gc_name(119, line, sizeof line); CHECK(uses_of(b, 2, 19) == 1 && count_text(b, line, 2) == 1 && !b->party[1][0].pp[0] && b->party[1][0].pp[1] == 9);
    /* A lock on the emptied move goes on. */
    own_turn(b, 8013, 2, 37, gc_held, away); CHECK(count_text(b, "lost all", 2) == 1 && !b->party[1][0].pp[0] && b->party[1][0].rampage);
    /* The other target is struck all the same. */
    own_turn(b, 8014, 2, 4, gc_held_pair, away); CHECK(count_text(b, "lost all", 2) == 1 && lost_by(b, 1, 2) > 0);
    {   /* A ball, a call or an item ends it; so does leaving. */
        for (unsigned kind = 2; kind < 5; ++kind) {
            const unsigned sp[4] = {90, 1, 2, 3};
            setup(b, 8015, sp, 2); foes_use(b, 150); b->party[1][b->active[1][1]].hp = 0;
            b->snag = 1; b->balls[4] = 5; b->party[1][0].shadow = 1; lead(b)->grudge = 1;
            b->bag_count = 1; b->bag[0].item = 14; b->bag[0].count = 5; b->bag[0].use = C3_GB_USE_MEDICINE; b->bag[0].param[3] = 0x10; lead(b)->status = C3_GB_POISON;   /* an Antidote */
            C3GeneralCommand c[2] = {{(uint8_t)kind, kind == 2 ? 4 : 0, kind == 2 ? 2 : kind == 4 ? b->active[0][0] : 0}, {0, 1, 2}};
            CHECK(c3_general_battle_turn(b, &pack, c, error) && !lead(b)->grudge && !(kind == 4 && lead(b)->status));
        }
        chase_setup(b, 8016); b->party[0][0].grudge = 1;
        const C3GeneralCommand rest = {0, 1, 0}; chase_turn(b, go2, rest, rest, rest); CHECK(b->active[0][0] == 2 && !b->party[0][0].grudge);
    }

    {   /* The ground's type in both slots, without a draw. */
        static const struct { uint8_t type; const char *name; } want[9] = {{12, "GRASS"}, {12, "GRASS"}, {4, "GROUND"}, {11, "WATER"}, {11, "WATER"}, {11, "WATER"}, {5, "ROCK"}, {5, "ROCK"}, {0, "NORMAL"}};
        for (gc_terrain = 0; gc_terrain < 10; ++gc_terrain) {
            const unsigned k = gc_terrain < 9 ? gc_terrain : 8;
            gc_types[0] = 3; gc_types[1] = 6; snprintf(line, sizeof line, "HERO transformed into\nthe %s type!", want[k].name);
            CHECK(own_draws(b, 8020, 293, 150, gc_ground) == 0 && count_text(b, line, 0) == 1 && lead(b)->pp[0] == 29);
            CHECK(lead(b)->types[0] == want[k].type && lead(b)->types[1] == want[k].type && lead(b)->retyped && lead(b)->own_types[0] == 3 && lead(b)->own_types[1] == 6);
            for (unsigned s = 0; s < 2; ++s) {   /* Either slot refuses it. */
                gc_types[s] = want[k].type; gc_types[s ^ 1u] = 3; own_turn(b, 8021, 293, 150, gc_ground, idle);
                CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "transformed", -1) == 0 && !lead(b)->retyped && lead(b)->types[s] == want[k].type && lead(b)->types[s ^ 1u] == 3);
            }
            gc_types[0] = 3; gc_types[1] = 6; own_turn(b, 8022, 289, 293, gc_ground, idle);   /* Snatched: the thief's type. */
            CHECK(count_text(b, line, 0) == 1 && lead(b)->types[0] == want[k].type && mark(b)->types[0] == 3 && mark(b)->types[1] == 6 && !mark(b)->retyped);
        }
    }
    {   /* Its own types come back when it leaves, or is next sent out. */
        chase_setup(b, 8023); lead(b)->moves[0] = 293; lead(b)->types[0] = 3; lead(b)->types[1] = 6; b->info.terrain = 2;
        for (unsigned i = 0; i < b->party_count[1]; ++i) { b->party[1][i].moves[1] = 150; b->party[1][i].pp[1] = 30; }
        const C3GeneralCommand use = {0, 0, 0}, rest = {0, 1, 0}; chase_turn(b, use, rest, rest, rest); CHECK(b->party[0][0].types[0] == 4 && b->party[0][0].types[1] == 4);
        b->info.terrain = 7; chase_turn(b, use, rest, rest, rest); CHECK(b->party[0][0].types[0] == 5 && b->party[0][0].types[1] == 5 && b->party[0][0].own_types[0] == 3);
        C3GeneralMon *in = &b->party[0][2]; in->types[0] = in->types[1] = 11; in->retyped = 1; in->own_types[0] = 14; in->own_types[1] = 2;
        chase_turn(b, go2, rest, rest, rest);
        CHECK(b->active[0][0] == 2 && b->party[0][0].types[0] == 3 && b->party[0][0].types[1] == 6 && !b->party[0][0].retyped && in->types[0] == 14 && in->types[1] == 2 && !in->retyped);
    }
    own_turn(b, 8024, 150, 150, NULL, idle); C3GeneralMon *l = lead(b); const uint32_t h = c3_general_battle_hash(b);
    uint8_t *const states[] = {&l->grudge, &l->types[0], &l->types[1], &l->retyped, &l->own_types[0], &l->own_types[1]};
    for (unsigned k = 0; k < sizeof states / sizeof *states; ++k) { ++*states[k]; CHECK(c3_general_battle_hash(b) != h); --*states[k]; }
    CHECK(c3_general_battle_hash(b) == h); c3_general_battle_mirror(b, &m); c3_general_battle_mirror(&m, &m); CHECK(c3_general_battle_hash(&m) == h);
}

static struct { uint16_t move; uint8_t type, by, types[2]; } cv;
static void cv_hit(C3GeneralBattle *b)
{
    p_alone(b); C3GeneralMon *l = lead(b);
    l->landed_move = cv.move; l->landed_type = cv.type; l->landed_by = cv.by; l->types[0] = cv.types[0]; l->types[1] = cv.types[1];
}
static void cv_locked(C3GeneralBattle *b) { cv_hit(b); mark(b)->charge = 1; }
static void cv_biding(C3GeneralBattle *b) { cv_hit(b); mark(b)->bide = 1; }
static void cv_rolling(C3GeneralBattle *b) { cv_hit(b); mark(b)->rampage = 1; mark(b)->rampage_turns = 3; }
/* Both foes out, the one at 3 first: `cv_first`, then the lead foe's move. */
enum { V_GHOST = 1, V_FRAIL = 2, V_FLOOR = 4, V_ASLEEP = 8, V_RAIN = 16, V_FIRE = 32, V_ROUGH = 64, V_RECHARGE = 128, V_WALL = 256, V_BOTH = 512, V_COAT = 1024 };
static uint16_t cv_first; static unsigned cv_how;
static void cv_pair(C3GeneralBattle *b)
{
    static const uint8_t fire[6] = {2, 2, 3, 2, 3, 2};
    C3GeneralMon *o = other_foe(b), *m = mark(b), *l = lead(b);
    if (cv_how & V_BOTH) partner(b)->stats[5] = 80; else p_alone(b);
    o->hp = 999; o->moves[0] = cv_first; o->pp[0] = 30; m->ability = o->ability = l->ability = 0; b->info.terrain = 2;
    if (cv_how & V_GHOST) m->types[0] = m->types[1] = 7;
    if (cv_how & V_FRAIL) m->hp = 1;
    if (cv_how & V_FLOOR) l->stages[0] = -6;
    if (cv_how & V_ASLEEP) { m->status = C3_GB_SLEEP; m->status_turns = 4; }
    if (cv_how & V_RAIN) { b->weather = 2; b->weather_turns = 5; }
    if (cv_how & V_FIRE) memcpy(m->ivs, fire, 6);
    if (cv_how & V_ROUGH) { l->ability = 0x18; m->hp = 1; }
    if (cv_how & V_RECHARGE) m->recharge = 1;
    if (cv_how & V_WALL) l->types[0] = l->types[1] = 7;
    if (cv_how & V_COAT) { m->stats[5] = 200; l->stats[5] = 1; }
}
/* The hero's action at target 3, after both quick foes have had theirs. */
static void cv_aim(C3GeneralBattle *b, uint32_t seed, uint16_t move, Prep prep, uint8_t target)
{
    const unsigned sp[4] = {10, 1, 200, 190};
    setup(b, seed, sp, 2); foes_use(b, 150); p_alone(b); lead(b)->moves[0] = move;
    if (prep) prep(b);
    C3GeneralCommand c[2] = {{0, 0, target}, idle}; CHECK(c3_general_battle_turn(b, &pack, c, error));
}
static void cv_slept(C3GeneralBattle *b) { lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 4; }
static void cv_slept_one(C3GeneralBattle *b) { cv_slept(b); other_foe(b)->hp = 0; }
static void cv_spent(C3GeneralBattle *b) { lead(b)->recharge = 1; }
static void cv_haunted(C3GeneralBattle *b) { lead(b)->types[0] = 7; }
static void cv_dizzy(C3GeneralBattle *b) { cv_pair(b); partner(b)->confusion = 5; }
static void cv_helped(C3GeneralBattle *b) { cv_pair(b); other_foe(b)->moves[1] = 14; }
static void check_conversion_2(C3GeneralBattle *b)
{
    static uint8_t was[18 * 44]; uint8_t *chart = pack.bytes + pack.types_at, *rows = pack.bytes + 128; memcpy(was, chart, sizeof was);
    static C3GeneralBattle m; const C3GeneralCommand rest = {0, 1, 0};
    CHECK(c3_general_effect_modelled(93));
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0); typed_row(176, 93, 0, 0, 5, 100); typed_row(1, 0, 40, 0, 0, 100); rows[1 * 56 + 7] = 1; rows[1 * 56 + 6] = 1;
    typed_row(130, 145, 100, 0, 0, 100); typed_row(13, 39, 80, 0, 4, 100); typed_row(143, 75, 140, 2, 0, 100); typed_row(76, 151, 120, 12, 0, 100); typed_row(19, 155, 40, 2, 0, 100); typed_row(117, 26, 0, 0, 5, 100);
    typed_row(205, 117, 30, 5, 0, 100); typed_row(109, 49, 0, 7, 0, 0);
    for (unsigned d = 0; d < 18; ++d) { p16(chart + 1 * 44 + 8 + d * 2, d == 2 || d == 3 || d == 14 ? 0x42 : d == 7 ? 0x43 : d == 13 || d == 0 ? 0x41 : 0x3F); p16(chart + 5 * 44 + 8 + d * 2, 0x3F); }

    {   /* One draw among the types that resist it or that it cannot touch, in id order. */
        static const uint8_t fit[4] = {2, 3, 7, 14}; static const uint8_t with[4][2] = {{0, 0}, {3, 0}, {0, 14}, {2, 3}}; unsigned seen = 0;
        for (unsigned w = 0; w < 4; ++w) for (uint32_t seed = 0; seed < 40; ++seed) {
            uint8_t left[4]; unsigned n = 0; char line[96];
            for (unsigned k = 0; k < 4; ++k) if (fit[k] != with[w][0] && fit[k] != with[w][1]) left[n++] = fit[k];
            cv.move = 1; cv.type = 1; cv.by = 3; cv.types[0] = with[w][0]; cv.types[1] = with[w][1];
            CHECK(own_draws(b, spread(seed), 176, 150, cv_hit) == 1);
            const unsigned got = lead(b)->types[0]; unsigned at = 0;
            while (at < n && left[at] != got) ++at;
            CHECK(at < n && lead(b)->types[1] == got && lead(b)->retyped && lead(b)->own_types[0] == with[w][0] && lead(b)->own_types[1] == with[w][1] && lead(b)->pp[0] == 29 && !lead(b)->landed_move);
            snprintf(line, sizeof line, "HERO transformed into\nthe %s type!", got == 2 ? "FLYING" : got == 3 ? "POISON" : got == 7 ? "GHOST" : "PSYCHC"); CHECK(count_text(b, line, 0) == 1 && count_text(b, "fail", -1) == 0);
            if (!w) {   /* The place is the draw itself: Confuse Ray's length, less the turn gone. */
                static C3GeneralBattle a; seen |= 1u << at;
                own_turn(&a, spread(seed), 109, 150, cv_hit, idle); CHECK(mark(&a)->confusion == at + 1);
            }
            /* The same draw over the same number of others takes the same place. */
            for (unsigned k = 0; k < 4; ++k) p16(chart + 6 * 44 + 8 + k * 2, 0x3F);
            for (unsigned d = 0; d < 18; ++d) p16(chart + 6 * 44 + 8 + d * 2, d >= 18 - n ? 0x42 : 0x3F);
            cv.type = 6; cv.types[0] = cv.types[1] = 0; own_turn(b, spread(seed), 176, 150, cv_hit, idle); CHECK(lead(b)->types[0] == 18 - n + at);
        }
        CHECK(seen == 15);
        p16(chart + 1 * 44 + 8 + 14 * 2, 0x3F); p16(chart + 1 * 44 + 8 + 7 * 2, 0x3F);   /* One left: a draw all the same. */
        cv.type = 1; cv.types[0] = 2; CHECK(own_draws(b, 8100, 176, 150, cv_hit) == 1 && lead(b)->types[0] == 3);
        cv.types[1] = 3; CHECK(own_draws(b, 8100, 176, 150, cv_hit) == 0 && count_text(b, "But it failed!", 0) == 1 && lead(b)->types[0] == 2 && lead(b)->types[1] == 3 && !lead(b)->retyped && lead(b)->pp[0] == 29);
    }
    cv.types[0] = cv.types[1] = 0; cv.type = 5; own_turn(b, 8101, 176, 150, cv_hit, idle); CHECK(count_text(b, "But it failed!", 0) == 1);   /* Nothing resists it. */
    cv.type = 1;
    {   static const uint16_t none[3] = {0, 0xFFFFu, 0x164};
        typed_row(0x164, 48, 90, 0, 0, 0);
        for (unsigned k = 0; k < 3; ++k) { cv.move = none[k]; CHECK(own_draws(b, 8102, 176, 150, cv_hit) == 0 && count_text(b, "But it failed!", 0) == 1 && !lead(b)->retyped && !lead(b)->landed_move); }
        cv.move = 165; typed_row(165, 48, 50, 0, 0, 100); own_turn(b, 8102, 176, 150, cv_hit, idle); CHECK(count_text(b, "transformed", 0) == 1); }
    {   /* A two-turn move or Bide while whoever stands there is locked. */
        static const uint16_t two[6] = {130, 13, 143, 76, 19, 117}; static const Prep lock[3] = {cv_locked, cv_biding, cv_rolling};
        for (unsigned k = 0; k < 6; ++k) for (unsigned j = 0; j < 4; ++j) {
            cv.move = two[k]; cv.by = 3; own_turn(b, 8103, 176, 150, j < 3 ? lock[j] : cv_hit, idle);
            CHECK(count_text(b, "transformed", 0) == (j == 3) && count_text(b, "But it failed!", 0) == (j != 3));
            cv.by = 4; own_turn(b, 8103, 176, 150, j < 3 ? lock[j] : cv_hit, idle); CHECK(count_text(b, "transformed", 0) == 1);
            cv.by = 3; cv.move = 1; own_turn(b, 8103, 176, 150, j < 3 ? lock[j] : cv_hit, idle); CHECK(count_text(b, "transformed", 0) == 1);
        }
    }
    memcpy(chart, was, sizeof was);

    {   /* What an action leaves with its target: 1 from position 3, then this. */
        typed_row(60, 0, 40, 6, 0, 1); typed_row(191, 112, 0, 4, 7, 0); typed_row(298, 199, 0, 0, 6, 100); typed_row(277, 183, 0, 14, 1, 100); rows[277 * 56] = 0; typed_row(289, 195, 0, 17, 1, 100); rows[289 * 56] = 0;   /* no priority: by speed */
        typed_row(153, 7, 100, 0, 4, 100); typed_row(36, 48, 40, 0, 0, 100); typed_row(248, 148, 80, 14, 0, 100); typed_row(174, 109, 0, 9, 1, 0); typed_row(237, 135, 1, 0, 0, 100); typed_row(311, 203, 50, 0, 0, 100);
        typed_row(45, 18, 0, 3, 4, 100); typed_row(63, 80, 90, 0, 0, 100); typed_row(274, 180, 0, 0, 1, 100); typed_row(119, 9, 0, 0, 1, 0); typed_row(4, 0, 40, 5, 4, 100);
        static const struct { uint16_t first, then, how, want; uint8_t type, by; } cases[] = {
            {1, 150, 0, 1, 0, 4}, {150, 1, 0, 1, 0, 3}, {1, 60, 0, 0xFFFFu, 0, 0}, {1, 1, V_WALL, 0xFFFFu, 0, 0}, {1, 1, V_ASLEEP, 0xFFFFu, 0, 0}, {1, 150, V_ASLEEP, 1, 0, 4}, {1, 63, V_RECHARGE, 0xFFFFu, 0, 0},
            {1, 45, 0, 45, 3, 3}, {1, 45, V_FLOOR, 0xFFFFu, 0, 0}, {1, 4, 0, 4, 5, 3}, {1, 191, 0, 191, 4, 3}, {1, 298, 0, 298, 0, 3}, {298, 298, 0, 0xFFFFu, 0, 0}, {277, 150, 0, 277, 14, 4}, {1, 277, 0, 0xFFFFu, 0, 0}, {289, 150, 0, 289, 17, 4}, {1, 289, 0, 0xFFFFu, 0, 0},
            {1, 153, 0, 1, 0, 4}, {1, 36, V_FRAIL, 1, 0, 4}, {1, 1, V_ROUGH, 1, 0, 4}, {1, 248, 0, 248, 14, 3}, {248, 248, 0, 0xFFFFu, 0, 0}, {1, 174, V_GHOST, 174, 9, 3}, {1, 174, 0, 1, 0, 4}, {1, 174, V_ASLEEP, 1, 0, 4}, {1, 174, V_GHOST | V_ASLEEP, 0xFFFFu, 0, 0},
            {1, 237, V_FIRE, 237, 10, 3}, {1, 311, V_RAIN, 311, 11, 3}, {1, 311, 0, 311, 0, 3}, {1, 19, 0, 19, 2, 3}, {1, 13, 0, 13, 0, 3}, {1, 119, 0, 0xFFFFu, 0, 0}, {1, 274, 0, 0xFFFFu, 0, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            cv_first = cases[i].first; cv_how = cases[i].how;
            own_turn(b, 8110 + i, 150, cases[i].then, cv_pair, idle);
            const C3GeneralMon *l = lead(b); const int ok = l->landed_move == cases[i].want && (cases[i].want == 0xFFFFu || (l->landed_type == cases[i].type && l->landed_by == cases[i].by));
            if (!ok) { fprintf(stderr, "conversion 2 case %u: %u then %u: %u type %u by %u\n", i, cases[i].first, cases[i].then, l->landed_move, l->landed_type, l->landed_by);
                for (uint32_t e = 0; e < b->event_count; ++e) fprintf(stderr, "case ev %u>%u %s\n", b->events[e].actor, b->events[e].target, b->events[e].text); }
            CHECK(ok);
        }
    }
    cv_first = 150; cv_how = 0; own_turn(b, 8160, 150, 150, cv_pair, idle); CHECK(!lead(b)->landed_move && !mark(b)->landed_move);
    typed_row(182, 111, 0, 0, 5, 0); rows[182 * 56] = 3; own_turn(b, 8161, 182, 1, p_alone, idle); CHECK(count_text(b, "protected itself!", 0) && hp_lost(b, 0) == 0 && lead(b)->landed_move == 0xFFFFu);
    own_turn(b, 8162, 1, 150, p_alone, idle); CHECK(!mark(b)->landed_move && hp_lost(b, 2) > 0);   /* It has acted since. */
    own_turn(b, 8163, 1, 1, p_alone, idle); CHECK(lead(b)->landed_move == 1 && lead(b)->landed_by == 3 && !mark(b)->landed_move);
    {   /* Everyone a spread move strikes, one it misses too; the partner's Teeter Dance. */
        cv_how = V_BOTH; cv_first = 150; own_turn(b, 8164, 150, 4, cv_pair, rest); CHECK(lead(b)->landed_move == 4 && partner(b)->landed_move == 4);
        own_turn(b, 8165, 150, 298, cv_pair, rest); CHECK(lead(b)->landed_move == 298 && partner(b)->landed_move == 298 && other_foe(b)->landed_move == 298 && other_foe(b)->landed_by == 3);
        cv_how = V_BOTH | V_WALL; own_turn(b, 8166, 150, 4, cv_pair, rest); CHECK(lead(b)->landed_move == 4);
        typed_row(4, 0, 40, 0, 4, 100); own_turn(b, 8166, 150, 4, cv_pair, rest); CHECK(lead(b)->landed_move == 0xFFFFu && partner(b)->landed_move == 4);
        cv_how = V_BOTH; cv_first = 4; own_turn(b, 8167, 150, 153, cv_pair, rest); CHECK(!b->party[1][0].hp && hp_lost(b, 1) > 0 && partner(b)->landed_move == 4 && lead(b)->landed_move == 4);
        cv_first = 150; own_turn(b, 8168, 150, 298, cv_dizzy, rest); CHECK(lead(b)->landed_move == 298 && partner(b)->landed_move == 0xFFFFu && other_foe(b)->landed_move == 298);
        unsigned who = 0; typed_row(37, 27, 40, 0, 3, 100); cv_first = 4;   /* A random target: the other keeps its own. */
        for (uint32_t seed = 0; seed < 24; ++seed) {
            own_turn(b, spread(seed), 150, 37, cv_pair, rest); const int one = lead(b)->landed_move == 37; who |= 1u << one;
            CHECK(uses_of(b, 2, 37) == 1 && (one ? lead(b) : partner(b))->landed_move == 37 && (one ? partner(b) : lead(b))->landed_move == 4);
        }
        CHECK(who == 3);
    }
    {   /* Stopped before its move, the target is the command's or, for a spread move or one gone, the first foe up. */
        typed_row(1, 0, 40, 0, 0, 100);
        cv_aim(b, 8190, 1, cv_slept, 3); CHECK(!mark(b)->landed_move && other_foe(b)->landed_move == 0xFFFFu);
        cv_aim(b, 8190, 4, cv_slept, 3); CHECK(mark(b)->landed_move == 0xFFFFu && !other_foe(b)->landed_move);
        cv_aim(b, 8190, 1, cv_slept_one, 3); CHECK(mark(b)->landed_move == 0xFFFFu);
        cv_aim(b, 8190, 150, cv_slept, 3); CHECK(!mark(b)->landed_move && !other_foe(b)->landed_move);
        cv_aim(b, 8190, 1, cv_spent, 3); CHECK(mark(b)->landed_move == 0xFFFFu && !other_foe(b)->landed_move);   /* no command of its own */
        cv_aim(b, 8190, 1, cv_slept, 0); CHECK(mark(b)->landed_move == 0xFFFFu && !other_foe(b)->landed_move);
        cv_aim(b, 8190, 174, cv_haunted, 3); CHECK(other_foe(b)->cursed && !mark(b)->landed_move && other_foe(b)->landed_move == 174 && other_foe(b)->landed_by == 1);
        /* A called move for its own user leaves the foes alone. */
        typed_row(14, 50, 0, 6, 5, 0); rows[14 * 56 + 14] = 1; cv_how = 0; cv_first = 1; own_turn(b, 8191, 150, 274, cv_helped, idle);
        CHECK(uses_of(b, 2, 14) == 1 && mark(b)->stages[0] == 2 && lead(b)->landed_move == 1 && lead(b)->landed_by == 4); rows[14 * 56 + 14] = 0;
    }    {   /* A called move as itself; Mirror Move keeps the caller's caller. */
        cv_how = 0; cv_first = 150; typed_row(267, 173, 0, 0, 1, 95); typed_row(89, 0, 40, 4, 0, 100); typed_row(75, 0, 40, 12, 0, 100); typed_row(92, 0, 40, 3, 0, 100);
        for (unsigned g = 0; g < 10; ++g) typed_row((const uint16_t[]){78, 75, 89, 56, 57, 61, 157, 247, 129, 129}[g], 0, 40, g + 1, 0, 0);
        own_turn(b, 8170, 150, 267, cv_pair, idle); CHECK(lead(b)->landed_move == 89 && lead(b)->landed_type == 3 && lead(b)->landed_by == 3 && !lead(b)->mirror_move);
        rows[267 * 56 + 10] = 1; own_turn(b, 8170, 150, 267, cv_pair, idle); CHECK(lead(b)->landed_move == 89 && lead(b)->mirror_move == 267); rows[267 * 56 + 10] = 0;
    }
    rows[277 * 56] = rows[289 * 56] = 4;
    {   /* Sent back by Magic Coat: its holder's, on whoever used it. */
        typed_row(92, 33, 0, 3, 0, 100); rows[92 * 56 + 8] = 1; own_turn(b, 8171, 277, 92, p_alone, idle);
        CHECK(count_text(b, "bounced back", 0) == 1 && b->party[1][0].status == C3_GB_TOXIC && mark(b)->landed_move == 92 && mark(b)->landed_type == 3 && mark(b)->landed_by == 1 && !lead(b)->landed_move);
    }
    {   /* Snatched: the thief is left as the victim's target. */
        typed_row(14, 50, 0, 6, 5, 0); rows[14 * 56 + 9] = 1; own_turn(b, 8172, 289, 14, p_alone, idle);
        CHECK(lead(b)->stages[0] == 2 && lead(b)->landed_move == 14 && lead(b)->landed_type == 6 && lead(b)->landed_by == 3 && !mark(b)->landed_move);
    }
    {   /* The charge turn has met its target already, for Mirror Move as well. */
        rows[19 * 56 + 10] = 1; cv_first = 150; own_turn(b, 8173, 150, 19, cv_pair, idle); CHECK(mark(b)->charge && mark(b)->vanish && lead(b)->hp == 999 && lead(b)->landed_move == 19 && lead(b)->mirror_move == 19 && lead(b)->mirror_from[0] == 19);
        lead(b)->moves[0] = 176; C3GeneralCommand c[2] = {{0, 0, 2}, idle}; p16(chart + 2 * 44 + 8 + 13 * 2, 0x42);
        CHECK(c3_general_battle_turn(b, &pack, c, error) && count_text(b, "But it failed!", 0) == 1 && !lead(b)->retyped && lead(b)->hp < 999 && lead(b)->landed_move == 19);
        CHECK(c3_general_battle_turn(b, &pack, c, error) && count_text(b, "transformed into\nthe ELECTR type!", 0) == 1 && lead(b)->types[0] == 13);
        memcpy(chart, was, sizeof was);
    }
    {   /* A ball, a call or an item forgets it; so does leaving the field. */
        for (unsigned kind = 2; kind < 5; ++kind) {
            const unsigned sp[4] = {90, 1, 2, 3};
            setup(b, 8180, sp, 2); foes_use(b, 150); b->party[1][b->active[1][1]].hp = 0;
            b->snag = 1; b->balls[4] = 5; b->party[1][0].shadow = 1; lead(b)->landed_move = 1;
            b->bag_count = 1; b->bag[0].item = 14; b->bag[0].count = 5; b->bag[0].use = C3_GB_USE_MEDICINE; b->bag[0].param[3] = 0x10; lead(b)->status = C3_GB_POISON;   /* an Antidote */
            C3GeneralCommand c[2] = {{(uint8_t)kind, kind == 2 ? 4 : 0, kind == 2 ? 2 : kind == 4 ? b->active[0][0] : 0}, {0, 1, 2}};
            CHECK(c3_general_battle_turn(b, &pack, c, error) && !lead(b)->landed_move && !(kind == 4 && lead(b)->status));
        }
        chase_setup(b, 8181); for (unsigned i = 0; i < b->party_count[1]; ++i) { b->party[1][i].moves[1] = 150; b->party[1][i].pp[1] = 30; }
        b->party[0][0].landed_move = 1; b->party[0][0].landed_type = 4; b->party[0][0].landed_by = 3; b->party[0][2].landed_move = 1;
        chase_turn(b, go2, rest, rest, rest); CHECK(b->active[0][0] == 2 && !b->party[0][0].landed_move && !b->party[0][0].landed_type && !b->party[0][0].landed_by);
    }
    own_turn(b, 8182, 150, 1, p_alone, idle); C3GeneralMon *l = lead(b); const uint32_t h = c3_general_battle_hash(b);
    ++l->landed_move; CHECK(c3_general_battle_hash(b) != h); --l->landed_move; ++l->landed_type; CHECK(c3_general_battle_hash(b) != h); --l->landed_type; ++l->landed_by; CHECK(c3_general_battle_hash(b) != h); --l->landed_by;
    CHECK(c3_general_battle_hash(b) == h); c3_general_battle_mirror(b, &m); CHECK(m.party[1][0].landed_by == 1 && m.party[1][0].landed_move == 1); c3_general_battle_mirror(&m, &m); CHECK(c3_general_battle_hash(&m) == h);
    memcpy(chart, was, sizeof was);
}

/* The strikes of a turn: "X's attack!" lines, the HP bars after them. */
static unsigned bu_strikes(const C3GeneralBattle *b, unsigned hurt[6], char who[7])
{
    unsigned n = 0; who[0] = 0;
    for (uint32_t i = 0; i + 1 < b->event_count; ++i) {
        const char *s = strstr(b->events[i].text, "'s attack!");
        if (!s || strstr(b->events[i].text, "took")) continue;
        CHECK(n < 6 && b->events[i + 1].kind == C3_GB_EVENT_HP); hurt[n] = b->events[i + 1].damage; who[n++] = b->events[i].text[0]; who[n] = 0;
    }
    return n;
}
static void bu_party(C3GeneralBattle *b)
{
    /* A: HERO 50; B: FOE 100; C: HERO 20; D: FOE 50 (base Attack 100 and 40). */
    static const uint8_t species[4] = {1, 2, 1, 2}, level[4] = {50, 100, 20, 50};
    for (unsigned i = 0; i < 4; ++i) { C3GeneralMon *m = &b->party[0][i]; m->species = species[i]; m->level = level[i]; m->party_slot = (uint8_t)i; snprintf(m->name, sizeof m->name, "%c", 'A' + (int)i); }
    b->party[1][b->active[1][1]].hp = 0;
}
static Prep bu_more;
static void bu_turn(C3GeneralBattle *b, uint32_t seed, uint16_t move, uint16_t foe, Prep prep)
{
    const unsigned sp[4] = {90, 1, 2, 3}; bu_more = prep;
    setup(b, seed, sp, 4); lead(b)->moves[0] = move; foes_use(b, foe); bu_party(b); if (prep) prep(b);
    C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error));
}
static void bu_sick(C3GeneralBattle *b) { lead(b)->status = C3_GB_POISON; b->party[0][2].status = C3_GB_SLEEP; }
static void bu_down(C3GeneralBattle *b) { b->party[0][1].hp = 0; }
static void bu_none(C3GeneralBattle *b) { for (unsigned i = 0; i < 4; ++i) b->party[0][i].status = C3_GB_POISON; }
static void bu_order(C3GeneralBattle *b) { for (unsigned i = 0; i < 4; ++i) b->party[0][i].party_slot = 0; }   /* as a CPU side's or a link party's */
static void bu_wall(C3GeneralBattle *b)
{
    C3GeneralMon *m = mark(b), *l = lead(b); m->stats[2] = m->stats[4] = 999; m->stages[1] = m->stages[3] = 6; m->types[0] = m->types[1] = 8; m->ability = 0x19; b->screens[1][0] = b->screens[1][1] = 5;
    l->stats[1] = l->stats[3] = 1; l->stages[0] = l->stages[2] = -6; l->types[0] = 17; l->ability = 0x25;
}
static void bu_help(C3GeneralBattle *b) { C3GeneralMon *m = &b->party[0][b->active[0][1]]; m->moves[1] = 270; m->pp[1] = 10; }
static void bu_split(C3GeneralBattle *b) { b->owner_split = 1; b->owner[0][0] = b->owner[0][3] = 0; b->owner[0][1] = b->owner[0][2] = 1; }
static void bu_weak(C3GeneralBattle *b) { mark(b)->hp = 15; }
static void bu_grudge(C3GeneralBattle *b) { bu_weak(b); mark(b)->grudge = 1; }
static void bu_bond(C3GeneralBattle *b) { bu_weak(b); mark(b)->bond = 1; lead(b)->stages[4] = 2; }
static void bu_rage(C3GeneralBattle *b) { mark(b)->rage = 1; mark(b)->moves[0] = 99; }
static void bu_bide(C3GeneralBattle *b) { mark(b)->bide = 1; mark(b)->bide_count = 0; mark(b)->moves[0] = 117; }
static void bu_crit(C3GeneralBattle *b) { b->info.critical = 1; lead(b)->focus_energy = 1; }
static void bu_shell(C3GeneralBattle *b) { bu_crit(b); mark(b)->ability = 0x4B; }
static void bu_endure(C3GeneralBattle *b) { mark(b)->hp = 5; mark(b)->protect = 2; }
static void bu_even(C3GeneralBattle *b) { lead(b)->stats[1] = mark(b)->stats[2] = 100; lead(b)->types[0] = lead(b)->types[1] = 3; }
static void check_beat_up(C3GeneralBattle *b)
{
    unsigned hurt[6]; char who[7]; static C3GeneralBattle a;
    static uint8_t was[18 * 44]; uint8_t *chart = pack.bytes + pack.types_at, *rows = pack.bytes + 128; memcpy(was, chart, sizeof was);
    CHECK(c3_general_effect_modelled(154));
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0); typed_row(251, 154, 10, 17, 0, 100); rows[251 * 56 + 7] = rows[251 * 56 + 10] = 1; typed_row(243, 144, 1, 14, 0, 100); rows[243 * 56] = (uint8_t)-5; typed_row(1, 0, 40, 0, 0, 100);
    typed_row(99, 81, 20, 0, 0, 0); typed_row(270, 176, 0, 0, 5, 0); rows[270 * 56] = 5; typed_row(117, 26, 1, 0, 0, 100);
    p16(chart + 17 * 44 + 8 + 8 * 2, 0x43);   /* Steel would not feel a Dark move at all. */

    /* Base Attack 100 and 60, base Defense 90 and the target's 40:
     * 100 x 10 x 22 / 40 / 50 + 2 = 13; 60 x 10 x 42 / 40 / 50 + 2 = 14; 100 x 10 x 10 / 40 / 50 + 2 = 7; 60 x 10 x 22 / 40 / 50 + 2 = 8. */
    static const unsigned full[4] = {13, 14, 7, 8}, half[4] = {19, 21, 10, 12};
    uint8_t *stat = pack.bytes + pack.species_at, old[4]; memcpy(old, stat + 284 + 0x88, 2); memcpy(old + 2, stat + 2 * 284 + 0x86, 2); p16(stat + 284 + 0x88, 90); p16(stat + 2 * 284 + 0x86, 60);
    static const struct { Prep prep; const char *who; unsigned draws; } cases[] = {
        {NULL, "ABCD", 5}, {bu_sick, "BD", 3}, {bu_down, "ACD", 4}, {bu_none, "", 1}, {bu_order, "ABCD", 5}, {bu_wall, "ABCD", 5}, {bu_help, "ABCD", 5}, {bu_split, "AD", 3}, {bu_shell, "ABCD", 5}, {bu_crit, "ABCD", 9}, {bu_rage, "ABCD", 5}, {bu_bide, "ABCD", 5}};
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        unsigned low[4] = {999, 999, 999, 999}, high[4] = {0}, crits = 0, ever = 0;
        for (uint32_t seed = 0; seed < 120; ++seed) {
            bu_turn(&a, spread(seed), 150, 150, cases[i].prep); const uint64_t none = a.rng.draws;
            bu_turn(b, spread(seed), 251, 150, cases[i].prep);
            const unsigned n = bu_strikes(b, hurt, who); unsigned sum = 0;
            CHECK(!strcmp(who, cases[i].who) && n == strlen(who) && b->rng.draws - none == cases[i].draws && lead(b)->pp[0] == 29);
            CHECK(count_text(b, "But it failed!", 0) == !n && count_text(b, "time(s)", -1) + count_text(b, "effective", -1) + count_text(b, "affect", -1) == 0);
            for (unsigned k = 0; k < n; ++k) {
                const unsigned w = (unsigned)(who[k] - 'A'); sum += hurt[k];
                if (cases[i].prep == bu_crit) { const unsigned c = hurt[k] > full[w]; crits += c; CHECK(hurt[k] <= full[w] * 2 && hurt[k] >= full[w] * 85 / 100); continue; }
                if (hurt[k] < low[w]) low[w] = hurt[k];
                if (hurt[k] > high[w]) high[w] = hurt[k];
            }
            CHECK(999u - mark(b)->hp == sum);
            CHECK(mark(b)->mirror_move == (n ? 251 : 0));
            if (cases[i].prep == bu_crit) CHECK(count_text(b, "A critical hit!", -1) >= crits);   /* one at the lowest rolls may not show */
            ever += crits; crits = 0;
            if (cases[i].prep == bu_rage) CHECK(count_text(b, "RAGE is building!", 2) == 4 && mark(b)->stages[0] == 4);
        }
        CHECK((ever > 60) == (cases[i].prep == bu_crit));
        for (const char *w = cases[i].who; *w && cases[i].prep != bu_crit; ++w) {   /* The draw takes 0..15 % off. */
            const unsigned top = cases[i].prep == bu_help ? half[*w - 'A'] : full[*w - 'A'];
            CHECK(high[*w - 'A'] == top && low[*w - 'A'] == top * 85 / 100);
        }
    }
    {   /* The draw itself takes off 0..15 %: an ordinary hit of 100 at the same place in the stream shows it. */
        typed_row(100, 0, 223, 2, 0, 100);
        for (uint32_t seed = 0; seed < 60; ++seed) {
            bu_turn(b, spread(seed), 100, 150, bu_even); const unsigned lost = 999u - mark(b)->hp; CHECK(lost >= 85 && lost <= 100);
            bu_turn(b, spread(seed), 251, 150, bu_even); (void)bu_strikes(b, hurt, who); CHECK(hurt[0] == 13 * (100 - (lost - 85)) / 100);
        }
    }
    {   /* The partner's: the same party, whoever leads it. On one's own side there is neither bond nor grudge. */
        const unsigned sp[4] = {90, 1, 2, 3}; C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}}, on[2] = {{0, 0, 1}, {0, 1, 0}};
        setup(b, 8210, sp, 4); lead(b)->moves[0] = 150; foes_use(b, 150); bu_party(b); C3GeneralMon *q = &b->party[0][b->active[0][1]]; q->moves[0] = 251; q->pp[0] = 10;
        CHECK(c3_general_battle_turn(b, &pack, c, error) && bu_strikes(b, hurt, who) == 4 && !strcmp(who, "ABCD"));
        setup(b, 8211, sp, 4); lead(b)->moves[0] = 251; foes_use(b, 150); bu_party(b); q = &b->party[0][b->active[0][1]]; q->hp = 15; q->grudge = q->bond = 1;
        CHECK(c3_general_battle_turn(b, &pack, on, error) && bu_strikes(b, hurt, who) >= 1 && !b->party[0][1].hp && b->party[0][0].hp == 999 && b->party[0][0].pp[0] == 29 && count_text(b, "with it!", -1) + count_text(b, "GRUDGE", -1) == 0);
    }    /* Down after the second strike, no more after it. */
    bu_turn(b, 8200, 251, 150, bu_weak); CHECK(bu_strikes(b, hurt, who) == 2 && !strcmp(who, "AB") && hurt[1] >= 15 - hurt[0] && !b->party[1][0].hp && event_at(b, C3_GB_EVENT_FAINT, 2, 0) > text_at(b, "B's attack!"));
    bu_turn(b, 8201, 251, 150, bu_grudge); CHECK(count_text(b, "'s ?\nlost all its PP due to the GRUDGE!", 0) == 1 && !b->party[0][0].pp[0] && b->party[0][1].pp[0] == 30 && bu_strikes(b, hurt, who) == 2);
    bu_turn(b, 8202, 251, 150, bu_bond); CHECK(!b->party[0][0].hp && !b->party[0][0].stages[4] && b->party[0][1].hp == 999 && !b->party[1][0].hp && bu_strikes(b, hurt, who) == 2 && event_at(b, C3_GB_EVENT_FAINT, 0, 0) >= 0 && event_at(b, C3_GB_EVENT_FAINT, 0, 0) < event_at(b, C3_GB_EVENT_FAINT, 2, 0));
    bu_turn(b, 8203, 251, 150, bu_endure); CHECK(mark(b)->hp >= 1 && bu_strikes(b, hurt, who) == 4);
    /* A user that is down on its luck still sends the others; one roll misses for all. */
    typed_row(251, 154, 10, 17, 0, 1); rows[251 * 56 + 7] = 1;
    bu_turn(b, 8204, 251, 150, NULL); CHECK(count_text(b, "missed!", -1) == 1 && bu_strikes(b, hurt, who) == 0 && mark(b)->hp == 999 && count_text(b, "fail", -1) == 0);
    typed_row(251, 154, 10, 17, 0, 100); rows[251 * 56 + 7] = 1; typed_row(182, 111, 0, 0, 5, 0); rows[182 * 56] = 3;
    bu_turn(b, 8205, 251, 182, NULL); CHECK(count_text(b, "protected itself!", 2) && bu_strikes(b, hurt, who) == 0);
    /* Mirror Coat answers the last strike; what Bide stores is all of them. */
    bu_turn(b, 8206, 251, 243, NULL); CHECK(bu_strikes(b, hurt, who) == 4 && hp_lost(b, 0) == 2 * hurt[3]);
    bu_turn(b, 8207, 251, 117, bu_bide); (void)bu_strikes(b, hurt, who); CHECK(count_text(b, "storing energy!", 2) == 1 && mark(b)->bide_damage == hurt[0] + hurt[1] + hurt[2] + hurt[3] && mark(b)->bide_by == 1);
    /* A foe's: its own party in order, without "Foe". */
    bu_turn(b, 8208, 150, 251, NULL); { const unsigned n = bu_strikes(b, hurt, who); unsigned up = 0; for (unsigned i = 0; i < b->party_count[1]; ++i) up += b->party[1][i].hp != 0; CHECK(n == up && who[0] == 'F' && count_text(b, "FOE's attack!", -1) == n && count_text(b, "Foe FOE's attack!", -1) == 0); }
    memcpy(chart, was, sizeof was); memcpy(stat + 284 + 0x88, old, 2); memcpy(stat + 2 * 284 + 0x86, old + 2, 2);
}

/* Metronome and Sleep Talk. The rows' lists: byte 12 and byte 15. */
static void ms_lists(unsigned byte, const uint16_t *ids, unsigned n)
{
    for (unsigned i = 0; i < pack.moves; ++i) pack.bytes[128 + i * 56 + byte] = 0;
    for (unsigned i = 0; i < n; ++i) pack.bytes[128 + ids[i] * 56 + byte] = 1;
}
/* Assist's pool, for its draws: 1, 4 and 354 with the partner. */
static void ms_mate(C3GeneralBattle *b) { memset(partner(b)->moves, 0, sizeof partner(b)->moves); partner(b)->moves[0] = 1; partner(b)->moves[1] = 150; partner(b)->moves[2] = 4; partner(b)->moves[3] = 354; }
static void ms_mate2(C3GeneralBattle *b) { ms_mate(b); partner(b)->moves[3] = 0; }
/* The lead sleeps on `ms_turns` more turns; its other slots hold ms_slot. */
static uint16_t ms_slot[3]; static uint8_t ms_pp[3], ms_turns; static Prep ms_more;
static void ms_asleep(C3GeneralBattle *b)
{
    C3GeneralMon *m = lead(b); ms_mate2(b); m->status = C3_GB_SLEEP; m->status_turns = ms_turns;
    for (unsigned i = 0; i < 3; ++i) { m->moves[i + 1] = ms_slot[i]; m->pp[i + 1] = ms_pp[i]; }
    if (ms_more) ms_more(b);
}
static void ms_set(uint16_t a, uint16_t c, uint16_t d, uint8_t turns, Prep more)
{ ms_slot[0] = a; ms_slot[1] = c; ms_slot[2] = d; ms_pp[0] = ms_pp[1] = ms_pp[2] = 30; ms_turns = turns; ms_more = more; }
static void ms_awake(C3GeneralBattle *b) { lead(b)->status = lead(b)->status_turns = 0; }
static void ms_early(C3GeneralBattle *b) { lead(b)->ability = 0x30; }
static void ms_disabled(C3GeneralBattle *b) { lead(b)->disabled_move = 1; lead(b)->disable_turns = 3; }
static void ms_torment(C3GeneralBattle *b) { lead(b)->tormented = 1; lead(b)->last_move = 1; }
static void ms_sealed(C3GeneralBattle *b) { mark(b)->imprison = 1; mark(b)->moves[0] = 353; mark(b)->moves[1] = 1; mark(b)->moves[2] = mark(b)->moves[3] = 0; }   /* 150 stays the partner's to use */
static void ms_grudge(C3GeneralBattle *b) { mark(b)->hp = 1; mark(b)->grudge = 1; }
static void ms_bell(C3GeneralBattle *b) { partner(b)->moves[1] = 215; }
static void ms_last(C3GeneralBattle *b) { ms_mate(b); lead(b)->pp[0] = 1; }
static void ms_spore(C3GeneralBattle *b) { ms_mate(b); mark(b)->ability = 0x1B; }
static void ms_seen(C3GeneralBattle *b) { p_alone(b); lead(b)->locked_by = 3; lead(b)->locked_turns = 2; }   /* the foe cannot miss it */
static void check_metronome_sleep_talk(C3GeneralBattle *b)
{
    static C3GeneralBattle a; uint8_t *rows = pack.bytes + 128, keep[2][360]; CHECK(pack.moves <= 360);
    CHECK(c3_general_effect_modelled(83) && c3_general_effect_modelled(97));
    typed_row(118, 83, 0, 0, 1, 0); typed_row(214, 97, 0, 0, 1, 0); typed_row(274, 180, 0, 0, 1, 0); typed_row(150, 85, 0, 0, 5, 0); typed_row(353, 85, 0, 0, 5, 0); typed_row(264, 170, 50, 0, 0, 0); typed_row(19, 155, 40, 2, 0, 0);
    assist_row(1, 0, 40, 0, 0); assist_row(4, 0, 40, 0, 4); assist_row(354, 85, 0, 0, 5); typed_row(3, 29, 10, 0, 0, 0); typed_row(253, 117, 30, 0, 0, 0); typed_row(215, 102, 0, 0, 5, 0);
    for (unsigned i = 0; i < pack.moves; ++i) { keep[0][i] = rows[i * 56 + 12]; keep[1][i] = rows[i * 56 + 15]; }
    own_turn(b, 8300, 150, 150, ms_mate, idle); const uint64_t rest = b->rng.draws;
    {   /* By id, one draw, then the target's; Focus Punch, "????" and Shadow Rush never, whatever the row says. */
        static const uint16_t list[] = {1, 4, 264, 354, 355, 356}; unsigned seen = 0; ms_lists(12, list, 6);
        for (uint32_t k = 0; k < 60; ++k) {
            own_turn(&a, spread(k), 274, 150, ms_mate, idle); own_turn(b, spread(k), 118, 150, ms_mate, idle);
            const int u = event_at(b, C3_GB_EVENT_MOVE, 0, 0), w = event_at(&a, C3_GB_EVENT_MOVE, 0, 0);
            CHECK(u == 0 && w == 0 && b->events[0].move == 118 && b->events[1].kind == C3_GB_EVENT_MOVE && b->events[1].actor == 0 && b->events[1].move == a.events[1].move);
            CHECK(b->rng.draws == a.rng.draws && hp_lost(b, 2) == hp_lost(&a, 2));
            const unsigned id = b->events[1].move; seen |= id == 1 ? 1u : id == 4 ? 2u : id == 354 ? 4u : 8u;
            CHECK(lead(b)->pp[0] == 29 && lead(b)->pp[1] == 30 && lead(b)->last_move == 118 && !mark(b)->mirror_move && !lead(b)->called_move);
        }
        CHECK(seen == 7);
    }
    {   /* Its last PP is enough. */
        static const uint16_t one[] = {1}; ms_lists(12, one, 1); own_turn(b, 8306, 118, 150, ms_last, idle); CHECK(!lead(b)->pp[0] && hp_lost(b, 2) > 0 && count_text(b, "no PP", -1) == 0);
    }
    ms_lists(12, NULL, 0); own_turn(b, 8300, 118, 150, ms_mate, idle); CHECK(count_text(b, "But it failed!", 0) == 1 && b->rng.draws == rest && lead(b)->pp[0] == 29);
    {   /* It may call a caller, and a two-turn move: one PP for both turns. */
        static const uint16_t assist[] = {274}, fly[] = {19}; C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        ms_lists(12, assist, 1); own_turn(b, 8301, 118, 150, ms_mate2, idle); CHECK(uses_of(b, 0, 118) == 1 && uses_of(b, 0, 274) == 1 && uses_of(b, 0, 1) + uses_of(b, 0, 4) == 1);
        ms_lists(12, fly, 1); own_turn(b, 8302, 118, 150, ms_mate2, idle); CHECK(count_text(b, "flew up high!", 0) == 1 && lead(b)->charge == 1 && lead(b)->called_move == 19 && hp_lost(b, 2) == 0);
        ms_lists(12, assist, 1); CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(uses_of(b, 0, 19) == 1 && uses_of(b, 0, 118) == 0 && hp_lost(b, 2) > 0 && lead(b)->pp[0] == 29 && !lead(b)->charge);
    }
    {   /* Sleep Talk: the three lines, one PP, and Assist's draws. */
        static const uint16_t list[] = {1, 3, 4, 253, 354, 356}; ms_lists(15, list, 6); unsigned seen = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            ms_set(1, 150, 4, 5, NULL); own_turn(&a, spread(k), 274, 150, ms_mate2, idle); own_turn(b, spread(k), 214, 150, ms_asleep, idle);
            CHECK(!strcmp(b->events[0].text, "HERO is fast asleep.") && b->events[1].kind == C3_GB_EVENT_MOVE && b->events[1].move == 214 && b->events[2].kind == C3_GB_EVENT_MOVE && b->events[2].actor == 0 && b->events[2].move == a.events[1].move);
            CHECK(b->rng.draws == a.rng.draws && hp_lost(b, 2) > 0 && hp_lost(b, 2) == hp_lost(&a, 2) && lead(b)->status == C3_GB_SLEEP && lead(b)->status_turns == 4);
            CHECK(lead(b)->pp[0] == 29 && lead(b)->pp[1] == 30 && lead(b)->pp[2] == 30 && lead(b)->pp[3] == 30 && lead(b)->last_move == 214);
            seen |= b->events[2].move == 1 ? 1u : 2u;
        }
        CHECK(seen == 3);
        /* Awake, waking now (Early Bird counts two): nothing is drawn. */
        static const struct { Prep more; uint8_t turns, woke, slept; uint16_t slot; } fails[] = {{ms_awake, 0, 0, 0, 1}, {NULL, 1, 1, 0, 1}, {ms_early, 2, 1, 0, 1}, {NULL, 5, 0, 1, 150}, {NULL, 5, 0, 1, 0}, {ms_disabled, 5, 0, 1, 1}, {ms_torment, 5, 0, 1, 1}, {ms_sealed, 5, 0, 1, 1}};
        for (unsigned i = 0; i < sizeof fails / sizeof *fails; ++i) {
            ms_set(fails[i].slot, 0, 0, fails[i].turns, fails[i].more); own_turn(b, 8300, 214, 150, ms_asleep, idle);
            CHECK(count_text(b, "But it failed!", 0) == 1 && b->rng.draws == rest && uses_of(b, 0, 214) == 1 && lead(b)->pp[0] == 29 && hp_lost(b, 2) == 0);
            CHECK(count_text(b, "woke up!", 0) == fails[i].woke && count_text(b, "is fast asleep.", 0) == fails[i].slept);
        }
        /* What the user may not choose now is not called either. */
        static const Prep barred[] = {ms_disabled, ms_torment, ms_sealed};
        for (unsigned i = 0; i < 3; ++i) for (uint32_t k = 0; k < 12; ++k) { ms_set(1, 4, 0, 5, barred[i]); own_turn(b, spread(k), 214, 150, ms_asleep, idle); CHECK(uses_of(b, 0, 4) == 1 && uses_of(b, 0, 1) == 0); }
        /* A slot without PP can be picked and comes to nothing; Shadow Rush does without. */
        ms_set(1, 0, 0, 5, NULL); ms_pp[0] = 0; own_turn(b, 8303, 214, 150, ms_asleep, idle);
        CHECK(uses_of(b, 0, 1) == 1 && count_text(b, "But there was no PP left\nfor the move!", 0) == 1 && hp_lost(b, 2) == 0 && lead(b)->pp[0] == 29 && !lead(b)->pp[1] && b->rng.draws == rest + 2 && lead(b)->last_move == 214);
        typed_row(356, 0, 40, 0, 0, 0); rows[356 * 56 + 15] = 1; ms_set(356, 0, 0, 5, NULL); ms_pp[0] = 0; own_turn(b, 8303, 214, 150, ms_asleep, idle); CHECK(uses_of(b, 0, 356) == 1 && hp_lost(b, 2) > 0);
        /* Every strike of a series lands; a Grudge takes Sleep Talk's PP. */
        for (uint32_t k = 0; k < 12; ++k) { ms_set(3, 0, 0, 5, NULL); own_turn(b, spread(k), 214, 150, ms_asleep, idle); CHECK(count_text(b, "Hit 0 time(s)!", -1) == 0 && count_text(b, "Hit ", -1) == 1 && hp_lost(b, 2) > 0); }
        ms_set(0, 1, 0, 5, ms_grudge); own_turn(b, 8304, 214, 150, ms_asleep, idle); CHECK(count_text(b, "GRUDGE!", -1) == 1 && !lead(b)->pp[0] && lead(b)->pp[2] == 30);
        /* A lock begun asleep ends with the turn, unless its user has woken by then; its slot is the called move's. */
        ms_set(0, 253, 0, 5, NULL); own_turn(b, 8305, 214, 150, ms_asleep, idle); CHECK(uses_of(b, 0, 253) == 1 && hp_lost(b, 2) > 0 && !lead(b)->rampage && !lead(b)->rollout);
        ms_set(0, 253, 0, 5, ms_bell); own_turn(b, 8305, 214, 150, ms_asleep, idle); CHECK(!lead(b)->status && lead(b)->rampage == 3 && lead(b)->rollout == 1 && lead(b)->called_move == 253);
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 0}}; partner(b)->moves[0] = 150; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(uses_of(b, 0, 253) == 1 && uses_of(b, 0, 214) == 0 && lead(b)->rollout == 2 && lead(b)->pp[0] == 29 && lead(b)->pp[2] == 30);
    }
    {   /* Not a lock: Fury Cutter's count goes on through the sleep. */
        ms_set(0, 210, 0, 5, NULL); typed_row(210, 119, 10, 6, 0, 0); rows[210 * 56 + 15] = 1; own_turn(b, 8307, 214, 150, ms_asleep, idle); CHECK(uses_of(b, 0, 210) == 1 && lead(b)->fury == 1);
        /* A series ends where its user falls asleep. */
        unsigned slept = 0; rows[3 * 56 + 6] = 1;
        for (uint32_t k = 0; k < 200; ++k) {
            own_turn(b, spread(k), 3, 150, ms_spore, idle); if (lead(b)->status != C3_GB_SLEEP) continue;
            const int at = text_at(b, "made HERO sleep."), hit = event_at(b, C3_GB_EVENT_HP, 2, (unsigned)(at + 1)); ++slept; CHECK(at > 0 && hit < 0);
        }
        CHECK(slept > 3);
        /* A charge or a hidden state is lost to a sleep by the turn's end. */
        typed_row(79, 1, 0, 0, 0, 0); typed_row(76, 151, 40, 12, 0, 0);
        own_turn(b, 8308, 76, 79, p_alone, idle); CHECK(lead(b)->status == C3_GB_SLEEP && !lead(b)->charge);
        own_turn(b, 8308, 76, 150, p_alone, idle); CHECK(!lead(b)->status && lead(b)->charge == 1);
        own_turn(b, 8309, 19, 79, ms_seen, idle); CHECK(count_text(b, "flew up high!", 0) == 1 && lead(b)->status == C3_GB_SLEEP && !lead(b)->charge && !lead(b)->vanish);
    }
    for (unsigned i = 0; i < pack.moves; ++i) { rows[i * 56 + 12] = keep[0][i]; rows[i * 56 + 15] = keep[1][i]; }
}

/* Follow Me (266, fn_802165B4) and the target of an Encore. The foe at 2
 * draws the hero's moves: fm_at sets its side's position + 1 beforehand. */
static uint8_t fm_at; static Prep fm_more;
static void fm_turn(C3GeneralBattle *b, uint32_t seed, uint16_t move, unsigned target, Prep prep)
{
    const unsigned sp[4] = {50, 40, 90, 30}; setup(b, seed, sp, 2);
    foes_use(b, 150); lead(b)->moves[0] = move; partner(b)->moves[1] = 150; b->follow[1] = fm_at;
    if (prep) prep(b);
    if (fm_more) fm_more(b);
    const C3GeneralCommand c[2] = {{0, 0, (uint8_t)target}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error));
}
static void fm_again(C3GeneralBattle *b, unsigned target)
{ const C3GeneralCommand c[2] = {{0, 0, (uint8_t)target}, {0, 1, 0}}; for (unsigned q = 0; q < 4; ++q) { C3GeneralMon *m = &b->party[q / 2][b->active[q / 2][q % 2]]; if (m->hp) m->hp = m->max_hp; } b->follow[1] = fm_at; CHECK(c3_general_battle_turn(b, &pack, c, error)); }
static unsigned fm_hurt(const C3GeneralBattle *b)
{ unsigned k = 0; for (unsigned q = 0; q < 4; ++q) k |= hp_lost(b, q) ? 1u << q : 0; return k; }
static unsigned fm_aim(const C3GeneralBattle *b, uint16_t id)
{ for (uint32_t i = 0; i < b->event_count; ++i) if (b->events[i].kind == C3_GB_EVENT_MOVE && b->events[i].actor == 0 && b->events[i].move == id) return b->events[i].target; return 255; }
static void fm_user(C3GeneralBattle *b) { mark(b)->moves[0] = 266; }
static void fm_users(C3GeneralBattle *b) { mark(b)->moves[0] = other_foe(b)->moves[0] = 266; }
static void fm_mate(C3GeneralBattle *b) { partner(b)->moves[1] = 266; partner(b)->stats[5] = 200; foes_use(b, 1); }
static void fm_down(C3GeneralBattle *b) { mark(b)->hp = 0; }
static void fm_lone(C3GeneralBattle *b) { partner(b)->hp = 0; }
static void fm_one(C3GeneralBattle *b) { partner(b)->hp = other_foe(b)->hp = 0; }
static void fm_foe(C3GeneralBattle *b) { other_foe(b)->hp = 0; }
static void fm_ghost(C3GeneralBattle *b) { lead(b)->types[0] = 7; }
static void fm_sun(C3GeneralBattle *b) { b->weather = 1; b->weather_turns = 5; }
static void fm_encored(C3GeneralBattle *b) { lead(b)->encore_move = lead(b)->moves[0]; lead(b)->encore_slot = 0; lead(b)->encore_turns = 5; }
static void fm_encored_lone(C3GeneralBattle *b) { fm_encored(b); fm_one(b); }
static void fm_encored_pair(C3GeneralBattle *b) { fm_encored(b); fm_foe(b); }
static void fm_encored_alone(C3GeneralBattle *b) { fm_encored(b); fm_lone(b); }
static void fm_struck(C3GeneralBattle *b) { other_foe(b)->moves[0] = 2; other_foe(b)->stats[5] = 80; }
static void fm_struck_down(C3GeneralBattle *b) { fm_struck(b); other_foe(b)->hp = 1; partner(b)->moves[0] = partner(b)->moves[1] = 5; partner(b)->stats[5] = 70; }
static void fm_bide(C3GeneralBattle *b, unsigned by) { C3GeneralMon *m = lead(b); m->moves[0] = 117; m->bide = 1; m->bide_count = 1; m->bide_damage = 40; m->bide_by = (uint8_t)by; }
static void fm_bide_gone(C3GeneralBattle *b) { fm_bide(b, 2); fm_lone(b); }
static void fm_bide_up(C3GeneralBattle *b) { fm_bide(b, 4); }
static void fm_coat(C3GeneralBattle *b) { mark(b)->coat = 1; }
static void fm_coat_mate(C3GeneralBattle *b) { fm_coat(b); b->follow[0] = 2; }
static void fm_slept(C3GeneralBattle *b) { lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 4; other_foe(b)->stats[5] = 80; }
static void fm_tired(C3GeneralBattle *b) { lead(b)->recharge = 1; other_foe(b)->stats[5] = 80; }
static void fm_pool(C3GeneralBattle *b) { partner(b)->moves[0] = 4; for (unsigned i = 1; i < 4; ++i) partner(b)->moves[i] = 150; }
static void check_follow_me(C3GeneralBattle *b)
{
    static C3GeneralBattle a; uint8_t *rows = pack.bytes + 128; unsigned seen;
    CHECK(c3_general_effect_modelled(172)); typed_row(266, 172, 0, 0, 5, 100); rows[266 * 56] = 3; typed_row(150, 85, 0, 0, 5, 0);
    typed_row(1, 0, 40, 0, 0, 0); typed_row(2, 0, 40, 0, 1, 0); typed_row(3, 0, 40, 0, 4, 0); typed_row(6, 0, 40, 0, 6, 0); typed_row(7, 0, 40, 0, 3, 0);
    {   /* The line, the state until the turn's end, the last user of a side; the hero's side draws nothing of its own. */
        fm_turn(b, 8400, 1, 3, fm_user); const int at = text_at(b, "Foe FOE became the center\nof attention!");
        CHECK(uses_of(b, 2, 266) == 1 && at > 0 && b->events[at].actor == 2 && fm_hurt(b) == 4 && fm_aim(b, 1) == 2 && !b->follow[0] && !b->follow[1] && mark(b)->own_pp[0] == 29);
        fm_turn(b, 8401, 1, 2, fm_users); CHECK(count_text(b, "center\nof attention!", -1) == 2 && fm_hurt(b) == 8);
        unsigned both = 0; for (uint32_t k = 0; k < 20; ++k) { fm_turn(b, spread(k), 1, 3, fm_mate); CHECK(!hp_lost(b, 0) && hp_lost(b, 1) && hp_lost(b, 3) && !hp_lost(b, 2)); fm_turn(b, spread(k), 1, 3, NULL); foes_use(b, 1); fm_again(b, 3); both |= fm_hurt(b); }
        CHECK((both & 3) == 3);
    }
    {   /* What is redirected, by range and target: bits of who was hurt. */
        static const struct { uint16_t id; uint8_t target, at, hurt; Prep prep; } cases[] = {
            {1, 3, 3, 4, NULL}, {1, 2, 3, 4, NULL}, {1, 1, 3, 4, NULL}, {1, 3, 0, 8, NULL}, {1, 1, 0, 2, NULL}, {1, 2, 4, 8, NULL}, {2, 3, 3, 8, NULL}, {2, 1, 3, 2, NULL}, {3, 3, 3, 12, NULL}, {6, 3, 3, 14, NULL},
            {1, 3, 3, 8, fm_down}, {1, 1, 3, 2, fm_down}, {1, 3, 3, 4, fm_lone}, {1, 2, 3, 4, fm_one}, {1, 1, 3, 4, fm_foe}, {1, 1, 0, 4, fm_lone}, {2, 1, 3, 4, fm_lone}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) for (uint32_t k = 0; k < 6; ++k) {
            fm_at = cases[i].at; fm_turn(b, spread(k) + i, cases[i].id, cases[i].target, cases[i].prep);
            if (fm_hurt(b) != cases[i].hurt) fprintf(stderr, "follow case %u: %x\n", i, fm_hurt(b));
            CHECK(fm_hurt(b) == cases[i].hurt);
        }
        fm_at = 3; seen = 0; for (uint32_t k = 0; k < 20; ++k) { fm_turn(b, spread(k), 7, 2, NULL); seen |= fm_hurt(b); } CHECK(seen == 12);
        /* A partner that is gone: the first foe, no draw. */
        fm_at = 0; fm_turn(b, 8402, 1, 2, fm_lone); const uint64_t plain = b->rng.draws; fm_turn(b, 8402, 1, 1, fm_lone); CHECK(b->rng.draws == plain);
        /* The redirect draws nothing. */
        fm_at = 3; fm_turn(b, 8402, 1, 3, fm_lone); CHECK(b->rng.draws == plain);
    }
    {   /* Moves with a path of their own. */
        typed_row(174, 109, 0, 9, 0, 0); typed_row(248, 148, 80, 14, 0, 0); typed_row(262, 168, 0, 17, 0, 0); typed_row(92, 33, 0, 3, 0, 0);
        fm_turn(b, 8403, 174, 3, fm_ghost); CHECK(mark(b)->cursed && !other_foe(b)->cursed);
        fm_turn(b, 8403, 174, 3, NULL); CHECK(!mark(b)->cursed && lead(b)->stages[0] == 1 && lead(b)->stages[4] == -1 && fm_aim(b, 174) == 0);
        fm_turn(b, 8404, 248, 3, NULL); CHECK(b->future[2] && !b->future[3]);
        fm_turn(b, 8405, 262, 3, NULL); CHECK(mark(b)->stages[0] == -2 && !other_foe(b)->stages[0]);
        fm_turn(b, 8406, 92, 3, NULL); CHECK(mark(b)->status == C3_GB_TOXIC && !other_foe(b)->status);
        /* Conversion 2's record of a move that sleep stopped is the redirected target's. */
        fm_turn(b, 8407, 1, 3, fm_slept); CHECK(mark(b)->landed_move == 0xFFFFu && !other_foe(b)->landed_move);
        fm_turn(b, 8407, 1, 3, fm_tired); CHECK(count_text(b, "must recharge!", 0) == 1 && mark(b)->landed_move == 0xFFFFu && !other_foe(b)->landed_move);
        fm_at = 4; fm_turn(b, 8407, 1, 2, fm_tired); CHECK(!mark(b)->landed_move && other_foe(b)->landed_move == 0xFFFFu);
        fm_at = 0; fm_turn(b, 8407, 1, 3, fm_slept); CHECK(!mark(b)->landed_move && other_foe(b)->landed_move == 0xFFFFu);
    }
    {   /* A charge turn is not drawn, its attack is, and Solar Beam in the sun. A lock keeps who its first turn struck. */
        typed_row(76, 151, 40, 12, 0, 0); typed_row(205, 117, 30, 5, 0, 0); typed_row(150, 85, 0, 0, 5, 0);
        fm_at = 3; fm_turn(b, 8408, 76, 3, NULL); CHECK(!fm_hurt(b) && lead(b)->charge && lead(b)->charge_target == 3 && fm_aim(b, 76) == 3);
        a = *b; fm_again(b, 2); CHECK(fm_hurt(b) == 4 && fm_aim(b, 76) == 2);
        *b = a; fm_at = 0; fm_again(b, 2); CHECK(fm_hurt(b) == 8);
        fm_at = 3; fm_turn(b, 8409, 76, 3, fm_sun); CHECK(fm_hurt(b) == 4 && !lead(b)->charge);
        fm_turn(b, 8410, 205, 3, NULL); CHECK(fm_hurt(b) == 4 && lead(b)->rampage && lead(b)->lock_target == 2);
        fm_at = 0; fm_again(b, 3); CHECK(fm_hurt(b) == 4 && lead(b)->rollout == 2);
        /* Drawn away later, it comes back. */
        fm_at = 4; fm_again(b, 2); CHECK(fm_hurt(b) == 8 && lead(b)->rollout == 3 && lead(b)->lock_target == 2);
        fm_at = 0; fm_again(b, 3); CHECK(fm_hurt(b) == 4 && lead(b)->rollout == 4);
        /* Its chosen target gone, the lock takes who was struck. */
        fm_turn(b, 8411, 205, 2, fm_down); CHECK(fm_hurt(b) == 8 && lead(b)->lock_target == 3);
    }
    {   /* A locked Thrash (range 3) is not drawn in. */
        typed_row(37, 27, 40, 0, 3, 0); seen = 0; fm_at = 3;
        for (uint32_t k = 0; k < 20; ++k) { fm_turn(b, spread(k), 37, 2, NULL); CHECK(lead(b)->rampage == 1); fm_again(b, 2); seen |= fm_hurt(b); } CHECK(seen == 12);
        fm_at = 0; seen = 0; for (uint32_t k = 0; k < 20; ++k) { fm_turn(b, spread(k), 7, 1, fm_lone); seen |= fm_hurt(b); } CHECK(seen == 12);
    }
    {   /* A called move: the draw for its target is made all the same. */
        typed_row(274, 180, 0, 0, 1, 0); for (unsigned i = 0; i < pack.moves; ++i) rows[i * 56 + 14] = i == 4; seen = 0;
        static const uint8_t effects[3] = {0, 117, 151};
        for (unsigned e = 0; e < 3; ++e) { typed_row(4, effects[e], 40, 0, 0, 0); rows[4 * 56 + 14] = 1;
            for (uint32_t k = 0; k < 12; ++k) {
                fm_at = 0; fm_turn(&a, spread(k), 274, 2, fm_pool); fm_at = 3; fm_turn(b, spread(k), 274, 2, fm_pool); const unsigned drawn = fm_aim(&a, 4);
                CHECK(uses_of(b, 0, 4) == 1 && fm_aim(b, 4) == 2 && a.rng.draws == b->rng.draws); seen |= 1u << drawn;
                CHECK(fm_hurt(b) == (e == 2 ? 0u : 4u) && (e != 1 || lead(b)->lock_target == 2) && (e != 2 || (lead(b)->charge_target == 2 && lead(&a)->charge_target == drawn)));
            } }
        CHECK(seen == 12); seen = 0; typed_row(4, 0, 40, 0, 3, 0); rows[4 * 56 + 14] = 1;
        for (uint32_t k = 0; k < 12; ++k) { fm_turn(b, spread(k), 274, 2, fm_pool); seen |= fm_hurt(b); } CHECK(seen == 12);
    }
    {   /* Counter needs its hitter up, and then strikes the one that draws. */
        typed_row(68, 89, 1, 1, 1, 0); rows[68 * 56] = 0xFB; typed_row(5, 0, 40, 0, 4, 0); unsigned hit = 0, gone = 0;
        for (uint32_t k = 0; k < 30; ++k) {
            fm_at = 3; fm_turn(b, spread(k), 68, 2, fm_struck); if (hp_lost(b, 0)) { ++hit; CHECK(hp_lost(b, 2) == 2 * hp_lost(b, 0) && !hp_lost(b, 3)); }
            fm_at = 0; fm_turn(b, spread(k), 68, 2, fm_struck); if (hp_lost(b, 0)) CHECK(hp_lost(b, 3) == 2 * hp_lost(b, 0) && !hp_lost(b, 2));
            fm_at = 3; fm_turn(b, spread(k), 68, 2, fm_struck_down); if (hp_lost(b, 0)) { ++gone; CHECK(!lost_by(b, 2, 0) && count_text(b, "But it failed!", 0) == 1); }
        }
        CHECK(hit > 3 && gone > 3);
        /* Bide: only when its hitter is gone, after the draw. */
        typed_row(117, 26, 1, 0, 5, 0); seen = 0;
        for (uint32_t k = 0; k < 12; ++k) {
            fm_at = 3; fm_turn(b, spread(k), 117, 2, fm_bide_gone); CHECK(fm_hurt(b) == 4 && hp_lost(b, 2) == 80); const uint64_t n = b->rng.draws;
            fm_at = 0; fm_turn(b, spread(k), 117, 2, fm_bide_gone); seen |= fm_hurt(b); CHECK(b->rng.draws == n);
            fm_at = 3; fm_turn(b, spread(k), 117, 2, fm_bide_up); CHECK(fm_hurt(b) == 8);
        }
        CHECK(seen == 12);
        /* Magic Coat sends it back at the one that draws on the first user's side. */
        rows[92 * 56 + 8] = 1; fm_at = 0; fm_turn(b, 8412, 92, 2, fm_coat); CHECK(lead(b)->status == C3_GB_TOXIC && !partner(b)->status);
        fm_turn(b, 8412, 92, 2, fm_coat_mate); CHECK(!lead(b)->status && partner(b)->status == C3_GB_TOXIC && !mark(b)->status);
    }
    {   /* An Encore's target: drawn each turn while two others are out, a foe's only, then drawn in. */
        fm_at = 0; fm_turn(&a, 8413, 1, 2, NULL); const uint64_t plain = a.rng.draws;
        for (unsigned t = 1; t < 4; ++t) { seen = 0; for (uint32_t k = 0; k < 16; ++k) { fm_turn(b, spread(k), 1, t, fm_encored); seen |= fm_hurt(b); CHECK(b->rng.draws == plain + 1); } CHECK(seen == 12); }
        seen = 0; for (uint32_t k = 0; k < 16; ++k) { fm_turn(b, spread(k), 1, 2, fm_encored_alone); seen |= fm_hurt(b); } CHECK(seen == 12);
        fm_turn(&a, 8414, 1, 2, fm_one); fm_turn(b, 8414, 1, 2, fm_encored_lone); CHECK(fm_hurt(b) == 4 && b->rng.draws == a.rng.draws);
        fm_turn(&a, 8414, 1, 2, fm_foe); fm_turn(b, 8414, 1, 1, fm_encored_pair); CHECK(fm_hurt(b) == 4 && b->rng.draws == a.rng.draws + 1);
        fm_turn(&a, 8415, 2, 3, NULL); fm_turn(b, 8415, 2, 3, fm_encored); CHECK(fm_hurt(b) == 4 && b->rng.draws == a.rng.draws);   /* range 1: the first foe */
        fm_turn(b, 8415, 2, 1, fm_encored); CHECK(fm_hurt(b) == 4);
        seen = 0; for (uint32_t k = 0; k < 16; ++k) { fm_turn(b, spread(k), 7, 2, fm_encored); seen |= fm_hurt(b); CHECK(b->rng.draws == plain + 1); } CHECK(seen == 12);
        seen = 0; for (uint32_t k = 0; k < 20; ++k) { fm_turn(b, spread(k), 37, 2, NULL); fm_encored(b); fm_again(b, 2); seen |= fm_hurt(b); } CHECK(seen == 12);
        /* A Curse on oneself is not drawn for; Struggle is not an Encore's. */
        fm_turn(&a, 8417, 174, 2, NULL); fm_turn(b, 8417, 174, 2, fm_encored); CHECK(b->rng.draws == a.rng.draws && lead(b)->stages[0] == 1 && !mark(b)->cursed && !other_foe(b)->cursed);
        typed_row(165, 0, 40, 9, 0, 0); { const unsigned sp[4] = {50, 40, 90, 30}; const C3GeneralCommand c[2] = {{0, 4, 3}, {0, 1, 0}}; setup(b, 8418, sp, 2); foes_use(b, 150); partner(b)->moves[1] = 150; fm_encored(b); for (unsigned i = 0; i < 4; ++i) lead(b)->pp[i] = 0; CHECK(c3_general_battle_turn(b, &pack, c, error) && uses_of(b, 0, 165) == 1 && fm_hurt(b) == 9); }
        fm_at = 3; for (uint32_t k = 0; k < 8; ++k) { fm_turn(b, spread(k), 1, 3, fm_encored); CHECK(fm_hurt(b) == 4 && b->rng.draws == plain + 1); }
        /* The action is built anew with that target: a charge and a lock keep it. */
        for (uint32_t k = 0; k < 8; ++k) {
            fm_turn(b, spread(k), 76, 3, fm_encored); CHECK(!fm_hurt(b) && lead(b)->charge_target == 2 && fm_aim(b, 76) == 2);
            fm_turn(b, spread(k), 205, 3, fm_encored); CHECK(fm_hurt(b) == 4 && lead(b)->lock_target == 2);
        }
        fm_at = 0; seen = 0; for (uint32_t k = 0; k < 16; ++k) { fm_turn(b, spread(k), 205, 2, NULL); fm_encored(b); fm_again(b, 2); seen |= fm_hurt(b); CHECK(lead(b)->rollout == 2); } CHECK(seen == 12);
    }
    {   /* State: the hash and the other player's view. */
        fm_turn(b, 8416, 150, 2, NULL); const uint32_t h = c3_general_battle_hash(b); b->follow[1] = 4; CHECK(c3_general_battle_hash(b) != h);
        c3_general_battle_mirror(b, &a); CHECK(a.follow[0] == 2 && !a.follow[1]); b->follow[0] = 1; const uint32_t g = c3_general_battle_hash(b);
        c3_general_battle_mirror(b, &a); CHECK(a.follow[0] == 2 && a.follow[1] == 3); c3_general_battle_mirror(&a, &a); CHECK(c3_general_battle_hash(&a) == g);
    }
    fm_at = 0;
}

/* Sketch (166, fn_8021908C): the foe at 2 last picked sk_last, whatever came of it. */
static uint16_t sk_last; static Prep sk_more;
static void sk_own(C3GeneralMon *m) { memcpy(m->own_moves, m->moves, sizeof m->own_moves); memcpy(m->own_pp, m->pp, 4); memcpy(m->own_pp_max, m->pp_max, 4); m->hidden = 0; }
static void sk_prep(C3GeneralBattle *b) { sk_own(lead(b)); mark(b)->picked = sk_last; mark(b)->last_move = 0xFFFFu; if (sk_more) sk_more(b); }
static void sk_blind(C3GeneralBattle *b) { lead(b)->stages[5] = -6; mark(b)->stages[6] = 6; }
static void sk_shield(C3GeneralBattle *b) { mark(b)->protect = 1; }
static void sk_up(C3GeneralBattle *b) { mark(b)->vanish = 1; }
static void sk_unseen(C3GeneralBattle *b) { lead(b)->own_moves[3] = 354; lead(b)->moves[3] = 0x165; lead(b)->hidden = 8; }
static void sk_mimics(C3GeneralBattle *b) { lead(b)->moves[1] = 354; lead(b)->mimicked = 2; }
static void sk_foe(C3GeneralBattle *b) { p_alone(b); sk_own(mark(b)); lead(b)->picked = 354; }
static void sk_turn(C3GeneralBattle *b, uint16_t last, Prep more) { sk_last = last; sk_more = more; own_turn(b, 9100, 166, 150, sk_prep, idle); }
static int sk_is(const C3GeneralMon *m, unsigned k, unsigned move, unsigned pp, unsigned max, unsigned bits)
{ return m->moves[k] == move && m->own_moves[k] == move && m->pp[k] == pp && m->pp_max[k] == max && m->sketched == bits && (move == 166 || (m->own_pp[k] == max && m->own_pp_max[k] == max)); }
/* What stops the lead before its move, or changes it; what it picked is remembered. */
static void sk_sleeps(C3GeneralBattle *b) { lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 5; }
static void sk_loafs(C3GeneralBattle *b) { lead(b)->ability = 54; lead(b)->loafing = 1; }
static void sk_tired(C3GeneralBattle *b) { lead(b)->recharge = 1; lead(b)->last_move = 118; lead(b)->carried = 354; lead(b)->picked = 118; }
static void sk_lands(C3GeneralBattle *b) { lead(b)->charge = 1; lead(b)->charge_target = 2; lead(b)->called_move = 354; }
static void sk_robbed(C3GeneralBattle *b) { mark(b)->snatch = 1; lead(b)->picked = 77; }
static void sk_bounced(C3GeneralBattle *b) { mark(b)->coat = 1; lead(b)->picked = 77; }
static unsigned sk_asked;
static int sk_prompt(void *context, const C3BattlePack *p, const uint8_t r[C3_GB_POKEMON_SIZE], uint16_t move)
{ (void)context; (void)p; ++sk_asked; CHECK(move == 352 && (r[0x78] << 8 | r[0x79]) == 354); return 0; }
static unsigned sk_word(const uint8_t *r, unsigned k) { return (unsigned)(r[0x78 + 4 * k] << 8 | r[0x79 + 4 * k]); }
static void check_sketch(C3GeneralBattle *b)
{
    static C3GeneralBattle a; uint8_t *rows = pack.bytes + 128; char took[64], name[C3_GB_NAME];
    CHECK(c3_general_effect_modelled(95) && pack.moves > 356);
    typed_row(166, 95, 0, 0, 0, 0); rows[166 * 56 + 7] = 0; rows[166 * 56 + 1] = 1; typed_row(150, 85, 0, 0, 5, 0);
    for (unsigned id = 352; id < 357; ++id) typed_row(id, 0, 40, 0, 0, 0);
    typed_row(118, 85, 0, 0, 5, 0); rows[354 * 56 + 1] = 7; rows[118 * 56 + 1] = 9; rows[352 * 56 + 1] = 6; rows[352 * 56 + 0x12] = 0; rows[354 * 56 + 0x12] = 0;
    c3_battle_pack_move_name(&pack, 354, name); snprintf(took, sizeof took, "HERO SKETCHED\n%s!", name);
    {   /* No draw, no accuracy; Protect and a hidden target are no matter. The slot is the move, with all its PP. */
        own_turn(&a, 9100, 150, 150, sk_prep, idle);
        static const Prep sight[] = {NULL, sk_blind, sk_shield, sk_up};
        for (unsigned i = 0; i < 4; ++i) {
            sk_turn(b, 354, sight[i]); const C3GeneralMon *m = lead(b);
            CHECK(b->events[0].kind == C3_GB_EVENT_MOVE && b->events[0].move == 166 && b->events[0].target == 2 && !strcmp(b->events[1].text, took));
            CHECK(sk_is(m, 0, 354, 7, 7, 1) && !m->mimicked && m->last_move == 0xFFFFu && m->picked == 0xFFFFu && !hp_lost(b, 2));
            CHECK(m->moves[1] == 2 && m->moves[2] == 3 && m->moves[3] == 4 && m->pp[1] == 30 && m->pp[2] == 30 && m->pp[3] == 30);
            if (i < 2) CHECK(b->rng.draws == a.rng.draws);
        }
        sk_turn(b, 118, NULL); CHECK(sk_is(lead(b), 0, 118, 9, 9, 1));   /* Mimic could not */
        sk_turn(b, 354, sk_mimics); CHECK(sk_is(lead(b), 0, 354, 7, 7, 1) && lead(b)->mimicked == 2);   /* shown, not its own */
    }
    {   /* Nothing to take: no move, one stopped by Mimic or Sketch, Struggle, Sketch, Shadow Rush, "????", one it has. */
        static const uint16_t no[] = {0, 0xFFFF, 165, 166, 0x164, 0x165, 3, 354};
        for (unsigned i = 0; i < 8; ++i) {
            sk_turn(b, no[i], i == 7 ? sk_unseen : NULL);
            CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "SKETCHED", -1) == 0 && sk_is(lead(b), 0, 166, 29, 30, 0) && lead(b)->last_move == 0xFFFFu && lead(b)->picked == 0xFFFFu);
        }
    }
    {   /* It is there to use, and stays when its user leaves; what was picked does not. */
        const C3GeneralCommand go[2] = {{0, 0, 2}, idle}, away[2] = {{1, 2, 0}, idle};
        const unsigned sp[4] = {90, 1, 2, 3}; setup(b, 9103, sp, 3); lead(b)->moves[0] = 166; foes_use(b, 150); sk_last = 354; sk_more = NULL; sk_prep(b);
        CHECK(c3_general_battle_turn(b, &pack, go, error)); CHECK(c3_general_battle_turn(b, &pack, go, error));
        CHECK(uses_of(b, 0, 354) == 1 && hp_lost(b, 2) > 0 && lead(b)->pp[0] == 6 && lead(b)->picked == 354 && mark(b)->picked == 150);
        a = *b; a.party[0][0].picked = 5; CHECK(c3_general_battle_hash(&a) != c3_general_battle_hash(b));
        a = *b; a.party[0][0].sketched = 0; CHECK(c3_general_battle_hash(&a) != c3_general_battle_hash(b));
        const unsigned was = b->active[0][0]; CHECK(c3_general_battle_turn(b, &pack, away, error));
        const C3GeneralMon *m = &b->party[0][was]; CHECK(b->active[0][0] == 2 && m->moves[0] == 354 && m->own_moves[0] == 354 && m->pp[0] == 6 && m->sketched == 1 && !m->picked && !lead(b)->picked);
    }
    {   /* What the lead picked, whatever stopped it. */
        static const struct { Prep how; uint16_t move, picked, last; } T[] = {{NULL, 150, 150, 150}, {sk_sleeps, 354, 354, 0xFFFF}, {sk_loafs, 354, 354, 0xFFFF},
            {sk_tired, 150, 354, 0xFFFF}, {sk_lands, 118, 354, 354}, {sk_robbed, 353, 77, 0}, {sk_bounced, 352, 77, 0}};
        rows[353 * 56 + 9] = 1; rows[353 * 56 + 3] = 5; rows[353 * 56 + 27] = 85; rows[352 * 56 + 8] = 1;
        for (unsigned i = 0; i < sizeof T / sizeof *T; ++i) {
            own_turn(b, 9110, T[i].move, 150, T[i].how, idle);
            if (lead(b)->picked != T[i].picked || lead(b)->last_move != T[i].last) fprintf(stderr, "sketch pick %u: %u %u\n", i, lead(b)->picked, lead(b)->last_move);
            CHECK(lead(b)->picked == T[i].picked && lead(b)->last_move == T[i].last);
        }
        rows[353 * 56 + 9] = rows[352 * 56 + 8] = 0; rows[353 * 56 + 3] = 0; rows[353 * 56 + 27] = 0;
        /* An Encore that comes first changes it. */
        const unsigned sp[4] = {1, 2, 90, 3}; const C3GeneralCommand go[2] = {{0, 0, 2}, idle}; typed_row(227, 90, 0, 0, 0, 100);
        setup(b, 9111, sp, 2); p_alone(b); lead(b)->moves[0] = 150; lead(b)->last_move = 2; foes_use(b, 227); CHECK(c3_general_battle_turn(b, &pack, go, error));
        CHECK(lead(b)->encore_move == 2 && lead(b)->picked == 2 && lead(b)->last_move == 2);
    }
    {   /* A move that calls another is what was picked, and what Sketch gets: Sleep Talk, not the move it called. */
        const uint8_t keep[4] = {rows[1 * 56 + 15], rows[2 * 56 + 15], rows[3 * 56 + 15], rows[4 * 56 + 15]}; for (unsigned k = 1; k < 5; ++k) rows[k * 56 + 15] = 1;
        const C3GeneralCommand wait[2] = {{0, 1, 2}, idle}, go[2] = {{0, 0, 2}, idle}; const unsigned sp[4] = {90, 1, 2, 3};
        typed_row(214, 97, 0, 0, 1, 0); rows[214 * 56 + 1] = 10; rows[214 * 56 + 15] = 0;
        setup(b, 9112, sp, 2); p_alone(b); sk_own(lead(b)); lead(b)->moves[0] = lead(b)->own_moves[0] = 166; foes_use(b, 214);
        for (unsigned i = 0; i < b->party_count[1]; ++i) for (unsigned k = 1; k < 4; ++k) b->party[1][i].pp[k] = 9;
        mark(b)->status = C3_GB_SLEEP; mark(b)->status_turns = 9; mark(b)->hp = mark(b)->max_hp = 900;
        mark(b)->encore_move = 214; mark(b)->encore_slot = 0; mark(b)->encore_turns = 5;   /* it chooses nothing else */
        CHECK(c3_general_battle_turn(b, &pack, wait, error));
        CHECK(mark(b)->picked == 214 && mark(b)->last_move == 214 && mark(b)->carried != 214 && mark(b)->carried && mark(b)->carried != 0xFFFFu);
        lead(b)->hp = lead(b)->max_hp; CHECK(c3_general_battle_turn(b, &pack, go, error)); CHECK(sk_is(lead(b), 0, 214, 10, 10, 1));
        for (unsigned k = 1; k < 5; ++k) rows[k * 56 + 15] = keep[k - 1];
    }
    {   /* The save: the slot's move, its full PP and no PP Up; nothing else moves. */
        static uint8_t with[6][0x138], none[6][0x138]; C3GeneralRewards rw;
        sk_last = 354; sk_more = NULL; own_turn(&a, 9100, 150, 150, sk_prep, idle); sk_turn(b, 354, NULL);
        a.outcome = b->outcome = C3_GB_WON; a.info.back_save = b->info.back_save = 1; memcpy(with, party, sizeof with); with[0][0x7b] = 3; with[0][0x7f] = 2; memcpy(none, with, sizeof none);
        CHECK(c3_general_battle_writeback(&a, &pack, none, &rw) && rw.written && c3_general_battle_writeback(b, &pack, with, &rw) && rw.written && !rw.learned_count[0]);
        CHECK(sk_word(with[0], 0) == 354 && with[0][0x7a] == 7 && !with[0][0x7b] && with[0][0x7f] == 2 && sk_word(none[0], 0) != 354 && none[0][0x7b] == 3);
        memcpy(with[0] + 0x78, none[0] + 0x78, 4); CHECK(!memcmp(with, none, sizeof with));
        /* A Sketch learned in the battle and used in it is the move, not Sketch. */
        memcpy(with, party, sizeof with); b->learn_count = 1; b->learn[0] = (C3GeneralLearn){.mon = 0, .state = C3_GB_LEARN_DONE, .slot = 0, .move = 166};
        CHECK(c3_general_battle_writeback(b, &pack, with, &rw) && sk_word(with[0], 0) == 354 && with[0][0x7a] == 7 && rw.learned[0][0] == 166);
        /* A move learned over it afterwards replaces it. */
        a = *b; memcpy(with, party, sizeof with); a.outcome = C3_GB_RUNNING; a.learn[0] = (C3GeneralLearn){.mon = 0, .state = C3_GB_LEARN_ASK, .move = 352};
        CHECK(c3_general_battle_learn(&a, &pack, 0, 0) && a.learn[0].forgot == 354 && !a.party[0][0].sketched); a.outcome = C3_GB_WON;
        CHECK(c3_general_battle_writeback(&a, &pack, with, &rw) && sk_word(with[0], 0) == 352 && with[0][0x7a] == 6);
        /* So does one only asked about now; the question shows what Sketch took. */
        memcpy(with, party, sizeof with); for (unsigned k = 1; k < 4; ++k) with[0][0x79 + 4 * k] = (uint8_t)(k + 1);
        b->learn[0] = (C3GeneralLearn){.mon = 0, .state = C3_GB_LEARN_ASK, .move = 352}; sk_asked = 0; c3_general_set_forget_prompt(sk_prompt, NULL);
        CHECK(c3_general_battle_writeback(b, &pack, with, &rw) && sk_asked == 1 && sk_word(with[0], 0) == 352 && with[0][0x7a] == 6 && rw.forgot[0][0] == 354); c3_general_set_forget_prompt(NULL, NULL);
        /* A foe's Sketch: the snagged Pokemon has the move. */
        own_turn(b, 9101, 354, 166, sk_foe, idle); CHECK(sk_is(mark(b), 0, 354, 7, 7, 1) && count_text(b, "Foe FOE SKETCHED", 2) == 1);
        C3SnagOwner owner; memset(&owner, 0, sizeof owner); uint8_t rec[0x138]; const unsigned at = b->active[1][0];
        mark(b)->shadow = 1; b->caught[at] = 4; b->caught_hp[at] = 10; CHECK(c3_general_snag_record(&pack, b, at, &owner, 30, 9, rec));
        CHECK(sk_word(rec, 0) == 354 && rec[0x7a] == 7);
    }
}
/* Mimic (102, fn_8021A054): the foe at 2 last chose mm_last. */
static uint16_t mm_last; static Prep mm_more;
static void mm_own(C3GeneralMon *m) { memcpy(m->own_moves, m->moves, sizeof m->own_moves); memcpy(m->own_pp, m->pp, 4); memcpy(m->own_pp_max, m->pp_max, 4); m->hidden = 0; }
static void mm_prep(C3GeneralBattle *b) { mm_own(lead(b)); mark(b)->last_move = mm_last; if (mm_more) mm_more(b); }
static void mm_shield(C3GeneralBattle *b) { mark(b)->protect = 1; }
static void mm_up(C3GeneralBattle *b) { mark(b)->vanish = 1; }
static void mm_sure(C3GeneralBattle *b) { mm_up(b); mark(b)->locked_by = 1; mark(b)->locked_turns = 2; }
static void mm_blind(C3GeneralBattle *b) { lead(b)->stages[5] = -6; mark(b)->stages[6] = 6; }
static void mm_last_pp(C3GeneralBattle *b) { lead(b)->pp[0] = 1; }
static void mm_encored(C3GeneralBattle *b) { lead(b)->encore_move = 102; lead(b)->encore_slot = 0; lead(b)->encore_turns = 5; }
static void mm_foe(C3GeneralBattle *b) { p_alone(b); mm_own(mark(b)); }
static void mm_two(C3GeneralBattle *b) { mm_own(lead(b)); mark(b)->moves[0] = 354; other_foe(b)->last_move = 353; }
static void mm_turn(C3GeneralBattle *b, uint16_t last, Prep more) { mm_last = last; mm_more = more; own_turn(b, 9000, 102, 150, mm_prep, idle); }
static int mm_is(const C3GeneralMon *m, unsigned k, unsigned move, unsigned pp, unsigned max, unsigned bits)
{ return m->moves[k] == move && m->pp[k] == pp && m->pp_max[k] == max && m->mimicked == bits; }
static void check_mimic(C3GeneralBattle *b)
{
    static C3GeneralBattle a; uint8_t *rows = pack.bytes + 128, keep[2][360]; char learned[64], name[C3_GB_NAME];
    CHECK(c3_general_effect_modelled(82) && pack.moves <= 360);
    for (unsigned i = 0; i < pack.moves; ++i) { keep[0][i] = rows[i * 56 + 13]; keep[1][i] = rows[i * 56 + 15]; }
    typed_row(102, 82, 0, 0, 0, 100); rows[102 * 56 + 7] = 1; typed_row(150, 85, 0, 0, 5, 0); typed_row(214, 97, 0, 0, 1, 0);
    typed_row(354, 0, 40, 0, 0, 0); typed_row(353, 0, 40, 0, 0, 0); typed_row(352, 0, 40, 0, 0, 0); typed_row(118, 83, 0, 0, 1, 0); typed_row(355, 0, 40, 0, 0, 0); typed_row(356, 0, 40, 0, 0, 0);
    {   static const uint16_t list[] = {1, 2, 3, 4, 352, 353, 354, 355, 356}; ms_lists(13, list, 9); rows[13] = 1; }
    rows[353 * 56 + 1] = 3; rows[352 * 56 + 1] = 6;
    c3_battle_pack_move_name(&pack, 354, name); snprintf(learned, sizeof learned, "HERO learned\n%s!", name);
    {   /* Learned, with 5 PP at most; no draw, no accuracy; the slot itself stays Mimic. */
        own_turn(&a, 9000, 150, 150, mm_prep, idle);
        static const Prep sight[] = {NULL, mm_blind, mm_sure, mm_encored};
        for (unsigned i = 0; i < 4; ++i) {
            mm_turn(b, 354, sight[i]); const C3GeneralMon *m = lead(b);
            CHECK(b->events[0].kind == C3_GB_EVENT_MOVE && b->events[0].move == 102 && b->events[0].target == 2 && !strcmp(b->events[1].text, learned));
            CHECK(mm_is(m, 0, 354, 5, 5, 1) && m->own_moves[0] == 102 && m->own_pp[0] == 29 && m->own_pp_max[0] == 30 && m->last_move == 0xFFFFu && !hp_lost(b, 2));
            CHECK(m->moves[1] == 2 && m->moves[2] == 3 && m->moves[3] == 4 && m->pp[1] == 30 && m->pp[2] == 30 && m->pp[3] == 30 && !m->encore_turns);
            if (i < 3) CHECK(b->rng.draws == a.rng.draws);
        }
        mm_turn(b, 353, NULL); CHECK(mm_is(lead(b), 0, 353, 3, 3, 1));
        mm_turn(b, 352, NULL); CHECK(mm_is(lead(b), 0, 352, 5, 5, 1));
        mm_turn(b, 354, mm_last_pp); CHECK(mm_is(lead(b), 0, 354, 5, 5, 1) && !lead(b)->own_pp[0]);
    }
    {   /* Nothing it can learn: no move, "????", Shadow Rush, one it may not have, one it knows. Mimic is still gone from its last move. */
        static const uint16_t no[] = {0, 0xFFFF, 0x163, 0x164, 0x165, 118, 102, 3};
        for (unsigned i = 0; i < 8; ++i) {
            mm_turn(b, no[i], NULL);
            CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "learned", -1) == 0 && mm_is(lead(b), 0, 102, 29, 30, 0) && lead(b)->last_move == 0xFFFFu);
        }
        mm_turn(b, 354, mm_shield); CHECK(count_text(b, "protected itself!", 2) == 1 && mm_is(lead(b), 0, 102, 29, 30, 0) && lead(b)->last_move == 102);
        mm_turn(b, 354, mm_up); CHECK(count_text(b, "But it failed!", 0) == 1 && count_text(b, "missed", -1) == 0 && mm_is(lead(b), 0, 102, 29, 30, 0) && lead(b)->last_move == 102);
    }
    {   /* Its PP are its own; a Shadow Pokemon's gauge leaves the slot alone; it goes with the Pokemon. */
        const C3GeneralCommand go[2] = {{0, 0, 2}, idle}, away[2] = {{1, 2, 0}, idle};
        const unsigned sp[4] = {90, 1, 2, 3}; setup(b, 9003, sp, 3); lead(b)->moves[0] = 102; foes_use(b, 150); mm_last = 354; mm_more = NULL; mm_prep(b);
        CHECK(c3_general_battle_turn(b, &pack, go, error)); CHECK(c3_general_battle_turn(b, &pack, go, error));
        CHECK(uses_of(b, 0, 354) == 1 && hp_lost(b, 2) > 0 && mm_is(lead(b), 0, 354, 4, 5, 1) && lead(b)->own_pp[0] == 29 && lead(b)->last_move == 354);
        c3_general_shadow_moves(lead(b)); CHECK(mm_is(lead(b), 0, 354, 4, 5, 1) && lead(b)->own_pp[0] == 29 && lead(b)->moves[1] == 2 && lead(b)->own_pp[1] == 30);
        a = *b; a.party[0][0].mimicked = 0; CHECK(c3_general_battle_hash(&a) != c3_general_battle_hash(b));
        a.party[0][0].own_pp[0] = 4; { static C3GeneralBattle same; same = a; same.party[0][0].mimicked = 1; CHECK(c3_general_battle_hash(&a) != c3_general_battle_hash(&same)); }
        a = *b; a.party[0][0].own_pp[0] = 28; CHECK(c3_general_battle_hash(&a) != c3_general_battle_hash(b));
        a = *b; a.party[0][0].own_pp[1] = 7; CHECK(c3_general_battle_hash(&a) == c3_general_battle_hash(b));   /* not in use there */
        lead(b)->pp[1] = 12; const unsigned was = b->active[0][0]; CHECK(c3_general_battle_turn(b, &pack, away, error));
        const C3GeneralMon *m = &b->party[0][was]; CHECK(b->active[0][0] == 2 && mm_is(m, 0, 102, 29, 30, 0) && m->moves[1] == 2 && m->pp[1] == 12);
        mm_turn(b, 354, NULL); lead(b)->hp = 1; foes_use(b, 1); a = *b; CHECK(c3_general_battle_turn(b, &pack, (C3GeneralCommand[2]){{0, 1, 2}, idle}, error));
        CHECK(!b->party[0][was].hp && mm_is(&b->party[0][was], 0, 102, 29, 30, 0));
    }
    {   /* The record is the one a move that did nothing leaves. */
        static uint8_t with[6][0x138], none[6][0x138]; C3GeneralRewards rw;
        mm_last = 354; mm_more = NULL; own_turn(&a, 9000, 150, 150, mm_prep, idle); mm_turn(b, 354, NULL);
        a.outcome = b->outcome = C3_GB_WON; a.info.back_save = b->info.back_save = 1; memcpy(with, party, sizeof with); memcpy(none, party, sizeof none);
        CHECK(c3_general_battle_writeback(&a, &pack, none, &rw) && rw.written && c3_general_battle_writeback(b, &pack, with, &rw) && rw.written);
        CHECK(!memcmp(with, none, sizeof with) && with[0][0x7a] == 29 && with[0][0x7e] == 30);
        /* A foe's Mimic: the snagged Pokemon has it, and its PP. */
        own_turn(b, 9001, 354, 102, mm_foe, idle); CHECK(mm_is(mark(b), 0, 354, 5, 5, 1) && count_text(b, "learned", 2) == 1);
        C3SnagOwner owner; memset(&owner, 0, sizeof owner); uint8_t rec[0x138]; const unsigned at = b->active[1][0];
        mark(b)->shadow = 1; b->caught[at] = 4; b->caught_hp[at] = 10; CHECK(c3_general_snag_record(&pack, b, at, &owner, 30, 9, rec));
        CHECK((rec[0x78] << 8 | rec[0x79]) == 102 && rec[0x7a] == 29 && (rec[0x7c] << 8 | rec[0x7d]) == 2);
    }
    {   /* Spite and Grudge take from what the slot shows; the record keeps Mimic's own PP. */
        const C3GeneralCommand go[2] = {{0, 0, 2}, idle}; static uint8_t with[6][0x138]; C3GeneralRewards rw; typed_row(180, 100, 0, 7, 0, 100);
        mm_turn(b, 354, NULL); foes_use(b, 180); CHECK(c3_general_battle_turn(b, &pack, go, error));
        CHECK(count_text(b, "Reduced HERO's", -1) == 1 && lead(b)->pp[0] <= 2 && lead(b)->own_pp[0] == 29 && lead(b)->mimicked == 1);
        lead(b)->pp[0] = 3; mark(b)->hp = 1; mark(b)->grudge = 1; CHECK(c3_general_battle_turn(b, &pack, go, error));
        CHECK(count_text(b, "GRUDGE!", -1) == 1 && b->outcome == C3_GB_WON && !b->party[0][0].pp[0] && b->party[0][0].own_pp[0] == 29);
        b->info.back_save = 1; memcpy(with, party, sizeof with); CHECK(c3_general_battle_writeback(b, &pack, with, &rw) && rw.written && with[0][0x7a] == 29 && with[0][0x7e] == 30);
    }
    {   /* Drawn to a Follow Me user, it learns that one's move. */
        for (unsigned i = 0; i < 2; ++i) {
            fm_at = i ? 3 : 0; fm_more = NULL; fm_turn(b, 9004, 102, 3, mm_two);
            CHECK(fm_aim(b, 102) == (i ? 2u : 3u) && mm_is(lead(b), 0, i ? 354 : 353, i ? 5 : 3, i ? 5 : 3, 1));
        }
        fm_at = 0;
    }
    {   /* An Ether fills the slot itself. */
        mm_turn(b, 354, NULL); C3GeneralMon *m = lead(b); m->own_pp[0] = 11; m->pp[0] = 2; m->pp[1] = 11;
        C3GeneralBagItem *e = &b->bag[0]; memset(e, 0, sizeof *e); e->item = 34; e->count = 3; e->use = C3_GB_USE_PP; strcpy(e->name, "ETHER"); e->param[11] = 10; e->param[4] = 0x20; b->bag_count = 1; b->info.use_item = 1;
        const C3GeneralCommand first[2] = {{4, 0, 0}, idle}, second[2] = {{4, 0, 1 << 4}, idle};
        CHECK(c3_general_battle_turn(b, &pack, first, error)); CHECK(mm_is(lead(b), 0, 354, 2, 5, 1) && lead(b)->own_pp[0] == 21 && lead(b)->pp[1] == 11);
        CHECK(c3_general_battle_turn(b, &pack, second, error)); CHECK(lead(b)->pp[1] == 21 && lead(b)->own_pp[0] == 21);
        CHECK(c3_general_battle_turn(b, &pack, first, error)); CHECK(lead(b)->own_pp[0] == 30 && lead(b)->pp[0] == 2);
    }
    {   /* Called by Sleep Talk: Mimic's slot, whose PP is not touched. */
        static const uint16_t list[] = {102}; ms_lists(15, list, 1);
        mm_last = 354; mm_more = NULL; ms_set(0, 102, 0, 5, mm_prep); own_turn(b, 9002, 214, 150, ms_asleep, idle);
        CHECK(uses_of(b, 0, 102) == 1 && mm_is(lead(b), 2, 354, 5, 5, 4) && lead(b)->own_pp[2] == 30 && lead(b)->pp[0] == 29 && lead(b)->moves[0] == 214 && lead(b)->last_move == 0xFFFFu);
    }
    for (unsigned i = 0; i < pack.moves; ++i) { rows[i * 56 + 13] = keep[0][i]; rows[i * 56 + 15] = keep[1][i]; }
}

/* Cute Charm (0x38), Color Change (0x10) and Damp (6): each case beside the
 * same battle without the ability, for the draws. */
static uint8_t ab_id; static Prep ab_more;
static void ab_prep(C3GeneralBattle *b) { lead(b)->gender = 0; mark(b)->gender = 1; partner(b)->gender = 0; if (ab_more) ab_more(b); mark(b)->ability = ab_id; }
static uint64_t ab_run(C3GeneralBattle *b, uint32_t seed, uint8_t ability, uint16_t move, Prep more, C3GeneralCommand second)
{ ab_id = ability; ab_more = more; own_turn(b, seed, move, 150, ab_prep, second); return b->rng.draws; }
static void ab_same(C3GeneralBattle *b) { lead(b)->gender = 1; }
static void ab_neither(C3GeneralBattle *b) { lead(b)->gender = 2; }
static void ab_plain(C3GeneralBattle *b) { mark(b)->gender = 2; }
static void ab_oblivious(C3GeneralBattle *b) { lead(b)->ability = 0x0C; }
static void ab_loves(C3GeneralBattle *b) { other_foe(b)->hp = 999; lead(b)->love = 4; }
static void ab_frail(C3GeneralBattle *b) { mark(b)->hp = 1; }
static void ab_endures(C3GeneralBattle *b) { ab_frail(b); mark(b)->moves[0] = 348; mark(b)->stats[5] = 200; }
static void ab_worn(C3GeneralBattle *b) { lead(b)->hp = 1; }
static void ab_both(C3GeneralBattle *b) { other_foe(b)->hp = 999; other_foe(b)->ability = 0x10; }
static void ab_water(C3GeneralBattle *b) { mark(b)->types[1] = 11; }
static void ab_water_first(C3GeneralBattle *b) { mark(b)->types[0] = 11; }
static void ab_sun(C3GeneralBattle *b) { b->weather = 1; b->weather_turns = 5; }
static void ab_mate_own(C3GeneralBattle *b) { partner(b)->moves[1] = 354; lead(b)->ability = 0x38; lead(b)->gender = 1; }
static void ab_mate_none(C3GeneralBattle *b) { ab_mate_own(b); lead(b)->ability = 0; }
static void ab_twice(C3GeneralBattle *b) { mark(b)->types[0] = mark(b)->types[1] = 1; }
static uint8_t ab_at[4]; static int ab_down;
static void ab_damp(C3GeneralBattle *b)
{
    other_foe(b)->hp = 999; lead(b)->stats[5] = 0;   /* last: whoever acts forgets what landed on it */
    for (unsigned q = 0; q < 4; ++q) { C3GeneralMon *m = &b->party[q / 2][b->active[q / 2][q % 2]]; m->ability = ab_at[q]; m->landed_move = 77; m->landed_type = 3; m->landed_by = 0; m->mirror_move = 0; }
    ab_id = ab_at[2]; if (ab_down) mark(b)->hp = 0;
}
static void ab_dream(C3GeneralBattle *b) { ab_damp(b); lead(b)->moves[0] = 118; }
/* By party, as a position is empty once its Pokemon fell. */
static C3GeneralMon *ab_mon(C3GeneralBattle *b, unsigned pos) { return &b->party[pos / 2][pos % 2]; }
static void check_set_off(C3GeneralBattle *b)
{
    static C3GeneralBattle a; uint8_t *rows = pack.bytes + 128, *chart = pack.bytes + pack.types_at, keep[360]; static uint8_t was[18 * 44];
    memcpy(was, chart, sizeof was);
    for (unsigned i = 0; i < pack.moves; ++i) keep[i] = rows[i * 56 + 12];
    for (unsigned t = 0; t < 18; ++t) for (unsigned d = 0; d < 18; ++d) p16(chart + t * 44 + 8 + d * 2, 0x3F);
    typed_row(150, 85, 0, 0, 5, 0); typed_row(354, 0, 40, 1, 0, 0); rows[354 * 56 + 6] = 1; typed_row(353, 0, 40, 11, 4, 0); rows[353 * 56 + 6] = 0;
    typed_row(352, 44, 40, 1, 0, 0); rows[352 * 56 + 6] = 1; typed_row(348, 116, 0, 0, 5, 0); typed_row(350, 101, 40, 11, 0, 0); rows[350 * 56 + 6] = 1;
    typed_row(351, 48, 40, 11, 0, 0); rows[351 * 56 + 6] = 1; typed_row(165, 48, 50, 11, 0, 0); rows[165 * 56 + 6] = 1; typed_row(0x164, 48, 90, 11, 0, 0); rows[0x164 * 56 + 6] = 1;
    typed_row(311, 203, 50, 0, 0, 0); rows[311 * 56 + 6] = 0; typed_row(251, 154, 10, 17, 0, 0); rows[251 * 56 + 6] = 0; typed_row(228, 128, 40, 17, 0, 100); rows[228 * 56 + 6] = 1;
    typed_row(153, 7, 100, 5, 6, 0); rows[153 * 56 + 6] = 0; rows[153 * 56 + 10] = 1; typed_row(118, 83, 0, 0, 1, 0); rows[118 * 56 + 10] = 0; typed_row(349, 44, 40, 11, 0, 0); rows[349 * 56 + 6] = 0; typed_row(2, 85, 0, 0, 5, 0);   /* 2: the idle partner's */
    {   /* Cute Charm: one draw % 3 for each strike that took HP and left its
         * holder up, then the silent refusals. */
        static const struct { uint16_t move; Prep more; uint8_t draws, can, love; } cases[] = {
            {354, NULL, 1, 1, 0}, {354, ab_same, 1, 0, 0}, {354, ab_neither, 1, 0, 0}, {354, ab_plain, 1, 0, 0}, {354, ab_oblivious, 1, 0, 0}, {354, ab_loves, 1, 0, 4},
            {353, NULL, 0, 0, 0}, {354, ab_frail, 0, 0, 0}, {354, ab_endures, 0, 0, 0}, {350, ab_frail, 0, 0, 0}, {352, NULL, 2, 1, 0}, {349, NULL, 0, 0, 0}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            unsigned fell = 0, struck = 0;
            for (uint32_t k = 0; k < 40; ++k) {
                uint64_t none = ab_run(&a, spread(k) + 77, 0, cases[i].move, cases[i].more, idle), with = ab_run(b, spread(k) + 77, 0x38, cases[i].move, cases[i].more, idle);
                unsigned hit = event_at(b, C3_GB_EVENT_HP, 2, 0) >= 0; struck += hit;
                CHECK(with - none == hit * cases[i].draws && ab_mon(b, 0)->hp == ab_mon(&a, 0)->hp && (cases[i].draws > 1 || ab_mon(b, 2)->hp == ab_mon(&a, 2)->hp));
                unsigned told = count_text(b, "Foe FOE's Cute Charm\ninfatuated HERO!", 0); CHECK(told <= 1 && count_text(b, "infatuated", -1) == told);
                CHECK(ab_mon(b, 0)->love == (told ? 3 : cases[i].love)); fell += told;
            }
            CHECK((struck > 5 || i == 9) && (cases[i].can ? fell > struck / 6 && fell < struck * 5 / 6 : !fell));
            if (i == 10) CHECK(fell > 14);   /* two chances: 5 in 9 */
        }
        /* A partner's strike counts too. */
        unsigned fell = 0;
        for (uint32_t k = 0; k < 40; ++k) {
            uint64_t none = ab_run(&a, spread(k) + 78, 0, 150, ab_mate_none, idle), with = ab_run(b, spread(k) + 78, 0, 150, ab_mate_own, idle);
            unsigned told = count_text(b, "HERO's Cute Charm\ninfatuated", 1); CHECK(with - none == 1 && ab_mon(b, 1)->love == told); fell += told;
        }
        CHECK(fell > 5 && fell < 30);
    }
    {   /* The older contact abilities ask for lost HP as well. */
        static const uint8_t ids[] = {0x18, 0x1B, 0x26, 9, 0x31};
        for (unsigned i = 0; i < 5; ++i) for (uint32_t k = 0; k < 20; ++k) {
            uint64_t none = ab_run(&a, spread(k) + 79, 0, 354, ab_endures, idle);
            CHECK(ab_run(b, spread(k) + 79, ids[i], 354, ab_endures, idle) == none && ab_mon(b, 0)->hp == 999 && !ab_mon(b, 0)->status);
        }
    }
    {   /* Color Change: the type of any strike that took HP and left it up. */
        static const struct { uint16_t move; Prep more; uint8_t type; const char *name; } cases[] = {
            {353, NULL, 11, "WATER"}, {354, NULL, 1, "FIGHT"}, {353, ab_water, 0, NULL}, {353, ab_water_first, 0, NULL}, {353, ab_frail, 0, NULL}, {354, ab_endures, 0, NULL}, {350, ab_frail, 0, NULL},
            {165, NULL, 0, NULL}, {0x164, NULL, 0, NULL}, {351, ab_worn, 11, "WATER"}, {311, NULL, 0, NULL}, {311, ab_sun, 10, "FIRE"}, {351, NULL, 11, "WATER"}, {150, NULL, 0, NULL}};
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            char line[80]; uint64_t none = ab_run(&a, 9100, 0, cases[i].move, cases[i].more, idle);
            CHECK(ab_run(b, 9100, 0x10, cases[i].move, cases[i].more, idle) == none && ab_mon(b, 2)->hp == ab_mon(&a, 2)->hp && ab_mon(b, 0)->hp == ab_mon(&a, 0)->hp);
            const C3GeneralMon *m = ab_mon(b, 2);
            if (!cases[i].name) { CHECK(count_text(b, "Color Change", -1) == 0 && !m->retyped && !memcmp(m->types, ab_mon(&a, 2)->types, 2)); continue; }
            snprintf(line, sizeof line, "Foe FOE's Color Change\nmade it the %s type!", cases[i].name);
            CHECK(count_text(b, line, 2) == 1 && m->types[0] == cases[i].type && m->types[1] == cases[i].type && m->retyped && !m->own_types[0] && !m->own_types[1]);
            if (cases[i].more == ab_worn) CHECK(!ab_mon(b, 0)->hp);
        }
        /* Both foes by one spread move, each for itself. */
        ab_run(b, 9101, 0x10, 353, ab_both, idle);
        CHECK(ab_mon(b, 2)->types[0] == 11 && ab_mon(b, 3)->types[1] == 11 && count_text(b, "Color Change", 2) == 1 && count_text(b, "Color Change", 3) == 1);
        /* The second strike meets the new type, and the line is the last one's. */
        for (unsigned way = 0; way < 2; ++way) {
            p16(chart + 1 * 44 + 8, way ? 0x3F : 0x41); p16(chart + 1 * 44 + 8 + 2, way ? 0x41 : 0x3F);
            ab_run(&a, 9102, 0, 352, NULL, idle); CHECK(count_text(&a, "super effective!", -1) == !way);
            ab_run(b, 9102, 0x10, 352, NULL, idle); int one = event_at(b, C3_GB_EVENT_HP, 2, 0), two = event_at(b, C3_GB_EVENT_HP, 2, (unsigned)one + 1);
            CHECK(one > 0 && two == one + 2 && strstr(b->events[one + 1].text, "Color Change") && count_text(b, "Color Change", -1) == 1 && count_text(b, "super effective!", -1) == way);
            CHECK(b->events[one].damage == a.events[one].damage && (way ? b->events[two].damage > b->events[one].damage * 3 / 2 : b->events[one].damage > b->events[two].damage * 3 / 2));
        }
        p16(chart + 1 * 44 + 8, 0x3F); p16(chart + 1 * 44 + 8 + 2, 0x3F);
        ab_run(b, 9103, 0x10, 352, ab_twice, idle); CHECK(count_text(b, "Color Change", -1) == 0);
        ab_run(b, 9103, 0x10, 349, NULL, idle); CHECK(count_text(b, "made it the WATER type!", 2) == 1);   /* no contact, two strikes */
        /* Beat Up: at its first strike. */
        ab_run(b, 9104, 0x10, 251, NULL, idle);
        int one = event_at(b, C3_GB_EVENT_HP, 2, 0); CHECK(one > 0 && ab_mon(b, 2)->types[0] == 17 && count_text(b, "made it the DARK type!", 2) == 1 && count_text(b, "'s attack!", -1) == 2 && strstr(b->events[one + 1].text, "DARK"));
    }
    {   /* Pursuit at a Pokemon leaving: Color Change is told, and gone with it; Cute Charm draws. */
        uint64_t none = 0;
        for (unsigned i = 0; i < 4; ++i) {
            chase_setup(b, 2001); hero_at(b, 0)->ability = i == 1 ? 0x10 : i >= 2 ? 0x38 : 0; hero_at(b, 0)->types[0] = hero_at(b, 0)->types[1] = 0; if (i == 3) hero_at(b, 0)->hp = 1;
            const unsigned from = b->active[0][0]; const uint64_t before = b->rng.draws; chase_turn(b, go2, stay, chase0, rest_foe);
            CHECK(count_text(b, "HERO's Color Change\nmade it the DARK type!", 0) == (i == 1) && !b->party[0][from].retyped && !b->party[0][from].types[0]);
            if (!i) none = b->rng.draws - before; else if (i < 3) CHECK(b->rng.draws - before == none + (i == 2)); else CHECK(!b->party[0][from].hp);
        }
    }
    {   /* Damp: the first out in the order 0, 2, 1, 3, whoever's; PP spent,
         * nobody hurt, no draw. It is the target that was hit. */
        static const struct { uint8_t at[4], down; int who; } cases[] = {{{0, 0, 6, 0}, 0, 2}, {{0, 0, 0, 6}, 0, 3}, {{0, 6, 0, 0}, 0, 1}, {{6, 0, 0, 0}, 0, 0}, {{0, 6, 6, 6}, 0, 2}, {{0, 6, 0, 6}, 0, 1},
            {{6, 6, 6, 6}, 0, 0}, {{0, 0, 6, 0}, 1, -1}, {{0, 0, 6, 6}, 1, 3}, {{0, 0, 0, 0}, 0, -1}};
        static const char *const names[4] = {"HERO", "HERO", "Foe FOE", "Foe FOE"}; char move[C3_GB_NAME], line[120]; c3_battle_pack_move_name(&pack, 153, move);
        static const uint16_t called[1] = {153}; ms_lists(12, called, 1);
        for (unsigned way = 0; way < 2; ++way) for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            memcpy(ab_at, cases[i].at, 4); ab_down = cases[i].down;
            uint64_t none = ab_run(&a, 9200, ab_at[2], 150, ab_damp, idle), with = ab_run(b, 9200, ab_at[2], 153, way ? ab_dream : ab_damp, idle);
            const int h = cases[i].who;
            CHECK(ab_mon(b, 0)->pp[0] == ab_mon(&a, 0)->pp[0] && count_text(b, "prevents", -1) == (h >= 0));
            if (h < 0) { CHECK(!ab_mon(b, 0)->hp && ab_mon(b, 1)->hp < 999 && ab_mon(b, 3)->hp < 999); continue; }
            snprintf(line, sizeof line, "%s's Damp\nprevents HERO from using\n%s!", names[h], move);
            CHECK(count_text(b, line, 0) == 1 && ab_mon(b, 0)->hp == 999 && ab_mon(b, 1)->hp == 999 && ab_mon(b, 3)->hp == 999 && ab_mon(b, 2)->hp == (ab_down ? 0u : 999u) && with - none == way);
            for (unsigned q = 0; q < 4; ++q) {
                const C3GeneralMon *m = ab_mon(b, q);
                if (ab_down && q == 2) continue;
                if (q && q == (unsigned)h) CHECK(m->landed_move == 153 && m->landed_type == 5 && m->landed_by == 1); else CHECK(!m->landed_move);
                CHECK(m->mirror_move == (q == (unsigned)h && q && !way ? 153 : 0) && m->mirror_from[0] == (q == (unsigned)h && q > 1 && !way ? 153 : 0));
            }
        }
        /* Nothing else is stopped. */
        static const uint8_t foe[4] = {0, 0, 6, 0}; memcpy(ab_at, foe, 4); ab_down = 0;
        ab_run(b, 9201, 6, 354, ab_damp, idle); CHECK(ab_mon(b, 2)->hp < 999 && count_text(b, "prevents", -1) == 0);
    }
    memcpy(chart, was, sizeof was);
    for (unsigned i = 0; i < pack.moves; ++i) rows[i * 56 + 12] = keep[i];
}
/* Pressure (0x2E): fn_8022808C's PP step. All four are out, the foes at 999
 * HP; mask names the positions that hold it. */
static void pr_turn(C3GeneralBattle *b, uint32_t seed, uint16_t move, unsigned target, unsigned mask, uint16_t foe_move, Prep more)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    setup(b, seed, sp, 2); foes_use(b, foe_move); lead(b)->moves[0] = move; partner(b)->moves[1] = 150;
    mark(b)->hp = mark(b)->max_hp = other_foe(b)->hp = other_foe(b)->max_hp = 999; lead(b)->hp = lead(b)->max_hp = partner(b)->hp = partner(b)->max_hp = 999;
    for (unsigned q = 0; q < 4; ++q) b->party[q / 2][b->active[q / 2][q % 2]].ability = mask >> q & 1u ? 0x2E : 0;
    if (more) more(b);
    const C3GeneralCommand c[2] = {{0, 0, (uint8_t)target}, {0, 1, 0}};
    CHECK(c3_general_battle_turn(b, &pack, c, error));
}
static void pr_alone(C3GeneralBattle *b) { other_foe(b)->hp = 0; }
static void pr_gone(C3GeneralBattle *b) { mark(b)->hp = 0; }
static void pr_slow(C3GeneralBattle *b) { lead(b)->stats[5] = 0; }
static void pr_laid(C3GeneralBattle *b) { b->spikes[1] = 3; }
static void pr_two_laid(C3GeneralBattle *b) { b->spikes[1] = 2; }
static void pr_mirror(C3GeneralBattle *b) { lead(b)->mirror_move = 354; }
static void pr_mirror_all(C3GeneralBattle *b) { lead(b)->mirror_move = 353; }
static void pr_sung(C3GeneralBattle *b) { for (unsigned q = 0; q < 4; ++q) b->party[q / 2][b->active[q / 2][q % 2]].perish = 3; }
static void pr_sealed(C3GeneralBattle *b) { lead(b)->imprison = 1; }
static void pr_shares(C3GeneralBattle *b) { lead(b)->moves[1] = 150; }
static void pr_draws_in(C3GeneralBattle *b) { b->follow[1] = 4; }
static void pr_damp(C3GeneralBattle *b) { partner(b)->ability = 0x06; }
static void pr_locked(C3GeneralBattle *b) { lead(b)->rampage = 1; lead(b)->rampage_turns = 3; }
static void pr_last_pp(C3GeneralBattle *b) { lead(b)->pp[0] = 1; }
static void pr_pool(C3GeneralBattle *b) { memset(partner(b)->moves, 0, sizeof partner(b)->moves); partner(b)->moves[1] = 150; }
static void pr_pool_all(C3GeneralBattle *b) { pr_pool(b); partner(b)->moves[2] = 353; }
static void pr_hidden(C3GeneralBattle *b) { lead(b)->hidden = 1; lead(b)->own_moves[0] = 33; lead(b)->own_pp[0] = 20; lead(b)->own_pp_max[0] = 35; lead(b)->pp[0] = lead(b)->pp_max[0] = 5; }
static uint16_t pr_called;
static void pr_dreams(C3GeneralBattle *b)
{ C3GeneralMon *m = lead(b); m->status = C3_GB_SLEEP; m->status_turns = 5; m->moves[1] = pr_called; m->pp[1] = 20; m->moves[2] = m->moves[3] = 0; }
/* The Pokemon's own slot of a move Metronome may call. */
static void pr_knows(C3GeneralBattle *b) { C3GeneralMon *m = lead(b); m->moves[2] = m->own_moves[2] = 195; m->pp[2] = 5; m->own_moves[0] = 118; m->own_moves[1] = m->own_moves[3] = 0; }
static void pr_own(C3GeneralBattle *b) { memcpy(lead(b)->own_moves, lead(b)->moves, sizeof lead(b)->own_moves); for (unsigned i = 0; i < b->party_count[1]; ++i) memcpy(b->party[1][i].own_moves, b->party[1][i].moves, sizeof b->party[1][i].own_moves); mark(b)->hidden = other_foe(b)->hidden = 0; }
static void pr_own_sung(C3GeneralBattle *b) { pr_own(b); pr_sung(b); }
static void pr_own_shares(C3GeneralBattle *b) { pr_own(b); pr_shares(b); lead(b)->own_moves[1] = 150; }
static void pr_unshared(C3GeneralBattle *b) { pr_own(b); C3GeneralMon *m = lead(b); for (unsigned i = 1; i < 4; ++i) m->moves[i] = m->own_moves[i] = 0; }
static void pr_own_sealed(C3GeneralBattle *b) { pr_own(b); pr_sealed(b); }
/* The song learned by Mimic over another move: that one's PP is safe, and so is the song's. */
static void pr_copied(C3GeneralBattle *b) { pr_own(b); C3GeneralMon *m = lead(b); m->own_moves[0] = 102; m->mimicked = 1; m->own_pp[0] = 9; m->own_pp_max[0] = 10; }
/* The song's own slot with another move over it. */
static void pr_covered(C3GeneralBattle *b) { pr_own(b); C3GeneralMon *m = lead(b); m->own_moves[2] = 195; m->moves[2] = 1; m->mimicked = 4; m->own_pp[2] = 9; m->own_pp_max[2] = 10; m->pp[2] = 7; }
static void check_pressure(C3GeneralBattle *b)
{
    uint8_t *rows = pack.bytes + 128; const unsigned all = 15;
    const uint16_t one = 354, both = 353;
    typed_row(150, 85, 0, 0, 5, 0); typed_row(2, 85, 0, 0, 5, 0); typed_row(354, 0, 40, 1, 0, 0); typed_row(353, 0, 40, 5, 4, 0); typed_row(352, 7, 40, 5, 6, 0); typed_row(351, 0, 40, 1, 0, 1); typed_row(348, 0, 40, 4, 6, 0);
    typed_row(350, 85, 0, 0, 0, 0); typed_row(37, 27, 40, 0, 3, 0); typed_row(349, 27, 40, 0, 3, 1); typed_row(19, 155, 40, 2, 0, 0); typed_row(191, 112, 0, 4, 7, 0); typed_row(182, 111, 0, 0, 5, 0); rows[182 * 56] = 3;
    typed_row(118, 83, 0, 0, 1, 0); typed_row(119, 9, 0, 2, 1, 0); typed_row(274, 180, 0, 0, 1, 0); typed_row(214, 97, 0, 0, 1, 0); typed_row(267, 173, 0, 0, 1, 0); typed_row(68, 89, 1, 1, 1, 0);
    typed_row(195, 114, 0, 0, 5, 0); typed_row(286, 192, 0, 14, 5, 0); typed_row(289, 195, 0, 17, 1, 0); rows[289 * 56] = 4; typed_row(277, 183, 0, 14, 1, 0); rows[277 * 56] = 4;
    typed_row(264, 170, 50, 0, 0, 0); typed_row(174, 109, 0, 9, 0, 0); typed_row(0x164, 48, 90, 0, 0, 0); typed_row(165, 48, 50, 0, 0, 0); typed_row(14, 50, 0, 0, 5, 0); typed_row(92, 33, 0, 3, 0, 0); typed_row(244, 143, 0, 0, 0, 0);
    rows[354 * 56 + 7] = rows[349 * 56 + 7] = rows[37 * 56 + 7] = 1; rows[353 * 56 + 7] = 0;
    for (unsigned i = 0; i < pack.moves; ++i) { rows[i * 56 + 9] = i == 14 || i == 244; rows[i * 56 + 8] = i == 92; rows[i * 56 + 14] = i == 353; }
    { const struct { uint16_t move; uint8_t target, mask; uint16_t foe; Prep more; uint8_t cost; } cases[] = {
        /* The target's, at range 0: nobody else's, a partner's as well. */
        {one, 2, 0, 150, NULL, 1}, {one, 2, 4, 150, NULL, 2}, {one, 2, 11, 150, NULL, 1}, {one, 3, 8, 150, NULL, 2}, {one, 3, 7, 150, NULL, 1}, {one, 1, 2, 150, NULL, 2}, {one, 1, 13, 150, NULL, 1},
        {350, 2, 4, 150, NULL, 2}, {351, 2, 4, 150, NULL, 2}, {one, 2, 4, 182, NULL, 2}, {one, 2, 4, 150, pr_last_pp, 1},
        /* One that is gone: whoever is hit in its place. One that is drawn off. */
        {one, 2, 8, 150, pr_gone, 2}, {one, 3, 4, 150, pr_alone, 2}, {one, 3, 8, 150, pr_alone, 1}, {one, 2, 8, 150, pr_draws_in, 2}, {one, 2, 4, 150, pr_draws_in, 1},
        /* Range 4 and 7 count the foes, 6 everyone else. */
        {both, 2, all, 150, NULL, 3}, {both, 2, 4, 150, NULL, 2}, {both, 2, 8, 150, NULL, 2}, {both, 2, 3, 150, NULL, 1}, {both, 2, 12, 150, pr_alone, 2},
        {191, 2, all, 150, NULL, 3}, {191, 2, 8, 150, pr_two_laid, 2}, {191, 2, all, 150, pr_laid, 1}, {352, 2, 13, 150, pr_damp, 3}, {348, 2, all, 150, NULL, 4}, {348, 2, 2, 150, NULL, 2}, {348, 2, 1, 150, NULL, 1},
        /* Range 5, and a Curse that is not a Ghost's: the user is its target. */
        {150, 2, all, 150, NULL, 1}, {174, 2, all, 150, NULL, 1},
        /* Range 3: whoever it strikes. */
        {37, 2, 12, 150, NULL, 2}, {37, 2, 3, 150, NULL, 1}, {37, 2, 4, 150, pr_alone, 2}, {37, 2, 8, 150, pr_alone, 1},
        /* A locked turn: nothing, but for a miss and for Protect. */
        {37, 2, 12, 150, pr_locked, 0}, {349, 2, 12, 150, pr_locked, 2}, {349, 2, 3, 150, pr_locked, 1}, {37, 2, 12, 182, pr_locked, 2}, {37, 2, 3, 182, pr_locked, 1},
        /* Called moves pay by their own range and target; a failure is one. */
        {119, 2, all, 150, NULL, 1}, {119, 2, 12, 150, pr_mirror, 2}, {119, 2, 3, 150, pr_mirror, 1}, {119, 2, 12, 150, pr_mirror_all, 3},
        {274, 2, 12, 150, pr_pool_all, 3}, {274, 2, 4, 150, pr_pool_all, 2}, {274, 2, 4, 150, pr_pool, 2}, {274, 2, 8, 150, pr_pool, 1}, {274, 2, 8, 150, pr_gone, 2},
        /* Sleep Talk pays for itself, by the first foe, asleep or not. */
        {214, 3, 4, 150, NULL, 2}, {214, 3, 8, 150, NULL, 1}, {214, 2, 4, 150, pr_dreams, 2}, {214, 2, 8, 150, pr_dreams, 1}, {214, 2, 8, 150, pr_gone, 2},
        /* Never more: Snatch, Magic Coat; nothing at all: Struggle, Shadow Rush. */
        {289, 2, all, 150, NULL, 1}, {277, 2, all, 150, NULL, 1}, {0x164, 2, 12, 150, NULL, 0}, {0x164, 2, 0, 150, NULL, 0},
        {286, 2, 2, 150, pr_own, 1}, {286, 2, all, 150, pr_own, 3}, {286, 2, all, 150, pr_own_shares, 3}, {286, 2, all, 150, pr_own_sealed, 1}, {286, 2, all, 150, pr_unshared, 3},
        {195, 2, all, 150, pr_own, 4}, {195, 2, 9, 150, pr_own, 2}, {195, 2, 14, 150, pr_own_sung, 4}, {195, 2, all, 150, pr_copied, 1}, {one, 2, 4, 150, pr_copied, 2},
    };
    pr_called = both; for (unsigned i = 0; i < pack.moves; ++i) rows[i * 56 + 15] = i == both;
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) for (uint32_t k = 0; k < 6; ++k) {
        pr_turn(b, spread(k) + 9001, cases[i].move, cases[i].target, cases[i].mask, cases[i].foe, cases[i].more);
        const unsigned had = cases[i].more == pr_last_pp ? 1 : 30;
        if (cases[i].move == 37 && cases[i].more == NULL && count_text(b, "missed", -1)) continue;
        if (had - ab_mon(b, 0)->pp[0] != cases[i].cost) fprintf(stderr, "case %u: move %u mask %u cost %u, not %u\n", i, cases[i].move, cases[i].mask, had - ab_mon(b, 0)->pp[0], cases[i].cost);
        CHECK(had - ab_mon(b, 0)->pp[0] == cases[i].cost);
        if (cases[i].more == pr_dreams) CHECK(uses_of(b, 0, both) == 1 && lead(b)->pp[1] == 20);
        if (cases[i].more == pr_unshared) CHECK(count_text(b, "But it failed!", 0) == 1);
        if (cases[i].more == pr_copied) CHECK(lead(b)->own_pp[0] == 9);
    } }
    {   /* Range 3 again: the one struck holds it, or the other does. */
        unsigned seen = 0;
        for (uint32_t k = 0; k < 16; ++k) { pr_turn(b, spread(k), 37, 2, 4, 150, NULL); const int at = hp_lost(b, 2) > 0; CHECK(at != (hp_lost(b, 3) > 0) && lead(b)->pp[0] == 30 - 1 - at); seen |= 1u << at; }
        CHECK(seen == 3);
        /* Its next turn and a charge's strike are free. */
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        pr_turn(b, 9002, 37, 2, 12, 150, NULL); CHECK(lead(b)->pp[0] == 28 && lead(b)->rampage); CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(lead(b)->pp[0] == 28 && uses_of(b, 0, 37) == 1);
        pr_turn(b, 9003, 19, 2, 4, 150, NULL); CHECK(lead(b)->pp[0] == 28 && lead(b)->charge); CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(lead(b)->pp[0] == 28 && hp_lost(b, 2) > 0);
    }
    /* Metronome: the called move's range; the song costs its own slot more. */
    ms_lists(12, &both, 1); pr_turn(b, 9004, 118, 2, 12, 150, NULL); CHECK(lead(b)->pp[0] == 27);
    { const uint16_t song = 195; ms_lists(12, &song, 1); }
    pr_turn(b, 9005, 118, 2, all, 150, pr_knows); CHECK(uses_of(b, 0, 195) == 1 && lead(b)->pp[0] == 29 && lead(b)->pp[2] == 2);
    pr_turn(b, 9005, 195, 2, all, 150, pr_covered); CHECK(lead(b)->pp[0] == 26 && lead(b)->pp[2] == 7 && lead(b)->own_pp[2] == 9);   /* the first slot that holds it */
    pr_turn(b, 9005, 118, 2, all, 150, pr_covered); CHECK(lead(b)->pp[0] == 29 && lead(b)->pp[2] == 7 && lead(b)->own_pp[2] == 6);
    {   /* Counter: whoever hit; none did, one PP. Focus Punch broken pays too. */
        unsigned hit = 0, none = 0;
        for (uint32_t k = 0; k < 16; ++k) {
            pr_turn(b, spread(k), 68, 2, 12, one, pr_slow); const int f = count_text(b, "But it failed!", 0) > 0; CHECK(lead(b)->pp[0] == (f ? 29 : 28)); hit += !f; none += f;
            pr_turn(b, spread(k), 68, 2, 3, one, pr_slow); CHECK(lead(b)->pp[0] == 29);
            pr_turn(b, spread(k), 264, 3, 8, one, pr_slow); CHECK(lead(b)->pp[0] == 28); none += count_text(b, "lost its focus", 0) ? 100 : 0;
            pr_turn(b, spread(k), 264, 2, 8, one, pr_slow); CHECK(lead(b)->pp[0] == 29);
        }
        CHECK(hit > 3 && none % 100 > 0 && none / 100 > 3);
    }
    /* Snatch: the thief's slot loses one more when the victim holds it, and
     * the stolen move costs its user what it would have. */
    for (unsigned who = 0; who < 2; ++who) {
        pr_turn(b, 9006, 14, 2, who ? 1 : 14, 289, pr_own); CHECK(lead(b)->pp[0] == 29 && count_text(b, "SNATCHED", -1) == 2 && mark(b)->pp[0] == 29 - who && other_foe(b)->pp[0] == 29 - who);
        pr_turn(b, 9006, 244, 2, who ? 1 : 4, 289, pr_own); CHECK(lead(b)->pp[0] == (who ? 29 : 28) && mark(b)->pp[0] == 29 - who);
        /* Magic Coat, the same for the one that sends the move back. */
        pr_turn(b, 9007, 92, 2, who ? 1 : 4, 277, pr_own); CHECK(count_text(b, "MAGIC COAT!", -1) > 0 && lead(b)->pp[0] == (who ? 29 : 28) && mark(b)->pp[0] == 29 - who && other_foe(b)->pp[0] == 29);
    }
    /* A Shadow Pokemon's stand-in: the move under Shadow Rush keeps its PP; any other pays in its own slot. */
    pr_turn(b, 9008, 0x164, 2, 4, 150, pr_hidden); CHECK(uses_of(b, 0, 0x164) == 1 && lead(b)->pp[0] == 5 && lead(b)->own_pp[0] == 20);
    pr_turn(b, 9008, one, 2, 4, 150, pr_hidden); CHECK(lead(b)->pp[0] == 5 && lead(b)->own_pp[0] == 3);
    /* Pursuit at a switch. */
    typed_row(228, 128, 40, 17, 0, 100);
    for (unsigned who = 0; who < 2; ++who) { chase_setup(b, 9009); hero_at(b, 0)->ability = who ? 0x2E : 0x04; const unsigned pp = mark(b)->pp[0]; chase_turn(b, go2, stay, chase0, rest_foe); CHECK(uses_of(b, 2, 228) == 1 && mark(b)->pp[0] == pp - 1 - who); }
}

/* attackanimation (fn_80226FD4) by fightWazaIsHit: what a move that works
 * plays, from whom and at whom, and that nothing else does. */
#define PL(name, body) static void pl_##name(C3GeneralBattle *b) { body; }
PL(hidden, mark(b)->vanish = 1) PL(both_hidden, mark(b)->vanish = other_foe(b)->vanish = 1) PL(all_hidden, mark(b)->vanish = other_foe(b)->vanish = partner(b)->vanish = 1)
PL(levitate, mark(b)->ability = 0x1A) PL(ghost, mark(b)->types[0] = mark(b)->types[1] = 7) PL(volt, mark(b)->ability = 0x0A) PL(quiet, mark(b)->ability = 0x2B) PL(damp, mark(b)->ability = 6)
PL(sturdy, mark(b)->ability = 5) PL(higher, mark(b)->level = 90) PL(poisoned, mark(b)->status = C3_GB_POISON) PL(veil, b->safeguard[1] = 5) PL(insomnia, mark(b)->ability = 0x0F)
PL(low0, mark(b)->stages[0] = -6) PL(low01, mark(b)->stages[0] = mark(b)->stages[1] = -6) PL(low02, mark(b)->stages[0] = mark(b)->stages[2] = -6) PL(mist, b->mist[1] = 5) PL(clear, mark(b)->ability = 0x1D)
PL(top0, lead(b)->stages[0] = 6) PL(top1, lead(b)->stages[1] = 6) PL(top2, lead(b)->stages[2] = 6) PL(top6, lead(b)->stages[6] = 6)
PL(top01, lead(b)->stages[0] = lead(b)->stages[1] = 6) PL(top23, lead(b)->stages[2] = lead(b)->stages[3] = 6) PL(top04, lead(b)->stages[0] = lead(b)->stages[4] = 6) PL(top13, lead(b)->stages[1] = lead(b)->stages[3] = 6)
PL(cursed_out, pl_top01(b); lead(b)->stages[4] = -6) PL(is_ghost, lead(b)->types[0] = 7) PL(cursed, pl_is_ghost(b); mark(b)->cursed = 1)
PL(dizzy, mark(b)->confusion = 4) PL(all_dizzy, mark(b)->confusion = other_foe(b)->confusion = partner(b)->confusion = 4) PL(waits, b->future[2] = 3; b->future_by[2] = 1; b->future_move[2] = 354; b->future_damage[2] = 1)
PL(walls, b->screens[0][0] = b->screens[0][1] = 3) PL(their_wall, b->screens[1][0] = 3) PL(wall_ghost, pl_ghost(b); pl_their_wall(b)) PL(pumped, lead(b)->focus_energy = 1) PL(muddy, lead(b)->mud_sport = lead(b)->water_sport = 1) PL(laid, b->spikes[1] = 3)
PL(sung, for (unsigned q = 0; q < 4; ++q) ab_mon(b, q)->perish = 3) PL(half, lead(b)->hp = 400) PL(hurt, lead(b)->hp = 500) PL(stock3, lead(b)->stockpile = 3) PL(stock1, lead(b)->stockpile = 1) PL(stock_hurt, pl_stock1(b); pl_hurt(b))
PL(sick, lead(b)->status = C3_GB_POISON) PL(sealing, lead(b)->imprison = 1) PL(wished, b->wish[0] = 2) PL(rooted, lead(b)->rooted = 1) PL(own_veil, b->safeguard[0] = b->mist[0] = 5) PL(rain, b->weather = 2; b->weather_turns = 4)
PL(hurt_awake, pl_hurt(b); lead(b)->ability = 0x0F) PL(late, lead(b)->stats[5] = 0) PL(stale, lead(b)->fresh = 0) PL(asleep, lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 4) PL(they_sleep, mark(b)->status = C3_GB_SLEEP; mark(b)->status_turns = 4)
PL(able, mark(b)->ability = 0x2E) PL(did, mark(b)->last_move = 150) PL(seeded, mark(b)->seeded_by = 1) PL(grass, mark(b)->types[0] = 12) PL(pair, lead(b)->gender = 0; mark(b)->gender = 1) PL(same, lead(b)->gender = mark(b)->gender = 1) PL(oblivious, pl_pair(b); mark(b)->ability = 0x0C)
PL(told, mark(b)->tormented = 1; mark(b)->taunt = 2; mark(b)->trapped_by = 1; mark(b)->yawn = 2) PL(proud, mark(b)->stages[0] = 6) PL(proud_dizzy, pl_proud(b); pl_dizzy(b)) PL(all_sick, lead(b)->status = partner(b)->status = C3_GB_BURN)
PL(bench, b->party[1][2] = b->party[1][0]; b->party[1][2].hp = 999; b->party_count[1] = 3) PL(mirrors, lead(b)->mirror_move = 353) PL(top3, lead(b)->stages[3] = 6) PL(top4, lead(b)->stages[4] = 6) PL(noisy, pl_hurt(b); partner(b)->uproar = 3)
static void check_played(C3GeneralBattle *b)
{
    uint8_t *rows = pack.bytes + 128, *chart = pack.bytes + pack.types_at, keep[2] = {chart[1 * 44 + 8 + 14], chart[1 * 44 + 8 + 15]}, dark[2] = {chart[17 * 44 + 8 + 14], chart[17 * 44 + 8 + 15]};
    const uint16_t me = 354, both = 353;
    chart[1 * 44 + 8 + 14] = chart[17 * 44 + 8 + 14] = 0; chart[1 * 44 + 8 + 15] = chart[17 * 44 + 8 + 15] = 0x43;   /* FIGHT and DARK do nothing to a Ghost */
    typed_row(150, 85, 0, 0, 5, 0); typed_row(182, 111, 0, 0, 5, 0); rows[182 * 56] = 3; typed_row(both, 0, 40, 1, 4, 0); rows[150 * 56 + 13] = 1;
    static const struct { uint16_t effect; uint8_t power, type, range, foe; Prep more; uint8_t by, at; } cases[] = {
        /* Hits, and what stops them. */
        {0, 40, 1, 0, 150, NULL, 1, 2}, {0, 40, 1, 0, 182, NULL, 0, 0}, {0, 40, 1, 0, 150, pl_hidden, 0, 0}, {0, 40, 4, 0, 150, pl_levitate, 0, 0}, {0, 40, 1, 0, 150, pl_ghost, 0, 0}, {0, 40, 13, 0, 150, pl_volt, 0, 0},
        {87, 1, 1, 0, 150, pl_ghost, 0, 0}, {87, 1, 1, 0, 150, NULL, 1, 2}, {38, 1, 1, 0, 150, pl_sturdy, 0, 0}, {38, 1, 1, 0, 150, pl_higher, 0, 0}, {104, 10, 1, 0, 150, NULL, 1, 2}, {29, 10, 1, 0, 150, NULL, 1, 2}, {151, 40, 12, 0, 150, NULL, 1, 2},
        {0, 40, 1, 4, 150, NULL, 1, 2}, {0, 40, 1, 4, 150, pl_hidden, 1, 3}, {0, 40, 1, 4, 150, pl_both_hidden, 0, 0}, {126, 1, 4, 6, 150, NULL, 1, 2},
        {7, 40, 1, 6, 150, NULL, 1, 2}, {7, 40, 1, 6, 150, pl_all_hidden, 1, 2}, {7, 40, 1, 6, 150, pl_damp, 0, 0},
        {158, 40, 1, 0, 150, NULL, 1, 2}, {158, 40, 1, 0, 150, pl_stale, 0, 0}, {89, 1, 1, 1, 150, NULL, 0, 0}, {189, 1, 1, 0, 150, pl_hurt, 1, 2}, {189, 1, 1, 0, 150, NULL, 0, 0},
        {92, 40, 1, 0, 150, NULL, 0, 0}, {8, 40, 1, 0, 150, NULL, 0, 0}, {8, 40, 1, 0, 150, pl_they_sleep, 1, 2}, {161, 40, 1, 0, 150, NULL, 0, 0}, {161, 40, 1, 0, 150, pl_stock1, 1, 2}, {161, 40, 1, 0, 182, pl_stock1, 0, 0},
        {154, 10, 1, 0, 150, NULL, 1, 2}, {154, 10, 1, 0, 150, pl_all_sick, 0, 0}, {186, 40, 1, 0, 150, pl_ghost, 0, 0}, {186, 40, 1, 0, 150, pl_wall_ghost, 1, 2}, {186, 40, 1, 0, 150, pl_their_wall, 1, 2},
        /* Status and stages of the target. */
        {1, 0, 0, 0, 150, NULL, 1, 2}, {66, 0, 0, 0, 150, NULL, 1, 2}, {33, 0, 0, 0, 150, NULL, 1, 2}, {67, 0, 0, 0, 150, NULL, 1, 2}, {167, 0, 0, 0, 150, NULL, 1, 2}, {49, 0, 0, 0, 150, NULL, 1, 2},
        {1, 0, 0, 0, 150, pl_poisoned, 0, 0}, {66, 0, 0, 0, 150, pl_poisoned, 0, 0}, {33, 0, 0, 0, 150, pl_veil, 0, 0}, {49, 0, 0, 0, 150, pl_veil, 0, 0}, {49, 0, 0, 0, 150, pl_dizzy, 0, 0}, {1, 0, 0, 0, 150, pl_insomnia, 0, 0},
        {18, 0, 0, 0, 150, NULL, 1, 2}, {18, 0, 0, 0, 150, pl_low0, 0, 0}, {18, 0, 0, 0, 150, pl_mist, 0, 0}, {18, 0, 0, 0, 150, pl_clear, 0, 0},
        {205, 0, 0, 0, 150, NULL, 1, 2}, {205, 0, 0, 0, 150, pl_low0, 1, 2}, {205, 0, 0, 0, 150, pl_low01, 0, 0}, {205, 0, 0, 0, 150, pl_mist, 0, 0}, {205, 0, 0, 0, 150, pl_clear, 0, 0},
        {118, 0, 0, 0, 150, NULL, 1, 2}, {118, 0, 0, 0, 150, pl_proud, 1, 2}, {118, 0, 0, 0, 150, pl_dizzy, 1, 2}, {118, 0, 0, 0, 150, pl_proud_dizzy, 0, 0}, {118, 0, 0, 0, 150, pl_veil, 1, 2},
        {168, 0, 0, 0, 150, NULL, 1, 2}, {168, 0, 0, 0, 182, NULL, 0, 0}, {168, 0, 0, 0, 150, pl_low02, 0, 0}, {168, 0, 0, 0, 150, pl_mist, 1, 2},
        {199, 0, 0, 6, 150, NULL, 1, 2}, {199, 0, 0, 6, 150, pl_dizzy, 1, 1}, {199, 0, 0, 6, 150, pl_all_dizzy, 0, 0}, {148, 40, 1, 0, 150, NULL, 1, 2}, {148, 40, 1, 0, 150, pl_waits, 0, 0},
        {91, 0, 0, 0, 150, NULL, 1, 2}, {91, 0, 0, 0, 150, pl_hidden, 0, 0}, {178, 0, 0, 0, 150, pl_able, 1, 2}, {178, 0, 0, 0, 150, NULL, 0, 0}, {191, 0, 0, 0, 150, pl_able, 1, 2}, {191, 0, 0, 0, 150, NULL, 0, 0},
        {82, 0, 0, 0, 150, pl_did, 1, 2}, {82, 0, 0, 0, 150, NULL, 0, 0}, {84, 0, 12, 0, 150, NULL, 1, 2}, {84, 0, 12, 0, 150, pl_seeded, 0, 0}, {84, 0, 12, 0, 150, pl_grass, 0, 0}, {86, 0, 0, 0, 150, pl_did, 1, 2}, {86, 0, 0, 0, 150, NULL, 0, 0},
        {90, 0, 0, 0, 150, pl_did, 1, 2}, {90, 0, 0, 0, 150, NULL, 0, 0}, {100, 0, 0, 0, 150, pl_did, 1, 2}, {100, 0, 0, 0, 150, NULL, 0, 0}, {120, 0, 0, 0, 150, pl_pair, 1, 2}, {120, 0, 0, 0, 150, pl_same, 0, 0}, {120, 0, 0, 0, 150, pl_oblivious, 0, 0},
        {165, 0, 0, 0, 150, NULL, 1, 2}, {165, 0, 0, 0, 150, pl_told, 0, 0}, {175, 0, 0, 0, 150, NULL, 1, 2}, {175, 0, 0, 0, 150, pl_told, 0, 0}, {106, 0, 0, 0, 150, NULL, 1, 2}, {106, 0, 0, 0, 150, pl_told, 0, 0}, {187, 0, 0, 0, 150, NULL, 1, 2}, {187, 0, 0, 0, 150, pl_told, 0, 0},
        {94, 0, 0, 0, 150, NULL, 1, 2}, {113, 0, 0, 0, 150, NULL, 1, 2}, {143, 0, 0, 0, 150, NULL, 1, 2}, {28, 0, 0, 0, 150, NULL, 0, 0}, {28, 0, 0, 0, 150, pl_bench, 1, 2},
        /* The user's own, and its side's. */
        {10, 0, 0, 5, 150, NULL, 1, 2}, {10, 0, 0, 5, 150, pl_top0, 0, 0}, {208, 0, 0, 5, 150, NULL, 1, 2}, {208, 0, 0, 5, 150, pl_top0, 1, 2}, {208, 0, 0, 5, 150, pl_top1, 1, 2}, {208, 0, 0, 5, 150, pl_top01, 0, 0},
        {211, 0, 0, 5, 150, pl_top2, 1, 2}, {211, 0, 0, 5, 150, pl_top3, 1, 2}, {211, 0, 0, 5, 150, pl_top23, 0, 0}, {212, 0, 0, 5, 150, pl_top0, 1, 2}, {212, 0, 0, 5, 150, pl_top4, 1, 2}, {212, 0, 0, 5, 150, pl_top04, 0, 0}, {206, 0, 0, 5, 150, pl_top1, 1, 2}, {206, 0, 0, 5, 150, pl_top3, 1, 2}, {206, 0, 0, 5, 150, pl_top13, 0, 0},
        {156, 0, 0, 5, 150, NULL, 1, 2}, {156, 0, 0, 5, 150, pl_top1, 0, 0}, {108, 0, 0, 5, 150, NULL, 1, 2}, {108, 0, 0, 5, 150, pl_top6, 0, 0}, {109, 0, 7, 0, 150, pl_is_ghost, 1, 2}, {109, 0, 7, 0, 150, pl_cursed, 0, 0},
        {25, 0, 0, 5, 150, NULL, 1, 2}, {65, 0, 0, 5, 150, NULL, 1, 2}, {65, 0, 0, 5, 150, pl_walls, 0, 0}, {35, 0, 0, 5, 150, NULL, 1, 2}, {35, 0, 0, 5, 150, pl_walls, 0, 0}, {47, 0, 0, 5, 150, NULL, 1, 2}, {47, 0, 0, 5, 150, pl_pumped, 0, 0},
        {201, 0, 0, 5, 150, NULL, 1, 2}, {201, 0, 0, 5, 150, pl_muddy, 0, 0}, {112, 0, 0, 7, 150, NULL, 1, 2}, {112, 0, 0, 7, 150, pl_laid, 0, 0}, {114, 0, 0, 5, 150, NULL, 1, 2}, {114, 0, 0, 5, 150, pl_sung, 0, 0}, {142, 0, 0, 5, 150, NULL, 1, 2}, {142, 0, 0, 5, 150, pl_half, 0, 0},
        {160, 0, 0, 5, 150, NULL, 1, 2}, {160, 0, 0, 5, 150, pl_stock3, 0, 0}, {162, 0, 0, 5, 150, NULL, 0, 0}, {162, 0, 0, 5, 150, pl_hurt, 0, 0}, {162, 0, 0, 5, 150, pl_stock1, 0, 0}, {162, 0, 0, 5, 150, pl_stock_hurt, 1, 2}, {193, 0, 0, 5, 150, pl_sick, 1, 2}, {193, 0, 0, 5, 150, NULL, 0, 0},
        {102, 0, 0, 5, 150, NULL, 1, 2}, {192, 0, 0, 5, 150, NULL, 1, 2}, {192, 0, 0, 5, 150, pl_sealing, 0, 0}, {179, 0, 0, 5, 150, NULL, 1, 2}, {179, 0, 0, 5, 150, pl_wished, 0, 0}, {174, 0, 0, 5, 150, NULL, 1, 2}, {181, 0, 0, 5, 150, NULL, 1, 2}, {181, 0, 0, 5, 150, pl_rooted, 0, 0},
        {127, 0, 0, 5, 150, NULL, 0, 0}, {98, 0, 0, 5, 150, NULL, 1, 2}, {194, 0, 0, 5, 150, NULL, 1, 2}, {93, 0, 0, 5, 150, NULL, 0, 0}, {124, 0, 0, 5, 150, NULL, 1, 2}, {124, 0, 0, 5, 150, pl_own_veil, 0, 0}, {46, 0, 0, 5, 150, NULL, 1, 2}, {46, 0, 0, 5, 150, pl_own_veil, 0, 0},
        {32, 0, 0, 5, 150, pl_hurt, 1, 2}, {32, 0, 0, 5, 150, NULL, 0, 0}, {136, 0, 0, 5, 150, NULL, 1, 2}, {136, 0, 0, 5, 150, pl_rain, 0, 0}, {137, 0, 0, 5, 150, pl_rain, 1, 2}, {37, 0, 0, 5, 150, pl_hurt, 1, 2}, {37, 0, 0, 5, 150, NULL, 0, 0}, {37, 0, 0, 5, 150, pl_hurt_awake, 0, 0}, {37, 0, 0, 5, 150, pl_noisy, 0, 0},
        {111, 0, 0, 5, 150, NULL, 1, 2}, {172, 0, 0, 5, 150, NULL, 1, 2}, {85, 0, 0, 5, 150, NULL, 1, 2}, {153, 0, 0, 5, 150, NULL, 1, 2}, {26, 0, 0, 1, 150, NULL, 1, 2}, {176, 0, 0, 1, 150, NULL, 1, 1},
        {183, 0, 0, 1, 150, NULL, 1, 2}, {183, 0, 0, 1, 150, pl_late, 0, 0}, {195, 0, 0, 1, 150, NULL, 1, 2}, {195, 0, 0, 1, 150, pl_late, 0, 0},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) for (uint32_t k = 0; k < 3; ++k) {
        typed_row(me, cases[i].effect, cases[i].power, cases[i].type, cases[i].range, 0); rows[me * 56 + 7] = cases[i].range == 0; rows[me * 56 + 8] = rows[me * 56 + 9] = rows[me * 56 + 16] = 0;
        pr_turn(b, spread(k) + 9301, me, 2, 0, cases[i].foe, cases[i].more);
        const int at = event_at(b, C3_GB_EVENT_MOVE, 0, 0); if (at < 0) fprintf(stderr, "case %u: effect %u: %s / %s\n", i, cases[i].effect, b->events[0].text, b->events[1].text);
        CHECK(at >= 0); const C3GeneralEvent *e = &b->events[at];
        if (e->play_by != cases[i].by || (e->play_by && e->play_at != cases[i].at)) fprintf(stderr, "case %u: effect %u plays %u at %u, not %u at %u (%s / %s)\n", i, cases[i].effect, e->play_by, e->play_at, cases[i].by, cases[i].at, e->text, e[1].text);
        CHECK(e->play_by == cases[i].by && e->play_at == cases[i].at && e->play_move == (cases[i].by ? me : 0) && !e->special);
    }
    /* A Curse on its own user: special 0x2D in its place, but not once all three stages are spent. */
    typed_row(me, 109, 0, 7, 0, 0);
    for (unsigned way = 0; way < 2; ++way) { pr_turn(b, 9302, me, 2, 0, 150, way ? pl_cursed_out : NULL); const C3GeneralEvent *e = &b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)]; CHECK(!e->play_by && e->special == (way ? 0 : 0x2D)); }
    /* Teleport has none; Soundproof; Baton Pass with someone to take over. */
    typed_row(100, 153, 0, 0, 5, 0); pr_turn(b, 9303, 100, 2, 0, 150, NULL); CHECK(!b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)].play_by);
    typed_row(173, 92, 40, 1, 0, 0); pr_turn(b, 9303, 173, 2, 0, 150, pl_asleep); { const C3GeneralEvent *e = &b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)]; CHECK(e->play_by == 1 && e->play_at == 2); }   /* Snore, asleep */
    typed_row(me, 0, 40, 1, 0, 0); rows[me * 56 + 16] = 1; pr_turn(b, 9304, me, 2, 0, 150, pl_quiet); CHECK(count_text(b, "blocks", -1) == 1 && !b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)].play_by); rows[me * 56 + 16] = 0;
    { const unsigned sp[4] = {90, 1, 2, 3}; const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}}; typed_row(me, 127, 0, 0, 5, 0);
      setup(b, 9305, sp, 3); foes_use(b, 150); lead(b)->moves[0] = me; partner(b)->moves[1] = 150; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(b->active[0][0] == 2 && b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)].play_by == 1); }
    {   /* By the roll: a miss, a one-hit KO, Present. */
        unsigned seen[3][2] = {{0}};
        for (unsigned way = 0; way < 3; ++way) for (uint32_t k = 0; k < 40; ++k) {
            static const uint16_t effect[3] = {0, 38, 122}; typed_row(me, effect[way], way == 1 ? 1 : 40, 1, 0, way == 2 ? 0 : 50);
            pr_turn(b, spread(k), me, 2, 0, 150, NULL); const C3GeneralEvent *e = &b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)];
            const int none = count_text(b, way == 2 ? "HP is full" : "missed", -1) > 0; CHECK(e->play_by == !none); ++seen[way][none];
        }
        for (unsigned way = 0; way < 3; ++way) CHECK(seen[way][0] && seen[way][1]);
        typed_row(me, 122, 40, 1, 0, 0); unsigned fed = 0;   /* and the heal, of a Ghost too */
        for (uint32_t k = 0; k < 40; ++k) { pr_turn(b, spread(k), me, 2, 0, 150, pl_ghost); mark(b)->hp = 500; const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error));
            const int healed = count_text(b, "regained health!", -1) > 0; fed += healed; CHECK(b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)].play_by == healed); }
        CHECK(fed && fed < 40);
    }
    {   /* Called moves: Metronome, Assist and Sleep Talk have their own first,
         * Nature Power and Mirror Move none; what they call is asked by itself. */
        static const struct { uint16_t effect, id; Prep more; uint8_t own; } calls[] = {{83, 354, NULL, 1}, {180, 354, pr_pool_all, 1}, {97, 214, pr_dreams, 1}, {9, 354, pl_mirrors, 0}, {173, 354, NULL, 0}};
        pr_called = both; ms_lists(12, &both, 1); ms_lists(14, &both, 1); ms_lists(15, &both, 1);
        for (unsigned i = 0; i < 5; ++i) {
            const uint16_t id = calls[i].id; typed_row(id, calls[i].effect, 0, 0, 1, 0); pr_turn(b, 9306, id, 2, 0, 150, calls[i].more);
            const int own = event_at(b, C3_GB_EVENT_MOVE, 0, 0), next = event_at(b, C3_GB_EVENT_MOVE, 0, (unsigned)own + 1); if (own < 0 || next <= own) fprintf(stderr, "case call %u: %s / %s\n", i, b->events[0].text, b->events[1].text);
            CHECK(own >= 0 && next > own);
            const C3GeneralEvent *e = &b->events[own], *n = &b->events[next];
            CHECK(e->move == id && e->play_by == calls[i].own && e->play_move == (calls[i].own ? id : 0) && n->move != id);
            CHECK(n->play_by == (hp_lost(b, 2) || hp_lost(b, 3)) && (!n->play_by || n->play_move == n->move));
        }
        typed_row(me, 83, 0, 0, 1, 0); pr_turn(b, 9307, me, 2, 0, 150, pl_both_hidden);   /* it misses */
        const int own = event_at(b, C3_GB_EVENT_MOVE, 0, 0), next = event_at(b, C3_GB_EVENT_MOVE, 0, (unsigned)own + 1); CHECK(next > own && b->events[own].play_by == 1 && !b->events[next].play_by);
        {   /* Rest, called in its sleep. */
            const uint16_t rest = me; pr_called = rest; typed_row(214, 97, 0, 0, 1, 0); typed_row(rest, 37, 0, 0, 5, 0); ms_lists(15, &rest, 1); pr_turn(b, 9308, 214, 2, 0, 150, pr_dreams);
            const int own = event_at(b, C3_GB_EVENT_MOVE, 0, 0), next = event_at(b, C3_GB_EVENT_MOVE, 0, (unsigned)own + 1);
            if (next <= own) for (uint32_t i = 0; i < b->event_count; ++i) fprintf(stderr, "case rest: %s\n", b->events[i].text);
            CHECK(next > own && b->events[own].play_by == 1 && b->events[next].move == rest && !b->events[next].play_by && count_text(b, "is already asleep!", 0) == 1);
        }
        typed_row(me, 97, 0, 0, 1, 0); pr_turn(b, 9308, me, 2, 0, 150, NULL); CHECK(count_text(b, "it failed", 0) == 1 && !b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)].play_by);
    }
    {   /* Snatch and Magic Coat: from the one who took it, with that line. */
        typed_row(289, 195, 0, 17, 1, 0); rows[289 * 56] = 4; typed_row(277, 183, 0, 14, 1, 0); rows[277 * 56] = 4; typed_row(14, 50, 0, 0, 5, 0); typed_row(92, 33, 0, 3, 0, 0); rows[14 * 56 + 9] = 1; rows[92 * 56 + 8] = 1;
        for (unsigned way = 0; way < 2; ++way) {
            pr_turn(b, 9309, way ? 92 : 14, 2, 0, way ? 277 : 289, NULL); const int own = event_at(b, C3_GB_EVENT_MOVE, 0, 0); unsigned n = 0; CHECK(own >= 0 && !b->events[own].play_by);
            for (uint32_t i = (uint32_t)own + 1; i < b->event_count; ++i) if (b->events[i].play_by && b->events[i].kind != C3_GB_EVENT_MOVE) {
                const C3GeneralEvent *e = &b->events[i]; ++n; CHECK(strstr(e->text, way ? "bounced back" : "SNATCHED") && e->play_move == (way ? 92 : 14));
                if (way) CHECK(e->play_by == 3 && e->play_at == 0); else CHECK(e->play_by == e->actor + 1 && e->play_by >= 3 && ab_mon(b, e->actor)->stages[0] == 2);
            }
            CHECK(n == 1);
        }
        rows[14 * 56 + 9] = rows[92 * 56 + 8] = 0;
    }
    {   /* Pursuit at a Pokemon that leaves. */
        typed_row(228, 128, 40, 17, 0, 100);
        for (unsigned way = 0; way < 2; ++way) { chase_setup(b, 9310); hero_at(b, 0)->types[0] = hero_at(b, 0)->types[1] = way ? 7 : 0; chase_turn(b, go2, stay, chase0, rest_foe);
            const C3GeneralEvent *e = &b->events[event_at(b, C3_GB_EVENT_MOVE, 2, 0)]; CHECK(e->move == 228 && e->play_by == (way ? 0 : 3) && (way || e->play_at == 0)); }
    }
    memcpy(chart + 1 * 44 + 8 + 14, keep, 2); memcpy(chart + 17 * 44 + 8 + 14, dark, 2);
}

/* The target's half (kind 2, fightWazaWzxTypeFuncNormal and its like): where
 * it plays, one for each target and each strike; and the charge form. */
PL(at_one, mark(b)->hp = 1) PL(watery, mark(b)->types[0] = mark(b)->types[1] = 11; b->info.critical = 1) PL(leafy, mark(b)->types[0] = mark(b)->types[1] = 12; b->info.critical = 1)
static void check_parts(C3GeneralBattle *b)
{
    uint8_t *rows = pack.bytes + 128; const uint16_t me = 354;
    typed_row(150, 85, 0, 0, 5, 0); typed_row(182, 111, 0, 0, 5, 0); rows[182 * 56] = 3; typed_row(203, 116, 0, 0, 5, 0); rows[203 * 56] = 3; rows[150 * 56 + 13] = 1;
    /* at: the targets in order, one digit each; line: what it plays before
     * (NULL: that target's HP bar). */
    static const struct { uint16_t effect; uint8_t power, range; uint16_t foe; Prep more; const char *at, *line; } cases[] = {
        {0, 40, 0, 150, NULL, "2", NULL}, {0, 40, 0, 150, pl_hidden, "", NULL}, {0, 40, 0, 182, NULL, "", NULL}, {0, 40, 4, 150, NULL, "23", NULL}, {0, 40, 4, 150, pl_hidden, "3", NULL},
        {126, 1, 6, 150, NULL, "231", NULL}, {7, 40, 6, 150, NULL, "231", NULL}, {7, 40, 6, 150, pl_all_hidden, "", NULL}, {7, 40, 6, 150, pl_damp, "", NULL},
        {44, 10, 0, 150, NULL, "22", NULL}, {104, 10, 0, 150, NULL, "222", NULL}, {101, 90, 0, 150, pl_at_one, "2", NULL}, {0, 200, 0, 203, pl_at_one, "2", NULL},
        {186, 40, 0, 150, NULL, "2", NULL}, {186, 40, 0, 150, pl_their_wall, "2", "wall shattered"},
        {67, 0, 0, 150, NULL, "2", "paralyzed"}, {67, 0, 0, 150, pl_poisoned, "", NULL}, {1, 0, 0, 150, NULL, "2", "asleep"}, {66, 0, 0, 150, NULL, "2", "poisoned"}, {167, 0, 0, 150, NULL, "2", "burn"}, {49, 0, 0, 150, NULL, "2", "became confused"},
        {18, 0, 0, 150, NULL, "2", "fell"}, {18, 0, 4, 150, NULL, "23", "fell"}, {18, 0, 4, 150, pl_low0, "3", "fell"}, {18, 0, 0, 150, pl_low0, "", NULL}, {205, 0, 0, 150, NULL, "2", "ATTACK"}, {205, 0, 0, 150, pl_low0, "2", "ATTACK"},
        {118, 0, 0, 150, NULL, "2", "rose"}, {118, 0, 0, 150, pl_dizzy, "2", "rose"}, {118, 0, 0, 150, pl_proud, "2", "became confused"},
        {199, 0, 6, 150, NULL, "213", "became confused"}, {199, 0, 6, 150, pl_dizzy, "13", "became confused"}, {199, 0, 6, 150, pl_all_dizzy, "", NULL},
        {91, 0, 0, 150, NULL, "2", NULL}, {82, 0, 0, 150, pl_did, "2", "learned"}, {82, 0, 0, 150, NULL, "", NULL}, {109, 0, 0, 150, pl_is_ghost, "2", "laid a CURSE"}, {109, 0, 0, 150, pl_cursed, "", NULL},
        {84, 0, 0, 150, NULL, "2", "was seeded"}, {84, 0, 0, 150, pl_seeded, "", NULL}, {28, 0, 0, 150, pl_bench, "2", " used "}, {28, 0, 0, 150, NULL, "", NULL}, {94, 0, 0, 150, NULL, "2", "took aim"}, {187, 0, 0, 150, NULL, "2", "drowsy"},
        {148, 40, 0, 150, NULL, "", NULL}, {10, 0, 5, 150, NULL, "", NULL}, {26, 0, 1, 150, NULL, "", NULL}, {168, 0, 0, 150, NULL, "", NULL},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) for (uint32_t k = 0; k < 3; ++k) {
        typed_row(me, cases[i].effect, cases[i].power, 0, cases[i].range, 0); rows[me * 56 + 7] = cases[i].range == 0; rows[me * 56 + 8] = rows[me * 56 + 9] = rows[me * 56 + 16] = 0;
        pr_turn(b, spread(k) + 9401, me, 2, 0, cases[i].foe, cases[i].more);
        char at[9] = ""; unsigned n = 0, right = 1;
        for (uint32_t e = 0; e < b->event_count && n < 8; ++e) { const C3GeneralEvent *v = &b->events[e]; if (v->part_move != me) continue;
            at[n++] = (char)('0' + v->part_at); at[n] = 0;
            right &= v->part_by == 1 && (cases[i].line ? strstr(v->text, cases[i].line) != NULL : v->kind == C3_GB_EVENT_HP && v->actor == v->part_at); }
        if (strcmp(at, cases[i].at) || !right) { fprintf(stderr, "case part %u: effect %u plays at \"%s\", not \"%s\"%s\n", i, cases[i].effect, at, cases[i].at, right ? "" : ", elsewhere"); for (uint32_t e = 0; e < b->event_count; ++e) fprintf(stderr, "case   %u part %u at %u: %s\n", b->events[e].kind, b->events[e].part_by, b->events[e].part_at, b->events[e].text); }
        CHECK(!strcmp(at, cases[i].at) && right);
        CHECK(!b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)].play_charge == (cases[i].effect != 26));
    }
    for (uint32_t k = 0; k < 8; ++k) {   /* Fury Attack: as many as its strikes; Beat Up: with each one's line */
        unsigned bars = 0, halves = 0, lines = 0;
        typed_row(me, 29, 10, 0, 0, 0); pr_turn(b, spread(k), me, 2, 0, 150, NULL);
        for (uint32_t e = 0; e < b->event_count; ++e) { bars += b->events[e].kind == C3_GB_EVENT_HP && b->events[e].actor == 2; halves += b->events[e].part_move == me; }
        CHECK(bars >= 2 && halves == bars);
        typed_row(me, 154, 10, 0, 0, 0); pr_turn(b, spread(k), me, 2, 0, 150, NULL); halves = 0;
        for (uint32_t e = 0; e < b->event_count; ++e) { const int line = strstr(b->events[e].text, "'s attack!") != NULL; lines += line; halves += b->events[e].part_move == me; CHECK((b->events[e].part_move == me) == line); }
        CHECK(lines == 2 && halves == 2);
    }
    {   /* Present: before the bar, whichever way it goes. */
        unsigned fed = 0; typed_row(me, 122, 40, 0, 0, 0);
        for (uint32_t k = 0; k < 40; ++k) { setup(b, spread(k), (const unsigned[4]){90, 1, 2, 3}, 2); foes_use(b, 150); lead(b)->moves[0] = me; partner(b)->moves[0] = 150; mark(b)->hp = 500;
            const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error)); unsigned halves = 0;
            for (uint32_t e = 0; e < b->event_count; ++e) if (b->events[e].part_move == me) { ++halves; CHECK(b->events[e].kind == C3_GB_EVENT_HP && b->events[e].actor == 2 && b->events[e].part_at == 2); }
            CHECK(halves == 1); fed += mark(b)->hp > 500; }
        CHECK(fed && fed < 40);
    }
    /* Scary Face has a half that its wrapper never plays. */
    typed_row(184, 60, 0, 0, 0, 0); pr_turn(b, 9402, 184, 2, 0, 150, NULL);
    CHECK(b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)].play_by == 1); for (uint32_t e = 0; e < b->event_count; ++e) CHECK(!b->events[e].part_by);
    {   /* Solar Beam: the charge form with no target's half, then both. */
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        for (unsigned way = 0; way < 2; ++way) {
            typed_row(me, 151, 40, 0, 0, 0); pr_turn(b, 9403, me, 2, 0, 150, NULL);
            const C3GeneralEvent *e = &b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)]; CHECK(e->play_by == 1 && e->play_charge == 1 && lead(b)->charge);
            for (uint32_t k = 0; k < b->event_count; ++k) CHECK(!b->events[k].part_by && !b->events[k].hidden);
            if (way) mark(b)->vanish = 1;   /* and a strike that misses plays nothing */
            CHECK(c3_general_battle_turn(b, &pack, c, error)); e = &b->events[event_at(b, C3_GB_EVENT_MOVE, 0, 0)]; unsigned halves = 0;
            for (uint32_t k = 0; k < b->event_count; ++k) halves += b->events[k].part_move == me;
            CHECK(e->play_by == !way && !e->play_charge && halves == !way);
        }
        /* Future Sight lands two turns later: before its line, from its user. */
        typed_row(me, 148, 40, 0, 0, 0); pr_turn(b, 9404, me, 2, 0, 150, NULL); lead(b)->moves[0] = 150; unsigned halves = 0, when = 0;
        for (unsigned t = 1; t < 4; ++t) { CHECK(c3_general_battle_turn(b, &pack, c, error));
            for (uint32_t k = 0; k < b->event_count; ++k) if (b->events[k].part_by) { ++halves; when = t; CHECK(b->events[k].part_by == 1 && b->events[k].part_at == 2 && b->events[k].part_move == me && strstr(b->events[k].text, " took\n")); } }
        CHECK(halves == 1 && when == 2);
        /* One that misses as it lands: its lines alone. */
        unsigned out[2] = {0};
        for (uint32_t k = 0; k < 40; ++k) { typed_row(me, 148, 40, 0, 0, 50); pr_turn(b, spread(k), me, 2, 0, 150, NULL); lead(b)->moves[0] = 150; b->future[2] = 1; CHECK(c3_general_battle_turn(b, &pack, c, error));
            const int failed = count_text(b, "it failed", 2) > 0; unsigned n = 0; for (uint32_t e = 0; e < b->event_count; ++e) n += b->events[e].part_by != 0; CHECK(count_text(b, " took\n", 2) == 1 && n == !failed); ++out[failed]; }
        CHECK(out[0] && out[1]);
    }
    {   /* Fly (155): out of sight from the event that names it, through the turn
         * and up to the strike's own; then back. Asleep, it is back at once. */
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}}; static C3GeneralBattle m;
        for (unsigned way = 0; way < 3; ++way) {
            typed_row(19, 155, 40, 0, 0, 0); pr_turn(b, 9406, 19, 2, 0, 150, NULL); CHECK(lead(b)->vanish == 1); const int up = event_at(b, C3_GB_EVENT_MOVE, 0, 0);
            for (uint32_t k = 0; k < b->event_count; ++k) CHECK(b->events[k].hidden == ((int)k >= up));
            c3_general_battle_mirror(b, &m); for (uint32_t k = 0; k < b->event_count; ++k) CHECK(m.events[k].hidden == ((int)k >= up ? 4 : 0));
            if (way == 1) mark(b)->protect = 0, mark(b)->vanish = 1, mark(b)->charge = 0;
            if (way == 2) { lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 4; }
            CHECK(c3_general_battle_turn(b, &pack, c, error)); const int down = event_at(b, C3_GB_EVENT_MOVE, 0, 0); CHECK((down < 0) == (way == 2) && !lead(b)->vanish);
            if (way < 2) CHECK(b->events[down].hidden & 1 && !(b->events[down + 1].hidden & 1) && b->events[down].play_by == !way);
            if (way == 2) { const int z = count_text(b, "asleep", 0); CHECK(z == 1); for (uint32_t k = 0; k < b->event_count; ++k) if (strstr(b->events[k].text, "asleep")) CHECK(!(b->events[k].hidden & 1)); }
        }
    }
    {   /* Pursuit at one that leaves; and the other console's view of it all. */
        static C3GeneralBattle m; unsigned halves = 0;
        typed_row(228, 128, 40, 17, 0, 100); chase_setup(b, 9310); chase_turn(b, go2, stay, chase0, rest_foe);
        c3_general_battle_mirror(b, &m); CHECK(m.event_count == b->event_count);
        for (uint32_t e = 0; e < b->event_count; ++e) { const C3GeneralEvent *v = &b->events[e], *w = &m.events[e];
            if (v->part_by) { ++halves; CHECK(v->part_by == 3 && v->part_at == 0 && v->part_move == 228 && v->kind == C3_GB_EVENT_HP && w->part_by == 1 && w->part_at == 2 && w->part_move == 228); } else CHECK(!w->part_by && !w->part_at);
            if (v->play_by) CHECK(w->play_by == ((v->play_by - 1) ^ 2) + 1 && w->play_at == (v->play_at ^ 2) && w->play_move == v->play_move); else CHECK(!w->play_by && !w->play_at); }
        CHECK(halves == 1);
    }
    /* A strike's own lines, of a move and of Pursuit: check_log looks at how
     * they are told; here, that each of them comes up. */
    for (unsigned way = 0; way < 2; ++way) {
        unsigned critical = 0, strong = 0, weak = 0;
        uint8_t *chart = pack.bytes + pack.types_at + (way ? 17 : 10) * 44 + 8, keep[36]; memcpy(keep, chart, sizeof keep);
        chart[2 * (way ? 7 : 12)] = chart[2 * (way ? 1 : 11)] = 0; chart[2 * (way ? 7 : 12) + 1] = 0x41; chart[2 * (way ? 1 : 11) + 1] = 0x42;
        for (uint32_t k = 0; k < 120; ++k) {
            const uint8_t mine = k % 2 ? 1 : 7;   /* DARK at FIGHT, at GHOST */
            if (way) { typed_row(228, 128, 40, 17, 0, 100); chase_setup(b, spread(k)); b->info.critical = 1; for (unsigned i = 0; i < 3; ++i) { hero_at(b, i)->ability = 0; hero_at(b, i)->types[0] = hero_at(b, i)->types[1] = mine; } chase_turn(b, go2, stay, chase0, rest_foe); check_log(b, &pack); }
            else { typed_row(me, 0, 40, 10, 0, 0); typed_row(150, 85, 0, 0, 5, 0); pr_turn(b, spread(k), me, 2, 0, 150, k % 2 ? pl_watery : pl_leafy); }
            for (uint32_t e = 0; e < b->event_count; ++e) { critical += !strcmp(b->events[e].text, "A critical hit!"); strong += !strcmp(b->events[e].text, "It's super effective!"); weak += !strcmp(b->events[e].text, "It's not very effective..."); }
        }
        if (!critical || !strong || !weak) fprintf(stderr, "case lines %u: %u critical, %u strong, %u weak\n", way, critical, strong, weak);
        CHECK(critical && strong && weak); memcpy(chart, keep, sizeof keep);
    }
}

/* Shadow Tag, Arena Trap and Magnet Pull
 * (fightFloorCheckFightActionFightOutPokemonIrekaeSelect). */
static void check_kept_in(C3GeneralBattle *b)
{
    enum { TAG = 0x17, ARENA = 0x47, MAGNET = 0x2A };
    static const struct { uint8_t pos, holder, ability, type, own, kept; } cases[] = {
        {0, 2, TAG, 0, 0, 2}, {0, 3, TAG, 0, 0, 2}, {0, 1, TAG, 0, 0, 0}, {0, 0, TAG, 0, TAG, 0}, {0, 2, TAG, 0, TAG, 2}, {0, 2, TAG, 2, 0x1A, 2}, {2, 0, TAG, 0, 0, 2}, {2, 3, TAG, 0, 0, 0}, {1, 2, TAG, 0, 0, 2},
        {0, 2, ARENA, 0, 0, 2}, {0, 3, ARENA, 8, 0, 2}, {0, 1, ARENA, 0, 0, 0}, {0, 2, ARENA, 2, 0, 0}, {0, 2, ARENA, 0, 0x1A, 0}, {0, 2, ARENA, 4, 0, 2}, {3, 1, ARENA, 0, 0, 2},
        {0, 2, MAGNET, 8, 0, 2}, {0, 1, MAGNET, 8, 0, 2}, {0, 0, MAGNET, 8, MAGNET, 0}, {0, 2, MAGNET, 0, 0, 0}, {0, 2, MAGNET, 8, 0x1A, 2}, {2, 3, MAGNET, 8, 0, 2}, {0, 2, 0x16, 8, 0, 0},
    };
    char text[96]; static const unsigned sp[4] = {90, 1, 2, 3};
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) for (unsigned slot = 0; slot < 2; ++slot) for (unsigned down = 0; down < 2; ++down) {
        setup(b, 9500 + i, sp, 3); p_reserves(b); foes_use(b, 150); b->party_count[1] = 3;
        for (unsigned s = 0; s < 2; ++s) for (unsigned k = 0; k < b->party_count[s]; ++k) { b->party[s][k].ability = 0; b->party[s][k].types[0] = b->party[s][k].types[1] = 0; }
        const unsigned pos = cases[i].pos, by = cases[i].holder; C3GeneralMon *m = ab_mon(b, pos), *o = ab_mon(b, by);
        m->ability = cases[i].own; m->types[slot] = cases[i].type; o->ability = cases[i].ability; if (down && by != pos) o->hp = 0;
        const unsigned want = down && by != pos ? 0 : cases[i].kept;
        const C3GeneralCommand go = {1, 2, 0}; const uint32_t before = c3_general_battle_hash(b);
        const int kept = c3_general_battle_switch_refusal(b, pos, text, sizeof text);
        if ((unsigned)kept != want) fprintf(stderr, "case kept %u slot %u down %u: %d, not %u\n", i, slot, down, kept, want);
        CHECK((unsigned)kept == want && c3_general_battle_trapped(b, pos) == kept && c3_general_battle_command_valid(b, &pack, pos, go) == !kept);
        CHECK(kept ? strstr(text, "\nprevents ") && strstr(text, " from\nswitching out!") : !text[0]);
        CHECK(c3_general_battle_hash(b) == before);
        m->hp = 0; CHECK(!c3_general_battle_switch_refusal(b, pos, text, sizeof text) && !text[0]);
    }
    /* The words, and which is named: what holds it itself first, then Shadow
     * Tag, Arena Trap and Magnet Pull, the first of each in slot order. */
    setup(b, 9550, sp, 3); for (unsigned q = 0; q < 4; ++q) ab_mon(b, q)->ability = 0;
    snprintf(mark(b)->name, sizeof mark(b)->name, "ONE"); snprintf(other_foe(b)->name, sizeof other_foe(b)->name, "TWO"); snprintf(partner(b)->name, sizeof partner(b)->name, "PAL"); snprintf(lead(b)->name, sizeof lead(b)->name, "ME");
    lead(b)->types[0] = 8; partner(b)->ability = MAGNET;
    CHECK(c3_general_battle_switch_refusal(b, 0, text, sizeof text) == 2 && !strcmp(text, "PAL's Magnet Pull\nprevents ME from\nswitching out!"));
    other_foe(b)->ability = MAGNET; CHECK(c3_general_battle_switch_refusal(b, 0, text, sizeof text) == 2 && !strncmp(text, "PAL's Magnet Pull\n", 18));
    mark(b)->ability = MAGNET; CHECK(c3_general_battle_switch_refusal(b, 0, text, sizeof text) == 2 && !strncmp(text, "Foe ONE's Magnet Pull\n", 22));
    other_foe(b)->ability = ARENA; CHECK(c3_general_battle_switch_refusal(b, 0, text, sizeof text) == 2 && !strncmp(text, "Foe TWO's Arena Trap\n", 21));
    mark(b)->ability = ARENA; other_foe(b)->ability = TAG; CHECK(c3_general_battle_switch_refusal(b, 0, text, sizeof text) == 2 && !strncmp(text, "Foe TWO's Shadow Tag\n", 21));
    mark(b)->ability = TAG; CHECK(c3_general_battle_switch_refusal(b, 0, text, sizeof text) == 2 && !strncmp(text, "Foe ONE's Shadow Tag\n", 21));
    lead(b)->rooted = 1; CHECK(c3_general_battle_switch_refusal(b, 0, text, sizeof text) == 1 && !strcmp(text, "ME can't be switched out!"));
    CHECK(c3_general_battle_switch_refusal(b, 0, NULL, 0) == 1 && !c3_general_battle_switch_refusal(b, 4, text, sizeof text) && !text[0]);
    /* Baton Pass and Roar take no notice, nor does a fainted one's place. */
    typed_row(150, 85, 0, 0, 5, 0); typed_row(226, 127, 0, 0, 5, 0); typed_row(18, 28, 0, 0, 0, 0);
    for (unsigned way = 0, seed = 9560; way < 3; ++way) {
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
    again:
        setup(b, seed, sp, 3); p_reserves(b); foes_use(b, 150); partner(b)->moves[1] = 150; for (unsigned q = 0; q < 4; ++q) ab_mon(b, q)->ability = TAG;
        const unsigned was = b->active[0][0]; lead(b)->moves[0] = way ? 150 : 226;
        if (way == 1) { mark(b)->moves[0] = mark(b)->moves[1] = mark(b)->moves[2] = mark(b)->moves[3] = 18; other_foe(b)->ability = 0; }
        if (way == 2) { lead(b)->hp = 1; lead(b)->status = C3_GB_BURN; }
        CHECK(c3_general_battle_trapped(b, 0) == 2 && c3_general_battle_turn(b, &pack, c, error)); if (way == 1 && b->active[0][0] == was && ++seed < 9600) goto again;   /* the partner was dragged */
        CHECK(b->active[0][0] != was && lead(b)->hp);
    }
}

static void check_faint_now(C3GeneralBattle *b);
/* Truant (status 0xF9, canceller case 3) and the recharge below it (case 4). */
static void tr_go(C3GeneralBattle *b)
{
    const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
    CHECK(c3_general_battle_turn(b, &pack, c, error)); check_log(b, &pack);
}
static void tr_set(C3GeneralBattle *b, uint32_t seed, uint16_t move)
{
    static const unsigned sp[4] = {90, 1, 2, 3};
    setup(b, seed, sp, 3); p_reserves(b); foes_use(b, 150);
    for (unsigned s = 0; s < 2; ++s) for (unsigned i = 0; i < b->party_count[s]; ++i) { b->party[s][i].ability = 0; b->party[s][i].hidden = 0; if (!s) { b->party[s][i].moves[0] = move; b->party[s][i].moves[1] = 150; } }
}
/* Replacements in the middle of a turn (round 116: fn_8022FE80 and the end of
 * every action's script). Speeds: hero 90 and 1, foes 2 and 3, so the acting
 * order is 0, 3, 2, 1. */
static unsigned tr_used(const C3GeneralBattle *b, unsigned pos);
static int fn_before(const C3GeneralBattle *b, int first, int second) { (void)b; return first >= 0 && second > first; }
static void check_faint_now(C3GeneralBattle *b)
{
    static C3GeneralBattle a; const uint8_t pick[2] = {2, 2}; const C3GeneralCommand both[2] = {{0, 0, 2}, {0, 0, 2}};
    typed_row(33, 0, 40, 0, 0, 0); typed_row(150, 85, 0, 0, 5, 0); typed_row(182, 111, 0, 0, 5, 0); typed_row(153, 7, 200, 0, 6, 0); typed_row(248, 148, 80, 0, 0, 0); typed_row(195, 114, 0, 0, 5, 0);
    {   /* A foe felled by the first: experience, the next one out, and the
         * second hero's blow is for the newcomer, which does not act. */
        tr_set(b, 11600, 33); CHECK(b->party_count[1] >= 3); C3GeneralMon *gone = mark(b); gone->hp = 1; partner(b)->moves[0] = 33; partner(b)->stats[1] = 100;
        const unsigned next = 2; const uint32_t paid = b->party[0][0].exp;
        CHECK(c3_general_battle_turn(b, &pack, both, error)); check_log(b, &pack);
        CHECK(!gone->hp && b->active[1][0] == next && mark(b)->hp < 999 && mark(b)->fresh == 1 && !tr_used(b, 2) && tr_used(b, 3) && tr_used(b, 1));
        const int fell = text_at(b, "fainted"), exp = text_at(b, "EXP. Points"), out = text_at(b, "sent out"), foe = event_at(b, C3_GB_EVENT_MOVE, 3, 0), mate = event_at(b, C3_GB_EVENT_MOVE, 1, 0);
        CHECK(fn_before(b, fell, exp) && fn_before(b, exp, out) && fn_before(b, out, foe) && fn_before(b, foe, mate) && b->party[0][0].exp > paid);
        CHECK(b->party[1][next].participated == 3 && count_text(b, "EXP. Points", -1) == 2);   /* one line each */
        tr_go(b); CHECK(tr_used(b, 2) && !mark(b)->fresh);
    }
    {   /* The hero's own: the turn stops there, and goes on after the choice
         * exactly as it does with nobody asked. */
        uint32_t seed = 11620; const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 2}};
        for (unsigned ask = 0; ask < 2; ++ask) { C3GeneralBattle *g = ask ? b : &a;
            do { CHECK(seed < 11900); tr_set(g, seed, 150); foes_use(g, 33); g->choose_replace = (uint8_t)ask; lead(g)->hp = 1; partner(g)->moves[1] = 33;
                CHECK(c3_general_battle_turn(g, &pack, c, error)); check_log(g, &pack);   /* a seed that sends both foes at the lead's place */
            } while (!ask && (g->party[0][0].hp || partner(g)->hp < 999 || lead(g)->hp == 999) && ++seed); }
        CHECK(b->replace_pending == 1 && b->passing == 2 && b->active[0][0] == 0 && !tr_used(b, 1) && b->run.next < 4 && goes_at(b) < 0);
        CHECK(tr_used(b, 3) + tr_used(b, 2) == 1);
        const uint32_t turn = b->turn; CHECK(c3_general_battle_replace(b, &pack, pick, error)); check_log(b, &pack);
        CHECK(!b->passing && !b->replace_pending && b->active[0][0] == 2 && b->turn == turn && tr_used(b, 1) && !tr_used(b, 0) && tr_used(b, 2) && event_at(b, C3_GB_EVENT_SWITCH, 0, 0) == 0);
        CHECK(c3_general_battle_hash(b) == c3_general_battle_hash(&a) && lead(b)->hp < 999);   /* the slower foe hit the newcomer */
    }
    {   /* Paid at once: one that falls later in the turn has its share. */
        tr_set(b, 11602, 33); mark(b)->hp = 1; lead(b)->hp = 1; partner(b)->hp = 0; other_foe(b)->moves[0] = 33; const uint32_t had = b->party[0][0].exp;
        tr_go(b); CHECK(!b->party[0][0].hp && b->party[0][0].exp > had);
    }
    /* A single battle: the send-out ends everyone's turn; a double's does not. */
    for (unsigned one = 0; one < 2; ++one) {
        tr_set(b, 11603, 153); mark(b)->stats[2] = other_foe(b)->stats[2] = 60000; foes_use(b, 33); if (one) b->active_count = 1; else partner(b)->hp = 60000, partner(b)->max_hp = 60000;
        tr_go(b); CHECK(!b->party[0][0].hp && b->active[0][0] == (one ? 1 : 2) && mark(b)->hp && b->outcome == C3_GB_RUNNING && tr_used(b, 2) == !one && (one || tr_used(b, 3)));
        if (one) { CHECK(lead(b)->hp == 999); lead(b)->moves[0] = 33; tr_go(b); CHECK(tr_used(b, 0) && tr_used(b, 2)); }
    }
    {   /* The same when it is asked for. */
        tr_set(b, 11604, 153); mark(b)->stats[2] = 60000; foes_use(b, 33); b->active_count = 1; b->choose_replace = 1; tr_go(b); CHECK(b->replace_pending == 1 && !tr_used(b, 2));
        CHECK(c3_general_battle_replace(b, &pack, pick, error) && !tr_used(b, 2) && lead(b)->hp == 999 && !b->replace_pending);
    }
    /* The newcomer has no action left to come: nobody left to act after it. */
    {   tr_set(b, 11605, 33); mark(b)->hp = 1; partner(b)->moves[1] = 182; tr_go(b); CHECK(b->active[1][0] == 2 && count_text(b, "But it failed!", 1) == 1); }
    /* In for the turn's end when it fell before it, and for what follows the
     * first check when it fell in it: a sandstorm, Speed Boost, Future Sight. */
    for (unsigned late = 0; late < 2; ++late) {
        tr_set(b, 11606, late ? 150 : 33); for (unsigned i = 0; i < b->party_count[1]; ++i) b->party[1][i].ability = 3; mark(b)->hp = 1; if (late) mark(b)->status = C3_GB_BURN, mark(b)->types[0] = mark(b)->types[1] = 5;
        b->weather = 3; b->weather_turns = 4; b->future[2] = 1; b->future_by[2] = 0; b->future_move[2] = 248; b->future_damage[2] = 50;
        tr_go(b); CHECK(b->active[1][0] == 2 && !mark(b)->stages[4] && mark(b)->fresh == 1 && count_text(b, "took\n", 2) == 1 && !b->future[2]);
        CHECK(count_text(b, "buffeted by the sandstorm!", 2) == !late && fn_before(b, text_at(b, "sent out"), text_at(b, "took\n")) && mark(b)->hp < (late ? 999u : 999u - 62u));
        tr_go(b); CHECK(mark(b)->stages[4] == 1);
    }
    /* Future Sight fells one: the next is out before the following blow. */
    {   tr_set(b, 11607, 150); for (unsigned q = 0; q < 2; ++q) { b->future[q ? 1 : 2] = 1; b->future_by[q ? 1 : 2] = q ? 2 : 0; b->future_move[q ? 1 : 2] = 248; b->future_damage[q ? 1 : 2] = 50; } mark(b)->hp = 1; partner(b)->hp = 1; b->choose_replace = 1;
        tr_go(b); CHECK(b->replace_pending == 2 && b->passing == 2 && b->run.stage == 1 && fn_before(b, text_at(b, "sent out"), text_at(b, "Foe") >= 0 ? (int)b->event_count : -1) && b->active[1][0] == 2);
        CHECK(count_text(b, "took\n", 2) == 1 && count_text(b, "took\n", 1) == 1); const uint32_t turn = b->turn; const uint8_t fresh = mark(b)->fresh;
        CHECK(c3_general_battle_replace(b, &pack, pick, error) && b->active[0][1] == 2 && b->turn == turn && fresh == 2 && mark(b)->fresh == 1 && count_text(b, "took\n", -1) == 0 && partner(b)->fresh == 1); }
    {   /* Perish Song's: each place is filled before the next count, in speed
         * order (0, 3, 2, 1), the hero asked for each. */
        tr_set(b, 11608, 150); b->party[0][3] = b->party[0][2]; b->party_count[0] = 4; b->choose_replace = 1; lead(b)->perish = partner(b)->perish = mark(b)->perish = 1; for (unsigned q = 0; q < 4; ++q) b->future[q] = 3, b->future_move[q] = 248, b->future_by[q] = (uint8_t)(3 - q); tr_go(b);
        CHECK(b->replace_pending == 1 && b->run.stage == 2 && count_text(b, "PERISH count fell\nto 0", -1) == 1 && mark(b)->hp && partner(b)->hp);
        CHECK(c3_general_battle_replace(b, &pack, pick, error) && b->replace_pending == 2 && b->passing == 2 && b->active[0][0] == 2 && b->active[1][0] == 2 && count_text(b, "PERISH count fell\nto 0", -1) == 2);
        CHECK(fn_before(b, goes_at(b), text_at(b, "PERISH")) && fn_before(b, text_at(b, "PERISH"), text_at(b, "sent out")));
        const uint8_t last[2] = {3, 3}; CHECK(c3_general_battle_replace(b, &pack, last, error) && !b->replace_pending && !b->passing && b->active[0][1] == 3 && lead(b)->fresh == 1);
        for (unsigned q = 0; q < 4; ++q) CHECK(b->future[q] == 2);   /* counted once, however often the end stopped */
    }
    {   /* Decided in the middle: the experience, no send-out, no turn's end. */
        tr_set(b, 11609, 33); for (unsigned i = 1; i < b->party_count[1]; ++i) b->party[1][i].hp = b->party[1][i].participated = 0; mark(b)->hp = 1; partner(b)->status = C3_GB_BURN;
        tr_go(b); CHECK(b->outcome == C3_GB_WON && count_text(b, "EXP. Points", -1) == 2 && count_text(b, "hurt by its burn", -1) == 0 && count_text(b, "You defeated", -1) == 1);
    }
    {   /* On the last turn there is nothing to ask for. */
        tr_set(b, 11610, 150); b->choose_replace = 1; b->turn = C3_GB_MAX_TURNS - 1; lead(b)->hp = 1; lead(b)->status = C3_GB_BURN; tr_go(b); CHECK(b->outcome == C3_GB_DRAW && !b->replace_pending && !b->passing && b->active[0][0] == 2);
    }
    {   /* Baton Pass to one that Spikes fell: the hero is asked for another;
         * that one falls too: asked again, and nobody moves meanwhile. */
        typed_row(226, 127, 0, 0, 5, 0); tr_set(b, 11612, 226); foes_use(b, 33); b->choose_replace = 1; b->spikes[0] = 1; for (unsigned i = 3; i < 5; ++i) b->party[0][i] = b->party[0][2]; b->party_count[0] = 5; b->party[0][2].hp = b->party[0][3].hp = 1;
        tr_go(b); CHECK(b->passing == 1 && b->replace_pending == 1);
        CHECK(c3_general_battle_replace(b, &pack, pick, error) && b->passing == 2 && b->replace_pending == 1 && !b->party[0][2].hp && !tr_used(b, 3) && b->active[0][0] == 2);
        const uint8_t fourth[2] = {3, 3}, fifth[2] = {4, 4}; CHECK(c3_general_battle_replace(b, &pack, fourth, error) && b->passing == 2 && b->replace_pending == 1 && !tr_used(b, 3) && !tr_used(b, 2));
        CHECK(c3_general_battle_replace(b, &pack, fifth, error) && !b->passing && b->active[0][0] == 4 && tr_used(b, 3) && tr_used(b, 2));
    }
    /* The last one falls to them as it comes in: lost there and then in the
     * middle, but the turn's end is played out. */
    for (unsigned late = 0; late < 2; ++late) {
        tr_set(b, 11613, 153); b->choose_replace = 1; b->spikes[0] = 1; b->party[0][2].hp = 1; partner(b)->hp = 1; for (unsigned i = 0; i < 2; ++i) b->party[1][i].stats[2] = 60000, b->party[1][i].moves[0] = 33;
        if (late) { foes_use(b, 150); lead(b)->moves[0] = 150; lead(b)->hp = 1; lead(b)->status = partner(b)->status = C3_GB_BURN; other_foe(b)->perish = 3; }
        tr_go(b); CHECK(b->replace_pending == 1 && b->passing == 2 && b->run.stage == late);
        CHECK(c3_general_battle_replace(b, &pack, pick, error) && b->outcome == C3_GB_LOST && !b->passing && !b->replace_pending && !tr_used(b, 2) && !tr_used(b, 3) && count_text(b, "PERISH count fell\nto 2", 3) == late);
    }
    {   /* Spikes on the way in, in the middle: the next, and the next again. */
        tr_set(b, 11611, 33); b->spikes[1] = 1; mark(b)->hp = 1; b->party[1][2].hp = 1; b->party[1][3] = b->party[1][2]; b->party[1][3].hp = 999; b->party_count[1] = 4; tr_go(b);
        CHECK(b->active[1][0] == 3 && count_text(b, "sent out", -1) == 2 && tr_used(b, 3) && !tr_used(b, 2) && mark(b)->hp == 999 - 124);
    }
}
static unsigned tr_loafs(const C3GeneralBattle *b, int pos) { return count_text(b, " is\nloafing around!", pos); }
static unsigned tr_used(const C3GeneralBattle *b, unsigned pos) { return event_at(b, C3_GB_EVENT_MOVE, pos, 0) >= 0; }
/* Forecast (round 117: fn_8022EC40, script 0x803796D7). */
static void fc_make(C3GeneralMon *m) { m->species = C3_GB_CASTFORM; m->ability = 0x3B; m->types[0] = m->types[1] = 0; }
/* Its two events from `from` on: the old look's special, then the new form
 * with its own and the line. The index of the first, -1 without one. */
static int fc_at(const C3GeneralBattle *b, unsigned pos, unsigned form, unsigned special, unsigned from)
{
    for (uint32_t i = from; i + 1 < b->event_count; ++i) {
        const C3GeneralEvent *e = &b->events[i];
        if (e->special != 0x81 || e->actor != pos) continue;
        CHECK(!e->text[0] && !e->form && e[1].actor == pos && e[1].form == form && e[1].special == special && strstr(e[1].text, " transformed!") && e[1].species == C3_GB_CASTFORM);
        return (int)i;
    }
    return -1;
}
static unsigned fc_count(const C3GeneralBattle *b) { unsigned n = 0; for (uint32_t i = 0; i < b->event_count; ++i) n += b->events[i].form != 0; CHECK(n == count_text(b, "transformed!", -1)); return n; }
static void check_forecast(C3GeneralBattle *b)
{
    static const struct { uint16_t effect; uint8_t type; uint16_t form, special; } W[4] = {{137, 10, 415, 0x84}, {136, 11, 414, 0x85}, {115, 0, 0, 0}, {164, 15, 416, 0x82}};
    typed_row(150, 85, 0, 0, 5, 0); typed_row(33, 0, 40, 0, 0, 0);
    for (unsigned w = 0; w < 4; ++w) for (unsigned pos = 0; pos < 4; ++pos) {
        /* Right after the action that brought the weather, whoever used it;
         * no draw; a sandstorm changes nothing. */
        uint64_t draws = 0;
        for (unsigned on = 0; on < 2; ++on) {
            typed_row(240, W[w].effect, 0, 0, 5, 0); tr_set(b, 11700, 240); C3GeneralMon *m = pos == 0 ? lead(b) : pos == 1 ? partner(b) : pos == 2 ? mark(b) : other_foe(b);
            fc_make(m); if (!on) m->ability = 0; if (pos) m->status = C3_GB_SLEEP, m->status_turns = 5;
            tr_go(b); if (!on) { CHECK(!fc_count(b) && !m->types[0] && !m->retyped); draws = b->rng.draws; continue; }
            CHECK(b->rng.draws == draws && b->weather == w + 1);
            if (!W[w].form) { CHECK(!fc_count(b) && !m->types[0] && !m->retyped); continue; }
            const int at = fc_at(b, pos, W[w].form, W[w].special, 0);
            CHECK(fc_count(b) == 1 && at > event_at(b, C3_GB_EVENT_MOVE, 0, 0) && at < event_at(b, C3_GB_EVENT_MOVE, pos == 3 ? 2 : 3, 0));   /* a sleeper has no move */
            CHECK(m->types[0] == W[w].type && m->types[1] == W[w].type && m->retyped && !m->own_types[0] && !m->own_types[1]);
            tr_go(b); CHECK(!fc_count(b));   /* it has the type already */
        }
    }
    {   /* Only a Castform with Forecast, alive, without the type. */
        for (unsigned k = 0; k < 5; ++k) { tr_set(b, 11710, 150); C3GeneralMon *m = partner(b); fc_make(m); b->weather = 2; b->weather_turns = 5;
            switch (k) { case 0: m->species = 1; break; case 1: m->ability = 0x10; break; case 2: m->types[1] = 11; break; case 3: m->types[0] = 11; break; default: break; }
            tr_go(b); CHECK(fc_count(b) == (k == 4) && m->retyped == (k == 4)); }
        tr_set(b, 11711, 33); fc_make(mark(b)); mark(b)->hp = 1; b->weather = 2; b->weather_turns = 5; b->weather_permanent = 0; partner(b)->hp = 999;
        mark(b)->species = C3_GB_CASTFORM; tr_go(b); CHECK(!b->party[1][0].hp && !fc_count(b));
    }
    {   /* The rain stops: normal again, once the turn's end is through. */
        tr_set(b, 11712, 150); fc_make(lead(b)); b->weather = 2; b->weather_turns = 2; other_foe(b)->status = C3_GB_BURN;
        tr_go(b); CHECK(fc_at(b, 0, 414, 0x85, 0) >= 0);
        tr_go(b); const int at = fc_at(b, 0, 385, 0x83, 0); CHECK(b->weather == 0 && fc_count(b) == 1 && at > text_at(b, "The rain stopped.") && at > text_at(b, "burn") && !lead(b)->types[0] && !lead(b)->types[1]);
    }
    {   /* From one weather straight to the next, and to a sandstorm. */
        typed_row(240, 137, 0, 0, 5, 0); tr_set(b, 11713, 240); fc_make(partner(b)); b->weather = 4; b->weather_turns = 5; tr_go(b);
        CHECK(fc_at(b, 1, 415, 0x84, 0) >= 0 && fc_count(b) == 1);   /* the first pass sees the new one only */
        typed_row(240, 115, 0, 0, 5, 0); tr_go(b); CHECK(fc_at(b, 1, 385, 0x83, 0) >= 0 && fc_count(b) == 1 && !partner(b)->types[0]);
    }
    {   /* Cloud Nine and Air Lock come out: normal at once; gone again: the rain's form. */
        for (unsigned k = 0; k < 2; ++k) {
            const C3GeneralCommand in[2] = {{1, 2, 0}, {0, 1, 0}}, out[2] = {{1, 0, 0}, {0, 1, 0}};
            tr_set(b, 11714, 150); fc_make(partner(b)); b->weather = 2; b->weather_turns = 5; tr_go(b); CHECK(partner(b)->types[0] == 11);
            b->party[0][2].ability = k ? 0x4D : 0x0D; CHECK(c3_general_battle_turn(b, &pack, in, error)); check_log(b, &pack);
            int at = fc_at(b, 1, 385, 0x83, 0); CHECK(fc_count(b) == 1 && at == goes_at(b) + 1 && at < event_at(b, C3_GB_EVENT_MOVE, 3, 0));
            CHECK(c3_general_battle_turn(b, &pack, out, error)); check_log(b, &pack);
            at = fc_at(b, 1, 414, 0x85, 0); CHECK(fc_count(b) == 1 && at > goes_at(b) && at < event_at(b, C3_GB_EVENT_MOVE, 3, 0));
        }
    }
    {   /* Castform comes out in the rain, and has its own type again on the bench. */
        const C3GeneralCommand in[2] = {{1, 2, 0}, {0, 1, 0}}, out[2] = {{1, 0, 0}, {0, 1, 0}};
        tr_set(b, 11715, 150); fc_make(&b->party[0][2]); b->weather = 2; b->weather_turns = 5; CHECK(c3_general_battle_turn(b, &pack, in, error)); check_log(b, &pack);
        CHECK(fc_at(b, 0, 414, 0x85, 0) == goes_at(b) + 1 && fc_count(b) == 1);
        CHECK(c3_general_battle_turn(b, &pack, out, error)); CHECK(!fc_count(b) && !b->party[0][2].types[0] && !b->party[0][2].types[1] && !b->party[0][2].retyped);
        /* and for a fainted one, once */
        tr_set(b, 11716, 150); foes_use(b, 33); fc_make(&b->party[0][2]); b->weather = 2; b->weather_turns = 5; lead(b)->hp = partner(b)->hp = 1; tr_go(b);
        CHECK((b->active[0][0] == 2 || b->active[0][1] == 2) && fc_count(b) == 1 && fc_at(b, b->active[0][0] == 2 ? 0 : 1, 414, 0x85, 0) == goes_at(b) + 1);
    }
    {   /* Drizzle, Drought, Sand Stream: everyone's Forecast right after the line, in slot order 0, 2, 1, 3. */
        static const uint8_t ab[3] = {0x02, 0x46, 0x2D}; static const uint16_t form[3] = {414, 415, 385}, fx[3] = {0x85, 0x84, 0x83};
        const C3GeneralCommand in[2] = {{1, 2, 0}, {0, 1, 0}};
        for (unsigned k = 0; k < 3; ++k) {
            tr_set(b, 11717, 150); fc_make(partner(b)); fc_make(mark(b)); fc_make(other_foe(b)); b->weather = 4; b->weather_turns = 5; tr_go(b); CHECK(fc_count(b) == 3);
            b->party[0][2].ability = ab[k]; CHECK(c3_general_battle_turn(b, &pack, in, error)); check_log(b, &pack);
            const int line = text_at(b, k == 0 ? "Drizzle" : k == 1 ? "Drought" : "Sand Stream");
            CHECK(line >= 0 && fc_count(b) == 3 && fc_at(b, 2, form[k], fx[k], 0) == line + 1 && fc_at(b, 1, form[k], fx[k], 0) == line + 3 && fc_at(b, 3, form[k], fx[k], 0) == line + 5);
        }
    }
    /* Two come out together: the first one's weather, Cloud Nine, Air Lock or
     * own Forecast shows before the second is sent. */
    for (unsigned k = 0; k < 4; ++k) {
        static const uint8_t ab[4] = {0x46, 0x0D, 0x4D, 0x3B}; static const uint16_t form[4] = {415, 385, 385, 414}, fx[4] = {0x84, 0x83, 0x83, 0x85};
        tr_set(b, 11719, 150); b->party[0][3] = b->party[0][2]; b->party_count[0] = 4; if (k < 3) fc_make(mark(b)); else fc_make(&b->party[0][2]);
        b->weather = 2; b->weather_turns = 5; tr_go(b); CHECK(fc_count(b) == (k < 3)); b->party[0][2].ability = ab[k];
        lead(b)->hp = partner(b)->hp = 1; lead(b)->status = partner(b)->status = C3_GB_BURN; tr_go(b);
        CHECK(b->active[0][0] == 2 && b->active[0][1] == 3 && fc_count(b) == 1); int one = event_at(b, C3_GB_EVENT_SWITCH, 0, 0), two = event_at(b, C3_GB_EVENT_SWITCH, 1, 0), at = fc_at(b, k < 3 ? 2 : 0, form[k], fx[k], 0);
        CHECK(fn_before(b, one, at) && fn_before(b, at, two));
    }
    {   /* A fainted one with nobody behind it stays as it was. */
        tr_set(b, 11720, 150); fc_make(partner(b)); b->party_count[0] = 2; b->weather = 2; b->weather_turns = 5; partner(b)->hp = 0; tr_go(b); CHECK(!fc_count(b) && !b->party[0][1].retyped);
    }
    {   /* The view: a batch ends before the new form, and says which it is. */
        static C3GeneralView v; memset(&v, 0, sizeof v); C3BattlePreviewEvent out[C3_PREVIEW_EVENT_LIMIT]; uint32_t first, n, seen = 0; unsigned pos; uint16_t form;
        typed_row(240, 136, 0, 0, 5, 0); tr_set(b, 11718, 240); fc_make(partner(b)); v.introduced = 1; tr_go(b); c3_general_view_restart(&v, b);
        const int at = fc_at(b, 1, 414, 0x85, 0); CHECK(at > 0);
        while ((n = c3_general_view_batch(&v, b, out, C3_PREVIEW_EVENT_LIMIT, &first))) {
            for (uint32_t i = 1; i < n; ++i) CHECK(!b->events[first + i].form && !c3_general_view_form(b, first + i, NULL, NULL));
            if (first + n == (uint32_t)at + 1) CHECK(out[n - 1].kind == C3_PREVIEW_EVENT_STATUS && out[n - 1].effect == 0x81 && out[n - 1].target == 1);
            if (first == (uint32_t)at + 1) { ++seen; CHECK(c3_general_view_form(b, first, &pos, &form) && pos == 1 && form == 414 && !c3_general_view_send_out(b, first, NULL, NULL));
                CHECK(out[0].kind == C3_PREVIEW_EVENT_STATUS && out[0].effect == 0x85 && out[0].target == 1 && strstr(out[0].text, "transformed!")); }
            else CHECK(!c3_general_view_form(b, first, NULL, NULL));
        }
        CHECK(seen == 1 && !c3_general_view_form(b, b->event_count, NULL, NULL) && !c3_general_view_form(NULL, 0, NULL, NULL));
        /* A trainer's X item: its own special, and the stage it raised; not
         * past 6. A special without a stat raises none. */
        for (unsigned k = 0; k < 3; ++k) {
            memset(&v, 0, sizeof v); v.introduced = 1; c3_general_view_restart(&v, b); C3GeneralEvent *g = &b->events[1]; memset(g, 0, sizeof *g);
            v.stages[2][4] = k == 1 ? 5 : 0; g->kind = C3_GB_EVENT_MESSAGE; g->actor = g->target = 2; g->special = 1; g->stat = k == 2 ? -1 : 4; g->stat_delta = 2; seen = 0;
            memcpy(g->hp, b->events[0].hp, sizeof g->hp); memcpy(g->max_hp, b->events[0].max_hp, sizeof g->max_hp); snprintf(g->text, sizeof g->text, "Using X SPEED");
            b->event_count = 2;
            while ((n = c3_general_view_batch(&v, b, out, C3_PREVIEW_EVENT_LIMIT, &first))) for (uint32_t i = 0; i < n; ++i) if (first + i == 1) { ++seen;
                CHECK(out[i].kind == C3_PREVIEW_EVENT_STATUS && out[i].effect == 1 && out[i].target == 2 && out[i].stages[2][4] == (k == 0 ? 2 : k == 1 ? 6 : 0)); }
            CHECK(seen == 1 && v.stages[2][4] == (k == 0 ? 2 : k == 1 ? 6 : 0));
        }
    }
}
static void check_truant(C3GeneralBattle *b)
{
    enum { TRUANT = 0x36 };
    static C3GeneralBattle m; uint8_t *rows = pack.bytes + 128;
    typed_row(150, 85, 0, 0, 5, 0); typed_row(33, 0, 10, 0, 0, 0); typed_row(63, 80, 10, 0, 0, 0); typed_row(214, 97, 0, 0, 5, 0); typed_row(173, 92, 10, 0, 0, 0); typed_row(172, 125, 10, 0, 0, 0);
    typed_row(37, 27, 10, 0, 3, 0); typed_row(19, 155, 10, 0, 0, 0); typed_row(226, 127, 0, 0, 5, 0); typed_row(18, 28, 0, 0, 0, 0); typed_row(264, 170, 10, 0, 0, 0); rows[18 * 56] = 0;
    for (unsigned pos = 0; pos < 4; ++pos) {   /* From the battle's start: acts, loafs, acts, loafs. */
        tr_set(b, 9600 + pos, 33); CHECK(!ab_mon(b, pos)->loafing); ab_mon(b, pos)->ability = TRUANT;
        for (unsigned t = 0; t < 6; ++t) {
            unsigned pp = 0, was = 0; for (unsigned k = 0; k < 4; ++k) was += ab_mon(b, pos)->pp[k];
            tr_go(b); for (unsigned k = 0; k < 4; ++k) pp += ab_mon(b, pos)->pp[k];
            if (tr_loafs(b, (int)pos) != t % 2 || was - pp != !(t % 2)) { fprintf(stderr, "case tr pos %u t %u loafs %u used %u pp %u-%u flag %u\n", pos, t, tr_loafs(b, (int)pos), tr_used(b, pos), was, pp, ab_mon(b, pos)->loafing); }
            CHECK(tr_loafs(b, (int)pos) == t % 2 && tr_loafs(b, -1) == t % 2 && tr_used(b, pos) == !(t % 2) && was - pp == !(t % 2) && ab_mon(b, pos)->loafing == !(t % 2));
            for (unsigned q = 0; q < 4; ++q) CHECK(q == pos || tr_used(b, q));
            CHECK((ab_mon(b, pos)->last_move == 0xFFFFu) == t % 2);
        }
    }
    {   /* Loafing asks and draws nothing below it, and ends every lock. */
        uint64_t draws = 0;
        for (unsigned way = 0; way < 7; ++way) {
            tr_set(b, 9610, way == 4 ? 37 : way == 5 ? 19 : 33); C3GeneralMon *x = lead(b); x->ability = TRUANT;
            if (way == 4 || way == 5) { x->ability = 0; tr_go(b); CHECK(way == 4 ? x->rampage : x->charge && x->vanish); x->ability = TRUANT; }
            x->loafing = 1; if (way == 1) x->confusion = 3; if (way == 2) { x->status = C3_GB_PARALYSIS; x->love = 3; } if (way == 3) { x->flinch = 1; x->taunt = 2; } if (way == 6) { x->bide = 1; x->fury = 3; }
            const uint64_t from = b->rng.draws; tr_go(b);
            CHECK(tr_loafs(b, 0) == 1 && !tr_used(b, 0) && !x->loafing && !x->rampage && !x->rampage_turns && !x->charge && !x->vanish && !x->bide && !x->fury);
            if (!way) draws = b->rng.draws - from; else if (way < 4) CHECK(b->rng.draws - from == draws);
            if (way == 1) CHECK(x->confusion == 3 && !count_text(b, "confused", -1));
            if (way == 2) CHECK(!count_text(b, "in love", -1) && !count_text(b, "paralyzed", -1));
            if (way == 3) CHECK(!count_text(b, "flinched", -1));
            tr_go(b); CHECK(!tr_loafs(b, 0));
        }
    }
    {   /* Asleep it sleeps, and the off turn comes and goes; waking, it loafs. */
        tr_set(b, 9620, 33); C3GeneralMon *x = lead(b); x->ability = TRUANT; x->status = C3_GB_SLEEP; x->status_turns = 4;
        for (unsigned t = 0; t < 3; ++t) { CHECK(x->loafing == t % 2); tr_go(b); CHECK(count_text(b, "fast asleep", 0) == 1 && !tr_loafs(b, 0)); }
        CHECK(x->loafing); tr_go(b); CHECK(count_text(b, "woke up!", 0) == 1 && tr_loafs(b, 0) == 1 && !tr_used(b, 0));
        unsigned out[2] = {0};
        for (uint32_t k = 0; k < 40; ++k) { tr_set(b, spread(k), 33); x = lead(b); x->ability = TRUANT; x->loafing = 1; x->status = C3_GB_FREEZE; tr_go(b);
            const int free = !x->status; CHECK(count_text(b, "frozen solid", 0) == !free && tr_loafs(b, 0) == (unsigned)free && !tr_used(b, 0)); ++out[free]; }
        CHECK(out[0] && out[1]);
    }
    /* A recharge goes with the off turn: beam, loaf, beam. */
    tr_set(b, 9630, 63); lead(b)->ability = TRUANT;
    for (unsigned t = 0; t < 4; ++t) { tr_go(b); CHECK(!count_text(b, "recharge", -1) && tr_loafs(b, 0) == t % 2 && tr_used(b, 0) == !(t % 2) && lead(b)->recharge == !(t % 2)); }
    tr_set(b, 9631, 63);
    for (unsigned t = 0; t < 4; ++t) { tr_go(b); CHECK(count_text(b, "must recharge!", 0) == t % 2 && tr_used(b, 0) == !(t % 2)); }
    /* It is told below sleep and ice, whatever sits in the first slot, and is
     * over all the same; above a flinch and the rest. */
    static const uint16_t first[3] = {33, 214, 173};
    for (unsigned i = 0; i < 3; ++i) for (unsigned wakes = 0; wakes < 2; ++wakes) {
        tr_set(b, 9640 + i, first[i]); C3GeneralMon *x = lead(b); x->recharge = 1; x->status = C3_GB_SLEEP; x->status_turns = wakes ? 1 : 3; tr_go(b);
        CHECK(count_text(b, "fast asleep", 0) == !wakes && count_text(b, "woke up!", 0) == wakes && count_text(b, "must recharge!", 0) == wakes && !tr_used(b, 0) && !x->recharge);
    }
    for (unsigned i = 0; i < 2; ++i) { unsigned out[2] = {0};
        for (uint32_t k = 0; k < 40; ++k) { tr_set(b, spread(k), i ? 172 : 33); C3GeneralMon *x = lead(b); x->recharge = 1; x->status = C3_GB_FREEZE; tr_go(b); const int free = !x->status;
            CHECK(count_text(b, "frozen solid", 0) == !free && count_text(b, "must recharge!", 0) == (unsigned)free && !tr_used(b, 0) && !x->recharge); ++out[free]; }
        CHECK(out[0] && out[1]); }
    tr_set(b, 9650, 33); lead(b)->recharge = 1; lead(b)->flinch = 1; lead(b)->confusion = 3; lead(b)->fury = 3; tr_go(b); CHECK(!lead(b)->fury && count_text(b, "must recharge!", 0) == 1 && !count_text(b, "flinched", -1) && lead(b)->confusion == 3);
    {   /* An Encore gives it no target to draw, and its empty command points
         * at nobody whatever move is first. */
        uint64_t draws[2]; for (unsigned i = 0; i < 2; ++i) { tr_set(b, 9651, 33); lead(b)->recharge = 1; if (i) { lead(b)->encore_turns = 3; lead(b)->encore_slot = 0; lead(b)->encore_move = 33; } const uint64_t from = b->rng.draws; tr_go(b); draws[i] = b->rng.draws - from; CHECK(count_text(b, "must recharge!", 0) == 1); }
        CHECK(draws[0] == draws[1]);
        typed_row(34, 0, 10, 0, 4, 0); for (unsigned i = 0; i < 2; ++i) { tr_set(b, 9652, i ? 33 : 34); lead(b)->stats[5] = 0; lead(b)->recharge = 1; const uint8_t kind = rows[33 * 56 + 3]; if (i) rows[33 * 56 + 3] = 5; tr_go(b); rows[33 * 56 + 3] = kind; CHECK(mark(b)->landed_move == 0xFFFFu && !other_foe(b)->landed_move); }
    }
    /* Sent out in the turn, chosen, dragged or passed to: acts in the next. */
    for (unsigned way = 0, seed = 9660; way < 3; ++way) {
    again:
        tr_set(b, seed, way == 2 ? 226 : 33); hero_at(b, 2)->ability = TRUANT; C3GeneralMon *gone = lead(b); if (!way) { gone->ability = TRUANT; gone->loafing = 1; }
        const C3GeneralCommand c[2] = {{way == 0, way == 0 ? 2 : 0, 2}, {0, 1, 0}};
        if (way == 1) { foes_use(b, 18); other_foe(b)->moves[0] = 150; }
        CHECK(c3_general_battle_turn(b, &pack, c, error)); if (way == 1 && !b->active[0][0] && ++seed < 9700) goto again;
        CHECK(lead(b) == &b->party[0][2] && !lead(b)->loafing && !gone->loafing && !tr_loafs(b, -1));
        foes_use(b, 150); lead(b)->moves[0] = 33; tr_go(b); CHECK(tr_used(b, 0) && !tr_loafs(b, 0) && lead(b)->loafing);
        tr_go(b); CHECK(!tr_used(b, 0) && tr_loafs(b, 0) == 1);
    }
    /* In a fainted one's place: felled in the turn, acts in the next; felled
     * by the turn's end, loafs first. Either side; asked for or not. */
    for (unsigned side = 0; side < 2; ++side) for (unsigned late = 0; late < 2; ++late) for (unsigned ask = 0; ask < 2; ++ask) { uint32_t seed = 9670;
    felled:
        tr_set(b, seed, 33); b->choose_replace = (uint8_t)ask; C3GeneralMon *x = side ? mark(b) : lead(b);
        for (unsigned i = 0; i < b->party_count[side]; ++i) if (&b->party[side][i] != x) b->party[side][i].ability = TRUANT;
        (side ? other_foe(b) : partner(b))->ability = 0; x->hp = 1; if (late) { x->status = C3_GB_BURN; if (side) lead(b)->moves[0] = 150; } else if (!side) foes_use(b, 33);
        const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error)); if (x->hp && ++seed < 9700) goto felled;   /* both went for the partner */
        if (ask && !side) { const uint8_t pick[2] = {2, 2}; CHECK(b->replace_pending == 1 && c3_general_battle_replace(b, &pack, pick, error)); }
        C3GeneralMon *n = side ? mark(b) : lead(b); CHECK(n != x && n->hp && n->ability == TRUANT);
        if (n->loafing != late) fprintf(stderr, "case truant side %u late %u ask %u\n", side, late, ask);
        CHECK(n->loafing == late); foes_use(b, 150); lead(b)->moves[0] = 33; tr_go(b); CHECK(tr_loafs(b, (int)side * 2) == late && tr_used(b, side * 2) == !late);
    }
    {   /* The ability gone, the flag stands still and nobody loafs; but the
         * focus line and Pursuit at a switcher ask the flag alone. */
        tr_set(b, 9680, 264); lead(b)->loafing = 1; tr_go(b); CHECK(tr_used(b, 0) && !tr_loafs(b, -1) && lead(b)->loafing == 1 && !count_text(b, "tightening", -1));
        lead(b)->loafing = 0; tr_go(b); CHECK(count_text(b, "tightening", 0) == 1 && !lead(b)->loafing);
        lead(b)->ability = TRUANT; lead(b)->loafing = 1; tr_go(b); CHECK(!count_text(b, "tightening", -1) && tr_loafs(b, 0) == 1);
        for (unsigned way = 0; way < 3; ++way) {
            typed_row(228, 128, 40, 17, 0, 100); chase_setup(b, 9690); if (way) mark(b)->loafing = 1; if (way == 2) mark(b)->ability = TRUANT;
            const unsigned was = b->party[0][b->active[0][0]].hp; const C3GeneralMon *gone = lead(b); chase_turn(b, go2, stay, chase0, rest_foe);
            CHECK((gone->hp < was) == !way && tr_loafs(b, 2) == (way == 2) && (lead(b)->hp < 999) == (way == 1));
        }
    }
    {   /* Dragged out before its recharge, it comes back fresh. */
        C3GeneralMon *x; uint32_t seed = 9700;
        do { tr_set(b, seed, 63); x = lead(b); foes_use(b, 18); other_foe(b)->moves[0] = 150; tr_go(b); } while (lead(b) == x && ++seed < 9740);
        CHECK(tr_used(b, 0) && lead(b) != x && !lead(b)->loafing && !x->recharge && !x->loafing);
        do { tr_set(b, seed, 63); x = lead(b); foes_use(b, 18); other_foe(b)->moves[0] = 150; x->stats[5] = 0; x->flinch = 1; tr_go(b); } while (lead(b) == x && ++seed < 9780);
        CHECK(lead(b) != x && !x->flinch);
        /* METRONOME after both foes fell: the call is aimed at the one that
         * has just come in. */
        static uint8_t keep[400]; for (unsigned k = 0; k < pack.moves; ++k) { keep[k] = rows[k * 56 + 12]; rows[k * 56 + 12] = k == 35; }
        typed_row(35, 51, 0, 0, 5, 0); rows[35 * 56 + 12] = 1; typed_row(118, 83, 0, 0, 1, 0); typed_row(34, 0, 200, 0, 0, 0);
        tr_set(b, 9703, 118); other_foe(b)->hp = 0; mark(b)->hp = 1; partner(b)->moves[1] = 34; partner(b)->stats[5] = 200;
        const C3GeneralCommand both[2] = {{0, 0, 2}, {0, 1, 2}}; CHECK(c3_general_battle_turn(b, &pack, both, error));
        const int first_at = event_at(b, C3_GB_EVENT_MOVE, 0, 0), at = first_at < 0 ? -1 : event_at(b, C3_GB_EVENT_MOVE, 0, (unsigned)first_at + 1); CHECK(at >= 0 && b->events[at].move == 35 && b->active[1][0] == 2 && b->events[at].target >= 2 && b->events[at].play_by == 1 && b->events[at].play_at == b->events[at].target);
        for (unsigned k = 0; k < pack.moves; ++k) rows[k * 56 + 12] = keep[k];
        tr_set(b, 9701, 33); const uint32_t h = c3_general_battle_hash(b); lead(b)->loafing = 1; CHECK(c3_general_battle_hash(b) != h);
        c3_general_battle_mirror(b, &m); CHECK(m.party[1][m.active[1][0]].loafing == 1);
    }
}

/* Lightning Rod (fn_8022B2CC): who a one-target Electric move goes to. */
static void check_lightning_rod(C3GeneralBattle *b)
{
    enum { ROD = 0x1F, PRESSURE = 0x2E, SHOCK = 84, WAVE = 86, SPARK = 87 };
    static const char *const line = "'s Lightningrod\ntook the attack!";
    uint8_t *rows = pack.bytes + 128, *chart = pack.bytes + pack.types_at;
    typed_row(150, 85, 0, 0, 5, 0); typed_row(SHOCK, 0, 40, 13, 0, 0); typed_row(WAVE, 67, 0, 13, 0, 0); rows[WAVE * 56 + 7] = rows[WAVE * 56 + 8] = 1; rows[SHOCK * 56 + 7] = 1;
    typed_row(33, 0, 40, 0, 0, 0); typed_row(192, 0, 40, 13, 4, 0); typed_row(209, 0, 40, 13, 3, 0); typed_row(237, 135, 1, 0, 0, 0); typed_row(SPARK, 0, 40, 13, 0, 0);
    /* rods, down: a bit per position. want: who is hit; told: the line. */
    static const struct { uint16_t move; uint8_t from, aim, rods, down, follow, want, told; } cases[] = {
        {SHOCK, 0, 2, 0, 0, 0, 2, 0}, {SHOCK, 0, 2, 8, 0, 0, 3, 1}, {SHOCK, 0, 3, 8, 0, 0, 3, 0}, {SHOCK, 0, 3, 4, 0, 0, 2, 1}, {SHOCK, 0, 1, 8, 0, 0, 3, 1}, {SHOCK, 0, 1, 0, 0, 0, 1, 0},
        {SHOCK, 0, 2, 2, 0, 0, 2, 0}, {SHOCK, 0, 2, 1, 0, 0, 2, 0}, {SHOCK, 0, 1, 2 | 8, 0, 0, 1, 0}, {SHOCK, 0, 2, 4 | 8, 0, 0, 2, 0}, {SHOCK, 0, 3, 4 | 8, 0, 0, 3, 0},
        {SHOCK, 0, 2, 8, 8, 0, 2, 0}, {SHOCK, 0, 1, 4, 8, 0, 2, 1}, {SHOCK, 0, 2, 8, 2, 0, 3, 1}, {SHOCK, 0, 2, 4, 2 | 8, 0, 2, 0},
        {SHOCK, 0, 2, 8, 0, 3, 2, 0}, {SHOCK, 0, 3, 8, 0, 3, 2, 0}, {33, 0, 2, 8, 0, 0, 2, 0}, {237, 0, 2, 8, 0, 0, 2, 0}, {SHOCK, 1, 2, 8, 0, 0, 3, 1}, {WAVE, 0, 2, 8, 0, 0, 3, 1},
        {SHOCK, 2, 0, 2, 0, 0, 1, 1}, {SHOCK, 2, 1, 1, 0, 0, 0, 1}, {SHOCK, 3, 0, 2, 0, 0, 1, 1}, {SHOCK, 2, 0, 8, 0, 0, 0, 0}, {SHOCK, 2, 3, 1, 0, 0, 0, 1},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        const unsigned from = cases[i].from, want = cases[i].want; const uint16_t id = cases[i].move;
        tr_set(b, 9800 + i, 150); b->link = 1; for (unsigned s = 0; s < 2; ++s) for (unsigned k = 0; k < b->party_count[s]; ++k) b->party[s][k].moves[1] = 150, b->party[s][k].pp[1] = 30, memset(b->party[s][k].ivs, 31, 6);
        for (unsigned q = 0; q < 4; ++q) { ab_mon(b, q)->ability = cases[i].rods >> q & 1u ? ROD : 0; if (cases[i].down >> q & 1u) ab_mon(b, q)->hp = 0; }
        ab_mon(b, from)->moves[0] = id; ab_mon(b, from)->stats[5] = 200; b->follow[1 - from / 2] = cases[i].follow;
        C3GeneralCommand c[4] = {{0, 1, 0}, {0, 1, 0}, {0, 1, 2}, {0, 1, 2}}; c[from].slot = 0; c[from].target = cases[i].aim;
        CHECK(c3_general_battle_turn_link(b, &pack, c, error)); check_log(b, &pack);
        unsigned hit = 0; for (unsigned q = 0; q < 4; ++q) hit |= (hp_lost(b, q) || ab_mon(b, q)->status) ? 1u << q : 0;
        const int used = event_at(b, C3_GB_EVENT_MOVE, from, 0), at = text_at(b, line);
        if (hit != 1u << want || count_text(b, line, -1) != cases[i].told) fprintf(stderr, "case rod %u: hit %u, told %u\n", i, hit, count_text(b, line, -1));
        CHECK(hit == 1u << want && count_text(b, line, (int)want) == cases[i].told && count_text(b, line, -1) == cases[i].told && used >= 0 && b->events[used].target == want);
        if (cases[i].told) CHECK(at == used + 1 && b->events[at].actor == want);
    }
    const C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}}, mate[2] = {{0, 0, 1}, {0, 1, 0}};
    {   /* Spread and random moves are not drawn. */
        unsigned seen = 0; for (uint32_t k = 0; k < 24; ++k) { tr_set(b, spread(k), k % 2 ? 192 : 209); other_foe(b)->ability = ROD; tr_go(b); CHECK(!count_text(b, line, -1)); if (k % 2) CHECK(hp_lost(b, 2) && hp_lost(b, 3)); else seen |= hp_lost(b, 2) ? 1 : 2; }
        CHECK(seen == 3);
    }
    {   /* Two rods and a move at the partner: the one that acts first, by
         * priority before speed; even, as the turn's own draw had it. */
        unsigned seen = 0; typed_row(151, 85, 0, 0, 5, 0); rows[151 * 56] = 1;
        for (unsigned way = 0; way < 4; ++way) for (uint32_t k = 0; k < 20; ++k) {
            uint64_t draws[2]; unsigned got = 0, before = 0;
            for (unsigned rods = 0; rods < 2; ++rods) {
                tr_set(b, spread(k), SHOCK); mark(b)->ability = other_foe(b)->ability = rods ? ROD : 0; mark(b)->stats[5] = way == 1 ? 40 : 30; other_foe(b)->stats[5] = way == 0 || way == 3 ? 40 : 30;
                if (way == 3) for (unsigned i = 0; i < 4; ++i) mark(b)->moves[i] = 151;
                const uint64_t from = b->rng.draws; CHECK(c3_general_battle_turn(b, &pack, mate, error)); draws[rods] = b->rng.draws - from;
                if (!rods) { CHECK(hp_lost(b, 1)); continue; }
                got = hp_lost(b, 2) ? 2 : 3; before = event_at(b, C3_GB_EVENT_MOVE, 2, 0) < event_at(b, C3_GB_EVENT_MOVE, 3, 0) ? 2 : 3; }
            CHECK(draws[0] == draws[1] && got == before && count_text(b, line, (int)got) == 1 && !hp_lost(b, 1) && !hp_lost(b, 5 - got));
            if (way == 2) seen |= got - 1; else CHECK(got == (way == 0 ? 3u : 2u)); }
        CHECK(seen == 3);
    }
    /* Fallen since the turn began: the rod itself; the target, with the
     * attacker's partner there (drawn) and with nobody else left (not). */
    for (unsigned i = 0; i < 3; ++i) {
        tr_set(b, 9835 + i, SHOCK); b->link = 1; ab_mon(b, 3)->ability = ROD; ab_mon(b, 3)->stats[5] = 150; ab_mon(b, 1)->stats[5] = 200; ab_mon(b, 0)->stats[5] = 20; ab_mon(b, i ? 2 : 3)->hp = 1; if (i == 2) ab_mon(b, 1)->hp = 0;
        b->party_count[0] = b->party_count[1] = 2;   /* nobody to come in for them */
        for (unsigned q = 1; q < 4; ++q) for (unsigned k = 0; k < 4; ++k) ab_mon(b, q)->moves[k] = k ? 150 : 33, ab_mon(b, q)->pp[k] = 30;
        C3GeneralCommand all[4] = {{0, 0, 2}, {0, 1, 0}, {0, 1, 2}, {0, 1, 2}}; all[i == 2 ? 3 : 1].slot = 0; all[i == 2 ? 3 : 1].target = i ? 2 : 3;
        CHECK(c3_general_battle_turn_link(b, &pack, all, error)); const int fell = event_at(b, C3_GB_EVENT_FAINT, i ? 2 : 3, 0), used = event_at(b, C3_GB_EVENT_MOVE, 0, 0); int hit = -1;
        for (int e = used + 1; used >= 0 && e < (int)b->event_count; ++e) if (b->events[e].kind == C3_GB_EVENT_HP && b->events[e].damage) { hit = b->events[e].target; break; }
        CHECK(fell >= 0 && used > fell && hit == (i ? 3 : 2) && count_text(b, line, -1) == (i == 1) && (i || b->events[used].target == 2));
    }
    {   /* No draw of its own; the rod's Pressure is the one paid. */
        uint64_t draws[2]; for (unsigned i = 0; i < 2; ++i) { tr_set(b, 9830, SHOCK); other_foe(b)->ability = i ? ROD : 0; const uint64_t from = b->rng.draws; tr_go(b); draws[i] = b->rng.draws - from; CHECK(count_text(b, line, -1) == i); }
        CHECK(draws[0] == draws[1]);
        tr_set(b, 9831, SHOCK); mark(b)->ability = PRESSURE; other_foe(b)->ability = ROD; const unsigned pp = lead(b)->pp[0]; tr_go(b); CHECK(lead(b)->pp[0] == pp - 1);
    }
    /* Told before Protect and the miss; not of one Magic Coat sends back. */
    tr_set(b, 9840, SHOCK); other_foe(b)->ability = ROD; other_foe(b)->vanish = 1; tr_go(b); { const int at = text_at(b, line); CHECK(at > 0 && strstr(b->events[at + 1].text, "missed!")); }
    typed_row(182, 111, 0, 0, 5, 0); tr_set(b, 9841, SHOCK); other_foe(b)->ability = ROD; for (unsigned i = 0; i < 4; ++i) other_foe(b)->moves[i] = 182; other_foe(b)->stats[5] = 200; tr_go(b);
    { const int at = text_at(b, line); CHECK(at > 0 && strstr(b->events[at + 1].text, "protected itself!") && !hp_lost(b, 2) && !hp_lost(b, 3)); }
    for (unsigned i = 0; i < 2; ++i) { tr_set(b, 9842, WAVE); other_foe(b)->ability = ROD; other_foe(b)->coat = 1; if (i) lead(b)->ability = ROD; tr_go(b); CHECK(count_text(b, "MAGIC COAT!", -1) == 1 && !count_text(b, line, -1) && lead(b)->status == C3_GB_PARALYSIS && !mark(b)->status); }
    /* A Ground type is drawn at and unhurt. */
    { uint8_t keep[2]; memcpy(keep, chart + 13 * 44 + 8 + 4 * 2, 2); p16(chart + 13 * 44 + 8 + 4 * 2, 0x43); tr_set(b, 9843, SHOCK); other_foe(b)->ability = ROD; other_foe(b)->types[0] = other_foe(b)->types[1] = 4; tr_go(b);
      CHECK(count_text(b, line, 3) == 1 && count_text(b, "doesn't affect", -1) == 1 && !hp_lost(b, 2) && !hp_lost(b, 3)); memcpy(chart + 13 * 44 + 8 + 4 * 2, keep, 2); }
    {   /* A called move is drawn too, after the draw of its target. */
        static uint8_t keep[400]; for (unsigned k = 0; k < pack.moves; ++k) { keep[k] = rows[k * 56 + 12]; rows[k * 56 + 12] = k == SPARK; }
        typed_row(118, 83, 0, 0, 1, 0); unsigned told = 0;
        for (uint32_t k = 0; k < 30; ++k) { tr_set(b, spread(k), 118); other_foe(b)->ability = ROD; tr_go(b); CHECK(hp_lost(b, 3) && !hp_lost(b, 2)); const unsigned n = count_text(b, line, -1); CHECK(n < 2); told |= 1u << n;
            const int used = event_at(b, C3_GB_EVENT_MOVE, 0, (unsigned)event_at(b, C3_GB_EVENT_MOVE, 0, 0) + 1); CHECK(used > 0 && b->events[used].move == SPARK && b->events[used].target == 3); }
        CHECK(told == 3); for (unsigned k = 0; k < pack.moves; ++k) rows[k * 56 + 12] = keep[k];
    }
    /* An Encore's; and one stopped before it starts was meant for the rod. */
    unsigned told = 0; for (uint32_t k = 0; k < 20; ++k) { tr_set(b, spread(k), SHOCK); other_foe(b)->ability = ROD; lead(b)->encore_turns = 3; lead(b)->encore_slot = 0; lead(b)->encore_move = SHOCK; tr_go(b); CHECK(hp_lost(b, 3) && !hp_lost(b, 2)); told |= 1u << count_text(b, line, -1); }
    CHECK(told == 2 || told == 3);
    for (unsigned i = 0; i < 4; ++i) { const int far = i == 1 || i == 3; tr_set(b, 9850, SHOCK); other_foe(b)->ability = i ? ROD : 0; if (i >= 2) mark(b)->ability = ROD; mark(b)->stats[5] = i == 2 ? 40 : 30; other_foe(b)->stats[5] = i == 3 ? 40 : 30; lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 4; lead(b)->stats[5] = 0;
        CHECK(c3_general_battle_turn(b, &pack, i >= 2 ? mate : c, error)); CHECK((mark(b)->landed_move == 0xFFFFu) == !far && (other_foe(b)->landed_move == 0xFFFFu) == far && !count_text(b, line, -1)); }
}

/* Wonder Guard (fn_802274F0): only super effective moves with power. */
static void wg_pair(unsigned atk, unsigned def, unsigned code) { p16(pack.bytes + pack.types_at + atk * 44 + 8 + def * 2, code); }
static void check_wonder_guard(C3GeneralBattle *b)
{
    enum { GUARD = 0x19, HIT = 150 + 1, SURE = 0 };
    static const char *const line = " avoided damage with\nWonder Guard!", *const none = "doesn't affect";
    uint8_t *rows = pack.bytes + 128, *chart = pack.bytes + pack.types_at; static uint8_t keep[18 * 44 + 8]; memcpy(keep, chart, sizeof keep);
    typed_row(150, 85, 0, 0, 5, 0);
    /* Types 6 and 7 as targets: attack 10 is strong / plain, 11 strong /
     * weak (cancelled), 5 strong / none, 14 weak / weak, 0 plain / none, 12
     * strong on both, 3 plain on both. */
    static const uint8_t codes[][3] = {{10, 0x41, 0x3f}, {11, 0x41, 0x42}, {5, 0x41, 0x43}, {14, 0x42, 0x42}, {0, 0x3f, 0x43}, {12, 0x41, 0x41}, {3, 0x3f, 0x3f}};
    for (unsigned i = 0; i < 7; ++i) { wg_pair(codes[i][0], 6, codes[i][1]); wg_pair(codes[i][0], 7, codes[i][2]); }
    /* passes: with Wonder Guard; none: 0x43 without it. */
    static const struct { uint8_t type, passes, none; } types[] = {{10, 1, 0}, {11, 0, 0}, {5, 0, 1}, {14, 0, 0}, {0, 0, 1}, {12, 1, 0}, {3, 0, 0}};
    /* The effects whose scripts run the step: plain, set damage, one-hit KO, several hits, a side effect. */
    static const struct { uint16_t effect, power; } moves[] = {{0, 40}, {130, 1}, {41, 1}, {87, 1}, {40, 1}, {88, 1}, {38, 1}, {29, 15}, {44, 15}, {104, 10}, {4, 40}, {126, 1}, {119, 10}, {117, 30}, {189, 1}, {48, 50}};
    for (unsigned k = 0; k < sizeof moves / sizeof *moves; ++k) for (unsigned i = 0; i < 7; ++i) for (unsigned own = 0; own < 2; ++own) {
        typed_row(HIT, moves[k].effect, moves[k].power, types[i].type, 0, moves[k].effect == 38 ? 100 : SURE); rows[HIT * 56 + 5] = moves[k].effect == 4 ? 100 : 0;
        tr_set(b, 9900 + k * 7 + i, HIT); C3GeneralMon *y = mark(b); y->types[0] = 6; y->types[1] = 7; y->ability = own ? GUARD : 0; y->status = 0; lead(b)->stats[5] = 200; lead(b)->level = 60;
        y->max_hp = y->hp = 300; if (moves[k].effect == 189) lead(b)->hp = lead(b)->max_hp - 20u, y->hp = (uint16_t)(lead(b)->hp + 20u), y->max_hp = y->hp > 300 ? y->hp : 300;
        tr_go(b); const int stopped = own ? !types[i].passes : types[i].none;
        if ((hp_lost(b, 2) == 0) != stopped || count_text(b, line, -1) != (own && stopped)) fprintf(stderr, "guard: effect %u type %u own %u: lost %u, told %u\n", moves[k].effect, types[i].type, own, hp_lost(b, 2), count_text(b, line, -1));
        CHECK((hp_lost(b, 2) == 0) == stopped && count_text(b, line, 2) == (own && stopped) && count_text(b, line, -1) == (own && stopped) && count_text(b, none, -1) == (!own && stopped));
        if (stopped) CHECK(!mark(b)->status && !count_text(b, "Hit ", -1) && !count_text(b, "effective", -1) && !count_text(b, "critical", -1) && mark(b)->hp == y->hp);
    }
    /* Not asked: status moves, Struggle, Beat Up, what Future Sight stored. */
    typed_row(HIT, 67, 0, 14, 0, SURE); tr_set(b, 9960, HIT); mark(b)->ability = GUARD; mark(b)->types[0] = mark(b)->types[1] = 6; tr_go(b); CHECK(mark(b)->status == C3_GB_PARALYSIS && !count_text(b, line, -1));
    typed_row(165, 48, 50, 14, 0, SURE); tr_set(b, 9961, HIT); mark(b)->ability = GUARD; mark(b)->types[0] = mark(b)->types[1] = 6; memset(lead(b)->pp, 0, 4); { const C3GeneralCommand c[2] = {{0, 4, 2}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error)); } CHECK(hp_lost(b, 2) && !count_text(b, line, -1));
    typed_row(HIT, 154, 10, 14, 0, SURE); tr_set(b, 9962, HIT); mark(b)->ability = GUARD; mark(b)->types[0] = mark(b)->types[1] = 6; tr_go(b); CHECK(hp_lost(b, 2) && !count_text(b, line, -1));
    typed_row(HIT, 148, 80, 14, 0, SURE); tr_set(b, 9963, HIT); mark(b)->ability = GUARD; mark(b)->types[0] = mark(b)->types[1] = 6; mark(b)->max_hp = mark(b)->hp = 400; b->future[2] = 0;
    { unsigned lost = 0; tr_go(b); CHECK(!count_text(b, line, -1)); lead(b)->moves[0] = 150; for (unsigned t = 0; t < 3; ++t) { tr_go(b); lost += hp_lost(b, 2); CHECK(!count_text(b, line, -1)); } CHECK(lost); }
    {   /* Both foes: only the holder is spared; the partner's own hit too. */
        typed_row(HIT, 0, 40, 3, 4, SURE); tr_set(b, 9964, HIT); other_foe(b)->ability = GUARD; other_foe(b)->types[0] = other_foe(b)->types[1] = 6; tr_go(b); CHECK(hp_lost(b, 2) && !hp_lost(b, 3) && count_text(b, line, 3) == 1);
        typed_row(HIT, 0, 40, 3, 0, SURE); tr_set(b, 9965, HIT); partner(b)->ability = GUARD; partner(b)->types[0] = partner(b)->types[1] = 6; const C3GeneralCommand c[2] = {{0, 0, 1}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(!hp_lost(b, 1) && count_text(b, line, 1) == 1);
    }
    /* Weather Ball by the type it takes: strong in the sun (Fire, 10), plain without. */
    typed_row(311, 203, 50, 3, 0, SURE);
    for (unsigned w = 0; w < 2; ++w) { tr_set(b, 9966, 311); mark(b)->ability = GUARD; mark(b)->types[0] = mark(b)->types[1] = 6; b->weather = (uint8_t)w; b->weather_turns = 5; tr_go(b); CHECK((hp_lost(b, 2) != 0) == w && count_text(b, line, -1) == !w); }
    {   /* A miss by the roll, or by Protect, says so. */
        typed_row(HIT, 0, 40, 3, 0, 1); unsigned missed = 0; for (uint32_t k = 0; k < 12; ++k) { tr_set(b, spread(k), HIT); mark(b)->ability = GUARD; mark(b)->types[0] = mark(b)->types[1] = 6; tr_go(b); CHECK(count_text(b, "missed!", -1) + count_text(b, line, -1) == 1 && !hp_lost(b, 2)); missed += count_text(b, "missed!", -1); } CHECK(missed > 8);
        typed_row(HIT, 0, 40, 3, 0, SURE); rows[HIT * 56 + 7] = 1; typed_row(182, 111, 0, 0, 5, 0); tr_set(b, 9967, HIT); mark(b)->ability = GUARD; for (unsigned i = 0; i < 4; ++i) mark(b)->moves[i] = 182; mark(b)->stats[5] = 200; mark(b)->types[0] = mark(b)->types[1] = 6; tr_go(b); CHECK(!count_text(b, line, -1) && count_text(b, "protected itself!", 2)); rows[HIT * 56 + 7] = 0;
    }
    /* Rollout's lock and Fury Cutter's count end; a rampage or an uproar
     * only when the type itself does nothing. */
    for (unsigned i = 0; i < 8; ++i) { static const uint16_t eff[4] = {117, 119, 27, 159}; const unsigned dead = i / 4; typed_row(HIT, eff[i % 4], 30, dead ? 0 : 3, 0, SURE); tr_set(b, 9970 + i, HIT); C3GeneralMon *x = lead(b); mark(b)->ability = GUARD; mark(b)->types[0] = mark(b)->types[1] = 7;
        if (i % 4 == 0) { x->rollout = 2; x->rampage = 1; x->lock_target = 2; } if (i % 4 == 1) x->fury = 3; if (i % 4 == 2) { x->rampage = 1; x->rampage_turns = 3; x->lock_target = 2; } if (i % 4 == 3) { x->rampage = 1; x->uproar = 5; }
        tr_go(b); CHECK(count_text(b, line, 2) == 1 && !hp_lost(b, 2));
        if (i % 4 == 0) CHECK(!x->rollout && !x->rampage);
        if (i % 4 == 1) CHECK(!x->fury);
        if (i % 4 == 2) CHECK((x->rampage != 0) == !dead);
        if (i % 4 == 3) CHECK((x->uproar != 0) == !dead);
    }
    {   /* Present: hurts nobody; its gift is told, not given. */
        typed_row(217, 122, 1, 3, 0, SURE); unsigned gifts = 0, full = 0, stopped = 0;
        for (uint32_t k = 0; k < 40; ++k) { tr_set(b, spread(k), 217); C3GeneralMon *y = mark(b); y->ability = GUARD; y->types[0] = y->types[1] = 6; y->max_hp = 200; y->hp = k % 2 ? 200 : 100; const unsigned hp = y->hp; tr_go(b);
            const unsigned g = count_text(b, "regained health!", 2), f = count_text(b, "HP is full!", 2), s = count_text(b, line, 2); CHECK(g + f + s == 1 && y->hp == hp && !hp_lost(b, 2) && (!g || !(k % 2)) && (!f || k % 2)); gifts += g; full += f; stopped += s;
            for (uint32_t e = 0; e < b->event_count; ++e) CHECK(b->events[e].kind != C3_GB_EVENT_HP || b->events[e].target != 2); }
        CHECK(gifts && full && stopped > 20);
    }
    /* Two-turn moves: nothing on the turn that charges (0x8000000 at
     * fn_802274F0 :16072), stopped on the one that strikes; SolarBeam in the
     * sun is stopped at once. */
    for (unsigned i = 0; i < 6; ++i) { static const uint16_t eff[6] = {39, 75, 145, 155, 151, 151}, id[6] = {13, 143, 130, 19, 76, 76}; typed_row(id[i], eff[i], 40, 3, 0, SURE); tr_set(b, 9990 + i, id[i]); C3GeneralMon *y = mark(b); y->ability = GUARD; y->types[0] = y->types[1] = 6;
        if (i == 5) { b->weather = 1; b->weather_turns = 5; }
        tr_go(b); CHECK(!hp_lost(b, 2) && count_text(b, line, -1) == (i == 5));
        if (i < 5) { tr_go(b); CHECK(!hp_lost(b, 2) && count_text(b, line, 2) == 1); } }
    {   /* Bide's stored blow; Pursuit at one who is leaving. */
        typed_row(HIT, 26, 1, 3, 0, SURE); tr_set(b, 9980, HIT); C3GeneralMon *x = lead(b), *y = mark(b); y->ability = GUARD; y->types[0] = y->types[1] = 6; typed_row(33, 0, 20, 3, 0, SURE); for (unsigned i = 0; i < 4; ++i) y->moves[i] = 33; x->max_hp = x->hp = 600; y->max_hp = y->hp = 600; b->follow[0] = 1;
        unsigned told = 0; for (unsigned t = 0; t < 4 && !told; ++t) { b->follow[0] = 1; tr_go(b); told = count_text(b, line, -1); CHECK(!hp_lost(b, 2)); } CHECK(told == 1 && count_text(b, "unleashed", -1) == 1);
        for (unsigned own = 0; own < 2; ++own) { typed_row(228, 128, 40, 3, 0, SURE); tr_set(b, 9981, 150); C3GeneralMon *gone = partner(b); gone->ability = own ? GUARD : 0; gone->types[0] = gone->types[1] = 6; b->link = 1;
            for (unsigned s = 0; s < 2; ++s) for (unsigned k = 0; k < b->party_count[s]; ++k) b->party[s][k].moves[1] = 150, b->party[s][k].pp[1] = 30;
            for (unsigned i = 0; i < 4; ++i) mark(b)->moves[i] = 228, mark(b)->pp[i] = 20;
            unsigned to = 0; while (to == b->active[0][0] || to == b->active[0][1]) ++to;
            C3GeneralCommand c[4] = {{0, 1, 0}, {1, (uint8_t)to, 0}, {0, 0, 1}, {0, 1, 2}}; const unsigned hp = gone->hp; CHECK(c3_general_battle_turn_link(b, &pack, c, error)); CHECK((gone->hp < hp) == !own && count_text(b, line, 1) == own); }
    }
    memcpy(chart, keep, sizeof keep);
}

/* Trace (fn_8022E1F8) and the pass that tells Intimidate and Trace once
 * everyone is in place (fn_8022FE80). */
static unsigned traced(const C3GeneralBattle *b, int pos) { return count_text(b, " TRACED\n", pos); }
static void check_trace(C3GeneralBattle *b)
{
    enum { TRACE = 0x24, INTIM = 0x16, DRIZZLE = 2, DROUGHT = 0x46, LEVI = 0x1A, TRUANT = 0x36 };
    uint8_t *species = pack.bytes + 128 + MOVES * 56, *hero = species + 1 * 284 + 0x32, *foe = species + 2 * 284 + 0x32; const uint8_t was[2] = {*hero, *foe};
    static const C3GeneralCommand go2 = {1, 2, 0}, stay = {0, 1, 0};
    typed_row(150, 85, 0, 0, 5, 0);
    {   /* The battle's start: weather from the fastest to the slowest (its
         * own stays), then all Intimidates, then all Traces, which make no
         * entrance; the shared roll last. */
        for (unsigned slow = 0; slow < 2; ++slow) { *hero = DRIZZLE; *foe = DROUGHT; make_party(party, 1, 50, 2, 0); if (slow) for (unsigned i = 0; i < 2; ++i) p16(party[i] + 0x8c + 10, 9);
            CHECK(c3_general_battle_begin(b, &pack, 0, party, 10060, error)); CHECK(b->weather == (slow ? 2 : 1) && b->weather_permanent && count_text(b, "made it rain!", -1) == 1 && count_text(b, "intensified", -1) == 1 && (text_at(b, "made it rain!") > text_at(b, "intensified")) == (int)slow); }
        for (uint32_t k = 0; k < 20; ++k) { *hero = TRACE; *foe = INTIM; make_party(party, 1, 50, 2, 0); p16(party[0] + 0x8c + 10, 200); p16(party[1] + 0x8c + 10, 180); CHECK(c3_general_battle_begin(b, &pack, 0, party, spread(k), error));
            CHECK(count_text(b, "Intimidate cuts", -1) == 4 && traced(b, 0) == 1 && traced(b, 1) == 1 && lead(b)->ability == INTIM && partner(b)->ability == INTIM && lead(b)->stages[0] == -2 && !mark(b)->stages[0] && !lead(b)->entrance && !mark(b)->entrance);
            int cut = -1; for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, "Intimidate cuts")) cut = (int)i;
            CHECK(text_at(b, " TRACED\n") > cut);
            C3BattleRng rng; uint16_t v = 0; c3_battle_rng_init(&rng, spread(k)); while (rng.draws < 4) CHECK(c3_battle_rng_next16(&rng, &v));
            CHECK(b->rng.draws == 4 && v == b->quick_claw_roll);   /* the foes' tie, two Traces, the roll */
        }
        *hero = was[0]; *foe = was[1];
    }
    {   /* A switch: one of the two foes, each about as often; the copy is told,
         * works, makes no entrance, and goes with its holder. */
        unsigned seen[2] = {0, 0};
        for (uint32_t k = 0; k < 40; ++k) {
            tr_set(b, spread(k), 150); C3GeneralMon *t = &b->party[0][2]; t->ability = TRACE; mark(b)->ability = INTIM; other_foe(b)->ability = LEVI; snprintf(mark(b)->name, sizeof mark(b)->name, "LEFT"); snprintf(other_foe(b)->name, sizeof other_foe(b)->name, "RIGHT");
            const C3GeneralCommand c[2] = {go2, stay}; CHECK(c3_general_battle_turn(b, &pack, c, error)); check_log(b, &pack);
            const unsigned right = count_text(b, "TRACED\nRIGHT's Levitate!", 0), left = count_text(b, "TRACED\nLEFT's Intimidate!", 0);
            CHECK(left + right == 1 && traced(b, -1) == 1 && t->ability == (left ? INTIM : LEVI) && t->own_ability == TRACE + 1 && !t->entrance && !count_text(b, "Intimidate cuts", -1) && !mark(b)->stages[0] && !other_foe(b)->stages[0]);
            seen[0] += left; seen[1] += right;
            const C3GeneralCommand d[2] = {{1, 0, 0}, stay}; CHECK(c3_general_battle_turn(b, &pack, d, error)); CHECK(!traced(b, -1) && t->ability == TRACE && !t->own_ability);
            CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(traced(b, 0) == 1);
        }
        CHECK(seen[0] > 10 && seen[1] > 10);
    }
    {   /* One draw even with one foe; none without Trace. */
        uint32_t end[2]; for (unsigned own = 0; own < 2; ++own) { tr_set(b, 10001, 150); other_foe(b)->hp = 0; b->party[1][2].hp = b->party[1][3].hp = 0; b->party[0][2].ability = own ? TRACE : LEVI;
            const C3GeneralCommand c[2] = {go2, stay}; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(traced(b, 0) == own); end[own] = (uint32_t)b->rng.draws; }
        CHECK(end[1] == end[0] + 1);
        /* A fainted foe is no choice. */
        for (uint32_t k = 0; k < 12; ++k) { tr_set(b, spread(k), 150); mark(b)->ability = LEVI; other_foe(b)->ability = INTIM; (k % 2 ? mark(b) : other_foe(b))->hp = 0; b->party_count[1] = 2; b->party[0][2].ability = TRACE; const C3GeneralCommand c[2] = {go2, stay}; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(count_text(b, k % 2 ? "'s Intimidate!" : "'s Levitate!", 0) == 1); }
    }
    {   /* Weather and Intimidate first; a traced Levitate works from there on, a traced Trace stays Trace. */
        tr_set(b, 10010, 150); b->party[0][2].ability = TRACE; mark(b)->ability = other_foe(b)->ability = LEVI; typed_row(151, 0, 40, 4, 0, 0); mark(b)->moves[0] = mark(b)->moves[1] = mark(b)->moves[2] = mark(b)->moves[3] = 151; mark(b)->hidden = other_foe(b)->hidden = 0;
        for (unsigned k = 0; k < 4; ++k) other_foe(b)->moves[k] = 151;
        partner(b)->ability = LEVI; const C3GeneralCommand c[2] = {go2, stay}; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(traced(b, 0) == 1 && !hp_lost(b, 0) && !hp_lost(b, 1) && count_text(b, "with Levitate!", -1) == 2);
        tr_set(b, 10011, 150); b->party[0][2].ability = TRACE; mark(b)->ability = other_foe(b)->ability = TRACE; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(count_text(b, "'s Trace!", 0) == 1 && b->party[0][2].ability == TRACE && traced(b, -1) == 1);
    }
    {   /* Gained in the battle it does nothing (no mark). */
        tr_set(b, 10020, 150); lead(b)->ability = TRACE; mark(b)->ability = LEVI; tr_go(b); CHECK(!traced(b, -1) && lead(b)->ability == TRACE);
        /* A mark without a foe waits, and is used at the next pass. */
        lead(b)->entrance = 2; static C3GeneralBattle m; m = *b; CHECK(c3_general_battle_hash(b) == c3_general_battle_hash(&m)); m.party[0][m.active[0][0]].entrance = 0; CHECK(c3_general_battle_hash(b) != c3_general_battle_hash(&m)); tr_go(b); CHECK(traced(b, 0) == 1 && !lead(b)->entrance);
        /* Its ability gone in between: not told; back again: told. */
        lead(b)->ability = LEVI; lead(b)->entrance = 2; tr_go(b); CHECK(!traced(b, -1) && lead(b)->entrance == 2); lead(b)->ability = TRACE; tr_go(b); CHECK(traced(b, 0) == 1);
        /* It does not wait on the bench. */
        tr_set(b, 10021, 150); C3GeneralMon *x = lead(b); x->ability = LEVI; x->entrance = 2; const C3GeneralCommand c[2] = {go2, stay}; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(!x->entrance);
    }
    {   /* The turn's end: everyone is sent out before Intimidate, and Trace
         * comes after it. The hero's side fills up first. */
        typed_row(120, 7, 250, 0, 6, 0);
        for (unsigned choose = 0; choose < 2; ++choose) {
            tr_set(b, 10030, 150); for (unsigned i = 0; i < b->party_count[0]; ++i) b->party[0][i].moves[0] = 120; C3GeneralMon *x = lead(b); x->stats[1] = 60000; mark(b)->hp = other_foe(b)->hp = partner(b)->hp = 5;
            for (unsigned i = 2; i < b->party_count[0]; ++i) b->party[0][i].ability = INTIM;
            b->party[1][2].ability = TRACE; b->party[1][3].ability = LEVI; b->party[1][2].stages[0] = b->party[1][3].stages[0] = 0; b->choose_replace = (uint8_t)choose; b->party[0][2].hp = 999;
            const C3GeneralCommand c[2] = {{0, 0, 2}, stay}; CHECK(c3_general_battle_turn(b, &pack, c, error));
            if (choose) { CHECK(b->replace_pending && !count_text(b, "Intimidate cuts", -1)); uint8_t pick[2] = {2, 2}; CHECK(c3_general_battle_replace(b, &pack, pick, error)); }
            CHECK(!b->replace_pending && b->party[1][2].hp && b->party[1][3].hp && count_text(b, "Intimidate cuts", 2) == 1 && count_text(b, "Intimidate cuts", 3) == 1 && mark(b)->stages[0] == -1 && other_foe(b)->stages[0] == -1);
            CHECK(traced(b, -1) == 1 && count_text(b, "'s Intimidate!", -1) == 1 && text_at(b, " TRACED\n") > text_at(b, "Intimidate cuts")); int last = -1; for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, "sent out") || strstr(b->events[i].text, "Go!")) last = (int)i; CHECK(last >= 0 && text_at(b, "Intimidate cuts") > last);
        }
    }
    {   /* The hero's choice falls to Spikes: a foe's Intimidate waits for the
         * next one, and lowers it. */
        typed_row(152, 0, 40, 0, 6, 0); tr_set(b, 10035, 150); C3GeneralMon *y = mark(b); y->moves[0] = y->moves[1] = y->moves[2] = y->moves[3] = 150; lead(b)->hp = 5; other_foe(b)->hp = 5; other_foe(b)->max_hp = 999; b->party[1][2].ability = b->party[1][3].ability = INTIM; b->choose_replace = 1; b->spikes[0] = 1;
        CHECK(b->party_count[0] >= 3); b->party_count[0] = 4; b->party[0][3] = b->party[0][2]; b->party[0][3].party_slot = 3; b->party[0][2].hp = 1; partner(b)->moves[1] = 152; partner(b)->ability = LEVI; for (unsigned i = 0; i < 4; ++i) b->party[0][i].stages[0] = 0;
        const C3GeneralCommand c[2] = {{0}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(b->replace_pending == 1 && other_foe(b)->hp == 0);
        uint8_t pick[2] = {2, 2}; CHECK(c3_general_battle_replace(b, &pack, pick, error)); CHECK(b->replace_pending == 1 && !b->party[0][2].hp && other_foe(b)->hp && !count_text(b, "Intimidate cuts", -1));
        pick[0] = pick[1] = 3; CHECK(c3_general_battle_replace(b, &pack, pick, error)); CHECK(!b->replace_pending && lead(b)->stages[0] < 0 && count_text(b, "Intimidate cuts", 0) >= 1 && count_text(b, "Intimidate cuts", 1) >= 1);
    }
    {   /* Dragged out by Roar, or sent by Baton Pass (with and without the
         * hero's choice): at the end of that action, before the next. */
        typed_row(151, 28, 0, 0, 0, 0); typed_row(226, 127, 0, 0, 5, 0);
        tr_set(b, 10040, 151); for (unsigned i = 2; i < b->party_count[1]; ++i) b->party[1][i].ability = TRACE; lead(b)->ability = LEVI; partner(b)->ability = LEVI; b->party[1][b->active[1][0]].level = lead(b)->level; tr_go(b);
        CHECK(count_text(b, "dragged out", -1) == 1 && traced(b, 2) == 1 && text_at(b, " TRACED\n") > text_at(b, "dragged out") && text_at(b, " TRACED\n") < event_at(b, C3_GB_EVENT_MOVE, 1, 0));
        for (unsigned choose = 0; choose < 2; ++choose) { tr_set(b, 10041, 226); b->party[0][2].ability = TRACE; mark(b)->ability = other_foe(b)->ability = LEVI; b->choose_replace = (uint8_t)choose; tr_go(b);
            if (choose) { CHECK(b->replace_pending && !traced(b, -1)); const uint8_t pick[2] = {2, 2}; CHECK(c3_general_battle_replace(b, &pack, pick, error)); }
            CHECK(traced(b, 0) == 1); for (unsigned q = 1; q < 4; ++q) CHECK(text_at(b, " TRACED\n") < event_at(b, C3_GB_EVENT_MOVE, q, 0)); }
    }
    {   /* One that Spikes fell: neither. A traced Truant acts first. */
        tr_set(b, 10050, 150); b->party[0][2].ability = TRACE; b->party[0][2].hp = 1; b->spikes[0] = 1; const C3GeneralCommand c[2] = {go2, stay}; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(!traced(b, -1));
        tr_set(b, 10051, 150); b->party[0][2].ability = TRACE; mark(b)->ability = other_foe(b)->ability = TRUANT; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(traced(b, 0) == 1 && b->party[0][2].ability == TRUANT);
    }
}

/* Protect, Detect and Endure (fn_8021D224): each that worked halves the
 * chance of the next, whichever it is; a failure or another move starts
 * over; the last to act always fails, for the one draw all the same. */
static void sh_set(C3GeneralBattle *b, uint32_t seed, uint16_t move, unsigned row, uint16_t last)
{ tr_set(b, seed, move); lead(b)->shielded = (uint8_t)row; lead(b)->last_move = lead(b)->carried = last; }
static void check_shield(C3GeneralBattle *b)
{
    static const uint16_t kin[3] = {182, 197, 203}; static const char *const said[2] = {"HERO protected itself!", "HERO braced itself!"};
    static C3GeneralBattle m; uint8_t *rows = pack.bytes + 128;
    typed_row(150, 85, 0, 0, 5, 0); typed_row(33, 0, 10, 0, 0, 0); for (unsigned i = 0; i < 3; ++i) { typed_row(kin[i], i == 2 ? 116 : 111, 0, 0, 5, 0); rows[kin[i] * 56] = 3; rows[kin[i] * 56 + 1] = 10; } rows[33 * 56 + 7] = 1;
    for (unsigned n = 0; n < 4; ++n) for (unsigned i = 0; i < 3; ++i) {   /* the odds */
        unsigned ok = 0; const unsigned turns = 400, want = turns >> n;
        for (uint32_t k = 0; k < turns; ++k) {
            sh_set(b, spread(k + n * 1000 + i * 5000), kin[i], n, kin[(i + k) % 3]); tr_go(b);
            const unsigned up = count_text(b, said[i == 2], 0), down = count_text(b, "But it failed!", 0), line = (unsigned)event_at(b, C3_GB_EVENT_MOVE, 0, 0);
            CHECK(up + down == 1 && lead(b)->shielded == (up ? n < 3 ? n + 1 : 3 : 0) && lead(b)->pp[0] == 29 && lead(b)->last_move == kin[i]);
            CHECK(b->events[line].play_by == up); ok += up;
        }
        CHECK(n ? ok > want * 2 / 3 && ok < want * 4 / 3 : ok >= turns - 1);
    }
    {   /* The roll itself: the same draw decides every count, 0xFFFF >> n. */
        for (uint32_t k = 0; k < 60; ++k) { unsigned up[4]; uint64_t drew[4]; for (unsigned n = 0; n < 4; ++n) { sh_set(b, spread(k + 20000), 182, n, 182); tr_go(b); up[n] = lead(b)->shielded != 0; drew[n] = b->rng.draws; }
            CHECK(up[0] >= up[1] && up[1] >= up[2] && up[2] >= up[3] && drew[0] == drew[1] && drew[1] == drew[2] && drew[2] == drew[3]); }
    }
    {   /* One draw, worked or not, and as the last to act too. */
        sh_set(b, 10100, 150, 0, 0); tr_go(b); const uint64_t none = b->rng.draws;
        sh_set(b, 10100, 182, 0, 0); tr_go(b); CHECK(b->rng.draws == none + 1 && lead(b)->shielded == 1);
        for (unsigned way = 0; way < 4; ++way) { sh_set(b, 10101, 150, 0, 0); rows[182 * 56] = way ? 0 : 3; lead(b)->moves[0] = 182; lead(b)->stats[5] = 0;
            if (way == 2) { mark(b)->hp = other_foe(b)->hp = 1; partner(b)->hp = 0; other_foe(b)->hp = 0; lead(b)->stats[5] = 90; }   /* someone is left */
            if (way == 3) { mark(b)->moves[0] = 150; lead(b)->shielded = 2; lead(b)->last_move = lead(b)->carried = 182; }
            tr_go(b); const int up = way == 0 || way == 2; CHECK(count_text(b, "HERO protected itself!", 0) == (unsigned)up && count_text(b, "But it failed!", 0) == (unsigned)!up && lead(b)->shielded == up); }
        rows[182 * 56] = 3;
    }
    {   /* Another move between, a turn it could not move, an item turn. */
        sh_set(b, 10110, 33, 3, 182); lead(b)->pp[0] = 30; tr_go(b); CHECK(lead(b)->shielded == 3 && lead(b)->last_move == 33);   /* left standing */
        lead(b)->moves[0] = 182; tr_go(b); CHECK(lead(b)->shielded == 1 && count_text(b, "HERO protected itself!", 0) == 1);
        unsigned fresh = 0; for (uint32_t k = 0; k < 30; ++k) { sh_set(b, spread(k + 30000), 182, 3, 0xFFFF); tr_go(b); fresh += lead(b)->shielded == 1; } CHECK(fresh >= 29);
        sh_set(b, 10111, 182, 2, 182); lead(b)->flinch = 1; tr_go(b); CHECK(lead(b)->last_move == 0xFFFF && lead(b)->shielded == 2 && !count_text(b, "protected", 0));
        const C3GeneralCommand away[2] = {{1, 2, 0}, {0, 1, 0}}; sh_set(b, 10112, 182, 2, 182); CHECK(c3_general_battle_turn(b, &pack, away, error)); CHECK(!b->party[0][0].shielded && !b->party[0][0].carried && !lead(b)->shielded);
    }
    {   /* What another move calls counts as itself (status 0xF1). */
        typed_row(214, 97, 0, 0, 5, 0); rows[182 * 56 + 15] = 1; unsigned third = 0;
        for (uint32_t k = 0; k < 60; ++k) { sh_set(b, spread(k + 50000), 214, 0, 0); lead(b)->moves[1] = 182; lead(b)->pp[1] = 10; lead(b)->moves[2] = lead(b)->moves[3] = 0; lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 7; tr_go(b);
            CHECK(lead(b)->last_move == 214 && lead(b)->carried == 182 && lead(b)->shielded == 1); tr_go(b); third += lead(b)->shielded == 2; CHECK(lead(b)->shielded == 2 || !lead(b)->shielded); }
        CHECK(third > 15 && third < 45);
        sh_set(b, 10130, 214, 0, 0); tr_go(b); CHECK(lead(b)->last_move == 214 && lead(b)->carried == 214 && count_text(b, "But it failed!", 0) == 1);   /* awake */
        sh_set(b, 10131, 33, 0, 0); tr_go(b); CHECK(lead(b)->carried == 33); lead(b)->flinch = 1; tr_go(b); CHECK(lead(b)->carried == 0xFFFF);
        n_row(14, 50, 5); typed_row(289, 195, 0, 0, 5, 0); rows[289 * 56] = 4; tr_set(b, 10132, 14); lead(b)->last_move = 77; lead(b)->carried = 78; foes_use(b, 289); tr_go(b);
        CHECK(count_text(b, "SNATCHED", 0) == 2 && lead(b)->last_move == 77 && lead(b)->carried == 78 && (mark(b)->carried == 14 || other_foe(b)->carried == 14));
        { const uint64_t h = c3_general_battle_hash(b); lead(b)->carried = 79; CHECK(c3_general_battle_hash(b) != h); }
    }
    {   /* A failed one guards nothing: the foe's hit lands. */
        unsigned hit = 0, held = 0; for (uint32_t k = 0; k < 40; ++k) { sh_set(b, spread(k + 40000), 182, 1, 182); foes_use(b, 33); mark(b)->pp[0] = 30; tr_go(b); const int down = count_text(b, "But it failed!", 0) != 0;
            if (down) CHECK(!lead(b)->protect); else CHECK(!hp_lost(b, 0)); hit += down && hp_lost(b, 0); held += !down; } CHECK(hit > 3 && held > 5);
    }
    {   /* The linked consoles compare it. */
        sh_set(b, 10120, 182, 1, 182); c3_general_battle_mirror(b, &m); CHECK(c3_general_battle_hash(&m) == c3_general_battle_hash(&m)); const uint64_t h = c3_general_battle_hash(b); lead(b)->shielded = 2; CHECK(c3_general_battle_hash(b) != h); }
}

/* Held items in the hit check, the critical check and the damage. A hit with
 * the item equals the same draws without it on the stat it stands for. */
static struct { uint16_t item, species, stat; uint8_t foe, special, off; } hi;
static void hi_bare(C3GeneralBattle *b)
{
    lead(b)->stats[1] = lead(b)->stats[3] = 217; mark(b)->stats[2] = mark(b)->stats[4] = 131;
    mark(b)->types[0] = mark(b)->types[1] = 9; lead(b)->types[0] = lead(b)->types[1] = 9;
    b->info.soul_dew = !hi.off;
}
static void hi_item(C3GeneralBattle *b)
{
    C3GeneralMon *m; hi_bare(b); m = hi.foe ? mark(b) : lead(b);
    m->held_item = hi.item; if (hi.species) m->species = hi.species;
}
static void hi_stat(C3GeneralBattle *b)
{
    hi_bare(b); (hi.foe ? mark(b) : lead(b))->stats[(hi.special ? 3 : 1) + hi.foe] = hi.stat;
}
static void hi_gone(C3GeneralBattle *b) { hi_item(b); (hi.foe ? mark(b) : lead(b))->knocked_off = 1; }
static void hi_same(C3GeneralBattle *b, uint16_t move, Prep one, Prep two)
{
    for (uint32_t k = 0; k < 6; ++k) {
        unsigned v = hit_with(b, spread(k), move, one); const unsigned long long n = b->rng.draws;
        CHECK(v > 0 && hit_with(b, spread(k), move, two) == v && b->rng.draws == n);
    }
}
static unsigned hi_hp; static uint16_t hi_own; static uint8_t hi_protect;
static void hi_frail(C3GeneralBattle *b) { hi_bare(b); mark(b)->hp = (uint16_t)hi_hp; mark(b)->protect = hi_protect; mark(b)->held_item = hi_own; strcpy(mark(b)->item_name, hi_own ? "FOCUS BAND" : ""); }
static void hi_dizzy(C3GeneralBattle *b) { hi_item(b); lead(b)->confusion = 5; lead(b)->stats[2] = 131; if (hi.off) b->screens[0][0] = 5; }
static void hi_dizzy_stat(C3GeneralBattle *b) { hi_bare(b); lead(b)->confusion = 5; lead(b)->stats[1] = hi.stat; lead(b)->stats[2] = 131; }
static void hi_dizzy_frail(C3GeneralBattle *b) { hi_dizzy_stat(b); lead(b)->hp = 3; lead(b)->held_item = 196; }
static unsigned hi_self(const C3GeneralBattle *b)
{
    for (uint32_t i = 0; i < b->event_count; ++i) if (b->events[i].kind == C3_GB_EVENT_HP && b->events[i].target == 0 && !b->events[i].part_by) return b->events[i].damage;
    return 0;
}
static void hi_eyes(C3GeneralBattle *b) { hi_bare(b); mark(b)->held_item = hi.item; }
static void hi_crit(C3GeneralBattle *b) { hi_item(b); b->info.critical = 1; }
static void check_held_items(C3GeneralBattle *b)
{
    static const uint8_t of[18][3] = {{188, 6, 10}, {199, 8, 10}, {203, 4, 10}, {204, 5, 10}, {205, 12, 10}, {206, 17, 10}, {207, 1, 10}, {208, 13, 10}, {209, 11, 10},
        {210, 2, 10}, {211, 3, 10}, {212, 15, 10}, {213, 7, 10}, {214, 14, 10}, {215, 10, 10}, {216, 16, 10}, {217, 0, 10}, {220, 11, 5}};
    for (unsigned i = 0; i < 18; ++i) {
        memset(&hi, 0, sizeof hi); hi.item = of[i][0]; hi.special = of[i][1] >= 10; hi.stat = (uint16_t)(217u * (100u + of[i][2]) / 100u);
        typed_row(153, 0, 120, of[i][1], 0, 0); hi_same(b, 153, hi_item, hi_stat);
        CHECK(hit_with(b, 200, 153, hi_item) > hit_with(b, 200, 153, hi_bare));
        hi_same(b, 153, hi_gone, hi_bare);   /* knocked off */
        typed_row(153, 0, 120, of[i][1] == 6 ? 5 : 6, 0, 0); hi_same(b, 153, hi_item, hi_bare);   /* another type */
    }
    /* The ones for a species: who holds it, its number and what its stat
     * becomes; nothing on the other side of the formula or for another. */
    static const struct { uint16_t item, species; uint8_t foe, special; uint16_t stat; } own[] = {
        {191, 407, 0, 1, 325}, {191, 408, 0, 1, 325}, {191, 407, 1, 1, 196}, {191, 408, 1, 1, 196}, {192, 373, 0, 1, 434}, {193, 373, 1, 1, 262},
        {202, 25, 0, 1, 434}, {223, 132, 1, 0, 262}, {224, 104, 0, 0, 434}, {224, 105, 0, 0, 434}};
    for (unsigned i = 0; i < sizeof own / sizeof *own; ++i) {
        memset(&hi, 0, sizeof hi); hi.item = own[i].item; hi.species = own[i].species; hi.foe = own[i].foe; hi.special = own[i].special; hi.stat = own[i].stat;
        typed_row(153, 0, 120, hi.special ? 16 : 1, 0, 0); hi_same(b, 153, hi_item, hi_stat); hi_same(b, 153, hi_gone, hi_bare);
        if (hi.item == 191) { hi.off = 1; hi_same(b, 153, hi_item, hi_bare); hi.off = 0; }
        else { hi.foe ^= 1; hi_same(b, 153, hi_item, hi_bare); hi.foe ^= 1; }
        typed_row(153, 0, 120, hi.special ? 1 : 16, 0, 0); hi_same(b, 153, hi_item, hi_bare);
        typed_row(153, 0, 120, hi.special ? 16 : 1, 0, 0); hi.species = 30; hi_same(b, 153, hi_item, hi_bare);
    }
    {   /* Critical hits: 1 in 16, 8, 4: none, the lens, the two that are a species' own. */
        static const struct { uint16_t item, species, lo, hi; } c[] = {{0, 0, 10, 45}, {198, 0, 48, 100}, {222, 113, 110, 180}, {225, 83, 110, 180}, {222, 83, 10, 45}, {225, 113, 10, 45}};
        typed_row(153, 0, 40, 1, 0, 0);
        for (unsigned i = 0; i < 6; ++i) { unsigned n = 0;
            memset(&hi, 0, sizeof hi); hi.item = c[i].item; hi.species = c[i].species;
            for (uint32_t k = 0; k < 480; ++k) { hit_with(b, spread(k), 153, hi_crit); n += count_text(b, "A critical hit!", 2) != 0; }
            CHECK(n >= c[i].lo && n <= c[i].hi);
        }
    }
    {   /* BrightPowder 90, Lax Incense 95 in a hundred on the target: each miss
         * without one stays a miss. */
        unsigned miss[3] = {0};
        typed_row(153, 0, 40, 1, 0, 100);
        for (uint32_t k = 0; k < 400; ++k) for (unsigned i = 0; i < 3; ++i) { hi.item = i == 0 ? 0 : i == 1 ? 221 : 179; miss[i] += hit_with(b, spread(k), 153, hi_eyes) == 0; }
        CHECK(!miss[0] && miss[1] >= 8 && miss[1] <= 34 && miss[2] >= 24 && miss[2] <= 58 && miss[2] > miss[1]);
    }
    /* Endure: 1 HP and its line, after the critical one and before the
     * type's; a set amount and a one-hit KO too. */
    memset(&hi, 0, sizeof hi); hi_protect = 2; hi_own = 0;
    typed_row(153, 0, 120, 1, 0, 0); typed_row(154, 130, 1, 1, 0, 0); typed_row(155, 38, 1, 1, 0, 30); typed_row(156, 101, 40, 1, 0, 0); typed_row(157, 29, 40, 1, 0, 0); typed_row(158, 44, 40, 1, 0, 0);
    for (unsigned i = 0; i < 4; ++i) for (hi_hp = 1; hi_hp <= 20; hi_hp += 19) { unsigned seen = 0;
        for (uint32_t k = 0; k < 12; ++k) { hit_with(b, spread(k), (uint16_t)(153 + i), hi_frail);
            const int at = text_at(b, "Foe FOE ENDURED the hit!");
            if (at < 0) { CHECK(i == 2 && mark(b)->hp == hi_hp); continue; }
            ++seen; CHECK(at > 0 && b->events[at - 1].kind == C3_GB_EVENT_HP && mark(b)->hp == 1 && text_at(b, "one-hit KO") < 0 && text_at(b, "fainted!") < 0 && b->events[at - 1].damage == hi_hp - 1u);
        }
        CHECK(i == 2 ? seen > 0 : seen == 12);
    }
    hi_hp = 500; hit_with(b, 5, 153, hi_frail); CHECK(mark(b)->hp < 500 && text_at(b, "ENDURED") < 0);
    /* Endure ends a series, at its first hit here; the band does not. */
    hi_hp = 5;
    for (uint32_t k = 0; k < 12; ++k) for (uint16_t id = 157; id <= 158; ++id) {
        hit_with(b, spread(k), id, hi_frail); const int at = text_at(b, "Hit 1 time(s)!");
        CHECK(at > 0 && text_at(b, "ENDURED") == at - 1 && mark(b)->hp == 1);
    }
    hi_protect = 0; hi_own = 196;
    {   unsigned held = 0, on = 0, waits = 0;
        for (uint32_t k = 0; k < 400; ++k) { hi_hp = 20;
            hit_with(b, spread(k), 153, hi_frail); const int at = text_at(b, "Foe FOE hung on by\nusing its FOCUS BAND!"), one = mark(b)->hp == 1;
            CHECK((at > 0) == one && one == (text_at(b, "fainted!") < 0)); held += (unsigned)one;
            hit_with(b, spread(k), 157, hi_frail);
            if (text_at(b, "hung on by") > 0) { const int n = text_at(b, "time(s)!"); CHECK(n == text_at(b, "hung on by") + 1 && mark(b)->hp == 1); on += b->events[n].text[4] > '1'; ++waits; }
        }
        /* 10 in a hundred: 400 fixed seeds, pinned. */
        CHECK(held == 38 && waits && on == waits);
        /* One more draw for every hit it could be asked for, lethal or not. */
        hi_hp = 900; hit_with(b, 9, 153, hi_frail); const unsigned long long with = b->rng.draws;
        hi_own = 0; hit_with(b, 9, 153, hi_frail); CHECK(b->rng.draws + 1 == with);
    }
    {   /* A confused Pokemon's blow at itself: the whole formula with its item
         * and its own Reflect, a random factor, the bar before the line. */
        unsigned hits = 0, least = 999, most = 0, kept = 0; const uint32_t top = 238u * 40u * 22u / 131u / 50u + 2u;
        typed_row(153, 0, 40, 1, 0, 0); memset(&hi, 0, sizeof hi); hi.item = 217; hi.stat = 238;
        for (uint32_t k = 0; k < 400; ++k) {
            hi.off = 0; hit_with(b, spread(k), 153, hi_dizzy); const int at = text_at(b, "It hurt itself in its confusion!");
            if (at < 0) continue;
            const unsigned v = hi_self(b);
            CHECK(b->events[at - 1].kind == C3_GB_EVENT_HP && text_at(b, "HERO fainted!") < 0); ++hits; if (v < least) least = v;
            if (v > most) most = v;
            hit_with(b, spread(k), 153, hi_dizzy_stat); CHECK(hi_self(b) == v);
            hi.off = 1; hit_with(b, spread(k), 153, hi_dizzy); const unsigned half = hi_self(b); CHECK(half >= (top / 3u * 2u) * 85u / 100u && half < v); hi.off = 0;
            hit_with(b, spread(k), 153, hi_dizzy_frail); const int hung = text_at(b, "HERO hung on by\nusing its FOCUS BAND!");
            /* A foe strikes later on. */
            CHECK(hung < 0 ? hi_self(b) > 3 && text_at(b, "HERO fainted!") > 0 : hi_self(b) == 2 && b->events[hung - 1].text[0] == 'I'); kept += hung >= 0;
        }
        CHECK(hits >= 100 && least == top * 85u / 100u && most == top && kept);
    }
}
/* LEFTOVERS, SHELL BELL, KING'S ROCK, and what a fainted foe pays. */
static uint16_t ki_item; static unsigned ki_hp, ki_foe_hp; static uint8_t ki_ability, ki_off;
static void ki_user(C3GeneralBattle *b)
{
    hi_bare(b); lead(b)->held_item = ki_item; lead(b)->hp = (uint16_t)ki_hp; lead(b)->knocked_off = ki_off; mark(b)->hp = (uint16_t)ki_foe_hp; mark(b)->ability = ki_ability;
    strcpy(lead(b)->item_name, ki_item == 219 ? "SHELL BELL" : ki_item == 200 ? "LEFTOVERS" : "");
}
static uint16_t xp_item[4]; static uint8_t xp_met, xp_level[4], xp_foreign[4], xp_shadow, xp_bonus, xp_down; static uint16_t xp_evs[6];
static uint32_t xp_was[4];
static void xp_turn(C3GeneralBattle *b)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    setup(b, 7, sp, 4); lead(b)->moves[0] = 153; b->party[1][b->active[1][1]].hp = 0; b->party[1][b->active[1][1]].paid = 1;
    b->info.get_exp = 1; b->info.exp_bonus = xp_bonus; mark(b)->hp = 1; mark(b)->participated = xp_met; mark(b)->base_exp = 151; mark(b)->level = 33;
    for (unsigned i = 0; i < 4; ++i) { C3GeneralMon *m = &b->party[0][i]; m->held_item = xp_item[i]; m->level = xp_level[i]; m->foreign = xp_foreign[i]; memcpy(m->evs, xp_evs, sizeof m->evs); if (xp_down >> i & 1u) m->hp = 0; xp_was[i] = m->exp; }
    if (xp_shadow) { C3GeneralMon *m = &b->party[0][1]; m->shadow = 1; m->dp_max = 100; m->dp = xp_shadow; }
    foes_use(b, 150); C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
    b->party[0][1].moves[1] = 150;
    CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(!mark(b)->hp);
}
static unsigned xp_got(const C3GeneralBattle *b, unsigned i) { return b->party[0][i].exp - xp_was[i]; }
static int xp_is(const C3GeneralBattle *b, unsigned p, unsigned q, unsigned r, unsigned s)
{ return xp_got(b, 0) == p && xp_got(b, 1) == q && xp_got(b, 2) == r && xp_got(b, 3) == s; }
static void check_kept_items(C3GeneralBattle *b)
{
    uint8_t *rows = pack.bytes + 128;
    typed_row(150, 85, 0, 0, 5, 0);
    /* Shell Bell: an eighth of the HP the strike took, at least 1; the bar,
     * then the line; not to a full user, a lost item or for a miss. */
    ki_item = 219; ki_hp = 500; ki_foe_hp = 900; ki_ability = 0; ki_off = 0; typed_row(153, 0, 120, 1, 0, 0);
    for (uint32_t k = 0; k < 8; ++k) {
        const unsigned v = hit_with(b, spread(k), 153, ki_user); const int at = text_at(b, "HERO's SHELL BELL\nrestored its HP a little!");
        CHECK(v > 40 && at > 0 && b->events[at - 1].kind == C3_GB_EVENT_HP && b->events[at - 1].hp[0] == 500 + v / 8 && b->events[at - 1].target == 0);
    }
    ki_foe_hp = 5; hit_with(b, 1, 153, ki_user); { const int at = text_at(b, "SHELL BELL"); CHECK(at > text_at(b, "fainted!") && text_at(b, "fainted!") > 0 && b->events[at - 1].hp[0] == 501); }
    ki_foe_hp = 900; ki_hp = 999; hit_with(b, 1, 153, ki_user); CHECK(text_at(b, "SHELL BELL") < 0);
    ki_hp = 500; ki_off = 1; hit_with(b, 1, 153, ki_user); CHECK(text_at(b, "SHELL BELL") < 0); ki_off = 0;
    ki_hp = 998; hit_with(b, 1, 153, ki_user); { const int at = text_at(b, "SHELL BELL"); CHECK(at > 0 && b->events[at - 1].hp[0] == 999); }
    ki_hp = 500; typed_row(154, 44, 40, 1, 0, 0); hit_with(b, 1, 154, ki_user); CHECK(count_text(b, "SHELL BELL", 0) == 2 && text_at(b, "time(s)!") > text_at(b, "SHELL BELL"));
    typed_row(155, 0, 40, 1, 0, 1); { unsigned miss = 0; for (uint32_t k = 0; k < 6; ++k) { const unsigned v = hit_with(b, spread(k), 155, ki_user); CHECK((text_at(b, "SHELL BELL") > 0) == (v > 0)); miss += !v; } CHECK(miss); }
    /* Recoil that downs the user first: the bell is silent. */
    typed_row(156, 48, 120, 1, 0, 0); ki_hp = 1; hit_with(b, 1, 156, ki_user); CHECK(!b->party[0][0].hp && text_at(b, "HERO fainted!") > 0 && text_at(b, "SHELL BELL") < 0);
    /* King's Rock: one draw for a marked move that took HP, 10 in 100 that
     * the target does not act; Inner Focus and Shield Dust stop it. */
    ki_item = 187; ki_hp = 999; typed_row(153, 0, 40, 1, 0, 0);
    {   unsigned n[4] = {0}, two = 0;
        for (uint32_t k = 0; k < 300; ++k) {
            rows[153 * 56 + 11] = 0; ki_ability = 0; hit_with(b, spread(k), 153, ki_user); const unsigned long long none = b->rng.draws; n[0] += text_at(b, "flinched!") > 0;
            rows[153 * 56 + 11] = 1; hit_with(b, spread(k), 153, ki_user); const int f = text_at(b, "Foe FOE flinched!") > 0; n[1] += (unsigned)f; CHECK(f || b->rng.draws == none + 1);
            ki_ability = 0x27; hit_with(b, spread(k), 153, ki_user); n[2] += text_at(b, "flinched!") > 0; CHECK(b->rng.draws == none + 1 && text_at(b, "prevents") < 0);
            ki_ability = 0x13; hit_with(b, spread(k), 153, ki_user); n[3] += text_at(b, "flinched!") > 0;
            ki_ability = 0; ki_off = 1; hit_with(b, spread(k), 153, ki_user); CHECK(b->rng.draws == none && text_at(b, "flinched!") < 0); ki_off = 0;
        }
        CHECK(!n[0] && n[1] >= 14 && n[1] <= 48 && !n[2] && !n[3]);
        /* Nothing taken (False Swipe on 1 HP): no draw. */
        typed_row(157, 101, 40, 1, 0, 0); ki_foe_hp = 1; hit_with(b, 3, 157, ki_user); two = (unsigned)b->rng.draws; rows[157 * 56 + 11] = 1; hit_with(b, 3, 157, ki_user); CHECK(b->rng.draws == two && mark(b)->hp == 1); ki_foe_hp = 900;
        /* A double strike asks at each and once more. */
        rows[154 * 56 + 11] = 0; ki_ability = 0x27; hit_with(b, 3, 154, ki_user); two = (unsigned)b->rng.draws; rows[154 * 56 + 11] = 1; hit_with(b, 3, 154, ki_user); CHECK(b->rng.draws == two + 3u);
        rows[153 * 56 + 11] = rows[154 * 56 + 11] = 0;
    }
    /* Leftovers: max HP/16 (62 of 999), before Leech Seed and poison. */
    ki_item = 200; ki_ability = 0;
    static const struct { uint16_t hp, to; } eats[] = {{500, 562}, {990, 999}, {999, 0}};
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned sp[4] = {90, 1, 2, 3}; setup(b, 5, sp, 2); lead(b)->moves[0] = 150; foes_use(b, 150);
        ki_hp = eats[i].hp; ki_foe_hp = 900; ki_user(b); lead(b)->status = C3_GB_POISON; C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}}; b->party[0][b->active[0][1]].moves[1] = 150;
        CHECK(c3_general_battle_turn(b, &pack, c, error)); const int at = text_at(b, "HERO's LEFTOVERS\nrestored its HP a little!");
        CHECK(eats[i].to ? at > 0 && b->events[at - 1].kind == C3_GB_EVENT_HP && b->events[at - 1].hp[0] == eats[i].to && text_at(b, "hurt by its poison") > at && lead(b)->held_item == 200 : at < 0);
    }
    /* EXP. Points: 151 * 33 / 7 = 711. */
    typed_row(153, 0, 120, 1, 0, 0);
    memset(xp_item, 0, sizeof xp_item); memset(xp_foreign, 0, sizeof xp_foreign); memset(xp_level, 40, sizeof xp_level); xp_shadow = xp_bonus = xp_down = 0; xp_met = 3;
    xp_turn(b); CHECK(xp_is(b, 355, 355, 0, 0) && text_at(b, "HERO gained\n355 EXP. Points!") > 0);
    xp_bonus = 1; xp_turn(b); CHECK(xp_is(b, 532, 532, 0, 0));
    xp_met = 1; xp_turn(b); CHECK(xp_is(b, 1066, 0, 0, 0)); xp_bonus = 0;
    xp_met = 7; xp_turn(b); CHECK(xp_is(b, 237, 237, 237, 0)); xp_down = 4; xp_turn(b); CHECK(xp_is(b, 355, 355, 0, 0)); xp_down = 0; xp_met = 3;
    /* A share on the bench, two of them, one that also fought, a fainted one. */
    xp_item[3] = 182; xp_turn(b); CHECK(xp_is(b, 177, 177, 0, 355));
    {   /* Paid once: the turns after, with the foe still in its place, give nothing. */
        const unsigned sp[4] = {90, 1, 2, 3}; setup(b, 8, sp, 4); lead(b)->moves[0] = 150; b->party[0][b->active[0][1]].moves[1] = 150; foes_use(b, 150); mark(b)->hp = 0; mark(b)->participated = 3; b->info.get_exp = 1; b->party[0][3].held_item = 182;
        C3GeneralCommand c[2] = {{0, 0, 3}, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error)); const uint32_t once = b->party[0][3].exp; CHECK(count_text(b, "EXP. Points!", -1) == 3);
        c[0].slot = 0; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(b->party[0][3].exp == once && count_text(b, "EXP. Points!", -1) == 0 && b->outcome == C3_GB_RUNNING);
    }
    xp_down = 8; xp_turn(b); CHECK(xp_is(b, 355, 355, 0, 0)); xp_down = 0;
    xp_item[2] = 182; xp_turn(b); CHECK(xp_is(b, 177, 177, 177, 177)); xp_item[2] = 0; xp_item[0] = 182; xp_turn(b); CHECK(xp_is(b, 177 + 177, 177, 0, 177));
    xp_met = 0; xp_turn(b); CHECK(xp_is(b, 177, 0, 0, 177)); xp_met = 3; xp_item[0] = xp_item[3] = 0;
    /* A Lucky Egg, another trainer's, and both with the trainer's x1.5. */
    xp_item[0] = 197; xp_foreign[1] = 1; xp_turn(b); CHECK(xp_is(b, 532, 532, 0, 0) && count_text(b, "gained a boosted\n532 EXP", -1) == 1);
    xp_foreign[0] = 1; xp_bonus = 1; xp_turn(b); CHECK(xp_is(b, 1197, 798, 0, 0)); xp_foreign[0] = xp_foreign[1] = 0; xp_bonus = 0;
    /* Effort: 2 Speed (the fixture's), twice with a Macho Brace, and to a
     * share's holder; level 100 takes nothing but still counts. */
    xp_item[0] = 181; xp_item[2] = 182; xp_level[1] = 100; xp_turn(b);
    CHECK(xp_is(b, 177, 0, 355, 0) && b->party[0][0].ev_gain[5] == 4 && b->party[0][1].ev_gain[5] == 0 && b->party[0][2].ev_gain[5] == 2 && b->party[0][3].ev_gain[5] == 0);
    xp_item[0] = xp_item[2] = 0; xp_level[1] = 40;
    static const struct { uint16_t speed, attack, defense, got; } caps[] = {{253, 0, 0, 2}, {254, 0, 0, 1}, {255, 0, 0, 0}, {0, 255, 253, 2}, {0, 255, 254, 1}, {0, 255, 255, 0}};
    for (unsigned i = 0; i < 6; ++i) { xp_evs[5] = caps[i].speed; xp_evs[1] = caps[i].attack; xp_evs[2] = caps[i].defense; xp_turn(b); CHECK(b->party[0][0].ev_gain[5] == caps[i].got); }
    memset(xp_evs, 0, sizeof xp_evs);
    /* A Shadow Pokemon stores it silently, or loses it with a full gauge. */
    xp_shadow = 59; xp_turn(b); CHECK(xp_is(b, 355, 355, 0, 0) && count_text(b, "EXP. Points!", -1) == 1 && !b->party[0][1].ev_gain[5]);
    xp_shadow = 60; xp_turn(b); CHECK(xp_is(b, 355, 0, 0, 0) && count_text(b, "EXP. Points!", -1) == 1); xp_shadow = 0;
}
/* Berries, the herbs and the Choice Band. The hero's lead, the holder,
 * splashes; what the foes use is foe. */
typedef void (*BerryPrep)(C3GeneralBattle *);
static void by_turn(C3GeneralBattle *b, uint32_t seed, uint16_t item, uint16_t foe, BerryPrep prep)
{
    const unsigned sp[4] = {90, 1, 2, 3};
    setup(b, seed, sp, 2); hi_bare(b); lead(b)->moves[0] = 150; lead(b)->pp[0] = 20; b->party[0][b->active[0][1]].moves[1] = 150; foes_use(b, 150); mark(b)->moves[0] = foe;
    lead(b)->held_item = item; lead(b)->item_name[0] = 0; lead(b)->hp = 999; lead(b)->nature = 0; if (prep) prep(b);
    C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
    CHECK(c3_general_battle_turn(b, &pack, c, error));
}
static unsigned by_hp; static uint8_t by_status, by_nature, by_ability, by_off, by_conf, by_love; static int8_t by_stage[7];
static void by_set(C3GeneralBattle *b)
{
    C3GeneralMon *m = lead(b); m->hp = (uint16_t)by_hp; m->status = by_status; m->status_turns = by_status == C3_GB_SLEEP ? 4 : 0; m->nature = by_nature; m->ability = by_ability;
    m->knocked_off = by_off; m->confusion = by_conf; m->love = by_love; memcpy(m->stages, by_stage, sizeof m->stages);
}
static void by_clear(void) { by_hp = 999; by_status = by_nature = by_ability = by_off = by_conf = by_love = 0; memset(by_stage, 0, sizeof by_stage); }
static void by_dry(C3GeneralBattle *b) { by_set(b); lead(b)->moves[1] = 153; lead(b)->pp[1] = 0; lead(b)->pp_max[1] = 15; lead(b)->moves[2] = 154; lead(b)->pp[2] = 0; lead(b)->pp_max[2] = 5; }
static void by_small(C3GeneralBattle *b) { by_dry(b); lead(b)->pp[1] = 1; }
static void by_focus(C3GeneralBattle *b) { by_set(b); lead(b)->focus_energy = 1; }
static void check_berries(C3GeneralBattle *b)
{
    typed_row(150, 85, 0, 0, 5, 0);
    /* One problem each, gone with the berry before the turn's damage. */
    static const struct { uint16_t item; uint8_t status; const char *line; } cures[] = {
        {133, C3_GB_PARALYSIS, "HERO's CHERI BERRY\ncured paralysis!"}, {134, C3_GB_SLEEP, "HERO's CHESTO BERRY\nwoke it from its sleep!"},
        {135, C3_GB_POISON, "HERO's PECHA BERRY\ncured poison!"}, {135, C3_GB_TOXIC, "HERO's PECHA BERRY\ncured poison!"},
        {136, C3_GB_BURN, "HERO's RAWST BERRY\nhealed its burn!"}, {137, C3_GB_FREEZE, "HERO's ASPEAR BERRY\ndefrosted it!"}};
    for (unsigned i = 0; i < 6; ++i) for (unsigned s = 1; s <= 6; ++s) {
        by_clear(); by_status = (uint8_t)s; { uint32_t k = 5; do by_turn(b, k++, cures[i].item, 150, by_set); while (text_at(b, "was defrosted!") >= 0); }   /* not one that thaws by itself */
        const int fits = s == cures[i].status || (cures[i].item == 135 && (s == C3_GB_POISON || s == C3_GB_TOXIC));
        CHECK((text_at(b, cures[i].line) >= 0) == fits && lead(b)->held_item == (fits ? 0 : cures[i].item));
        if (fits) CHECK(!lead(b)->status && !lead(b)->status_turns && lead(b)->hp == 999);
        by_off = 1; { uint32_t k = 5; do by_turn(b, k++, cures[i].item, 150, by_set); while (text_at(b, "was defrosted!") >= 0); }
         CHECK(text_at(b, "BERRY") < 0 && lead(b)->held_item == cures[i].item);
    }
    by_clear(); by_conf = 5; by_turn(b, 5, 140, 150, by_set); CHECK(!lead(b)->confusion && !lead(b)->held_item && text_at(b, "HERO's PERSIM BERRY\nsnapped it out of its confusion!") > 0);
    by_clear(); by_turn(b, 5, 140, 150, by_set); CHECK(lead(b)->held_item == 140);
    by_clear(); by_love = 3; by_turn(b, 5, 185, 150, by_set); CHECK(!lead(b)->love && !lead(b)->held_item && text_at(b, "HERO's MENTAL HERB\ncured its love problem!") > 0);
    by_clear(); by_turn(b, 5, 185, 150, by_set); CHECK(lead(b)->held_item == 185);
    /* Lum: either, or both at once. */
    static const char *const names[] = {"", "sleep", "poison", "burn", "ice", "paralysis", "poison"};
    for (unsigned s = 1; s <= 6; ++s) { char want[80]; snprintf(want, sizeof want, "HERO's LUM BERRY\ncured its %s problem!", names[s]); by_clear(); by_status = (uint8_t)s; { uint32_t k = 5; do by_turn(b, k++, 141, 150, by_set); while (text_at(b, "was defrosted!") >= 0); } CHECK(text_at(b, want) >= 0 && !lead(b)->status && !lead(b)->held_item); }
    by_clear(); by_conf = 5; by_turn(b, 5, 141, 150, by_set); CHECK(text_at(b, "HERO's LUM BERRY\ncured its confusion problem!") >= 0 && !lead(b)->confusion);
    by_status = C3_GB_BURN; by_turn(b, 5, 141, 150, by_set); CHECK(text_at(b, "HERO's LUM BERRY\nnormalized its status!") >= 0 && !lead(b)->confusion && !lead(b)->status);
    by_clear(); by_turn(b, 5, 141, 150, by_set); CHECK(lead(b)->held_item == 141);
    /* White Herb: only what is lowered, all of it. */
    by_clear(); { static const int8_t s[7] = {-1, 2, -6, 0, 3, -2, 1}; memcpy(by_stage, s, 7); } by_turn(b, 5, 180, 150, by_set);
    { static const int8_t w[7] = {0, 2, 0, 0, 3, 0, 1}; CHECK(!memcmp(lead(b)->stages, w, 7) && !lead(b)->held_item && count_text(b, "HERO's WHITE HERB\nrestored its status!", -1) == 1); }
    by_clear(); by_stage[1] = 2; by_turn(b, 5, 180, 150, by_set); CHECK(lead(b)->held_item == 180 && lead(b)->stages[1] == 2);
    /* HP: at half or less, at the turn's end only, capped. */
    static const struct { uint16_t item, hp, to; } eats[] = {{139, 499, 509}, {44, 499, 519}, {44, 500, 0}, {139, 500, 0}, {142, 499, 529}, {142, 1, 31}, {143, 499, 623}, {147, 499, 623}, {145, 500, 0}};
    for (unsigned i = 0; i < sizeof eats / sizeof *eats; ++i) {
        by_clear(); by_hp = eats[i].hp; by_turn(b, 5, eats[i].item, 150, by_set); const int at = text_at(b, eats[i].item == 44 ? "HERO's BERRY JUICE\nrestored health!" : "BERRY\nrestored health!");
        CHECK(lead(b)->hp == (eats[i].to ? eats[i].to : eats[i].hp) && (at > 0) == (eats[i].to > 0) && lead(b)->held_item == (at > 0 ? 0 : eats[i].item));
        if (at > 0) CHECK(b->events[at - 1].kind == C3_GB_EVENT_HP && b->events[at - 1].hp[0] == eats[i].to && !lead(b)->confusion);
    }
    /* The taste its nature lowers confuses: lowers Attack, Sp. Atk, Speed,
     * Sp. Def, Defense for the five in turn. */
    static const uint8_t low[5] = {0, 3, 2, 4, 1}; static const char *const says[5] = {"FIGY BERRY was too spicy!", "WIKI BERRY was too dry!", "MAGO BERRY was too sweet!", "AGUAV BERRY was too bitter!", "IAPAPA BERRY was too sour!"};
    for (unsigned t = 0; t < 5; ++t) for (unsigned n = 0; n < 25; ++n) {
        char want[80]; const int bad = n % 5 == low[t] && n / 5 != n % 5; snprintf(want, sizeof want, "For HERO, the\n%s", says[t]);
        by_clear(); by_hp = 300; by_nature = (uint8_t)n; by_turn(b, spread(n), (uint16_t)(143 + t), 150, by_set);
        CHECK((text_at(b, want) > 0) == bad && (lead(b)->confusion != 0) == bad && (text_at(b, "HERO became confused!") > 0) == bad && lead(b)->confusion <= 5 && lead(b)->confusion != 1 && lead(b)->hp == 424);
    }
    by_ability = 0x14; by_nature = 5; by_turn(b, 5, 143, 150, by_set); CHECK(text_at(b, "too spicy!") > 0 && !lead(b)->confusion && text_at(b, "became confused") < 0);
    /* Leppa: the first empty move, 10 at most. */
    by_clear(); by_turn(b, 5, 138, 150, by_dry); CHECK(lead(b)->pp[1] == 10 && lead(b)->pp[2] == 0 && !lead(b)->held_item && text_at(b, "HERO's LEPPA BERRY\nrestored ") > 0 && text_at(b, "'s PP!") > 0);
    by_turn(b, 5, 138, 150, by_small); CHECK(lead(b)->pp[1] == 1 && lead(b)->pp[2] == 5); by_turn(b, 5, 138, 150, by_set); CHECK(lead(b)->held_item == 138);
    /* Pinch berries: at a quarter (249 of 999), a stage that can rise. */
    static const uint8_t up[5] = {0, 1, 4, 2, 3}; static const char *const stat[5] = {"LIECHI BERRY, the ATTACK", "GANLON BERRY, the DEFENSE", "SALAC BERRY, the SPEED", "PETAYA BERRY, the SP. ATK", "APICOT BERRY, the SP. DEF"};
    for (unsigned i = 0; i < 5; ++i) {
        char want[96]; snprintf(want, sizeof want, "Using %s\nof HERO rose!", stat[i]);
        by_clear(); by_hp = 249; by_turn(b, 5, (uint16_t)(168 + i), 150, by_set); const int at = text_at(b, want);
        CHECK(at > 0 && lead(b)->stages[up[i]] == 1 && !lead(b)->held_item && b->events[at].stat == up[i] && b->events[at].stat_delta == 1);
        by_hp = 250; by_turn(b, 5, (uint16_t)(168 + i), 150, by_set); CHECK(!lead(b)->stages[up[i]] && lead(b)->held_item);
        by_hp = 249; by_stage[up[i]] = 6; by_turn(b, 5, (uint16_t)(168 + i), 150, by_set); CHECK(lead(b)->held_item);
        by_stage[up[i]] = 5; by_turn(b, 5, (uint16_t)(168 + i), 150, by_set); CHECK(lead(b)->stages[up[i]] == 6);
    }
    by_clear(); by_hp = 249; by_turn(b, 5, 173, 150, by_set); CHECK(lead(b)->focus_energy && !lead(b)->held_item && text_at(b, "HERO used\nLANSAT BERRY to hustle!") > 0);
    by_turn(b, 5, 173, 150, by_focus); CHECK(lead(b)->held_item == 173); by_hp = 250; by_turn(b, 5, 173, 150, by_set); CHECK(!lead(b)->focus_energy && lead(b)->held_item == 173);
    {   unsigned seen = 0; by_clear(); by_hp = 249; by_stage[0] = 6; by_stage[3] = 5;
        for (uint32_t k = 0; k < 40; ++k) { by_turn(b, spread(k), 174, 150, by_set); CHECK(!lead(b)->held_item && count_text(b, "sharply\nrose!", -1) == 1);
            unsigned moved = 0; for (unsigned i = 0; i < 7; ++i) if (lead(b)->stages[i] != by_stage[i]) { seen |= 1u << i; ++moved; CHECK(lead(b)->stages[i] == (i == 3 ? 6 : 2)); } CHECK(moved == 1); }
        CHECK(seen == 0x1E); by_hp = 250; by_turn(b, 5, 174, 150, by_set); CHECK(lead(b)->held_item == 174);
        by_hp = 249; for (unsigned i = 0; i < 5; ++i) by_stage[i] = 6;
        by_turn(b, 5, 174, 150, by_set); CHECK(lead(b)->held_item == 174);
    }
    /* A cure comes as soon as the foe's move is over, an HP berry waits:
     * the foe is faster, so the holder acts after both. */
    typed_row(158, 67, 0, 13, 0, 0); typed_row(153, 0, 120, 1, 0, 0);
    {   const unsigned sp[4] = {50, 1, 90, 3}; C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}}; unsigned cured = 0, ate = 0;
        for (uint32_t k = 0; k < 24; ++k) for (unsigned oran = 0; oran < 2; ++oran) {   /* the foe aims at either */
            setup(b, spread(k), sp, 2); hi_bare(b); lead(b)->moves[0] = 153; b->party[0][b->active[0][1]].moves[1] = 150; foes_use(b, 150); mark(b)->moves[0] = oran ? 153 : 158;
            lead(b)->held_item = oran ? 139 : 133; if (oran) lead(b)->hp = 510;
            CHECK(c3_general_battle_turn(b, &pack, c, error)); const int mine = text_at(b, "HERO used "), at = text_at(b, oran ? "HERO's ORAN BERRY" : "HERO's CHERI BERRY");
            CHECK(mine > 0); if (at < 0) continue;
            CHECK(oran ? at > mine : at < mine && !lead(b)->status); if (oran) ++ate; else ++cured;
        }
        CHECK(cured > 4 && ate > 4);
    }
    /* After a strike, before the action is over, a Lum Berry names the last
     * problem; the foe's items count too. */
    {   const unsigned sp[4] = {90, 1, 2, 3}; C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        setup(b, 9, sp, 2); hi_bare(b); lead(b)->moves[0] = 153; b->party[0][b->active[0][1]].moves[1] = 150; foes_use(b, 150);
        mark(b)->held_item = 141; mark(b)->status = C3_GB_BURN; mark(b)->confusion = 5;
        CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(text_at(b, "Foe FOE's LUM BERRY\ncured its confusion problem!") > 0 && !mark(b)->status && !mark(b)->confusion && !mark(b)->held_item);
        /* A Choice Band stolen by the move does not hold to it yet. */
        typed_row(159, 105, 40, 17, 0, 0); setup(b, 9, sp, 2); hi_bare(b); lead(b)->moves[0] = 159; b->party[0][b->active[0][1]].moves[1] = 150; foes_use(b, 150); mark(b)->held_item = 186;
        CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(lead(b)->held_item == 186 && !lead(b)->choice_move && !mark(b)->held_item);
        CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(lead(b)->choice_move == 159);
    }
    /* Choice Band: x1.5 physical, and only the move it was used with. */
    {   unsigned plain = 0, band = 0; char text[96];
        const unsigned sp[4] = {90, 1, 2, 3}; C3GeneralCommand c[2] = {{0, 0, 2}, {0, 1, 0}};
        for (unsigned on = 0; on < 2; ++on) for (unsigned type = 1; type < 12; type += 10) {
            typed_row(153, 0, 60, type, 0, 0); setup(b, 9, sp, 2); hi_bare(b); lead(b)->moves[0] = 153; lead(b)->moves[1] = 154; lead(b)->pp[1] = 9; b->party[0][b->active[0][1]].moves[1] = 150; foes_use(b, 150); lead(b)->held_item = on ? 186 : 0;
            CHECK(c3_general_battle_turn(b, &pack, c, error)); const unsigned lost = 999u - mark(b)->hp;
            if (!on) { if (type == 1) plain = lost; else band = lost; }
            else if (type == 1) CHECK(lost * 100 > plain * 145 && lost * 100 < plain * 155); else CHECK(lost == band);
            CHECK(lead(b)->choice_move == (on ? 153 : 0) && (c3_general_battle_legal_moves(b, &pack, 0) >> 1 & 1u) == !on && (c3_general_battle_legal_moves(b, &pack, 0) & 1u));
        }
        CHECK(c3_general_battle_move_refusal(b, &pack, 0, 1, text, sizeof text) == 5 && !strncmp(text, "CHOICE BAND allows the use of\nonly ", 35) && c3_general_battle_move_refusal(b, &pack, 0, 0, text, sizeof text) == 0);
        lead(b)->pp[1] = 0; CHECK(c3_general_battle_move_refusal(b, &pack, 0, 1, text, sizeof text) == 6); lead(b)->pp[1] = 9;
        c[0].slot = 1; CHECK(!c3_general_battle_command_valid(b, &pack, 0, c[0])); c[0].slot = 0;
        /* Off or gone: free. With no PP left for it: Struggle, which it does not hold to. */
        lead(b)->knocked_off = 1; CHECK(c3_general_battle_legal_moves(b, &pack, 0) >> 1 & 1u); lead(b)->knocked_off = 0;
        lead(b)->held_item = 0; CHECK(c3_general_battle_legal_moves(b, &pack, 0) >> 1 & 1u); lead(b)->held_item = 186;
        lead(b)->pp[0] = 0; CHECK(!c3_general_battle_legal_moves(b, &pack, 0)); lead(b)->choice_move = 0; lead(b)->pp[1] = 0; lead(b)->pp[2] = lead(b)->pp[3] = 0; c[0].slot = 4;
        CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(!lead(b)->choice_move && lead(b)->held_item == 186);
        /* Stopped before its move, or the move gone: no hold. */
        setup(b, 9, sp, 2); hi_bare(b); lead(b)->moves[0] = 153; b->party[0][b->active[0][1]].moves[1] = 150; foes_use(b, 150); lead(b)->held_item = 186; lead(b)->status = C3_GB_SLEEP; lead(b)->status_turns = 4; c[0].slot = 0;
        CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(!lead(b)->choice_move);
        lead(b)->status = 0; lead(b)->choice_move = 77; CHECK(!c3_general_battle_legal_moves(b, &pack, 0)); c[0].slot = 4; CHECK(c3_general_battle_turn(b, &pack, c, error)); CHECK(!lead(b)->choice_move);
    }
}
/* The words of a send-out or a call back (round 134: fn_8021DB78,
 * fn_8021D9C0) and the records they go by. */
static void words_set(C3GeneralBattle *b, uint32_t seed, uint16_t move)
{
    tr_set(b, seed, move); memset(b->faced, 0, sizeof b->faced);
    for (unsigned p = 0; p < 4; ++p) for (unsigned f = 0; f < 2; ++f) { b->faced[p][f].met = 1; b->faced[p][f].hp = 999; }
}
static void words_turn(C3GeneralBattle *b, C3GeneralCommand first)
{ const C3GeneralCommand c[2] = {first, {0, 1, 0}}; CHECK(c3_general_battle_turn(b, &pack, c, error)); check_log(b, &pack); }
static void check_words(C3GeneralBattle *b)
{
    const C3GeneralCommand hit = {0, 0, 2}; char line[128];
    typed_row(33, 0, 40, 0, 0, 0); typed_row(150, 85, 0, 0, 5, 0); typed_row(153, 7, 200, 0, 6, 0); typed_row(24, 44, 30, 0, 0, 0); typed_row(89, 147, 40, 4, 6, 0); typed_row(220, 91, 0, 0, 0, 0); typed_row(251, 154, 10, 17, 0, 0); typed_row(248, 148, 80, 0, 0, 0);
    {   /* Called back: the most it took from a foe it still faces, in
         * hundredths of what that one had. */
        static const char *const w[4] = {"%s, that's enough!\nCome back!", "%s, come back!", "%s, OK!\nCome back!", "%s, good!\nCome back!"};
        static const struct { int one, two; uint16_t hp; uint8_t word; } T[] = {{0, 0, 200, 0}, {1, 0, 200, 0}, {2, 0, 200, 1}, {59, 0, 200, 1}, {60, 0, 200, 2}, {139, 0, 200, 2}, {140, 0, 200, 3}, {500, 0, 200, 3},
            {0, 60, 200, 2}, {140, 2, 200, 3}, {2, 140, 200, 3}, {-1, 60, 200, 2}, {60, -1, 200, 2}, {-1, 0, 200, 0}, {-1, -1, 200, 1}, {60, 0, 100, 2}, {70, 0, 100, 3}, {65535, 0, 1, 3}};
        for (unsigned i = 0; i < sizeof T / sizeof T[0]; ++i) {
            words_set(b, 11700 + i, 150);
            for (unsigned f = 0; f < 2; ++f) { const int d = f ? T[i].two : T[i].one; b->faced[0][f].met = d >= 0; b->faced[0][f].hp = T[i].hp; b->faced[0][f].damage = (uint16_t)(d < 0 ? 999 : d); }
            words_turn(b, go2); snprintf(line, sizeof line, w[T[i].word], "HERO");
            if (strcmp(b->events[0].text, line)) fprintf(stderr, "case back %u: %s\n", i, b->events[0].text);
            CHECK(b->events[0].kind == C3_GB_EVENT_SWITCH && !strcmp(b->events[0].text, line) && goes_at(b) == 1);
        }
    }
    {   /* Sent out: the foe with the least left, of those standing. */
        static const char *const w[4] = {"Go! HERO!", "Do it! HERO!", "Go for it, HERO!", "Your foe's weak!\nGet 'em, HERO!"};
        static const struct { uint16_t one, two, max; uint8_t word; } T[] = {{200, 200, 200, 0}, {140, 200, 200, 0}, {139, 200, 200, 1}, {80, 200, 200, 1}, {79, 200, 200, 2}, {20, 200, 200, 2}, {19, 200, 200, 3}, {1, 200, 200, 3},
            {200, 139, 200, 1}, {200, 19, 200, 3}, {79, 139, 200, 2}, {139, 79, 200, 2}, {0, 139, 200, 1}, {139, 0, 200, 1}, {70, 999, 100, 0}};
        for (unsigned i = 0; i < sizeof T / sizeof T[0]; ++i) {
            words_set(b, 11740 + i, 150); for (unsigned k = 2; k < 4; ++k) b->party[1][k].hp = 0;
            mark(b)->hp = T[i].one; mark(b)->max_hp = other_foe(b)->max_hp = T[i].max; other_foe(b)->hp = T[i].two > T[i].max ? T[i].max : T[i].two;
            words_turn(b, go2);
            if (strcmp(b->events[1].text, w[T[i].word])) fprintf(stderr, "case send %u: %s\n", i, b->events[1].text);
            CHECK(!strcmp(b->events[1].text, w[T[i].word]));
        }
        words_set(b, 11760, 150); CHECK(b->party_count[1] > 2);
    }
    {   /* Everyone met at the start, at the HP they have then. */
        make_party(party, 1, 50, 3, 0); CHECK(c3_general_battle_begin(b, &pack, 0, party, 11761, error));
        for (unsigned p = 0; p < 4; ++p) for (unsigned f = 0; f < 2; ++f) CHECK(b->faced[p][f].met && !b->faced[p][f].damage && b->faced[p][f].hp == b->party[1 - p / 2][b->active[1 - p / 2][f]].hp);
        /* One line for the two a trainer sends; the second's event has none. */
        snprintf(line, sizeof line, "%s %s\nwould like to battle!", b->info.title, b->info.trainer); CHECK(!strcmp(b->events[0].text, line));
        snprintf(line, sizeof line, "%s %s\nsent out %s and\n%s!", b->info.title, b->info.trainer, mark(b)->name, other_foe(b)->name);
        CHECK(!strcmp(b->events[1].text, line) && b->events[1].actor == 2 && b->events[2].actor == 3 && !b->events[2].text[0] && b->events[2].kind == C3_GB_EVENT_SWITCH);
        CHECK(!strcmp(b->events[3].text, "Go! HERO and\nHERO!") && b->events[3].actor == 0 && b->events[4].actor == 1 && !b->events[4].text[0] && b->events[4].kind == C3_GB_EVENT_SWITCH);
        make_party(party, 1, 50, 1, 0); CHECK(c3_general_battle_begin(b, &pack, 0, party, 11762, error) && !strcmp(b->events[3].text, "Go! HERO!"));
        CHECK(b->faced[2][0].met && !b->faced[2][1].met && !b->faced[1][0].met && b->faced[0][1].met);
    }
    {   /* Its own hits on a foe, every strike, cut to the HP left. */
        static const uint16_t by[3] = {33, 24, 251};
        for (unsigned i = 0; i < 3; ++i) {
            words_set(b, 11763 + i, by[i]); mark(b)->stats[2] = other_foe(b)->stats[2] = 400; words_turn(b, hit);
            CHECK(b->faced[0][0].damage == 999 - mark(b)->hp && mark(b)->hp < 999 && !b->faced[1][0].damage && !b->faced[1][1].damage);
            CHECK(!b->faced[0][1].damage);
        }
        words_set(b, 11770, 89); mark(b)->stats[2] = 60; words_turn(b, hit);   /* the partner it also hits is no foe */
        CHECK(b->faced[0][0].damage == 999 - mark(b)->hp && b->faced[0][1].damage == 999 - other_foe(b)->hp && b->faced[0][0].damage != b->faced[0][1].damage && partner(b)->hp < 999);
        words_set(b, 11771, 220); lead(b)->hp = 100; words_turn(b, hit); CHECK(mark(b)->hp == 549 && b->faced[0][0].damage == 450);
        words_set(b, 11772, 220); mark(b)->hp = 100; words_turn(b, hit); CHECK(lead(b)->hp == 549 && !b->faced[0][0].damage);
        words_set(b, 11773, 150); b->future[2] = 1; b->future_by[2] = 0; b->future_move[2] = 248; b->future_damage[2] = 50; words_turn(b, hit);
        CHECK(mark(b)->hp < 999 && !b->faced[0][0].damage && !b->faced[1][0].damage);
        words_set(b, 11774, 150); foes_use(b, 33); words_turn(b, hit); CHECK(b->faced[2][0].damage + b->faced[2][1].damage + b->faced[3][0].damage + b->faced[3][1].damage == 999 * 2 - lead(b)->hp - partner(b)->hp);
        words_set(b, 11775, 33); b->faced[0][0].met = 0; words_turn(b, hit); CHECK(!b->faced[0][0].damage);
        words_set(b, 11776, 33); b->faced[0][0].damage = 65530; words_turn(b, hit); CHECK(b->faced[0][0].damage == 65535 && mark(b)->hp < 990);
    }
    {   /* A foe that falls is forgotten and its successor met; one that
         * enters starts afresh and is met by the foes. */
        words_set(b, 11780, 33); mark(b)->hp = 5; b->party[1][2].hp = 700; b->faced[1][0].damage = 80; b->faced[0][1].damage = 9; words_turn(b, hit);
        CHECK(b->active[1][0] == 2 && b->faced[0][0].met && b->faced[0][0].hp == 700 && !b->faced[0][0].damage && b->faced[1][0].hp == 700 && !b->faced[1][0].damage && b->faced[0][1].damage == 9 && b->faced[0][1].hp == 999);
        CHECK(b->faced[2][0].met && b->faced[2][1].met && !b->faced[2][0].damage);
        words_set(b, 11781, 33); mark(b)->hp = 5; for (unsigned k = 2; k < 4; ++k) b->party[1][k].hp = 0; words_turn(b, hit); CHECK(!b->faced[0][0].met && !b->faced[1][0].met && b->faced[0][1].met);
        words_turn(b, go2); CHECK(!strcmp(b->events[0].text, "HERO, that's enough!\nCome back!"));
        words_set(b, 11782, 150); mark(b)->hp = 400; for (unsigned p = 0; p < 4; ++p) for (unsigned f = 0; f < 2; ++f) b->faced[p][f].damage = 7;
        b->party[0][2].hp = 600; words_turn(b, go2);
        CHECK(b->faced[0][0].hp == 400 && !b->faced[0][0].damage && b->faced[0][1].hp == 999 && !b->faced[0][1].damage && b->faced[2][0].hp == 600 && !b->faced[2][0].damage && b->faced[3][0].hp == 600 && b->faced[2][1].damage == 7 && b->faced[1][0].damage == 7);
    }
    {   /* Whoever fell at once is replaced position by position (0, 2, 1, 3),
         * all chosen beforehand: the hero's first sees no foe, its second the
         * foe's first newcomer. */
        words_set(b, 11790, 153); b->party[0][3] = b->party[0][2]; b->party_count[0] = 4; b->party[1][2].hp = 300; for (unsigned p = 0; p < 2; ++p) { partner(b)->hp = 1; b->party[1][b->active[1][p]].hp = 1; }
        words_turn(b, hit); unsigned n = 0; int at[4] = {-1, -1, -1, -1};
        for (uint32_t i = 0; i < b->event_count; ++i) if (b->events[i].kind == C3_GB_EVENT_SWITCH) { CHECK(n < 4 && b->events[i].actor == (n == 1 ? 2 : n == 2 ? 1 : n)); at[n++] = (int)i; }
        CHECK(n == 4 && b->active[0][0] == 2 && b->active[0][1] == 3 && b->active[1][0] == 2 && b->active[1][1] == 3);
        CHECK(!strcmp(b->events[at[0]].text, "Go! HERO!") && !strcmp(b->events[at[2]].text, "Go for it, HERO!"));
        snprintf(line, sizeof line, "%s %s\nsent out %s!", b->info.title, b->info.trainer, mark(b)->name); CHECK(!strcmp(b->events[at[1]].text, line));
        /* The hero's answer is for the hero's place only. */
        words_set(b, 11792, 153); b->choose_replace = 1; b->party[0][3] = b->party[0][2]; b->party_count[0] = 4; lead(b)->hp = mark(b)->hp = 1; words_turn(b, hit);
        const uint8_t third[2] = {3, 3}; CHECK(b->replace_pending == 1 && b->active[1][0] == 0 && c3_general_battle_replace(b, &pack, third, error));
        CHECK(b->active[0][0] == 3 && b->active[1][0] == 2);
        /* One that Spikes fell leaves the other place's choice alone. */
        words_set(b, 11791, 153); lead(b)->hp = 1; mark(b)->hp = other_foe(b)->hp = 1; partner(b)->hp = partner(b)->max_hp = 60000; b->party[1][2].hp = 1; b->party[1][4] = b->party[1][3]; b->party_count[1] = 5; b->spikes[1] = 1; words_turn(b, hit);
        CHECK(b->active[1][0] == 4 && b->active[1][1] == 3 && !b->party[1][2].hp && count_text(b, "sent out", -1) == 3);
    }
    {   /* So too while the hero is asked for its own. */
        words_set(b, 11794, 153); b->choose_replace = 1; lead(b)->hp = mark(b)->hp = 1; b->party[1][2].hp = 1; b->spikes[1] = 1; words_turn(b, hit);
        const uint8_t second[2] = {2, 2}; CHECK(b->replace_pending == 1 && c3_general_battle_replace(b, &pack, second, error));
        CHECK(b->active[0][0] == 2 && b->active[1][0] == 3 && !b->party[1][2].hp);
        /* A fallen foe nobody replaces is not met by whoever comes in. */
        words_set(b, 11795, 153); lead(b)->hp = mark(b)->hp = 1; for (unsigned k = 2; k < 4; ++k) b->party[1][k].hp = 0; words_turn(b, hit);
        CHECK(b->active[0][0] == 2 && !b->faced[0][0].met && b->faced[0][1].met && b->outcome == C3_GB_RUNNING);
    }
    {   /* Players have a name and no class. */
        const C3GeneralCommand foe_go = {1, 2, 0}; chase_setup(b, 11793); strcpy(b->side_name[1], "AMY"); chase_turn(b, stay, stay, rest_foe, foe_go);
        const int back = text_at(b, "AMY withdrew\nFOE!"), out = text_at(b, "AMY sent out\nFOE!"); CHECK(back >= 0 && out == back + 1 && b->events[back].actor == 3 && b->events[out].actor == 3);
        static C3GeneralBattle l; static C3GeneralMon mons[2][C3_GB_PARTY]; uint8_t counts[2]; const char names[2][C3_GB_NAME] = {"WES", "AMY"};
        for (unsigned per = 1; per <= 2; ++per) for (unsigned viewer = 0; viewer < 2; ++viewer) {
            memcpy(mons, b->party, sizeof mons); counts[0] = 2; counts[1] = 3;
            C3BattleEncounterInfo stage = b->info; CHECK(c3_general_battle_begin_link(&l, &stage, per, (const C3GeneralMon (*)[C3_GB_PARTY])mons, counts, NULL, names, 5, viewer, error));
            const unsigned foe = 1 - viewer; const char *mine = viewer ? "FOE" : "HERO", *its = viewer ? "HERO" : "FOE", *who = names[foe];
            CHECK(l.events[1].kind == C3_GB_EVENT_SWITCH && l.events[1].actor == foe * 2 && l.events[per + 1].actor == viewer * 2);
            snprintf(line, sizeof line, "%s\nwould like to battle!", who); CHECK(!strcmp(l.events[0].text, line));
            if (per == 2) snprintf(line, sizeof line, "%s sent out\n%s and %s!", who, its, its); else snprintf(line, sizeof line, "%s sent out\n%s!", who, its);
            CHECK(!strcmp(l.events[1].text, line));
            if (per == 2) snprintf(line, sizeof line, "Go! %s and\n%s!", mine, mine); else snprintf(line, sizeof line, "Go! %s!", mine);
            CHECK(!strcmp(l.events[per + 1].text, line) && (per == 1 || (l.events[2].actor == foe * 2 + 1 && !l.events[2].text[0])));
        }
    }
}
int main(void)
{    size_t n; uint8_t *bytes = make_pack(2, 50, &n);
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
    check_weather(&b);
    check_damage_abilities(&b);
    check_status_abilities(&b);
    check_status_moves(&b);
    check_volatile_moves(&b);
    check_damage_rules(&b);
    check_side_effects(&b);
    check_rampage(&b);
    check_lock_moves(&b);
    check_uproar(&b);
    check_terrain_moves(&b);
    check_pursuit(&b);
    check_thief(&b);
    check_sports(&b);
    check_bide(&b);
    check_bond(&b);
    check_rage(&b);
    check_ingrain(&b);
    check_mirror_move(&b);
    check_mirror_kept(&b);
    check_baton_pass(&b);
    check_curse(&b);
    check_knock_off(&b);
    check_assist(&b);
    check_spite(&b);
    check_role_play(&b);
    check_perish(&b);
    check_spikes(&b);
    check_snatch(&b);
    check_stock_and_aim(&b);
    check_shares_and_cures(&b);
    check_sleep_and_seals(&b);
    check_magic_coat(&b);
    check_dream_eater_and_payback(&b);
    check_kicks(&b);
    check_teeter_and_focus(&b);
    check_wish_and_future(&b);
    check_grudge_and_camouflage(&b);
    check_conversion_2(&b);
    check_beat_up(&b);
    check_metronome_sleep_talk(&b);
    check_follow_me(&b);
    check_mimic(&b);
    check_sketch(&b);
    check_set_off(&b);
    check_pressure(&b);
    check_played(&b);
    check_parts(&b);
    check_kept_in(&b);
    check_truant(&b);
    check_lightning_rod(&b); check_wonder_guard(&b); check_trace(&b); check_shield(&b); check_faint_now(&b); check_forecast(&b); check_held_items(&b); check_kept_items(&b); check_berries(&b); check_words(&b);
    c3_battle_pack_free(&pack); free(bytes);
    puts("battle-turn-rules: order, priority, speed items, ties, targeting, damage, end of turn, replacement, abilities, two-turn moves, weather, damage and status abilities, status moves, volatile moves, damage rules, side effects, rampage, lock moves, uproar, terrain moves, pursuit, thief, sports, bide, destiny bond, rage, ingrain, mirror move, baton pass, curse, knock off, assist, spite, role play, pressure, perish song, spikes, snatch, hidden power, pain split, memento, cures, vital throw, flame wheel, thaw, snore, imprison, skill swap, magic coat, dream eater, revenge, smellingsalt, jump kicks, triple kick, misses, teeter dance, focus punch, wish, future sight, grudge, camouflage, animations ok");
    return 0;
}
