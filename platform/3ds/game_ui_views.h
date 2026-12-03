#ifndef C3_GAME_UI_VIEWS_H
#define C3_GAME_UI_VIEWS_H
#include "colosseum3ds/bottom_ui.h"
#include "colosseum3ds/field_story.h"
#include "colosseum3ds/battle_preview_menu.h"
#include "colosseum3ds/battle_presentation.h"

typedef enum { FIELD_SETUP, FIELD_ARRIVAL, FIELD_ARRIVAL_OUT, FIELD_FADE_IN, FIELD_CONTROL } FieldPhase;
typedef enum { PAUSE_CLOSED, PAUSE_MAIN, PAUSE_PARTY, PAUSE_SAVE, PAUSE_LEAVE, PAUSE_MESSAGE } PausePage;

uint32_t c3_field_ui_identity(PausePage page,const C3FieldStoryView *story);
void c3_field_ui_draw_to(C3BottomUi *ui,const C3GameSummary *summary,FieldPhase phase,PausePage page,
    unsigned selection,int yes,const char *message,const C3FieldStoryView *story,C3UiPager *pager);

/* The original field talk window on the top screen: winMsgDraw (menu 0x40,
 * item 0x66) and the field Yes/No window (native 0B, menu 0x12), drawn into
 * a C3_UI_RGBA8 layer laid over the top screen's central 320x240 (x 40..360).
 * That is the original 640x480 menu space at half scale, the scale of the
 * pack's font, so the messages' hard line breaks still fit. Only layer rows
 * C3_TOP_DIALOGUE_BAND_Y.. +C3_TOP_DIALOGUE_BAND_H are ever drawn. */
#define C3_TOP_DIALOGUE_X 40
#define C3_TOP_DIALOGUE_BAND_Y 100
#define C3_TOP_DIALOGUE_BAND_H 128
typedef struct {
    uint32_t page;  /* story page_serial + 1 that the typing belongs to */
    size_t offset;  /* pager offset of the typed sub-page */
    float typed;    /* characters printed: one per 1/60 s (fn_800FC7E0) */
    float bob;      /* frames of the next-page arrow's 50-frame bob */
    int complete;   /* the whole sub-page is printed (set by draw) */
    uint32_t drawn; /* key of the last draw */
} C3TopDialogue;
/* 1 while field dialogue belongs on the top screen (where
 * c3_field_ui_draw_to would draw the story message on the bottom). */
int c3_field_top_dialogue_active(FieldPhase phase,PausePage page,const C3FieldStoryView *story);
/* Restart typing on a new page or sub-page; advance typing and the arrow. */
void c3_top_dialogue_tick(C3TopDialogue *dialogue,const C3FieldStoryView *story,const C3UiPager *pager,float seconds);
/* What draw would show now; draw again when it differs from ->drawn. */
uint32_t c3_top_dialogue_key(const C3TopDialogue *dialogue,const C3FieldStoryView *story,const C3UiPager *pager);
/* Draw the window into a layer begun with C3_UI_RGBA8. Sets pager->next and
 * pager->more (four lines a page), dialogue->complete and ->drawn. */
void c3_top_dialogue_draw(C3BottomUi *layer,C3TopDialogue *dialogue,const C3FieldStoryView *story,C3UiPager *pager);
/* The printer drops A/B (and choice keys) pressed while a page is still
 * printing, as winMsgButton's presses reach only KeyWait/KeyEnd. Returns 1
 * when it dropped some. */
int c3_top_dialogue_filter(const C3TopDialogue *dialogue,uint16_t *pressed);
/* 1 when the field bottom screen is the idle P*DA hub (c3_ingame_draw_to
 * with idle set): the hero walks, an event runs without a message, or the
 * top window (top_window) shows the message. Else c3_field_ui_draw_to. */
int c3_field_bottom_hub(FieldPhase phase,PausePage page,const C3FieldStoryView *story,int top_window);
/* Pad bits a bottom-screen tap at (x,y) stands for while a message is open:
 * A to advance it; on a bottom-screen YES/NO box (no top window) UP as
 * needed and A to pick the tapped answer. A tap during a top-window choice
 * is nothing: D-pad, A and B answer it. 0 when no message is open. */
uint16_t c3_field_dialogue_touch(PausePage page,const C3FieldStoryView *story,int top_window,int x,int y);

void c3_battle_ui_draw_to(C3BottomUi *ui,const C3BattlePreview *battle,const C3BattlePreviewTables *tables,
    const C3BattlePreviewMenu *menu,const C3BattlePresentation *presentation,const char *error,C3UiPager *pager);
#endif
