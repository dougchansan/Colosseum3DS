#ifndef C3_PDA_PREVIEW_H
#define C3_PDA_PREVIEW_H
#include "stage_renderer.h"
#include "colosseum3ds/battle3d_index.h"
#include <stdbool.h>
typedef struct C3PdaPreview C3PdaPreview;
/* Caller must drain and close its renderer before open. Root is the models
 * directory (normally sdmc:/3ds/Colosseum3DS/pda/models). */
int c3_pda_preview_open(C3PdaPreview **out,const char *root,uint16_t species,
                      uint32_t pid,uint32_t ot,char *error,size_t capacity);
/* The same viewer over a battle model pack (boot/battle3d, root holds
 * index.c3n): the species' PKX pack with its idle entry 0 looping. The
 * index carries no shiny filter, so a battle pack keeps its normal colours. */
int c3_pda_preview_open_battle(C3PdaPreview **out,const char *root,uint16_t species,
                               char *error,size_t capacity);
/* The PDA pack when <pda_root>/<species>/preview.c3p exists, otherwise the
 * battle pack (when battle_root is set). */
int c3_pda_preview_open_any(C3PdaPreview **out,const char *pda_root,const char *battle_root,
                            uint16_t species,uint32_t pid,uint32_t ot,char *error,size_t capacity);
/* The looping clip a battle pack's idle entry 0 names (period: seconds to
 * wrap when the clip is not flagged looping, else 0). 1 when usable. */
int c3_pda_preview_battle_clip(const C3Battle3dModel *model,const C3Title *title,uint32_t *clip,float *period);
enum { C3_PDA_SOURCE_PDA=1, C3_PDA_SOURCE_BATTLE=2 };
unsigned c3_pda_preview_source(const C3PdaPreview *);
int c3_pda_preview_draw(C3PdaPreview *,float seconds,C3TitleRenderStats *,char *,size_t);
/* Normalized C-stick axes and elapsed seconds; bounded orbit pitch. */
void c3_pda_preview_control(C3PdaPreview *,float x,float y,float dt);
/* False retains ownership while the GPU is busy; retry after recovery. */
bool c3_pda_preview_close(C3PdaPreview **);
#endif
