#include "colosseum3ds/battle_general.h"
#include "colosseum3ds/battle_general_view.h"
#include "colosseum3ds/battle_presentation.h"
#include "colosseum3ds/game_state.h"
#include "save_codec.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Host checks for the general story battle (src/battle_general.c).
 * Part 1 builds a small synthetic C3B2 pack (no original data) and checks
 * decoding, encounter info, a won and a lost battle, determinism, the story
 * result codes and the party/prize writeback.
 * Part 2 (PRIVATE, optional): with <battles.c3x> <newgame dir> <save.gci> it
 * runs every admitted encounter of the prepared pack against that save's
 * party with the opponent policy on both sides, and fails if any battle
 * cannot be started or a turn is rejected. */

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #x, error); exit(1); } } while (0)
static char error[256];

#include "battle_pack_fixture.h"
/* The 3D presentation of a log (src/battle_general_view.c): every logged
 * event becomes exactly one presentation event, batches are contiguous and
 * accepted by the presentation timeline, and each send-out starts a batch
 * with the species it brings in. */
static C3GeneralView view;
static C3BattlePresentation timeline;
static unsigned send_outs, hits_with_actor, plays_seen, named_only;
static void check_view(const C3GeneralBattle *b)
{
    static C3BattlePreviewEvent out[C3_PREVIEW_EVENT_LIMIT];
    uint32_t first = 0, expected = 0, n;
    c3_general_view_restart(&view, b);
    while ((n = c3_general_view_batch(&view, b, out, C3_PREVIEW_EVENT_LIMIT, &first))) {
        CHECK(first == expected);
        expected += n;
        CHECK(c3_battle_presentation_submit(&timeline, out, n));
        for (uint32_t i = 0; i < n; ++i) {
            unsigned position; uint16_t species;
            const C3BattlePreviewEvent *e = &out[i];
            int send = c3_general_view_send_out(b, first + i, &position, &species);
            CHECK(send == (e->kind == C3_PREVIEW_EVENT_SEND_OUT));
            if (send) { CHECK(i == 0 || first + i == 0); CHECK(species && position < 4 && e->target == position); ++send_outs; }
            CHECK(e->part_move == b->events[first + i].part_move && (!e->part_move || (e->part_from == b->events[first + i].part_by - 1 && e->part_at == b->events[first + i].part_at)));
            if (e->kind == C3_PREVIEW_EVENT_HP) { CHECK(e->target < 4); hits_with_actor += e->actor < 4; }
            if (e->kind == C3_PREVIEW_EVENT_FAINT) CHECK(e->target < 4 && b->events[first + i].hp[e->target] == 0);
            {   /* A move is only named, unless the event says that it plays. */
                const C3GeneralEvent *g = &b->events[first + i];
                CHECK((e->kind == C3_PREVIEW_EVENT_MOVE) == (g->play_by || g->waza_effect));
                if (g->play_by) { CHECK(e->move == g->play_move && e->actor == g->play_by - 1 && e->target == g->play_at && e->group == e->sequence); ++plays_seen; }
                else if (g->kind == C3_GB_EVENT_MOVE) { CHECK(e->kind == (g->special ? C3_PREVIEW_EVENT_STATUS : C3_PREVIEW_EVENT_MESSAGE) && e->group == e->sequence && e->effect == g->special && !strcmp(e->text, g->text)); ++named_only; }
            }
        }
        /* Play the batch out so the next submit is accepted. */
        timeline.cursor = timeline.count; timeline.last_sequence = out[n - 1].sequence;
    }
    CHECK(expected == b->event_count);
}
/* The 3D battle's message loop (platform/3ds/battle_general_3d.c run)
 * without the stage: whenever the timeline is idle it takes the view's next
 * batch, steps 33 ms frames, and the message box shows log event first +
 * cursor. A held event is released (the player's A) once it has been held
 * for press_after frames. The command phase opens when the log runs out. */
typedef struct {
    uint32_t frames[C3_GB_EVENT_LIMIT]; /* frames each log event was the one on screen */
    uint32_t shown[C3_GB_EVENT_LIMIT];  /* separate times each log event came on screen */
    uint32_t held, held_frames, released_at, commands_at, releases;
} Shown;
static void present_log(const C3GeneralBattle *b, uint32_t press_after, Shown *o)
{
    static C3BattlePreviewEvent batch[C3_PREVIEW_EVENT_LIMIT]; static C3BattlePresentation p; C3GeneralView v;
    uint32_t first = 0, count = 0, waited = 0, last = UINT32_MAX; uint16_t hp[4];
    memset(&v, 0, sizeof v); memset(o, 0, sizeof *o); o->held = UINT32_MAX;
    c3_general_view_restart(&v, b); memcpy(hp, v.hp, sizeof hp); c3_battle_presentation_init(&p, hp);
    for (uint32_t frame = 1; frame < 100000; ++frame) {
        if (p.cursor >= p.count) {
            uint32_t n = c3_general_view_batch(&v, b, batch, C3_PREVIEW_EVENT_LIMIT, &first);
            if (!n) { o->commands_at = frame; return; }
            CHECK(c3_battle_presentation_submit(&p, batch, n)); count = n;
        }
        if (p.held) {
            if (o->held == UINT32_MAX) o->held = first + p.cursor;
            ++o->held_frames;
            if (++waited >= press_after) { c3_battle_presentation_release(&p); o->released_at = frame; ++o->releases; waited = 0; }
        }
        CHECK(c3_battle_presentation_step(&p, 33, NULL, NULL));
        uint32_t at = first + (p.cursor < count ? p.cursor : count - 1);
        CHECK(at < b->event_count); ++o->frames[at];
        if (at != last) { ++o->shown[at]; last = at; }
    }
    CHECK(!"the log never ended");
}
/* A lead Shadow Pokemon's notice closes the opening log; on screen it must
 * stay until the player presses A (here after 10 s), and the command phase
 * opens only after that press. */
static void check_notice_presented(const C3GeneralBattle *b, uint32_t notice, const char *text)
{
    Shown s; const uint32_t press = 300; /* 10 s of 33 ms frames: far longer than any timed event */
    CHECK(notice + 1 == b->event_count && b->events[notice].hold && b->events[notice].cutin && b->events[notice].special == 0x3A);
    CHECK(!strcmp(b->events[notice].text, text));
    present_log(b, press, &s);
    CHECK(s.held == notice && s.releases == 1 && s.held_frames == press);
    CHECK(s.frames[notice] >= press);           /* the notice is the message on screen the whole time */
    CHECK(s.released_at && s.commands_at > s.released_at);
    for (uint32_t i = 0; i < notice; ++i) CHECK(s.frames[i] > 0 && s.frames[i] < press); /* the rest are timed, each shown */
}
static void view_begin(const C3GeneralBattle *b)
{
    static const uint16_t hp[4];
    memset(&view, 0, sizeof view);
    c3_battle_presentation_init(&timeline, hp);
    check_view(b);
}

static void note_foes(const C3GeneralBattle *b);
static C3GeneralOutcome play(C3GeneralBattle *b, const C3BattlePack *p, unsigned *turns)
{
    view_begin(b); note_foes(b);
    while (b->outcome == C3_GB_RUNNING) {
        C3GeneralCommand c[2] = {{0}};
        for (unsigned a = 0; a < b->active_count; ++a)
            if (b->active[0][a] != 255 && b->party[0][b->active[0][a]].hp) CHECK(c3_general_battle_choose(b, p, a, &c[a]));
        CHECK(c3_general_battle_turn(b, p, c, error));
        check_view(b); note_foes(b);
        ++*turns;
    }
    return b->outcome;
}

/* The prize line (fight_common message 0x7546) of the battle's last turn:
 * the message right after the outcome, or NULL when the turn has none. */
static const char *prize_line(const C3GeneralBattle *b)
{
    for (uint32_t i = 0; i < b->event_count; ++i) {
        if (strstr(b->events[i].text, " for winning!")) {
            CHECK(i > 0 && b->events[i - 1].kind == C3_GB_EVENT_OUTCOME && b->events[i].kind == C3_GB_EVENT_MESSAGE);
            CHECK(i + 1 == b->event_count);
            return b->events[i].text;
        }
    }
    return NULL;
}

/* A log by hand: a move that works, one that misses, the Curse of one's own,
 * and a stolen move that plays with its line from the thief. */
static void check_played_view(void)
{
    static C3GeneralBattle b; C3BattlePreviewEvent out[8]; C3GeneralView v; uint32_t first;
    static const C3GeneralEventKind kinds[8] = {C3_GB_EVENT_MESSAGE, C3_GB_EVENT_MOVE, C3_GB_EVENT_HP, C3_GB_EVENT_MOVE, C3_GB_EVENT_MESSAGE, C3_GB_EVENT_MOVE, C3_GB_EVENT_MESSAGE, C3_GB_EVENT_HP};
    memset(&b, 0, sizeof b); b.event_count = 8;
    for (unsigned i = 0; i < 8; ++i) {
        C3GeneralEvent *e = &b.events[i]; e->kind = kinds[i]; e->actor = 1; e->target = 2; e->stat = -1; snprintf(e->text, sizeof e->text, "line %u", i);
        for (unsigned q = 0; q < 4; ++q) e->hp[q] = e->max_hp[q] = 100;
    }
    b.events[1].move = 33; b.events[1].play_by = 2; b.events[1].play_at = 3; b.events[1].play_move = 34;
    for (unsigned i = 0; i < 8; ++i) b.events[i].hidden = (uint8_t)(i & 5), b.events[i].beside = (uint8_t)(i & 1);
    b.events[1].play_charge = 1; b.events[4].part_by = 2; b.events[4].part_at = 0; b.events[4].part_move = 86; b.events[6].part_by = 5; b.events[6].part_at = 1; b.events[6].part_move = 9; b.events[6].play_charge = 0;
    b.events[2].part_by = 1; b.events[2].part_at = 3; b.events[2].part_move = 57;
    b.events[2].actor = b.events[2].target = 3; b.events[2].damage = 40; for (unsigned i = 2; i < 8; ++i) b.events[i].hp[3] = 60;
    b.events[3].move = 45; b.events[5].move = 174; b.events[5].special = 0x2D;
    b.events[6].actor = b.events[6].target = 3; b.events[6].play_by = 4; b.events[6].play_at = 0; b.events[6].play_move = 14;
    b.events[7].actor = b.events[7].target = 0; b.events[7].damage = 40; b.events[7].hp[0] = 60;
    memset(&v, 0, sizeof v); c3_general_view_restart(&v, &b);
    for (unsigned q = 0; q < 4; ++q) v.hp[q] = 100;
    CHECK(c3_general_view_batch(&v, &b, out, 8, &first) == 8 && first == 0);
    CHECK(out[1].kind == C3_PREVIEW_EVENT_MOVE && out[1].move == 34 && out[1].actor == 1 && out[1].target == 3 && out[1].group == out[1].sequence);
    CHECK(out[2].kind == C3_PREVIEW_EVENT_HP && out[2].actor == 1 && out[2].target == 3 && out[2].group == out[1].group);
    CHECK(out[3].kind == C3_PREVIEW_EVENT_MESSAGE && out[3].move == 45 && !out[3].effect && out[3].group == out[3].sequence && out[4].group == out[3].group);
    CHECK(out[5].kind == C3_PREVIEW_EVENT_STATUS && out[5].effect == 0x2D && out[5].actor == 1 && out[5].target == 1 && out[5].group == out[5].sequence);
    CHECK(out[6].kind == C3_PREVIEW_EVENT_MOVE && out[6].move == 14 && out[6].actor == 3 && out[6].target == 0 && out[6].group == out[6].sequence);
    CHECK(out[7].kind == C3_PREVIEW_EVENT_HP && out[7].actor == 3 && out[7].target == 0 && out[7].group == out[6].group);
    for (unsigned i = 0; i < 8; ++i) CHECK(!strcmp(out[i].text, b.events[i].text) && out[i].charge == (i == 1) && out[i].hidden == (i & 5) && out[i].beside == (i & 1));
    /* The target's half goes with its event, whatever that is. */
    CHECK(out[2].part_move == 57 && out[2].part_from == 0 && out[2].part_at == 3 && out[4].part_move == 86 && out[4].part_from == 1 && out[4].part_at == 0);
    for (unsigned i = 0; i < 8; ++i) if (i != 2 && i != 4) CHECK(!out[i].part_move && !out[i].part_from && !out[i].part_at);
}
static void synthetic(void)
{
    check_played_view();
    size_t n; uint8_t *bytes = make_pack(2, 5, &n);
    C3BattlePack pack = {0}; C3BattleEncounterInfo info;
    CHECK(c3_battle_pack_decode(&pack, bytes, n, error));
    CHECK(c3_battle_pack_info(&pack, 0, &info));
    CHECK(info.reason == 0 && info.party_count == 2 && info.active_per_side == 2 && info.wipeout == 1);
    CHECK(info.trainer_id == 10 && info.prize_base == 5 && info.shadow_count == 1);
    CHECK(!strcmp(info.trainer, "WILLIE") && !strcmp(info.title, "RIDER"));
    CHECK(c3_battle_pack_info(&pack, 1, &info) && info.reason == 3);
    CHECK(!c3_battle_pack_info(&pack, 2, &info));
    char name[16]; CHECK(c3_battle_pack_move_name(&pack, 1, name) && !strcmp(name, "TACKLE"));
    C3BattlePack bad = {0};
    bytes[200] ^= 1; CHECK(!c3_battle_pack_decode(&bad, bytes, n, error)); bytes[200] ^= 1;
    CHECK(!c3_battle_pack_decode(&bad, bytes, n - 1, error));
    CHECK(c3_general_effect_modelled(0) && c3_general_effect_modelled(18) && !c3_general_effect_modelled(57));

    uint8_t party[6][0x138], copy[6][0x138];
    static C3GeneralBattle b, again;
    /* Encounter 1 has no opponent party and is refused with its reason. */
    make_party(party, 1, 50, 2, 0);
    CHECK(!c3_general_battle_begin(&b, &pack, 1, party, 7, error) && strstr(error, "no Pokemon"));

    /* Won: two level-50 heroes against two level-5 foes. */
    CHECK(c3_general_battle_begin(&b, &pack, 0, party, 7, error));
    CHECK(b.active_count == 2 && b.party_count[0] == 2 && b.party_count[1] == 2 && b.event_count >= 3);
    /* The opposing Shadow FOE shows Shadow Rush in slot 0 over its own
     * TACKLE (pokemonBiosGetPokemonWazaPtr: a trainer's Pokemon), and its
     * second move as it is. */
    CHECK(b.party[1][0].moves[0] == 0x164 && b.party[1][0].own_moves[0] == 1 && b.party[1][0].own_pp[0] == 35 && b.party[1][0].shadow);
    CHECK(b.party[1][0].trainer && b.party[1][0].hidden == 1 && b.party[1][0].moves[1] == b.party[1][0].own_moves[1]);
    again = b;
    unsigned turns = 0, turns_again = 0;
    CHECK(play(&b, &pack, &turns) == C3_GB_WON);
    CHECK(play(&again, &pack, &turns_again) == C3_GB_WON && turns == turns_again);
    CHECK(!memcmp(&b, &again, sizeof b)); /* deterministic for one seed */
    C3GeneralRewards rw;
    memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw));
    /* fn_8021E754: mult 2 (two Pokemon a side) x base 5 x best level 5 x
     * OkaneBai 1. */
    CHECK(b.okane_bai == 1 && rw.result_code == 2 && !rw.wipeout && rw.prize == 2u * 5u * 5u && !rw.premium);
    /* The won trainer battle ends with the prize line; without a hero name
     * (c3_battle_story_prepare sets it) the fight text's "Player" is used. */
    CHECK(prize_line(&b) && !strcmp(prize_line(&b), "Player got $50 for winning!"));
    /* Each foe: 50 * 5 / 7 * 3 / 2 = 52 split over the heroes that faced it. */
    CHECK(rw.exp[0] + rw.exp[1] > 0 && rw.exp[0] <= 104 && rw.exp[1] <= 104);
    CHECK(g32(copy[0] + 0x5c) == 125000u + rw.exp[0]);
    CHECK(g16(copy[0] + 0x8a) == b.party[0][0].hp && copy[0][0x7a] == b.party[0][0].pp[0]);
    CHECK(rw.written);
    /* Effort: 2 Speed per foe faced, written to +0x98 (Speed is the sixth). */
    CHECK(b.party[0][0].ev_gain[5] + b.party[0][1].ev_gain[5] >= 4 && b.party[0][0].ev_gain[5] <= 4);
    for (unsigned i = 0; i < 2; ++i) CHECK(g16(copy[i] + 0x98 + 10) == b.party[0][i].ev_gain[5]);
    {   /* The held item goes back with the record (an item taken with Thief
         * stays); a trainer's Pokemon with item -1 holds none (#120). */
        static C3GeneralBattle hb; C3BattlePack k = pack; k.bytes = malloc(pack.size); CHECK(k.bytes);
        memcpy(k.bytes, pack.bytes, pack.size);
        uint8_t *t = k.bytes + k.entries_at + 192;
        p32(t + 0x10, 0xffffffffu); p32(t + 80 + 0x10, 205);
        CHECK(c3_general_battle_begin(&hb, &k, 0, party, 7, error));
        CHECK(!hb.party[1][0].held_item && hb.party[1][1].held_item == 205);
        hb = b; hb.party[0][0].held_item = 205; hb.party[0][1].held_item = 0;
        memcpy(copy, party, sizeof copy); p16(copy[1] + 0x88, 183);
        CHECK(c3_general_battle_writeback(&hb, &pack, copy, &rw));
        CHECK(g16(copy[0] + 0x88) == 205 && g16(copy[1] + 0x88) == 0);
        free(k.bytes);
    }
    {   /* backSaveDataFlag clear: result only, the party is untouched. */
        C3BattlePack k = pack; k.bytes = malloc(pack.size); CHECK(k.bytes);
        memcpy(k.bytes, pack.bytes, pack.size); k.bytes[k.entries_at + 88] = 0;
        static C3GeneralBattle nb; unsigned t = 0;
        CHECK(c3_general_battle_begin(&nb, &k, 0, party, 7, error) && play(&nb, &k, &t) == C3_GB_WON);
        memcpy(copy, party, sizeof copy);
        CHECK(c3_general_battle_writeback(&nb, &k, copy, &rw) && rw.result_code == 2 && !rw.written && !rw.prize);
        CHECK(!memcmp(copy, party, sizeof copy));
        /* The prize opcode pays the fight hero copy and prints its line
         * whatever backSaveDataFlag says (only heroBiosCopy depends on it). */
        CHECK(prize_line(&nb) && !strcmp(prize_line(&nb), "Player got $50 for winning!"));
        /* getOkane clear: no prize; getExp clear: no experience or effort. */
        k.bytes[k.entries_at + 88] = 1; k.bytes[k.entries_at + 97] = 0; k.bytes[k.entries_at + 96] = 0;
        CHECK(c3_general_battle_begin(&nb, &k, 0, party, 7, error) && play(&nb, &k, &t) == C3_GB_WON);
        memcpy(copy, party, sizeof copy);
        CHECK(c3_general_battle_writeback(&nb, &k, copy, &rw) && rw.written && !rw.prize && !rw.exp[0] && !rw.exp[1]);
        CHECK(g16(copy[0] + 0x98 + 10) == 0);
        CHECK(!prize_line(&nb)); /* no getOkane: the prize opcode skips the line */
        /* The hero's name and msgctrlMoney's thousands commas: 2 x base
         * 50000 x level 5, the same amount the writeback pays. */
        k.bytes[k.entries_at + 97] = 1; p16(k.bytes + k.entries_at + 180, 50000);
        CHECK(c3_general_battle_begin(&nb, &k, 0, party, 7, error));
        strcpy(nb.side_name[0], "WES");
        CHECK(play(&nb, &k, &t) == C3_GB_WON);
        CHECK(prize_line(&nb) && !strcmp(prize_line(&nb), "WES got $500,000 for winning!"));
        memcpy(copy, party, sizeof copy);
        CHECK(c3_general_battle_writeback(&nb, &k, copy, &rw) && rw.prize == 500000u);
        p16(k.bytes + k.entries_at + 180, 5);
        {   /* OkaneBai 2: a hero Pokemon holding the Amulet Coin (item 189,
             * soubi 0x20) came out; one left in the party does nothing. */
            uint8_t coin[6][0x138]; memcpy(coin, party, sizeof coin);
            p16(coin[1] + 0x88, 189);
            CHECK(c3_general_battle_begin(&nb, &k, 0, coin, 7, error) && nb.okane_bai == 2);
            CHECK(play(&nb, &k, &t) == C3_GB_WON);
            CHECK(prize_line(&nb) && !strcmp(prize_line(&nb), "Player got $100 for winning!"));
            CHECK(c3_general_battle_writeback(&nb, &k, coin, &rw) && rw.prize == 100u);
            /* A single battle (one Pokemon a side): mult 1, and the holder in
             * the second slot never comes out against two level-5 foes. */
            memcpy(coin, party, sizeof coin); p16(coin[1] + 0x88, 189);
            k.bytes[k.entries_at + 122] = 1;
            CHECK(c3_general_battle_begin(&nb, &k, 0, coin, 7, error) && nb.active_count == 1);
            CHECK(play(&nb, &k, &t) == C3_GB_WON && nb.okane_bai == 1);
            CHECK(prize_line(&nb) && !strcmp(prize_line(&nb), "Player got $25 for winning!"));
            k.bytes[k.entries_at + 122] = 2;
            /* okanePool (the colosseum kinds): mult 4 x base 5 x level 5 goes
             * to the Premium pool, with no money and no prize line; the
             * Amulet Coin doubles it too. */
            k.bytes[k.entries_at + 98] = 1;
            CHECK(c3_general_battle_begin(&nb, &k, 0, party, 7, error) && play(&nb, &k, &t) == C3_GB_WON);
            memcpy(coin, party, sizeof coin);
            CHECK(c3_general_battle_writeback(&nb, &k, coin, &rw) && rw.written && !rw.prize && !prize_line(&nb));
            CHECK(rw.premium == 4u * 5u * 5u);
            memcpy(coin, party, sizeof coin); p16(coin[1] + 0x88, 189);
            CHECK(c3_general_battle_begin(&nb, &k, 0, coin, 7, error) && play(&nb, &k, &t) == C3_GB_WON);
            CHECK(c3_general_battle_writeback(&nb, &k, coin, &rw) && rw.premium == 200u && !rw.prize);
            /* scriptAddPremium writes the save flag, not the fight hero copy:
             * backSaveDataFlag clear keeps the pool's share. */
            k.bytes[k.entries_at + 88] = 0;
            CHECK(c3_general_battle_begin(&nb, &k, 0, party, 7, error) && play(&nb, &k, &t) == C3_GB_WON);
            memcpy(coin, party, sizeof coin);
            CHECK(c3_general_battle_writeback(&nb, &k, coin, &rw) && !rw.written && rw.premium == 100u);
            k.bytes[k.entries_at + 88] = 1; k.bytes[k.entries_at + 98] = 0;
        }
        k.bytes[k.entries_at + 97] = 0;
        /* doCriticalAttackFlag clear: no critical hit in many battles. */
        k.bytes[k.entries_at + 102] = 0;
        for (unsigned seed = 0; seed < 40; ++seed) {
            CHECK(c3_general_battle_begin(&nb, &k, 0, party, seed, error));
            while (nb.outcome == C3_GB_RUNNING) {
                C3GeneralCommand c[2] = {{0}};
                for (unsigned a = 0; a < nb.active_count; ++a)
                    if (nb.active[0][a] != 255 && nb.party[0][nb.active[0][a]].hp) CHECK(c3_general_battle_choose(&nb, &k, a, &c[a]));
                CHECK(c3_general_battle_turn(&nb, &k, c, error));
                for (unsigned e = 0; e < nb.event_count; ++e) CHECK(!strstr(nb.events[e].text, "critical"));
            }
        }
        free(k.bytes);
    }
    {   /* A persistent burn enters the battle and is written back. */
        uint8_t burned[6][0x138]; memcpy(burned, party, sizeof burned); p16(burned[0] + 0x64, 6);
        static C3GeneralBattle nb; unsigned t = 0;
        CHECK(c3_general_battle_begin(&nb, &pack, 0, burned, 7, error) && nb.party[0][0].status == C3_GB_BURN);
        CHECK(play(&nb, &pack, &t) == C3_GB_WON);
        memcpy(copy, burned, sizeof copy);
        CHECK(c3_general_battle_writeback(&nb, &pack, copy, &rw));
        CHECK(g16(copy[0] + 0x64) == (nb.party[0][0].hp ? 6u : 0u) && copy[0][0x68] == 0);   /* its entry as it was */
    }

    {   /* Snagging: no Snag Machine or no ball, no throw; a Master Ball snags
         * the Shadow FOE (opponent 0), which then gives no experience. */
        static C3GeneralBattle nb; C3GeneralCommand c[2] = {{0}}; C3ShadowInfo sh;
        CHECK(c3_battle_pack_shadow(&pack, 1, &sh) && sh.catch_rate == 45 && sh.gauge == 30 && sh.snag_flag == 0x84e);
        CHECK(c3_general_battle_begin(&nb, &pack, 0, party, 21, error));
        CHECK(!c3_general_battle_can_snag(&nb, &pack, 0, 1, 2));
        nb.snag = 1; CHECK(!c3_general_battle_can_snag(&nb, &pack, 0, 1, 2));
        nb.balls[1] = 1; nb.balls[4] = 3;
        CHECK(c3_general_battle_can_snag(&nb, &pack, 0, 1, 2) && !c3_general_battle_can_snag(&nb, &pack, 0, 1, 0));
        CHECK(!c3_general_battle_can_snag(&nb, &pack, 0, 1, 3)); /* opponent 1 is not Shadow */
        c[0].kind = 2; c[0].slot = 1; c[0].target = 2;
        CHECK(c3_general_battle_choose(&nb, &pack, 1, &c[1]));
        CHECK(c3_general_battle_turn(&nb, &pack, c, error));
        CHECK(nb.caught[0] == 1 && nb.party[1][0].hp == 0 && nb.balls[1] == 0 && nb.balls_used[1] == 1);
        int gotcha = 0; for (unsigned e = 0; e < nb.event_count; ++e) gotcha |= strstr(nb.events[e].text, "Gotcha!") != NULL;
        CHECK(gotcha && !nb.faced[0][0].met && !nb.faced[1][0].met);   /* the snagged one is no foe any more */
        unsigned t = 0; CHECK(play(&nb, &pack, &t) == C3_GB_WON);
        memcpy(copy, party, sizeof copy);
        CHECK(c3_general_battle_writeback(&nb, &pack, copy, &rw) && rw.caught_count == 1 && rw.caught[0] == 0 && rw.balls_used[1] == 1);
        /* Only opponent 1 (level 5, 50 base EXP) paid: 35 at most per hero. */
        CHECK(rw.exp[0] + rw.exp[1] <= 2u * (50u * 5u / 7u * 3u / 2u));
        C3SnagOwner owner; memset(&owner, 0, sizeof owner); owner.name[1] = 'W'; owner.trainer_id = 0x12345678u; owner.floor = 8; memcpy(owner.attest, "ATST", 4);
        uint8_t rec[0x138];
        CHECK(!c3_general_snag_record(&pack, &nb, 1, &owner, 30, 9, rec));
        CHECK(c3_general_snag_record(&pack, &nb, 0, &owner, 30, 9, rec));
        CHECK(g16(rec) == 2 && rec[0x60] == 5 && rec[0x0f] == 1 && g16(rec + 0xd8) == 1 && g32(rec + 0xdc) == 3000u);
        CHECK(g32(rec + 0x14) == 0x12345678u && g16(rec + 0x0c) == 8 && !memcmp(rec + 8, "ATST", 4) && rec[0x19] == 'W');
        CHECK(g32(rec + 4) % 25u == nb.party[1][0].nature && g16(rec + 0x8a) == g16(rec + 0x8c) && g16(rec + 0x78) == 1);
        CHECK(g16(rec + 0x2e) == 'F' && g16(rec + 0x30) == 'O' && g16(rec + 0x32) == 'E' && !g16(rec + 0x34));
        /* Poke Balls against a full-HP rate-45 Shadow: shakes follow the
         * original formula; the throw always uses the ball up. */
        unsigned caught = 0, thrown = 0;
        for (uint32_t seed = 0; seed < 200; ++seed) {
            CHECK(c3_general_battle_begin(&nb, &pack, 0, party, seed, error));
            nb.snag = 1; nb.balls[4] = 1;
            C3GeneralCommand d[2] = {{2, 4, 2}, {0}};
            CHECK(c3_general_battle_choose(&nb, &pack, 1, &d[1]));
            CHECK(c3_general_battle_turn(&nb, &pack, d, error));
            ++thrown; caught += nb.caught[0] == 4;
            CHECK(nb.balls[4] == 0 && nb.balls_used[4] == 1);
        }
        /* #120: a ball thrown instead of a move ends Fury Cutter's run. */
        CHECK(c3_general_battle_begin(&nb, &pack, 0, party, 7, error));
        nb.snag = 1; nb.balls[4] = 1; nb.party[0][nb.active[0][0]].fury = 3;
        {   C3GeneralCommand d[2] = {{2, 4, 2}, {0}};
            CHECK(c3_general_battle_choose(&nb, &pack, 1, &d[1]));
            CHECK(c3_general_battle_turn(&nb, &pack, d, error));
            CHECK(nb.caught[0] == 4 || !nb.party[0][nb.active[0][0]].fury); }
        /* odds = 45*10/10*(3M-2M)/(3M) = 15: 0xFFFF0/sqrt(sqrt(0xFF0000/15)) = 0xFFFF0/32 = 32767.5 -> 32767,
         * so each shake passes about half the time: four in a row ~ 1/16. */
        CHECK(caught > 0 && caught < 40);
        printf("battle-general: snag synthetic %u of %u Poke Balls caught\n", caught, thrown);
    }
    /* Level up: a level-5 hero with almost enough experience. */
    make_party(party, 1, 5, 1, 0); p32(party[0] + 0x5c, 215); /* 6^3 = 216 */
    CHECK(c3_general_battle_begin(&b, &pack, 0, party, 3, error));
    turns = 0; C3GeneralOutcome o = play(&b, &pack, &turns);
    memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw));
    if (rw.exp[0]) {
        CHECK(copy[0][0x60] > 5 && rw.levels_gained[0] == copy[0][0x60] - 5);
        CHECK(g16(copy[0] + 0x8c) > g16(party[0] + 0x8c));
        /* Level 6 teaches GROWL into the free third slot with full PP. */
        CHECK(rw.learned_count[0] == 1 && rw.learned[0][0] == 2 && !rw.skipped_count[0]);
        CHECK(g16(copy[0] + 0x80) == 2 && copy[0][0x82] == 40);
    }
    CHECK(rw.result_code == (o == C3_GB_WON ? 2u : 3u));

    /* Shadow Pokemon bank experience instead of levelling. */
    make_party(party, 1, 50, 1, 1);
    CHECK(c3_general_battle_begin(&b, &pack, 0, party, 11, error));
    turns = 0; CHECK(play(&b, &pack, &turns) == C3_GB_WON);
    memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw));
    CHECK(rw.exp[0] && g32(copy[0] + 0xe0) == rw.exp[0] && g32(copy[0] + 0x5c) == 125000u && copy[0][0x60] == 50);
    c3_battle_pack_free(&pack); free(bytes);

    /* Lost: one level-3 hero against two level-90 foes; wipeout is reported. */
    bytes = make_pack(1, 90, &n);
    CHECK(c3_battle_pack_decode(&pack, bytes, n, error));
    make_party(party, 2, 3, 1, 0);
    CHECK(c3_general_battle_begin(&b, &pack, 0, party, 5, error));
    turns = 0; CHECK(play(&b, &pack, &turns) == C3_GB_LOST);
    CHECK(!prize_line(&b)); /* a loss has no prize line */
    /* Defect #30: fightActionFlowSyuuryou's loss messages, fight_common
     * 0x7547 then 0x7548, with the hero's name (control 0x13). */
    CHECK(b.event_count >= 2);
    CHECK(b.events[b.event_count - 2].kind == C3_GB_EVENT_OUTCOME &&
          !strcmp(b.events[b.event_count - 2].text, "Player is out of usable\nPOK\xc3\xa9MON!"));
    CHECK(b.events[b.event_count - 1].kind == C3_GB_EVENT_MESSAGE && !strcmp(b.events[b.event_count - 1].text, "Player whited out!"));
    for (uint32_t i = 0; i < b.event_count; ++i) CHECK(!strstr(b.events[i].text, "lost to"));
    memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw));
    CHECK(rw.result_code == 3 && rw.wipeout && rw.prize == 0 && !rw.premium && g16(copy[0] + 0x8a) == 0);
    /* A finished battle refuses further turns; a mismatched party is refused. */
    C3GeneralCommand c[2] = {{0}};
    CHECK(!c3_general_battle_turn(&b, &pack, c, error));
    p16(copy[0], 1); CHECK(!c3_general_battle_writeback(&b, &pack, copy, &rw));
    c3_battle_pack_free(&pack); free(bytes);
    puts("battle-general: synthetic pack, win/loss, determinism and writeback ok");
}

/* Which opponent party members were ever sent out, from the log. */
static unsigned foes_seen, foe_order_len;
static char foe_order[C3_GB_PARTY + 1];
static void note_foes(const C3GeneralBattle *b)
{
    for (uint32_t i = 0; i < b->event_count; ++i)
        for (unsigned pos = 2; pos < 4; ++pos) {
            unsigned m = b->events[i].mon[pos];
            if (m == 255 || m >= C3_GB_PARTY || (foes_seen >> m & 1u)) continue;
            foes_seen |= 1u << m;
            if (foe_order_len < C3_GB_PARTY) { foe_order[foe_order_len++] = (char)('0' + m); foe_order[foe_order_len] = 0; }
        }
}

/* A trainer with more Pokemon than positions: a fainted foe is replaced by
 * the next one in reserve at once (doubles and singles), the
 * battle goes on while any is left, and the Shadow Pokemon kept in reserve
 * comes out and can be snagged. */
static void reserve_replacement(void)
{
    for (unsigned per_side = 1; per_side <= 2; ++per_side) {
        size_t n; uint8_t *bytes = make_pack(2, 5, &n);
        uint8_t *r = bytes + g32(bytes + 124);             /* encounter 0 */
        r[2] = 3; r[122] = (uint8_t)per_side;
        for (unsigned k = 0; k < 3; ++k) {                  /* FOE x3, the Shadow one last */
            uint8_t *t = r + 192 + k * 80;
            memset(t, 0, 80); t[4] = 5; p16(t + 10, 2); t[3] = k == 2; p32(t + 0x34, 1);
        }
        c3_save_codec_sha1(bytes + 72, bytes + 128, n - 128);
        C3BattlePack pack = {0};
        CHECK(c3_battle_pack_decode(&pack, bytes, n, error));
        uint8_t party[6][0x138]; make_party(party, 1, 50, 2, 0);
        static C3GeneralBattle b;
        CHECK(c3_general_battle_begin(&b, &pack, 0, party, 77, error));
        CHECK(b.party_count[1] == 3 && b.active_count == per_side && b.party[1][2].shadow == 1);
        CHECK(b.active[1][0] == 0 && (per_side == 1 || b.active[1][1] == 1));
        view_begin(&b);
        b.snag = 1; b.balls[1] = 1;
        unsigned turns = 0, third_turn = 0; int snagged = 0;
        while (b.outcome == C3_GB_RUNNING && turns < 40) {
            C3GeneralCommand c[2] = {{0}};
            int ball = 0; /* one ball a turn (fightTrainerIsSelectedItemBall) */
            for (unsigned a = 0; a < b.active_count; ++a) {
                if (b.active[0][a] == 255 || !b.party[0][b.active[0][a]].hp) continue;
                /* Snag the Shadow Pokemon once it is out, else TACKLE the
                 * first live foe. */
                int thrown = 0;
                for (unsigned t = 2; t < 2u + b.active_count && !thrown && !ball; ++t)
                    if (c3_general_battle_can_snag(&b, &pack, a, 1, t)) { c[a].kind = 2; c[a].slot = 1; c[a].target = (uint8_t)t; thrown = ball = 1; }
                if (!thrown) {
                    c[a].kind = 0; c[a].slot = 0; c[a].target = 2;
                    for (unsigned t = 2; t < 2u + b.active_count; ++t)
                        if (b.active[1][t - 2] != 255 && b.party[1][b.active[1][t - 2]].hp) { c[a].target = (uint8_t)t; if (!a) break; }   /* the second not at whoever the first makes come out */
                }
            }
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
            check_view(&b); ++turns;
            for (uint32_t i = 0; i < b.event_count; ++i) {
                if (strstr(b.events[i].text, "sent out FOE") && b.events[i].mon[b.events[i].actor] == 2) third_turn = turns;
                snagged |= strstr(b.events[i].text, "was snagged!") != NULL;
            }
            /* While a foe is left in reserve the side is never empty. */
            unsigned reserve = 0, active = 0;
            for (unsigned i = 0; i < 3; ++i) reserve += b.party[1][i].hp != 0;
            for (unsigned a = 0; a < b.active_count; ++a) active += b.active[1][a] != 255 && b.party[1][b.active[1][a]].hp;
            if (reserve) CHECK(b.outcome == C3_GB_RUNNING && active == (reserve < per_side ? reserve : per_side));
        }
        CHECK(third_turn && snagged && b.caught[2] == 1);
        CHECK(b.outcome == C3_GB_WON);
        C3GeneralRewards rw; uint8_t copy[6][0x138]; memcpy(copy, party, sizeof copy);
        CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw));
        CHECK(rw.caught_count == 1 && rw.caught[0] == 2 && rw.balls_used[1] == 1 && rw.result_code == 2);
        c3_battle_pack_free(&pack); free(bytes);
        printf("battle-general: reserve replacement (%u a side): third foe out on turn %u, snagged, won in %u turns\n", per_side, third_turn, turns);
    }
}

/* fn_8022E6F0 mode 0: an opposing Shadow Pokemon's first appearance, the
 * partner's notice with the aura special, once per Pokemon, only with the
 * fight kind's doHizukiAiFlag (+15); encounter 0x11's snag tutorial. */
static unsigned find_text(const C3GeneralBattle *b, const char *text, uint32_t from)
{
    for (uint32_t i = from; i < b->event_count; ++i) if (!strcmp(b->events[i].text, text)) return i;
    return UINT32_MAX;
}
static void shadow_appearance(void)
{
    size_t n; uint8_t *bytes = make_pack(2, 5, &n);
    uint8_t *r = bytes + g32(bytes + 124);
    r[2] = 3;
    for (unsigned k = 0; k < 3; ++k) { uint8_t *t = r + 192 + k * 80; memset(t, 0, 80); t[4] = 5; p16(t + 10, 2); t[3] = k == 2; p32(t + 0x34, 1); }
    r[88 + 15] = 1;
    c3_save_codec_sha1(bytes + 72, bytes + 128, n - 128);
    C3BattlePack pack = {0}; CHECK(c3_battle_pack_decode(&pack, bytes, n, error));
    C3BattleEncounterInfo info; CHECK(c3_battle_pack_info(&pack, 0, &info) && info.partner_aura == 1);
    uint8_t party[6][0x138]; make_party(party, 1, 50, 2, 0);
    static C3GeneralBattle b;
    static const char aura[] = "RUI: Oh! WES!\nThere's a POK\xc3\xa9MON with a black aura!";
    static const char named[] = "RUI: Oh!\nThere's a SHADOW POK\xc3\xa9MON!";
    for (unsigned variant = 0; variant < 3; ++variant) {   /* 0 black aura (0x7717), 1 flag 0x9A0 (0x770A), 2 kind flag clear */
        pack.bytes[pack.entries_at + 88 + 15] = variant == 2 ? 0 : 1;
        CHECK(c3_general_battle_begin(&b, &pack, 0, party, 31, error));
        strcpy(b.side_name[0], "WES"); strcpy(b.partner_name, "RUI"); b.shadow_named = variant == 1; b.balls[4] = 3;
        uint32_t before = b.event_count;
        c3_general_battle_appear_checks(&b); CHECK(b.event_count == before); /* the Shadow one waits in reserve */
        view_begin(&b);
        int noticed = 0;
        while (b.outcome == C3_GB_RUNNING) {
            C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}};
            for (unsigned a = 0; a < 2; ++a) for (unsigned t = 3; t >= 2; --t) if (b.active[1][t - 2] != 255 && b.party[1][b.active[1][t - 2]].hp) c[a].target = (uint8_t)t;
            CHECK(c3_general_battle_turn(&b, &pack, c, error)); check_view(&b);
            uint32_t i = find_text(&b, variant == 1 ? named : aura, 0);
            if (variant == 2) { CHECK(i == UINT32_MAX && find_text(&b, named, 0) == UINT32_MAX); continue; }
            if (i == UINT32_MAX) continue;
            const C3GeneralEvent *e = &b.events[i];
            CHECK(!noticed && i > 0 && b.events[i - 1].kind == C3_GB_EVENT_SWITCH && strstr(b.events[i - 1].text, "sent out FOE"));
            CHECK(e->kind == C3_GB_EVENT_MESSAGE && e->special == 0x3A && e->cutin == 1 && e->actor >= 2 && b.events[i].mon[e->actor] == 2);
            CHECK(b.party[1][2].gauge_dropped == 1);
            /* Told once, as it comes out; the turn goes on from there. */
            CHECK(find_text(&b, variant == 1 ? named : aura, i + 1) == UINT32_MAX);
            noticed = 1;
        }
        CHECK(variant == 2 ? !noticed : noticed);
    }
    pack.bytes[pack.entries_at + 88 + 15] = 1;
    {   /* A Shadow lead: noticed at the start (fightActionFlowKaisiPost), once. */
        uint8_t *t0 = pack.bytes + pack.entries_at + 192, *t2 = t0 + 2 * 80;
        t0[3] = 1; t2[3] = 0;
        CHECK(c3_general_battle_begin(&b, &pack, 0, party, 32, error));
        strcpy(b.side_name[0], "WES"); strcpy(b.partner_name, "RUI"); b.balls[4] = 3;
        uint32_t before = b.event_count;
        c3_general_battle_appear_checks(&b);
        CHECK(b.event_count == before + 1 && !strcmp(b.events[before].text, aura) && b.events[before].special == 0x3A && b.events[before].actor == 2);
        c3_general_battle_appear_checks(&b); CHECK(b.event_count == before + 1);
        /* Order: the notice closes the opening log, after every send-out, so
         * both presentations (the 3D view's batches, the plain scene's event
         * walk) show it before the command phase they open once the log is
         * exhausted; the first turn's log does not repeat it. */
        CHECK(before + 1 == b.event_count && b.events[before - 1].kind == C3_GB_EVENT_SWITCH);
        {
            static C3BattlePreviewEvent out[C3_PREVIEW_EVENT_LIMIT]; uint32_t first, k, emitted = 0; C3GeneralView v; memset(&v, 0, sizeof v);
            while ((k = c3_general_view_batch(&v, &b, out, C3_PREVIEW_EVENT_LIMIT, &first))) emitted = first + k;
            CHECK(emitted == b.event_count); /* the command phase opens only here, after the notice */
            static C3GeneralBattle t; t = b;
            C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}};
            CHECK(c3_general_battle_turn(&t, &pack, c, error));
            for (uint32_t i = 0; i < t.event_count; ++i) CHECK(!t.events[i].special && !t.events[i].cutin && strcmp(t.events[i].text, aura));
        }
        view_begin(&b);
        {   /* the 3D view: the aura is a battle special on the Pokemon (a status-style event) */
            static C3BattlePreviewEvent out[C3_PREVIEW_EVENT_LIMIT]; uint32_t first, k; C3GeneralView v; memset(&v, 0, sizeof v);
            int found = 0;
            while ((k = c3_general_view_batch(&v, &b, out, C3_PREVIEW_EVENT_LIMIT, &first)))
                for (uint32_t j = 0; j < k; ++j) if (first + j == before) { CHECK(out[j].kind == C3_PREVIEW_EVENT_STATUS && out[j].effect == 0x3A && out[j].target == 2 && out[j].cutin); found = 1; }
            CHECK(found);
        }
        check_notice_presented(&b, before, aura);
        /* Encounter 0x11: special 0xD9, the tutorial, POUND's attack sequence, and 0x772B without balls. */
        for (unsigned balls = 0; balls < 2; ++balls) {
            CHECK(c3_general_battle_begin(&b, &pack, 0, party, 33, error));
            b.encounter = 0x11; strcpy(b.side_name[0], "WES"); strcpy(b.partner_name, "RUI"); b.balls[4] = (uint16_t)balls;
            before = b.event_count;
            c3_general_battle_appear_checks(&b);
            static const char *const pages[] = {
                "RUI: WES!\nIt's that one! That POK\xc3\xa9MON!",
                "RUI: Those jerks captured me because\nI saw that POK\xc3\xa9MON.",
                "RUI: I can see a black aura coming from it.\nThey must have done something to that", "POK\xc3\xa9MON!",
                "",
                "RUI: WES, be careful!\nThis POK\xc3\xa9MON isn't afraid to attack", "people!",
                "RUI: I know, WES!\nI hate to say this, but there's no other", "choice.",
                "RUI: Get that POK\xc3\xa9MON back from the\nbad guys!", "Please, you have to!",
                "RUI: You can...\nActually, only you can do it!",
                "RUI: ...Huh? Whaaaaat?!\nWhy don't you have any POK\xc3\xa9 BALLS", "with you?"};
            unsigned count = balls ? 12 : 14;
            CHECK(b.event_count == before + count);
            for (unsigned k = 0; k < count; ++k) CHECK(!strcmp(b.events[before + k].text, pages[k]) && b.events[before + k].actor == 2);
            CHECK(b.events[before].special == 0xD9 && b.events[before].cutin == 1);
            /* every page of the partner's waits for A; POUND's attack sequence does not */
            for (unsigned k = 0; k < count; ++k) CHECK(b.events[before + k].hold == (k != 4));
            CHECK(b.events[before + 4].waza_effect == 1 && b.events[before + 5].special == 0xD9);
            view_begin(&b); /* every event maps (the attack sequence is a move event without a target) */
        }
        t0[3] = 0; t2[3] = 1;
    }
    c3_battle_pack_free(&pack); free(bytes);
    puts("battle-general: Shadow appearance (0x7717, 0x770A, encounter 0x11 tutorial, kind flag, once) ok");
}

/* Encounter 525's shape: a CPU trainer on side 0 (pack v3 side-0 section).
 * A v2 pack refuses it (player side is not the hero); a v3 pack fights it
 * with the trainer AI on both sides and writes nothing back. */
static uint8_t *make_side0_pack(int version3, size_t *size)
{
    size_t n; uint8_t *base = make_pack(2, 5, &n);
    size_t extra = version3 ? 4 + 580 + 4 + 4 + 4 + 4 + 2 : 0; /* side-0 row, then empty AI, nature and filter sections */
    uint8_t *b = calloc(1, n + extra);
    memcpy(b, base, n); free(base);
    uint8_t *r = b + g32(b + 124);           /* encounter 0 */
    p16(r + 8 + 24, 780); p32(r + 8 + 28, 0); /* slot 0: CPU trainer 780 */
    if (version3) {
        uint8_t *s = b + n;
        p32(s, 1); s += 4;
        p16(s, 0); s[2] = 1;
        uint8_t *t = s + 68;                  /* one level-60 HERO, TACKLE */
        t[4] = 60; p16(t + 10, 1); p32(t + 0x34, 1);
        p16(s + 4 + 0x14, 75); p16(s + 4 + 0x16, 21); p16(s + 4 + 0x22, 21); p16(r + 128 + 0x14, 14); /* items (trainer row +0x14) */
        strcpy((char *)s + 548, "EAGUN"); strcpy((char *)s + 564, "ELDER");
        p32(b + 4, 3);
    }
    p32(b + 8, (uint32_t)(n + extra));
    c3_save_codec_sha1(b + 72, b + 128, n + extra - 128);
    *size = n + extra;
    return b;
}
static void side0_cpu(void)
{
    size_t n; uint8_t *bytes = make_side0_pack(0, &n);
    C3BattlePack pack = {0}; C3BattleEncounterInfo info;
    CHECK(c3_battle_pack_decode(&pack, bytes, n, error));
    CHECK(c3_battle_pack_info(&pack, 0, &info) && info.reason == 1 && !info.cpu_side0);
    c3_battle_pack_free(&pack); free(bytes);

    bytes = make_side0_pack(1, &n);
    CHECK(c3_battle_pack_decode(&pack, bytes, n, error) && pack.side0_count == 1);
    CHECK(c3_battle_pack_info(&pack, 0, &info) && info.reason == 0 && info.cpu_side0 && info.side0_party_count == 1);
    CHECK(!strcmp(info.side0_trainer, "EAGUN") && !strcmp(info.side0_title, "ELDER"));
    {   /* a damaged side-0 row is refused */
        C3BattlePack bad = {0}; uint8_t *copy = malloc(n); CHECK(copy); memcpy(copy, bytes, n);
        copy[n - 18 - 580 + 2] = 7; c3_save_codec_sha1(copy + 72, copy + 128, n - 128);
        CHECK(!c3_battle_pack_decode(&bad, copy, n, error)); free(copy);
    }
    uint8_t party[6][0x138], copy[6][0x138];
    make_party(party, 2, 3, 1, 0);           /* the hero's own party is not used */
    static C3GeneralBattle b, again;
    CHECK(c3_general_battle_begin(&b, &pack, 0, party, 9, error));
    CHECK(b.party_count[0] == 1 && b.party[0][0].species == 1 && b.party[0][0].level == 60);
    {   char line[96]; snprintf(line, sizeof line, "%s %s\nwould like to battle!", b.info.title, b.info.trainer); CHECK(!strcmp(b.events[0].text, line));
        /* The other trainer names himself too: no "Go!". */
        int sent = 0; snprintf(line, sizeof line, "ELDER EAGUN\nsent out %s!", b.party[0][0].name);
        for (uint32_t i = 1; i < b.event_count; ++i) sent |= !strcmp(b.events[i].text, line);
        CHECK(sent); }
    /* Each trainer's own items, the same two in one entry. */
    CHECK(b.trainer_bag[0][0].item == 75 && b.trainer_bag[0][0].count == 1 && b.trainer_bag[0][1].item == 21 && b.trainer_bag[0][1].count == 2 && !b.trainer_bag[0][2].item);
    CHECK(b.trainer_bag[1][0].item == 14 && b.trainer_bag[1][0].count == 1 && !b.trainer_bag[1][1].item);
    again = b;
    /* The hero's commands are ignored: Struggle at an empty slot would be invalid. */
    unsigned turns = 0;
    while (b.outcome == C3_GB_RUNNING) {
        C3GeneralCommand junk[2] = {{1, 5, 9}, {1, 5, 9}};
        CHECK(c3_general_battle_turn(&b, &pack, junk, error)); ++turns;
    }
    CHECK(b.outcome == C3_GB_WON && turns < 20);
    CHECK(strstr(b.events[b.event_count - 1].text, "EAGUN won"));
    CHECK(b.info.get_money && !prize_line(&b)); /* no hero on side 0: no prize line */
    unsigned t2 = 0; CHECK(play(&again, &pack, &t2) == C3_GB_WON && t2 == turns);
    C3GeneralRewards rw; memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw));
    CHECK(rw.result_code == 2 && !rw.written && !rw.wipeout && !rw.prize && !rw.exp[0]);
    CHECK(!memcmp(copy, party, sizeof copy));
    c3_battle_pack_free(&pack); free(bytes);
    puts("battle-general: side-0 CPU trainer (encounter 525 shape) ok");
}

/* Writeback invariants for one finished story battle against the
 * untouched party: nothing changes without backSaveDataFlag; otherwise
 * species and identity stay, HP/PP/levels/effort stay legal, experience
 * never drops and matches the level, and the result follows the outcome. */
static unsigned checked_writebacks, checked_premiums;
static void check_writeback(const C3BattlePack *pack, const C3GeneralBattle *b, const C3BattleEncounterInfo *info,
                            uint8_t before[6][0x138], uint8_t after[6][0x138], const C3GeneralRewards *rw)
{
    CHECK(rw->result_code == (b->outcome == C3_GB_WON ? 2u : 3u));
    {   /* The prize line: a won hero battle with getOkane (not okanePool),
         * and the amount recomputed as fn_8021E754 does: mult 2 with two
         * Pokemon a side, the opponent trainer kind's base, the highest
         * opponent level, and OkaneBai 2 only with an Amulet Coin holder. */
        unsigned best = 0, coin = 0;
        for (unsigned i = 0; i < b->party_count[1]; ++i) if (b->party[1][i].level > best) best = b->party[1][i].level;
        for (unsigned i = 0; i < b->party_count[0]; ++i) coin |= b->party[0][i].held_item == 189;
        CHECK(b->okane_bai == 1 || (b->okane_bai == 2 && coin));
        unsigned long expected = (info->active_per_side > 1 ? 2ul : 1ul) * info->prize_base * best * b->okane_bai;
        if (b->outcome == C3_GB_WON && info->get_money && !info->money_pool && info->back_save && !info->cpu_side0)
            CHECK(rw->prize == expected);
        /* okanePool: mult 4 into the Premium pool, whatever backSave says. */
        if (b->outcome == C3_GB_WON && info->get_money && info->money_pool && !info->cpu_side0) {
            CHECK(rw->premium == 4ul * info->prize_base * best * b->okane_bai && !rw->prize); ++checked_premiums;
        } else CHECK(!rw->premium);
        const char *line = prize_line(b);
        if (b->outcome != C3_GB_WON || !info->get_money || info->money_pool || info->cpu_side0) CHECK(!line);
        else if (b->event_count < C3_GB_EVENT_LIMIT) {
            CHECK(line && strchr(line, '$'));
            unsigned long amount = 0;
            for (const char *c = strchr(line, '$') + 1; (*c >= '0' && *c <= '9') || *c == ','; ++c)
                if (*c != ',') amount = amount * 10u + (unsigned long)(*c - '0');
            CHECK(!rw->written || amount == rw->prize);
        }
    }
    if (info->cpu_side0) { /* the hero only watched: no whiteout, nothing written */
        CHECK(!rw->wipeout && !rw->written && !rw->prize && !memcmp(before, after, 6 * 0x138)); return; }
    CHECK(rw->wipeout == (b->outcome != C3_GB_WON && info->wipeout));
    if (!info->back_save) { CHECK(!rw->written && !memcmp(before, after, 6 * 0x138)); return; }
    CHECK(rw->written);
    CHECK(info->get_money || !rw->prize);
    CHECK(b->outcome == C3_GB_WON || !rw->prize);
    for (unsigned i = 0; i < 6; ++i) {
        const uint8_t *x = before[i], *y = after[i];
        CHECK(g16(x) == g16(y) && !memcmp(x + 4, y + 4, 0x58));
        if (!g16(x)) { CHECK(!memcmp(x, y, 0x138)); continue; }
        CHECK(g16(y + 0x8a) <= g16(y + 0x8c));
        CHECK(g32(y + 0x5c) >= g32(x + 0x5c) && y[0x60] >= x[0x60] && y[0x60] <= 100);
        CHECK(info->get_exp || g32(y + 0x5c) == g32(x + 0x5c));
        unsigned total = 0;
        for (unsigned j = 0; j < 6; ++j) { unsigned ev = g16(y + 0x98 + 2 * j); CHECK(ev <= 255 && ev >= g16(x + 0x98 + 2 * j)); total += ev; }
        CHECK(total <= 510 || total == 0);
        unsigned status = g16(y + 0x64); CHECK(status == 0 || (status >= 3 && status <= 8));
        if (!g16(y + 0x8a)) CHECK(status == 0);
        for (unsigned j = 0; j < 4; ++j) if (g16(y + 0x78 + 4 * j)) {
            C3GeneralMoveInfo mv; CHECK(c3_battle_pack_move(pack, g16(y + 0x78 + 4 * j), &mv));
            CHECK(y[0x7a + 4 * j] <= mv.pp * (5u + (y[0x7b + 4 * j] > 3 ? 3u : y[0x7b + 4 * j])) / 5u);
        }
    }
}

/* Encounter 17 (Phenac mayor's house, MIROR B.PEON TRUDLY): DUSKULL and
 * SPINARAK lead, the Shadow MAKUHITA (Shadow ID 1) waits in reserve. It must
 * come out when one falls, and one Poke Ball snags it (fn_80213A78 treats
 * encounter 0x11 as a sure catch). A version-1 pack has no Shadow table, so
 * nothing can be snagged with it: reported, not failed. */
static void encounter17(const C3BattlePack *pack, uint8_t party[6][0x138])
{
    C3BattleEncounterInfo info; C3GeneralMon m; C3ShadowInfo sh;
    if (!c3_battle_pack_info(pack, 17, &info) || strcmp(info.trainer, "TRUDLY")) { puts("battle-general: encounter 17 is not TRUDLY's; skipped"); return; }
    CHECK(info.party_count == 3 && info.active_per_side == 2 && info.shadow_count == 1);
    CHECK(c3_general_mon_from_trainer(pack, 17, 2, &m) && m.shadow == 1 && !strcmp(m.name, "MAKUHITA") && m.level == 30);
    int table = c3_battle_pack_shadow(pack, m.shadow, &sh);
    if (table) CHECK(sh.species == m.species && sh.snag_flag == 0x84e);
    unsigned won = 0, tutorials = 0;
    for (uint32_t seed = 0; seed < 32; ++seed) {
        static C3GeneralBattle b;
        CHECK(c3_general_battle_begin(&b, pack, 17, party, 0x1700u + seed, error));
        CHECK(b.party_count[1] == 3 && b.active[1][0] == 0 && b.active[1][1] == 1 && b.party[1][2].shadow == 1);
        b.snag = 1; b.balls[4] = 5; strcpy(b.side_name[0], "WES"); strcpy(b.partner_name, "RUI");
        uint32_t opening = b.event_count; c3_general_battle_appear_checks(&b); CHECK(b.event_count == opening);
        int out = 0;
        while (b.outcome == C3_GB_RUNNING) {
            C3GeneralCommand c[2] = {{0}}; int thrown = 0;
            for (unsigned a = 0; a < b.active_count; ++a) {
                if (b.active[0][a] == 255 || !b.party[0][b.active[0][a]].hp) continue;
                for (unsigned t = 2; t < 4 && !thrown; ++t)
                    if (c3_general_battle_can_snag(&b, pack, a, 4, t)) { c[a].kind = 2; c[a].slot = 4; c[a].target = (uint8_t)t; thrown = 1; }
                if (c[a].kind != 2) CHECK(c3_general_battle_choose(&b, pack, a, &c[a]));
            }
            CHECK(c3_general_battle_turn(&b, pack, c, error));
            for (uint32_t i = 0; i < b.event_count; ++i)
                if (b.events[i].kind == C3_GB_EVENT_SWITCH && b.events[i].actor >= 2 && b.events[i].actor < 4 && b.events[i].mon[b.events[i].actor] == 2) {
                    CHECK(strstr(b.events[i].text, "TRUDLY\nsent out MAKUHITA")); out = 1;
                    /* fn_8022E6F0 for encounter 0x11: Rui's snag tutorial with the aura (0xD9). */
                    if (info.partner_aura) {
                        CHECK(i + 1 < b.event_count && b.events[i + 1].special == 0xD9 && b.events[i + 1].cutin);
                        CHECK(!strcmp(b.events[i + 1].text, "RUI: WES!\nIt's that one! That POK\xc3\xa9MON!"));
                        tutorials++;
                        /* once, as it comes out; the turn goes on from there */
                        for (uint32_t j = i + 2; j < b.event_count; ++j) CHECK(!strstr(b.events[j].text, "It's that one!"));
                    }
                }
        }
        if (b.outcome != C3_GB_WON) continue; /* the save's party lost before Makuhita was needed */
        ++won; CHECK(out);
        C3GeneralRewards rw; uint8_t copy[6][0x138]; memcpy(copy, party, sizeof copy);
        CHECK(c3_general_battle_writeback(&b, pack, copy, &rw));
        if (table) CHECK(rw.caught_count == 1 && rw.caught[0] == 2 && rw.balls_used[4] == 1 && b.caught[2] == 4);
        else CHECK(rw.caught_count == 0 && rw.balls_used[4] == 0);
    }
    CHECK(won && (!info.partner_aura || tutorials >= won));
    printf("battle-general: encounter 17: MAKUHITA (Shadow 1) came out from reserve in all %u won battles; %s; partner tutorial %u times (kind flag %u)\n", won,
           table ? "one Poke Ball snagged it each time" : "WARNING: version-1 pack without the Shadow table, it cannot be snagged", tutorials, info.partner_aura);
    {   /* Encounter 33 (MYSTERY TROOP BLUNO): the Shadow CROCONAW leads, so the
         * notice (0x7717, aura 0x3A) comes at the start, at position 2. */
        static C3GeneralBattle b;
        if (c3_battle_pack_info(pack, 33, &info) && !strcmp(info.trainer, "BLUNO")) {
            CHECK(c3_general_battle_begin(&b, pack, 33, party, 0x3300u, error) && b.party[1][0].shadow);
            strcpy(b.side_name[0], "WES"); strcpy(b.partner_name, "RUI");
            uint32_t before = b.event_count; c3_general_battle_appear_checks(&b);
            if (info.partner_aura) CHECK(b.event_count == before + 1 && b.events[before].special == 0x3A && b.events[before].actor == 2 &&
                                         !strcmp(b.events[before].text, "RUI: Oh! WES!\nThere's a POK\xc3\xa9MON with a black aura!"));
            else CHECK(b.event_count == before);
            printf("battle-general: encounter 33: CROCONAW lead noticed at the start: %s (kind flag %u)\n", b.event_count > before ? "yes" : "no", info.partner_aura);
        }
    }
    {   /* Encounter 101 (CIPHER PEON NORE): the Shadow YANMA leads; its notice
         * closes the opening log and the presentation holds it until A. */
        static C3GeneralBattle b;
        if (c3_battle_pack_info(pack, 101, &info) && !strcmp(info.trainer, "NORE")) {
            CHECK(c3_general_battle_begin(&b, pack, 101, party, 0x10100u, error) && b.party[1][0].shadow && !strcmp(b.party[1][0].name, "YANMA"));
            strcpy(b.side_name[0], "WES"); strcpy(b.partner_name, "RUI");
            uint32_t before = b.event_count; c3_general_battle_appear_checks(&b);
            CHECK(info.partner_aura == 1 && b.event_count == before + 1);
            check_notice_presented(&b, before, "RUI: Oh! WES!\nThere's a POK\xc3\xa9MON with a black aura!");
            puts("battle-general: encounter 101: YANMA lead noticed at the start, held on screen until A");
        } else puts("battle-general: encounter 101 is not NORE's; skipped");
    }
}

static void private_sweep(const char *pack_path, const char *newgame_dir, const char *save)
{
    C3BattlePack pack = {0}; C3GameState game = {0}; char file[1024], gerror[C3_GAME_ERROR_SIZE] = {0};
    CHECK(c3_battle_pack_load(&pack, pack_path, error));
    snprintf(file, sizeof file, "%s/newgame.c3g", newgame_dir);
    CHECK(c3_game_state_load(&game, save, file, gerror));
    uint8_t party[6][0x138];
    for (unsigned i = 0; i < 6; ++i) CHECK(c3_game_state_pokemon(&game, i, party[i]));
    static C3GeneralBattle b;
    unsigned admitted = 0, won = 0, lost = 0, draw = 0, refused = 0, reserve_battles = 0, reserve_out = 0;
    unsigned long total_turns = 0;
    for (uint32_t e = 0; e < pack.encounters; ++e) {
        C3BattleEncounterInfo info;
        CHECK(c3_battle_pack_info(&pack, e, &info));
        if (info.reason) { ++refused; continue; }
        ++admitted;
        CHECK(c3_general_battle_begin(&b, &pack, e, party, 0x1000u + e, error));
        strcpy(b.side_name[0], "WES"); strcpy(b.partner_name, "RUI"); c3_general_battle_appear_checks(&b);
        unsigned turns = 0;
        foes_seen = 0; foe_order_len = 0;
        C3GeneralOutcome o = play(&b, &pack, &turns);
        /* A won battle saw every opponent Pokemon come out. */
        unsigned foe_out = 0;
        for (unsigned i = 0; i < b.party_count[1]; ++i) foe_out += foes_seen >> i & 1u;
        if (o == C3_GB_WON && !info.cpu_side0) CHECK(foe_out == b.party_count[1]);
        if (b.party_count[1] > b.active_count) { ++reserve_battles; reserve_out += foe_out == b.party_count[1]; }
        total_turns += turns;
        uint8_t copy[6][0x138]; C3GeneralRewards rw;
        memcpy(copy, party, sizeof copy);
        CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw));
        check_writeback(&pack, &b, &info, party, copy, &rw);
        unsigned levels = 0, learned = 0, skipped = 0; unsigned long exp = 0;
        for (unsigned i = 0; i < 6; ++i) { levels += rw.levels_gained[i]; learned += rw.learned_count[i]; skipped += rw.skipped_count[i]; exp += rw.exp[i]; }
        printf("battle encounter=%lu trainer=%s/%s kind=%u party=%u active=%u foe_out=%u order=%s turns=%u outcome=%s result=%lu prize=%lu premium=%lu written=%d exp=%lu levels=%u learned=%u skipped=%u wipeout=%d\n",
               (unsigned long)e, info.title, info.trainer, info.kind, info.party_count, info.active_per_side, foe_out, foe_order, turns,
               o == C3_GB_WON ? "won" : o == C3_GB_LOST ? "lost" : "draw",
               (unsigned long)rw.result_code, (unsigned long)rw.prize, (unsigned long)rw.premium, rw.written, exp, levels, learned, skipped, rw.wipeout);
        ++checked_writebacks;
        won += o == C3_GB_WON; lost += o == C3_GB_LOST; draw += o == C3_GB_DRAW;
    }
    /* Snag pass: every encounter with a Shadow Pokemon again, the hero
     * throwing Ultra Balls at it whenever it may; each snag becomes a record
     * and is received into the save (party, else PC box). */
    unsigned shadow_battles = 0, snagged = 0, stored_party = 0, stored_box = 0, full = 0, shadow_total = 0;
    for (uint32_t e = 0; e < pack.encounters; ++e) {
        C3BattleEncounterInfo info;
        CHECK(c3_battle_pack_info(&pack, e, &info));
        if (info.reason || !info.shadow_count) continue;
        ++shadow_battles; shadow_total += info.shadow_count;
        CHECK(c3_general_battle_begin(&b, &pack, e, party, 0x2000u + e, error));
        b.snag = 1; b.balls[2] = 99;
        while (b.outcome == C3_GB_RUNNING) {
            C3GeneralCommand c[2] = {{0}}; int ball_this_turn = 0;   /* one ball a turn */
            for (unsigned a = 0; a < b.active_count; ++a) {
                if (b.active[0][a] == 255 || !b.party[0][b.active[0][a]].hp) continue;
                int thrown = 0;
                for (unsigned t = 2; t < 2u + b.active_count && !thrown && !ball_this_turn; ++t)
                    if (c3_general_battle_can_snag(&b, &pack, a, 2, t)) { c[a].kind = 2; c[a].slot = 2; c[a].target = (uint8_t)t; thrown = 1; }
                if (!thrown) CHECK(c3_general_battle_choose(&b, &pack, a, &c[a]));
                ball_this_turn |= thrown;
            }
            CHECK(c3_general_battle_turn(&b, &pack, c, error));
        }
        uint8_t copy[6][0x138]; C3GeneralRewards rw;
        memcpy(copy, party, sizeof copy);
        CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw));
        check_writeback(&pack, &b, &info, party, copy, &rw);
        C3SnagOwner owner; memset(&owner, 0, sizeof owner); owner.trainer_id = 1; owner.floor = info.floor_data_id;
        for (unsigned k = 0; k < rw.caught_count; ++k) {
            uint8_t rec[0x138]; unsigned where = 0; C3ShadowInfo sh;
            const C3GeneralMon *m = &b.party[1][rw.caught[k]];
            CHECK(c3_battle_pack_shadow(&pack, m->shadow, &sh) && sh.species == m->species);
            CHECK(c3_general_snag_record(&pack, &b, rw.caught[k], &owner, sh.gauge, e, rec));
            CHECK(g16(rec) == m->species && g16(rec + 0xd8) == m->shadow && g32(rec + 0xdc) == sh.gauge * 100u);
            CHECK(g16(rec + 0x8a) == b.caught_hp[rw.caught[k]] && g16(rec + 0x8a) && g16(rec + 0x8a) <= g16(rec + 0x8c) && rec[0x60] == m->level);
            ++snagged;
            if (!c3_game_state_receive_pokemon(&game, rec, rec, &where)) { ++full; continue; }
            if (where < 6) ++stored_party; else ++stored_box;
            printf("snag encounter=%lu species=%u shadow=%u level=%u rate=%u gauge=%u hp=%u/%u stored=%u\n", (unsigned long)e,
                   m->species, m->shadow, m->level, sh.catch_rate, sh.gauge, g16(rec + 0x8a), g16(rec + 0x8c), where);
        }
    }
    printf("battle-general: snag sweep %u Shadow battles (%u Shadow Pokemon): %u snagged, %u to the party, %u to boxes, %u with no room\n",
           shadow_battles, shadow_total, snagged, stored_party, stored_box, full);
    printf("battle-general: view send_outs=%u hits_with_attacker=%u played=%u named=%u\n", send_outs, hits_with_actor, plays_seen, named_only);
    CHECK(plays_seen && named_only);
    printf("battle-general: %u battles with Pokemon in reserve, %u saw every opponent Pokemon\n", reserve_battles, reserve_out);
    encounter17(&pack, party);
    printf("battle-general: private sweep %u admitted (%u refused): %u won, %u lost, %u draw, %lu turns, %u writebacks checked (%u Premium pool shares)\n",
           admitted, refused, won, lost, draw, total_turns, checked_writebacks, checked_premiums);
    c3_game_state_free(&game); c3_battle_pack_free(&pack);
}

/* The hero's bag (fight_menu.c SubItem, fn_80211E18): an item acts in the
 * item bracket, before any move, leaves the bag only when its action runs,
 * and the item rows' effects (itemEffectParam) are applied as fn_80144574
 * does. Synthetic rows only. */
static uint32_t find_part(const C3GeneralBattle *b, const char *part)
{
    for (uint32_t i = 0; i < b->event_count; ++i) if (strstr(b->events[i].text, part)) return i;
    return UINT32_MAX;
}
static void put_bag(C3GeneralBattle *b, unsigned k, uint16_t item, uint16_t count, uint8_t use, const char *name,
                    unsigned at, uint8_t value)
{
    C3GeneralBagItem *e = &b->bag[k];
    memset(e, 0, sizeof *e);
    e->item = item; e->count = count; e->use = use; e->pocket = 0;
    snprintf(e->name, sizeof e->name, "%s", name);
    if (at < 16) e->param[at] = value;
    if (k >= b->bag_count) b->bag_count = (uint8_t)(k + 1);
}
static void bag_items(void)
{
    size_t n; uint8_t *bytes = make_pack(2, 5, &n);
    C3BattlePack pack = {0};
    CHECK(c3_battle_pack_decode(&pack, bytes, n, error));
    uint8_t party[6][0x138]; make_party(party, 1, 50, 3, 0);
    static C3GeneralBattle start, b;
    CHECK(c3_general_battle_begin(&start, &pack, 0, party, 7, error));
    CHECK(start.active_count == 2 && start.party_count[0] == 3 && start.info.use_item);
    strcpy(start.side_name[0], "WES");
    enum { HYPER_POTION, REVIVE, ANTIDOTE, ETHER, X_ATTACK, DIRE_HIT, POKE_DOLL, HP_UP };
    put_bag(&start, HYPER_POTION, 21, 3, C3_GB_USE_MEDICINE, "HYPER POTION", 10, 200);
    put_bag(&start, REVIVE, 24, 1, C3_GB_USE_MEDICINE, "REVIVE", 10, 254); start.bag[REVIVE].param[4] = 0x40;
    put_bag(&start, ANTIDOTE, 14, 1, C3_GB_USE_MEDICINE, "ANTIDOTE", 3, 0x10);
    put_bag(&start, ETHER, 34, 1, C3_GB_USE_PP, "ETHER", 11, 10); start.bag[ETHER].param[4] = 0x20;
    put_bag(&start, X_ATTACK, 75, 1, C3_GB_USE_BATTLE, "X ATTACK", 0, 0x02);
    put_bag(&start, DIRE_HIT, 74, 1, C3_GB_USE_BATTLE, "DIRE HIT", 0, 0x20);
    put_bag(&start, POKE_DOLL, 80, 1, C3_GB_USE_REFUSED, "POKE DOLL", 16, 0);
    put_bag(&start, HP_UP, 63, 1, C3_GB_USE_NONE, "HP UP", 8, 10);
    CHECK(c3_general_bag_use_class(0x80023B9Cu) == C3_GB_USE_MEDICINE && c3_general_bag_use_class(0x80023968u) == C3_GB_USE_PP);
    CHECK(c3_general_bag_use_class(0x8002217Cu) == C3_GB_USE_BATTLE && c3_general_bag_use_class(0) == C3_GB_USE_NONE);
    CHECK(c3_general_bag_use_class(0x80023DA8u) == C3_GB_USE_REFUSED && c3_general_bag_use_class(0x80021B14u) == C3_GB_USE_REFUSED);
    C3GeneralCommand tackle = {0, 0, 2};
    uint16_t max = start.party[0][0].max_hp;

    {   /* A Hyper Potion on the hurt lead: "WES used a HYPER POTION!", its
         * gauge rises by 200 (to its maximum here) before the foes move,
         * and one leaves the bag. */
        b = start; b.party[0][0].hp = 10;
        CHECK(c3_general_battle_item_check(&b, 0, HYPER_POTION, 0, 0, 0) == C3_GB_ITEM_OK);
        C3GeneralCommand c[2] = {{4, HYPER_POTION, 0}, tackle};
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
        uint32_t used = find_text(&b, "WES used a HYPER POTION!", 0), restored = find_part(&b, "HERO regained health\nby ");
        CHECK(used != UINT32_MAX && restored == used + 1);
        CHECK(b.events[restored].kind == C3_GB_EVENT_HP && b.events[restored].actor == 0);
        CHECK(b.events[restored].hp[0] == (max < 210 ? max : 210));
        char by[64]; snprintf(by, sizeof by, "HERO regained health\nby %u!", (max < 210 ? max : 210) - 10u); CHECK(!strcmp(b.events[restored].text, by));
        for (uint32_t i = 0; i < used; ++i) CHECK(b.events[i].kind != C3_GB_EVENT_MOVE);
        CHECK(b.bag[HYPER_POTION].count == 2 && b.bag[HYPER_POTION].used == 1);
        /* #120: an item instead of a move ends Fury Cutter's run
         * (fightSeqSpecificationActionCounterInit); a move keeps it. */
        b = start; b.party[0][0].hp = 10; b.party[0][0].fury = 3;
        CHECK(c3_general_battle_turn(&b, &pack, c, error) && !b.party[0][0].fury);
        b = start; b.party[0][0].fury = 3;
        {   C3GeneralCommand moves2[2] = {tackle, tackle};
            CHECK(c3_general_battle_turn(&b, &pack, moves2, error) && b.party[0][0].fury == 3); }
        /* At full HP it has no effect and is refused when chosen. */
        b = start;
        CHECK(c3_general_battle_item_check(&b, 0, HYPER_POTION, 0, 0, 0) == C3_GB_ITEM_NO_EFFECT);
        C3GeneralCommand full[2] = {{4, HYPER_POTION, 0}, tackle};
        CHECK(!c3_general_battle_turn(&b, &pack, full, error) && b.turn == start.turn);
    }
    {   /* A Revive on the fainted Pokemon in reserve: half its HP back, from
         * the second Pokemon's command; not on a living one, and a Potion
         * does nothing for a fainted one. */
        b = start; b.party[0][2].hp = 0;
        CHECK(c3_general_battle_item_check(&b, 1, REVIVE, 0, 0, 0) == C3_GB_ITEM_NO_EFFECT);
        CHECK(c3_general_battle_item_check(&b, 1, HYPER_POTION, 2, 0, 0) == C3_GB_ITEM_NO_EFFECT);
        CHECK(c3_general_battle_item_check(&b, 1, REVIVE, 2, 0, 0) == C3_GB_ITEM_OK);
        C3GeneralCommand c[2] = {tackle, {4, REVIVE, 2}};
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
        CHECK(find_text(&b, "WES used a REVIVE!", 0) != UINT32_MAX && find_text(&b, "HERO regained health.", 0) != UINT32_MAX);
        CHECK(b.party[0][2].hp == b.party[0][2].max_hp / 2 && b.bag[REVIVE].count == 0 && b.bag[REVIVE].used == 1);
        /* None left: the bag entry can't be chosen again. */
        b.party[0][2].hp = 0;
        CHECK(c3_general_battle_item_check(&b, 0, REVIVE, 2, 0, 0) == C3_GB_ITEM_NONE_LEFT);
    }
    {   /* A status heal: an Antidote cures poison (and bad poison). */
        b = start; b.party[0][1].status = C3_GB_TOXIC; b.party[0][1].toxic_count = 3;
        CHECK(c3_general_battle_item_check(&b, 0, ANTIDOTE, 0, 0, 0) == C3_GB_ITEM_NO_EFFECT);
        C3GeneralCommand c[2] = {{4, ANTIDOTE, 1}, tackle};
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
        CHECK(find_text(&b, "HERO was cured of its\npoisoning.", 0) != UINT32_MAX);
        CHECK(b.party[0][1].status == 0 && b.party[0][1].toxic_count == 0 && b.bag[ANTIDOTE].used == 1);
    }
    {   /* An Ether restores the chosen move only; without a move it asks for one. */
        b = start; b.party[0][0].pp[0] = 1; b.party[0][0].pp[1] = 1;
        CHECK(c3_general_battle_item_check(&b, 0, ETHER, 0, 255, 0) == C3_GB_ITEM_NEED_MOVE);
        CHECK(c3_general_battle_item_check(&b, 0, ETHER, 0, 3, 0) == C3_GB_ITEM_NEED_MOVE); /* an empty slot */
        C3GeneralCommand c[2] = {{4, ETHER, 0 | 1 << 4}, tackle};
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
        CHECK(b.party[0][0].pp[1] == 11 && b.party[0][0].pp[0] <= 1 && find_text(&b, "PP was restored.", 0) != UINT32_MAX);
    }
    {   /* X Attack on the Pokemon choosing: Attack +1 with the stage event. */
        b = start;
        C3GeneralCommand c[2] = {{4, X_ATTACK, 5}, tackle}; /* the target is the user's own slot */
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
        uint32_t rose = find_text(&b, "HERO's ATTACK\nincreased!", 0);
        CHECK(rose != UINT32_MAX && b.events[rose].stat == 0 && b.events[rose].stat_delta == 1 && b.party[0][0].stages[0] == 1);
        b = start; b.party[0][0].stages[0] = 6;
        CHECK(c3_general_battle_item_check(&b, 0, X_ATTACK, 0, 0, 0) == C3_GB_ITEM_NO_EFFECT);
    }
    {   /* The item acts before a faster foe's move (bracket 1 before 4),
         * while the same hero's move waits for that foe. */
        b = start; b.party[0][0].hp = 10;
        for (unsigned i = 0; i < 2; ++i) b.party[1][i].stats[5] = 999;
        C3GeneralCommand moves[2] = {tackle, tackle};
        C3GeneralBattle *m = malloc(sizeof *m); CHECK(m); *m = b;
        CHECK(c3_general_battle_turn(m, &pack, moves, error));
        uint32_t first_move = UINT32_MAX;
        for (uint32_t i = 0; i < m->event_count && first_move == UINT32_MAX; ++i) if (m->events[i].kind == C3_GB_EVENT_MOVE) first_move = i;
        CHECK(first_move != UINT32_MAX && m->events[first_move].actor >= 2); /* the foe moved first */
        free(m);
        C3GeneralCommand c[2] = {{4, HYPER_POTION, 0}, tackle};
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
        CHECK(find_text(&b, "WES used a HYPER POTION!", 0) == 0 && b.events[1].kind == C3_GB_EVENT_HP && b.events[1].hp[0] > 10);
    }
    {   /* Refusals. */
        b = start;
        b.party[0][0].hp = 10;
        CHECK(c3_general_battle_item_check(&b, 0, POKE_DOLL, 0, 0, 0) == C3_GB_ITEM_CANT_USE);  /* fn_80023DA8 */
        CHECK(c3_general_battle_item_check(&b, 0, HP_UP, 0, 0, 0) == C3_GB_ITEM_CANT_USE);     /* no battleUseFunc */
        CHECK(c3_general_battle_item_check(&b, 0, 40, 0, 0, 0) == C3_GB_ITEM_INVALID);
        CHECK(c3_general_battle_item_check(&b, 0, HYPER_POTION, 6, 0, 0) == C3_GB_ITEM_INVALID);
        CHECK(c3_general_battle_item_check(&b, 0, HYPER_POTION, 0, 0, 3) == C3_GB_ITEM_NONE_LEFT);
        b.party[0][0].hyper = 1;                                                                 /* 0x424D */
        CHECK(c3_general_battle_item_check(&b, 1, HYPER_POTION, 0, 0, 0) == C3_GB_ITEM_HYPER);
        CHECK(c3_general_battle_item_check(&b, 0, X_ATTACK, 0, 0, 0) == C3_GB_ITEM_HYPER);
        b.party[0][0].hyper = 0;
        b.info.use_item = 0;                                                                     /* floor 0x20 */
        CHECK(c3_general_battle_item_check(&b, 0, HYPER_POTION, 0, 0, 0) == C3_GB_ITEM_NOT_NOW);
        C3GeneralCommand c[2] = {{4, HYPER_POTION, 0}, tackle};
        CHECK(!c3_general_battle_turn(&b, &pack, c, error));
        /* The last Revive can't be chosen by both Pokemon. */
        b = start; b.party[0][2].hp = 0;
        C3GeneralCommand twice[2] = {{4, REVIVE, 2}, {4, REVIVE, 2}};
        CHECK(!c3_general_battle_turn(&b, &pack, twice, error) && b.bag[REVIVE].count == 1);
    }
    {   /* Balls (defect #49): the ball leaves the bag only when it is thrown;
         * one whose thrower fainted first stays, and the hero throws one a
         * turn (fightTrainerIsSelectedItemBall, message 0x426D). */
        b = start; b.snag = 1; b.balls[4] = 3;
        CHECK(c3_general_battle_can_snag(&b, &pack, 1, 4, 2));
        C3GeneralCommand two[2] = {{2, 4, 2}, {2, 4, 2}};
        CHECK(!c3_general_battle_turn(&b, &pack, two, error) && strstr(error, "one ball") && b.balls[4] == 3);
        b.party[0][1].hp = 0; /* fainted, its ball still queued */
        C3GeneralCommand c[2] = {tackle, {2, 4, 2}};
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
        CHECK(b.balls[4] == 3 && b.balls_used[4] == 0 && find_part(&b, "threw") == UINT32_MAX);
        /* The same for a bag item. */
        b = start; b.party[0][1].hp = 0; b.party[0][0].hp = 10;
        C3GeneralCommand item[2] = {tackle, {4, HYPER_POTION, 0}};
        CHECK(c3_general_battle_turn(&b, &pack, item, error));
        CHECK(b.bag[HYPER_POTION].count == 3 && !b.bag[HYPER_POTION].used && find_part(&b, "WES used") == UINT32_MAX);
    }
    {   /* What each item says (lbl_80266C7C and lbl_80266D78), and does. */
        enum { NONE, LOVE = 1, CONFUSED = 2 };
        static const struct { uint8_t at, value, at2, value2, status, other; uint8_t use; const char *line; } says[] = {
            {3, 0x20, 0, 0, C3_GB_SLEEP, NONE, C3_GB_USE_MEDICINE, "HERO woke up."}, {3, 0x10, 0, 0, C3_GB_POISON, NONE, C3_GB_USE_MEDICINE, "HERO was cured of its\npoisoning."}, {3, 0x08, 0, 0, C3_GB_BURN, NONE, C3_GB_USE_MEDICINE, "HERO's burn was healed."},
            {3, 0x04, 0, 0, C3_GB_FREEZE, NONE, C3_GB_USE_MEDICINE, "HERO was thawed out."}, {3, 0x02, 0, 0, C3_GB_PARALYSIS, NONE, C3_GB_USE_MEDICINE, "HERO was cured of\nparalysis."}, {3, 0x3F, 0, 0, 0, CONFUSED, C3_GB_USE_MEDICINE, "HERO snapped out of its\nconfusion."},
            {0, 0x80, 0, 0, 0, LOVE, C3_GB_USE_MEDICINE, "HERO got over its\ninfatuation."}, {3, 0x3F, 0, 0, C3_GB_BURN, CONFUSED, C3_GB_USE_MEDICINE, "HERO became healthy."}, {3, 0x3F, 0, 0x80, 0, LOVE | CONFUSED, C3_GB_USE_MEDICINE, "HERO became healthy."},
            {3, 0x3F, 10, 255, C3_GB_PARALYSIS, NONE, C3_GB_USE_MEDICINE, "HERO became healthy."}, {3, 0x3F, 11, 5, C3_GB_PARALYSIS, NONE, C3_GB_USE_MEDICINE, "HERO was cured of\nparalysis."},
            {0, 0x20, 0, 0x20, 0, NONE, C3_GB_USE_BATTLE, "HERO is getting pumped!"}, {3, 0x80, 0, 0, 0, NONE, C3_GB_USE_BATTLE, "The allied team became shrouded\nin MIST!"},
            {1, 0x10, 0, 0, 0, NONE, C3_GB_USE_BATTLE, "HERO's DEFENSE\nincreased!"}, {1, 0x01, 0, 0, 0, NONE, C3_GB_USE_BATTLE, "HERO's SPEED\nincreased!"}, {2, 0x10, 0, 0, 0, NONE, C3_GB_USE_BATTLE, "HERO's ACCURACY\nincreased!"}, {2, 0x01, 0, 0, 0, NONE, C3_GB_USE_BATTLE, "HERO's SP. ATK\nincreased!"},
            /* Two at once: the table's order. */
            {0, 0x22, 0, 0x22, 0, NONE, C3_GB_USE_BATTLE, "HERO is getting pumped!"}, {0, 0x20, 1, 0x01, 0, NONE, C3_GB_USE_BATTLE, "HERO's SPEED\nincreased!"}, {2, 0x11, 0, 0, 0, NONE, C3_GB_USE_BATTLE, "HERO's ACCURACY\nincreased!"}, {3, 0x80, 2, 0x10, 0, NONE, C3_GB_USE_BATTLE, "The allied team became shrouded\nin MIST!"}};
        for (unsigned i = 0; i < sizeof says / sizeof *says; ++i) {
            b = start; put_bag(&b, 8, 90, 2, says[i].use, "ODD ITEM", says[i].at, says[i].value); if (says[i].value2) b.bag[8].param[says[i].at2] = says[i].value2;
            C3GeneralMon *m = &b.party[0][0]; m->hp = m->max_hp / 2; m->pp[0] = 1; m->status = says[i].status; m->status_turns = says[i].status == C3_GB_SLEEP ? 3 : 0; m->confusion = says[i].other & CONFUSED ? 3 : 0; m->love = says[i].other & LOVE ? 3 : 0;
            CHECK(c3_general_battle_item_check(&b, 0, 8, 0, 0, 0) == C3_GB_ITEM_OK && b.mist[0] == 0 && !m->focus_energy && m->status == says[i].status);
            C3GeneralCommand c[2] = {{4, 8, 0}, tackle}; CHECK(c3_general_battle_turn(&b, &pack, c, error));
            if (strcmp(b.events[0].text, "WES used an ODD ITEM!") || strcmp(b.events[1].text, says[i].line)) fprintf(stderr, "case says %u: [%s] [%s]\n", i, b.events[0].text, b.events[1].text);
            CHECK(!strcmp(b.events[0].text, "WES used an ODD ITEM!") && !strcmp(b.events[1].text, says[i].line) && b.bag[8].count == 1 && b.bag[8].used == 1);
            CHECK(find_part(&b, "ncreased") == (strstr(says[i].line, "ncreased") ? 1u : UINT32_MAX));
            CHECK(!m->love && m->focus_energy == ((b.bag[8].param[0] & 0x20) != 0) && b.mist[0] == (b.bag[8].param[3] & 0x80 ? 4 : 0) && !b.mist[1]);
        }
        /* None of these when it is so already, or for one in reserve. */
        b = start; put_bag(&b, 8, 73, 1, C3_GB_USE_BATTLE, "GUARD SPEC.", 3, 0x80); b.mist[0] = 1;
        CHECK(c3_general_battle_item_check(&b, 0, 8, 0, 0, 0) == C3_GB_ITEM_NO_EFFECT); b.mist[0] = 0; b.mist[1] = 3; CHECK(c3_general_battle_item_check(&b, 0, 8, 0, 0, 0) == C3_GB_ITEM_OK);
        CHECK(c3_general_battle_item_check(&b, 0, DIRE_HIT, 0, 0, 0) == C3_GB_ITEM_OK); b.party[0][0].focus_energy = 1; CHECK(c3_general_battle_item_check(&b, 0, DIRE_HIT, 0, 0, 0) == C3_GB_ITEM_NO_EFFECT);
        put_bag(&b, 8, 41, 1, C3_GB_USE_MEDICINE, "RED FLUTE", 0, 0x80); CHECK(c3_general_battle_item_check(&b, 0, 8, 0, 0, 0) == C3_GB_ITEM_NO_EFFECT);
        b.party[0][2].love = 3; CHECK(c3_general_battle_item_check(&b, 0, 8, 2, 0, 0) == C3_GB_ITEM_NO_EFFECT);
        {   /* Another item leaves an infatuation. */
            b = start; b.party[0][0].love = 3; b.party[1][b.active[1][0]].hp = b.party[1][b.active[1][0]].max_hp = 900; C3GeneralCommand x[2] = {{4, X_ATTACK, 0}, tackle}; CHECK(c3_general_battle_turn(&b, &pack, x, error) && b.party[0][0].love == 3); }
        /* Both give the one potion's worth to the same Pokemon: the second does nothing and stays. */
        b = start; b.party[0][0].hp = max - 1; C3GeneralCommand c[2] = {{4, HYPER_POTION, 0}, {4, HYPER_POTION, 0}}; CHECK(c3_general_battle_turn(&b, &pack, c, error));
        CHECK(!strcmp(b.events[1].text, "HERO regained health\nby 1!") && !strcmp(b.events[3].text, "It's meaningless to use that item.") && b.bag[HYPER_POTION].count == 2 && b.bag[HYPER_POTION].used == 1);
    }
    {   /* Link battles take no item. */
        b = start; b.party[0][0].hp = 10; b.link = 1;
        CHECK(c3_general_battle_item_check(&b, 0, HYPER_POTION, 0, 0, 0) == C3_GB_ITEM_INVALID);
    }
    c3_battle_pack_free(&pack); free(bytes);
    puts("battle-general: bag items (Hyper Potion, Revive, Antidote, Ether, X Attack, Dire Hit, Guard Spec, lines, refusals, ball #49) ok");
}

/* Defect #93: a hit that knocks a Pokemon out tells its effectiveness
 * before the faint, as the original does. Two level-50 heroes use the
 * Fire hit (slot 1, 2x on Normal) on two level-5 Normal foes. */
static void faint_order(void)
{
    char error[C3_GB_ERROR_SIZE];
    size_t n; uint8_t *bytes = make_pack(1, 5, &n);
    C3BattlePack pack; memset(&pack, 0, sizeof pack);
    CHECK(bytes && c3_battle_pack_decode(&pack, bytes, n, error));
    uint8_t party[6][0x138]; make_party(party, 1, 50, 2, 0);
    static C3GeneralBattle b;
    CHECK(c3_general_battle_begin(&b, &pack, 0, party, 5, error));
    C3GeneralCommand c[2] = {{0, 1, 2}, {0, 1, 3}};
    CHECK(c3_general_battle_turn(&b, &pack, c, error));
    unsigned faints = 0;
    for (uint32_t i = 0; i < b.event_count; ++i) {
        if (b.events[i].kind != C3_GB_EVENT_FAINT) continue;
        ++faints;
        CHECK(i > 0 && !strcmp(b.events[i - 1].text, "It's super effective!"));
        for (uint32_t k = i + 1; k < b.event_count && b.events[k].kind != C3_GB_EVENT_MOVE; ++k)
            CHECK(strcmp(b.events[k].text, "It's super effective!"));
    }
    CHECK(faints >= 1);
    c3_battle_pack_free(&pack); free(bytes);
    puts("battle-general: a knockout's effectiveness line comes before its faint ok");
}

/* Defect #96: a double battle whose last foe faints while a hero position
 * is already empty and a reserve is left (Ein, encounter 556: Piloswine's
 * Shadow Rush knocked out Golbat after Umbreon had fainted). The battle is
 * won there: the original sends nobody out, so the log has no "Go," line,
 * the fainted position stays as it was, and the outcome and prize lines
 * follow the move's own lines. The move is a recoil move, whose line must
 * appear once. */
static void no_send_out_after_win(void)
{
    char error[C3_GB_ERROR_SIZE];
    for (int choose = 0; choose <= 1; ++choose) {
        size_t n; uint8_t *bytes = make_pack(2, 5, &n);
        p16(bytes + 128 + 1 * 56 + 26, 48);              /* TACKLE becomes a recoil hit */
        c3_save_codec_sha1(bytes + 72, bytes + 128, n - 128);
        C3BattlePack pack; memset(&pack, 0, sizeof pack);
        CHECK(c3_battle_pack_decode(&pack, bytes, n, error));
        uint8_t party[6][0x138]; make_party(party, 1, 50, 3, 0);
        static C3GeneralBattle b;
        CHECK(c3_general_battle_begin(&b, &pack, 0, party, 9, error));
        CHECK(b.active_count == 2 && b.active[0][0] == 0 && b.active[0][1] == 1 && b.party_count[1] == 2);
        b.choose_replace = (uint8_t)choose;               /* the 3DS scene sets it; host runners leave it clear */
        b.party[0][1].hp = 0;                             /* the hero's second position is already down */
        b.party[1][1].hp = 0;                             /* one foe already down, no reserve behind it */
        b.party[1][0].hp = 1;                             /* the last foe falls to the next hit */
        view_begin(&b);
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}};
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
        unsigned recoil = 0, sends = 0; uint32_t outcome = UINT32_MAX;
        for (uint32_t i = 0; i < b.event_count; ++i) {
            recoil += strstr(b.events[i].text, "recoil") != NULL;
            sends += b.events[i].kind == C3_GB_EVENT_SWITCH;
            if (b.events[i].kind == C3_GB_EVENT_OUTCOME) outcome = i;
        }
        if (sends || recoil != 1)
            for (uint32_t i = 0; i < b.event_count; ++i) fprintf(stderr, "  event %u kind %u: %s\n", i, b.events[i].kind, b.events[i].text);
        CHECK(b.outcome == C3_GB_WON);
        CHECK(sends == 0);                                /* no "Go, HERO!" after the win */
        CHECK(b.active[0][1] == 1 && !b.party[0][1].hp && b.party[0][2].hp && !b.replace_pending);
        CHECK(recoil == 1);
        CHECK(outcome != UINT32_MAX && prize_line(&b));
        CHECK(b.party[0][0].exp > 50u * 50u * 50u);      /* the last foe's experience is still paid */
        check_view(&b);
        Shown s; present_log(&b, 300, &s);
        for (uint32_t i = 0; i < b.event_count; ++i)
            if (strstr(b.events[i].text, "recoil")) CHECK(s.shown[i] == 1); /* on screen once, as logged */
        c3_battle_pack_free(&pack); free(bytes);
    }
    puts("battle-general: no send-out once the last foe has fainted (#96) ok");
}

/* Friendship in battle: fight_action.c's entry (filter 3), a level's (0) and
 * fn_80224158's faint (6 and 8), on the kind's switches +0x0B and +0x12. */
enum { KIND_FRIEND = 88 + 11, KIND_ENTRY = 88 + 18 };
static C3BattlePack friend_pack;
static uint8_t friend_party[6][0x138];
static uint8_t *friend_row(void) { return friend_pack.bytes + friend_pack.entries_at; }
static void friends(unsigned count, unsigned level, unsigned friendship)
{
    make_party(friend_party, 1, level, count, 0);
    for (unsigned i = 0; i < count; ++i) { p16(friend_party[i] + 0xb0, friendship); friend_party[i][0xf] = 4; }
}
static unsigned entry_gives(const uint8_t *r, unsigned at)
{
    static C3GeneralBattle b; uint8_t copy[6][0x138]; C3GeneralRewards rw;
    memcpy(copy, friend_party, sizeof copy); memcpy(copy[0], r, 0x138);
    CHECK(c3_general_battle_begin(&b, &friend_pack, 0, copy, 7, error));
    b.outcome = C3_GB_WON; CHECK(c3_general_battle_writeback(&b, &friend_pack, copy, &rw) && rw.written);
    return g16(copy[0] + at);
}
static void friendship_rules(void)
{
    size_t n; uint8_t *bytes = make_pack(2, 5, &n); static C3GeneralBattle b; C3GeneralRewards rw;
    uint8_t r[0x138], copy[6][0x138]; unsigned turns = 0;
    CHECK(c3_battle_pack_decode(&friend_pack, bytes, n, error));

    /* When it begins: both switches, and nobody that has fainted. */
    friends(2, 50, 70); memcpy(r, friend_party[0], sizeof r);
    CHECK(entry_gives(r, 0xb0) == 70);
    friend_row()[KIND_ENTRY] = 1; CHECK(entry_gives(r, 0xb0) == 70);
    friend_row()[KIND_ENTRY] = 0; friend_row()[KIND_FRIEND] = 1; CHECK(entry_gives(r, 0xb0) == 70);
    friend_row()[KIND_ENTRY] = 1; CHECK(entry_gives(r, 0xb0) == 73);
    static const unsigned steps[][2] = {{0, 3}, {99, 102}, {100, 102}, {199, 201}, {200, 201}, {254, 255}, {255, 255}};
    for (unsigned i = 0; i < sizeof steps / sizeof *steps; ++i) { p16(r + 0xb0, steps[i][0]); CHECK(entry_gives(r, 0xb0) == steps[i][1]); }
    p16(r + 0xb0, 70); p16(r + 0x88, 184); CHECK(entry_gives(r, 0xb0) == 74);   /* Soothe Bell: 3 x 3/2 */
    r[0xf] = 11; CHECK(entry_gives(r, 0xb0) == 75);                               /* and a Luxury Ball */
    p16(r + 0x88, 0); CHECK(entry_gives(r, 0xb0) == 74); r[0xf] = 4;
    r[0xcd] = 1; CHECK(entry_gives(r, 0xb0) == 70); r[0xcd] = 0;   /* marked as illegal */
    p16(r + 0x8a, 0); CHECK(entry_gives(r, 0xb0) == 70); p16(r + 0x8a, g16(r + 0x8c));
    /* A Shadow Pokemon stores it up, below 60% of its gauge (3000) only;
     * friendship and store together choose the change. */
    p16(r + 0xd8, 1); p16(r + 0xe4, 20);
    p32(r + 0xdc, 1800); CHECK(entry_gives(r, 0xe4) == 20 && entry_gives(r, 0xb0) == 70);
    p32(r + 0xdc, 1799); CHECK(entry_gives(r, 0xe4) == 23 && entry_gives(r, 0xb0) == 70);
    p16(r + 0xe4, 30); CHECK(entry_gives(r, 0xe4) == 32 && entry_gives(r, 0xb0) == 70);

    /* Levels: each one reached, while it is up. */
    friend_row()[KIND_ENTRY] = 0;
    for (unsigned on = 0; on < 2; ++on) for (unsigned base = 50; base <= 5000; base += 4950) {
        friend_row()[KIND_FRIEND] = (uint8_t)on; p16(friend_pack.bytes + friend_pack.species_at + 2 * 284 + 6, base);
        friends(2, 5, 90);
        for (unsigned i = 0; i < 2; ++i) { p32(friend_party[i] + 0x5c, 215); p16(friend_party[i] + 0x8a, 500);
            for (unsigned j = 0; j < 6; ++j) p16(friend_party[i] + 0x8c + 2 * j, 500); }
        CHECK(c3_general_battle_begin(&b, &friend_pack, 0, friend_party, 7, error) && play(&b, &friend_pack, &turns) == C3_GB_WON);
        memcpy(copy, friend_party, sizeof copy); CHECK(c3_general_battle_writeback(&b, &friend_pack, copy, &rw) && rw.written);
        unsigned total = 0;
        for (unsigned i = 0; i < 2; ++i) {
            unsigned want = 90;
            for (unsigned l = 0; on && l < rw.levels_gained[i]; ++l) want += want < 100 ? 5 : want < 200 ? 3 : 2;
            total += rw.levels_gained[i];
            CHECK(copy[i][0x60] == 5 + rw.levels_gained[i] && b.party[0][i].grown == rw.levels_gained[i] && g16(copy[i] + 0xb0) == want);
        }
        CHECK(base == 50 ? total == 2 : total > 8);
    }
    {   /* The foes' never change, though one falls beside a higher level. */
        friend_row()[KIND_FRIEND] = friend_row()[KIND_ENTRY] = 1; friend_row()[192 + 80 + 4] = 9;
        friends(2, 50, 90);
        CHECK(c3_general_battle_begin(&b, &friend_pack, 0, friend_party, 7, error));
        b.party[1][0].friendship = b.party[1][1].friendship = 77;
        CHECK(play(&b, &friend_pack, &turns) == C3_GB_WON);
        for (unsigned i = 0; i < 2; ++i) CHECK(b.party[1][i].friendship == 77 && b.party[0][i].friendship == 93);
        friend_row()[KIND_ENTRY] = 0; friend_row()[192 + 80 + 4] = 5;
    }
    {   /* The hundredth level is the last. */
        friends(2, 99, 90);
        CHECK(c3_general_battle_begin(&b, &friend_pack, 0, friend_party, 7, error));
        b.party[0][0].exp = b.party[0][1].exp = 999999; CHECK(play(&b, &friend_pack, &turns) == C3_GB_WON);
        for (unsigned i = 0; i < 2; ++i) CHECK(b.party[0][i].grown == 1 && b.party[0][i].friendship == 95);
        friends(2, 99, 200);
        CHECK(c3_general_battle_begin(&b, &friend_pack, 0, friend_party, 7, error));
        b.party[0][0].exp = b.party[0][1].exp = 999999; CHECK(play(&b, &friend_pack, &turns) == C3_GB_WON);
        for (unsigned i = 0; i < 2; ++i) CHECK(b.party[0][i].friendship == 202);
    }

    /* Fainting: 1 with a higher level out among the foes, 5 (10 from 200 up)
     * when it is 30 or more. */
    static const unsigned falls[][3] = {{5, 70, 70}, {4, 70, 70}, {6, 70, 69}, {6, 150, 149}, {6, 200, 199}, {34, 70, 69}, {35, 70, 65}, {60, 199, 194}, {60, 200, 190}, {60, 3, 0}, {6, 0, 0}};
    for (unsigned on = 0; on < 3; ++on) for (unsigned i = 0; i < sizeof falls / sizeof *falls; ++i) {
        friend_row()[KIND_FRIEND] = on != 0;
        /* the higher of the two counts, in either place */
        friend_row()[192 + (on == 2 ? 80 : 0) + 4] = 4; friend_row()[192 + (on == 2 ? 0 : 80) + 4] = (uint8_t)falls[i][0];
        friends(2, 5, falls[i][1]);
        for (unsigned k = 0; k < 2; ++k) p16(friend_party[k] + 0x8a, 1);
        CHECK(c3_general_battle_begin(&b, &friend_pack, 0, friend_party, 7, error));
        for (unsigned k = 0; k < 2; ++k) { b.party[1][k].max_hp = b.party[1][k].hp = 60000; b.party[1][k].stats[5] = 60000; }
        CHECK(play(&b, &friend_pack, &turns) == C3_GB_LOST);
        memcpy(copy, friend_party, sizeof copy); CHECK(c3_general_battle_writeback(&b, &friend_pack, copy, &rw) && rw.written);
        for (unsigned k = 0; k < 2; ++k) CHECK(g16(copy[k] + 0xb0) == (on ? falls[i][2] : falls[i][1]));
    }
    {   /* Purification's levels (_expRecover) give it too. */
        C3ExpRecovery o; friends(1, 5, 90); memcpy(r, friend_party[0], sizeof r);
        CHECK(c3_battle_pack_recover_exp(&friend_pack, r, 10 * 10 * 10 - 125, &o) && o.level_count == 5 && r[0x60] == 10);
        CHECK(g16(r + 0xb0) == 109);   /* 95, 100, 103, 106, 109 */
        memcpy(r, friend_party[0], sizeof r); p16(r + 0xb0, 200);
        CHECK(c3_battle_pack_recover_exp(&friend_pack, r, 6 * 6 * 6 - 125, &o) && g16(r + 0xb0) == 202);
        memcpy(r, friend_party[0], sizeof r); r[0xf] = 11; p16(r + 0x88, 184);
        CHECK(c3_battle_pack_recover_exp(&friend_pack, r, 6 * 6 * 6 - 125, &o) && g16(r + 0xb0) == 98);
        memcpy(r, friend_party[0], sizeof r); r[0xcb] = 1;
        CHECK(c3_battle_pack_recover_exp(&friend_pack, r, 6 * 6 * 6 - 125, &o) && g16(r + 0xb0) == 90);
        memcpy(r, friend_party[0], sizeof r); r[0xcd] = 1;
        CHECK(c3_battle_pack_recover_exp(&friend_pack, r, 6 * 6 * 6 - 125, &o) && g16(r + 0xb0) == 90);
        memcpy(r, friend_party[0], sizeof r); p16(r + 0x8a, 0);
        CHECK(c3_battle_pack_recover_exp(&friend_pack, r, 6 * 6 * 6 - 125, &o) && g16(r + 0xb0) == 90);
    }
    c3_battle_pack_free(&friend_pack);
}
int main(int argc, char **argv)
{
    friendship_rules();
    no_send_out_after_win();
    faint_order();
    synthetic();
    reserve_replacement();
    shadow_appearance();
    side0_cpu();
    bag_items();
    if (argc >= 4) private_sweep(argv[1], argv[2], argv[3]);
    else puts("battle-general: private sweep skipped (needs <battles.c3x> <newgame dir> <save.gci>)");
    return 0;
}
