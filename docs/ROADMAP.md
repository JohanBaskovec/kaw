# Roadmap

This is a large project, weeks to months of steady work, not a single session.
Each milestone ends with something that can be checked.

| # | Milestone | Status |
|---|---|---|
| 0 | Planning and documentation | ✅ Done |
| 1 | ROM analysis | ✅ Done (see `docs/ROM_ANALYSIS.md`); coverage keeps growing |
| 2 | Native boot: desktop and web builds | Not started |
| 3 | Game logic translated and verified | Not started |
| 4 | Mouse support | Not started |
| 5 | Native renderer | Not started |
| 6 | Widescreen and smooth zoom | Not started |
| 7 | Android port and touch controls | Not started |
| 8 | Level editor | Not started |

Android (7) could move earlier, right after 3, if playing on a phone is wanted sooner.

---

## 1. ROM analysis

- ~~Identify the version (region, revision) and record its checksum in `docs/ROM.md`.~~ Done: USA v1.0, LoROM.
- ✅ Map the ROM layout: mapping mode, banks, code versus data, compression.
- ✅ Find the code: entry points, NMI design, main loop, object system, jump
  tables, with M/X flags tracked (≈55% of the code mapped; the rest grows with coverage).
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

- Set up CMake and SDL, with the platform layer separated from the game core.
- Write a per-frame main loop (required for the web build; see `CLAUDE.md`).
- Reimplement the hardware layer: PPU (graphics), SPC700 + DSP (sound), DMA/HDMA,
  and the controller and mouse registers.
- Extract assets from the user's ROM at startup.
- Get the **web build (Emscripten) working from day one**, alongside desktop.

**Done when:** the game reaches its title screen natively on desktop and in a browser.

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

## 5. Native renderer

- Draw the battlefield straight from the game's map and unit data instead of
  emulated video memory (VRAM only holds a small window of the level).
- Draw the HUD as a separate layer that stays sharp at any scale.
- Keep the original PPU renderer as **faithful mode**.

**Done when:** the native renderer matches faithful mode at 256×224.

## 6. Widescreen and smooth zoom

- Support **any aspect ratio**: 16:9, 21:9, phone shapes (~19.5:9), and tablets (~4:3).
- Smooth zoom in and out, with a sub-pixel camera.
- To avoid pixel-art shimmer, draw at a whole-number scale, then smoothly
  filter to the final size.
- Fix the game logic that hides or freezes things beyond the original 256-pixel screen.
- Adjust camera limits at map edges.
- Map mouse and touch input through the current zoom.

**Done when:** you can play at any window shape and zoom without glitches at the edges.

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
