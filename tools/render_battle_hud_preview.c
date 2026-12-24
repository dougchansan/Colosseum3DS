/* Host render of the general battle's bottom screen (platform/3ds/
 * battle_general_scene.c c3_general_ui_draw, the console's own layout and
 * rasterizer) on a synthetic double battle, with each HP box's menu face
 * read from a prepared P*DA pack. Private packs are given by path, never
 * embedded.
 *
 *   render_battle_hud_preview ui.c3ui pda.c3pd output.ppm [page]
 *
 * page: bag (default), confirm, party, switch, action, single, event (a
 * battle text of three rows), refusal (one over the moves), target; check only
 * reports how many faces the pack supplies. pda.c3pd "-" draws a plain
 * numbered marker in each face's place (layout checks without a pack). */
#include "battle_general_scene.h"
#include "bottom_screen.h"
#include "move_forget_scene.h"
#include "music_player.h"
#include "n3ds_platform.h"
#include "battle_general_3d.h"
#include "colosseum3ds/bottom_ui.h"
#include "colosseum3ds/pda.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static C3BottomUi screen;
C3BottomUi *c3_bottom_screen_begin(void) { return &screen; }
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

static unsigned char *slurp(const char *path, size_t limit, size_t *size)
{
    FILE *f = fopen(path, "rb");
    unsigned char *data = f ? malloc(limit + 1u) : NULL;
    *size = data ? fread(data, 1, limit + 1u, f) : 0;
    if (f && ferror(f)) *size = 0;
    if (f) fclose(f);
    if (!*size || *size > limit) { free(data); return NULL; }
    return data;
}

static void mon(C3GeneralMon *m, unsigned species, const char *name, unsigned level, unsigned hp, unsigned max_hp, unsigned shadow)
{
    memset(m, 0, sizeof *m);
    m->species = (uint16_t)species; m->level = (uint8_t)level; m->hp = (uint16_t)hp; m->max_hp = (uint16_t)max_hp;
    m->shadow = (uint8_t)shadow;
    snprintf(m->name, sizeof m->name, "%s", name);
}

int main(int argc, char **argv)
{
    if (argc != 4 && argc != 5) { fprintf(stderr, "usage: render_battle_hud_preview ui.c3ui pda.c3pd output.ppm [bag|confirm|party|switch|action|single|event|refusal|target|gains|stats]\n"); return 1; }
    const char *page = argc == 5 ? argv[4] : "bag";
    size_t ui_size, pda_size = 0;
    int markers = !strcmp(argv[2], "-");
    unsigned char *ui_data = slurp(argv[1], 1024u * 1024u, &ui_size), *pda_data = markers ? NULL : slurp(argv[2], 8u * 1024u * 1024u, &pda_size);
    unsigned char *pixels = calloc(320u * 240u, 3u);
    C3UiAssets ui_assets = {0}; C3PdaAssets pda = {0};
    static C3GeneralBattle b; static C3BattlePack pack;
    int failed = !ui_data || !pixels || !c3_ui_assets_open(&ui_assets, ui_data, ui_size) ||
                 (!markers && (!pda_data || !c3_pda_assets_open(&pda, pda_data, pda_size)));
    if (failed) { fprintf(stderr, "render_battle_hud_preview: unreadable pack\n"); free(ui_data); free(pda_data); free(pixels); return 1; }

    /* The ITEMS > REVIVE screen of the playtest report: Golbat and Huntail
     * against Hitmontop and Shadow Sudowoodo, three more in the party. */
    int single = !strcmp(page, "single");
    b.active_count = single ? 1 : 2;
    b.party_count[0] = 5; b.party_count[1] = 2;
    mon(&b.party[0][0], 237, "HITMONTOP", 38, 4, 86, 0);
    mon(&b.party[0][1], 185, "SUDOWOODO", 35, 94, 94, 1);
    mon(&b.party[0][2], 201, "UNOWN", 25, 51, 51, 0);
    mon(&b.party[0][3], 196, "ESPEON", 26, 0, 74, 0);
    mon(&b.party[0][4], 197, "UMBREON", 26, 89, 89, 0);
    mon(&b.party[1][0], 42, "GOLBAT", 48, 130, 130, 0);
    mon(&b.party[1][1], 367, "HUNTAIL", 47, 108, 108, 0);
    b.active[0][0] = 0; b.active[0][1] = 1; b.active[1][0] = 0; b.active[1][1] = 1;
    b.info.use_item = 1;
    b.bag_count = 2;
    b.bag[0] = (C3GeneralBagItem){ .item = 23, .count = 2, .use = C3_GB_USE_NONE + 1 }; snprintf(b.bag[0].name, sizeof b.bag[0].name, "FULL HEAL");
    b.bag[1] = (C3GeneralBagItem){ .item = 24, .count = 1, .use = C3_GB_USE_NONE + 1 }; snprintf(b.bag[1].name, sizeof b.bag[1].name, "REVIVE");

    c3_general_ui_clear_faces();
    unsigned set = 0;
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned k = 0; k < b.party_count[side]; ++k) {
            unsigned w = 0, h = 0, key = 0;
            const uint8_t *face = NULL;
            uint8_t marker[21u * 21u * 4u];
            if (markers) {
                /* A light disc with a dark ring, one shade per slot. */
                for (unsigned y = 0; y < 21u; ++y) for (unsigned x = 0; x < 21u; ++x) {
                    int dx = (int)x - 10, dy = (int)y - 10, r = dx * dx + dy * dy;
                    uint8_t *p = marker + (y * 21u + x) * 4u;
                    p[0] = (uint8_t)(r > 100 ? 0 : r > 64 ? 40 : 200 - 30 * side);
                    p[1] = (uint8_t)(r > 100 ? 0 : r > 64 ? 40 : 120 + 20 * k);
                    p[2] = (uint8_t)(r > 100 ? 0 : r > 64 ? 60 : 90 + 60 * side);
                    p[3] = (uint8_t)(r > 100 ? 0 : 255);
                }
                face = marker; w = h = 21u;
            } else {
                key = c3_pda_species_face_key(&pda, b.party[side][k].species);
                face = c3_pda_face(&pda, key, &w, &h);
            }
            int ok = c3_general_ui_set_face(side, k, face, w, h);
            if (!markers) printf("side=%u slot=%u species=%u key=0x%X face=%ux%u set=%d\n", side, k, (unsigned)b.party[side][k].species, key, w, h, ok);
            set += (unsigned)ok;
        }
    printf("faces set=%u of %u\n", set, (unsigned)(b.party_count[0] + b.party_count[1]));
    if (!strcmp(page, "check")) { free(ui_data); free(pda_data); free(pixels); return set == (unsigned)(b.party_count[0] + b.party_count[1]) ? 0 : 1; }

    C3GeneralUi ui; memset(&ui, 0, sizeof ui);
    int drawn = 0;
    ui.page = C3_GUI_BAG; ui.bag_pocket = C3_GUI_BAG_ITEMS; ui.bag_cursor = 1; ui.bag_entry = 1;
    if (!strcmp(page, "confirm")) ui.bag_confirm = 1;
    else if (!strcmp(page, "party")) { ui.page = C3_GUI_BAG_PARTY; ui.cursor = 3; }
    else if (!strcmp(page, "switch")) { ui.page = C3_GUI_SWITCH; ui.cursor = 2; }
    else if (!strcmp(page, "action") || single) { ui.page = C3_GUI_ACTION; }
    else if (!strcmp(page, "target")) { ui.page = C3_GUI_TARGET; ui.target_cursor = 2; }
    else if (!strcmp(page, "refusal")) { ui.page = C3_GUI_MOVES; snprintf(ui.error, sizeof ui.error, "SUDOWOODO can't use the same move twice in a row due to the TORMENT!"); }
    else if (!strcmp(page, "event")) {
        ui.page = C3_GUI_EVENTS; b.event_count = 1; b.events[0].kind = C3_GB_EVENT_MESSAGE;
        for (unsigned i = 0; i < 4; ++i) { const C3GeneralMon *m = &b.party[i / 2][i % 2]; b.events[0].mon[i] = (uint8_t)(i % 2); b.events[0].hp[i] = m->hp; b.events[0].max_hp[i] = m->max_hp; }
        snprintf(b.events[0].text, sizeof b.events[0].text, "Foe GOLDUCK's Damp\nprevents FORRETRESS from using\nSELFDESTRUCT!");
    }
    else if (!strcmp(page, "gains") || !strcmp(page, "stats")) {
        /* A level gained: the line, then the stat window under it. */
        const int gains = !strcmp(page, "gains");
        static const uint16_t up[6] = {3, 2, 2, 1, 2, 10}, now[6] = {97, 101, 118, 34, 65, 34};
        ui.page = C3_GUI_EVENTS; b.event_count = 3;
        for (unsigned k = 0; k < 3; ++k) {
            C3GeneralEvent *e = &b.events[k]; e->kind = C3_GB_EVENT_MESSAGE; e->hold = k != 0; e->grew = (uint8_t)k;
            for (unsigned i = 0; i < 4; ++i) { const C3GeneralMon *m = &b.party[i / 2][i % 2]; e->mon[i] = (uint8_t)(i % 2); e->hp[i] = m->hp; e->max_hp[i] = m->max_hp; e->level[i] = m->level; }
            e->level[1] = 36; memcpy(e->stats, k == 1 ? up : now, sizeof up);
        }
        snprintf(b.events[0].text, sizeof b.events[0].text, "SUDOWOODO grew to\nLV. 36!");
        c3_ui_begin(&screen, pixels, 0, &ui_assets, NULL);
        c3_general_ui_draw(&pack, &b, &ui, &b.events[gains ? 1 : 2]);
        drawn = 1;
    }
    if (!drawn) c3_ui_begin(&screen, pixels, 0, &ui_assets, NULL);
    if (!drawn) c3_general_ui_draw(&pack, &b, &ui, ui.page == C3_GUI_EVENTS ? &b.events[0] : NULL);

    FILE *f = fopen(argv[3], "wb");
    if (!f) failed = 1;
    else { fprintf(f, "P6\n320 240\n255\n"); failed = fwrite(pixels, 3u, 320u * 240u, f) != 320u * 240u; failed |= fclose(f) != 0; }
    free(ui_data); free(pda_data); free(pixels);
    return failed;
}
