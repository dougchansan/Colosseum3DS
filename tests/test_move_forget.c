#include "colosseum3ds/battle_general.h"
#include "colosseum3ds/move_forget.h"
#include "colosseum3ds/pda.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The forget-a-move prompt: the engine asks the bound prompt when a level-up
 * move finds four moves known (battle writeback and _expRecover), the
 * evolutionWazaLearn state machine, and the original message renderer.
 * Optional private argument: a prepared pda.c3pd, whose five original
 * messages must render. */

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #x, error); exit(1); } } while (0)
static char error[256];
#include "battle_pack_fixture.h"

static int answer_slot = -1, asked = 0;
static uint16_t asked_move;
static int prompt(void *context, const C3BattlePack *pack, const uint8_t record[C3_GB_POKEMON_SIZE], uint16_t move)
{
    (void)context; (void)pack; (void)record;
    ++asked; asked_move = move;
    return answer_slot;
}

/* A level-5 HERO with four moves (TACKLE, 3, 4, 5) one experience point short of level 6, where it learns GROWL (2). */
static void four_moves(uint8_t party[6][0x138])
{
    make_party(party, 1, 5, 1, 0); p32(party[0] + 0x5c, 215);
    for (unsigned k = 0; k < 4; ++k) { p16(party[0] + 0x78 + 4 * k, k ? k + 2 : 1); party[0][0x7a + 4 * k] = 5; }
}

/* UTF-16BE messages for the renderer. */
static uint8_t msgs[6][64]; static size_t msg_size[6];
static const uint32_t msg_id[6] = {C3_MF_MSG_ASK_FORGET, C3_MF_MSG_ASK_GIVE_UP, C3_MF_MSG_DID_NOT_LEARN,
                                    C3_MF_MSG_FORGOT, C3_MF_MSG_LEARNED, 0x9998};
/* "{" xx = control xx (hex pair); controls 07 and 09 take the next spec character as its one raw argument byte. */
static void put_msg(unsigned i, const char *spec)
{
    size_t n = 0;
    for (const char *c = spec; *c; ++c) {
        if (*c == '{') {
            unsigned v; sscanf(c + 1, "%2x", &v); msgs[i][n++] = 0xff; msgs[i][n++] = 0xff; msgs[i][n++] = (uint8_t)v; c += 2;
            if ((v == 7 || v == 9) && c[1]) msgs[i][n++] = (uint8_t)*++c;
            continue;
        }
        msgs[i][n++] = 0; msgs[i][n++] = (uint8_t)*c;
    }
    msgs[i][n++] = 0; msgs[i][n++] = 0; msg_size[i] = n;
}
static const uint8_t *lookup(void *context, uint32_t id, size_t *size)
{
    (void)context;
    for (unsigned i = 0; i < 6; ++i) if (msg_id[i] == id) { *size = msg_size[i]; return msgs[i]; }
    return NULL;
}
static const uint8_t *pda_lookup(void *context, uint32_t id, size_t *size)
{ return c3_pda_entry(context, 1, id, size); }

/* Levels in the middle of a battle (script 0x80378724): two level-3 FOEs, the
 * HERO one point short of level 6. */
static const C3GeneralEvent *nth(const C3GeneralBattle *b, int what, unsigned n)
{
    for (uint32_t i = 0; i < b->event_count; ++i) {
        const C3GeneralEvent *e = &b->events[i];
        if ((what == 1 && e->grew == 1) || (what == 2 && e->grew == 2) || (what == 3 && e->learn) ||
            (what == 4 && strstr(e->text, " grew to\nLV. ")) || (what == 5 && strstr(e->text, " learned\n")) ||
            (what == 6 && strstr(e->text, "EXP. Points!")) || (what == 7 && e->sound)) if (!n--) return e;
    }
    return NULL;
}
static void fell_one(C3GeneralBattle *b, const C3BattlePack *pack, uint8_t party[6][0x138], uint32_t seed)
{
    CHECK(c3_general_battle_begin(b, pack, 0, party, seed, error));
    b->party[1][0].hp = b->party[1][1].hp = 1; b->party[1][1].max_hp = 60000; b->party[1][1].hp = 60000;
    for (unsigned t = 0; t < 20 && !b->party[0][0].grown; ++t) {
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}};
        b->party[1][0].hp = 1; CHECK(c3_general_battle_turn(b, pack, c, error));
    }
    CHECK(b->party[0][0].grown == 1 && b->outcome == C3_GB_RUNNING);
}
static void mid_battle(const C3BattlePack *pack)
{
    static C3GeneralBattle b, was; uint8_t party[6][0x138], copy[6][0x138]; C3GeneralRewards rw;
    c3_general_set_forget_prompt(prompt, NULL); asked = 0;
    four_moves(party); p16(party[0] + 0x8a, g16(party[0] + 0x8c) - 3u);
    fell_one(&b, pack, party, 3);
    C3GeneralMon *m = &b.party[0][0];
    const C3GeneralEvent *grew = nth(&b, 4, 0), *gain = nth(&b, 1, 0), *now = nth(&b, 2, 0), *ask = nth(&b, 3, 0);
    /* At once: level, stats as the original works them out, HP with them. */
    CHECK(m->level == 6 && m->exp >= 216 && !strcmp(m->name, "HERO"));
    for (unsigned j = 0; j < 6; ++j) {
        unsigned core = (200u + 31u + (unsigned)(m->evs[j] + m->ev_gain[j]) / 4u) * 6u / 100u, want = j ? core + 5u : core + 16u;
        CHECK(m->stats[j] == want && now->stats[j] == want && gain->stats[j] == want - g16(party[0] + 0x8c + 2 * j));
    }
    CHECK(m->max_hp == m->stats[0] && m->hp <= m->max_hp && gain->stats[0] > 0);
    CHECK(nth(&b, 6, 0)->hp[0] < nth(&b, 6, 0)->max_hp[0] && grew->hp[0] == nth(&b, 6, 0)->hp[0] + gain->stats[0]);
    /* The lines in order: gained, grew, the window twice, the question. */
    const C3GeneralEvent *song = nth(&b, 7, 0);
    CHECK(song->sound == 0x4CA && song->hold && !song->text[0] && song->level[0] == 5 && !nth(&b, 7, 1));
    CHECK(nth(&b, 6, 0) + 1 == song && song + 1 == grew && grew + 1 == gain && gain + 1 == now && now + 1 == ask);
    CHECK(!strcmp(grew->text, "HERO grew to\nLV. 6!") && !grew->sound && !grew->hold);
    CHECK(gain->hold && now->hold && ask->hold && !gain->text[0] && !ask->text[0]);
    CHECK(b.log_start_level[0] == 5 && b.events[0].level[0] == 5 && grew->level[0] == 6 && grew->max_hp[0] == m->max_hp);
    /* Asked, not learned yet; what the question may not take. */
    CHECK(b.learn_count == 1 && ask->learn == 1 && b.learn[0].state == C3_GB_LEARN_ASK && b.learn[0].move == 2 && b.learn[0].mon == 0);
    CHECK(!asked && m->moves[2] == 4 && !nth(&b, 5, 0));
    CHECK(!c3_general_battle_learn(&b, pack, 1, 2) && !c3_general_battle_learn(&b, pack, 0, 4) && b.learn[0].state == C3_GB_LEARN_ASK);
    was = b;
    CHECK(c3_general_battle_learn(&b, pack, 0, 2) && m->moves[2] == 2 && m->own_moves[2] == 2 && m->pp[2] == 40 && m->pp_max[2] == 40);
    CHECK(b.learn[0].state == C3_GB_LEARN_DONE && b.learn[0].forgot == 4 && !c3_general_battle_learn(&b, pack, 0, 1));
    /* Used in the same battle, and the record gets what is left of it. */
    m->pp[2] = 37; b.outcome = C3_GB_WON; memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, pack, copy, &rw) && !asked && rw.levels_gained[0] == 1);
    CHECK(rw.learned_count[0] == 1 && rw.learned[0][0] == 2 && rw.forgot[0][0] == 4 && g16(copy[0] + 0x80) == 2 && copy[0][0x82] == 37);
    CHECK(copy[0][0x60] == 6 && g16(copy[0] + 0x8a) == m->hp);
    for (unsigned j = 0; j < 6; ++j) CHECK(g16(copy[0] + 0x8c + 2 * j) == m->stats[j]);
    /* Given up: nothing changes and the writeback does not ask again. */
    b = was; CHECK(c3_general_battle_learn(&b, pack, 0, -1) && b.learn[0].state == C3_GB_LEARN_REFUSED && m->moves[2] == 4);
    b.outcome = C3_GB_WON; memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, pack, copy, &rw) && !asked && rw.skipped_count[0] == 1 && rw.skipped[0][0] == 2 && g16(copy[0] + 0x80) == 4);
    /* Never asked: the writeback does. */
    b = was; b.outcome = C3_GB_WON; answer_slot = 3; memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, pack, copy, &rw) && asked == 1 && g16(copy[0] + 0x84) == 2 && copy[0][0x86] == 40 && g16(copy[0] + 0x80) == 4);
    b = was; m->own_moves[1] = 0; CHECK(!c3_general_battle_learn(&b, pack, 0, 1) && b.learn[0].state == C3_GB_LEARN_ASK);
    /* No room left to note it: not learned, nothing overrun. */
    four_moves(party); p16(party[0] + 0x7c, 0);
    CHECK(c3_general_battle_begin(&b, pack, 0, party, 3, error)); b.learn_count = C3_GB_LEARNS;
    b.party[1][1].max_hp = b.party[1][1].hp = 60000;
    for (unsigned t = 0; t < 20 && !m->grown; ++t) { C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}}; b.party[1][0].hp = 1; CHECK(c3_general_battle_turn(&b, pack, c, error)); }
    CHECK(m->grown == 1 && b.learn_count == C3_GB_LEARNS && !m->own_moves[1] && !nth(&b, 5, 0));
    four_moves(party);
    /* A lock keeps the move it began with. */
    b = was; m->bide = 3; CHECK(c3_general_battle_learn(&b, pack, 0, 2) && m->called_move == 4 && m->moves[2] == 2);
    b = was; m->bide = 3; CHECK(c3_general_battle_learn(&b, pack, 0, 1) && !m->called_move);
    b = was; m->charge = 3; CHECK(c3_general_battle_learn(&b, pack, 0, 2) && m->called_move == 4);
    b = was; m->rampage = 3; CHECK(c3_general_battle_learn(&b, pack, 0, 2) && m->called_move == 4);
    b = was; m->charge = 3; m->called_move = 9; CHECK(c3_general_battle_learn(&b, pack, 0, 2) && m->called_move == 9);
    /* A copied move goes with the slot it was in, and only that one. */
    b = was; m->mimicked = 0xC; m->moves[2] = 5; m->moves[3] = 6;
    CHECK(c3_general_battle_learn(&b, pack, 0, 2) && m->mimicked == 8 && m->moves[2] == 2 && m->own_moves[2] == 2 && m->moves[3] == 6 && b.learn[0].forgot == 4);
    {   /* An HM stays. */
        C3BattlePack k = *pack; k.bytes = malloc(pack->size); CHECK(k.bytes); memcpy(k.bytes, pack->bytes, pack->size);
        k.bytes[128 + 4 * 56 + 0x12] = 1; b = was;
        CHECK(!c3_general_battle_learn(&b, &k, 0, 2) && b.learn[0].state == C3_GB_LEARN_ASK && c3_general_battle_learn(&b, &k, 0, 1));
        free(k.bytes); }
    /* A free slot takes it at once, the first one; a known move is not learned again. */
    asked = 0; four_moves(party); p16(party[0] + 0x7c, 0); p16(party[0] + 0x84, 0);
    fell_one(&b, pack, party, 3);
    CHECK(b.learn_count == 1 && b.learn[0].state == C3_GB_LEARN_DONE && b.learn[0].slot == 1 && !b.learn[0].forgot && m->moves[1] == 2 && m->pp[1] == 40);
    CHECK(nth(&b, 5, 0) && !strcmp(nth(&b, 5, 0)->text, "HERO learned\nGROWL!") + !strcmp(nth(&b, 5, 0)->text, "HERO learned\n?!") == 1 && nth(&b, 7, 1) + 1 == nth(&b, 5, 0) && nth(&b, 7, 1) == nth(&b, 2, 0) + 1 && !nth(&b, 7, 2) && !nth(&b, 3, 0));
    b.outcome = C3_GB_WON; memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, pack, copy, &rw) && !asked && g16(copy[0] + 0x7c) == 2 && !g16(copy[0] + 0x84) && rw.learned_count[0] == 1 && !rw.forgot[0][0]);
    four_moves(party); p16(party[0] + 0x7c, 2);
    fell_one(&b, pack, party, 3); CHECK(!b.learn_count && !nth(&b, 3, 0) && !nth(&b, 5, 0));
    /* Several levels at once: each its lines, each worked out from the last. */
    four_moves(party); p32(party[0] + 0x5c, 215);
    {   C3BattlePack k = *pack; k.bytes = malloc(pack->size); CHECK(k.bytes); memcpy(k.bytes, pack->bytes, pack->size);
        p16(k.bytes + k.species_at + 2 * 284 + 6, 700);
        CHECK(c3_general_battle_begin(&b, &k, 0, party, 3, error));
        b.party[1][1].max_hp = b.party[1][1].hp = 60000;
        for (unsigned t = 0; t < 20 && !m->grown; ++t) { C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}}; b.party[1][0].hp = 1; CHECK(c3_general_battle_turn(&b, &k, c, error)); }
        unsigned sum = 0;
        CHECK(m->grown > 1 && m->level == 5 + m->grown && nth(&b, 4, m->grown - 1u) && !nth(&b, 4, m->grown));
        for (unsigned i = 0; i < m->grown; ++i) sum += nth(&b, 1, i)->stats[1];
        CHECK(sum == m->stats[1] - g16(party[0] + 0x8e) && nth(&b, 2, m->grown - 1u)->stats[1] == m->stats[1]);
        CHECK(m->exp >= (uint32_t)m->level * m->level * m->level && m->exp < (uint32_t)(m->level + 1) * (m->level + 1) * (m->level + 1));
        free(k.bytes); }
    c3_general_set_forget_prompt(NULL, NULL); answer_slot = -1; asked = 0;

    /* The question in the battle's words. */
    C3MoveForget f; char t[96]; four_moves(party);
    c3_move_forget_begin_battle(&f, pack, party[0], 2);
    static const struct { C3MoveForgetStep step; const char *text; int answer; } way[] = {
        {C3_MF_TRYING, "HERO is trying to\nlearn NEW.", 0}, {C3_MF_CANNOT, "But HERO can't learn\nmore than four moves.", 0},
        {C3_MF_ASK_FORGET, "Delete a move to make\nroom for NEW?", 0}, {C3_MF_ASK_GIVE_UP, "Stop learning\nNEW?", 0},
        {C3_MF_TRYING, "HERO is trying to\nlearn NEW.", 0}, {C3_MF_CANNOT, "But HERO can't learn\nmore than four moves.", 0},
        {C3_MF_ASK_FORGET, "Delete a move to make\nroom for NEW?", 1}, {C3_MF_CHOOSE, "", 4}, {C3_MF_ASK_GIVE_UP, "Stop learning\nNEW?", 0},
        {C3_MF_TRYING, "HERO is trying to\nlearn NEW.", 0}, {C3_MF_CANNOT, "But HERO can't learn\nmore than four moves.", 0},
        {C3_MF_ASK_FORGET, "Delete a move to make\nroom for NEW?", 1}, {C3_MF_CHOOSE, "", 1}, {C3_MF_POOF, "1, 2 and... ... ...\nPoof!", 0},
        {C3_MF_FORGOT, "HERO forgot\nOLD.", 0}, {C3_MF_AND, "And...", 0}, {C3_MF_LEARNED, "HERO learned\nNEW!", 0}, {C3_MF_DONE, "", 0}};
    for (unsigned i = 0; i < sizeof way / sizeof *way; ++i) {
        CHECK(f.step == way[i].step);
        CHECK(c3_move_forget_battle_text(&f, "HERO", "NEW", "OLD", t, sizeof t) == (way[i].text[0] != 0) && !strcmp(t, way[i].text));
        c3_move_forget_answer(&f, way[i].answer);
    }
    CHECK(f.slot == 1 && f.forgotten == 3);
    c3_move_forget_begin_battle(&f, pack, party[0], 2);
    for (unsigned i = 0; i < 3; ++i) c3_move_forget_answer(&f, 0);
    CHECK(f.step == C3_MF_ASK_GIVE_UP && c3_move_forget_answer(&f, 1) == C3_MF_DID_NOT_LEARN);
    CHECK(c3_move_forget_battle_text(&f, "HERO", "NEW", "OLD", t, sizeof t) && !strcmp(t, "HERO did not learn\nNEW."));
    CHECK(c3_move_forget_answer(&f, 0) == C3_MF_DONE && f.slot == -1);
}

int main(int argc, char **argv)
{
    size_t n; uint8_t *bytes = make_pack(2, 3, &n);
    C3BattlePack pack = {0};
    CHECK(c3_battle_pack_decode(&pack, bytes, n, error));
    uint8_t party[6][0x138], copy[6][0x138];
    static C3GeneralBattle b;
    C3GeneralRewards rw;

    mid_battle(&pack);
    /* No prompt bound: GROWL is skipped. */
    four_moves(party);
    CHECK(c3_general_battle_begin(&b, &pack, 0, party, 3, error));
    while (b.outcome == C3_GB_RUNNING) {
        C3GeneralCommand c[2] = {{0}};
        for (unsigned a = 0; a < b.active_count; ++a)
            if (b.active[0][a] != 255 && b.party[0][b.active[0][a]].hp) CHECK(c3_general_battle_choose(&b, &pack, a, &c[a]));
        CHECK(c3_general_battle_turn(&b, &pack, c, error));
    }
    if (b.outcome != C3_GB_WON) { fprintf(stderr, "seed lost\n"); return 1; }
    memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw) && copy[0][0x60] >= 6);
    CHECK(rw.skipped_count[0] == 1 && rw.skipped[0][0] == 2 && !rw.learned_count[0]);

    /* Prompt: forget slot 2 (move 4); GROWL goes there with full PP. */
    c3_general_set_forget_prompt(prompt, NULL); answer_slot = 2; asked = 0;
    memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw));
    CHECK(asked == 1 && asked_move == 2);
    CHECK(rw.learned_count[0] == 1 && rw.learned[0][0] == 2 && rw.forgot[0][0] == 4 && !rw.skipped_count[0]);
    CHECK(g16(copy[0] + 0x80) == 2 && copy[0][0x82] == 40 && copy[0][0x83] == 0 && g16(copy[0] + 0x78) == 1);

    /* Giving up (-1) and an HM slot both leave the moves as they were. */
    answer_slot = -1; memcpy(copy, party, sizeof copy);
    CHECK(c3_general_battle_writeback(&b, &pack, copy, &rw) && rw.skipped_count[0] == 1 && g16(copy[0] + 0x80) == 4);
    {   C3BattlePack k = pack; k.bytes = malloc(pack.size); CHECK(k.bytes); memcpy(k.bytes, pack.bytes, pack.size);
        k.bytes[128 + 4 * 56 + 0x12] = 1;  /* move 4 is an HM */
        CHECK(c3_battle_pack_move_is_hm(&k, 4) && !c3_battle_pack_move_is_hm(&k, 1));
        answer_slot = 2; memcpy(copy, party, sizeof copy);
        CHECK(c3_general_battle_writeback(&b, &k, copy, &rw) && rw.skipped_count[0] == 1 && g16(copy[0] + 0x80) == 4);
        /* The state machine refuses the HM slot and stays on the choice. */
        C3MoveForget f; c3_move_forget_begin(&f, &k, party[0], 2);
        CHECK(c3_move_forget_answer(&f, 1) == C3_MF_CHOOSE);
        CHECK(c3_move_forget_answer(&f, 2) == C3_MF_CHOOSE && f.hm_refused);
        CHECK(c3_move_forget_answer(&f, 1) == C3_MF_FORGOT && !f.hm_refused && f.slot == 1 && f.forgotten == 3);
        free(k.bytes);
    }

    /* _expRecover asks the same prompt: purification's banked experience. */
    {   uint8_t r[0x138]; C3ExpRecovery o;
        four_moves(party); memcpy(r, party[0], sizeof r);
        answer_slot = 0; asked = 0;
        CHECK(c3_battle_pack_recover_exp(&pack, r, 10, &o) && o.level_up && asked == 1);
        CHECK(o.learned_count == 1 && o.learned[0] == 2 && o.forgot[0] == 1 && g16(r + 0x78) == 2);
    }
    c3_general_set_forget_prompt(NULL, NULL);

    /* evolutionWazaLearn's order: no -> give up? no -> forget? yes -> cancel -> give up? yes -> did not learn. */
    {   C3MoveForget f; uint16_t m;
        four_moves(party); c3_move_forget_begin(&f, &pack, party[0], 2);
        CHECK(c3_move_forget_message(&f, &m) == C3_MF_MSG_ASK_FORGET && m == 2);
        CHECK(c3_move_forget_answer(&f, 0) == C3_MF_ASK_GIVE_UP && c3_move_forget_message(&f, &m) == C3_MF_MSG_ASK_GIVE_UP);
        CHECK(c3_move_forget_answer(&f, 0) == C3_MF_ASK_FORGET);
        CHECK(c3_move_forget_answer(&f, 1) == C3_MF_CHOOSE && c3_move_forget_message(&f, &m) == 0);
        CHECK(c3_move_forget_answer(&f, 4) == C3_MF_ASK_GIVE_UP);
        CHECK(c3_move_forget_answer(&f, 1) == C3_MF_DID_NOT_LEARN && c3_move_forget_message(&f, &m) == C3_MF_MSG_DID_NOT_LEARN && m == 2);
        CHECK(c3_move_forget_answer(&f, 0) == C3_MF_DONE && f.slot == -1);
        /* yes -> slot 3 -> forgot (old move) -> learned (new move). */
        c3_move_forget_begin(&f, &pack, party[0], 2);
        CHECK(c3_move_forget_answer(&f, 1) == C3_MF_CHOOSE && c3_move_forget_answer(&f, 3) == C3_MF_FORGOT);
        CHECK(c3_move_forget_message(&f, &m) == C3_MF_MSG_FORGOT && m == 5);
        CHECK(c3_move_forget_answer(&f, 0) == C3_MF_LEARNED && c3_move_forget_message(&f, &m) == C3_MF_MSG_LEARNED && m == 2);
        CHECK(c3_move_forget_answer(&f, 0) == C3_MF_DONE && f.slot == 3);
    }

    /* The renderer: nickname, move; presentation controls and the sound cue print nothing. */
    {   char out[256]; int sound;
        put_msg(0, "{07A{32 wants {39.{03Forget?");
        put_msg(3, "{09x{5D{5E{32 forgot {39.");
        CHECK(c3_move_forget_text(lookup, NULL, C3_MF_MSG_ASK_FORGET, "ZUBAT", "GROWL", out, sizeof out, &sound) && !sound);
        CHECK(!strcmp(out, "ZUBAT wants GROWL." "\n\n" "Forget?"));
        CHECK(c3_move_forget_text(lookup, NULL, C3_MF_MSG_FORGOT, "ZUBAT", "TACKLE", out, sizeof out, &sound) && sound);
        CHECK(!strcmp(out, "ZUBAT forgot TACKLE."));
        put_msg(1, "{40bad");
        CHECK(!c3_move_forget_text(lookup, NULL, C3_MF_MSG_ASK_GIVE_UP, "Z", "G", out, sizeof out, NULL) && !out[0]);
        CHECK(!c3_move_forget_text(lookup, NULL, 0x9999, "Z", "G", out, sizeof out, NULL));
    }

    if (argc > 1) {   /* private: the prepared PDA pack's original messages */
        FILE *fp = fopen(argv[1], "rb"); CHECK(fp);
        fseek(fp, 0, SEEK_END); long len = ftell(fp); fseek(fp, 0, SEEK_SET);
        uint8_t *data = malloc((size_t)len); CHECK(data && fread(data, 1, (size_t)len, fp) == (size_t)len); fclose(fp);
        C3PdaAssets assets; CHECK(c3_pda_assets_open(&assets, data, (size_t)len));
        for (unsigned i = 0; i < 5; ++i) {
            char out[512];
            int sound;
            CHECK(c3_move_forget_text(pda_lookup, &assets, msg_id[i], "ZUBAT", "GROWL", out, sizeof out, &sound) && strlen(out) > 8);
            CHECK(sound == (msg_id[i] == C3_MF_MSG_FORGOT));
            CHECK(strstr(out, "GROWL") || msg_id[i] == C3_MF_MSG_ASK_GIVE_UP || msg_id[i] == C3_MF_MSG_FORGOT);
        }
        free(data);
        puts("move-forget: the five original messages render from the PDA pack");
    } else puts("move-forget: private PDA messages skipped (needs <pda.c3pd>)");
    c3_battle_pack_free(&pack); free(bytes);
    puts("move-forget: prompt hook, HM refusal, _expRecover, flow order and renderer ok");
    return 0;
}
