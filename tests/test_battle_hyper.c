#define C3_FIXTURE_MOVES 360
#include "colosseum3ds/battle_general.h"
#include "colosseum3ds/battle_general_view.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Shadow Pokemon in battle (src/battle_general.c, "Hyper Mode"): entry on
 * Shadow Rush (fn_8022EDEC), misbehaviour (fn_8022A504), the Shadow Rush
 * critical rule, the end-of-turn reminder, Call (fn_80212D6C), heart gauge
 * drops (pokemonAddDpFormPokemonDpFilterId filters 0 and 2) and experience
 * banking (fn_802232F4), on a synthetic version-3 pack whose nature rows
 * force each outcome. */

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #x, error); exit(1); } } while (0)
/* The hero's four ways to send one out, whatever the foes' HP. */
static int goes(const char *s)
{ return !strncmp(s, "Go! ", 4) || !strncmp(s, "Do it! ", 7) || !strncmp(s, "Go for it, ", 11) || !strncmp(s, "Your foe's weak!\n", 17); }

static char error[256];
#include "battle_pack_fixture.h"

enum { SHADOW_RUSH = 0x164, NATURES = 25 };
/* Natures: 0 enters at every level and obeys; 1 uses another move; 2 ignores
 * the order; 3 hits itself; 4 never enters; 5 Call always fails. Call works
 * for 0..4. 6 to 9: it attacks its own trainer, does nothing, uses its item,
 * goes back to its ball. 10: half another move, half its own trainer. */
static uint8_t *make_hyper_pack(size_t *size)
{
    size_t n; uint8_t *base = make_pack(2, 5, &n);
    size_t extra = 4 + 4 + 4 + 4 + NATURES * 40 + 4 + 6 + 2;
    uint8_t *b = calloc(1, n + extra);
    memcpy(b, base, n); free(base);
    uint8_t *m = b + 128 + SHADOW_RUSH * 56;   /* Shadow Rush: typeless 9, 90 power */
    m[1] = 5; m[2] = 9; m[3] = 0; m[4] = 100; p16(m + 22, 90);
    m = b + 128 + 4 * 56; m[1] = 15; m[4] = 100; p16(m + 26, 165);   /* move 4: Torment */
    /* 5 Electric, one target; 6 a random foe; 7 Curse; 8 its user (Focus
     * Energy); 9 Spite. */
    static const uint8_t aims[5][4] = {{13, 0, 40, 0}, {0, 3, 40, 0}, {17, 0, 0, 109}, {0, 2, 0, 47}, {7, 0, 0, 100}};
    for (unsigned k = 0; k < 5; ++k) { m = b + 128 + (5 + k) * 56; m[1] = 20; m[2] = aims[k][0]; m[3] = aims[k][1]; m[4] = 100; p16(m + 22, aims[k][2]); p16(m + 26, aims[k][3]); }
    uint8_t *s = b + n;
    p32(s, 0); s += 4; p32(s, 0); s += 4; p32(s, 0); s += 4;   /* no side-0, AI rows or codes */
    p32(s, NATURES); s += 4;
    for (unsigned k = 0; k < NATURES; ++k) {
        uint8_t *row = s + k * 40;
        for (unsigned l = 0; l < 7; ++l) { row[0x18 + l] = k == 4 ? 0 : 100; row[0x1F + l] = k == 5 ? 0 : 100; }
        if (k == 1) row[0x0B] = 100;
        if (k == 2) row[0x0C] = 100;
        if (k == 3) row[0x0E] = 100;
        if (k >= 6 && k <= 9) row[(const uint8_t[]){0x0D, 0x0F, 0x10, 0x11}[k - 6]] = 100;
        if (k == 10) row[0x0B] = row[0x0D] = 50;
    }
    s += NATURES * 40;
    p32(s, 6); s += 4;
    s[0] = 0xff; s[1] = 0xff; s[2] = 0xfd; s[3] = 0xfd; s[4] = 0xff; s[5] = 0xff;   /* battle -1, call -3 */
    p32(b + 4, 3); p32(b + 8, (uint32_t)(n + extra));
    c3_save_codec_sha1(b + 72, b + 128, n + extra - 128);
    *size = n + extra;
    return b;
}

static C3BattlePack pack;
static uint8_t party[6][0x138];
/* One level-50 Shadow HERO (Shadow ID 1, full gauge 30 -> 3000) knowing
 * TACKLE and the Fire hit, against two level-5 foes. As in the original its
 * slot 0 shows Shadow Rush and the Fire hit (slot 1) shows "????" until the
 * gauge is under 80% (include/colosseum3ds/shadow_moves.h): OPEN (2200,
 * 2100 = 70% after the send-out drop) opens it. */
enum { OPEN = 2200 };
static void hero(unsigned nature, int32_t dp)
{
    make_party(party, 1, 50, 1, 1);
    p32(party[0] + 4, nature); p32(party[0] + 0xdc, (uint32_t)dp);
}
static int has(const C3GeneralBattle *b, const char *text)
{ for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, text)) return 1; return 0; }
static unsigned moves_by(const C3GeneralBattle *b, unsigned actor)
{ unsigned n = 0; for (uint32_t i = 0; i < b->event_count; ++i) n += b->events[i].kind == C3_GB_EVENT_MOVE && b->events[i].actor == actor; return n; }
static void turn(C3GeneralBattle *b, unsigned kind, unsigned slot)
{
    C3GeneralCommand c[2] = {{(uint8_t)kind, (uint8_t)slot, kind == 3 ? 0 : 2}, {0}};
    CHECK(c3_general_battle_turn(b, &pack, c, error));
}

/* Event i's line, special and attack sequence. */
static int says(const C3GeneralBattle *b, uint32_t i, const char *text, unsigned special, unsigned waza)
{ return i < b->event_count && !strcmp(b->events[i].text, text) && b->events[i].special == special && b->events[i].waza_effect == waza; }
/* A battle of `count` heroes, the first in Hyper Mode, faster than anyone,
 * against foes that neither fall nor hurt. */
static C3GeneralBattle hb;
/* TACKLE of its own in a further slot, shown. */
static void knows(C3GeneralMon *m, unsigned slot, unsigned pp)
{ m->moves[slot] = m->own_moves[slot] = 1; m->pp[slot] = m->own_pp[slot] = (uint8_t)pp; m->pp_max[slot] = m->own_pp_max[slot] = 5; m->hidden &= (uint8_t)~(1u << slot); }
static void acts_begin(unsigned nature, unsigned count, uint32_t seed)
{
    hero(nature, OPEN);
    for (unsigned i = 1; i < count; ++i) { memcpy(party[i], party[0], 0x138); p16(party[i] + 0xd8, 0); }
    CHECK(c3_general_battle_begin(&hb, &pack, 0, party, seed, error));
    snprintf(hb.side_name[0], sizeof hb.side_name[0], "WES");
    for (unsigned i = 0; i < hb.party_count[1]; ++i) { hb.party[1][i].hp = hb.party[1][i].max_hp = 999; hb.party[1][i].stats[1] = 1; }
    hb.party[0][0].hyper = 1; hb.party[0][0].stats[5] = 999;
}
/* The turn with the hero's own chosen move; the 1 in 256 that calms it down
 * is not what is asked. */
#define ACTS(nature, count, seed, setup, slot) do { acts_begin(nature, count, seed); { C3GeneralMon *x = &hb.party[0][0]; (void)x; setup; } turn(&hb, 0, slot); \
    CHECK(!has(&hb, "came to its senses.")); } while (0)
static void check_acts(void)
{
    static const char gone[] = "";
    C3GeneralMon *x = &hb.party[0][0];
    /* Another move (nature 1): 0x770C stands in for the attack string, one PP
     * from the slot it picks, among all it could choose. */
    unsigned picked[4] = {0}, before;
    for (uint32_t seed = 0; seed < 40; ++seed) {
        ACTS(1, 1, seed, knows(x, 2, 5); knows(x, 3, 0), 1);
        CHECK(says(&hb, 0, gone, 0x88, 0) && hb.events[1].special == 0x57 && moves_by(&hb, 0) == 1);
        CHECK(hb.events[2].kind == C3_GB_EVENT_MOVE && !hb.events[2].text[0] && (hb.events[2].target == 2 || hb.events[2].target == 3) && !has(&hb, "HERO used"));
        unsigned s = x->pp[1] == 24 ? 1 : x->pp[2] == 4 ? 2 : 0; ++picked[s];
        CHECK(!strcmp(hb.events[1].text, s == 2 ? "HERO selfishly used\nTACKLE without orders!" : hb.events[1].text) && x->last_move == x->moves[s] && hb.events[2].move == x->moves[s]);
        CHECK(hb.events[2].play_by == 1 && hb.events[2].play_move == x->moves[s] && x->pp[1] + x->pp[2] == (s ? 29 : 30));
    }
    CHECK(picked[0] && picked[1] && picked[2] && picked[0] + picked[1] + picked[2] == 40);   /* the last slot has no PP */
    /* Disable, Torment (the move before this one) and an empty slot narrow
     * it; with nothing left it is confused. */
    for (uint32_t seed = 0; seed < 12; ++seed) {
        ACTS(1, 1, seed, x->pp[0] = 0; knows(x, 2, 5); x->tormented = 1; x->last_move = 1, 1);
        CHECK(x->pp[1] == 24 && x->pp[2] == 5);
        ACTS(1, 1, seed, x->pp[0] = 0; knows(x, 2, 5); x->disabled_move = 1; x->disable_turns = 3, 1);
        CHECK(x->pp[1] == 24 && x->pp[2] == 5);
    }
    /* A faster foe's Torment: what it was told to use is not stopped, but
     * it may not choose the same itself. */
    ACTS(1, 1, 1, x->pp[0] = 0; x->last_move = 3; for (unsigned i = 0; i < 2; ++i) { C3GeneralMon *y = &hb.party[1][i]; memset(y->moves, 0, sizeof y->moves); y->moves[0] = 4; y->pp[0] = y->pp_max[0] = 15; y->stats[5] = 2000 + i; }, 1);
    CHECK(x->tormented && !moves_by(&hb, 0) && x->pp[1] == 25 && has(&hb, "It's too confused to do anything!") && !has(&hb, "selfishly"));
    /* It picks its target anew, a partner too. */
    {   unsigned at[4] = {0};
        for (uint32_t seed = 0; seed < 60; ++seed) {
            acts_begin(1, 3, seed); x->pp[0] = 0;
            C3GeneralCommand c[2] = {{0, 1, 2}, {0, 0, 2}};
            CHECK(c3_general_battle_turn(&hb, &pack, c, error));
            if (has(&hb, "came to its senses.")) continue;
            for (uint32_t i = 0; i < hb.event_count; ++i) if (hb.events[i].kind == C3_GB_EVENT_MOVE && hb.events[i].actor == 0) { ++at[hb.events[i].target & 3u]; break; }
        }
        CHECK(!at[0] && at[1] > 8 && at[2] > 8 && at[3] > 8);
    }
    /* What it does carry out: Shadow Rush, Struggle, an Encore's move, and a
     * move without PP, which comes to nothing. */
    ACTS(2, 1, 3, (void)0, 0); CHECK(moves_by(&hb, 0) == 1 && has(&hb, "HERO used"));
    ACTS(2, 1, 3, memset(x->pp, 0, 4), 4); CHECK(moves_by(&hb, 0) == 1 && !has(&hb, "ignored orders"));
    ACTS(2, 1, 3, x->encore_move = 3; x->encore_slot = 1; x->encore_turns = 3, 1); CHECK(moves_by(&hb, 0) == 1 && x->pp[1] == 24);
    /* The trainers (natures 2 and 6): POUND's sequence, then special 0x74 on
     * whoever was attacked. */
    ACTS(2, 1, 4, (void)0, 1);
    CHECK(says(&hb, 0, gone, 0x88, 0) && says(&hb, 1, "HERO ignored orders and\nattacked the opposing trainer!", 0, 1) && says(&hb, 2, gone, 0x74, 0) &&
          hb.events[2].trainer == 2 && !hb.events[0].trainer && !moves_by(&hb, 0) && x->pp[1] == 25);
    ACTS(6, 1, 4, (void)0, 1);
    CHECK(says(&hb, 1, "Unbelievable!\nHERO ignored orders and", 0, 1) && says(&hb, 2, "attacked WES!", 0, 0) && says(&hb, 3, gone, 0x74, 0) && hb.events[3].trainer == 1 && !moves_by(&hb, 0));
    /* On the stage: the attack on the Pokemon, the special on the trainer. */
    {   C3GeneralView v; C3BattlePreviewEvent ev[8]; uint32_t first; memset(&v, 0, sizeof v); v.introduced = 1;
        CHECK(c3_general_view_batch(&v, &hb, ev, 8, &first) >= 4 && ev[0].kind == C3_PREVIEW_EVENT_STATUS && ev[0].effect == 0x88 && !ev[0].trainer);
        CHECK(ev[1].kind == C3_PREVIEW_EVENT_MOVE && ev[1].move == 1 && ev[1].actor == 0 && ev[3].kind == C3_PREVIEW_EVENT_STATUS && ev[3].effect == 0x74 && ev[3].trainer == 1);
    }
    /* Nothing at all (nature 7). */
    ACTS(7, 1, 5, (void)0, 1); CHECK(says(&hb, 1, "HERO is in HYPER MODE!\nIt's too confused to do anything!", 0, 133) && !moves_by(&hb, 0));
    /* Its item (nature 8): none, one that does nothing of itself, one with
     * nothing to do; an HP item at any HP but full, a pinch berry only when
     * pinched, a cure, a Leppa Berry. */
    ACTS(8, 1, 6, x->held_item = 0, 1); CHECK(says(&hb, 1, "HERO tried to use its item\nwithout permission!", 0, 133) && says(&hb, 2, "But it's not holding anything!", 0, 0));
    ACTS(8, 1, 6, x->held_item = 142; x->knocked_off = 1, 1); CHECK(says(&hb, 2, "But it's not holding anything!", 0, 0));
    static const uint16_t idle[] = {186, 200, 142, 139, 143, 44, 168, 133, 138, 180};
    for (unsigned i = 0; i < sizeof idle / sizeof *idle; ++i) {
        ACTS(8, 1, 6, x->held_item = idle[i], 1);
        CHECK(says(&hb, 1, "HERO tried to use its item\nwithout permission!", 0, 133) && says(&hb, 2, "But it didn't know how!", 0, 0) && x->held_item == idle[i] && !moves_by(&hb, 0));
    }
    ACTS(8, 1, 6, x->held_item = 142; x->hp = x->max_hp - 40; before = x->hp, 1);
    CHECK(says(&hb, 0, gone, 0x88, 0) && hb.events[1].kind == C3_GB_EVENT_HP && hb.events[1].hp[0] == before + 30 && says(&hb, 2, "HERO's SITRUS BERRY\nrestored health!", 0, 0) && !x->held_item && !has(&hb, "permission"));
    ACTS(8, 1, 6, x->held_item = 44; x->hp = x->max_hp - 1, 1); CHECK(hb.events[1].kind == C3_GB_EVENT_HP && hb.events[1].hp[0] == x->max_hp && says(&hb, 2, "HERO's BERRY JUICE\nrestored health!", 0, 0) && !x->held_item);
    ACTS(8, 1, 6, x->held_item = 44; x->hp = x->max_hp - 30; before = x->hp, 1); CHECK(hb.events[1].hp[0] == before + 20 && !x->held_item);
    /* Leftovers is not among what it may use; the turn's end still brings it. */
    ACTS(8, 1, 6, x->held_item = 200; x->hp = x->max_hp - 40, 1); CHECK(says(&hb, 2, "But it didn't know how!", 0, 0) && has(&hb, "LEFTOVERS") && x->held_item == 200);
    ACTS(8, 1, 6, x->held_item = 169; x->hp = x->max_hp / 4u, 1); CHECK(x->stages[1] == 1 && !x->held_item && !has(&hb, "permission"));
    ACTS(8, 1, 6, x->held_item = 169; x->hp = x->max_hp / 2u, 1); CHECK(!x->stages[1] && has(&hb, "didn't know how"));
    ACTS(8, 1, 6, x->held_item = 134; x->status = C3_GB_POISON, 1); CHECK(has(&hb, "didn't know how") && x->status == C3_GB_POISON);
    ACTS(8, 1, 6, x->held_item = 135; x->status = C3_GB_POISON, 1); CHECK(!has(&hb, "didn't know how") && !x->status && !x->held_item);
    ACTS(8, 1, 6, x->held_item = 138; knows(x, 2, 0), 1); CHECK(x->pp[2] == 5 && !x->held_item && !has(&hb, "permission"));
    /* Back to its ball (nature 9): the last one can't; else the first in
     * reserve, or whoever the player picks, whatever holds it, with nothing
     * handed on. */
    ACTS(9, 1, 7, (void)0, 1); CHECK(says(&hb, 1, "HERO tried to return to its\nBALL without permission!", 0x3A, 0) && says(&hb, 2, "But it doesn't know how!", 0, 0) && hb.active[0][0] == 0);
    for (int asks = 0; asks < 2; ++asks) {
        acts_begin(9, 3, 8); hb.choose_replace = (uint8_t)asks; x->stages[0] = 3; x->trapped_by = 3; x->rooted = 1; x->confusion = 0; x->focus_energy = 1;
        C3GeneralCommand c[2] = {{0, 1, 2}, {0, 0, 2}};
        CHECK(c3_general_battle_turn(&hb, &pack, c, error) && !has(&hb, "came to its senses."));
        CHECK(says(&hb, 0, gone, 0x88, 0) && says(&hb, 1, "HERO ignored orders and\nreturned to its BALL!", 0, 0) && hb.events[1].kind == C3_GB_EVENT_SWITCH && hb.events[1].recall);
        {   C3GeneralView v; C3BattlePreviewEvent ev[8]; uint32_t first; memset(&v, 0, sizeof v); v.introduced = 1;   /* back into its ball */
            CHECK(c3_general_view_batch(&v, &hb, ev, 8, &first) == 2 && ev[1].kind == C3_PREVIEW_EVENT_MESSAGE && (ev[1].effect & 0x100)); }
        unsigned foe = 0;
        if (asks) {
            CHECK(hb.event_count == 2 && hb.replace_pending == 1 && !moves_by(&hb, 2));
            CHECK(!c3_general_battle_can_replace(&hb, 0, 0, 255) && c3_general_battle_can_replace(&hb, 0, 2, 255));
            { unsigned pos; uint16_t species; CHECK(!c3_general_view_send_out(&hb, 1, &pos, &species)); }
            const uint8_t pick[2] = {2, 255}; CHECK(c3_general_battle_replace(&hb, &pack, pick, error));
            CHECK(goes(hb.events[0].text) && hb.active[0][0] == 2);
            { unsigned pos = 9; uint16_t species; CHECK(c3_general_view_send_out(&hb, 0, &pos, &species) && pos == 0); }
        } else CHECK(goes(hb.events[2].text) && hb.active[0][0] == 2);
        foe = moves_by(&hb, 2);
        CHECK(foe == 1 && !moves_by(&hb, 0) && !hb.passing && !hb.replace_pending && !x->stages[0] && !x->trapped_by && !x->rooted);
        const C3GeneralMon *m = &hb.party[0][hb.active[0][0]];
        CHECK(!m->stages[0] && !m->trapped_by && !m->rooted && !m->focus_energy && !m->hyper && x->hyper);
        CHECK(c3_general_battle_turn(&hb, &pack, c, error) && moves_by(&hb, 0) == 1);
    }
    /* A Choice Band holds it to the move it made, not the one it was given. */
    for (uint32_t seed = 0; seed < 12; ++seed) {
        ACTS(1, 1, seed, x->held_item = 186; x->pp[0] = 0; knows(x, 2, 5), 1);
        CHECK(x->choice_move == x->last_move && x->choice_move == (x->pp[2] == 4 ? 1 : 3));
    }
    ACTS(2, 1, 9, x->held_item = 186, 1); CHECK(!x->choice_move);
    ACTS(2, 1, 9, x->held_item = 186; knows(x, 2, 5); x->encore_move = 1; x->encore_slot = 2; x->encore_turns = 3, 2); CHECK(x->choice_move == 1);
    /* It comes to its senses by itself before a locked move too, but its
     * order is not asked then. */
    {   unsigned calm = 0;
        for (uint32_t seed = 0; seed < 1200; ++seed) {
            acts_begin(2, 1, seed); x->bide = 0; x->charge = 2; x->charge_target = 2; x->status = C3_GB_POISON; turn(&hb, 0, 1);
            CHECK(moves_by(&hb, 0) == 1 && !has(&hb, "ignored orders") && x->status == C3_GB_POISON);
            if (x->hyper) continue;
            ++calm; CHECK(says(&hb, 0, "HERO came to its senses.", 0xA3, 0) && says(&hb, 1, gone, 0x9F, 0));
        }
        CHECK(calm >= 1 && calm <= 16);
    }
}
/* Whom its own choice of move is aimed at: how often each position over 60
 * seeds, three others out. */
static unsigned aimed_at[4];
static void aims_of(uint16_t id, uint8_t rod)
{
    memset(aimed_at, 0, sizeof aimed_at);
    for (uint32_t seed = 0; seed < 60; ++seed) {
        acts_begin(1, 3, seed); C3GeneralMon *x = &hb.party[0][0];
        x->pp[0] = 0; x->moves[1] = x->own_moves[1] = id; if (rod) hb.party[1][1].ability = 0x1F;
        C3GeneralCommand c[2] = {{0, 1, 2}, {0, 0, 2}};
        CHECK(c3_general_battle_turn(&hb, &pack, c, error));
        if (has(&hb, "came to its senses.")) continue;
        CHECK(hb.events[2].kind == C3_GB_EVENT_MOVE && hb.events[2].actor == 0 && hb.events[2].move == id && x->last_move == id); ++aimed_at[hb.events[2].target & 3u];
        /* Whoever it hits is whoever it named. */
        for (uint32_t i = 3; i < hb.event_count && hb.events[i].kind != C3_GB_EVENT_MOVE; ++i) if (hb.events[i].kind == C3_GB_EVENT_HP && (id == 5 || id == 6)) { CHECK(id == 6 || hb.events[i].actor == hb.events[2].target); break; }
    }
}
static void check_rates(void)
{
    C3GeneralMon *x = &hb.party[0][0]; unsigned own = 0, trainer = 0;
    aims_of(3, 0); CHECK(!aimed_at[0] && aimed_at[1] > 8 && aimed_at[2] > 8 && aimed_at[3] > 8);
    aims_of(5, 0); CHECK(!aimed_at[0] && aimed_at[1] > 8 && aimed_at[2] > 8 && aimed_at[3] > 8);
    aims_of(5, 1); CHECK(aimed_at[3] >= 58);                     /* Lightning Rod */
    aims_of(6, 0); CHECK(!aimed_at[0] && !aimed_at[1] && aimed_at[2] > 12 && aimed_at[3] > 12);
    aims_of(2, 0); CHECK(aimed_at[2] >= 58);                     /* both foes: the first, no draw */
    aims_of(7, 0); CHECK(aimed_at[0] >= 58);                     /* Curse, by no Ghost */
    aims_of(8, 0); CHECK(aimed_at[0] >= 58 && x->focus_energy);
    /* A chance of 0 never comes, one of 100 always does, and no outcome has
     * the draw that belongs to the next. */
    for (uint32_t seed = 0; seed < 600; ++seed) {
        acts_begin(0, 2, seed); turn(&hb, 0, 1); CHECK(moves_by(&hb, 0) == 1 && has(&hb, "HERO used"));
        acts_begin(4, 1, seed); x->hyper = 0; turn(&hb, 0, 0); CHECK(!x->hyper && moves_by(&hb, 0) == 1);
        acts_begin(0, 1, seed); x->hyper = 0; turn(&hb, 0, 0); CHECK(x->hyper && !moves_by(&hb, 0));
        acts_begin(0, 1, seed); turn(&hb, 3, 0); CHECK(!x->hyper);
        acts_begin(5, 1, seed); x->status = C3_GB_SLEEP; x->status_turns = 4; turn(&hb, 3, 0); CHECK(x->hyper && x->status == C3_GB_SLEEP);
        acts_begin(10, 1, seed); turn(&hb, 0, 1); if (has(&hb, "came to its senses.")) continue;
        CHECK(has(&hb, "selfishly") != has(&hb, "attacked WES!") && !has(&hb, "opposing trainer")); own += has(&hb, "selfishly"); trainer += has(&hb, "attacked WES!");
    }
    CHECK(own > 240 && trainer > 240);
    /* Not in Hyper Mode, or where a fight has none: it does as told. */
    ACTS(2, 1, 3, x->hyper = 0, 1); CHECK(moves_by(&hb, 0) == 1 && !x->hyper);
    ACTS(2, 1, 3, hb.info.hyper_mode = 0, 1); CHECK(moves_by(&hb, 0) == 1 && x->hyper);
    /* A faster foe's Spite takes the last PP: that comes first. */
    ACTS(2, 1, 3, x->last_move = 3; x->pp[1] = 2; for (unsigned i = 0; i < 2; ++i) { C3GeneralMon *y = &hb.party[1][i]; memset(y->moves, 0, sizeof y->moves); y->moves[0] = 9; y->pp[0] = y->pp_max[0] = 20; y->stats[5] = 2000 + i; }, 1);
    CHECK(!x->pp[1] && has(&hb, "But there was no PP left\nfor the move!") && !has(&hb, "ignored orders"));
    /* The lines of the blow at itself, and of one that knows not what to do. */
    ACTS(3, 1, 3, (void)0, 1); CHECK(says(&hb, 0, "", 0x88, 0) && says(&hb, 1, "HERO is in HYPER MODE!\nIt attacked itself!", 0x57, 0) && x->hp < x->max_hp);
    ACTS(7, 1, 3, (void)0, 1); CHECK(says(&hb, 0, "", 0x88, 0));
    /* The right-hand Pokemon goes back to its ball. */
    acts_begin(9, 3, 8); x->hyper = 0; hb.party[0][1] = hb.party[0][0]; hb.party[0][1].hyper = 1; hb.party[0][0].stats[5] = 1; hb.choose_replace = 1;
    {   C3GeneralCommand c[2] = {{0, 1, 2}, {0, 1, 2}}; const uint8_t pick[2] = {255, 2};
        CHECK(c3_general_battle_turn(&hb, &pack, c, error) && hb.replace_pending == 2 && hb.active[0][1] == 1);
        CHECK(c3_general_battle_replace(&hb, &pack, pick, error) && hb.active[0][1] == 2 && hb.active[0][0] == 0 && !hb.replace_pending);
        CHECK(goes(hb.events[0].text) && hb.events[0].actor == 1 && !moves_by(&hb, 1) && moves_by(&hb, 0) == 1 && moves_by(&hb, 2) == 1);
    }
}
/* CALL: the trainer's call, the name (special 0x57 on the trainer), then one
 * line with what became of it. */
/* Hyper Mode and the other conditions are the Pokemon's: they come from its
 * record and go back to it. */
static const uint8_t *kept(C3GeneralBattle *b)
{
    static uint8_t copy[6][0x138]; C3GeneralRewards rw; memcpy(copy, party, sizeof copy);
    b->outcome = C3_GB_WON; CHECK(c3_general_battle_writeback(b, &pack, copy, &rw) && rw.written);
    return copy[0];
}
static void lasts_begin(int32_t dp, const uint8_t *entry, unsigned at)
{
    hero(5, dp); if (entry) memcpy(party[0] + at, entry, 16);
    CHECK(c3_general_battle_begin(&hb, &pack, 0, party, 3, error));
    for (unsigned i = 0; i < hb.party_count[1]; ++i) { hb.party[1][i].hp = hb.party[1][i].max_hp = 999; hb.party[1][i].stats[1] = 1; }
    hb.party[0][0].stats[5] = 999;
}
static void check_lasts(void)
{
    static const uint8_t hyper[16] = {0, 0x3e, 0, 5, 0xff, 0, 0, 0x91}, fresh[16] = {0, 0x3e, 0, 0, 0xff}, none[16] = {0}, gone[16] = {[7] = 0x91};
    C3GeneralMon *x = &hb.party[0][0];
    /* It begins the battle in it, is reminded of it and leaves in it, its entry as it was. */
    lasts_begin(OPEN, hyper, 0xe8); CHECK(x->hyper); turn(&hb, 3, 0);
    CHECK(x->hyper && has(&hb, "It's ignoring orders!") && has(&hb, "HERO is in HYPER MODE!") && !memcmp(kept(&hb) + 0xe8, hyper, 16));
    /* Once out of it the entry is empty; a new one lasts without an end. */
    x->hyper = 0; CHECK(!memcmp(kept(&hb) + 0xe8, gone, 16));
    lasts_begin(OPEN, NULL, 0); CHECK(!x->hyper && !memcmp(kept(&hb) + 0xe8, none, 16));
    x->hyper = 1; CHECK(!memcmp(kept(&hb) + 0xe8, fresh, 16));
    /* Only a Shadow Pokemon's is read or written. */
    lasts_begin(-100, hyper, 0xe8); CHECK(!x->hyper && !x->shadow && !memcmp(kept(&hb) + 0xe8, hyper, 16));
    /* A fight kind without Hyper Mode leaves it alone, without a word. */
    lasts_begin(OPEN, hyper, 0xe8); hb.info.hyper_mode = 0; turn(&hb, 0, 0);
    CHECK(x->hyper && moves_by(&hb, 0) == 1 && !has(&hb, "HYPER MODE") && !memcmp(kept(&hb) + 0xe8, hyper, 16));
    /* Fainting ends it, whatever felled it; one that came fainted keeps it. */
    for (unsigned bond = 0; bond < 2; ++bond) {
        for (unsigned seed = 0;; ++seed) {
            CHECK(seed < 64);
            lasts_begin(OPEN, hyper, 0xe8); hb.info.hyper_mode = 0; hb.rng.seed = 77 + seed;
            if (bond) { C3GeneralMon *f = &hb.party[1][hb.active[1][0]]; f->hp = 1; f->bond = 1; }
            else { x->hp = 1; hb.party[1][hb.active[1][0]].stats[1] = 999; }
            turn(&hb, 0, 0); if (!x->hp) break;
        }
        CHECK(!x->hyper && (!bond || has(&hb, "with it!")) && !memcmp(kept(&hb) + 0xe8, gone, 16));
    }
    lasts_begin(OPEN, hyper, 0xe8); x->hp = 0; CHECK(!memcmp(kept(&hb) + 0xe8, hyper, 16));
    /* Sleep: the turns that are left, at least one. The others keep their
     * entry; a new one has no end, and bad poison counts from 1 again. */
    static const struct { uint8_t in[8], turns, status, left, out[8]; } c[] = {
        {{0, 8, 0, 0, 5, 2, 0, 0x91}, 3, C3_GB_SLEEP, 2, {0, 8, 0, 0, 2, 0, 0, 0x91}},
        {{0, 8, 0, 0, 0, 0, 0, 0x91}, 1, C3_GB_SLEEP, 1, {0, 8, 0, 0, 1, 0, 0, 0x91}},
        {{0, 8, 0, 0, 2, 4, 0, 0x91}, 1, C3_GB_NONE, 0, {0, 0, 0, 0, 0, 0, 0, 0x91}},
        {{0, 0, 0, 0, 0, 0, 0, 0x91}, 0, C3_GB_SLEEP, 5, {0, 8, 0, 0, 5, 0, 0, 0x91}},
        {{0, 6, 0, 3, 0xff, 0, 0, 0x91}, 0, C3_GB_BURN, 0, {0, 6, 0, 3, 0xff, 0, 0, 0x91}},
        {{0, 6, 0, 3, 0xff, 0, 0, 0x91}, 0, C3_GB_POISON, 0, {0, 3, 0, 0, 0xff, 0, 0, 0x91}},
        {{0, 4, 0, 3, 0xff, 0, 7, 0x91}, 0, C3_GB_TOXIC, 0, {0, 4, 0, 3, 0xff, 0, 1, 0x91}},
        {{0, 0, 0, 0, 0, 0, 0, 0x91}, 0, C3_GB_TOXIC, 0, {0, 4, 0, 0, 0xff, 0, 1, 0x91}},
    };
    for (unsigned i = 0; i < sizeof c / sizeof *c; ++i) {
        uint8_t e[16], v[8]; memcpy(e, c[i].in, 8); memset(e + 8, 0x77, 8); lasts_begin(OPEN, e, 0x64);
        memset(v, 0x77, 8); if (c[i].in[1] != c[i].out[1]) memset(v, 0, 6);   /* a new entry's value starts empty */
        CHECK(x->status_turns == c[i].turns); x->status = c[i].status; x->status_turns = c[i].left;
        const uint8_t *r = kept(&hb); CHECK(!memcmp(r + 0x64, c[i].out, 8) && !memcmp(r + 0x6c, v, 8));
        x->hp = 0; r = kept(&hb); CHECK(!memcmp(r + 0x64, none, 7) && r[0x6b] == 0x91);
        memset(v, 0x77, 8); if (c[i].in[1]) memset(v, 0, 6);
        CHECK(!memcmp(r + 0x6c, v, 8));
    }
}
static void check_calls(void)
{
    static const struct { uint8_t hyper, shadow, asleep, nature; const char *line; uint8_t special, wakes; } c[] = {
        {1, 1, 0, 0, "HERO came to its senses\nfrom the trainer's call!", 0x9F, 0}, {1, 1, 1, 0, "HERO came to its senses\nfrom the trainer's call!", 0xA3, 1},
        {1, 1, 0, 5, "It's no good!\nIt's ignoring orders!", 0x57, 0}, {1, 1, 1, 5, "It's no good!\nIt's ignoring orders!", 0x57, 0},
        {0, 1, 1, 0, "HERO eagerly responded to\nthe call!", 0xA3, 1}, {0, 1, 0, 0, "HERO failed to hear!", 0x57, 0},
        {0, 0, 1, 0, "HERO eagerly responded to\nthe call!", 0xA3, 1}, {0, 0, 0, 0, "It's no good!\nIt's not listening!", 0x57, 0}};
    for (unsigned i = 0; i < sizeof c / sizeof *c; ++i) {
        C3GeneralMon *x = &hb.party[0][0];
        acts_begin(c[i].nature, 1, 20 + i); x->hyper = c[i].hyper; x->shadow = c[i].shadow;
        if (c[i].asleep) { x->status = C3_GB_SLEEP; x->status_turns = 4; }
        turn(&hb, 3, 0);
        CHECK(says(&hb, 0, "WES called HERO!", 0, 0) && says(&hb, 1, "HERO!", 0x57, 0) && hb.events[1].trainer == 1 && says(&hb, 2, c[i].line, c[i].special, 0) && !hb.events[2].trainer);
        CHECK(says(&hb, 3, "", 0x9F, 0) == (c[i].special == 0xA3 && c[i].hyper));
        CHECK((x->status == C3_GB_SLEEP) == (c[i].asleep && !c[i].wakes) && x->hyper == (c[i].hyper && c[i].nature == 5) && !moves_by(&hb, 0));
    }
    /* A call that fails may still wake it, under half the chance, silently. */
    {   unsigned woke = 0;
        for (uint32_t seed = 0; seed < 200; ++seed) {
            C3BattlePack k = pack; k.bytes = malloc(pack.size); CHECK(k.bytes); memcpy(k.bytes, pack.bytes, pack.size);
            for (unsigned l = 0; l < 7; ++l) k.bytes[k.nature_at + 5 * 40 + 0x1F + l] = 60;
            C3GeneralMon *x = &hb.party[0][0]; acts_begin(5, 1, seed); x->status = C3_GB_SLEEP; x->status_turns = 4;
            C3GeneralCommand cc[2] = {{3, 0, 0}, {0}}; CHECK(c3_general_battle_turn(&hb, &k, cc, error)); free(k.bytes);
            if (!x->hyper) continue;
            CHECK(has(&hb, "ignoring orders") && says(&hb, 2, "It's no good!\nIt's ignoring orders!", x->status ? 0x57 : 0xA3, 0));
            woke += !x->status;
        }
        CHECK(woke > 8 && woke < 45);   /* 200 x 40% x 30% */
    }
}

int main(void)
{
    size_t n; uint8_t *bytes = make_hyper_pack(&n);
    CHECK(c3_battle_pack_decode(&pack, bytes, n, error) && pack.nature_count == NATURES && pack.dp_filter_count == 6);
    static C3GeneralBattle b;

    /* Dark levels from the gauge. */
    {   C3GeneralMon m; memset(&m, 0, sizeof m); m.shadow = 1; m.dp_max = 3000;
        const int32_t dp[] = {3000, 2400, 2399, 1800, 1200, 600, 1, 0, -100};
        const unsigned lv[] = {0, 1, 2, 2, 3, 4, 5, 6, 6};
        for (unsigned i = 0; i < 9; ++i) { m.dp = dp[i]; CHECK(c3_general_dark_level(&m) == lv[i]); }
        m.shadow = 0; CHECK(c3_general_dark_level(&m) == 7);
    }
    /* Sent out: filter 0 (-1 DP) once. */
    hero(0, 3000);
    CHECK(c3_general_battle_begin(&b, &pack, 0, party, 1, error));
    CHECK(b.party[0][0].dp_max == 3000 && b.party[0][0].dp == 2900 && b.party[0][0].gauge_dropped);
    /* With the nature rate rows (synthetic: the nature's reliveFightout row 0
     * is 3/2) the drop is -1 x 3/2; a row with waru 0 changes nothing. */
    {   static const uint8_t rates[4] = {3, 2, 1, 0};
        CHECK(c3_battle_pack_set_nature_rates(&pack, rates, sizeof rates) && pack.nature_rate_count == 2);
        hero(0, 3000); CHECK(c3_general_battle_begin(&b, &pack, 0, party, 1, error));
        CHECK(b.party[0][0].dp == 2850 && b.party[0][0].gauge_dropped);
        static const uint8_t none[2] = {1, 0};
        CHECK(c3_battle_pack_set_nature_rates(&pack, none, sizeof none));
        hero(0, 3000); CHECK(c3_general_battle_begin(&b, &pack, 0, party, 1, error));
        CHECK(b.party[0][0].dp == 3000 && b.party[0][0].gauge_dropped);
        CHECK(!c3_battle_pack_set_nature_rates(&pack, rates, 3));
        pack.nature_rate_count = 0; /* back to 1/1 for the rest */
        hero(0, 3000); CHECK(c3_general_battle_begin(&b, &pack, 0, party, 1, error));
    }
    for (unsigned i = 0; i < b.party_count[1]; ++i) b.party[1][i].hp = b.party[1][i].max_hp = 999;  /* nobody faints */
    CHECK(b.party[0][0].moves[0] == SHADOW_RUSH && b.party[0][0].moves[1] == 0x165 && b.party[0][0].own_moves[0] == 1);
    /* The Fire hit never enters; Shadow Rush does (nature 0: 100 at every level). */
    hero(0, OPEN);
    CHECK(c3_general_battle_begin(&b, &pack, 0, party, 1, error));
    for (unsigned i = 0; i < b.party_count[1]; ++i) b.party[1][i].hp = b.party[1][i].max_hp = 999;
    CHECK(b.party[0][0].dp == 2100 && b.party[0][0].moves[1] == 3);
    turn(&b, 0, 1);
    CHECK(!b.party[0][0].hyper && !has(&b, "HYPER MODE"));
    const unsigned foe_hp = b.party[1][b.active[1][0]].hp;
    turn(&b, 0, 0);
    /* Its emotions rise and its action is over: no move, no PP, no last move. */
    CHECK(b.party[0][0].hyper && says(&b, 0, "HERO's emotions rose to\na fever pitch!", 0x88, 0) && says(&b, 1, "It entered HYPER MODE!", 0, 0));
    CHECK(!moves_by(&b, 0) && b.party[0][0].pp[0] == 5 && b.party[0][0].last_move == 0xFFFF && b.party[1][b.active[1][0]].hp == foe_hp);
    { int flagged = 0; for (uint32_t i = 0; i < b.event_count; ++i) flagged |= b.events[i].hyper; CHECK(flagged); }
    CHECK(says(&b, b.event_count - 1, "HERO is in HYPER MODE!", 0x57, 0));      /* end-of-turn reminder */
    /* Nature 4 never enters; a foe's Shadow Pokemon never does. */
    hero(4, 3000); CHECK(c3_general_battle_begin(&b, &pack, 0, party, 2, error));
    for (unsigned t = 0; t < 3 && b.outcome == C3_GB_RUNNING; ++t) turn(&b, 0, 0);
    CHECK(!b.party[0][0].hyper);
    for (unsigned i = 0; i < b.party_count[1]; ++i) CHECK(!b.party[1][i].hyper);
    /* Without the fight kind's Hyper Mode flag nothing happens. */
    {   C3BattlePack k = pack; k.bytes = malloc(pack.size); CHECK(k.bytes); memcpy(k.bytes, pack.bytes, pack.size);
        k.bytes[k.entries_at + 110] = 0;
        hero(0, 3000); CHECK(c3_general_battle_begin(&b, &k, 0, party, 3, error));
        CHECK(b.party[0][0].dp == 3000);
        C3GeneralCommand c[2] = {{0, 0, 2}, {0}}; CHECK(c3_general_battle_turn(&b, &k, c, error));
        CHECK(!b.party[0][0].hyper);
        free(k.bytes);
    }
    /* Misbehaviour in Hyper Mode with a move other than Shadow Rush. */
    check_acts(); check_rates();
    hero(3, OPEN); CHECK(c3_general_battle_begin(&b, &pack, 0, party, 6, error));
    b.party[0][0].hyper = 1; { unsigned before = b.party[0][0].hp; turn(&b, 0, 1);
        CHECK(has(&b, "is in HYPER MODE!\nIt attacked itself!") && has(&b, "It hurt itself in its confusion!") && moves_by(&b, 0) == 0 && b.party[0][0].hp < before); }
    /* Shadow Rush in Hyper Mode obeys, and is a critical hit about 90% of the time. */
    {   unsigned crits = 0, uses = 0;
        for (uint32_t seed = 0; seed < 100; ++seed) {
            hero(0, 3000); CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
            b.party[0][0].hyper = 1; b.party[0][0].stats[5] = 999;
            turn(&b, 0, 0);
            uses += moves_by(&b, 0); crits += has(&b, "critical hit");
        }
        printf("battle-hyper: Shadow Rush in Hyper Mode: %u critical hits in %u uses\n", crits, uses);
        CHECK(uses >= 95 && crits >= 75);
    }
    /* Each action in Hyper Mode: 1 in 256 snaps out on its own. */
    {   unsigned cleared = 0;
        for (uint32_t seed = 0; seed < 1500; ++seed) {
            hero(0, 3000); CHECK(c3_general_battle_begin(&b, &pack, 0, party, seed, error));
            b.party[0][0].hyper = 1; b.party[0][0].stats[5] = 999; turn(&b, 0, 0);
            cleared += !b.party[0][0].hyper && has(&b, "HERO came to its senses.");
        }
        printf("battle-hyper: %u of 1500 actions snapped out by themselves\n", cleared);
        CHECK(cleared >= 1 && cleared <= 20);
    }
    /* Call: success snaps out and drops the gauge (filter 2, -3 DP); nature 5 fails. */
    hero(0, 3000); CHECK(c3_general_battle_begin(&b, &pack, 0, party, 7, error));
    b.party[0][0].hyper = 1; b.party[0][0].stats[5] = 999;
    { C3GeneralCommand cc = {3, 0, 0}; CHECK(c3_general_battle_command_valid(&b, &pack, 0, cc)); }
    { C3GeneralCommand cc = {3, 0, 2}; CHECK(c3_general_battle_command_valid(&b, &pack, 0, cc)); } /* target ignored: the caller's own */
    turn(&b, 3, 0);
    CHECK(!b.party[0][0].hyper && has(&b, "HERO came to its senses\nfrom the trainer's call!") && b.party[0][0].dp == 2900 - 300 && moves_by(&b, 0) == 0);
    hero(5, 3000); CHECK(c3_general_battle_begin(&b, &pack, 0, party, 8, error));
    b.party[0][0].hyper = 1; turn(&b, 3, 0);
    CHECK(b.party[0][0].hyper && has(&b, "It's no good!\nIt's ignoring orders!"));
    /* Out of Hyper Mode Call wakes a sleeper. */
    hero(0, 3000); CHECK(c3_general_battle_begin(&b, &pack, 0, party, 9, error));
    b.party[0][0].status = C3_GB_SLEEP; b.party[0][0].status_turns = 5; b.party[0][0].stats[5] = 999;
    turn(&b, 3, 0);
    CHECK(b.party[0][0].status == C3_GB_NONE && has(&b, "HERO eagerly responded to\nthe call!") && !has(&b, "woke up"));
    check_calls();
    check_lasts();
    /* Experience: a full gauge (level 0) banks none; under 60% (level 3) banks it; the gauge is written back. */
    for (int half = 0; half < 2; ++half) {
        hero(4, half ? 1400 : 3000);
        CHECK(c3_general_battle_begin(&b, &pack, 0, party, 10, error));
        while (b.outcome == C3_GB_RUNNING) turn(&b, 0, 0);
        CHECK(b.outcome == C3_GB_WON);
        uint8_t copy[6][0x138]; memcpy(copy, party, sizeof copy); C3GeneralRewards rw;
        CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw));
        CHECK(half ? g32(copy[0] + 0xe0) > 0 : g32(copy[0] + 0xe0) == 0);
        CHECK((int32_t)g32(copy[0] + 0xdc) == (half ? 1300 : 2900));
    }
    /* #76: fn_802274F0 skips STAB and type effectiveness for Struggle and
     * Shadow Rush, whatever type their rows hold. With the row typed Normal
     * (the HERO's own type, resisted by Fire here, no effect on Ghost) the
     * hit equals the typeless one and no effectiveness message is shown. */
    {   C3BattlePack k = pack; k.bytes = malloc(pack.size); CHECK(k.bytes); memcpy(k.bytes, pack.bytes, pack.size);
        k.bytes[128 + SHADOW_RUSH * 56 + 2] = 0;              /* the move table starts at 128 */
        p16(k.bytes + k.types_at + 0 * 44 + 8 + 10 * 2, 0x42);   /* Normal vs Fire: resisted */
        unsigned dealt[2];
        for (unsigned v = 0; v < 2; ++v) {
            hero(4, 3000); CHECK(c3_general_battle_begin(&b, v ? &k : &pack, 0, party, 11, error));
            for (unsigned i = 0; i < b.party_count[1]; ++i) { b.party[1][i].hp = b.party[1][i].max_hp = 999; b.party[1][i].types[0] = b.party[1][i].types[1] = 10; }
            C3GeneralCommand c[2] = {{0, 0, 2}, {0}}; CHECK(c3_general_battle_turn(&b, v ? &k : &pack, c, error));
            CHECK(moves_by(&b, 0) == 1 && !has(&b, "effective") && !has(&b, "doesn't affect"));
            dealt[v] = 999u - b.party[1][b.active[1][0]].hp;
        }
        CHECK(dealt[0] > 0 && dealt[0] == dealt[1]);
        for (unsigned s = 0; s < 2; ++s) {   /* Shadow Rush, then Struggle, on a Ghost */
            hero(4, 3000); CHECK(c3_general_battle_begin(&b, &k, 0, party, 12, error));
            for (unsigned i = 0; i < b.party_count[1]; ++i) { b.party[1][i].hp = b.party[1][i].max_hp = 999; b.party[1][i].types[0] = b.party[1][i].types[1] = 7; }
            if (s) memset(b.party[0][0].pp, 0, sizeof b.party[0][0].pp);
            C3GeneralCommand c[2] = {{0, (uint8_t)(s ? 4 : 0), 2}, {0}}; CHECK(c3_general_battle_turn(&b, &k, c, error));
            CHECK(!has(&b, "doesn't affect") && b.party[1][b.active[1][0]].hp < 999);
        }
        free(k.bytes);
    }
    c3_battle_pack_free(&pack); free(bytes);
    puts("battle-hyper: entry, misbehaviour, critical rule, reminder, Call, gauge drops and banking ok");
    return 0;
}
