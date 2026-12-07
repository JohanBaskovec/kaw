# Architecture

Planned design. Details marked *(to verify)* depend on the ROM analysis in milestone 1.

## Approach: translation plus hardware reimplementation

There are two well-known ways to bring a console game to native code:

- **Static recompilation ("recomp")**: a tool translates the machine code into C
  automatically. This approach is popular for N64 games (e.g. Zelda64Recomp).
- **Reverse-engineered port**: the game logic is rewritten as readable C that
  behaves exactly like the original (e.g. snesrev's `zelda3`, `smw`).

SNES code is harder to translate automatically than N64 code, for two reasons:

- The 65816 CPU switches accumulator and index register widths (8/16-bit, the
  M/X flags) while the game runs, so the same bytes can mean different instructions.
- Games make heavy use of indirect jumps through tables, and mix code with data.

So this project combines both: tools do as much of the translation as possible,
then the output is cleaned up by hand into readable C.

```
┌──────────────────────────────────────────────────────────┐
│ Game logic (C, translated from 65816)                    │
├──────────────────────────────────────────────────────────┤
│ Hardware layer                                           │
│  PPU (graphics) · SPC700+DSP (sound) · DMA/HDMA · input  │
│  + Native renderer (milestone 5)                         │
├──────────────────────────────────────────────────────────┤
│ Platform layer (SDL)                                     │
│  Windows · macOS · Linux · Android · Web (Emscripten)    │
└──────────────────────────────────────────────────────────┘
```

## Current implementation

The "game logic" layer is translated C (milestone 3, `docs/TRANSLATION.md`):
along every test and recorded playthrough, no original instruction runs in
normal play. The original 65816 code, run by the core's interpreter, is
faithful mode, verify mode's reference, and what runs on paths no test or
recording has reached (each new recording can find some: the real world's
first ones did).

| Piece | Status |
|---|---|
| 65816 CPU | Complete instruction set, emulation/native modes, decimal mode, per-access bus timing (`src/core/cpu.c`) |
| Memory / I/O | LoROM map, WRAM + port, multiply/divide, NMI/IRQ, auto-joypad, open bus (`bus.c`); WRAM starts filled with `$55`, as in MAME and snes9x (the game reads some of it before writing it) |
| DMA / HDMA | All transfer modes, indirect HDMA (`dma.c`) |
| PPU | Scanline renderer: BG modes 0–7, sprites, windows, color math, mosaic, brightness; hi-res/interlace rendered at 256 px (unused by the game) (`ppu.c`) |
| APU | SPC700, timers, ports; boot protocol implemented in C with the real loop's timing instead of Nintendo's IPL ROM (`apu.c`) |
| DSP | BRR voices, ADSR/GAIN, noise, pitch modulation, echo + FIR; interpolation kernel computed rather than the hardware table (`dsp.c`) |
| Input | Joypad and SNES Mouse (32-bit report, sensitivity cycling) (`input.c`) |
| Front ends | SDL3 desktop + web (same `main.c`), headless runner |

**Speed-up with music at normal speed:** the game only *sends* commands to the
sound processor during play (it never waits for replies, except while uploading
data between levels). So when sped up, the core runs the APU on real time
(`snes_audio_run`, driven by the front end) instead of with the CPU: commands are
queued and delivered in order, and a CPU read of the APU ports re-locks the two
clocks for the upload. Checked: at ×2 the game shows identical frames at the same
frame numbers as at ×1, and the music's beat period is unchanged. At ×1 the APU
stays locked to the CPU, so faithful mode is untouched.

Performance: about 9× real time on one core of the cloud container, so there's
plenty of headroom for phones and browsers.

## Verification

Milestone 2 verified the core against MAME: screenshots at the same frame
numbers with the same inputs (gameplay frames are pixel-identical), and audio
loudness/spectrum (`tools/compare/`). A frame-hash regression test
(`tests/regress.sh`) guards against changes.

For milestone 3, the interpreter itself is the reference: in verify mode
each translated function's original runs next to it from the same machine
state, and the results (registers, all of memory, I/O) are compared at every
call; the first difference points straight at a translation bug. The run
continues from the original's result with the original's timing, so recorded
input sessions replayed that way stay frame for frame on the original's run
and are regression tests (`docs/TRANSLATION.md`, "Verification"). This works
only because the interpreter is kept, so the faithful paths must always
keep working.

## Renderers

### Faithful renderer (PPU reimplementation)

Draws exactly what the SNES would: 256×224, from emulated video memory (VRAM),
background layers and sprites. Used for verification and for players who want
the original look.

**Overscan:** in its levels the game turns on the SNES's 239-line mode
(`$2133` bit 2 = 1, written as `$04`; the menus use 224). The status bar's
bottom row, the troop counts under the boxes of the tent's panel, is on
lines 225-232. The core shows lines 1-239 then, and vertical blank (and
the NMI) starts at line 240 instead of 225. The mode is taken as each frame
starts. The front ends always show 239 lines, the picture at the top:
224-line screens get black lines below, as on the hardware, where overscan
only adds lines at the bottom. Checked against MAME: the frames' first 224
lines are unchanged (the game runs the same with vertical blank at 240), and
the new lines show what MAME shows.

### Native renderer

The SNES keeps only a small window of the level in VRAM and loads new strips as
the camera scrolls. Zooming out or widening the view past that window would show
garbage. The native renderer avoids this by drawing **directly from the game's
map and unit data**, which enables:

- **Widescreen at any aspect ratio**: just a wider view of the map.
- **Smooth zoom**: any view size, with sub-pixel camera movement.
- **Editor preview**: the level editor uses the same renderer.
- **HUD as a separate layer**: drawn sharp and correctly sized regardless of zoom.

Pixel art at fractional zoom shimmers. The fix is to draw at a whole-number
scale, then smoothly filter down or up to the final size.

### Widescreen (done)

Implemented as a layer over the faithful renderer, without changing game
logic: the core renders wider lines and asks the game layer where the extra
columns come from (the level from the WRAM map, units the game culled from
their object records). Off-screen units keep updating, so nothing is frozen.
Details: [WIDESCREEN.md](WIDESCREEN.md). Zoom can build on the same pieces.

## Input

- **Mouse**: the game supports the official SNES Mouse (confirmed); the PC
  mouse drives it, captured (pointer lock on the web), and the game's pointer
  follows it 1:1 with the picture. Details: [MOUSE.md](MOUSE.md). Next: an
  optional absolute-cursor mode that places the game's pointer exactly where
  the real mouse is, through widescreen and zoom.
- **Touch** (Android and mobile web): tap = click, drag = pan, pinch = zoom,
  long-press / two-finger tap = second mouse button.
- **Gamepad**: through SDL on all platforms.
- **Keyboard**: mapped to SNES buttons in the game's Options > Keys screen;
  settings are saved. In-game menus (Options, pause): [MENUS.md](MENUS.md).
- All pointer input is mapped through the current zoom and camera.

## Platform targets

All from one codebase.

| Target | Toolchain | Notes |
|---|---|---|
| Windows, macOS, Linux | CMake + SDL | Main development target |
| Web | Emscripten + SDL | Testable in this cloud environment with headless Chromium |
| Android | Gradle + NDK + SDL | APK, sideloaded |
| iOS | possible later | Install restrictions make it less practical |

### Web build constraints

These are hard requirements from the start (also listed in `CLAUDE.md`):

1. **Per-frame main loop.** Browsers forbid infinite loops; the platform layer
   calls a "run one frame" function (`emscripten_set_main_loop`).
2. **Single-threaded.** Threads need `SharedArrayBuffer`, which needs COOP/COEP
   headers that GitHub Pages cannot send.
3. **Audio after a user gesture.** Browsers block audio until the first click or
   tap, so the game shows a "click to start" screen.

Storage on the web: ROM, saves and settings live in browser storage (IndexedDB).
Custom levels are downloaded and uploaded as files.

## Blood (done)

Enhanced mode only, on by default (web toolbar "Blood", desktop F7, saved).
`src/game/blood.c` watches the units (kind 1: the player's troops and
king, enemy soldiers and creatures, the bosses' bodies, unit `$FFFF`, but
level 11's Steam Hammer, a machine; fireballs, cannons, buildings, traps and
machines are other kinds) each game step (from `home.c`'s step hook,
`0E:8236`): health (`$36`) going down is a hit (9 + 3 per point lost, at
most 26 drops), the death handler (`0E:9E04`) a death (56). Drops fly away
from the nearest unit of the other side, fall, and become stains:
on the ground or a wall for the rest of the level. A drop moves a pixel at
a time and stops on the first pixel that's solid: a solid map tile
(attributes `$0107`) where the tile's BG2 picture has a pixel
(`snes_bg_opaque`), so slopes and the tops of rounded tiles catch it where
they're drawn, not at the tile's square; the stain is the last free pixel
before it. It goes if that tile changes (a bridge burnt, a door broken).
A drop can also land on a unit it hits (the stain moves and turns with it;
gone with the unit). A drop hits a unit only on
a visible pixel of its sprites as they're on screen, and a stain on a unit
shows only where its current animation frame has a pixel
(`kaw_object_pixel`: `wide.c` knows each sprite's object; the core's
`snes_sprite_opaque` reads the pixel from VRAM); off screen, its body's box. At most 1600 map stains
(the oldest go), 14 per unit. It only reads the game's memory, so the game
plays exactly the same; the front end draws the dots (`kaw_blood_dots`, game
screen coordinates) through the view, above the status bar, only while the
picture is the level's (`kaw_zoom_ready`: not over the screens after a
level, which still run as the level). Forgotten when a
level loads (`0D:E407`). `kaw-headless -b` draws them on its screenshots.

## Unit info (done)

Enhanced mode only, on by default (web toolbar **Minimap** and **Health
bars**, desktop F8 / F9, saved). `src/game/info.c` reads the game's memory
each game step (from `home.c`'s step hook) and gives the front end:

- **Health bars** over every unit (kind 1, both sides; not troops sent
  home): its health (`$36`) against the most it has had since it appeared
  (a new unit in an object slot starts again); green to red for the
  player's, red for enemies.
- **Troop sizes** over each troop's head (the unit of the group that
  follows no one): `3/5`, its units now (`7E:0729[g]`) against the most it
  has had since it was formed (its class `07:21` changed or it was empty).
  Not shown for a troop that has only ever had one unit: the king (group 6
  isn't a troop), mages, barrel men (classes 4 and 5 recruit one).
- **The minimap**: the level's map (columns within the camera's limits,
  rows with something in them) one pixel a cell, each cell the average
  colour of its tile's picture. Those are worked out once per level (each
  tile word used, rendered side by side with `kaw_render_tiles`, once the
  screen is fully bright; new words as they appear). Units are dots (the
  player's green, the leader lighter, the king white, enemies red), the
  tent a gold block. The front end draws it at the frame's top right
  (36% of its width, 90 to 160 game pixels) with the play area's frame on
  it. With mouse & keyboard or touch, a left press on it moves the camera
  there (`kaw_rts_look_at`: the free camera, as WASD), held it follows the
  pointer; the game doesn't get that press.
- **Room for the minimap** (`kaw_zoom_lift`, `wide.c`): with the minimap
  shown, the view may go above the camera's top limit (16 rows above the
  map) far enough for the level's top to show below it. Zoomed out it does
  so by itself; at other zooms the free camera scrolling up past the limit
  (WASD, the screen edge, a minimap click) raises the view into that room,
  down lowers it first, and it drops once the camera leaves its top limit
  or follows the leader again (Space). Above the map there is only the sky
  colour. The game's own camera and picture are unchanged.

`kaw-headless -b` draws the bars and the minimap on its screenshots and
prints `info:` (troop sizes, damaged bars, the minimap's size).

## Level editor

- Built into the game as a mode, so it reuses the renderer and the mouse input.
- Custom levels are separate files holding only author-created content, never
  original game data.
- Because the code is ours, original limits (map size, unit counts) can be raised.
- Limitation: behaviour that is hard-coded in game code (scripted events, special
  AI) can't be edited until it's turned into data *(scope to verify)*.

## Settings

- **Faithful mode**: original resolution, renderer and behaviour.
- **Enhanced mode**: native renderer, widescreen, zoom, absolute mouse, and so on.
