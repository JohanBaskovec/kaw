# Widescreen and zoom

The game can be shown wider than the SNES's 256 pixels, to fill a 16:9 (or
any) window, and zoomed in and out smoothly (see **Zoom** below). It's an opt-in layer: with it off, the faithful renderer and the
game are exactly as before. Even with it on, **the game itself is unchanged**:
it still runs its 256-pixel view, and the extra columns are drawn from the
game's own data. Game state with widescreen on and off is identical
(WRAM compared after 3,000 frames of random play on several levels).


**Drawing less:** under the zoomed view the PPU draws only the status bar
lines (`KAW_HUD_SPLIT` on: the view draws the level from the game's data),
and frames that run between two screen refreshes (above ×1) draw nothing
(`snes_set_draw_lines`, set by the front end each frame; the core draws
everything by default, so headless runs and frame hashes are unchanged).
## Using it

- Desktop: on by default, widening to the window's shape; **F6** toggles it.
  `KAW_WIDE=off | fit | <pixels per side>` sets it from the environment.
- Web: the **Widescreen** checkbox (on by default, remembered) makes the stage
  16:9; in full screen it follows the screen. On phones in landscape the stage
  stays 4:3 because the on-screen controls use the sides; with Touch input
  (no on-screen pad) in full screen it takes the whole screen, at its shape.
  In full screen on a phone the page's settings bar is hidden (they're all in
  the game's Options menu but the speed).
- `kaw-headless -W <pixels>` renders that many extra pixels per side (and
  screenshots are that much wider); `-Z ZOOM:FRAME:PATH.png` saves a zoomed view.

Up to 128 extra pixels per side (512 x 239 in all with the game's overscan, `docs/ARCHITECTURE.md`, about 2.3:1 with square
pixels). Only gameplay is widened: title, menus, map screens and level intros
stay 256 wide, centred. The status bar always stays 256 wide, centred.

## How it works

### Core (`src/core`, generic)

`snes_set_wide(s, extra)` makes the PPU render each line `extra` pixels wider
on both sides into a second framebuffer (`snes_wide_framebuffer`). The line
renderer's buffers simply cover x = -128..383; with `extra = 0` it draws
x = 0..255 exactly as before (the frame-hash regression test is unchanged).

The SNES only holds the visible window of a level in VRAM, so the game layer
provides, through `snes_set_wide_hooks`:

- `line_wide(line)`: whether a line is widened (else black side bars);
- `bg_source(layer, line)`: per layer and line, where the margins' tiles come
  from: a tilemap in memory, or nothing; optionally the middle columns too,
  and tilemap entries to hide;
- `snes_set_wide_sprites`: extra sprites with a full-range x (OAM x stops at
  255), drawn below the OAM sprites.

### King Arthur's World (`src/game/wide.c`)

Found while building it:

| Layer | Use | Widescreen |
|---|---|---|
| BG1 | status bar frame (lines 168-224); above it, a black frame around the play area that hides the scroll edges | the black frame is hidden (tiles `$3455`, `$3456`, `$7456`); nothing in the margins |
| BG2 | the level, lines 1-180 | drawn from the WRAM map, middle included (see below) |
| BG3 | parallax background (camera / 4), 512 px wide | wraps, as on the SNES |
| OBJ | units and effects | the game culls objects outside x -18..253; the culled ones are added from their object records |

- **The level layer.** The level map is in WRAM at `7E:2000`: 256 x 64 tiles,
  one SNES tilemap word per 8 x 8 tile. Each VBlank (at `00:80E2`) the game
  copies the visible rows straight from the map into BG2's 32 x 32 tilemap
  (`$7C00`) and fine-scrolls it with HDMA. Screen pixel (x, line) is map pixel
  (A0 - 4 + x, A4 + line), with dp `$A0`/`$A4` as they are at that VBlank. The
  widescreen layer copies the map at the same moment (the game edits the map
  during the frame) and draws BG2 from that copy. After the upload (at
  `00:827D`) it checks that VRAM holds the window it expects (98% of rows
  0-21); otherwise it doesn't widen. Tilemap rows 23 and up hold status bar
  tiles, not map rows, so they're left out of the margins. Drawing the middle
  from the map too removes a 4-pixel gap the SNES shows at the left edge when
  the fine scroll is small.
- **Gameplay** is recognised by the game's VBlank handlers: dp `$00` =
  `00:8045` and `$02` = `00:80DB` (pause included; the BG2 window stays valid
  while paused because VRAM doesn't change).
- **Units in the margins.** As the sprite pass starts (`0F:ECAD`, or its
  second entry `0F:ECA7`), the layer walks the active objects like `0F:F400`
  does, read-only and in the same order (it alternates between two orders,
  `7F:65F9`), and builds every object's sprites: the same part tables
  (`00:93B3` / `00:BE66`), screen-fixed parts in screen coordinates. It must
  run before the pass, not after: drawing advances each object's animation
  pointer (`$2E`), which then points at the next frame (or, for some objects,
  at data that isn't a part list). The sprites the game culled that fall in
  the margins go to the core when the game uploads OAM (`00:827D`), so they
  stay in step with the OAM sprites.
- **Level ends.** Past the ends of the level the margins show the parallax
  background. Sliding the picture to stay inside the level was tried and
  dropped: status bar icons are sprites on the same lines as units, so they
  can't be kept still while the level slides.

The one exception is the SNES Mouse's pointer when it's over the whole
window (docs/MOUSE.md): to draw it, the layer briefly changes the pointer
object during the sprite pass and puts it back as the sprites are uploaded.

## Zoom

Mouse wheel, **=** / **-** (desktop), the **− 1× +** buttons or pinch (web)
zoom between 0.5× and 4×; **0** / **1×** goes back to normal size. The zoom
eases to its new value, and pivots on the leader: the point under the
leader stays where it is. The pivot is taken when the zoom starts to change
and held, as a point of the screen, while the zoom stays put, so the view
moves only as the game's camera does: with the camera held (mouse &
keyboard's free camera, or a troop walking off while the camera stays) a
walking unit doesn't drag the zoomed view along (it used to, the opposite
way when zoomed out). With the free camera, or the leader off screen, the
pivot is the middle of the screen. The view is kept inside the level (the game's
camera limits `$55`/`$57`, the map's top and bottom), so zooming out near an
end slides the view rather than showing what lies beyond. Below the map
(beside the status bar) its last four tile rows repeat, so the ground goes
on. The status bar stays at its normal size, at the bottom.

During gameplay the picture is drawn this way at every zoom, 1× included
(unless widescreen and zoom are both off, which shows the original picture).
At 1× it is pixel for pixel the game's own frame in the middle 256 columns
(checked: zero differing pixels over 196 frames on four levels), plus the
level beside the status bar and a smoothed camera (the game moves its camera
in steps at 30 frames a second).

How it's drawn:

- **Core: view renders** (`snes_render_view`). The PPU state (registers,
  VRAM, CGRAM) is captured as a play line (100) is drawn, and every line's
  backdrop colour is kept (the sky gradient comes from HDMA). A view render
  then draws any rectangle of screen coordinates from that capture, beyond
  256 x 224 in every direction: the BG layers through the game layer's
  `bg_source` (asked with `src->view` set), sprites from a list with 16-bit
  positions. The line buffers take up to 2048 columns.
- **Game layer** (`kaw_zoom_*` in `src/game/wide.c`): BG2 from the map
  snapshot (any row), BG3 wrapping as on the SNES, BG1 left out (it's the
  status bar); every object's sprites (the full list above, culled or not),
  with screen-fixed sprites from line 160 down kept for the status bar.
  `kaw_zoom_render_hud_top` draws the status bar's top edge (lines 168-180:
  BG1 and those sprites, transparent elsewhere); lines 181-224 come from the
  normal frame. `kaw_zoom_view` places the view (pivot, bounds).
- **Front ends** draw the view into a texture covering what's visible,
  scale it sharply on the GPU (nearest up to a whole multiple in a render
  target, then linear for the fractional rest, so pixels stay crisp without
  shimmering), and put the status bar on top.
- **Speed**: a view render at 0.5× in 16:9 (684 x 448 game pixels) takes
  about 5 ms on one desktop core (a tile row is decoded once per 8 pixels,
  colours come from a table, the sub screen is only worked out when colour
  math needs it); the web build keeps 60 fps at every zoom in headless
  Chromium.

## Testing

- `tests/regress.sh` still checks the faithful frames (widescreen off), and
  checks that widescreen leaves the game unchanged: the same random play on
  two levels with `-W 0` and `-W 96` must end with the same WRAM
  (`kaw-headless -S` prints its hash).
- `node tests/web/wide.cjs build-web rom/kaw.sfc work/web`: plays into a
  level in the browser with widescreen on, checks the side columns hold
  picture, turns it off and checks the stage is 4:3 again.
- `node tests/web/zoom.cjs build-web rom/kaw.sfc work/web`: zooms out and in
  with the buttons, checks the zoom level, the picture at each zoom and that
  the game keeps 60 fps.
- `kaw-headless ... -W 72 -Z 0.5:3000:out.png` saves the zoomed view as the
  front ends compose it.
