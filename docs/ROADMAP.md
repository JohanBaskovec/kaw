# Roadmap

This is a large project, weeks to months of steady work, not a single session.
Each milestone ends with something that can be checked.

| # | Milestone | Status |
|---|---|---|
| 0 | Planning and documentation | ✅ Done |
| 1 | ROM analysis | ✅ Done (see `docs/ROM_ANALYSIS.md`); coverage keeps growing |
| 2 | Native boot: desktop and web builds | ✅ Done: the whole game runs natively (still by interpreting its code) |
| 3 | Game logic translated and verified | 🚧 In progress: native-function mechanism, verify harness and profiler done; 32 routines (plus helpers) translated, ~93% of gameplay CPU work (not counting DMA) native (see `docs/TRANSLATION.md`) |
| 4 | Mouse support | ✅ SNES Mouse and mouse & keyboard (RTS-style) controls, desktop and web ([MOUSE.md](MOUSE.md)); feel to check on real devices |
| 5 | Native renderer | ✅ Done, built together with milestone 6: the play view is drawn from the game's map and object data, status bar as a separate layer, pixel-identical to faithful mode at 1× ([WIDESCREEN.md](WIDESCREEN.md)) |
| 6 | Widescreen and smooth zoom | ✅ Done: any window shape, zoom 0.5×-4× (wheel, keys, buttons, pinch), desktop and web ([WIDESCREEN.md](WIDESCREEN.md)) |
| 7 | Android port and touch controls | Not started |
| 8 | Level editor | Not started |

Android (7) could move earlier, right after 3, if playing on a phone is wanted sooner.

**In-game menus (done):** Options in the game's main menu (widescreen, zoom,
full screen, input, music speed, key mapping), a pause menu on Start (Resume,
Options, Main menu; Save / Load greyed until saves exist), faithful mode chosen
before the game starts ([MENUS.md](MENUS.md)). **Saves** (Load in the main
menu, Save / Load in the pause menu) come later.

**Extras done between milestones 2 and 3:** speed control (×1.5/×2/×3, hold to
fast-forward) with the music kept at normal speed, and an on-screen SNES pad for
the web version on touchscreens. The pad is a stop-gap until the touch controls
of milestone 7 (tap, drag, pinch), and stays available as an option after that.

---

## 1. ROM analysis

- ~~Identify the version (region, revision) and record its checksum in `docs/ROM.md`.~~ Done: USA v1.0, LoROM.
- ✅ Map the ROM layout: mapping mode, banks, code versus data, compression.
- ✅ Find the code: entry points, NMI design, main loop, object system, jump
  tables, with M/X flags tracked (≈70% of the code mapped; the rest grows with coverage).
- ✅ **SNES Mouse support confirmed** (driver at `04:C15C`, port 1).
- ✅ Level system: level variable, order, intro texts, resource tables, level map
  format (128×128 tilemap). Decompressor reimplemented byte-exact.
- ✅ Off-screen objects keep updating (good for zoom/widescreen).
- ✅ Findings and the milestone 2 plan: `docs/ROM_ANALYSIS.md`.
- Still open (needed later, not blocking milestone 2): unit placement data,
  tile attributes, password algorithm. See `docs/ROM_ANALYSIS.md` §13.

**Done when:** we know where all the code is, what the main data formats are,
and the plan is reviewed.

## 2. Native boot: desktop and web builds

- ✅ CMake + SDL3, with the platform layer separated from the core (`src/core`
  has no platform dependencies).
- ✅ Per-frame `snes_run_frame()`; the SDL front end uses SDL's callback model.
- ✅ Own SNES core (MIT, from public docs): 65816 with bus timing, DMA/HDMA, PPU
  scanline renderer, SPC700 with a clean-room boot protocol (no Nintendo IPL ROM),
  S-DSP, joypad and mouse ports.
- ✅ No asset extraction needed yet: the core reads the user's ROM directly,
  after checking its SHA-256.
- ✅ Web build (Emscripten 3.1.74): ROM picked locally and remembered in IndexedDB.
- ✅ Verified against MAME: gameplay frames pixel-identical, attract mode within
  1–4 frames, audio loudness/spectrum match. Tests: `tests/regress.sh`,
  `tests/web/smoke.cjs`, `tools/compare/`. CI builds all targets.
- Known approximations: DSP interpolation kernel computed (not the hardware
  table); hi-res/interlace not rendered (the game doesn't use them).

**Done when:** the game reaches its title screen natively on desktop and in a
browser. Result: it goes well beyond that, the whole game is playable.

## 3. Game logic translated and verified

- Translate the game logic into C, using tools where possible.
- Build the **verification harness**: run native code and a reference emulator
  side by side and compare RAM every frame. Report the first frame where they differ.
- Make the translated code readable, with names, structs and comments.

**Done when:** the full game is playable natively, and recorded play sessions
match the emulator frame for frame.

## 4. Mouse support

- Feed the PC mouse into the game's existing SNES Mouse code (if confirmed in milestone 1).
- Add an optional absolute-cursor mode, where the cursor follows the real mouse
  exactly instead of the original's relative movement.
- Use pointer lock in the browser where it helps.

**Done when:** the game is comfortable to play with a mouse on desktop and web.

Status: the SNES Mouse works as on the console (plug in / out any time, the
computer's mouse captured and scaled 1:1 to the picture). The absolute
pointer came as a third input, mouse & keyboard (December 2026): the
pointer where the computer's is, left click selects a unit or the tent,
right click walks the leader to the point, middle drag / edges / WASD
move a free camera. How it feels needs trying on real machines.

## 5. Native renderer

- Draw the battlefield straight from the game's map and unit data instead of
  emulated video memory (VRAM only holds a small window of the level).
- Draw the HUD as a separate layer that stays sharp at any scale.
- Keep the original PPU renderer as **faithful mode**.

**Done when:** the native renderer matches faithful mode at 256×224.

Status: done, as part of widescreen and zoom (milestone 6). The level comes
from the WRAM map and the units from their object records (all of them, not
just the ones the game draws); the status bar is an overlay; faithful mode is
unchanged. It reuses the PPU's tile, sprite and colour code on the game's data
rather than being written separately, which is why it matches faithful mode
exactly: zero differing pixels at 1× over 196 frames on four levels.

## 6. Widescreen and smooth zoom

- Support **any aspect ratio**: 16:9, 21:9, phone shapes (~19.5:9), and tablets (~4:3).
- Smooth zoom in and out, with a sub-pixel camera.
- To avoid pixel-art shimmer, draw at a whole-number scale, then smoothly
  filter to the final size.
- Fix the game logic that hides or freezes things beyond the original 256-pixel screen.
- Adjust camera limits at map edges.
- Map mouse and touch input through the current zoom.

**Done when:** you can play at any window shape and zoom without glitches at the edges.

Status: done, as drawing layers (the game is unchanged). Widescreen: the level
comes from the WRAM map, culled units are added in the margins. Zoom: the
world is drawn from the game's data at any size (pixel-identical to the game's
frame at 1×), scaled sharply, pivoting on the leader and kept inside the level;
the status bar stays at normal size. Mouse and touch input aren't mapped
through the zoom yet (the SNES Mouse is relative, so it still works).

## 7. Android port and touch controls

- Add a Gradle + Android NDK wrapper around the same C code; output an APK.
- Pick the ROM with the system file picker on first launch.
- Touch controls (also enabled in the mobile web build):

  | Touch | Action |
  |---|---|
  | Tap | Click / select |
  | Drag | Pan the battlefield |
  | Pinch | Smooth zoom |
  | Long-press or two-finger tap | Second mouse button |

- Gamepad support (Bluetooth / USB).
- Distribute as a sideloaded APK (e.g. GitHub Releases). The Play Store is not realistic.

**Done when:** the game is fully playable by touch on the user's phone.

## 8. Level editor

- Built-in editor mode: press a key to edit, another to playtest instantly.
- Edit terrain, units, enemies, objects, starting resources, and win conditions
  (exact scope depends on the milestone 1 findings).
- Save custom levels as **separate files** containing no original game data.
- Optionally raise original limits (map size, unit counts).
- Desktop-first. Custom levels play on all platforms; a touch-friendly editor can come later.

**Done when:** a custom level can be made, saved, shared, and played on another platform.

---

## Possible later work

- Other regional versions (European, Japanese), if their code differs little
- iOS build (same approach; installing on iPhones is more restricted)
- Touch-friendly level editor
