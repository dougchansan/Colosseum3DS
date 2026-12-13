#ifndef COLOSSEUM3DS_GAME_STATE_H
#define COLOSSEUM3DS_GAME_STATE_H

#include <stddef.h>
#include <stdint.h>

#define C3_GAME_NAME_MAX 7u
#define C3_GAME_ERROR_SIZE 192u
#define C3_GAME_PARTY_COUNT 6u

/* Owned original GC6E01 save bytes and prepared retail data. Initialize to
 * {0}; free before discarding. Functions return 1 on success, 0 on failure.
 * The original big-endian payload remains authoritative: imported fields
 * outside a requested change are preserved, including unknown fields. */
typedef struct C3GameState { void *impl; } C3GameState;

typedef struct C3GamePokemon {
    uint16_t species;
    uint8_t level;
    uint16_t hp, max_hp;
    uint32_t personality;
    uint32_t experience;
    uint16_t shadow_id;
} C3GamePokemon;

typedef struct C3GameSummary {
    char name[32],partner[32];
    uint32_t trainer_id, money, play_seconds, saved_count;
    uint32_t floor, previous_floor;
    uint8_t spawn;
    uint8_t sound_mono;       /* Original audio option: 0 stereo, 1 mono. */
    uint8_t rumble_disabled;  /* Original no-vibration option: 0 on, 1 off. */
    uint8_t party_count;
    uint8_t used_backup;
    uint8_t region, language; /* save body bytes 2-3: 1 Japan / 2 America / 3 Europe; 1 ja, 2 en, 3 de, 4 fr, 5 it, 6 es */
    C3GamePokemon party[C3_GAME_PARTY_COUNT];
} C3GameSummary;

void c3_game_state_free(C3GameState *state);

/* Decode a genuine raw card file/GCI. prepared_path may be NULL when only
 * inspecting, loading, or saving an existing file. Flag access requires the
 * prepared flag definitions. On failure an existing state is unchanged. */
int c3_game_state_decode(C3GameState *state, const void *image, size_t length,
                         const char *prepared_path,
                         char error[C3_GAME_ERROR_SIZE]);
int c3_game_state_load(C3GameState *state, const char *path,
                       const char *prepared_path,
                       char error[C3_GAME_ERROR_SIZE]);

/* Reproduce the original new-game initialization using privately prepared
 * retail tables, strings, and card artwork. NULL/empty name means WES.
 * Accepted custom names contain 1..7 printable ASCII characters and may not
 * consist entirely of spaces. seed supplies the original 32-bit RNG state.
 * This replaces only the in-memory state, and never writes a save file. */
int c3_game_state_new(C3GameState *state, const char *name, uint32_t seed,
                      const char *prepared_path,
                      char error[C3_GAME_ERROR_SIZE]);

int c3_game_state_summary(const C3GameState *state, C3GameSummary *summary);
/* A save's big-endian UTF-16 text (names, nicknames) for the ASCII font:
 * ASCII and fullwidth ASCII as is, accented Latin letters without accents,
 * kana as upper-case romaji, anything else '?'. Stops at `units` or a 0;
 * returns the length written to `out` (always terminated). */
size_t c3_game_text_ascii(const uint8_t *text, unsigned units, char *out, size_t capacity);
/* Reviewed native roster: ordinary Umbreon/Espeon use original growth bank 0.
 * Returns 0 for unsupported species/shadow records/levels, without guessing a
 * growth curve. At level 100 the valid range is zero (level cap). */
int c3_game_pokemon_experience(const C3GamePokemon *pokemon,uint32_t *progress,uint32_t *range);
typedef struct { uint16_t id,order; uint8_t read; } C3GameMail;
typedef struct { uint16_t species,raw; uint32_t trainer_id,personality; } C3GameMemo;
typedef struct { uint16_t id,quantity; } C3GameItem;
typedef struct { uint32_t id,value; } C3GameFlagChange;
typedef struct { uint16_t id,unlock_flag,level_flag; uint8_t level; } C3GameMailHint;
#define C3_GAME_MAIL_FLAG_MAX 40u
#define C3_GAME_MAIL_HINT_MAX 32u
typedef struct {
    uint16_t id,tone;
    unsigned flag_count,hint_count;
    C3GameFlagChange flags[C3_GAME_MAIL_FLAG_MAX];
    C3GameMailHint hints[C3_GAME_MAIL_HINT_MAX];
} C3GameMailRead;
int c3_game_state_mail_count(const C3GameState *state,unsigned *count);
int c3_game_state_mail(const C3GameState *state,unsigned index,C3GameMail *mail);
int c3_game_state_memo_count(const C3GameState *state,unsigned *count);
int c3_game_state_memo(const C3GameState *state,unsigned index,C3GameMemo *memo);
int c3_game_state_item(const C3GameState *state,unsigned pocket,unsigned slot,C3GameItem *item);
int c3_game_state_pokemon(const C3GameState *state,unsigned slot,uint8_t record[0x138]);
/* Battle writeback: replace party slot's record. The slot must already hold
 * the same species; level 1..100 and HP within the record's maximum. */
int c3_game_state_set_pokemon(C3GameState *state,unsigned slot,const uint8_t record[0x138]);
/* A received Pokemon (a snag): the first empty party slot gets `record`,
 * else the first free PC box entry gets `restored` (pcboxAddPokemon heals).
 * where: 0..5 party slot, 100 + box*30 + entry. Returns 0 when all are full. */
int c3_game_state_receive_pokemon(C3GameState *state,const uint8_t record[0x138],
                                  const uint8_t restored[0x138],unsigned *where);
int c3_game_state_box_pokemon(const C3GameState *state,unsigned box,unsigned slot,uint8_t record[0x138]);
/* Remove count of item id from bag pocket (0 normal, 1 key, 2 balls, 3 TMs,
 * 4 berries, 5 colognes); returns 0, changing nothing, when there are fewer. */
int c3_game_state_take_item(C3GameState *state,unsigned pocket,unsigned id,unsigned count);
/* Add count of item id to a pocket (its slot, else the first empty one). */
int c3_game_state_put_item(C3GameState *state,unsigned pocket,unsigned id,unsigned count);
/* A traded Pokemon replaces the occupied party slot it was traded from
 * (docs/link-play.md): any species, not an egg, level 1..100, HP within its
 * maximum. Memory only; the explicit Save writes it. */
int c3_game_state_trade_pokemon(C3GameState *state,unsigned slot,const uint8_t record[0x138]);
/* Native mail read transaction follows mailMain fn_801D228C; original flag
 * metadata comes from the admitted private PDA pack. No disk I/O. */
int c3_game_state_mail_read(C3GameState *state,const C3GameMailRead *action,int commit);
/* mailAddMailbox (mail.c) as mailMainSendByScrpt calls it: a mail not yet
 * in the mailbox is appended (at most 512) and marked unread. Returns 1 when
 * added, 0 when it was already received, -1 for an invalid ID or full box. */
int c3_game_state_mail_add(C3GameState *state,unsigned id);
/* memoDataSetMemoFlag(0): clear the new/seen bits (0xC000) of every Strategy
 * Memo entry; 1 when an entry was new (bit 0x8000), 0 when none, -1 on error. */
int c3_game_state_memo_mark_seen(C3GameState *state);
/* memoDataSet(0, record): a species not yet in the Strategy Memo is
 * appended as new (0x8000) with the record's trainer ID (+0x14) and
 * personality (+4). Returns 1 when added, 0 when already there, -1 on an
 * invalid record or a full memo (500). */
int c3_game_state_memo_add(C3GameState *state,const uint8_t record[0x138]);
/* Day Care occupancy (save status 0xB byte 0, body 0x8168; fn_801ED218). */
int c3_game_state_daycare_occupied(const C3GameState *state);
/* The Day Care record (status 0xB +8, body 0x8170) and the halfword at +2
 * that the step callback fn_801ED3B8 stores. Memory only. */
int c3_game_state_daycare_pokemon(const C3GameState *state,uint8_t record[0x138]);
int c3_game_state_set_daycare_pokemon(C3GameState *state,const uint8_t record[0x138]);
int c3_game_state_set_daycare_steps(C3GameState *state,uint16_t steps);
/* fn_801EE470 / fn_801EE4DC: a Shadow data ID's purification step counter,
 * save status 0xF (body 0x1B014) row runtimeSlot*0xC + 6, the runtime slot
 * being the Shadow table's +0xA (equal to the ID for every retail row).
 * IDs 1..0x60; any other reads 0 and is not written, as there. */
int c3_game_state_shadow_steps(const C3GameState *state,unsigned id,uint16_t *steps);
int c3_game_state_set_shadow_steps(C3GameState *state,unsigned id,uint16_t steps);
int c3_game_state_mail_preferences(C3GameState *state,int sort,int tone);
int c3_game_state_mail_settings(const C3GameState *state,unsigned *sort,unsigned *tone);
/* Inventory-only optimistic transaction. Region-wise conflicts reject stale
 * choices while preserving elapsed play time and all unrelated save bytes. */
int c3_game_state_inventory_commit(C3GameState *state,const uint8_t *before,const uint8_t *after,size_t bytes);
const uint8_t *c3_game_state_body(const C3GameState *state, size_t *length);

/* Retail resume semantics store a floor/previous-floor/spawn index, not an
 * arbitrary player position. Changing these fields does not run scripts. */
int c3_game_state_set_floor(C3GameState *state, uint32_t floor,
                            uint32_t previous_floor, uint8_t spawn);
/* gamedatasaveGetStatus(0,5/7/8): where the last card save (or the loaded
 * card) was made. c3_game_state_set_floor does not move it. Returns 0 when
 * no save point is known (a fresh New Game before its first save). */
int c3_game_state_save_point(const C3GameState *state, uint32_t *floor,
                             uint32_t *previous_floor, uint8_t *spawn);
/* The partner-present byte of the hero record (heroSetStatus selector 0x18,
 * hero +0xA98), written by script native 23 when the partner joins. */
int c3_game_state_set_partner(C3GameState *state, int present);
int c3_game_state_partner(const C3GameState *state);
/* The partner's name (hero +0xAC2, ten characters and a terminator).
 * Accepts 1..10 UTF-8 characters (GSchars, no controls). */
int c3_game_state_set_partner_name(C3GameState *state, const char *name);
/* PC boxes (pcbox.c; three boxes of thirty). box_pokemon copies a slot's
 * record (record may be NULL) and returns 1 when it holds a Pokemon.
 * box_store puts a record in the box's first empty slot (pcboxAddPokemon).
 * deposit moves a party member into a box (the party keeps at least one
 * and closes the gap); withdraw moves a box Pokemon into the first empty
 * party slot. Each returns the slot it filled, or -1 when it cannot. */
int c3_game_state_box_pokemon(const C3GameState *state, unsigned box, unsigned slot, uint8_t record[0x138]);
int c3_game_state_box_name(const C3GameState *state, unsigned box, char *out, size_t capacity);
int c3_game_state_box_used(const C3GameState *state, unsigned box);
int c3_game_state_box_store(C3GameState *state, unsigned box, const uint8_t record[0x138]);
int c3_game_state_box_deposit(C3GameState *state, unsigned party_slot, unsigned box);
int c3_game_state_box_withdraw(C3GameState *state, unsigned box, unsigned slot);
int c3_game_state_set_options(C3GameState *state, uint8_t sound_mono,
                              uint8_t rumble_disabled);
int c3_game_state_add_play_time(C3GameState *state, double seconds);
/* Hero money (hero +0xA84). Adds a signed amount; refuses a result below 0
 * or above 9,999,999 (the save's bound) and then changes nothing. */
int c3_game_state_add_money(C3GameState *state, int64_t delta);
/* Poke Coupons (heroBiosGet/SetPokecoupon, hero +0xA88) and the lifetime
 * coupon total (heroBiosGet/SetPokecouponAll, hero +0xA8C). Both setters
 * clamp the signed value to 0..9,999,999 (C3_GAME_COUPON_MAX).
 * get returns the coupons and, when total is not NULL, the lifetime total;
 * 0 without a state. set is heroSetStatus(0xD): the coupons alone.
 * add is scriptAddPokecoupon (field_range_801CA7EC.c): a delta >= 0 runs
 * heroAddPokecoupon (coupons and total both grow), a negative one
 * heroDecPokecoupon(-delta) (coupons only). It returns 1 and the new coupon
 * count in *coupons (when not NULL); 0 without a state. */
#define C3_GAME_COUPON_MAX 9999999u
uint32_t c3_game_state_coupons(const C3GameState *state, uint32_t *total);
int c3_game_state_set_coupons(C3GameState *state, int32_t value);
int c3_game_state_add_coupons(C3GameState *state, int32_t delta, uint32_t *coupons);

/* Source-defined packed flag access. Writes are clipped to the definition's
 * bit width, like the original value setter. Script/event dispatch remains
 * the caller's responsibility. Definition IDs and reserved types are checked. */
int c3_game_state_get_flag(const C3GameState *state, uint32_t id,
                           uint32_t *value);
int c3_game_state_set_flag(C3GameState *state, uint32_t id, uint32_t value);
/* The Premium pool (scriptAdd/Set/GetPremium, field_range_801CA7EC.c): a
 * 32-bit save flag the colosseum challenges' okanePool prizes collect in. */
#define C3_PREMIUM_FLAG 0xa9eu
/* One draw of the state's shared 16-bit game RNG (HSD_Rand). The context is
 * the C3GameState, so it can be handed to c3_field_story_set_random. */
uint16_t c3_game_state_random16(void *state);

/* Explicit user save: increment the original inner/outer save counters,
 * encode the full preserved payload, and retain the previous verified card
 * using the save service's recoverable .tmp/.bak protocol. Failed stores
 * leave the in-memory payload/counters unchanged. The parent directory must
 * already exist. Caller must serialize save operations. */
/* Explicit clear-save boundary: write a snapshot, retaining the live body,
 * counters, RNG and card image as movie.c fn_80035F64 restores its backup. */
int c3_game_state_save_snapshot(const C3GameState *state, const char *path,
                                 char error[C3_GAME_ERROR_SIZE]);

int c3_game_state_save(C3GameState *state, const char *path,
                       char error[C3_GAME_ERROR_SIZE]);

#endif
