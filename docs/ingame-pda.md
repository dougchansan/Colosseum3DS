# In-game menu and P★DA

X or START while field control is available opens the graphical bottom-screen
menu. It provides Pokémon summaries/stats/moves, six inventory pockets and item
descriptions, the trainer record, Options, explicit Save, title return and P★DA.
Pokémon model previews use the top display while menu controls remain below.
The original green
P★DA terminal, metal frame/header, envelope indicators and all three mail
pictures are privately prepared from the admitted GC6E01 assets and reflowed
for 320×240. Source font/cursor rendering uses the existing `ui.c3ui` pack.
The ASCII font currently renders the device label as `P*DA`.

The P★DA top page follows the original layout (`pda_range_80037158`): the
metal header with the B button's "Cancel" hint, the four rows (Snag List,
Strategy Memo, *hero*'s e-mail, Cancel) down the left with the original
three-ring cursor and row arrows, the metal trainer card on the right
(portrait, name plate, IDNo., Pokémon Dollars, Poké Coupon, Play Time) and
the selected row's original help line (messages `0x36D6`..`0x36D9`) between
two dashed rules. The images are keys 0 and 7..14 of the card atlas
`0x0B511200` and header atlas `0x0B4F1200`; an older pack without keys
7..14 still shows the text and card.

## Connected save behavior

| Page | Authoritative data and behavior |
| --- | --- |
| Mail | Received IDs/order and read bits from the live mailbox; source sender, subject, body and picture metadata. Empty saves stay empty. |
| Mail sorting | Newest, oldest, sender and subject. The source sort byte changes in memory and is kept by explicit Save. |
| Alert tone | The ten original named preferences use the actual saved selection byte. Highlighting a choice auditions its original arrangement and instruments; A keeps the preference, B cancels. |
| Receiving mail | A script's mail (native AD) plays the saved receive tone and blinks the original envelope `0x0C881200` on the hub for 600 frames; see [dna-mail.md](dna-mail.md). |
| Reading mail | Applies the original read bit, story flag, tone bookkeeping and any Snag List hints transactionally. Two original common-bank callbacks run through the field VM after closing the menu. Reopening a read letter does not repeat its effects. |
| Strategy Memo | Actual registered entries, national number, species name, seen/caught state and registration marker. Registered details show category, types, US height/weight and abilities. Name/number/height/weight sorting and two-type/color search operate on the save's records. |
| Memo unlock/update | Original flag `0x3F0` gates the page. The `0x8000` entry marker hides unregistered detail/search data. Browsing does not perform the aide's update or invent registrations. |
| Snag List | All 48 original ordered IDs, source species/level, encountered/snagged/purified/new-information flags, saved trainer name and original flag-driven location/reappearance hints. Unseen entries remain anonymous. |
| Party | All six real party slots; the original menu face, nickname, level, current/max HP, stats, EXP, original trainer, selected ability and four moves with PP/PP Ups. A Shadow Pokemon's row shows its heart gauge and an EXP bar counting the EXP banked until purification (poolExp, +0xE0). |
| Items | Actual stack IDs/counts across all six pockets. Use, give, take, toss, bag order and party order update the live save through one transaction. Medicine, PP recovery/PP Ups, vitamins, Rare Candy, machines, stones, Sacred Ash and cologne use original metadata. Move learning and evolution choices commit together. Cancelled or ineffective medicine/PP/machine actions consume nothing; colognes retain the original valid-target consumption rule. |
| 3D previews | Party and registered Memo entries supply their saved species, personality and trainer IDs. Encountered Snag entries use saved shadow data, preferring an actual matching party record. Original PKX geometry, idle animation and shiny routing are prepared privately. Unknown entries remain hidden. |
| Trainer/Options | Actual name, trainer ID, money, coupons, time, partner name and party count. END applies source sound/rumble preferences; B cancels edits. Movie output picks up the sound preference, and title-menu session preferences stay synchronized. |
| Save/title return | Existing explicit confirmation flows, with No initially selected. Browsing never writes the card file. |

Field-only key-item scripts still require their original world context. Item
changes stay in memory until explicit Save. Current field/Continue admission
rules and the separate battle/reward backend remain unchanged.

## Prepare and install the private pack

Keep original files and generated packs out of commits. No extra Python
packages are required:

```sh
python3 tools/prepare_pda.py \
  --main-dol /absolute/path/disc/sys/main.dol \
  --common-rel /absolute/path/common_rel.rel \
  --files /absolute/path/disc/files \
  --output /absolute/path/private/pda.c3pd
```

The converter verifies the exact pinned DOL and common REL hashes and the
reviewed sizes/SHA256 hashes of `common.fsys`, `pda_menu.fsys`,
`pocket_menu.fsys`, `mail000.fsys`, `mail001.fsys`, `mail002.fsys` and
`poke_face.fsys` (the menu faces the party list shows: each face table row's
42x42 crop, the shiny row for flag bit 7, halved to 21x21; the battle's
bottom-screen HP boxes show the same faces in their top-right corner, the
hero's by record, the opponent's and a link partner's by species). It refuses
existing outputs and writes a provenance manifest beside the pack. The current
complete pack is **2,495,879 bytes / 6,389 entries**, including original item
effect parameters, full learning/evolution data, nature rates and machine IDs.

Install it as `sd:/3ds/Colosseum3DS/boot/pda.c3pd`, alongside the existing
`newgame.c3g` and `ui.c3ui`. The existing UI/font pack does not need replacing.
The menu loads the PDA pack on opening and frees it when field control resumes
or the area exits. The menu state itself is heap allocated; it does not consume
the 3DS thread's stack. A top-screen model preview owns its own GPU resources
after draining the field renderer; returning restores the field renderer and
TV bindings without restarting or ticking the field VM.

If this new pack is missing/incomplete, the basic menu can still display live
party/trainer data, and P★DA gives a preparation notice. It does not show an
invented empty mailbox or claim the original assets were loaded.

`C3PD` version 1 has a 64-byte header, canonical sorted 16-byte directory
records `{kind,key,offset,length}`, the source commit pin and a SHA-1 payload
digest. Runtime checks cover directory/extents/counts, image dimensions,
record sizes, shadow slots/flags and decoding bounds. A digest detects damage;
the private preparer's verified original inputs provide provenance. Source GS
message streams are retained, including mixed-width controls, and receive live
hero/partner/location substitutions at display time. RGB5A3/RGBA8 textures and
the original CMPR mail photos decode offline to bounded RGBA images.

## Source layout and decisions

The source is Count-Sheep/pkmn-colosseum at the repository's existing pin
`51bfe4314a218dfaf9592fc80723c50498d0ee55`.

| Data | Original evidence |
| --- | --- |
| Mailbox base `0x7D20` / memo base `0x82A8` | `pokemon_range_exact_80128CC0.c`, `savedataGetStatus` in `hero_savedata_exact_80129280.c` |
| 512 BE16 IDs; count `+0x400`; MSB-first read flags `+0x402` | `mail.c`: `mailGetMailIDInMailbox`, `mailGetNbMailInMailbox`, `fn_801D1B78`, `fn_801D1C20` |
| Sort `+0x442`, alert selection `+0x443`, receive-tone bookkeeping `+0x444` | `mailGetSortMode`, `fn_801D167C`, `fn_801D1364`; `menu_pda_mail.c` sorting and reader |
| Read effects | `mailMain.c`, `fn_801D228C`: original mail REL records at data `0x138`, sequence table at data `0`; one original letter supplies 29 hints |
| Memo count, 500 twelve-byte entries, packed species at `+4`, trainer at `+8`, personality at `+12` | `memo_r57b_8025FD34_suffix.c`, `memo_exact_8025FEE4.c`, `memoDataSetMemoFlag` |
| Memo visibility/filtering | `pda_range_80037158.c`: `pdaMemoSeen`, `pdaFilterTypes`, `pdaCollectWeights`, `pdaCollectHeights`, `fn_8004B278`; menu item `0x438` gates Strategy Memo |
| National numbers and color | `PokemonData.numPokemon` at `0x12`; source face color at `0x10C` is **1-based** (1 red … 10 pink). Species `numZukan` at `0x14` is a different index. |
| US dimensions | Original Espeon values `211` and `584` mean **2′11″ / 58.4 lb**; the native view preserves the admitted US profile's units. |
| Snag order | DOL `0x80375240`, 48 BE16 IDs; `fn_801EE440` / `fn_801EE468` |
| Shadow definitions and status | Common REL data `0x1439D8`, 56-byte entries: runtime slot, read/unlock/snag/purified/encounter/hint flag IDs; `battle_range_801ED640.c` getters |
| Snag location hints | Original action lists at common REL `0x144F10`; last matching condition wins as in `fn_801EE544`. Saved encounter location uses `fn_801EEF40`; floor label uses `floorDataBiosGetPtr` / `fn_8011396C`. |
| Field callbacks | Original mail 23/24 callbacks `0x05960018` / `0x05960019` set `0x0ADB` / `0x0ADA` via native `0x4E`. Existing field handling supports those calls. |
| Inventory | Original hero pockets: counts 20/43/16/64/46/3; offsets `0x780/0x7D0/0x87C/0x8BC/0x9BC/0xA74` relative to hero `0x70` |

Read actions validate first, then operate on a temporary 122,832-byte body.
Only successful transactions replace the live bytes. Mail callbacks are queued
before the next field tick; if commit fails, the queued task is cancelled.
Opening letters never invokes the disk save service. Original read indicators,
memo flags, registrations and unknown save bytes retain their separate meanings.

## Controls and verification

D-pad/Circle Pad navigates; A opens/confirms; B returns.

The stylus works on every page. Pressing a row, hub button or letter
highlights it (cursor sound); lifting the stylus on the same item does what A
does there, and sliding off first cancels. Option and search rows step their
value, the tone list auditions on the first tap and keeps a tone tapped again,
and a detail page's text panel acts as A (a read Pokémon summary turns to its
next tab). The **BACK** button in the bottom-right corner, drawn in the hub
buttons' green style on every page, sends exactly the B edge: one page back, a
3D model closed first, the menu closed from the hub. The footer's `B:` hint is
left to it. Hit boxes cover each drawn row's full pitch and the hub's cells
meet, so no tap between two items is lost. Menu moves, decisions and cancels
play the original UI sounds 0x23, 0x24 and 0x25 (`pda_range_80037158.c`'s
window key handler) from the prepared `boot/battle3d/sfx.c3s`; without that
pack the menu is silent. `c3_n3ds_poll` folds the HID touch ring
(`touch_ring.h`), so a tap that starts and ends between two ~17 fps field
frames still arrives. `tests/test_pda_touch.c` checks the hit boxes against
the drawn layout on every page, Back against B on every page, taps and the
ring folding. L/R pages lists,
changes bag pockets, changes Pokémon summary tabs or moves between letters.
Mail X sorts and Y opens alert tones; Y replays the highlighted tone. Memo X sorts and Y opens
two-type/color search; source-unregistered records do not appear in those
filtered/height/weight results. A advances long text; X views an attached photo.
On item details and party summaries, X opens actions. A party summary shows
its Pokémon's 3D model on the top screen as soon as it opens, as the original
menuPokemonStatus does; Up/Down step to the previous/next party member on the
same page and the model follows. Y hides or shows that model (kept for the
rest of the menu). On Memo or Snag details Y opens/closes the model and B
closes it first. The C-stick orbits it (a 3DS extra; the original has no
rotation input). Item quantity and move/evolution prompts use D-pad and A/B.

`tests/test_pda.c` uses the existing synthetic card fixture plus a clearly
synthetic PDA pack. It checks list bounds, unlocks, registration preservation,
29-hint read plans, atomic failure, idempotence, sort/tone persistence,
navigation, options rollback/apply, save/exit events, pagination, canaries,
byte-preserving rendering and explicit save/reload. Preparation tests cover the directory/digest, raw message extents/controls and CMPR photo
tile order/transparency. Field-story tests cover queued/cancelled menu callbacks.

Optional original-input checks also decode all 32 sender/subject/body sets,
apply all 32 read plans to a disposable fresh body, resolve all 48 snag hints,
execute both original callbacks and inspect a captured real GCI without writes.
The real GCI check preserved the complete card file and all 122,832 live bytes.
Populated preview screenshots use an explicit disposable **demo fixture**;
fresh-state previews show the actual empty mailbox and source memo lock.

```sh
make build/render_ingame_menu_preview
./build/render_ingame_menu_preview /private/ui.c3ui /private/pda.c3pd \
  /private/newgame.c3g /private/output
# Explicit populated fixture, no GCI loaded or saved:
./build/render_ingame_menu_preview /private/ui.c3ui /private/pda.c3pd \
  /private/newgame.c3g /private/output --demo
```

Host screenshots use the production controller, save accessors and raster
views. Physical menu spacing/readability passed on October 26; the bounded
[viewer and ringtone SDK lifecycle follow-up](evidence/pda-preview-audio-hardware-2026-10-26)
also passed with unchanged save bytes. HOME/sleep behavior, frame-time/memory
measurements and full visual/audible parity remain separate acceptance gates.

## Private model and ringtone preparation

Model preparation reuses the existing pinned HSD importer and NumPy geometry
pipeline. Select original internal species IDs, for example the two starters:

```sh
python3 tools/prepare_pda_models.py --files /private/disc/files \
  --common /private/disc/files/common_rel.rel --dol /private/disc/sys/main.dol \
  --parser vendor/hsd-importer --output /private/stage/pda/models \
  --species 196 197
python3 tools/prepare_ringtones.py --source /private/disc/files \
  --dol /private/disc/sys/main.dol --output /private/stage/ringtones
```

Copy `pda/models/<species>/` to `sd:/3ds/Colosseum3DS/pda/models/<species>/`
and `ringtones/audio.c3u` to `sd:/3ds/Colosseum3DS/ringtones/audio.c3u`.
Keep their provenance manifests with the private prepared assets. Missing
assets produce a recoverable notice and preserve the selected detail page.

Ringtones retain the original MusyX arrangements, instruments, sample loops,
volume/expression automation, source ADSR controllers and release envelopes.
The offline rendition downmixes the original dry stereo buses to the existing
mono PCM format and uses linear resampling; DSP filter/job timing and global
master-fader behavior have not been claimed identical to retail hardware.
Tone playback owns the existing NDSP player while the menu is open and closes
before field/battle/movie audio resumes.

The prepared preview set covers the starters and 47 of the 48 Snag List
species. Metagross (internal species 400) requires GX emboss bump mapping:
light-displaced tangent/binormal UVs and an unclamped intermediate are outside
the current native renderer. Spinda's source PID texture synthesis is
implemented and tested, but its five-stage material chain remains unsupported
by the viewer. Unown's saved-form binding is also guarded. These cases produce
explicit notices; their models/materials are not silently substituted or
stripped. A species without a prepared PDA model uses its battle model pack instead
(`boot/battle3d/index.c3n` and its `pkx*.c3t`, the same packs the 3D battles
load), with the PKX idle entry 0 looping. The battle index carries no shiny
filter, so that source keeps normal colours; Unown/Spinda/Metagross draw as
they do in battle. A summary model that cannot load leaves the field on the
top screen without a notice (Y asks again and shows why).

## Summary model framing

`menuPokemonStatus` (decomp `gbaCommunication.c`, `fn_8009769C` →
`menuModelInit` 200×180 → `fn_80109C88`; framing `fn_8010AB00` in
`gs_range_80109C88.c`) turns the model once by (−0.0873, 0.2618, 0) rad,
tipped back 5° and turned 15°, with no auto-rotation, and puts a 35° camera
on +Z at the model's centre height, 0.8 × max(width, height) / tan 17.5°
away. `pda_preview.c` uses the same pose, lens and distance for both sources.
The original's window crops a deep model; the full top screen does not, so a
model whose bounding box would leave the screen in that pose moves back until
it fits. Battle packs are framed on their idle loop sampled at 16 points. Not
reproduced: the size-class scale (`fn_801DAC24`), `memoGetScaleAngle` and
the shadow aura id (0x25/0x87) the original applies to Shadow Pokémon.
`tests/pda_battle_preview_native.c` checks the idle-clip choice in
`make test`; given a prepared battle3d folder it opens, animates and frames
every indexed species.

Inventory tests cover source item metadata, multi-move learning, evolution
decline, Shedinja, held-item transfers, reusable flutes, shadow friendship,
Cologne DP and Hyper Mode. The opt-in `test_inventory_real` harness loads a
captured GCI, modifies only a decoded disposable copy, saves to `/tmp`, reopens
it and compares all unrelated bytes. It also verifies the input card file is
unchanged. Source texture-routing and real-model animation probes cover shiny
selection, source RGBA channels, camera bounds and busy-renderer ownership.

Implementation is concentrated in `src/inventory.c` and the inventory-only
transaction in `src/game_state.c`; `platform/3ds/ingame_menu.c` owns the menu
and prompts. `field_scene.c` coordinates the existing renderer and audio
owners with `pda_preview.c` and `pda_audio.c`. Preparation lives in
`prepare_pda.py`, `prepare_pda_models.py` and `prepare_ringtones.py`. Existing
stat calculation, card saving, GPU ownership and NDSP playback are reused.

A medicine used on a Pokemon in Hyper Mode says 0x424D. A cologne tells what it
did (`fn_80022B3C`): how it was used, 0x3AF7, 0x4277 when Hyper Mode ended, and how
far the door to its heart opened. An ordinary Pokemon gets the first two only.
