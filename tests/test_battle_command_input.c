#include "battle_general_scene.h"
#include "bottom_screen.h"
#include "move_forget_scene.h"
#include "music_player.h"
#include "n3ds_platform.h"
#include "battle_general_3d.h"
#include "colosseum3ds/press_gate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One press acts in one battle UI layer (platform/3ds/battle_general_3d.c
 * frame order, synthetic pack). The 3D scene's log is timed: the frame after
 * the last message expires opens the command page (the action menu, "What
 * will X do?") at the top of the loop, before that frame's press is read and
 * before the page is drawn. A press whose edge falls on that frame was made
 * while the message was on screen and must not choose anything; the next
 * press, and each one after it, advances exactly one level. The action menu
 * is the original's menu 0x4B (FIGHT ITEMS / PKMN CALL): a stray A there can
 * only open FIGHT's move list, never commit a move. */

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #x, error); exit(1); } } while (0)
/* The hero's four ways to send one out, whatever the foes' HP. */
static int goes(const char *s)
{ return !strncmp(s, "Go! ", 4) || !strncmp(s, "Do it! ", 7) || !strncmp(s, "Go for it, ", 11) || !strncmp(s, "Your foe's weak!\n", 17); }

static char error[256];
#include "battle_pack_fixture.h"

/* battle_general_scene.c's modal loop is not run here; its draw is, once. */
static C3BottomUi *screen_at;
C3BottomUi *c3_bottom_screen_begin(void) { return screen_at; }
void c3_bottom_screen_present(void) {}
int c3_music_play(int slot, uint32_t sound, uint32_t volume, uint32_t fade_ms) { (void)slot; (void)sound; (void)volume; (void)fade_ms; return 0; }
void c3_music_stop_slot(int slot, uint32_t fade_ms) { (void)slot; (void)fade_ms; }
uint32_t c3_music_current(int slot) { (void)slot; return 0; }
void c3_move_forget_scene_bind(FILE *trace) { (void)trace; }
int c3_music_jingle(uint32_t sound) { (void)sound; return 0; }
int c3_music_jingle_busy(void) { return 0; }
void c3_music_jingle_end(void) {}
int c3_move_forget_scene_battle(const C3BattlePack *pack, const C3GeneralBattle *battle, unsigned index) { (void)pack; (void)battle; (void)index; return -1; }
bool c3_n3ds_poll(C3N3dsInput *input) { (void)input; return false; }
uint64_t c3_n3ds_time_us(void) { return 0; }
int c3_battle_general_autoplaying(void) { return 0; }
void c3_battle_general_probe_commands(C3GeneralBattle *b, const C3BattlePack *pack, C3GeneralCommand c[2]) { (void)b; (void)pack; (void)c; }

/* The pad as c3_n3ds_poll reports it: held, and edges held & ~previous. */
typedef struct { uint16_t previous; } Pad;
static C3N3dsInput pad_frame(Pad *pad, uint16_t held)
{
    C3N3dsInput in; memset(&in, 0, sizeof in);
    in.held = held; in.pressed = (uint16_t)(held & ~pad->previous); pad->previous = held;
    return in;
}

/* The 3D loop's input order for one frame; `gated` 0 replays the loop
 * before the press gate (the page acts on the raw edge). Returns the
 * c3_general_ui_press result, or -1 when no page took input. */
typedef struct {
    C3GeneralUi ui; Pad pad; C3GeneralBattle *b; const C3BattlePack *pack;
    unsigned message_frames; /* frames the last message still shows */
    unsigned frame;
    C3GeneralUiPage drawn; /* the page the loop last drew */
    uint16_t deferred;     /* edges a render wait passed on (c3_n3ds_defer_buttons) */
} Loop;
static int loop_frame(Loop *l, uint16_t held, int gated)
{
    C3N3dsInput in = pad_frame(&l->pad, held);
    in.pressed |= l->deferred; l->deferred = 0;
    ++l->frame;
    if (l->ui.page == C3_GUI_EVENTS && !l->message_frames && !c3_general_ui_replace(&l->ui, l->b)) CHECK(c3_general_ui_commands(&l->ui, l->b));
    uint16_t page_pressed = c3_general_ui_input(&l->ui, in.held, in.pressed);
    if (!gated) page_pressed = in.pressed;
    int r = -1;
    if (l->ui.page != C3_GUI_EVENTS && l->ui.page != C3_GUI_WAIT && l->ui.page != C3_GUI_RESULT && page_pressed)
        r = c3_general_ui_press(&l->ui, l->pack, l->b, page_pressed, NULL);
    if (r == 1) l->message_frames = 120; /* the turn's log plays */
    if (l->ui.page == C3_GUI_EVENTS && l->message_frames) --l->message_frames; /* stage step */
    /* The draw: a page drawn for the first time is on screen from the next poll. */
    if (l->ui.page != l->drawn) { c3_press_gate_drawn(&l->ui.gate); l->drawn = l->ui.page; }
    return r;
}
static void loop_begin(Loop *l, C3GeneralBattle *b, const C3BattlePack *pack, unsigned message_frames)
{
    memset(l, 0, sizeof *l);
    l->b = b; l->pack = pack; l->ui.page = C3_GUI_EVENTS; l->message_frames = message_frames;
}
/* A Luma input-redirection press: A down 9 frames (0.15 s), then up. */
static void press(Loop *l, uint16_t button, int gated)
{
    for (unsigned k = 0; k < 9; ++k) loop_frame(l, button, gated);
    loop_frame(l, 0, gated);
}
static void idle(Loop *l, unsigned frames, int gated) { while (frames--) loop_frame(l, 0, gated); }
/* A press whose c3_general_ui_press result is returned (the last one any
 * of its frames gave, -1 for none). */
static int press_result(Loop *l, uint16_t button)
{
    int r = -1, k;
    for (unsigned f = 0; f < 9; ++f) if ((k = loop_frame(l, button, 1)) >= 0) r = k;
    if ((k = loop_frame(l, 0, 1)) >= 0) r = k;
    return r;
}
static int nothing_chosen(const Loop *l)
{
    static const C3GeneralCommand zero[2];
    return l->ui.page == C3_GUI_ACTION && l->ui.position == 0 && l->ui.action_cursor == C3_GUI_FIGHT &&
           !memcmp(l->ui.commands, zero, sizeof zero);
}
/* Waits out a press, then makes the next one. */
static void next(Loop *l, uint16_t button) { idle(l, 60, 1); press(l, button, 1); }

int main(void)
{
    size_t n; uint8_t *bytes = make_pack(2, 5, &n);
    C3BattlePack pack; memset(&pack, 0, sizeof pack);
    CHECK(bytes && c3_battle_pack_decode(&pack, bytes, n, error));
    uint8_t party[6][0x138]; make_party(party, 1, 50, 2, 0);
    static C3GeneralBattle start, b;
    CHECK(c3_general_battle_begin(&start, &pack, 0, party, 7, error));
    CHECK(start.active_count == 2 && start.outcome == C3_GB_RUNNING);
    Loop l;

    {   /* The gate alone: a page closed with A down ignores A until it is
         * released, a replayed edge of that press included, then takes the
         * next press once. Other buttons pressed later pass. */
        C3PressGate g = {0};
        CHECK(c3_press_gate_take(&g, C3_PAD_A, C3_PAD_A) == C3_PAD_A);
        c3_press_gate_close(&g);
        CHECK(c3_press_gate_take(&g, C3_PAD_A, C3_PAD_A) == 0);
        CHECK(c3_press_gate_take(&g, C3_PAD_A | C3_PAD_B, C3_PAD_B) == C3_PAD_B);
        CHECK(c3_press_gate_take(&g, 0, C3_PAD_A) == 0); /* render-wait replay of the same press */
        CHECK(c3_press_gate_take(&g, C3_PAD_A, C3_PAD_A) == C3_PAD_A);
        c3_press_gate_consume(&g, C3_PAD_A);
        CHECK(c3_press_gate_take(&g, C3_PAD_A, 0) == 0 && g.blocked == C3_PAD_A);
        CHECK(c3_press_gate_take(&g, 0, 0) == 0 && g.blocked == 0);
    }

    {   /* Defect #97: the party lists show 4 rows and scroll to keep the
         * cursor in view; a sixth Pokemon is reachable and drawn. */
        CHECK(c3_general_ui_list_first(0, 6) == 0 && c3_general_ui_list_first(3, 6) == 0);
        CHECK(c3_general_ui_list_first(4, 6) == 1 && c3_general_ui_list_first(5, 6) == 2);
        CHECK(c3_general_ui_list_first(5, 4) == 0 && c3_general_ui_list_first(2, 3) == 0);
        CHECK(c3_general_ui_list_first(9, 6) == 2); /* never past the last full page */
        for (unsigned n = 1; n <= 6; ++n)
            for (unsigned c = 0; c < n; ++c) {
                unsigned f = c3_general_ui_list_first(c, n);
                CHECK(c >= f && c < f + C3_GUI_LIST_ROWS);
            }
    }

    {   /* The message box: a text of three rows shows them all, above the
         * menus at 148; a shorter one keeps its place. The font is solid
         * blocks, in the panel's inside. */
        static C3BottomUi screen; static unsigned char pixels[320 * 240 * 3], font[128 * 8];
        static const char *const texts[] = {"One", "One\ntwo", "Foe GOLDUCK's Damp\nprevents HERO from\nusing BOOM!"};
        memset(font, 0xff, sizeof font);
        for (unsigned i = 0; i < 6; ++i) {
            C3GeneralUi ui; memset(&ui, 0, sizeof ui); b = start; b.event_count = 1; memset(&b.events[0], 0, sizeof b.events[0]);
            b.events[0].kind = C3_GB_EVENT_MESSAGE; snprintf(b.events[0].text, sizeof b.events[0].text, "%s", texts[i % 3]);
            ui.page = i < 3 ? C3_GUI_EVENTS : C3_GUI_TARGET; if (i > 2) snprintf(ui.error, sizeof ui.error, "%s", texts[i % 3]);
            c3_ui_begin(&screen, pixels, C3_UI_RGB8, NULL, font); screen_at = &screen;
            c3_general_ui_draw(&pack, &b, &ui, i < 3 ? &b.events[0] : NULL); screen_at = NULL;
            unsigned rows = 0, first = 0, last = 0, on = 0;
            for (unsigned y = 90; y < 148; ++y) {
                const unsigned char *p = pixels + (y * 320 + 15) * 3; const int ink = ((unsigned)p[0] << 16 | (unsigned)p[1] << 8 | p[2]) == C3_UI_WHITE;
                rows += ink && !on; on = (unsigned)ink; if (ink) last = y; if (ink && !first) first = y;
            }
            CHECK(rows == i % 3 + 1 && last < 144 && first == (rows == 3 ? 99u : 103u)); /* the font's rows start 3 down */
        }
    }

    {   /* The entries' texts: stand-ins until the game's messages are set. */
        CHECK(c3_general_ui_action_message(C3_GUI_FIGHT) == 0x13C && c3_general_ui_action_message(C3_GUI_ITEMS) == 0x13D);
        CHECK(c3_general_ui_action_message(C3_GUI_PKMN) == 0x13E && c3_general_ui_action_message(C3_GUI_CALL) == 0x140);
        CHECK(c3_general_ui_action_message(C3_GUI_ACTIONS) == 0);
        CHECK(!strcmp(c3_general_ui_action_label(C3_GUI_FIGHT), "FIGHT"));
        c3_general_ui_set_action_label(C3_GUI_CALL, "");
        CHECK(!strcmp(c3_general_ui_action_label(C3_GUI_CALL), "CALL"));
        c3_general_ui_set_action_label(C3_GUI_CALL, "ABCDEFGHIJKLMNOPQRSTUVWXYZ");
        CHECK(!strcmp(c3_general_ui_action_label(C3_GUI_CALL), "ABCDEFGHIJKLMNOPQRSTUVW")); /* 23 bytes kept */
        c3_general_ui_set_action_label(C3_GUI_CALL, "CALL");
    }

    {   /* Only a range 0 move asks for its target (fn_8022B2CC). */
        const uint16_t id = 41; uint8_t *row = pack.bytes + 128 + id * 56;
        uint8_t keep[56]; memcpy(keep, row, 56);
        for (unsigned range = 0; range < 8; ++range) {
            memset(row, 0, 56); row[1] = 10; row[3] = (uint8_t)range;
            b = start; C3GeneralMon *m = &b.party[0][b.active[0][0]]; m->moves[0] = id; m->pp[0] = 10;
            loop_begin(&l, &b, &pack, 0); idle(&l, 30, 1);
            next(&l, C3_PAD_A); next(&l, C3_PAD_A);
            CHECK(l.ui.position == (range ? 1u : 0u) && l.ui.page == (range ? C3_GUI_ACTION : C3_GUI_TARGET) && l.ui.commands[0].target == 2);
        }
        memcpy(row, keep, 56);
    }
    {   /* Curse asks for a target only when a Ghost uses it (#120). */
        const uint16_t id = 41; uint8_t *row = pack.bytes + 128 + id * 56;
        uint8_t keep[56]; memcpy(keep, row, 56);
        memset(row, 0, 56); row[1] = 10; row[2] = 9; row[27] = 109;
        for (unsigned ghost = 0; ghost < 3; ++ghost) {
            b = start; C3GeneralMon *m = &b.party[0][b.active[0][0]];
            m->moves[0] = id; m->pp[0] = 10; m->types[0] = ghost == 1 ? 7 : 0; m->types[1] = ghost == 2 ? 7 : 0;
            loop_begin(&l, &b, &pack, 0); idle(&l, 30, 1);
            next(&l, C3_PAD_A); CHECK(l.ui.page == C3_GUI_MOVES && l.ui.position == 0);
            next(&l, C3_PAD_A);
            CHECK(l.ui.position == (ghost ? 0u : 1u) && l.ui.page == (ghost ? C3_GUI_TARGET : C3_GUI_ACTION));
        }
        memcpy(row, keep, 56);
    }
    {   /* The target page: the foes, then the partner, whoever is out; it
         * opens for two or more (_fightMenu...SelectDefensePokemon). */
        const uint16_t id = 41; uint8_t *row = pack.bytes + 128 + id * 56;
        static C3BottomUi screen; static unsigned char pixels[320 * 240 * 3], font[128 * 8];
        uint8_t keep[56]; memcpy(keep, row, 56); memset(font, 0xff, sizeof font);
        memset(row, 0, 56); row[1] = 10; row[23] = 40;
        for (unsigned pos = 0; pos < 2; ++pos) for (unsigned down = 0; down < 8; ++down) {
            unsigned at[3], n = 0; const unsigned all[3] = {2, 3, pos ^ 1u};
            for (unsigned k = 0; k < 3; ++k) if (!(down >> k & 1u)) at[n++] = all[k];
            if ((down & 3u) == 3u) continue;
            for (unsigned way = 0; way < 4; ++way) for (unsigned steps = 0; steps < 5; ++steps) {
                static const uint16_t pad[4] = {C3_PAD_DOWN, C3_PAD_RIGHT, C3_PAD_UP, C3_PAD_LEFT};
                b = start; for (unsigned k = 0; k < 3; ++k) if (down >> k & 1u) b.party[all[k] / 2][b.active[all[k] / 2][all[k] % 2]].hp = 0;
                C3GeneralMon *m = &b.party[0][b.active[0][pos]]; m->moves[0] = id; m->pp[0] = 10;
                memset(&l, 0, sizeof l); l.b = &b; l.pack = &pack; l.ui.position = pos; l.ui.page = C3_GUI_MOVES;
                int r = c3_general_ui_press(&l.ui, &pack, &b, C3_PAD_A, NULL);
                if (n < 2) { CHECK(l.ui.page != C3_GUI_TARGET && l.ui.commands[pos].target == at[0]); continue; }
                CHECK(!r && l.ui.page == C3_GUI_TARGET && l.ui.position == pos && l.ui.target_cursor == 0);
                for (unsigned k = 0; k < steps; ++k) CHECK(!c3_general_ui_press(&l.ui, &pack, &b, pad[way], NULL));
                const unsigned want = at[(way < 2 ? steps : steps * (n - 1)) % n];
                c3_ui_begin(&screen, pixels, C3_UI_RGB8, NULL, font); screen_at = &screen; c3_general_ui_draw(&pack, &b, &l.ui, NULL); screen_at = NULL;
                for (unsigned q = 0; q < 4; ++q) {   /* one box is framed */
                    const unsigned char *p = pixels + (((q > 1 ? 2u : 47u) + 42u) * 320 + 5 + q % 2 * 159 + 75) * 3;
                    CHECK((((unsigned)p[0] << 16 | (unsigned)p[1] << 8 | p[2]) == C3_UI_GOLD) == (q == want));
                }
                for (unsigned k = 0; k < 4; ++k) {   /* and one row each, of letters */
                    unsigned ink = 0; for (unsigned y = 150 + k * 19; y < 164 + k * 19; ++y) for (unsigned x = 46; x < 60; ++x) { const unsigned char *p = pixels + (y * 320 + x) * 3; ink += ((unsigned)p[0] << 16 | (unsigned)p[1] << 8 | p[2]) == C3_UI_WHITE; }
                    CHECK((ink != 0) == (k < n));
                }
                {   /* A ball is for a foe: the partner is not in its list. */
                    C3GeneralUi ball = l.ui; unsigned gold = 0; ball.commands[pos].kind = 2; ball.target_cursor = 2;
                    c3_ui_begin(&screen, pixels, C3_UI_RGB8, NULL, font); screen_at = &screen; c3_general_ui_draw(&pack, &b, &ball, NULL); screen_at = NULL;
                    for (unsigned q = 0; q < 4; ++q) { const unsigned char *p = pixels + (((q > 1 ? 2u : 47u) + 42u) * 320 + 5 + q % 2 * 159 + 75) * 3; if (((unsigned)p[0] << 16 | (unsigned)p[1] << 8 | p[2]) == C3_UI_GOLD) gold |= 1u << q; }
                    CHECK(gold == 4u || gold == 8u);
                }
                (void)c3_general_ui_press(&l.ui, &pack, &b, C3_PAD_A, NULL);
                CHECK(l.ui.commands[pos].kind == 0 && l.ui.commands[pos].slot == 0 && l.ui.commands[pos].target == want && l.ui.page != C3_GUI_TARGET);
            }
        }
        {   /* The partner chosen is the one struck. */
            b = start; for (unsigned q = 0; q < 2; ++q) { C3GeneralMon *m = &b.party[0][b.active[0][q]]; m->moves[0] = id; m->pp[0] = 10; m->ability = 0; }
            memset(&l.ui, 0, sizeof l.ui); l.ui.page = C3_GUI_MOVES; const unsigned mate = b.active[0][1]; int struck = 0;
            (void)c3_general_ui_press(&l.ui, &pack, &b, C3_PAD_A, NULL); (void)c3_general_ui_press(&l.ui, &pack, &b, C3_PAD_UP, NULL); (void)c3_general_ui_press(&l.ui, &pack, &b, C3_PAD_A, NULL);
            CHECK(l.ui.position == 1 && l.ui.commands[0].target == 1); l.ui.page = C3_GUI_MOVES;
            (void)c3_general_ui_press(&l.ui, &pack, &b, C3_PAD_A, NULL); CHECK(c3_general_ui_press(&l.ui, &pack, &b, C3_PAD_A, NULL) == 1);
            for (unsigned e = 0; e < b.event_count; ++e) struck |= b.events[e].kind == C3_GB_EVENT_MOVE && b.events[e].actor == 0 && b.events[e].target == 1;
            CHECK(struck && b.party[0][mate].hp < b.party[0][mate].max_hp);
        }
        memcpy(row, keep, 56);
    }
    /* Before the gate: an A whose edge falls on the frame the command page
     * opens acts on the action menu, which only opens FIGHT's move list. */
    b = start; loop_begin(&l, &b, &pack, 30);
    idle(&l, 30, 0);
    press(&l, C3_PAD_A, 0);
    CHECK(l.ui.page == C3_GUI_MOVES && l.ui.position == 0 && l.ui.commands[0].kind == 0 && l.ui.commands[0].target == 0);

    /* With it, at every phase of the press against the message's end (the
     * press starting up to 12 frames before the page opens, on its opening
     * frame, or while the button is still down): the action menu is open
     * on FIGHT with nothing chosen. */
    for (unsigned lead = 0; lead <= 12; ++lead) {
        b = start; loop_begin(&l, &b, &pack, 30);
        idle(&l, 30 - lead, 1);
        press(&l, C3_PAD_A, 1);
        idle(&l, 12, 1);
        CHECK(nothing_chosen(&l));
        /* Then one press per level: FIGHT -> move list -> target list ->
         * the second Pokemon's action menu -> FIGHT -> its target list ->
         * the turn runs. */
        next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_MOVES && l.ui.position == 0 && l.ui.cursor == 0);
        next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_TARGET && l.ui.position == 0 && l.ui.commands[0].slot == 0);
        next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 1 && l.ui.action_cursor == C3_GUI_FIGHT && l.ui.commands[0].target >= 2);
        next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_MOVES && l.ui.position == 1);
        next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_TARGET && l.ui.position == 1);
        uint32_t turn = b.turn;
        next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_EVENTS && b.turn == turn + 1);
        /* The next turn's page opens as the first did (its log started on
         * that press's first frame). */
        idle(&l, 111 - lead, 1);
        press(&l, C3_PAD_A, 1);
        idle(&l, 12, 1);
        CHECK(b.outcome != C3_GB_RUNNING || nothing_chosen(&l));
    }

    /* #105 on the console: the 3D battle frame spends most of its time
     * waiting for the GPU, and c3_render_recover's polls pass a press on to
     * the next frame. A press made in the render wait of the frame the
     * command page was drawn in (before the bottom screen showed it) reaches
     * the page as an edge one frame later. It was made for the message, so
     * it must not open FIGHT, whether the button is still down then or not. */
    for (unsigned still_down = 0; still_down <= 1; ++still_down) {
        b = start; loop_begin(&l, &b, &pack, 30);
        idle(&l, 31, 1); /* the last message expires; the page opens and is drawn */
        CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 0);
        l.deferred = C3_PAD_A; l.pad.previous = still_down ? C3_PAD_A : 0; /* the wait's poll saw A go down */
        for (unsigned k = 0; k < (still_down ? 6u : 1u); ++k) loop_frame(&l, still_down ? C3_PAD_A : 0, 1);
        idle(&l, 12, 1);
        CHECK(nothing_chosen(&l));
        next(&l, C3_PAD_A); /* the press made after it appeared */
        CHECK(l.ui.page == C3_GUI_MOVES && l.ui.position == 0 && l.ui.cursor == 0);
    }

    /* "Go, ESPEON!" with one foe left: the move list still asks, as the
     * partner is out too, on that foe first; alone against it there is no
     * target page. Even a carried press only opens FIGHT now. */
    {
        C3GeneralBattle one = start;
        one.party[1][one.active[1][1]].hp = 0;
        b = one; loop_begin(&l, &b, &pack, 20);
        idle(&l, 20, 0);
        press(&l, C3_PAD_A, 0);
        CHECK(l.ui.page == C3_GUI_MOVES && l.ui.position == 0 && l.ui.commands[0].target == 0); /* before the gate */
        b = one; loop_begin(&l, &b, &pack, 20);
        idle(&l, 20, 1);
        press(&l, C3_PAD_A, 1);
        CHECK(nothing_chosen(&l));
        next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_MOVES && l.ui.position == 0);
        next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_TARGET && l.ui.position == 0);
        next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 1 && l.ui.commands[0].target == 2);
        one.party[0][one.active[0][1]].hp = 0;
        b = one; loop_begin(&l, &b, &pack, 20); idle(&l, 20, 1); next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_MOVES && l.ui.position == 0);
        const uint32_t turn = b.turn; next(&l, C3_PAD_A);
        CHECK(l.ui.page != C3_GUI_TARGET && b.turn == turn + 1);
    }

    /* B held from the log (the "hurry" button) does not back out of the
     * page later; it is free again once released. Direction edges after
     * the opening frame move in the 2x2 grid: FIGHT ITEMS / PKMN CALL. */
    b = start; loop_begin(&l, &b, &pack, 10);
    idle(&l, 10, 1);
    for (unsigned k = 0; k < 20; ++k) loop_frame(&l, C3_PAD_B, 1);
    CHECK(nothing_chosen(&l));
    loop_frame(&l, C3_PAD_B | C3_PAD_DOWN, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.action_cursor == C3_GUI_PKMN);
    loop_frame(&l, 0, 1); loop_frame(&l, C3_PAD_RIGHT, 1);
    CHECK(l.ui.action_cursor == C3_GUI_CALL);
    loop_frame(&l, 0, 1); loop_frame(&l, C3_PAD_UP, 1);
    CHECK(l.ui.action_cursor == C3_GUI_ITEMS);
    loop_frame(&l, 0, 1); loop_frame(&l, C3_PAD_LEFT, 1);
    CHECK(l.ui.action_cursor == C3_GUI_FIGHT && l.ui.page == C3_GUI_ACTION);
    loop_frame(&l, 0, 1);
    /* B from the move list (and its target list) goes back up a level at a
     * time to the action menu, still on FIGHT. */
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_MOVES);
    loop_frame(&l, C3_PAD_DOWN, 1); loop_frame(&l, 0, 1);
    CHECK(l.ui.page == C3_GUI_MOVES && l.ui.cursor == 1);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_TARGET && l.ui.commands[0].slot == 1);
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_MOVES && l.ui.position == 0);
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 0 && l.ui.action_cursor == C3_GUI_FIGHT);
    /* B on the first Pokemon's action menu stays (no earlier choice). */
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 0);
    /* B on the second Pokemon's action menu goes back to the first one's,
     * on FIGHT, to choose again. */
    press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 1);
    loop_frame(&l, C3_PAD_RIGHT, 1); loop_frame(&l, 0, 1);
    CHECK(l.ui.action_cursor == C3_GUI_ITEMS);
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 0 && l.ui.action_cursor == C3_GUI_FIGHT);

    /* PKMN opens the party (both are out here, so neither can switch in);
     * B returns to the action menu with its cursor where it was. */
    b = start; loop_begin(&l, &b, &pack, 1);
    idle(&l, 30, 1);
    loop_frame(&l, C3_PAD_DOWN, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_SWITCH && l.ui.position == 0);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_SWITCH && l.ui.error[0] && l.ui.commands[0].kind == 0);
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.action_cursor == C3_GUI_PKMN);

    /* ITEMS with floor status 0x20 (the fight kind's useItem) clear: the
     * refusal (fight message 0x75F5) and the menu stays. */
    b = start; b.info.use_item = 0; loop_begin(&l, &b, &pack, 1);
    idle(&l, 30, 1);
    loop_frame(&l, C3_PAD_RIGHT, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.action_cursor == C3_GUI_ITEMS && !strcmp(l.ui.error, "This item can't be used now."));

    /* ITEMS opens the bag on its ITEMS pocket even with nothing in it; B
     * goes back to the action menu on ITEMS. */
    b = start; b.snag = 0; loop_begin(&l, &b, &pack, 1);
    idle(&l, 30, 1);
    loop_frame(&l, C3_PAD_RIGHT, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG && l.ui.bag_pocket == C3_GUI_BAG_ITEMS && !l.ui.bag_confirm);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG && !l.ui.bag_confirm); /* an empty pocket: nothing to choose */
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.action_cursor == C3_GUI_ITEMS);

    /* The Snag Machine's balls are the bag's second pocket (R): a ball,
     * USE, and the throw at the one Shadow foe (no target page). */
    b = start; b.snag = 1; b.balls[1] = 1; loop_begin(&l, &b, &pack, 1);
    CHECK(c3_general_battle_can_snag(&b, &pack, 0, 1, 2) && !c3_general_battle_can_snag(&b, &pack, 0, 1, 3));
    idle(&l, 30, 1);
    loop_frame(&l, C3_PAD_RIGHT, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG && l.ui.bag_pocket == C3_GUI_BAG_ITEMS);
    press(&l, C3_PAD_R, 1);
    CHECK(l.ui.page == C3_GUI_BAG && l.ui.bag_pocket == C3_GUI_BAG_BALLS && l.ui.bag_cursor == 0);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG && l.ui.bag_confirm && l.ui.bag_entry == 1 && l.ui.bag_choice == 0);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 1 && l.ui.action_cursor == C3_GUI_FIGHT);
    CHECK(l.ui.commands[0].kind == 2 && l.ui.commands[0].slot == 1 && l.ui.commands[0].target == 2);
    /* One ball a turn: the second Pokemon's USE on a ball is refused
     * (message 0x426D) and the pocket stays open. */
    b.balls[1] = 2;
    loop_frame(&l, C3_PAD_RIGHT, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG && l.ui.bag_pocket == C3_GUI_BAG_BALLS); /* the pocket is kept */
    press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG && !l.ui.bag_confirm && !strcmp(l.ui.error, "The SNAG MACHINE is charging\nafter use.\nIt can't be used again right away.") && l.ui.commands[1].kind == 0);
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 1);
    b.balls[1] = 1;
    /* CALL commits the second Pokemon's command, and the turn runs. */
    loop_frame(&l, C3_PAD_DOWN, 1); loop_frame(&l, 0, 1);
    CHECK(l.ui.action_cursor == C3_GUI_CALL);
    {
        uint32_t turn = b.turn;
        CHECK(press_result(&l, C3_PAD_A) == 1);
        CHECK(l.ui.page == C3_GUI_EVENTS && b.turn == turn + 1 && l.ui.commands[1].kind == 3 && l.ui.commands[1].target == 1);
        CHECK(b.caught[0] == 1 && b.balls_used[1] == 1);
    }

    /* Bag items. A Hyper Potion, an Ether and a Poke Doll in the ITEMS
     * pocket, an HP Up (no battle use) and a berry. */
    C3GeneralBattle bag = start;
    {
        static const struct { uint16_t item, count; uint8_t use, pocket, at, value; const char *name; } rows[] = {
            { 21, 2, C3_GB_USE_MEDICINE, 0, 10, 200, "HYPER POTION" }, { 34, 1, C3_GB_USE_PP, 0, 11, 10, "ETHER" },
            { 80, 1, C3_GB_USE_REFUSED, 0, 0, 0, "POKE DOLL" }, { 63, 1, C3_GB_USE_NONE, 0, 8, 10, "HP UP" },
            { 139, 1, C3_GB_USE_MEDICINE, 4, 10, 10, "ORAN BERRY" } };
        bag.bag_count = 5;
        for (unsigned k = 0; k < 5; ++k) {
            C3GeneralBagItem *e = &bag.bag[k]; memset(e, 0, sizeof *e);
            e->item = rows[k].item; e->count = rows[k].count; e->use = rows[k].use; e->pocket = rows[k].pocket;
            e->param[rows[k].at] = rows[k].value; snprintf(e->name, sizeof e->name, "%s", rows[k].name);
        }
        bag.bag[1].param[4] = 0x20; /* the Ether is PP-selective */
        strcpy(bag.side_name[0], "WES");
    }
    /* B steps back one bag page at a time: move list -> party -> item list
     * (USE / CANCEL closed) -> action menu. */
    b = bag; b.party[0][0].pp[0] = 1; loop_begin(&l, &b, &pack, 1);
    idle(&l, 30, 1);
    loop_frame(&l, C3_PAD_RIGHT, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG && l.ui.bag_pocket == C3_GUI_BAG_ITEMS);
    loop_frame(&l, C3_PAD_DOWN, 1); loop_frame(&l, 0, 1);
    CHECK(l.ui.bag_cursor == 1);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG && l.ui.bag_confirm && l.ui.bag_entry == 1);
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_BAG && !l.ui.bag_confirm && l.ui.bag_cursor == 1);
    press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG_PARTY && l.ui.cursor == 0); /* from the Pokemon choosing */
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG_MOVE && l.ui.target_cursor == 0 && l.ui.cursor == 0);
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_BAG_PARTY && l.ui.cursor == 0);
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_BAG && !l.ui.bag_confirm);
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.action_cursor == C3_GUI_ITEMS && l.ui.position == 0);
    /* The Ether on TACKLE: the move page commits it. */
    press(&l, C3_PAD_A, 1);
    loop_frame(&l, C3_PAD_DOWN, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 1);
    CHECK(l.ui.commands[0].kind == 4 && l.ui.commands[0].slot == 1 && l.ui.commands[0].target == 0);
    /* fightTrainerIsUsedItem: B can't take the first Pokemon's item back. */
    press(&l, C3_PAD_B, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 1 && l.ui.commands[0].kind == 4);

    /* Refusals stay on their page with the reason: an item with no battle
     * use offers only CANCEL; the Poke Doll can't be used here; a Hyper
     * Potion at full HP has no effect; one on a Pokemon in Hyper Mode is
     * refused. */
    b = bag; loop_begin(&l, &b, &pack, 1);
    idle(&l, 30, 1);
    loop_frame(&l, C3_PAD_RIGHT, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1);
    loop_frame(&l, C3_PAD_UP, 1); loop_frame(&l, 0, 1);
    CHECK(l.ui.bag_cursor == 3);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.bag_confirm && l.ui.bag_entry == 3);
    press(&l, C3_PAD_A, 1); /* CANCEL, the only entry */
    CHECK(l.ui.page == C3_GUI_BAG && !l.ui.bag_confirm && !l.ui.error[0]);
    loop_frame(&l, C3_PAD_UP, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG && !l.ui.bag_confirm && !strcmp(l.ui.error, "This item's use is forbidden in\nthe ORRE REGION.") && l.ui.bag_entry == 2);
    loop_frame(&l, C3_PAD_UP, 1); loop_frame(&l, 0, 1); loop_frame(&l, C3_PAD_UP, 1); loop_frame(&l, 0, 1);
    CHECK(l.ui.bag_cursor == 0);
    press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG_PARTY && !l.ui.error[0]);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG_PARTY && !strcmp(l.ui.error, "It's meaningless to use that item.") && l.ui.commands[0].kind == 0);
    b.party[0][1].hyper = 1; b.party[0][1].hp = 1;
    loop_frame(&l, C3_PAD_DOWN, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG_PARTY && strstr(l.ui.error, " is in HYPER MODE.\nIt won't take an item.") && !strncmp(l.ui.error, b.party[0][1].name, strlen(b.party[0][1].name)) && b.party[0][1].name[0] && l.ui.commands[0].kind == 0);
    /* The Berries pocket (L from ITEMS wraps to BERRIES) lists the berry. */
    press(&l, C3_PAD_B, 1);
    press(&l, C3_PAD_L, 1);
    CHECK(l.ui.page == C3_GUI_BAG && l.ui.bag_pocket == C3_GUI_BAG_BERRIES && l.ui.bag_cursor == 0);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.bag_confirm && l.ui.bag_entry == 4);

    /* A Hyper Potion on the hurt second Pokemon from the first one's
     * command; the second fights; the item acts first and one is left. */
    b = bag; b.party[0][1].hp = 5; loop_begin(&l, &b, &pack, 1);
    idle(&l, 30, 1);
    loop_frame(&l, C3_PAD_RIGHT, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_BAG_PARTY);
    loop_frame(&l, C3_PAD_DOWN, 1); loop_frame(&l, 0, 1);
    press(&l, C3_PAD_A, 1);
    CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 1 && l.ui.commands[0].kind == 4 && l.ui.commands[0].target == 1);
    press(&l, C3_PAD_A, 1); press(&l, C3_PAD_A, 1);
    {
        uint32_t turn = b.turn;
        CHECK(press_result(&l, C3_PAD_A) == 1);
        CHECK(b.turn == turn + 1 && b.bag[0].count == 1 && b.bag[0].used == 1);
        CHECK(!strcmp(b.events[0].text, "WES used a HYPER POTION!") && b.events[1].kind == C3_GB_EVENT_HP && b.events[1].hp[1] > 5);
    }

    /* The old shortcuts are gone: X, Y and L do nothing on either page. */
    b = start; b.snag = 1; b.balls[1] = 1; loop_begin(&l, &b, &pack, 1);
    idle(&l, 30, 1);
    press(&l, C3_PAD_X, 1); press(&l, C3_PAD_Y, 1); press(&l, C3_PAD_L, 1);
    CHECK(nothing_chosen(&l));
    press(&l, C3_PAD_A, 1);
    press(&l, C3_PAD_X, 1); press(&l, C3_PAD_Y, 1); press(&l, C3_PAD_L, 1);
    CHECK(l.ui.page == C3_GUI_MOVES && l.ui.position == 0 && l.ui.commands[0].kind == 0 && l.ui.commands[0].target == 0);

    {   /* A faint with two in reserve: once the log ends the forced party
         * menu opens on the first Pokemon that can go (2); B does nothing,
         * a Pokemon already out is refused, and A sends the choice out. */
        uint8_t four[6][0x138]; make_party(four, 1, 50, 4, 0);
        CHECK(c3_general_battle_begin(&b, &pack, 0, four, 7, error));
        b.choose_replace = 1; b.info.critical = 0;
        for (unsigned i = 0; i < b.party_count[1]; ++i) b.party[1][i].hp = b.party[1][i].max_hp = 999;
        C3GeneralMon *m = &b.party[0][b.active[0][0]]; m->hp = 1; m->status = C3_GB_POISON;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}};
        CHECK(c3_general_battle_turn(&b, &pack, c, error) && b.replace_pending == 1u && b.outcome == C3_GB_RUNNING);
        loop_begin(&l, &b, &pack, 30);
        press(&l, C3_PAD_A, 1); /* a press while the log plays chooses nothing */
        idle(&l, 30, 1);
        CHECK(l.ui.page == C3_GUI_REPLACE && l.ui.position == 0 && l.ui.cursor == 2 && b.replace_pending == 1u);
        press(&l, C3_PAD_B, 1);
        CHECK(l.ui.page == C3_GUI_REPLACE && l.ui.cursor == 2);
        press(&l, C3_PAD_UP, 1);
        CHECK(l.ui.cursor == 1);
        press(&l, C3_PAD_A, 1);
        CHECK(l.ui.page == C3_GUI_REPLACE && l.ui.error[0] && b.replace_pending == 1u);
        press(&l, C3_PAD_DOWN, 1); press(&l, C3_PAD_DOWN, 1);
        CHECK(l.ui.cursor == 3);
        CHECK(press_result(&l, C3_PAD_A) == 1);
        CHECK(b.replace_pending == 0 && b.active[0][0] == 3 && l.ui.page == C3_GUI_EVENTS && b.events[0].kind == C3_GB_EVENT_SWITCH);
        idle(&l, 200, 1);
        CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 0);

        /* Defect #109: an A at any phase against the log's end (starting up
         * to 12 frames before the forced party menu opens, on its opening
         * frame, or still down then) only ends the log; the menu stays open
         * with nothing sent out, and the next press sends. */
        static C3GeneralBattle fainted;
        CHECK(c3_general_battle_begin(&fainted, &pack, 0, four, 7, error));
        fainted.choose_replace = 1; fainted.info.critical = 0;
        for (unsigned i = 0; i < fainted.party_count[1]; ++i) fainted.party[1][i].hp = fainted.party[1][i].max_hp = 999;
        m = &fainted.party[0][fainted.active[0][0]]; m->hp = 1; m->status = C3_GB_POISON;
        CHECK(c3_general_battle_turn(&fainted, &pack, c, error) && fainted.replace_pending == 1u);
        for (unsigned lead = 0; lead <= 12; ++lead) {
            b = fainted; loop_begin(&l, &b, &pack, 30);
            idle(&l, 30 - lead, 1);
            press(&l, C3_PAD_A, 1);
            idle(&l, 12, 1);
            CHECK(l.ui.page == C3_GUI_REPLACE && l.ui.cursor == 2 && b.replace_pending == 1u);
            next(&l, C3_PAD_A);
            CHECK(b.replace_pending == 0 && b.active[0][0] == 2 && l.ui.page == C3_GUI_EVENTS);
        }
    }

    {   /* Baton Pass: the same menu opens in the middle of the turn, with no
         * way out of it; the choice plays the rest, then commands open. */
        uint8_t four[6][0x138]; make_party(four, 1, 50, 4, 0);
        uint8_t *row = pack.bytes + 128 + 2 * 56, saved[56];
        memcpy(saved, row, 56); memset(row, 0, 56); row[1] = 30; row[3] = 5; p16(row + 26, 127);
        CHECK(c3_general_battle_begin(&b, &pack, 0, four, 7, error));
        b.choose_replace = 1; b.info.critical = 0;
        for (unsigned i = 0; i < b.party_count[1]; ++i) b.party[1][i].hp = b.party[1][i].max_hp = 999;
        C3GeneralMon *m = &b.party[0][b.active[0][0]]; m->moves[0] = m->own_moves[0] = 2; m->pp[0] = 30; m->stats[5] = 999;
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}};
        CHECK(c3_general_battle_turn(&b, &pack, c, error) && b.replace_pending == 1u && b.passing);
        uint32_t turn = b.turn;
        loop_begin(&l, &b, &pack, 30);
        idle(&l, 60, 1);
        CHECK(l.ui.page == C3_GUI_REPLACE && l.ui.position == 0 && l.ui.cursor == 2);
        press(&l, C3_PAD_B, 1);
        CHECK(l.ui.page == C3_GUI_REPLACE && b.replace_pending == 1u);
        press(&l, C3_PAD_DOWN, 1);
        CHECK(l.ui.cursor == 3 && press_result(&l, C3_PAD_A) == 1);
        CHECK(!b.replace_pending && !b.passing && b.active[0][0] == 3 && b.turn == turn && l.ui.page == C3_GUI_EVENTS && b.event_count > 2);
        CHECK(!c3_general_ui_event_text(&b, &b.events[0])[0] && goes(b.events[1].text));
        idle(&l, 400, 1);
        CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 0);
        memcpy(row, saved, 56);
    }

    {   /* Defect #65: once a turn is committed, the frames before its first
         * event plays show the positions as they stood before the turn, not
         * its end-of-turn HP or a replacement already in the slot. Then each
         * event shows its own HP. */
        b = start;
        b.party[0][b.active[0][0]].status = C3_GB_POISON; /* end-of-turn damage at least */
        C3GeneralCommand c[2] = {{0, 0, 2}, {0, 0, 2}};
        C3GeneralBattle before = b;
        CHECK(c3_general_battle_turn(&b, &pack, c, error) && b.event_count);
        int changed = 0;
        for (unsigned pos = 0; pos < 4; ++pos) {
            uint8_t was = before.active[pos / 2][pos % 2];
            changed |= was != 255 && b.party[pos / 2][was].hp != before.party[pos / 2][was].hp;
        }
        CHECK(changed); /* the turn moved some HP */
        C3GeneralUi ui; memset(&ui, 0, sizeof ui); ui.page = C3_GUI_EVENTS;
        for (unsigned pos = 0; pos < 4; ++pos) {
            uint8_t mon; unsigned hp, max;
            unsigned side = pos / 2, slot = pos % 2;
            CHECK(c3_general_ui_hud(&b, &ui, NULL, pos, &mon, &hp, &max));
            uint8_t was = before.active[side][slot];
            CHECK(mon == was && hp == before.party[side][was].hp && max == before.party[side][was].max_hp);
            CHECK(c3_general_ui_hud(&b, &ui, &b.events[0], pos, &mon, &hp, &max));
            CHECK(hp == b.events[0].hp[pos] && mon == b.events[0].mon[pos]);
        }
        /* Defect #54: a hit drains the HP bar with no "took N damage"
         * message; the move's message stays up while it drains. */
        unsigned drains = 0;
        for (uint32_t k = 0; k < b.event_count; ++k) {
            const C3GeneralEvent *g = &b.events[k];
            CHECK(!strstr(g->text, "damage"));
            if (g->kind != C3_GB_EVENT_HP) continue;
            CHECK(!g->text[0] && g->damage && k > 0);
            CHECK(!strcmp(c3_general_ui_event_text(&b, g), b.events[k - 1].text) && b.events[k - 1].text[0]);
            ++drains;
        }
        CHECK(drains);
        /* A trainer's item: "used <item>!" stays up while its special plays;
         * an empty message without one shows nothing. */
        C3GeneralBattle one = b; one.event_count = 3; memset(one.events, 0, 3 * sizeof one.events[0]);
        for (unsigned k = 0; k < 3; ++k) one.events[k].kind = C3_GB_EVENT_MESSAGE;
        snprintf(one.events[0].text, sizeof one.events[0].text, "ADMIN used HYPER POTION!"); one.events[1].special = 7;
        CHECK(!strcmp(c3_general_ui_event_text(&one, &one.events[1]), one.events[0].text) && !c3_general_ui_event_text(&one, &one.events[2])[0]);
        /* The move Hyper Mode chose is told by the line before it; special
         * 0x88, which opens an action, shows nothing. */
        one.events[1].special = 0; one.events[1].kind = C3_GB_EVENT_MOVE; CHECK(!strcmp(c3_general_ui_event_text(&one, &one.events[1]), one.events[0].text));
        one.events[2].kind = C3_GB_EVENT_HP; CHECK(!strcmp(c3_general_ui_event_text(&one, &one.events[2]), one.events[0].text));   /* and as it lands */
        one.events[1].kind = C3_GB_EVENT_MESSAGE; one.events[1].special = 0x88; CHECK(!c3_general_ui_event_text(&one, &one.events[1])[0] && !c3_general_ui_event_text(&one, &one.events[2])[0]);
        /* The command pages show the battle as it now stands. */
        ui.page = C3_GUI_ACTION;
        for (unsigned pos = 0; pos < 4; ++pos) {
            uint8_t mon; unsigned hp, max; unsigned side = pos / 2, slot = pos % 2;
            if (b.active[side][slot] == 255) continue;
            CHECK(c3_general_ui_hud(&b, &ui, &b.events[0], pos, &mon, &hp, &max));
            CHECK(mon == b.active[side][slot] && hp == b.party[side][mon].hp);
        }
    }

    {   /* Defect #55: a snagged Pokemon's box closes from "Gotcha!" on (it is
         * in the ball), rather than staying at 0/max for the rest of the turn. */
        static C3GeneralBattle nb;
        uint8_t shadow[6][0x138]; make_party(shadow, 1, 50, 2, 0);
        CHECK(c3_general_battle_begin(&nb, &pack, 0, shadow, 21, error));
        nb.snag = 1; nb.balls[1] = 1; /* a Master Ball: always snags */
        if (c3_general_battle_can_snag(&nb, &pack, 0, 1, 2)) {
            C3GeneralCommand c[2] = {{2, 1, 2}, {0, 0, 3}};
            CHECK(c3_general_battle_turn(&nb, &pack, c, error) && nb.caught[0]);
            C3GeneralUi ui; memset(&ui, 0, sizeof ui); ui.page = C3_GUI_EVENTS;
            uint32_t gotcha = UINT32_MAX;
            for (uint32_t k = 0; k < nb.event_count; ++k) if (strstr(nb.events[k].text, "Gotcha!")) { gotcha = k; break; }
            CHECK(gotcha != UINT32_MAX && gotcha > 0);
            uint8_t mon; unsigned hp, max;
            CHECK(c3_general_ui_hud(&nb, &ui, &nb.events[gotcha - 1], 2, &mon, &hp, &max) && mon == 0 && hp);
            for (uint32_t k = gotcha; k < nb.event_count; ++k)
                CHECK(!c3_general_ui_hud(&nb, &ui, &nb.events[k], 2, &mon, &hp, &max) || mon != 0);
            ui.page = C3_GUI_ACTION;
            CHECK(!c3_general_ui_hud(&nb, &ui, NULL, 2, &mon, &hp, &max) || mon != 0);
            puts("battle command input: snagged Pokemon's box closes at Gotcha!");
        } else {
            fprintf(stderr, "FAIL: synthetic opponent 0 is not snaggable\n"); exit(1);
        }
    }

    {   /* Defect #106: a Pokemon that must recharge is asked nothing. With the
         * first one recharging the command phase opens on the second, B
         * there does not go back to the first, and the turn runs with
         * "must recharge!" for it. */
        uint8_t four[6][0x138]; make_party(four, 1, 50, 4, 0);
        static C3GeneralBattle rb;
        CHECK(c3_general_battle_begin(&rb, &pack, 0, four, 7, error));
        b = rb; b.party[0][b.active[0][0]].recharge = 1;
        loop_begin(&l, &b, &pack, 1);
        idle(&l, 30, 1);
        CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 1);
        press(&l, C3_PAD_B, 1);
        CHECK(l.ui.page == C3_GUI_ACTION && l.ui.position == 1);
        uint32_t turn = b.turn;
        press(&l, C3_PAD_A, 1); next(&l, C3_PAD_A); next(&l, C3_PAD_A);
        CHECK(l.ui.page == C3_GUI_EVENTS && b.turn == turn + 1 && !b.party[0][b.active[0][0]].recharge);
        int said = 0;
        for (uint32_t k = 0; k < b.event_count; ++k) said |= strstr(b.events[k].text, "must recharge!") != NULL;
        CHECK(said);

        /* Both recharging: no command page opens and the turn runs alone. */
        b = rb; b.party[0][b.active[0][0]].recharge = b.party[0][b.active[0][1]].recharge = 1;
        C3GeneralUi ui; memset(&ui, 0, sizeof ui); ui.page = C3_GUI_EVENTS;
        CHECK(!c3_general_ui_commands(&ui, &b));
        turn = b.turn;
        CHECK(c3_general_ui_unattended(&ui, &pack, &b, NULL) == 1);
        CHECK(ui.page == C3_GUI_EVENTS && b.turn == turn + 1);
        CHECK(!b.party[0][b.active[0][0]].recharge && !b.party[0][b.active[0][1]].recharge);
        /* ... but not while a command is still to be chosen. */
        b = rb; memset(&ui, 0, sizeof ui); ui.page = C3_GUI_EVENTS;
        CHECK(c3_general_ui_commands(&ui, &b) && c3_general_ui_unattended(&ui, &pack, &b, NULL) == 0 && b.turn == rb.turn);

        /* The engine ignores whatever comes in for a recharging Pokemon: a
         * switch is not made. */
        b = rb; b.party[0][b.active[0][0]].recharge = 1;
        uint8_t was = b.active[0][0];
        C3GeneralCommand c[2] = {{1, 2, 0}, {0, 0, 2}};
        CHECK(c3_general_battle_turn(&b, &pack, c, error) && b.active[0][0] == was);
        puts("battle command input: a recharging Pokemon is skipped");
    }

    c3_battle_pack_free(&pack); free(bytes);
    printf("battle command input: action menu, bag, replacement, one press per UI layer, pre-turn HUD\n");
    return 0;
}
