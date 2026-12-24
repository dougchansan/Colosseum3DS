#ifndef C3_BATTLE_GENERAL_H
#define C3_BATTLE_GENERAL_H

#include "colosseum3ds/battle_rng.h"
#include <stddef.h>
#include <stdint.h>

/* General story battle: any encounter in the private C3B2 pack
 * (tools/prepare_battle_encounters.py) against the hero's saved party.
 *
 * Scope, stated plainly: the encounter, trainer, party, move, species, type
 * chart and growth data are the original rows. The turn rules are a
 * documented Gen-3 style approximation (src/battle_general.c lists the move
 * effects it models), not the original battle scripts, which are being
 * lowered separately (feat/original-battle-turns). The hero's bag (balls
 * at Shadow Pokemon, medicine, PP and battle items) and a trainer's own items
 * are modelled; escape is not.
 * The result is fed back to the story (2 hero win, 3 hero loss) and the
 * party's HP, PP and experience and the prize money are written back. */

#define C3_GB_ERROR_SIZE 192u
#define C3_GB_PARTY 6u
#define C3_GB_POKEMON_SIZE 0x138u
#define C3_GB_EVENT_LIMIT 96u
#define C3_GB_NAME 16u
#define C3_GB_MAX_TURNS 999u

typedef struct C3BattlePack {
    uint8_t *bytes;
    size_t size;
    uint32_t encounters, moves, species, types, growth;
    uint32_t species_at, types_at, growth_at, entries_at, names_at;
    uint32_t shadow_at; /* version 2: the Shadow table (0x61 x 0x38-byte rows), else 0 */
    /* version 3: side-0 CPU trainers (encounters the hero watches, 525). */
    uint32_t side0_at, side0_count;
    /* version 3: trainer AI data rows (40 bytes) and AI value codes (s32). */
    uint32_t ai_at, ai_count, ai_value_at, ai_value_count;
    /* version 3: nature rows (40 bytes) and heart gauge filter values (s8). */
    uint32_t nature_at, nature_count, dp_filter_at, dp_filter_count;
    /* version 3, last and optional: how much each part (trainer record +6)
     * makes of each kind of move, 12 bytes a part (0x80 nothing). */
    uint32_t part_at, part_count;
    /* PokemonSeikakuRateData {kake, waru} rows (common REL 0x13E430), which
     * the pack does not carry: the caller supplies them from the P*DA pack
     * (entry 18/0) with c3_battle_pack_set_nature_rates after loading. With
     * none the heart gauge drops use 1/1. */
    uint8_t nature_rates[16];
    uint32_t nature_rate_count;
} C3BattlePack;

typedef struct C3BattleEncounterInfo {
    uint16_t id, reason, floor_data_id, battle_floor, trainer_id, trainer_kind;
    uint16_t prize_base;
    uint8_t kind, active_per_side, party_count, wipeout, shadow_count;
    uint16_t species[C3_GB_PARTY];
    uint8_t levels[C3_GB_PARTY];
    char trainer[C3_GB_NAME], title[C3_GB_NAME];
    /* fightEncountGetBgmSndDataId (0x8020DD80): the encounter's override,
     * else the battle floor's, else the opponent trainer kind's, else 1. */
    uint32_t bgm;
    uint32_t intro_wzx;      /* encounter row +20, else battle floor row +8 */
    uint32_t environment_sound; /* battle floor row +16 */
    /* The battle floor row's tikeiDataId (byte 0; fight_floor.c:2618, floor
     * status 0xF): the terrain that picks Secret Power's side effect and
     * the move Nature Power becomes (tikeiData 0x80363C00). */
    uint8_t terrain;
    /* FightKindData (encounter fightKind row): backSaveDataFlag (the hero
     * copy is written back to the save, fn_8020B... heroBiosCopy), useItem,
     * nigeru, getExp, getOkane, okanePool, doCriticalAttack and
     * darkpokemonHypermode. */
    uint8_t back_save, use_item, can_run, get_exp, get_money, money_pool, critical, hyper_mode;
    uint8_t soul_dew; /* the kind lets Soul Dew work (+0x10) */
    uint8_t friendship, friendship_entry; /* the hero's Pokemon change friendship
                       * (+0x0B); they gain some when it begins (+0x12) */
    uint8_t exp_bonus; /* EXP. Points x1.5 (+0x11): every trainer */
    /* Kind byte 0x13 (floor status 0x2F, fn_8020E2C0): with it set (every
     * story, colosseum and Mt. Battle kind) only the hero's Pokemon take
     * an item with Thief or Covet. */
    uint8_t hero_steals;
    /* Kind byte 7 (floor status 0x23): both sides out at once is a draw;
     * without it (every story kind) the hero has lost. */
    uint8_t draws;
    /* doHizukiAiFlag (kind +15, floor status 0x2B): the partner notices an
     * opposing Shadow Pokemon when it first comes out (fn_8022E6F0). */
    uint8_t partner_aura;
    /* Side 0 is a CPU trainer, not the hero (pack v3; encounter 525, Eagun
     * vs Skrub): both sides are chosen by the trainer AI, nothing is written
     * back, and the result is 2 when side 0 wins, 3 when side 1 does. */
    uint8_t cpu_side0, side0_party_count;
    char side0_trainer[C3_GB_NAME], side0_title[C3_GB_NAME];
} C3BattleEncounterInfo;

typedef enum {
    C3_GB_RUNNING = 1, C3_GB_WON, C3_GB_LOST, C3_GB_DRAW
} C3GeneralOutcome;

enum { C3_GB_NONE = 0, C3_GB_SLEEP, C3_GB_POISON, C3_GB_BURN, C3_GB_FREEZE,
       C3_GB_PARALYSIS, C3_GB_TOXIC };

typedef struct C3GeneralMon {
    uint16_t species, hp, max_hp, stats[6]; /* HP Atk Def SpA SpD Spe */
    uint16_t moves[4], friendship, held_item, base_exp;
    char item_name[C3_GB_NAME]; /* the held item's name (c3_battle_story_prepare_bag), empty when unknown */
    uint8_t pp[4], pp_max[4];
    uint8_t level, types[2], growth, status, status_turns, toxic_count;
    uint8_t confusion, flinch, protect, recharge, shadow, participated;
    uint8_t paid;    /* a fainted opponent whose EXP. Points were shared out */
    uint8_t foreign; /* caught by another trainer (c3_battle_story_prepare): EXP. Points x1.5 */
    int8_t stages[7]; /* Atk Def SpA SpD Spe Acc Eva */
    uint8_t ivs[6];
    uint16_t evs[6];
    uint8_t nature, party_slot;
    uint8_t ball;      /* catch ball item (PokemonBios +0x0F; opponents: Poke Ball 4) */
    uint32_t exp;
    uint16_t friend_pool; /* friendship a Shadow Pokemon stores up (+0xE4) */
    uint8_t grown;        /* levels gained this battle, already in level, stats and hp */
    uint16_t ev_gain[6]; /* effort earned this battle (species giveEffort, +0x90) */
    char name[C3_GB_NAME];
    /* Shadow Pokemon of the hero (PokemonBios +0xDC, status 0xC5: heart
     * gauge x100) and its Shadow row's full gauge x100 (status 0xC4).
     * hyper: joutai 0x3E (Hyper Mode); gauge_dropped: flag 0xD1 (the send-out
     * gauge drop is once per battle). */
    int32_t dp, dp_max;
    uint8_t hyper, gauge_dropped; /* gauge_dropped is flag 0xD1 for either side: the
                                   * opponent's Shadow appearance check ran too */
    /* pokemonGetTokuseiDataId: species row +0x32[flag] (the flag is 0 when the
     * species has one ability); trainer records give the flag at +0, party
     * records at +0xCC. key_player / part: trainer record +5 / +6
     * (fightTrainerPokemonData KeyPlayerFlag, PartDataId), 0 for the hero's. */
    uint8_t ability, key_player, part;
    /* A Shadow Pokemon's slots (include/colosseum3ds/shadow_moves.h):
     * moves/pp/pp_max above are what the battle, its menu and the AI see
     * (Shadow Rush, "????" or the Pokemon's own move); own_* are the
     * record's own moves (pokemonBiosGetPokemonWazaPtr mode 0), which the
     * writeback and the snag record store. trainer: fightTrainerPokemonDataId
     * is set (a trainer's Pokemon: only slot 0 is Shadow Rush). hidden: bit
     * per slot showing a stand-in. The shown slots follow the heart gauge
     * during the battle (a drop that opens a move shows it at once).
     * mimicked: bit per slot whose move Mimic changed (joutai 0x31) until the
     * Pokemon leaves the field; own_* keep the slot itself meanwhile. */
    uint16_t own_moves[4];
    uint8_t own_pp[4], own_pp_max[4], trainer, hidden, mimicked;
    /* A two-turn move (#102): charge is its slot + 1 from the charge turn
     * until the attack turn, which runs without a command at charge_target
     * (a battle position); vanish is the hidden state while it charges, as
     * the original's Pokemon status 0x1F (1: in the air, Fly / Bounce), 0x20
     * (2: underground, Dig) and 0x21 (3: underwater, Dive). */
    uint8_t charge, charge_target, vanish;
    /* Flash Fire's boost (#107; the original's status 0x3A): set when the
     * Pokemon takes in a Fire move, until it faints or is switched out. */
    uint8_t flash_fire;
    /* Status moves (#120), each cleared when the Pokemon leaves the field
     * (fn_80232D28): trapped_by is the battle position + 1 of the Pokemon
     * whose Mean Look / Block / Spider Web holds it (joutai 0x16; it ends
     * when that Pokemon leaves), focus_energy joutai 0x0F (+2 critical
     * stages), curled 0x1A (Defense Curl), minimized 0x23, identified 0x19
     * (Foresight / Odor Sleuth: evasion ignored, Normal and Fighting moves
     * hit a Ghost). */
    uint8_t trapped_by, focus_energy, curled, minimized, identified;
    /* Mud Sport (joutai 0x38) and Water Sport (0x39), on until the user
     * leaves the field; charged: Charge's count (0x24), 2 when used, less 1
     * at each turn's end (#120). */
    uint8_t mud_sport, water_sport, charged;
    /* Bide: its slot + 1 while it stores energy (joutai 0x0C / 0x22), the
     * turns stored, the damage taken (status 0xF5) and the last hitter's
     * position + 1 (0xF6). bond: Destiny Bond (0x15), until the user next
     * acts. rage: Rage (0x13), while Rage stays the chosen move (#120).
     * grudge: Grudge (0x28), which starts and ends as bond does. */
    uint8_t bide, bide_count, bide_by, bond, rage, grudge;
    uint16_t bide_damage;
    /* Mirror Move: the last copyable move (row byte 10) that hit it, by
     * anyone (status 0xF7), and by the foe at each position (0x122); the
     * move a lock holds when another move called it (0xF8), else 0.
     * rooted: Ingrain (joutai 0x25) (#120). */
    uint16_t mirror_move, mirror_from[2], called_move;
    uint8_t rooted;
    /* Conversion 2: the last move that landed on it since its own last action
     * (status 0xF3: the one carried out, a called one as itself), 0 none,
     * 0xFFFF when the last one aimed at it did not; that hit's type (0xF4)
     * and its user's battle position + 1 (0xF2). */
    uint16_t landed_move;
    uint8_t landed_type, landed_by;
    /* cursed: a Ghost's Curse (joutai 0x18). knocked_off: Knock Off (joutai
     * 0x3D of the fight record) switched its item off for the whole battle,
     * on the bench too; held_item stays, and the Pokemon has it afterwards. */
    uint8_t cursed, knocked_off;
    /* Choice Band (joutai 0x36): the move it holds its holder to. */
    uint16_t choice_move;
    /* loafing: Truant's off turn (status 0xF9). Set as a Pokemon with Truant
     * is sent out, not at the battle's start, and turned over at each turn's
     * end while its ability is Truant. */
    uint8_t loafing;
    /* entrance: what is still to come of its appearance, 1 Intimidate (joutai
     * 0x3B), 2 Trace (0x3C); a Trace without a foe waits. */
    uint8_t entrance;
    /* shielded: Protect, Detect and Endure that worked in a row (status
     * 0xFC), 3 at most. Other moves leave it for the next of them to clear. */
    uint8_t shielded;
    /* carried: as last_move (which is the move it chose, status 0xF0), but
     * the one that move called where it called one (0xF1); a snatched or
     * bounced one for whoever took it. */
    uint16_t carried;
    /* picked: the move it chose for its last action (status 0xEF), also when
     * something stopped it before the move: what Sketch takes. 0 none yet,
     * 0xFFFF after Mimic and Sketch. sketched: bit per slot whose own_moves
     * entry Sketch wrote; it stays the Pokemon's, in the save too. */
    uint16_t picked;
    uint8_t sketched;
    /* perish: Perish Song's count (joutai 0x1E), 4 when it starts, 0 none.
     * own_ability: 1 + the Pokemon's own ability while Role Play's copy
     * stands in `ability`; it comes back when the Pokemon leaves.
     * retyped: Camouflage changed `types`; own_types come back then too. */
    uint8_t perish, own_ability, own_types[2], retyped;
    /* Snatch (joutai 0x33) until the turn's end: 0 no, else its place among
     * those waiting, 1 for who used it first. */
    uint8_t snatch;
    /* Stockpile (joutai 0x2D): 0..3 stored, until Spit Up, Swallow or the
     * Pokemon leaves the field. */
    uint8_t stockpile;
    /* Lock-On, Mind Reader (joutai 0x1D, on the target): battle position + 1
     * of the one aiming, and the turn ends left (2 when used). */
    uint8_t locked_by, locked_turns;
    /* Imprison (joutai 0x27): while its holder is out, no foe may use a
     * move the holder knows. */
    uint8_t imprison;
    /* Magic Coat (joutai 0x37): sends the next move of its kind back, until
     * the turn's end. */
    uint8_t coat;
    /* Round 75 (#120), all but gender cleared when the Pokemon leaves the
     * field. last_move: the move it last used (0 none yet, 0xFFFF when its
     * last action was stopped before the move, as Ruby / Sapphire's
     * MOVEEND); Disable (disabled_move for disable_turns, 3..5), Encore
     * (encore_move in encore_slot for encore_turns, 3..6), seeded_by
     * (Leech Seed: the planter's battle position + 1, which the drain
     * heals), love (Attract: the position + 1 it loves, cleared when that
     * Pokemon leaves), tormented, taunt (turns left, 2), yawn (turns to
     * sleep, 2), helping (Helping Hand this turn: damage x1.5). gender: 0
     * male, 1 female, 2 none (pokemonGetSex). */
    uint16_t last_move, disabled_move, encore_move;
    uint8_t disable_turns, encore_slot, encore_turns, seeded_by, love, tormented, taunt, yawn, helping, gender;
    /* The last physical / special hit taken this turn (Counter, Mirror
     * Coat): HP lost and the hitter's battle position + 1; cleared each
     * turn and on leaving the field. */
    uint16_t hit_physical, hit_special;
    uint8_t hit_physical_by, hit_special_by;
    /* A binding move on this Pokemon (Bind, Wrap, Fire Spin, Clamp,
     * Whirlpool, Sand Tomb): the binder's battle position + 1, the move,
     * the turns of damage (2..5) and those dealt. fresh: 2 when sent out,
     * less 1 at the battle's start and each turn's end (Fake Out needs it). */
    uint16_t bound_move;
    uint8_t bound_by, bound_turns, bound_count, fresh;
    /* Thrash, Petal Dance, Outrage (joutai 0x22 and 0x0D): rampage is the
     * locked slot + 1, run with no command and no PP; rampage_turns the
     * uses (2..3) while 0x0D lasts, rampage_count those ended. */
    uint8_t rampage, rampage_turns, rampage_count;
    /* Rollout / Ice Ball's hits in a row (joutai 0x2F, at most 5) and its
     * stored target; Fury Cutter's (0x2E, at most 5). */
    uint8_t rollout, lock_target, fury;
    /* Uproar (joutai 0x0B): its 2..5 uses, the turn ends counted, and a
     * turn it could not act (it calms down at the turn's end). */
    uint8_t uproar, uproar_count, uproar_stop;
} C3GeneralMon;

typedef struct C3GeneralCommand {
    uint8_t kind;   /* 0 move, 1 switch, 2 throw a ball (snag), 3 call (the hero's own Pokemon),
                     * 4 use a bag item (C3GeneralBagItem) */
    uint8_t slot;   /* move slot 0..3, 4 = Struggle; party index to switch in; ball item 1..12;
                     * or the bag entry */
    uint8_t target; /* battle position 0..3 (side*2 + active index); kind 4: the hero's party
                     * index, plus 16 x the move slot for a move-selective item (Ether) */
} C3GeneralCommand;

/* A turn under way: the commands, the acting order, who has acted, the
 * order index reached and the positions switched in; then where its end has
 * got to: stage 0 the actions, 1 Future Sight, 2 Perish Song, with the
 * step inside it and the order of the end's effects. */
typedef struct C3GeneralTurnRun {
    C3GeneralCommand cmd[4];
    uint8_t order[4], acted[4], next, came_in;
    uint8_t stage, step, ending[4];
} C3GeneralTurnRun;

/* ---- the bag (fight_menu.c _fightMenuFightTrainerGcHeroOpenMenuSubItem) --
 * The hero's Items and Berries pockets as the battle began; balls stay in
 * balls[] (the Snag Machine). use is the item row's battleUseFunc
 * (ItemDataBios +0x20), param its itemEffectParam row (16 bytes,
 * itemParamGet*), filled by c3_battle_story_prepare_bag. count drops and
 * used rises when the item is used: the hero's at the turn's start, before
 * a trainer chooses, a trainer's when its action runs. */
#define C3_GB_BAG 66u
#define C3_GB_TRAINER_BAG 8u
enum {
    C3_GB_USE_NONE,     /* 0: no battle use (the Items pocket offers only CANCEL) */
    C3_GB_USE_MEDICINE, /* fn_80023B9C: one party Pokemon (HP, status, Revive) */
    C3_GB_USE_PP,       /* fn_80023968: one party Pokemon, a move when PP-selective */
    C3_GB_USE_BATTLE,   /* fn_8002217C: the Pokemon choosing (X items, Dire Hit, Guard Spec) */
    C3_GB_USE_REFUSED   /* fn_80023DA8 (message 0x44C6) and the Enigma Berry: not usable here */
};
typedef struct C3GeneralBagItem {
    uint16_t item, count, used;
    uint8_t pocket;     /* save pocket: 0 Items, 4 Berries */
    uint8_t use;        /* C3_GB_USE_* */
    uint8_t param[16];
    char name[C3_GB_NAME];
} C3GeneralBagItem;
/* Why an item can't be used (c3_general_battle_item_check), with the
 * original message each stands for. */
typedef enum {
    C3_GB_ITEM_OK,
    C3_GB_ITEM_NOT_NOW,    /* floor status 0x20 (FightKindData useItem) clear: fight message 0x75F5 */
    C3_GB_ITEM_CANT_USE,   /* no battle use */
    C3_GB_ITEM_HYPER,      /* the Pokemon is in Hyper Mode: P*DA message 0x424D */
    C3_GB_ITEM_NO_EFFECT,  /* message 0x4261 */
    C3_GB_ITEM_NONE_LEFT,  /* every one left is already chosen this turn */
    C3_GB_ITEM_NEED_MOVE,  /* a PP-selective item without a valid move slot */
    C3_GB_ITEM_INVALID
} C3GeneralItemCheck;

typedef enum {
    C3_GB_EVENT_MESSAGE = 1, C3_GB_EVENT_MOVE, C3_GB_EVENT_HP, C3_GB_EVENT_FAINT,
    C3_GB_EVENT_SWITCH, C3_GB_EVENT_OUTCOME
} C3GeneralEventKind;

/* fightOutPokemonCreateSequence (0x80207C6C): Castform's model by weather. */
enum { C3_GB_CASTFORM = 385, C3_GB_CASTFORM_RAIN = 414, C3_GB_CASTFORM_SUN = 415, C3_GB_CASTFORM_HAIL = 416 };

typedef struct C3GeneralEvent {
    uint8_t kind, actor, target;
    uint16_t move;
    uint16_t hp[4], max_hp[4]; /* per battle position after the event */
    uint8_t mon[4];     /* party index at each battle position after the event (255: none) */
    uint16_t species;  /* the Pokemon at `actor` when logged (0: none) */
    int8_t stat, stat_delta; /* a stage change: stat 0..6 and delta; stat -1 otherwise */
    uint8_t status;     /* a new status condition (C3_GB_SLEEP..), 0 otherwise */
    uint8_t ball;       /* the ball of the Pokemon at `actor` (item id, 0 none) */
    uint8_t hyper;      /* the Pokemon at `actor` went into Hyper Mode here */
    /* An HP event's loss (C3_GB_EVENT_HP from damage; 0 for healing). Its
     * text is empty: the original drains the HP bar with no message, so the
     * message before it stays up. */
    uint16_t damage;
    /* The opposing Shadow Pokemon's appearance (fn_8022E6F0 mode 0):
     * special: a battle special played on `actor` (fightOutPokemonDarkPokemonEffect:
     * 0x3A, 0xD9 in encounter 0x11); cutin: the partner's cut-in (model 0x32
     * playing special 0xA0 in the hero trainer's place) comes first;
     * waza_effect: a move whose attack sequence `actor` plays
     * (fightOutPokemonWazaEffect, encounter 0x11's tutorial); hold: the
     * partner's page stays up until the player presses A (its fight window
     * closes only after the aura), it never times out. */
    uint16_t special, waza_effect;
    uint8_t cutin, hold;
    /* trainer: `special` plays on a trainer instead (1 the hero, 2 the
     * opponent), as when a Pokemon in Hyper Mode attacks one. recall: a
     * SWITCH event that only takes the Pokemon back, whatever follows. */
    uint8_t trainer, recall;
    /* The move's animation plays with this event (attackanimation, fn_80226FD4:
     * only a move that works): play_move, by position play_by - 1 (0: none)
     * at position play_at. A move that misses, fails or is blocked has only
     * its texts. On a MOVE event `special` is played instead (a Curse on its
     * own user). */
    uint8_t play_by, play_at;
    uint16_t play_move;
    /* The target's half of a move's animation (its kind-2 sequence,
     * fightWazaWzxTypeFuncNormal) plays before this event: part_move, at
     * position part_at, from position part_by - 1 (0: none). Every target and
     * every strike has its own. play_charge: play_move's charge form (kind 3,
     * fightWazaWzxTypeFuncTame) in place of its attack. */
    uint8_t part_by, part_at, play_charge;
    /* A bit per position whose Pokemon is out of sight (Fly, Dig, Dive,
     * Bounce). A strike's own naming event keeps its user's: one that comes to
     * nothing shows it again only once that is told (moveend case 11). */
    uint8_t hidden;
    /* Told while the target's half plays on (the critical, effectiveness and
     * "Hit n time(s)!" lines); all else waits for its end (script op 0A 06). */
    uint8_t beside;
    uint16_t part_move;
    /* Castform at `actor` looks like this from here on: its species, or one
     * of its weather forms (C3_GB_CASTFORM_*, PKX rows past the species). */
    uint16_t form;
    uint8_t level[4];   /* per battle position after the event */
    /* A level gained (script 0x80378724). grew: the stat window, 1 what each
     * stat gained and 2 what it is now, in stats (HP Atk Def SpA SpD Spe).
     * learn: here the player is asked about C3GeneralBattle.learn[learn - 1].
     * These stay up until answered (hold). sound: a jingle over the paused
     * music, played to its end with the last line still up (hold). */
    uint8_t grew, learn;
    uint16_t stats[6], sound;
    char text[96];
} C3GeneralEvent;

/* A move a level brought to the hero's Pokemon `mon` (its party index).
 * With four moves known the player is asked: c3_general_battle_learn. */
enum { C3_GB_LEARN_ASK = 0, C3_GB_LEARN_DONE, C3_GB_LEARN_REFUSED, C3_GB_LEARNS = 24 };
typedef struct C3GeneralLearn {
    uint8_t mon, state, slot;
    uint16_t move, forgot; /* forgot: the move it replaced, 0 for a free slot */
} C3GeneralLearn;

typedef struct C3GeneralBattle {
    uint32_t magic, encounter, turn;
    C3GeneralOutcome outcome;
    C3BattleRng rng;
    C3BattleEncounterInfo info;
    uint8_t active_count, party_count[2];
    uint8_t active[2][2];          /* party index per position, 255 = empty */
    uint8_t screens[2][2];         /* Reflect, Light Screen turns per side */
    /* Safeguard (side joutai 0x4B) and Mist (0x4C) turns per side (#120). */
    uint8_t safeguard[2], mist[2];
    /* Spikes laid on each side's ground (side joutai 0x4A), 0..3 layers. */
    uint8_t spikes[2];
    /* Follow Me (side joutai 0x4D): the position + 1 the side's last user of
     * it stood at, until the turn's end. */
    uint8_t follow[2];
    /* What waits at a battle position, whoever stands there by then (#120).
     * Wish (joutai 0x35): 2, then 1; wish_by is the wisher's party index on
     * that side, for its name. Future Sight and Doom Desire (0x34) by the
     * position they will strike: 3 down to 1, the user's position, the move
     * and the damage worked out at its use, before the random factor. */
    uint8_t wish[4], wish_by[4];
    uint8_t future[4], future_by[4];
    uint16_t future_move[4];
    uint32_t future_damage[4];
    /* Weather (#102; fightFloorGetNowTenkouDataId): 0 none, 1 sun, 2 rain,
     * 3 sandstorm, 4 hail. weather_turns counts down from 5 for a move's
     * weather; weather_permanent marks an ability's (Drizzle, Sand Stream,
     * Drought), which never ends by itself. */
    uint8_t weather, weather_turns, weather_permanent;
    /* Scratch within one move: the poison, burn or paralysis just inflicted,
     * for Synchronize (#107). Every move clears it first, so it is not part
     * of c3_general_battle_hash. */
    uint8_t sync_status;
    /* Scratch within one turn: a bit per position a Pokemon was dragged
     * into by Roar / Whirlwind (#120), for Speed Boost's first-turn rule.
     * Every turn clears it first; not part of the hash. */
    uint8_t dragged;
    /* Scratch within one Pursuit hit on a switching Pokemon (fightWaza
     * 0x2C = 2 from sub 0x80378902): damage x2. Always 0 otherwise; not
     * part of the hash. */
    uint8_t pursuing;
    /* What the Pokemon at each position has done to the foe at each place
     * (status 0x122, FightOutPokemonEnemy): the foe's HP when they met and
     * the HP it took from it since. The trainer's words when it is called
     * back go by it; no rule does, so it is not part of the hash. */
    struct { uint16_t hp, damage; uint8_t met; } faced[4][2];
    C3GeneralMon party[2][C3_GB_PARTY];
    uint8_t player_order[C3_GB_PARTY];
    /* Link battles (src/link_battle.c, docs/link-play.md): both sides are
     * players. viewer is the side this console shows as its own; it only
     * changes message text ("Foe", "Go!"), never the state, so it is left
     * out of c3_general_battle_hash. owner_split (multi battles): each
     * active slot sends out only the Pokemon its own player brought. */
    uint8_t link, viewer, owner_split;
    uint8_t owner[2][C3_GB_PARTY];
    char side_name[2][C3_GB_NAME];
    /* Snagging (the Snag Machine): with snag set, the hero may throw a ball
     * from balls[] (bag counts by ball item 1..12) at a Shadow Pokemon of
     * the opposing trainer. caught[] holds, per opponent party index, the
     * ball that snagged it (0: not snagged), caught_hp[] its HP at the
     * throw (heroCatchPokemon copies the PokemonBios before fn_80213A78
     * sets the battle Pokemon's HP, status 0x83, to 0). Never used in link
     * battles. */
    uint8_t snag;
    uint16_t balls[13], balls_used[13];
    uint8_t caught[C3_GB_PARTY];
    uint16_t caught_hp[C3_GB_PARTY];
    /* The bag's Items and Berries pockets (C3GeneralBagItem). */
    uint8_t bag_count;
    C3GeneralBagItem bag[C3_GB_BAG];
    /* A computer-run trainer's items (its row +0x14, up to eight, the same
     * ones together: heroItemAddItemDataId), filled in by
     * c3_battle_story_prepare_bag; without that it never uses one. */
    C3GeneralBagItem trainer_bag[2][C3_GB_TRAINER_BAG];
    /* Floor status 0x5B: the turn's shared Quick Claw roll, drawn at the
     * start of the battle and again at the end of every turn. */
    uint16_t quick_claw_roll;
    /* The hero trainer's OkaneBai (fightTrainer status 0x48, the prize
     * multiplier): 1 at fightTrainerInit, 2 once a hero Pokemon holding the
     * Amulet Coin (item 189, soubi data 0x20) comes out (fn_8022D084). */
    uint8_t okane_bai;
    /* The partner (Rui) for fight text control 0x2C (c3_battle_story_prepare;
     * empty: "Rui") and flag 0x9A0 (the story has named Shadow Pokemon:
     * message 0x770A instead of 0x7717). */
    char partner_name[C3_GB_NAME];
    uint8_t shadow_named;
    /* The forced replacement (c3_general_battle_replace). choose_replace:
     * the hero picks each fainted Pokemon's replacement from the party (the
     * 3DS scenes set it); clear, the first healthy reserve goes, as the
     * original's timeout pick does (host runners, probes; link battles and
     * a side-0 CPU trainer always). replace_pending: the hero positions (bit
     * 0/1) waiting for that choice; no other command is taken meanwhile. */
    uint8_t choose_replace, replace_pending;
    /* Floor status 0x59 while a turn's moves run: the positions in the order
     * their actions were sorted at its start, for Lightning Rod. Every turn
     * sets it first; not in the hash. */
    uint8_t acting[4];
    /* Baton Pass (#120) by the hero while choose_replace is set: the turn
     * stops at the move with its position in replace_pending, passing set
     * and the rest of the turn in run; c3_general_battle_replace makes the
     * pass and plays that rest. A faint stops it the same way, with passing
     * 2 (round 116), and one in Hyper Mode that went back to its ball with
     * passing 3. Never in link battles; not in the hash. */
    uint8_t passing;
    /* The move the last action was made with (waza status 0x28): the one
     * chosen, an Encore's or Hyper Mode's own. Not in the hash. */
    uint16_t made;
    C3GeneralTurnRun run;
    /* The battle positions as they stood before this log's first event
     * (same shape as C3GeneralEvent hp/max_hp/mon): what the HUD keeps
     * showing once a turn is committed until its first event plays. */
    uint16_t log_start_hp[4], log_start_max_hp[4];
    uint8_t log_start_mon[4], log_start_level[4];
    C3GeneralLearn learn[C3_GB_LEARNS]; /* this battle's, in order */
    uint8_t learn_count;
    uint32_t event_count;
    C3GeneralEvent events[C3_GB_EVENT_LIMIT];
} C3GeneralBattle;

typedef struct C3GeneralRewards {
    uint32_t result_code; /* fightFloorSetFightResultId: 2 hero won, 3 lost */
    uint32_t prize;       /* added on a win */
    /* okanePool kinds (the colosseum challenges): the prize opcode's x4
     * amount, for scriptAddPremium (flag 0A9E) instead of money. */
    uint32_t premium;
    uint32_t exp[C3_GB_PARTY];
    uint8_t levels_gained[C3_GB_PARTY];
    int wipeout;          /* a loss with the encounter's zenmetu flag set */
    int written;          /* the party was written back (backSaveDataFlag) */
    /* Level-up moves (species getWaza) learned (into a free slot, or over
     * the move the forget prompt chose: forgot[] holds it, 0 for a free
     * slot), and those not learned (no prompt bound, or the player gave up). */
    uint16_t learned[C3_GB_PARTY][4], skipped[C3_GB_PARTY][4], forgot[C3_GB_PARTY][4];
    uint8_t learned_count[C3_GB_PARTY], skipped_count[C3_GB_PARTY];
    /* Snagged Shadow Pokemon (opponent party index) and the balls thrown. */
    uint8_t caught_count, caught[C3_GB_PARTY];
    uint16_t balls_used[13];
    unsigned stored[C3_GB_PARTY]; /* per caught: party slot 0..5, or 100 + box*30 + entry */
} C3GeneralRewards;

int c3_battle_pack_decode(C3BattlePack *pack, const void *bytes, size_t size, char *error);
int c3_battle_pack_load(C3BattlePack *pack, const char *path, char *error);
void c3_battle_pack_free(C3BattlePack *pack);
/* The nature rate rows ({kake, waru} pairs, at most 8); 0 for a bad size. */
int c3_battle_pack_set_nature_rates(C3BattlePack *pack, const uint8_t *rates, size_t bytes);
int c3_battle_pack_info(const C3BattlePack *pack, uint32_t encounter, C3BattleEncounterInfo *info);
const char *c3_battle_pack_reason(unsigned reason);
int c3_battle_pack_move_name(const C3BattlePack *pack, uint16_t move, char name[C3_GB_NAME]);
/* Original move row fields; range 4/6 hit several, 5/7 the user's side. */
typedef struct C3GeneralMoveInfo {
    int16_t power; int8_t priority;
    uint8_t pp, type, range, accuracy;
    uint16_t effect;
} C3GeneralMoveInfo;
int c3_battle_pack_move(const C3BattlePack *pack, uint16_t move, C3GeneralMoveInfo *info);
/* The species' cry: its voice sound request (species row +14), 0 none. */
uint16_t c3_battle_pack_species_voice(const C3BattlePack *pack, uint16_t species);

/* Shadow table row (common_rel 0x1439D8, pack version 2): catch rate (+0),
 * species (+2), level (+8 is fn_801EEF08's field08, the heart gauge the
 * save's runtime table starts from) and the snag flag (+0x12). Returns 0
 * for a version-1 pack or an id outside 1..0x60. */
typedef struct C3ShadowInfo {
    uint8_t catch_rate;
    uint16_t species, gauge, snag_flag;
} C3ShadowInfo;
int c3_battle_pack_shadow(const C3BattlePack *pack, unsigned id, C3ShadowInfo *info);
/* The ball item's name (1..12), "" otherwise. */
const char *c3_general_ball_name(unsigned ball);
/* pokemonGetDarkPokemonLevel: 0 (gauge full) .. 6 (empty), 7 not Shadow. */
unsigned c3_general_dark_level(const C3GeneralMon *mon);
/* Re-derive a Pokemon's shown slots from own_moves and its heart gauge
 * (shadow_moves.h). The battle calls it when a Pokemon is built and after
 * every gauge change; a caller that edits dp/shadow/own_* calls it too. */
void c3_general_shadow_moves(C3GeneralMon *mon);
/* Whether the hero may Call the Pokemon at `position` (always for the
 * hero's own side outside link battles; it snaps a Shadow Pokemon out of
 * Hyper Mode or wakes a sleeper). */
int c3_general_battle_can_call(const C3GeneralBattle *battle, unsigned position);
/* fn_8022E6F0 mode 0 for the opponent's opening Pokemon (turn 0 only; once
 * per Pokemon): the partner notices a Shadow Pokemon (src/battle_general.c).
 * c3_battle_story_prepare calls it after naming the partner; later
 * send-outs run the check themselves. */
void c3_general_battle_appear_checks(C3GeneralBattle *battle);
/* Whether the hero at `position` may throw `ball` at `target` now. */
int c3_general_battle_can_snag(const C3GeneralBattle *battle, const C3BattlePack *pack,
                               unsigned position, unsigned ball, unsigned target);
/* The PokemonBios the hero receives for snagged opponent `index`: the
 * battle Pokemon's species, level, moves/PP, IVs, effort, held item, HP at
 * the throw and condition, catch metadata from owner, nickname = species name, and the
 * Shadow state pokemonSetDarkPokemonStatus writes (data ID +0xD8, heart
 * gauge +0xDC = gauge x 100, stored-up experience 0). The personality is
 * drawn from `seed` until it gives the trainer row's nature. */
typedef struct C3SnagOwner {
    uint8_t name[0x16];   /* hero name, GSchar (save body hero +0) */
    uint32_t trainer_id;  /* hero +0x2C */
    uint8_t attest[4];    /* gamedata attest, as on the hero's own records */
    uint16_t floor;
} C3SnagOwner;
int c3_general_snag_record(const C3BattlePack *pack, const C3GeneralBattle *battle, unsigned index,
                           const C3SnagOwner *owner, uint16_t gauge, uint32_t seed,
                           uint8_t record[C3_GB_POKEMON_SIZE]);

/* Purification's experience payout (_expRecover); see battle_general.c. */
#define C3_EXP_RECOVERY_MAX 16u
typedef struct C3ExpRecovery {
    int level_up;
    unsigned level_count, learned_count, skipped_count;
    uint8_t levels[C3_EXP_RECOVERY_MAX];          /* each level reached, in order */
    uint16_t learned[C3_EXP_RECOVERY_MAX];        /* moves put into a free slot */
    uint8_t learned_level[C3_EXP_RECOVERY_MAX];
    uint16_t skipped[C3_EXP_RECOVERY_MAX];        /* moves not learned (no prompt, or given up) */
    uint16_t forgot[C3_EXP_RECOVERY_MAX];         /* per learned move: the move it replaced, 0 none */
} C3ExpRecovery;
int c3_battle_pack_recover_exp(const C3BattlePack *pack, uint8_t record[C3_GB_POKEMON_SIZE],
                               uint32_t add, C3ExpRecovery *out);

/* The forget-a-move prompt (evolutionWazaLearn's callback, cbWazaForget, and
 * the in-battle fightMenuWazaWasure): asked when a level-up move finds four
 * moves known, with the record as it stands and the new move. It returns
 * the slot 0..3 to forget, or -1 when the player gives up learning. A slot
 * holding an HM (move row +0x12) is refused and counts as giving up. With
 * no prompt bound (host sweeps, tests) the move is not learned and is
 * reported in skipped[]. The writeback and c3_battle_pack_recover_exp ask it
 * level by level, in the original order. */
typedef int (*C3MoveForgetPrompt)(void *context, const C3BattlePack *pack,
                                  const uint8_t record[C3_GB_POKEMON_SIZE], uint16_t move);
void c3_general_set_forget_prompt(C3MoveForgetPrompt prompt, void *context);
/* Whether the move is an HM (wazaDataBiosGetHidenFlag, row +0x12): it can't be forgotten. */
int c3_battle_pack_move_is_hm(const C3BattlePack *pack, uint16_t move);
/* pokemonWazaCreate into slot: the move with its full PP and no PP Ups. */
int c3_battle_pack_set_move(const C3BattlePack *pack, uint8_t record[C3_GB_POKEMON_SIZE], unsigned slot, uint16_t move);

/* Whether the hero at `position` may use bag entry `bag` on party member
 * `party` (move: the move slot for a PP-selective item, else ignored) now.
 * `reserved` counts the same entry already chosen by an earlier position
 * this turn. A battle-only item (C3_GB_USE_BATTLE) acts on the Pokemon at
 * `position`, whatever `party` says. */
C3GeneralItemCheck c3_general_battle_item_check(const C3GeneralBattle *battle, unsigned position,
                                                unsigned bag, unsigned party, unsigned move,
                                                unsigned reserved);
/* Whether the bag entry's item is PP-selective (Ether: itemParamGetPPSelectFlag). */
int c3_general_bag_item_selects_move(const C3GeneralBagItem *item);
/* The battle-use class of an item row's battleUseFunc address. */
uint8_t c3_general_bag_use_class(uint32_t battle_use_func);

/* party: the save body's six consecutive 0x138-byte records, read-only. */
int c3_general_battle_begin(C3GeneralBattle *battle, const C3BattlePack *pack,
                            uint32_t encounter, const void *party,
                            uint32_t seed, char *error);
uint8_t c3_general_battle_legal_moves(const C3GeneralBattle *battle, const C3BattlePack *pack,
                                      unsigned position);
/* A legal command for any occupied position (the opponent policy; the
 * headless whole-game test also uses it for the hero). */
int c3_general_battle_choose(C3GeneralBattle *battle, const C3BattlePack *pack,
                             unsigned position, C3GeneralCommand *command);
/* commands[0..1] are the hero's positions 0 and 1 (ignored when empty).
 * Refused while a replacement is pending. */
int c3_general_battle_turn(C3GeneralBattle *battle, const C3BattlePack *pack,
                           const C3GeneralCommand commands[2], char *error);
/* The replacement after a faint (src/battle_general.c, fn_80222C44 and
 * fn_802230BC). With choose_replace set, a turn that leaves a hero position
 * empty while a healthy reserve is left ends with replace_pending set and
 * nobody sent out yet, the foe's replacement included: the original asks
 * the hero first (forced party menu, no cancel), position 0 then 1, each
 * choice taking one reserve (with one reserve for two empty positions only
 * position 0 is asked), then the trainer AI picks, then the send-outs play.
 * can_replace: whether party member `index` may go to pending `position`
 * (healthy, not out, not `taken`, the other position's choice or 255).
 * replace: choice[a] for each pending position a (others ignored); logs
 * the send-outs as a new event list. On failure nothing changes. */
int c3_general_battle_can_replace(const C3GeneralBattle *battle, unsigned position, unsigned index, unsigned taken);
int c3_general_battle_replace(C3GeneralBattle *battle, const C3BattlePack *pack, const uint8_t choice[2], char *error);
/* Experience, effort, levels (stats recomputed from IVs/EVs/nature) and
 * their level-up moves, HP, PP and the persistent status back into the party
 * records; prize money and the story result code. Shadow Pokemon bank their
 * experience in poolExp instead of levelling. Nothing is written when the
 * fight kind's backSaveDataFlag is clear (the original discards the hero
 * copy); no experience without getExp, no prize without getOkane. */
int c3_general_battle_writeback(const C3GeneralBattle *battle, const C3BattlePack *pack,
                                uint8_t party[C3_GB_PARTY][C3_GB_POKEMON_SIZE],
                                C3GeneralRewards *rewards);
/* ---- link battles (docs/link-play.md) ----------------------------------
 * A Pokemon from a 312-byte party record (0 for an egg or a damaged record)
 * or from a story trainer's preset party in the pack. */
int c3_general_mon_from_record(const C3BattlePack *pack, const uint8_t record[C3_GB_POKEMON_SIZE],
                               unsigned slot, C3GeneralMon *mon);
int c3_general_mon_from_trainer(const C3BattlePack *pack, uint32_t encounter, unsigned index, C3GeneralMon *mon);
/* Both sides from players. stage: an encounter whose floor, music and
 * intro the battle borrows (its trainer and party are not used). owner may
 * be NULL (each side is one player); names: each side's player name(s).
 * viewer: the side this console shows as its own. */
int c3_general_battle_begin_link(C3GeneralBattle *battle, const C3BattleEncounterInfo *stage,
                                 unsigned active_per_side, const C3GeneralMon mons[2][C3_GB_PARTY],
                                 const uint8_t counts[2], const uint8_t owner[2][C3_GB_PARTY],
                                 const char names[2][C3_GB_NAME], uint32_t seed, unsigned viewer,
                                 char *error);
/* commands[0..3]: every battle position (ignored when empty or fainted).
 * No command is drawn from the battle's RNG: all four come from players. */
int c3_general_battle_turn_link(C3GeneralBattle *battle, const C3BattlePack *pack,
                                const C3GeneralCommand commands[4], char *error);
int c3_general_battle_command_valid(const C3GeneralBattle *battle, const C3BattlePack *pack,
                                    unsigned position, C3GeneralCommand command);
/* The opponent policy with a caller's generator, so an automatic player
 * never draws from the shared battle RNG. */
int c3_general_battle_choose_with(const C3GeneralBattle *battle, const C3BattlePack *pack,
                                  unsigned position, C3BattleRng *rng, C3GeneralCommand *command);
/* FNV-1a over the battle state both consoles must agree on. */
/* The player's answer to learn[index]: the slot 0..3 it goes into, or -1 to
 * give it up. Returns 0 (still asked) for one already answered, an empty slot
 * or an HM move. One never answered is asked by the writeback's prompt. */
int c3_general_battle_learn(C3GeneralBattle *battle, const C3BattlePack *pack, unsigned index, int slot);
uint32_t c3_general_battle_hash(const C3GeneralBattle *battle);
/* The battle seen from side 1: sides, positions and outcome swapped, so the
 * 2D/3D scenes (which show side 0 as the player's) can present it. */
void c3_general_battle_mirror(const C3GeneralBattle *in, C3GeneralBattle *out);

/* Whether the general engine models this move's effect exactly as listed
 * (1) or substitutes a plain hit / no effect (0). */
int c3_general_effect_modelled(uint16_t effect);
/* Whether the Pokemon at `position` can't be switched out
 * (fightFloorCheckFightActionFightOutPokemonIrekaeSelect): 0 it can, 1 held
 * (Mean Look, a bind, Ingrain), 2 kept by Shadow Tag, Arena Trap or Magnet
 * Pull. The second call also gives the menu's refusal (fight_common 0x76FB,
 * 0x761F), empty where there is none. */
int c3_general_battle_trapped(const C3GeneralBattle *battle, unsigned position);
int c3_general_battle_switch_refusal(const C3GeneralBattle *battle, unsigned position, char *text, size_t size);
/* Why the Pokemon at position can't pick the move in slot (fn_801FFEC8):
 * 0 usable, 1 Disable, 2 Torment, 3 Taunt, 4 Imprison, 6 no PP, 7 no move.
 * The menu's refusal (fight_common 0x75FD-0x7600, no PP 0x7661) goes to
 * text, which stays empty where there is none. */
int c3_general_battle_move_refusal(const C3GeneralBattle *battle, const C3BattlePack *pack, unsigned position,
                                   unsigned slot, char *text, size_t size);
/* Encore's slot + 1 for the Pokemon at position, 0 when it has none: its
 * menu is skipped (fn_801FF1BC queues the slot). */
unsigned c3_general_battle_encore_slot(const C3GeneralBattle *battle, unsigned position);

/* The gift Pokemon of fn_801CADA8 (script native D9) kind 1..6, built as
 * heroPokemonGet* (hero_pokemon.c, retail 80130660..80130CD8) does:
 * pokemonCreate (pokemonInit's defaults, species, personality, attest,
 * nickname, level, IVs, experience, base friendship, ability coin, the
 * level-up moves), the gift's own fields, pokemonCreateRndFit and
 * pokemonResetBasisStatus. random16 is fn_800E0C54, drawn in the original
 * order. message gives a message's GSchar text (GSmsgGetGSchar: the
 * species name, the original trainer's name); the nickname falls back to
 * the pack's species name. Kinds 1 and 2 (Umbreon, Espeon) are caught by
 * the hero (heroCatchPokemon: hero name/ID/sex, PC box not allowed); 3
 * (Plusle, Duking) and the bonus-disc kinds 4..6 (Ho-Oh, Pikachu, Celebi)
 * keep their own trainer and go to the Strategy Memo and, with a full
 * party, a PC box (heroGetPokemon). Returns 0 for any other kind or
 * missing data. */
typedef struct C3GiftHero {
    uint8_t name[0x16];  /* hero +0, GSchar */
    uint32_t trainer_id; /* hero +0x2C */
    uint8_t sex;         /* hero +0xA80 (heroGetStatus 0xB) */
    uint8_t attest[4];   /* gamedataGetStatus(0,1): save body +0 */
} C3GiftHero;
typedef struct C3GiftInfo {
    uint16_t species;
    uint8_t level;
    uint8_t memo;   /* memoDataSet before it is stored */
    uint8_t box;    /* a full party sends it to a PC box */
} C3GiftInfo;
typedef int (*C3GiftMessage)(void *context, uint32_t id, uint8_t text[0x16]);
int c3_battle_pack_gift_record(const C3BattlePack *pack, unsigned kind, const C3GiftHero *hero,
                               C3GiftMessage message, void *message_context,
                               uint16_t (*random16)(void *context), void *random_context,
                               uint8_t record[C3_GB_POKEMON_SIZE], C3GiftInfo *info);
#endif
