#ifndef C3_PDA_H
#define C3_PDA_H
#include "colosseum3ds/game_state.h"

typedef struct { const uint8_t *data; size_t size; uint32_t count; } C3PdaAssets;
typedef struct {
    uint16_t id,dex,height,weight;
    uint8_t types[2],abilities[2],growth,color;
    uint32_t name,category,description,seen_flag,caught_flag;
    uint16_t stats[6];
} C3PdaSpecies;
typedef struct {
    uint16_t id,species,level,slot,notified_flag,snag_flag,purified_flag,seen_flag,hint_flag,unlock_flag;
    uint8_t seen,snagged,purified,notified,hint;
    uint32_t hint_message,location;
} C3PdaSnag;
typedef struct { C3GameMailRead save; uint32_t script; } C3PdaMailAction;
int c3_pda_assets_open(C3PdaAssets *assets,const void *data,size_t size);
const uint8_t *c3_pda_entry(const C3PdaAssets *assets,unsigned kind,unsigned key,size_t *size);
int c3_pda_text(const C3PdaAssets *assets,uint32_t id,const char *hero,const char *partner,char *text,size_t capacity);
/* As c3_pda_text, with e-acute and gender signs kept as UTF-8 (story text box). */
int c3_pda_text_utf8(const C3PdaAssets *assets,uint32_t id,const char *hero,const char *partner,char *text,size_t capacity);
/* As c3_pda_text, also filling control 0x32 (a Pokemon's name) and 0x2F (a
 * number), as the item-use lines (0x4201..0x4216) need. */
int c3_pda_text_pokemon(const C3PdaAssets *assets,uint32_t id,const char *hero,const char *partner,const char *pokemon,const char *number,char *text,size_t capacity);
/* As c3_pda_text_pokemon, filling control 0x2D (an item's name) instead of
 * the number, as TAKE ITEM's lines (0x2B69..0x2B6B) need. */
int c3_pda_text_item(const C3PdaAssets *assets,uint32_t id,const char *hero,const char *partner,const char *pokemon,const char *item,char *text,size_t capacity);
/* As c3_pda_text_pokemon, filling control 0x39 (a move's name), as the
 * learn-move lines (0x423D..0x4248) need. */
int c3_pda_text_move(const C3PdaAssets *assets,uint32_t id,const char *hero,const char *partner,const char *pokemon,const char *move,char *text,size_t capacity);
int c3_pda_species(const C3PdaAssets *assets,unsigned id,C3PdaSpecies *species);
int c3_pda_snag(const C3PdaAssets *assets,const C3GameState *state,unsigned index,C3PdaSnag *snag);
int c3_pda_mail_action(const C3PdaAssets *assets,const C3GameState *state,unsigned id,C3PdaMailAction *action);
/* Read-only helpers for actual memo/party records. */
int c3_pda_memo_caught(const C3PdaAssets *assets,const C3GameState *state,unsigned species,int *caught);
int c3_pda_experience(const C3PdaAssets *assets,const uint8_t pokemon[312],uint32_t *progress,uint32_t *range);
/* A Shadow Pokemon's EXP bar: the record's EXP (+0x5C) plus the EXP banked
 * while Shadow (poolExp, +0xE0, status 0xC6: fight_range_80211A00 adds each
 * battle's gain at dark level 3+; _expRecover applies it with its level-ups
 * on purification), measured against the current level's span. A full bar
 * means purification will level it up. Returns 0 for a Pokemon that is not
 * Shadow. */
int c3_pda_shadow_experience(const C3PdaAssets *assets,const uint8_t pokemon[312],uint32_t *progress,uint32_t *range);
/* pokemonFaceKey (gs_range_80109C88): the menu face a party record shows, as
 * an index into the face table (common_rel data +0x44): the species' face
 * (PokemonData +0x10C, shiny +0x114), Unown's by form (kind 18 key 3,
 * lbl_8035B478) and 0x33D for an egg. 0 when there is none. Its 42x42 crop
 * (fn_8010B718; the shiny half for bit 7) is packed, halved, as kind 6
 * C3_PDA_FACE_IMAGE + key. */
#define C3_PDA_FACE_IMAGE 0x10000u
unsigned c3_pda_face_key(const C3PdaAssets *assets,const uint8_t pokemon[312]);
/* pokemonFaceKey for a Pokemon known only by species (an opponent's or a
 * link partner's): the plain face, Unown's form A. 0 when there is none. */
unsigned c3_pda_species_face_key(const C3PdaAssets *assets,unsigned species);
/* The packed face for a face key: RGBA8 rows of *width x *height (21x21),
 * NULL when the pack has none. */
const uint8_t *c3_pda_face(const C3PdaAssets *assets,unsigned key,unsigned *width,unsigned *height);
/* A Shadow Pokemon's heart gauge as the summary bar draws it
 * (pokemonToMenuPokemonStatusSubBar / pokemonToMenuPokemonStatus): range is
 * the full gauge (fn_801EEEB8: the save's Shadow runtime table, row
 * id*0x18 +0x4A6, in gauge units) and progress the gauge left (pokemonGetDp,
 * +0xDC / 100), both x100 here; state is darkState (1 Shadow, 2 in Hyper
 * Mode: the record's status entry holds 0x3E); level is the dark level
 * (shadow_moves.h). Returns 0 for a Pokemon that is not Shadow. */
typedef struct C3PdaHeart { uint32_t progress, range; uint8_t state, level; } C3PdaHeart;
int c3_pda_heart(const C3GameState *state,const uint8_t pokemon[312],C3PdaHeart *heart);
/* The move a party record's slot shows (Shadow Rush, "????" or its own). */
uint16_t c3_pda_shown_move(const C3GameState *state,const uint8_t pokemon[312],unsigned slot);
int c3_pda_snag_text(const C3PdaAssets *assets,const C3GameState *state,const C3PdaSnag *snag,char *text,size_t capacity);
uint16_t c3_pda_be16(const uint8_t *p);
uint32_t c3_pda_be32(const uint8_t *p);
#endif
