#ifndef C3_INVENTORY_H
#define C3_INVENTORY_H
#include "colosseum3ds/pda.h"
typedef enum { C3_INVENTORY_USE, C3_INVENTORY_GIVE, C3_INVENTORY_TAKE, C3_INVENTORY_TOSS, C3_INVENTORY_REORDER } C3InventoryAction;
typedef enum { C3_INVENTORY_OK, C3_INVENTORY_NO_EFFECT, C3_INVENTORY_INVALID, C3_INVENTORY_FORBIDDEN, C3_INVENTORY_FULL, C3_INVENTORY_NEED_MOVE, C3_INVENTORY_NEED_REPLACEMENT, C3_INVENTORY_NEED_EVOLUTION, C3_INVENTORY_CONFLICT } C3InventoryCode;
typedef struct { C3InventoryAction action; unsigned pocket,slot,party,quantity,destination; int move,replacement,evolution; unsigned replacement_count; int replacements[20]; } C3InventoryRequest;
/* One ITEMUSE2POKEMON_LOG row (fn_80144574): what a medicine did. code is
 * the original log type (9 sleep, 0x0B/0x0C poison, 0x0E burn, 0x0F
 * freeze, 0x10 paralysis, 0x12/0x1D PP Up/Max, 0x13.. effort values,
 * 0x15 HP gained (x), 0x16 revived, 0x17 PP restored (x, move slot y). */
typedef struct { uint8_t code; int16_t x,y; } C3InventoryEffect;
/* Why a move was or was not learned (learn_status): the original's TM
 * outcomes, each with its own line (fn_80022834, fn_802600E4). The level-up
 * path (Rare Candy) also sets it, but only a TM's result reads it. */
enum { C3_LEARN_NONE, C3_LEARN_LEARNED, C3_LEARN_KNOWN, C3_LEARN_INCOMPATIBLE, C3_LEARN_DECLINED, C3_LEARN_SHADOW };
typedef struct { C3InventoryCode code; uint16_t item,choices[20]; unsigned choice_count,learning_index; uint16_t learned_move,evolved_species,forgotten_move; uint8_t learn_status,pokemon[312];
    unsigned effect_count; C3InventoryEffect effects[32];
    uint8_t calmed,opened; /* a cologne ended Hyper Mode; it reached the heart gauge */ } C3InventoryResult;
typedef struct { uint16_t id; uint8_t kind,important,param; uint32_t name,description,field_function; } C3InventoryItem;
unsigned c3_inventory_capacity(unsigned pocket);
/* The item and count in one bag slot; 0 for an empty or invalid slot. */
int c3_inventory_slot(const C3GameState *state,unsigned pocket,unsigned slot,unsigned *item,unsigned *count);
int c3_inventory_item(const C3PdaAssets *assets,unsigned id,C3InventoryItem *item);
/* Choices never change the save. Set move/replacement/evolution to -1 before
 * initial use. An OK result changes owned memory only; explicit Save persists. */
/* A gift from a field script (scriptGetItem): adds `count` of the item to
 * its pocket through the same slot rules as the menu. Returns 0 when all
 * were added, `count` when they do not fit (nothing is added) and -1 for an
 * unknown item or an invalid request. Owned memory only; Save persists. */
int c3_inventory_receive(C3GameState *state,const C3PdaAssets *assets,unsigned id,unsigned count);
/* Scripted removal, including key items: removes what is present and returns
 * the unmet count (0 on full success), or -1 for invalid requests. */
int c3_inventory_remove(C3GameState *state,const C3PdaAssets *assets,unsigned id,unsigned count);
/* pokemonAllKaihuku on every party member with a species: HP to maximum,
 * each valid move's PP to its maximum (base PP and PP Ups from the move
 * table) and the persistent condition record cleared when it holds one of
 * conditions 3..8. Returns the number of members restored, or -1. */
/* heroItemDecItemDataId: removes `count` of the item from its pocket.
 * Returns 0 when all were removed, the amount missing (nothing removed)
 * when the bag holds fewer, -1 for an unknown item. Owned memory only. */
int c3_inventory_take(C3GameState *state,const C3PdaAssets *assets,unsigned id,unsigned count);
/* D8 mode1: clear persistent poison/toxic conditions (IDs 3 and 4) only;
 * preserve HP, PP and all other conditions. Returns members cured or -1. */
int c3_inventory_clear_party_poison(C3GameState *state);
int c3_inventory_restore_party(C3GameState *state,const C3PdaAssets *assets);
/* fn_800216E8: the message a field medicine shows, from its effect log and
 * table lbl_80266C7C. The first effect in table order picks the line; a cure
 * joined by an effect of another group gives 0x4201 ("<name> became
 * healthy."); no listed effect gives 0x4261. *x receives the chosen
 * effect's value (control 0x2F, the HP restored for 0x420D). */
uint32_t c3_inventory_use_message(const C3InventoryResult *result,int *x);
/* pokemonGetFriendFormPokemonFriendFilterId's sum on a 0x138-byte record: the
 * change (signed bytes, by friendship below 100 / 200 / above), x1.5 with a
 * Soothe Bell, one more from a Luxury Ball, 0..255. A Shadow Pokemon keeps
 * its own at +0xE4, and only once its gauge is below 60%. `body` is the save
 * body (its gauge table). Returns 1 when the value changed. */
int c3_inventory_friendship(uint8_t *record,int soothe_bell,const uint8_t change[3],const uint8_t *body);
/* pokemonSetLevelBasisStatus on a 0x138-byte record: stats from the
 * species row (P*DA 15, 284 bytes), the nature row (17, 40 bytes) and the
 * nature rates (18/0, 16 bytes) at `level`, which is stored at +0x60; the
 * current HP follows the maximum's change. 0 for a bad level or row. */
int c3_inventory_recalculate_rows(uint8_t *record,const uint8_t *species_row,const uint8_t *nature_row,const uint8_t *rates,unsigned level);
C3InventoryCode c3_inventory_apply(C3GameState *state,const C3PdaAssets *assets,const C3InventoryRequest *request,C3InventoryResult *result);
#endif
