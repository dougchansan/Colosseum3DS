# Battle rules from the original (round 2)

This lane brought the general story battle (`src/battle_general.c`) closer to
the original fight code in `vendor/colosseum`. Each rule below names its
source routine. What is still not ported is listed at the end of each section.

## Pack version 3 (`tools/prepare_battle_encounters.py`)

Version 3 keeps the version 2 layout and appends these sections, each taken
unchanged from the pinned common REL:

| Section | Source | Rows |
| --- | --- | --- |
| Side-0 CPU trainers | encounter slot 0 when it is not the hero (`fightTrainerCreate`) | 2 (525, test row 7) |
| Trainer AI data | `fightTrainerAiDataBiosGetPtr`, REL 0x9BD14 | 261 x 40 |
| AI value codes | `fightTrainerAiValueAddsubDataBiosGetPtr`, REL 0x118E4C (value +0) | 553 |
| Natures | `pokemonSeikakuDataBiosGetPtr`, REL 0x121614 | 25 x 40 |
| Heart gauge filters | `pokemonDpFilterDataBiosGetPtr`, REL 0x1219FC | 6 |
| Parts (optional) | `fightTrainerPokemonPartDataBiosGetPtr`, REL 0x11B980 (WazaTypeRevise +8) | 79 x 12 |

The prepared pack is 573,516 bytes. A build from before the parts section
refuses it, and link play needs the same pack on both consoles. A version 3
pack without the parts loads; the AI then skips code 0x41. Older packs still load: with one, 525
stays refused, the opponent picks moves at random, and Hyper Mode is off.

## Encounter 525

Eagun's Pikachu against Cipher Peon Skrub's Shadow Hitmontop has a CPU trainer
on side 0. The engine builds side 0 from that trainer's roster, both sides use
the trainer AI, and the hero only watches. Nothing is snagged or written back.
The result is 2 when side 0 wins and 3 when side 1 wins, and the field script
branches on it. The 3D and bottom-screen scenes run the battle without input.

## Turn rules

- **Order** (`fightFloorSortFightOutPokemonPtrArySub`,
  `fightFloorCmpfightOutPokemonNimbleness`): the action bracket comes first
  (item 1, Call 2, switch 3, move 4), then move priority when either move's is
  non-zero, then speed, with `fn_800E0C54() & 1` breaking ties.
- **Speed** (`fightOutPokemonGetNowNimbleness`): paralysis shifts it right by
  2, Macho Brace shifts it right by 1, and Quick Claw acts first when the
  turn's shared roll is under 20 x 0xFFFF / 100. The roll is drawn at battle
  start and again at each turn end.
- **Targets** (`fn_8022B2CC`, range ID at move row +3): 3 is a random foe, 4
  is both foes, 6 is every other Pokémon, and 2, 5 and 7 are the user's side.
  When the chosen target is gone, a random live foe is hit.
- **Damage order** (`fn_80232110`): burn halves after the /50. The screens
  apply x2/3 when two Pokémon are on the defender's side in a double battle,
  else x1/2. A both-foes move is halved against two. Then min 1, then +2.
- **End of turn** (`fn_80213270`): Reflect and Light Screen wear off first.
  Then, in speed order, each Pokémon takes poison (/8), bad poison
  (max/16 x count) and burn (/8), and Hyper Mode reminds.
- **Held items in a hit** (`fn_80232110`, `fn_802284B0`, `fn_802271E0`): the
  type items, Sea Incense, Soul Dew, DeepSeaTooth and DeepSeaScale, Light Ball,
  Metal Powder and Thick Club change the raw stats; Scope Lens, Lucky Punch and
  Stick raise the critical stage; BrightPowder and Lax Incense lower the
  accuracy; Focus Band (10 in 100, drawn at every hit) leaves 1 HP, as Endure
  does. The AI's estimate and a confused blow at oneself use the same formula.
- **After a hit and at the turn's end** (`fn_8022BB84`, `fn_8022BE2C`): King's
  Rock (10 in 100, moves marked at row +0xB) and Shell Bell (1/8 of the HP
  taken) come last in the exchange, at every strike; Leftovers (max HP/16)
  before Leech Seed.
- **EXP. Points** (`fn_802232F4`): shared among those that faced the foe, half
  of it among EXP. SHARE holders; x1.5 each for a Lucky Egg, a trainer's
  Pokemon and one from another trainer. Macho Brace doubles the effort.
- **Berries and herbs** (`fn_8022B5C8`, `fn_8022BE2C`): the cures, White Herb
  and Mental Herb act after each strike, once an action is over and at the
  turn's end; HP, PP and pinch berries only at the turn's end, where Leftovers
  act. The five berries of a taste confuse whoever's nature lowers its stat.
- **Choice Band:** Attack x1.5; it holds its holder to the move it chose first
  (refusal 5) until the band or the move is gone or the holder leaves.
- **Not ported:** Enigma Berry, Recycle.

## Trainer AI (`fn_802342CC`, `fn_8023A308`, `fn_8023A740`)

Each trainer row (+6) names an AI row. The rolls run in this order: switch
(+7), item (+8), combo (+6, a stub
in the original). Then each Pokémon in speed order picks a target and a move.
Each can be random (+0x11 for the target, +0x12 for the move) or scored.

A trainer's items (row +0x14, up to eight) go to its Pokémon in place order,
but not to one that switches or is bound to an earlier move
(`fightTrainerAiSelectFightActionItem`). An item that would do something is
worth 0x2E for HP at AI +0xD percent or under, 0x2F for a cure of an ailment,
0x30 for a stage while it is not raised enough (+0xF) and 0x31 for a Dire Hit
on part 2. Shadow Pokémon get no HP or cure. As in the original, the first
item worth more than 0 is used, not the best, and a Guard Spec never is. The
lines and specials are `fn_80211E18`'s.

A scored target (`fn_8023B498`) is first a partner that one of the moves would
help: fire on Flash Fire not yet lit, a status on Guts or Marvel Scale, Skill
Swap for Truant or to move Huge or Pure Power, Swagger on one that cannot stay
confused, Psych Up on a raised one. No move is scored then. Otherwise each foe
out is scored, with one jitter draw each:

- 0x37: the moves do the most damage to it (a move at several counts once for
  every foe out).
- 0x39: the highest sum of base stats times level.
- 0x3A: no move can hit it.
- 0x3B: a move would knock it out.

The move's score adds these AI codes, clamped to ±200:

- 0x3C: the move can hit.
- 0x3F / 0x40: resisted / no effect.
- 0x41: what the Pokémon's part (trainer record +6) makes of the move's kinds.
- 0x42 / 0x43: one of the AI row's preferred types / kinds.
- 0x44: the highest damage estimate.
- 0x45 / 0x46 / 0x47: knocks the target out.
- 0x49: accurate enough (AI +0x16).
- 0x4A: a both-foes move against two.
- 0x4B / 0x4C: little PP left (AI +0x18) / a move with a risk (AI +0x17).

Retail jitter is on (`lbl_8047882E` = 1), and the best score wins with random
ties (`fightTrainerAiGetValueAryMaxBanme`). The switch value adds code 6 when
no move affects a foe and code 7 when a move would knock one out.

The per-move value and hit functions are ported for the moves the trainers
use, and the switch value weighs codes 1-7 and the conditions. The damage
estimate is the engine's formula at the full roll.

**Not ported:** codes 8, 0x34-0x36, 0x38 and 0x48, which are worth 0.

## Forget-a-move prompt (`evolutionWazaLearn`)

A level-up move that finds four moves known now asks the bound prompt. This
applies to purification's `_expRecover`, and to a battle's writeback for a
move the battle did not get to ask about (story-battles.md, Levels in battle). The
questions run in the original order:

1. Forget a move? (0x4243)
2. Choose the move. An HM can't be chosen.
3. Forgot it (0x4248, plays sound 0x468), then learned the new move (0x423D).

Declining leads to "give up?" (0x4242) and then "did not learn" (0x4241).
`platform/3ds/move_forget_scene.c` shows these original messages from the PDA
pack on the bottom screen. A battle scene binds it.

## Shadow Pokémon

Hyper Mode applies to the hero's Shadow Pokémon in fight kinds that allow it.
The chances come from the nature row for the dark level
(`pokemonGetDarkPokemonLevel`).

- **Entry:** Shadow Rush can trigger it (`fn_8022EDEC`), and that is the
  action: Shadow Rush itself is not used that turn.
- **Snapping out:** each action has a 1/256 chance to end it.
- **Misbehaviour** (`fn_8022A504`), for a move the player chose that has PP and
  is not Shadow Rush: another move of its own at a target of its own (its
  partner too), an attack on either trainer, a self-hit, no action, its held
  item (an HP item at any HP but full; not Leftovers), or back to its ball,
  whereupon the player picks who comes out. That one takes no turn.
- **Shadow Rush:** a critical hit 90% of the time in Hyper Mode.
- **End of turn:** a reminder line.
- **After the battle:** it stays (the record's condition entry at +0xE8), and
  the next battle starts in it. Healing leaves it. Fainting, a Call, cologne
  and purification end it.
- **Call:** CALL on the action menu (`fn_80212D6C`). It snaps one out of Hyper
  Mode by chance, and wakes a sleeper.

The heart gauge drops once per battle when the Pokémon is sent out (filter 0)
and again on a successful Call (filter 2). The gauge is written back to
+0xDC. Experience is banked only when the gauge is under 60% (`fn_802232F4`).

The gauge drops use the nature's rate (kake/waru, `PokemonSeikakuRateData`).

The other conditions go back to the record as well (+0x64), a sleeper with the
turns it has left.

## Checks

`make -f tests/battle-general.mk battle-general-check` runs the battle checks:

- `test_battle_general`: side-0 CPU trainer.
- `test_battle_turn_rules`
- `test_battle_trainer_ai`
- `test_move_forget`: with `private/rel/pda.c3pd` it also renders the five
  original messages.
- `test_battle_hyper`

The private sweep on the version 3 pack, from the completed save: 559
admitted encounters, all writebacks checked.
