# Original UI on the bottom screen

The [in-game menu and P★DA](ingame-pda.md) now add save-backed Mail, Strategy
Memo, Snag List, party details, inventory, trainer and Options pages. Install
the new private `pda.c3pd` pack using that guide.

The bottom screen now renders graphical title prompts, main-menu cards, name
entry, Continue, Options, field dialogue and choices, pause/party/save pages,
battle commands, targets, HP and battle messages. Battle text and the old
development HUD no longer duplicate that information on the top scene.

PRESS START uses a larger version of the menu's rounded blue button and glove
cursor. PP and HP values align to the right by measured glyph bounds, including
the battle/field status panels, target selection and party list.

The title heading is centered using measured glyph bounds and drawn at 125%.
Blue EXP bars show saved progress for the currently supported ordinary Umbreon
and Espeon in battle, field and party views. Total EXP comes from save offset
`0x5C`; both species select original growth bank 0, whose levels 1–100 were
checked against the pinned DOL table at `0x8035E940` (level cubed). The interval
matches `pokemonToMenuPokemonStatusSubBar`: current EXP minus the current-level
threshold, divided by the difference to the next-level threshold. Values are
clamped to the bar; level 100 has an empty track and MAX in labelled views.
Other species and shadow records omit the EXP bar until their growth/heart-gauge
metadata is supported. Battle previews display the saved total and do not award
or persist EXP. This needs no replacement of the existing `ui.c3ui` asset pack.

This uses actual GC6E01 Story/Battle/Options/Quit artwork, glove cursor, PRESS
START art, window/HP frames and proportional font, rearranged for 320×240. It
does not port the GS window engine, animated transitions or full glyph/control
repertoire, and does not establish retail pixel parity. Menu events, naming,
save confirmations, legal moves and nonpersistent battle boundaries are retained.

## Prepare the private artwork

No original artwork/font bytes are embedded in the executable or committed.
Use the same GC6E01 revision 0 inputs as the other preparation tools:

```sh
python3 tools/prepare_bottom_ui.py \
  --main-dol /absolute/path/disc/sys/main.dol \
  --files /absolute/path/disc/files \
  --output /absolute/path/private/ui.c3ui
```

Copy `ui.c3ui` to `sd:/3ds/Colosseum3DS/boot/ui.c3ui` alongside the existing
`menu.c3u`, title, field and battle packs. Preparation needs only Python's
standard library. It refuses existing outputs, checks the exact DOL hash and
sizes/SHA256 hashes of `common.fsys`, `fight_common.fsys` and `topmenu.fsys`,
and writes a provenance manifest. The pack is 791,464 bytes, loaded once into
ordinary heap; it adds no linear/GPU allocation.

Pack version 2 (November 16, 2026) appends an eleventh sprite, `C3_UI_BALL`:
the small shaded red/white Poké Ball beside the dark and grey party balls in
`common.fsys` member `0x00EE1200`, crop (198, 4, 16×16). The top-screen loading
indicator (`c3_n3ds_top_loading`) spins it at 3× (48 px) with bilinear
sampling above a progress bar, drawn by the CPU into the top framebuffer with no
GPU state. Version 1 packs (790,424 bytes, ten sprites) still load; with them,
or with no pack, the indicator falls back to the earlier ring of dots. The first
ten sprites and the font are byte-identical between the two versions.

The font comes from DOL address `0x8027A500`, registered by `main.c` through
`GSmsgFontOpen`, followed by font 0's bank at `0x802BD260`, which `main.c`
opens next and `GSmsgFontOpen` chains behind it (the star in P★DA, the wave
dash, the ellipsis, a few kanji); a code in both comes from the first bank, as
`gs_msg.c`'s lookup walks them in order. Two glyphs only a floor font holds
(`floorReadFontPostFunc`) are added for every floor: the note ♪
(`D2_magma_2.fsys` member `0x02850C00`) and the box □ (`M3_out.fsys` member
`0x01E90C00`). `gs_msg.c` establishes its bank layout, variable advance,
vertical bearing and linear I4 coverage. Preparation preserves the bearing and
averages 2×2 coverage for the smaller display. Version 3 packs append the
font's 374 non-ASCII glyphs (accented letters, gender signs, arrows, kana,
full-width forms, the star and wave dash) as a code-sorted table; the text box decodes UTF-8 and the
message decoder's colour markup ([systems-lane.md](systems-lane.md)).
Printable ASCII is supported in every version;
the source bank lacks curly braces, which display as question marks. Existing
message packs retain their reviewed ASCII conversion. GS formats `0x90` and
`0x45` map to RGB5A3/RGBA8 through `gs_texture.c`; preparation untwiddles the
original 4×4 tiles and crops the selected artwork.

If the optional pack is absent or invalid, the application draws plain graphical
windows with libctru's existing font and text menu labels. The boot trace records
`bottom_ui original_assets=0`. Loading checks every sprite/glyph extent before
exposing the borrowed bytes to drawing code.

### Field dialogue on the top screen

Field and story messages and the field Yes/No window now draw on the top
screen over the 3D scene, as the original draws them. The bottom screen
does not change: it keeps the field's idle P★DA hub (header bar, WES /
money / time, the eight buttons, "Tap an item  X / START: menu"), exactly
as when no message is open. Its buttons stay shut while a message is
open: a tap anywhere advances the message like A (and is dropped while
the page still types), and X / START do nothing. During the Yes/No
choice a tap does nothing; D-pad, A and B answer it on the top window.
Once the message closes, the hub works as usual. The port's own texts
(save and leave prompts, an unplayable battle's reason, shop, PC,
naming, P★DA, battle) stay on the bottom screen.

The window follows the original code:
- **The box:** `winMsgDraw` (menu `0x40`, item `0x66` at 53,303 535×121)
  calls `fn_8001EC08`. That draws an untextured black box at half the
  window alpha (`0x7F` when open) around the item rect. It is solid for
  15 px past the rect and fades to nothing at 30 px.
- **The text:** font 0, white, with no shadow, from the pen at (53,299).
  A page holds 4 lines at a 33 px pitch.
- **Typing:** one character per 1/60 s (`fn_800FC7E0` loops `frameDelta`
  times). A/B (and taps) pressed while a page is still typing are dropped,
  as `winMsgButton`'s presses reach only KeyWait/KeyEnd.
- **The next-page arrow:** window sprite `0xB9`, drawn only at a KeyWait
  (control 03, `\f` in the decoded text). It sits 2 px right of the pen
  and bobs 8 + 4·cos(πt/25) px below it.
- **The field Yes/No window:** native 0B opens menu `0x12` at (50,200).
  It draws a black fill (sprite `0x155`) at item alpha `0xB3`, then YES
  and NO, then the frame (sprite `0x156`). The cursor (sprite `0x157`)
  sits 35 px left of the chosen answer.

All of it is placed in the original 640×480 menu space at half scale. That
is the scale of the pack's font, so the messages' hard line breaks still
fit. The menu space maps to the top screen's central 320×240 (x 40–360).
The CPU rasterizes the window into a premultiplied RGBA layer
(`C3_UI_RGBA8`) only when its page, typing, arrow bob or choice changes.
`c3_stage_renderer_set_ui_layer` uploads the layer's 128 rows (y 100–227)
after `FrameBegin` and draws them 1:1, after the fade.

Pack version 4 adds the three sprites. They are not in an archive:
`menuInit` registers GS textures stored in `main.dol`:
- `0x031A1200` at `0x803156E0` (156×103 RGBA8): crop (32,63) 18×19 is
  the arrow.
- `0x06221200` at `0x803254E0` (186×87 RGBA8): crop (2,2) 151×83 is the
  frame, and crop (155,1) 30×23 is the cursor.

Preparation stores these three at half size (2×2 alpha-weighted average).
The first eleven sprites and the font are unchanged. Version 1–3 packs still
load: the window then uses the older arrow, panel and glove. Without any
pack (or if the top layer cannot be set), field dialogue stays on the
bottom screen with its area header, and taps on its YES/NO box pick the
answer.

Not ported yet:
- the window's 2-frame fade-in and 5-frame fade-out;
- the talk blip sound (control 54 / the `sound` argument);
- the original's YES/NO in font 1 (18×18): the pack's font 0 is drawn
  instead, slightly larger.

Previews:

```sh
./build/render_bottom_ui_preview private/ui.c3ui private/top.ppm top-dialogue [backdrop-400x240.ppm]
```

The previews are `top-dialogue`, `top-typing` and `top-choice`. The bottom
screen that goes with them is the idle hub, written as `hub-idle.ppm` by
`render_ingame_menu_preview`.

### Place names

The area header (field P*DA panel, save prompt, Continue screen, loading
notice, shop) shows the original place name of the floor: the message its
lifecycle-table record holds at `+0x24` (common REL125 data `+0x8BCF4`, read by
`fn_80115840` for the P*DA location text). Prepare the private pack and copy
it to `sd:/3ds/Colosseum3DS/boot/place_names.c3pn`:

```sh
python3 tools/prepare_place_names.py --disc /absolute/path/disc \
  --output /absolute/path/private/place_names.c3pn
```

The names stay UTF-8 (e-acute and the gender signs draw with the original
font's glyphs). Without the pack, or for floors whose record names no place
(menus, the world map), `c3_floor_label` falls back to the profile labels in
`src/floor_profile.c` and `AREA %03X` for surveyed floors.

## Rendering and input ownership

`src/bottom_ui.c` clips CPU drawing against host RGB8 or rotated BGR8/RGB565.
`bottom_screen.c` selects the actual libctru framebuffer format and borrows the console
font as fallback. It owns no C3D frame, swap, shader, render target or linear
allocation. Existing scenes retain top-screen submission and lifecycle handling.
Console diagnostics remain available for early failures and development probes.

`game_menu.c` draws menu pages; `game_ui_views.c` holds field/battle layouts,
shared unchanged between host previews and runtime. Rendering does not modify
game, story or battle objects. HP uses the presentation event interpolation
previously used by the top development HUD. Field messages paginate locally:
A/B show the next page before reaching the VM; choices become active on the
final page. Battle effect timing remains with the presentation controller.

## Preview and verification

```sh
make build/render_bottom_ui_preview
./build/render_bottom_ui_preview /private/ui.c3ui /private/menu.ppm 0
./build/render_bottom_ui_preview /private/ui.c3ui /private/dialogue.ppm dialogue
./build/render_bottom_ui_preview /private/ui.c3ui /private/battle.ppm battle
```

The tool accepts menu page numbers 0–9 and `title`, `field`, `dialogue`, `choice`,
`save`, `party`, `battle`, `event`, `target`, `result`. Fixture text/values are
synthetic; artwork and raster/layout code are identical to runtime. PPM output
requires no imaging dependency.

On October 25, 2026, `make test` passed 39 C executables and 340 Python tests
(67 environment/private-input skips). UI checks cover bounded pack loading,
transactional rejection, framebuffer orientation/channels, clipping/canaries,
all menu/scene pages, HP width, pagination/choice masking and immutable state.
Six Python tests cover texture formats/alpha, crop order, DOL mapping and pack
bounds. Existing 47 menu behavior checks also pass. The UI target passed ASan,
UBSan and GCC `-fanalyzer`; normal and boot-only ARM targets compile with
`-Werror`. Host visual checks establish source-art reflow and lack of overlap.
On October 26, 2026, the updated build was installed and readback-verified on
the physical New 3DS. P★DA, Pokémon and Items spacing passed using the real
save; the captured save file remained byte-identical after exit. This run
exposed `consoleInit` selecting RGB565: the raster now writes two bytes per
pixel in that mode, with orientation, alpha and buffer-bound regressions.
Completed frames are assembled in a 230,400-byte CPU buffer before publication
to avoid exposing the long raster pass on the live single-buffered screen.
Host publication tests check both formats, canaries, cancellation and format
changes; the full host suite and both ARM targets pass. HOME/sleep acceptance,
frame-time measurements and full model/audio parity remain separate checks.
