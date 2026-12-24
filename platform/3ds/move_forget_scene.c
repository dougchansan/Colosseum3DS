#include "move_forget_scene.h"
#ifdef C3_AGENT_HARNESS
#include "agent_link.h"
#endif
#include "bottom_screen.h"
#include "n3ds_platform.h"
#include "music_player.h"
#include "sfx_player.h"
#include "colosseum3ds/game_state.h"
#include "colosseum3ds/move_forget.h"
#include "colosseum3ds/pda.h"
#include <3ds.h>
#include <stdlib.h>
#include <string.h>

#define PDA_PATH "sdmc:/3ds/Colosseum3DS/boot/pda.c3pd"

static FILE *trace;
static int script[16]; static unsigned script_count, script_next, script_hold_ms;

void c3_move_forget_scene_set_script(const int *answers, unsigned count, unsigned hold_ms)
{
    script_count = answers && count <= 16 ? count : 0; script_next = 0; script_hold_ms = hold_ms;
    if (script_count) memcpy(script, answers, count * sizeof *answers);
}
void c3_move_forget_scene_bind(FILE *t)
{
    trace = t;
    c3_general_set_forget_prompt(c3_move_forget_scene_prompt, NULL);
}

static uint8_t *load_pda(C3PdaAssets *a)
{
    FILE *f = fopen(PDA_PATH, "rb"); long n = 0; uint8_t *d = NULL;
    if (f && !fseek(f, 0, SEEK_END) && (n = ftell(f)) >= 64 && n <= 8 * 1024 * 1024 && !fseek(f, 0, SEEK_SET) &&
        (d = malloc((size_t)n)) && (fread(d, 1, (size_t)n, f) != (size_t)n || !c3_pda_assets_open(a, d, (size_t)n))) {
        free(d); d = NULL;
    }
    if (f) fclose(f);
    return d;
}
static const uint8_t *pda_lookup(void *context, uint32_t id, size_t *size) { return c3_pda_entry(context, 1, id, size); }

static const char *step_name(C3MoveForgetStep s)
{
    static const char *const n[] = {"ask_forget", "choose", "ask_give_up", "forgot", "learned", "did_not_learn", "done",
        "trying", "cannot", "poof", "and"};
    return s <= C3_MF_AND ? n[s] : "?";
}

/* The question that is up, one at a time. */
static struct {
    C3MoveForget f;
    C3PdaAssets assets; uint8_t *pda;
    const C3BattlePack *pack;
    char nickname[24], names[5][C3_GB_NAME], text[512];
    int yes, cursor, dirty, sounded, captured, jingle;
    C3MoveForgetStep shown;
    uint64_t page_start;
} q;

static void open_question(const C3BattlePack *pack, const uint8_t record[C3_GB_POKEMON_SIZE], uint16_t move, int battle)
{
    memset(&q, 0, sizeof q);
    q.pack = pack; q.yes = 1; q.dirty = 1; q.shown = (C3MoveForgetStep)-1; q.page_start = c3_n3ds_time_us();
    if (battle) c3_move_forget_begin_battle(&q.f, pack, record, move);
    else { q.pda = load_pda(&q.assets); c3_move_forget_begin(&q.f, pack, record, move); }
    c3_game_text_ascii(record + 0x2e, 11, q.nickname, sizeof q.nickname);
    for (unsigned k = 0; k < 4; ++k) if (!q.f.known[k] || !c3_battle_pack_move_name(pack, q.f.known[k], q.names[k])) q.names[k][0] = 0;
    if (!c3_battle_pack_move_name(pack, move, q.names[4])) snprintf(q.names[4], sizeof q.names[4], "?");
    if (trace) { fprintf(trace, "move_forget_open pokemon=%s move=%s known=%s,%s,%s,%s pda=%d battle=%d\n", q.nickname, q.names[4],
                         q.names[0], q.names[1], q.names[2], q.names[3], q.pda != NULL, battle); fflush(trace); }
}

void c3_move_forget_scene_open_battle(const C3BattlePack *pack, const C3GeneralBattle *b, unsigned index)
{
    uint8_t record[C3_GB_POKEMON_SIZE]; memset(record, 0, sizeof record);
    const C3GeneralMon *m = &b->party[0][b->learn[index].mon];
    for (unsigned k = 0; k < 4; ++k) { record[0x78 + 4 * k] = (uint8_t)(m->own_moves[k] >> 8); record[0x79 + 4 * k] = (uint8_t)m->own_moves[k]; }
    for (unsigned k = 0; k < 10 && m->name[k]; ++k) record[0x2f + 2 * k] = (uint8_t)m->name[k];
    open_question(pack, record, b->learn[index].move, 1);
}

int c3_move_forget_scene_close(void)
{
    const C3MoveForget *f = &q.f;
    if (trace) { fprintf(trace, "move_forget_done slot=%d forgot=%s learned=%s\n", f->slot,
                         f->slot >= 0 ? q.names[f->slot] : "-", f->slot >= 0 ? q.names[4] : "-"); fflush(trace); }
    if (q.jingle == 1) c3_music_jingle_end();
    free(q.pda); q.pda = NULL;
    return f->step == C3_MF_DONE ? f->slot : -1;
}

static int run_question(void)
{
    C3N3dsInput input; memset(&input, 0, sizeof input);
    while (c3_n3ds_poll(&input)) {
#ifdef C3_AGENT_HARNESS
        c3_agent_link_scene(C3_AGENT_MODE_MENU);
#endif
        if (input.exit_requested || !c3_move_forget_scene_step(&input)) break;
        gspWaitForVBlank();
    }
    return c3_move_forget_scene_close();
}

int c3_move_forget_scene_battle(const C3BattlePack *pack, const C3GeneralBattle *b, unsigned index)
{ c3_move_forget_scene_open_battle(pack, b, index); return run_question(); }

int c3_move_forget_scene_prompt(void *context, const C3BattlePack *pack,
                                const uint8_t record[C3_GB_POKEMON_SIZE], uint16_t move)
{ (void)context; open_question(pack, record, move, 0); return run_question(); }

/* A frame of it: 0 once it is answered. */
int c3_move_forget_scene_step(const C3N3dsInput *input)
{
    static unsigned page_number;
    if (q.f.step == C3_MF_DONE) return 0;
    if (q.f.battle && q.f.step == C3_MF_LEARNED && q.jingle < 2) {
        /* The jingle first, with "And..." still up. */
        if (!q.jingle) {
            q.jingle = 1; q.page_start = c3_n3ds_time_us();
            const int plays = script_count ? 0 : c3_music_jingle(0x4CA);
            if (trace) { fprintf(trace, "move_forget_jingle played=%d\n", plays); fflush(trace); }
        }
        if (c3_music_jingle_busy()) return 1;
        q.jingle = 2;
        if (trace) { fprintf(trace, "move_forget_jingle_end ms=%lu\n", (unsigned long)((c3_n3ds_time_us() - q.page_start) / 1000u)); fflush(trace); }
    }
    uint16_t m; uint32_t id = c3_move_forget_message(&q.f, &m);
    if (q.f.step != q.shown) {
        q.shown = q.f.step; q.dirty = 1; q.page_start = c3_n3ds_time_us(); q.yes = 1; q.cursor = 0; q.sounded = 0; q.captured = 0;
        q.text[0] = 0;
        if (q.f.battle) {
            c3_move_forget_battle_text(&q.f, q.nickname, q.names[4], q.f.slot >= 0 ? q.names[q.f.slot] : "", q.text, sizeof q.text);
            const uint32_t sound = q.f.step == C3_MF_POOF ? C3_MF_SOUND_FORGOT : 0u;
            if (sound && c3_sfx_has(sound)) { c3_sfx_play(sound, 127); q.sounded = 1; }
        } else if (id) {
            char mv[C3_GB_NAME] = "?"; int sound = 0;
            c3_battle_pack_move_name(q.pack, m, mv);
            if (!q.pda || !c3_move_forget_text(pda_lookup, &q.assets, id, q.nickname, mv, q.text, sizeof q.text, &sound)) {
                /* the original message was not available: say what the step asks */
                static const char *const fallback[] = {"%s wants to learn %s. Forget a move?", "", "Give up learning %s?",
                    "%s forgot %s.", "%s learned %s!", "%s did not learn %s."};
                if (q.f.step == C3_MF_ASK_GIVE_UP) snprintf(q.text, sizeof q.text, fallback[2], mv);
                else snprintf(q.text, sizeof q.text, fallback[q.f.step], q.nickname, mv);
            }
            if (sound && c3_sfx_has(C3_MF_SOUND_FORGOT)) { c3_sfx_play(C3_MF_SOUND_FORGOT, 127); q.sounded = 1; }
        }
        if (trace) { fprintf(trace, "move_forget_step step=%s message=%04lx sound=%d text=\"", step_name(q.f.step), (unsigned long)id, q.sounded);
            for (const char *c = q.text; *c; ++c) fputc(*c == '\n' || *c == '"' ? ' ' : *c, trace);
            fputs("\"\n", trace); fflush(trace); }
    }
    uint16_t pressed = input->pressed;
    uint64_t held_ms = (c3_n3ds_time_us() - q.page_start) / 1000u;
    if (script_count && !q.captured && held_ms >= script_hold_ms / 2u) {
        char shot[96]; q.captured = 1;
        snprintf(shot, sizeof shot, "sdmc:/3ds/Colosseum3DS/forget_%u_%s_bottom.bmp", ++page_number, step_name(q.f.step));
        int okb = c3_n3ds_capture_bottom(shot) == 0;
        if (trace) { fprintf(trace, "move_forget_shot page=%u step=%s bottom=%d\n", page_number, step_name(q.f.step), okb); fflush(trace); }
    }
    int answer = -1;
    if (script_count) {
        if (held_ms >= script_hold_ms) {
            if (q.f.step == C3_MF_ASK_FORGET || q.f.step == C3_MF_ASK_GIVE_UP || q.f.step == C3_MF_CHOOSE)
                answer = script_next < script_count ? script[script_next++] : (q.f.step == C3_MF_CHOOSE ? 4 : 1);
            else answer = 0;
        }
    } else if (q.f.step == C3_MF_ASK_FORGET || q.f.step == C3_MF_ASK_GIVE_UP) {
        if (pressed & (C3_PAD_UP | C3_PAD_DOWN | C3_PAD_LEFT | C3_PAD_RIGHT)) { q.yes = !q.yes; q.dirty = 1; }
        if (pressed & C3_PAD_A) answer = q.yes;
        else if (pressed & C3_PAD_B) answer = 0;
    } else if (q.f.step == C3_MF_CHOOSE) {
        if (pressed & C3_PAD_UP) { q.cursor = (q.cursor + 4) % 5; q.dirty = 1; }
        if (pressed & C3_PAD_DOWN) { q.cursor = (q.cursor + 1) % 5; q.dirty = 1; }
        if (pressed & C3_PAD_A) answer = q.cursor;
        else if (pressed & C3_PAD_B) answer = 4;
    } else if (pressed & (C3_PAD_A | C3_PAD_B)) answer = 0;
    if (answer >= 0) {
        if (q.f.step == C3_MF_CHOOSE) q.cursor = answer;
        if (q.f.step == C3_MF_ASK_FORGET || q.f.step == C3_MF_ASK_GIVE_UP) q.yes = answer == 1;
        C3MoveForgetStep before = q.f.step;
        c3_move_forget_answer(&q.f, answer);
        if (trace) { fprintf(trace, "move_forget_answer step=%s answer=%d hm_refused=%d\n", step_name(before), answer, q.f.hm_refused); fflush(trace); }
        if (q.f.step == before) { q.dirty = 1; q.captured = 0; q.page_start = c3_n3ds_time_us(); }
    }
    if (q.dirty) {
        C3BottomUi *ui = c3_bottom_screen_begin();
        if (ui) {
            if (q.f.step == C3_MF_CHOOSE) {
                char sub[64]; snprintf(sub, sizeof sub, "Forget a move to learn %s", q.names[4]);
                c3_ui_header(ui, "MOVES", sub);
                for (unsigned k = 0; k < 4; ++k) c3_ui_row(ui, 64 + (int)k * 30, q.names[k][0] ? q.names[k] : "-", q.cursor == (int)k, !q.f.known[k] || q.f.hm[k]);
                c3_ui_row(ui, 64 + 4 * 30, "CANCEL", q.cursor == 4, 0);
                c3_ui_footer(ui, q.f.hm_refused ? q.f.battle ? "HM moves can't be forgotten now." : "An HM move can't be forgotten." : "A: forget  B: cancel");
            } else {
                c3_ui_header(ui, "MOVES", q.nickname);
                c3_ui_panel(ui, 12, 46, 296, 168);
                c3_ui_text(ui, 22, 52, 276, 9, q.text, C3_UI_WHITE);
                if (q.f.step == C3_MF_ASK_FORGET || q.f.step == C3_MF_ASK_GIVE_UP)
                    c3_ui_footer(ui, q.yes ? "> YES     NO      A: choose" : "  YES   > NO      A: choose");
                else c3_ui_footer(ui, "A: next");
            }
            c3_bottom_screen_present();
        }
        q.dirty = 0;
    }
    return q.f.step != C3_MF_DONE;
}
