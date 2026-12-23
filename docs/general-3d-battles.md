# Story battles on their 3D stage

Every story battle, Willie's encounter 10 included, runs on the general engine
(`src/battle_general.c`). When the private 3D assets cover it, it plays on its
original battle floor in 3D on the top screen, with the command UI on the
bottom screen; otherwise it falls back to the bottom-screen battle.

## Pieces

| Piece | Role |
| --- | --- |
| `tools/prepare_battle_stages.py` | Stages per battle floor, a pack per PKX model and trainer sequence, `index.c3n` v2 (body-part bones, PKX timing marks) |
| `tools/prepare_battle_wzx.py` | Every WZX effect sequence as a C3WX pack with its effect models, particle banks and camera DATs; `wzx.c3n` (move roots, PKX overrides, variants, specials) |
| `tools/prepare_particle.py` (general path) | GPT1 banks as C3PT v2 particle packs |
| `tools/prepare_battle_sfx.py` | Every move sound, cry and battle UI sound as `sfx.c3s` (MusyX FX rendered offline) |
| `tools/prepare_wzx_camera.py` | The battle camera's DOL tables as `wzx_camera.c3k` |
| `tools/prepare_battle_home_camera.py` | The battle base camera (fight_common.fsys `007B1800`, fn_801C2F00) as `battle_home.c3h` |
| `src/battle_general_view.c` | A turn's log as presentation events (status/stat specials, recalls marked) |
| `src/wzx_player.c` | Schedules any effect sequence as the original does (link timing, owner motion delay, control nodes, hit/finish marks) |
| `src/wzx_camera.c` | The original battle camera: procedural, camera DAT and idle random camera |
| `src/particle.c` | The particle interpreter (all psInterpretParticle0 opcodes, generator shapes) |
| `platform/3ds/battle_general_stage.c` + `battle_general_wzx.inc` | The stage: arena, Pokemon, trainers, the WZX backend (models on body parts, particles, colour keys, owner actions, sounds), cameras |
| `platform/3ds/battle_general_3d.c` | The scene: stage on top, command UI below, music, sounds, per-turn effect loading |
| `platform/3ds/sfx_player.c` | Sound requests by id on NDSP channels 12-19 |

All assets live flat in `sdmc:/3ds/Colosseum3DS/boot/battle3d/` (about 360 MB).
Converters need the HSD parser as an LF export of the pinned commit
(`private/hsd-parser-dc71de8`) and `zstd` (WSL).

## What a battle shows

- Music: the encounter's BGM (encounter override, battle floor, trainer kind)
  and the floor's environment sound; the field's music returns afterwards.
- Intro: the battle floor's appear sequence, else the trainer intro (0x5F).
- Send-out: the Poke Ball's open then out sequences with the cry; recall the
  in sequence; faint the faint clip and the downin sequence. The Pokemon is
  hidden through the open sequence and grows out of the ball when the out
  sequence starts (`include/colosseum3ds/battle_send_out.h`).
- Moves: the attacker's own WZX sequence (PKX override for its species
  first) run to completion, then the defender's damage sequence; the HP drop
  waits for that sequence's damage mark. Each owner plays the PKX entry its
  sequence names, delayed as the sequence requires. Effect models on body
  parts, particles from body parts, floor and Pokemon colour keys, sounds.
- Status conditions and stat changes: their battle specials on the Pokemon.
- Cameras: each sequence's original camera (procedural or camera DAT);
  between them the idle random camera; otherwise, and in the command menu,
  the original base camera circling the arena (looped for the whole battle,
  resumed where it is at each command phase, default field-class scale).
  Without `battle_home.c3h` the command view is the encounter-10 view
  behind the hero's side through a 30-degree lens (a floor's own scene
  camera has any lens: floor 7 is 5.4 degrees from far away).
- Colour keys: type-0 keys are `0xAARRGGBB` (neutral `80808080`, the move
  dim `803A3A3A`) on the floor or the owner.
- End: trainer win/loss clips and wzx_win / wzx_lose.
- Commands: each Pokemon's turn starts on the action menu, the original
  `fightMenuFightTrainerGcHeroOpenMenu` menu 0x4B (`menuFightMainCtrl`,
  items 0xB5-0xB8): FIGHT and ITEMS above PKMN and CALL, the cursor on
  FIGHT, texts from common messages 0x13C/0x13D/0x13E/0x140. FIGHT opens
  the move list (Struggle at once with no PP left), ITEMS the bag, PKMN
  the party, CALL calls out (otherwise the menu stays). There are no
  button shortcuts. B goes back one level: from the move list, bag or
  party to the action menu, and from the second Pokemon's action menu to
  the first one's, except once the first chose a bag item
  (`fightTrainerIsUsedItem`). Not ported: GIVE IN, which takes ITEMS'
  place when floor status 0x22 allows running (no story battle).
- Bag (`_fightMenuFightTrainerGcHeroOpenMenuSubItem`, fight_menu.c:2026):
  refused with fight message 0x75F5 when floor status 0x20 (the fight
  kind's useItem, fight_floor.c:2696) is clear. Pockets ITEMS, POKe BALLS,
  BERRIES (summary pages 5, 4, 2 of `lbl_80266918`, titles 0x2AF9 /
  0x2AFA / 0x2AFC; L/R), then USE / CANCEL (0x131 / 0x134; an Items-pocket
  item without a battleUseFunc offers only CANCEL). The item row's
  battleUseFunc (ItemDataBios +0x20) decides the rest: fn_80023B9C
  medicine opens the party (fainted members too, for Revive), fn_80023968
  PP items the party then a move (Ether), fn_8002217C X items act on the
  Pokemon choosing, fn_80022050 balls go to the Snag Machine's target (one
  ball a turn, 0x426D), fn_80023DA8 refuses (0x44C6). Refusals: Hyper Mode
  (0x424D), no effect (0x4261). Effects follow fn_80144574 on the
  itemEffectParam row (HP 255 all / 254 half; Revive only on a fainted
  Pokemon; cures, infatuation too; PP; stages to +6; Dire Hit; Guard Spec,
  five turns of Mist). Not modelled: the Enigma Berry (refused as unusable),
  friendship changes, and the full-party/full-box ball refusal (0x4416).
- Item turns: the original uses a non-ball item in the bag menu itself as
  it is chosen, says there what it did and takes it out (gs_title.c
  fn_80023B9C and fn_80021B14, menuPokemon.c fn_80018594), so a trainer
  chooses after it. The port does so at the turn's start, before the
  trainer's AI: "<hero> used <item>!" (the port's own line), then the
  original's effect line (fn_800216E8, table lbl_80266C7C; X items
  lbl_80266D78). A ball's action is in bracket 1 (lbl_80375BB8), before
  calls, switches and moves, and only then is it taken (fn_80211E18,
  heroItemDecItemDataId when the use-slot flag is 0). A trainer's item is
  used in bracket 1 too (battle-rules-lane.md).
- Messages: the log is timed; only a held message (the partner's Shadow
  notice) shows "A: next".
- A different species sent out swaps only that pack (about 0.4 s).

## Coverage (2026-11-14)

- All 557 admitted encounters: floor, every Pokemon and both trainers.
- Effects: 347 of 354 moves convert completely (7 lose one model or root),
  1593 of 1594 particle launches, 265 of 274 effect models, 133 camera DATs.
- Sounds: 1005 of 1009 requests (4 music jingles remain).

## Approximations and gaps

- Effect types (battle_wzx_effects.inc): distortion uses the Confusion
  capture path (masks over 128 px filtered down, particles not captured);
  banners fill the view in front of the camera; shine is additive passes of
  the owner instead of a GX environment map; after-images use past
  positions with the current pose; leaf clones don't play the DAT's
  animation; lightning is untextured.
- Models that carry the Pokemon (Dig, Fly, Dive): the owner follows the
  effect joint's position, not its rotation or scale.
- Ball out sequences: their carrier joint (scale 0 to 1 over 11 frames) is
  singular at frame 0, so the converter does not keep it; the stage applies
  that joint's curve (sampled from all twelve balls' DATs) to the owner when
  the carrier starts. The trainer's own throw special (item field 0x11,
  fightTrainerBallThrowEffect) is not played yet.
- Particles draw unlit, POINT as quads; 1536 particles per launch; AppSRT
  scale/rotation is identity.
- Models: approximations per pack in the reports (merged skin tracks,
  dropped texture layers, held blends, IK/joint-path handling, base shape
  for shape animations, specular dropped on TEV-lerp batches).
- Balls: the hero's Pokemon use their recorded ball; opponents the Poke
  Ball (trainer records carry none); balls past the fourth use the Poke
  Ball's faint sequence. Stat-change colours other than Attack/Defense are
  inferred; the camera's random stream is cosmetic; PPC float rounding is
  not reproduced.
- Sounds are mono, panned by the owner's place in the view (no reverb).

## Results

The field writes each finished battle back to the save as
[story-battles.md](story-battles.md) describes (fight kind rules, party,
money, snags, whiteout).

## Checks

- Host: `make -f tests/battle-general.mk battle-general-check` (view vs the
  presentation for every encounter, the index, the WZX player on every pack,
  the camera), `make particle-disc-check`, the converters' unit tests.
- `-DC3_GENERAL_3D_PROBE=<encounter>`: a fresh game's party fights that
  encounter in 3D with both sides on the opponent policy; writes
  `general3d-probe.log` and captures, no save.
- Azahar: encounter 22 (Phenac Pre-Gym, floor 9) and 53 (floor 10) play to a
  win with every move's sequences, ball send-outs, faints, specials and the
  original cameras (Azahar has no DSP firmware, so silent).
