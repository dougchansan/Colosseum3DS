# Story battles end to end (battles lane)

Every story battle request (GSVM native 98 or 66) now plays as a real
battle on the general engine (`src/battle_general.c`), in 3D on its original
battle floor when the prepared stage covers it (all 557 admitted encounters
do, [general-3d-battles.md](general-3d-battles.md)). The result goes back
to the waiting script with the original result ID, and the party, money,
bag and story flags keep what happened. This page lists what follows the
original, where it comes from, and what is still approximate.

## Flow

1. As soon as native 98/66 waits on an encounter, the field starts the
   battle: the original goes straight from the trainer's last line into the
   battle transition, so there is no prompt (encounter 10, Willie at the
   Outskirt Stand, included; it no longer runs on the developer preview of
   [native-battle-preview.md](native-battle-preview.md)).
   The field (`platform/3ds/field_scene.c`, `play_story_battle`) loads
   `battles.c3x`, builds the battle from the save's party, fills the Snag
   Machine's balls from the bag (`c3_battle_story_prepare`) and runs the 3D
   scene (the bottom-screen scene if the 3D stage fails).
2. `c3_battle_story_apply` (`src/battle_story.c`) writes the result back
   (below) and resumes native 98 with result 2 (hero won) or 3 (hero lost),
   or runs the whiteout.
3. Traces: `field_battle_engine ... mode=played result=1 code=<2|3>`,
   `field_battle_writeback ...` and one `field_battle_snag ...` per snag.

No battle is skipped as a win any more. When the field cannot play the
waiting encounter (no `battles.c3x` on the SD card, or the pack refuses the
encounter), `c3_field_story_battle_refuse` leaves native 98 waiting, the
bottom screen names the encounter and the reason ("Battle N cannot be
played in this build ..."), START quits, and the trace has
`field_battle_refused encounter=N reason=...`. Nothing is written and no
result is invented. The old shortcut (`field_battle_skipped`, result 2)
exists only in debug builds made with
`C3_EXTRA_CFLAGS=-DC3_STORY_BATTLE_SKIP_REFUSED`; the warp tour, campaign
and final-event probe builds keep their own documented auto-results.

Of the 277 encounters the prepared story scripts request with a literal ID
(369 call sites, scanned with `prepare_battle_encounters.py --stories`),
all 277 are admitted with pack v3, including the CPU-vs-CPU encounter 525.

## Chapter routes with real battles

The headless chapter harnesses play every battle on the general engine,
the same way the field does, when `C3_ROUTE_BATTLES=<battles.c3x>` is set
(`tests/route_battles.c`): the original encounter row, trainer and team
from the pack, both sides on the engine's policy, then
`c3_battle_story_apply` (writeback, EXP, prize, snagging, whiteout). A lost
battle is replayed with a healed party and the next seed until the hero
wins, as a player who whites out and comes back would (`attempts=` in the
report); watched CPU-vs-CPU scenes always apply their first real outcome
(525 ends with Eagun losing, result 3). `C3_ROUTE_BATTLE_MODE=any` applies
the first outcome to hero battles too. A
refused encounter fails the run unless it is declared in
`C3_ROUTE_ENGINE_GAPS`. `tools/run_story_battle_routes.sh` runs every
region and checks each one's expected encounters
(`C3_ROUTE_EXPECT_BATTLES`, or `expect_battle` lines in a route file).

2026-11-16 run (pack v2, chapter saves from `private/lanes/saves`): 62
battles played, none skipped.

| Region (harness) | Encounters played on the engine |
| --- | --- |
| Phenac (`test_phenac_events`, 19 events from four saves) | 26 (Snagem grunts), 15, 17 (mayor's-house ambush), 20, 21 (town trainers), 22-25 and 36 (Pre Gym, Justy), 16, 19 (late mayor talks), 532-534 (late town trainers) |
| Agate and Mt. Battle (`test_story_route`, Agate route) | 195, 196, 197 (Relic Cave), 543 (Relic Forest), 544 (Dakim, Mt. Battle area 1), and 525 (CPU-vs-CPU with pack v3) |
| Pyrite (`test_story_route`, `tests/routes/pyrite.route`) | 169-172 (Pyrite Colosseum), 101, 126, 129, 164 (Miror B.) |
| Shadow Pokemon Lab, Pyrite revisit, Snagem Hideout (`test_story_crawl`) | 381, 382, 383, 386, 389, 397, 398, 401, 402, 405 (Ein), 392, 393, 394, 200; 55; 475 |
| The Under (`test_story_route`, `tests/routes/under-subway.route`) | 328 (Venus), 333, 336, 339, 342; the route continues through the Subway Key and elevator-key pickups, both train rides and the Pyrite elevator |

Realgam Tower's chapter route (`tests/routes/realgam.route`) uses the same
battle helper and continues through the staff roll, clear save and Continue.

## Fight kind rules (FightKindData)

Each encounter's fight kind row (`fight.c` FightKindData, pack entry
+88) now gates the result as the original does:

| Flag | Original use | Port |
| --- | --- | --- |
| `backSaveDataFlag` (+0) | `heroBiosCopy(save, hero)` after the battle (`fight_action.c`) | without it nothing is written: party, money, bag (kind 4, the Snagem intro battles) |
| `getExpFlag` (+8) | experience and the post-battle evolution check | no experience or effort without it |
| `getOkaneFlag` (+9) | prize money | no prize without it (Mt. Battle kinds 8 and 9) |
| `doCriticalAttackFlag` (+14) | critical hits | none without it (colosseum kinds 3, 5, 6, 7, Mt. Battle 8, 9) |

`okanePoolFlag` (+10, the colosseum kinds, floor status 0x26) is read by
the prize opcode 0x5D (`fn_8021E754`): with it the battle's amount (x4) goes
to `scriptAddPremium` instead of the hero's money and no prize line is
shown. The Premium pool is the 32-bit save flag `0x0A9E`
(`scriptAdd/Set/GetPremium`, natives B7, BC, BB; `C3_PREMIUM_FLAG`).
`c3_battle_story_apply` adds each won pool battle's share (`rw.premium`,
kept even without backSaveDataFlag, since the flag is not part of the hero
copy). The colosseum entrance scripts clear it at registration with BC(0)
and, after the last battle, pay it out with BB, scriptAddPokedoru (85) and
the cash prize message (0x5B9E Phenac stadium, 0x5BA6 Pyrite, 0x5BAE and
0x5BB6 the M4 entrances). The Pyrite Colosseum
(encounters 169-172) collects 992 + 1,200 + 1,024 + 1,632 = 4,848 on the
2026-11-21 route run, paid as `story_money delta=4848`.

The prize (opcode 0x5D, run by the post-win script 0x80378801 from
`fightActionFlowSyuuryou`) is mult x the opponent trainer kind's
SyoukinBairitu x best x OkaneBai: mult 2 when the fight type sends out two
Pokemon a side (floor status 0x18), else 1; best the highest level in the
opponent's party (the hero's snagged Pokemon, status 0xCF, are opponent
Pokemon too); OkaneBai the hero trainer's status 0x48, 1 unless a hero
Pokemon holding the Amulet Coin (item 189, soubi data 0x20) came out
(`fn_8022D084`). It prints fight message 0x7546 "{13} got ${4b} for
winning!" with the hero's name and the amount.

## Party writeback

`c3_general_battle_writeback` copies back, per hero Pokemon that entered:

- HP and each move's PP;
- the persistent condition (record +0x64: 3 poison, 4 bad poison,
  5 paralysis, 6 burn, 7 freeze, 8 sleep, the bag's cure-mask numbering);
  a fainted Pokemon keeps none. A condition also enters the battle from
  the record (sleep with two turns left: the record's counter is not
  identified);
- experience (Shadow Pokemon bank it in +0xE0 instead), and the level, stats
  and moves the battle left (see Levels in battle). A move the player was
  never asked about is offered through the bound forget prompt; headless
  callers without a prompt report it in `forget_prompt_skipped`;
- a move Sketch took (see Sketch), with its PP and no PP Ups;
- effort: each fainted foe's species giveEffort (+0x90) to every
  non-Shadow Pokemon that faced it, capped at 255 a stat and 510 in all;
- prize money on a win (the prize opcode's amount, see Fight kind rules).

The private sweep checks these invariants on every admitted encounter.

## Levels in battle

A level counts as soon as its EXP. Points are paid (0x802232F4 and script
0x80378724), one level at a time: the stats are worked out again with the
effort earned so far, HP rises by what the maximum gained, and friendship
rises. The event log then has, for each level:

1. the jingle 0x4CA (a song of the music pack, script op 0x55): the battle
   music pauses and the EXP. line stays up until it has played, then "grew to
   LV. N!";
2. the stat window twice, first what each stat gained and then what it is now
   (`C3GeneralEvent.grew`), each up until A;
3. each move of that level: taken at once into a free slot (the jingle, then
   "learned"), or an event with
   `learn` set when four are known. The scene asks there and passes the answer
   to `c3_general_battle_learn`.

The engine does not wait for the answer. The rest of that turn is already
worked out when the question shows, so a new move is first used next turn.
The questions have the battle's own texts (0x7536 to 0x753C, 0x7633 to
0x7635), and cancelling "Stop learning?" goes back to the first of them.

## Sketch

Script `0x80376F6D`, op 0xA8 (`fn_8021908C`). It has no accuracy step, its row
has no Protect or Magic Coat flag, and the script asks nothing about a hidden
target. It takes the move the target last picked (status 0xEF), which move end
writes for every action, so also for one that sleep, paralysis or the like
stopped; Mimic, which reads status 0xF0, finds nothing then. A recharge turn
stands for the move that asked for it, and Mimic's and Sketch's own turns leave
0xFFFF. It fails (0x7647) for no move, Struggle, Sketch, Shadow Rush, "????"
and a move among the user's own four.

`pokemonWazaCreate` then writes the move into the Pokemon itself, in Sketch's
slot, with full PP and no PP Ups: it stays after a switch and after the battle.
A purified Smeargle is the only story Pokemon that can use it; while it is a
Shadow Pokemon, Shadow Rush stands over its Sketch.

Not matched: a target behind a Substitute and a transformed user fail it in the
original; neither Substitute nor Transform is modelled.

## Loss and whiteout

A loss with the encounter's zenmetu flag follows `fn_8020DAD0`: money
halved, flag `0x0E05` set, every party member restored (`fn_801D0AFC(1)`,
the story's party service), then `fn_80113FE8`: the point native A1 left,
else the last save's floor, previous floor and entrance
(`gamedatasaveGetStatus` 5/7/8, kept by `c3_game_state_save_point` apart
from the hero's current floor). The floor is left through the normal
departure; the trace shows `story_battle_whiteout floor=... source=...
flag=0e05 fade_script=05960008`. A loss without the zenmetu flag resumes the
script with result 3, as the original does.

## Replacing a fainted Pokemon

The original's faint check is the battle script at 0x80378798 (opcode 0x24
`fn_80222C44`, then the script end). The script runner `fn_80211B94` runs it
after every move or item script (`fn_802128D0`, `fn_80211E18`) and
`fn_8022FE80` runs it again at the end of the turn (`fn_80213270`). When
nobody has won and a trainer has an empty slot with a healthy reserve
(`fightFloorIsIrekaeFightOutPokemon`):

- `fightFloorLoopValidFightTrainer(fn_802230BC)` asks the manual trainers
  (the hero) first, then the AI trainers. For each of the trainer's slots in
  order that is empty, while `fn_801F8A18` still finds a healthy reserve,
  `fightTrainerSelectIrekaeFightPokemon` picks one and `fn_801F8F24` takes
  it, so with one reserve for two empty slots only the first is asked and
  the second stays empty; with none nothing is asked.
- The hero's pick is `fightMenuFightTrainerGcHeroSelectIrekaeFightPokemon`
  with retry 0: the party menu reopens on a cancel (no way out) and refuses
  a Pokemon that is not valid (fainted) or has status 0xD2 (out, or already
  chosen). Its timeout pick (`fightTrainerTimeOutSelectIrekaeFightPokemon`,
  battle-timer modes only) is the first healthy reserve. The AI uses
  `fightTrainerAiSelectIrekaeDasuFightPokemon`.
- Then `fn_80222EF0` sends every choice out, out-Pokemon by out-Pokemon
  (script 0x8037879E, from opcode 0x50 `fn_8021F24C`, which skips its own
  menu call once status 0x119 says the choice is made). The hero
  chooses before the foe's replacement is known or shown; there is no
  Gen 3 "Will you switch?" shift prompt. Experience for a fainted foe is the
  faint script's opcode 0x23 (`fn_802232F4`), before any of this.

In the port (`c3_general_battle_replace`, `src/battle_general.c`) the
turn, when a hero position is left empty with a reserve and
`choose_replace` is set (the 2D and 3D scenes set it), ends after the
experience with `replace_pending` (a bit per position to ask) and nobody
sent out, the foe's replacement included. The scene opens the forced party
menu (`C3_GUI_REPLACE`, agent feed `ui_page` 11) for each pending position
in order: the cursor starts on the first Pokemon that can go, A sends it,
B does nothing, a fainted Pokemon or one out or already chosen shows "That
Pokemon cannot battle now.". The last choice runs the replacement: the
hero's choices, then the trainer AI's pick, then the send-outs in position
order, as a new event log. Host runners, probes, link battles and a side-0
CPU trainer leave `choose_replace` clear and take the first healthy reserve
(the original's timeout pick), drawing the same RNG as an explicit choice of
that member would. Tests: `test_battle_turn_rules` (one faint with two
reserves taking the second, both fainting, one reserve for two slots, no
reserve, experience before the menu) and `test_battle_command_input` (the
menu's presses).

The check runs after each action and at each step of the turn's end, so a
Pokemon that faints in the middle of a turn is replaced before the rest of
it. Everyone chooses before anyone comes out: a trainer's pick does not see
the hero's next Pokemon. The send-outs then go position by position (0, 2,
1, 3: the hero's side first at each place), each with its line, its entrance
and its Spikes.

## Send-out and call-back lines

`opening_send`, `announce_send` and `calls_back` (`src/battle_general.c`):

- **Start:** "{class} {name} would like to battle!" (0x766D) names the foe
  trainer only, also in encounter 525. Then one line for all a trainer sends
  out ("{class} {name} sent out X and Y!", "Go! X and Y!"); the second
  Pokemon's event has no text and the line stays up.
- **Later send-outs** (table 0x80279EA0, `fn_8021DB78`): the hero goes by the
  standing foe with the least HP left, now * 100 / maximum. 70 or more, or
  nobody there: "Go! X!"; 40 or more: "Do it! X!"; 10 or more: "Go for it,
  X!"; less: "Your foe's weak! Get 'em, X!". Anyone else: "{class} {name}
  sent out X!". Roar has only "was dragged out!".
- **Call back** (table 0x80279EB8, `fn_8021D9C0`): the hero goes by the most
  the Pokemon took from one foe with its own hits, in hundredths of the HP
  that foe had when they met. 0: "X, that's enough! Come back!"; under 30, or
  no foe left: "X, come back!"; under 70: "X, OK! Come back!"; else "X, good!
  Come back!". Anyone else: "{class} {name} withdrew X!". Baton Pass has no
  call-back line.
- **Records:** `C3GeneralBattle.faced` (status 0x122). They start at the end
  of every entrance and are dropped when either Pokemon leaves, faints or is
  snagged. A partner's hits, recoil, Future Sight and the turn's end do not
  count, and healing takes nothing off.
- In a link battle nobody has a class: "{name} sent out X!" and "{name}
  withdrew X!".

## Snagging

- Command: the bottom-screen page offers the balls (X) when the bag has
  any. A ball goes only to a Shadow Pokemon of the opposing trainer; the
  turn order puts it with switches, before moves.
- Catch: `fn_80213A78` exactly: the Shadow table's catch rate (pack v2,
  common_rel 0x1439D8), ball multipliers in tenths (Ultra 20, Great 15,
  Net 30 on Water/Bug, Nest 40-level, Timer turns+10 up to 40, others 10),
  `(rate*mult/10)*(3*max-2*hp)/(3*max)`, x2 asleep or frozen, x1.5 for the
  other conditions, a catch at 255 or more, the Master Ball and encounter
  0x11 always, else four shake checks against
  `0xFFFF0/sqrt(sqrt(0xFF0000/odds))` on the battle RNG.
- A snagged Pokemon leaves the battle without experience; the trainer sends
  the next one, and snagging the last one wins.
- Result: the story apply step builds the PokemonBios
  (`c3_general_snag_record`), with `pokemonSetDarkPokemonStatus`'s Shadow
  state (data ID +0xD8, heart gauge +0xDC = the save's Shadow runtime table
  value at body+0x1B014+id*0x18+0x4A6, times 100), adds it to the first
  empty party slot or the first free PC box entry (`pcboxAddPokemon`: body
  +0xB88, three boxes 0x24A4 apart, restored), sets the Shadow row's snag
  flag (+0x12, the one the P*DA reads) and takes the balls from the bag.
- What the record keeps from the battle: `fn_80213A78` calls
  `heroCatchPokemon`, which copies the target's battle PokemonBios as it is
  at the throw (`pokemonBiosCopy`; `pokemonSetCatchStatus` writes only the
  catch fields, statuses 0x71-0x76). Only then does `fn_80213A78` set the
  battle copy's HP (status 0x83) to 0 and run `pokemonInitJoutai` on it. So
  the snagged Pokemon keeps its HP left at the throw (+0x8A, held in
  `caught_hp[]`; max HP +0x8C), its persistent condition (+0x64, the
  writeback's ids) and its current PP (the own moves' PP behind Shadow Rush
  and "????"). Stat stages and volatile conditions are not in a PokemonBios
  and are not kept. In the party it stays that way until healed; a snag
  that goes to a PC box is healed there (`pcboxAddPokemon` runs
  `pokemonAllKaihuku`: full HP, no condition, full PP).

Approximations in the record: the personality is drawn until it gives the
trainer row's nature (gender and ability fit are not drawn as
`pokemonCreate` does), the nickname is the pack's ASCII species name in
GSchar, the attest bytes are copied from the hero's first record, and
condition entry 0x3E (`fn_8011B950`) is not added. Hyper Mode
(`darkpokemonHypermodeFlag`) is modelled in battle for the hero's Shadow
Pokemon ([battle-rules-lane.md](battle-rules-lane.md)).

## A Shadow Pokemon's moves

The record keeps the Pokemon's own four moves; what a slot shows is decided
on every read (`pokemonBiosGetPokemonWazaPtr` in `pokemon_data.c`, mode 1,
behind `pokemonGetStatus` 0x7F/0x80 with a slot 0..3). Mode 0 (slot + 4, and
every setter) reaches the own moves. The rule is in
`include/colosseum3ds/shadow_moves.h`:

- Shadow: `darkpokemonDataId` (+0xD8) set and dp (+0xDC) not negative
  (`pokemonBiosGetDarkFlag`, status 0xC2). Purification writes dp = -100.
- Slot 0 shows Shadow Rush (0x164; the stand-in `lbl_80478B58` reads 5 PP)
  for every Shadow Pokemon, the opposing trainer's too
  (`fightTrainerPokemonDataId` +0xD6 set). A trainer's Pokemon shows its own
  moves in slots 1..3.
- The hero's (the snag, `fn_80213A78`, clears +0xD6 with
  `pokemonSetStatus(0xC9, 0)` before `heroCatchPokemon`)
  shows "????" (0x165, `lbl_80478B5C`, 5 PP) in slot 1 while the dark level
  (`pokemonGetDarkPokemonLevel`: dp against the full gauge from the save's
  runtime table) is under 2, slot 2 under 4 and slot 3 under 5. The moves
  open when the gauge falls under 80%, 40% and 20%. "????" shows even over
  an empty slot.
- The battle never selects "????" (`_fightMenuFightTrainerGcHeroOpenMenuSubWaza`
  ignores it, `fightPokemonCountOutOkWaza` does not count it). The trainer
  AI, Hyper Mode's own-choice move and the legal-move mask see the same
  shown slots. A stand-in's 5 PP is read again every time: a use writes 4
  (at most the own move's maximum) into the own slot, as
  `pokemonBiosSetPokemonWazaPp` does. A gauge drop in battle (send-out,
  Call) opens a move at once.
- The snag record and the writeback store the own moves and PP.
- The P*DA party list and summary show the heart gauge in place of the EXP
  bar (`pokemonToMenuPokemonStatusSubBar`: the full gauge from the runtime
  table, the gauge left from +0xDC), in five 20% segments, with
  "SHADOW POKEMON" on the summary (darkState 2, "HYPER MODE", when the
  record's status entry holds 0x3E). The MOVES tab shows the shown slots.

Not matched: the original menu fills a stand-in's PP from the own move's
maximum (`pokemonToMenuWazaStatus`); the 3DS battle menu and summary show
"--" instead. Choosing "????" says "That move cannot be used." where the
original menu does nothing. Purification itself (`reliveCeremonyAll`) is
the relive lane's (`src/relive_purify.c`). The battle HUD does not draw the
heart gauge. Hyper Mode is written back to the record.

## Colosseum and Mt. Battle runs

The story colosseums (Phenac Stadium kinds 6/7 on battle floor 33, Pyrite
Colosseum kinds 3/5 on 34, Realgam kinds on 35/36, Mt. Battle kinds 8/9 on
24) are run by their floor scripts: each round is its own native 98 request
with dialogue and healing between rounds. Each round now plays with its
kind's rules (no critical hits; Mt. Battle pays no money). Rounds whose
encounter is computed at run time (33 sites, mostly Mt. Battle `f07d` and
the stadium) are played whatever ID the script passes.

## Checks

- `make -f tests/battle-general.mk battle-general-check`: synthetic fight
  kind rules, effort, level-up moves, conditions, snagging (forced and
  1-in-16 Poke Ball odds), record construction.
- Private sweep: `build/test_battle_general <battles.c3x> <newgame dir>
  <save.gci>` plays every admitted encounter to a result and checks each
  writeback, then replays every encounter with a Shadow Pokemon throwing
  Ultra Balls, builds each snag's record and stores it in the save.
  2026-11-16 (pack v2): 557 encounters each from the completed save
  (557 won), the Under chapter save 3641 (372 won, 184 lost, 1 draw) and the
  early Phenac save 35188 (185 won, 371 lost, 1 draw); snag pass 106, 100
  and 84 of the 110 Shadow encounters snagged.
- `build/test_field_story`: whiteout refusal without the flag table and the
  save point.
- `build/test_world_story <newgame dir> <world packs> <save> <report>
  battles.c3x`: every prepared floor's original scripts with real battles.
  From the early save 35188: 73 battles (21 won, 52 lost); every lost wipeout
  battle restored the party and left for floor 0x004, the Pokemon Center
  the save was made in. From the Under save 3641: 67 battles (49 won, 18
  lost). The only failed events are the existing unported natives (74, DB)
  and one native-33 argument count.

## Azahar runs from chapter saves (2026-11-16)

Probe build (`C3_EXTRA_CFLAGS=-DC3_ROUNDTRIP_PROBE`): the field accepts a
waiting story battle and the battle plays unattended, the hero throwing its
best ball at a Shadow Pokemon it may snag. `probe-route.txt` gives the
start floor and the story point (`flag`, `ball` lines change only the
probe's in-memory save). Traces and frames stay private
(`private/evidence/<run>/`).

| Save (copy) | Route | Battles | Result |
| --- | --- | --- | --- |
| 35188 (early Phenac, Lv25-27) | `start 3`, flag 0x3E6, 5 Poke Balls | 26 (Team Snagem Wakin, battle floor 7) | 3D, won in 4 turns, 1,252 EXP and a level, prize 135; the script then sets 0x3E7 |
| 35188 | `start 5`, flags 0x3E6-0x3E9, 5 Poke Balls | 15 (Folly), 17 (Trudly, battle floor 8) | 3D, both won; Makuhita (Shadow ID 1) snagged with a Poke Ball into party slot 2 |

The first mayor's-house run fell back to the bottom-screen scene: four
battle Pokemon packs (pkx308, 332, 370, 390) used raw HSD map modes the title
loader refused. `src/title.c` now loads REPLACE (5) as mode 0, which draws
it, and ALPHA_MASK (1) as MODULATE (an approximation); all 710 battle3d
models load.

## Remaining gaps

| Gap | State |
| --- | --- |
| Encounter 525 (Agate, Eagun's Pikachu vs Cipher Peon Skrub's Shadow Hitmontop) | plays with pack v3 (side-0 CPU trainer, [battle-rules-lane.md](battle-rules-lane.md)); an older pack still refuses it |
| Encounters 0, 1, 8, 9, 521, 524 | refused (test rows, link rows, empty rosters); no story script requests them |
| Turn rules | original order, speed, targets, damage order and end of turn for the modelled effects; the trainer AI from the original AI rows (per-move AI functions not ported); see [battle-rules-lane.md](battle-rules-lane.md) |
| Bag in battle, escape | not offered |
| Move forget prompt | asked (original messages) when a battle scene has bound it; post-battle evolution is still reported, not run |
| Hyper Mode, heart gauge drops in battle | modelled for the hero's Shadow Pokemon; the drops use the nature's rate, and it is kept in the record |
| Snag presentation | the snagged Pokemon leaves with its faint sequence; the original throw and shake effects (`fightTrainerHokakuThrowEffect`) are not drawn |
