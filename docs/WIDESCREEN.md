# Widescreen

The game can be shown wider than the SNES's 256 pixels, to fill a 16:9 (or
any) window. It's an opt-in layer: with it off, the faithful renderer and the
game are exactly as before. Even with it on, **the game itself is unchanged**:
it still runs its 256-pixel view, and the extra columns are drawn from the
game's own data. Game state with widescreen on and off is identical
(WRAM compared after 3,000 frames of random play on several levels).

## Using it

- Desktop: on by default, widening to the window's shape; **F6** toggles it.
  `KAW_WIDE=off | fit | <pixels per side>` sets it from the environment.
- Web: the **Widescreen** checkbox (on by default, remembered) makes the stage
  16:9; in full screen it follows the screen. On phones in landscape the stage
  stays 4:3 because the on-screen controls use the sides.
- `kaw-headless -W <pixels>` renders that many extra pixels per side (and
  screenshots are that much wider).

Up to 128 extra pixels per side (512 x 224 in all, about 2.3:1 with square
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
- **Units in the margins.** Right after the sprite pass (`0F:ECAD`, called
  from `0E:8265`, `0E:E522`, `0E:E957`), the layer walks the active objects
  like `0F:F400` does, read-only, and keeps the sprites the game culled that
  fall in the margins: the same part tables (`00:93B3` / `00:BE66`), the same
  y cull, screen-fixed parts skipped. The list goes to the core when the game
  uploads OAM (`00:827D`), so it stays in step with the OAM sprites. It needs
  the translated code on (the default); with `-N off` the margins show the
  level without the culled units.
- **Level ends.** Past the ends of the level the margins show the parallax
  background. Sliding the picture to stay inside the level was tried and
  dropped: status bar icons are sprites on the same lines as units, so they
  can't be kept still while the level slides.

## Testing

- `tests/regress.sh` still checks the faithful frames (widescreen off), and
  checks that widescreen leaves the game unchanged: the same random play on
  two levels with `-W 0` and `-W 96` must end with the same WRAM
  (`kaw-headless -S` prints its hash).
- `node tests/web/wide.cjs build-web rom/kaw.sfc work/web`: plays into a
  level in the browser with widescreen on, checks the side columns hold
  picture, turns it off and checks the stage is 4:3 again.
