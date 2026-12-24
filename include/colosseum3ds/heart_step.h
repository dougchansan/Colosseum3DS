#ifndef C3_HEART_STEP_H
#define C3_HEART_STEP_H

#include "colosseum3ds/game_state.h"
#include "colosseum3ds/pda.h"
#include <stdint.h>

/* The field step callback fn_801ED3B8 (field_exact_801ED3B8.c), registered
 * by fn_801ED388 through heroMoveAddStepCallback. heroMoveMain hands
 * proc1Step the distance the leader moved this frame (moveLeader: the 3D
 * distance between its positions before and after, PSVECDistance) unless
 * flag 0x8AE is set; proc1Step adds it to an accumulator and runs every
 * step callback once for each whole 7.0 units in it (0x8047D064).
 *
 * Each step:
 *  1. every valid party Pokemon whose Shadow data ID (+0xD8) is set, whose
 *     purify flag (fn_801EEC74) is clear and whose gauge (+0xDC) is not 0
 *     advances that ID's step counter (c3_game_state_shadow_steps); a
 *     counter already at 0x100 instead gets heart gauge filter 1 (walking,
 *     colosseum3ds/heart_gauge.h) and goes back to 0. A gauge therefore
 *     drops once every 0x101 steps;
 *  2. while flag 0xD0 is set, flag 0xD1 counts up to 10000;
 *  3. with the Day Care occupied: a Shadow Pokemon there does the same
 *     with filter 3 (Day Care); any other below level 100 gains one
 *     experience point (pokemonGrowBasisStatus: level from experience,
 *     stats at that level) and learns the first level-up move listed for
 *     its level (pokemonOboeWaza mode 1: a full move list shifts up and
 *     the move takes slot 4). The block's +2 halfword gets flag 0xD1's
 *     count; with flag 0xD0 clear the original stores an uninitialised
 *     register (r31, the caller's) there, and the port leaves it as it is.
 *
 * The tables come from the P*DA pack once per field scene. */

#define C3_HEART_STEP_UNITS 7.0f /* original world units per step */

typedef struct C3HeartTables {
    uint8_t nature[25][40]; /* PokemonSeikakuData rows (P*DA 17) */
    uint8_t rates[16];      /* PokemonSeikakuRateData {kake, waru} (P*DA 18/0) */
    int8_t filter[6];       /* PokemonDpFilterData values (P*DA 18/1) */
    unsigned nature_count, rate_count, filter_count;
    /* The Day Care Pokemon's own rows, read when the tables are loaded (its
     * species cannot change while it stays there): its species row (P*DA
     * 15), the experience table (P*DA 9, six growth groups of 101 u32) and
     * the base PP (P*DA 10 +1) of each of its 20 level-up moves. */
    uint16_t daycare_species; /* 0: no rows */
    uint8_t species_row[284];
    uint8_t growth[6 * 404];
    uint8_t learn_pp[20];
    uint8_t friend_row[9][3]; /* pokemonFriendFilterData (P*DA 18/2), signed */
    uint16_t soothe_bell;     /* the item whose held effect is 0x1B */
} C3HeartTables;

/* The tables from the P*DA pack, with the Day Care rows for the Pokemon
 * `state` holds there (state may be NULL). 0 when a needed table is missing. */
int c3_heart_tables_from_pda(C3HeartTables *tables, const C3PdaAssets *pda, const C3GameState *state);

/* heart gauge filter `filter` on a 0x138-byte record (does nothing for a
 * Pokemon that is not Shadow). Returns 1 when the gauge changed. */
int c3_heart_add_form(uint8_t record[0x138], const C3HeartTables *tables, unsigned filter);

/* proc1Step's accumulator. */
typedef struct C3HeartWalk { float accumulated; } C3HeartWalk;
/* Add `distance` original units; returns the steps (callbacks) it completes. */
unsigned c3_heart_walk(C3HeartWalk *walk, float distance);

typedef struct C3HeartStepReport {
    uint8_t counted;   /* party slots whose counter moved (bit per slot) */
    uint8_t dropped;   /* party slots whose gauge got filter 1 */
    uint8_t daycare;   /* bits: 1 counter moved, 2 gauge dropped, 4 experience,
                        * 8 a move learned, 16 skipped (no rows for its species) */
    uint16_t daycare_move;
} C3HeartStepReport;

/* One fn_801ED3B8 step on the game state (memory only). */
int c3_heart_step(C3GameState *state, const C3HeartTables *tables, C3HeartStepReport *report);

/* hero_move.c's own two step callbacks, which run before fn_801ED3B8. The
 * counters start at 0 when the game starts (fn_8013024C) and a change of
 * floor does not reset them. */
typedef struct C3WalkCounters { unsigned poison, friendship; } C3WalkCounters;
typedef struct C3WalkPoison {
    uint8_t hurt;    /* party slots that lost 1 HP */
    uint8_t fainted; /* those left with none */
    uint8_t living;  /* members with HP left, poisoned or not */
} C3WalkPoison;
/* cbPoison: every fourth step each member that is poisoned (conditions 3 and
 * 4) loses 1 HP; one that faints also loses friendship (filter 7). With
 * nobody left the party whites out (c3_field_story_poison). */
int c3_walk_poison(C3GameState *state, const C3HeartTables *tables, C3WalkCounters *walk, C3WalkPoison *out);
/* cbTsureFriend: every 0x100th step each member that has not fainted and is
 * no Egg gains friendship (filter 5), one time in two. */
int c3_walk_friendship(C3GameState *state, const C3HeartTables *tables, C3WalkCounters *walk);
/* fadeEffectHookFunction_Doku: how much of the glow (31, 8, 8), added to the
 * whole picture, shows `seconds` after the HP was lost; 0 once it is over. */
#define C3_WALK_POISON_GLOW 0.5f
#define C3_WALK_POISON_SOUND 0x54u
float c3_walk_poison_glow(float seconds);
/* The glow's clock one frame later; -1 once it is over. A frame counts for at
 * most a twentieth of a second: the sound and the lines are read from the card
 * just as it starts, and that wait would otherwise skip the whole glow. */
float c3_walk_poison_glow_next(float seconds, float delta);

#endif
