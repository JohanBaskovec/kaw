# Roadmap

This is a large project, weeks to months of steady work, not a single session.
Each milestone ends with something that can be checked.

| # | Milestone | Status |
|---|---|---|
| 0 | Planning and documentation | ✅ Done |
| 1 | ROM analysis | ✅ Done (see `docs/ROM_ANALYSIS.md`); coverage keeps growing |
| 2 | Native boot: desktop and web builds | ✅ Done: the whole game runs natively (still by interpreting its code) |
| 3 | Game logic translated and verified | ✅ Done: about 660 entry points native, as plain C; normal play runs no original instruction along every test and recording; recorded playthroughs verified frame for frame (see `docs/TRANSLATION.md`) |
| 4 | Mouse support | ✅ SNES Mouse and mouse & keyboard (RTS-style) controls, desktop and web ([MOUSE.md](MOUSE.md)); feel to check on real devices |
| 5 | Native renderer | ✅ Done, built together with milestone 6: the play view is drawn from the game's map and object data, status bar as a separate layer, pixel-identical to faithful mode at 1× ([WIDESCREEN.md](WIDESCREEN.md)) |
| 6 | Widescreen and smooth zoom | ✅ Done: any window shape, zoom 0.5×-4× (wheel, keys, buttons, pinch), desktop and web ([WIDESCREEN.md](WIDESCREEN.md)) |
| 7 | Android port and touch controls | Touch controls done for the web (tap, long press, drag, pinch); the Android app not started |
| 8 | Level editor | ✅ First version done: main menu > Editor ([EDITOR.md](EDITOR.md)); more in "Next" below |

Android (7) could move earlier, right after 3, if playing on a phone is wanted sooner.

**In-game menus (done):** Options in the game's main menu (widescreen, zoom,
full screen, input, music speed, key mapping), a pause menu on Start (Resume,
Options, Save, Load, Main menu), faithful mode chosen before the game starts
([MENUS.md](MENUS.md)). **Saves (done):** six slots and an autosave at each
level's start, Load in the main menu and the pause menu.

**Extras done along the way:** speed control (×1.5 to ×8, hold Tab to
fast-forward, hold-to-speed buttons with mouse & keyboard or touch) with the
music kept at normal speed; an on-screen SNES pad for the web version on
touchscreens; pathfinding for orders (ladders, drops, holes filled with
barrels, doors broken with the ram, trapdoor bridges); archers holding an
attack; troops sent home leaving the status bar at once; actions cancelled by
choosing them again; blood ([ARCHITECTURE.md](ARCHITECTURE.md)); builders
placing their catapult, tent, ladder, ram and barrels with a ghost ([MOUSE.md](MOUSE.md));
a minimap, health bars and troop sizes.

The next features and improvements are in [Next](#next-features-and-improvements),
below the milestones.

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

Result (December 2026): with natives on, the game's whole run (boot, title,
menus, every level, the attract demo, the recordings) steps no original
instruction (`tests/regress.sh` checks the CPU traces stay empty). The
translated code is plain C with names from `src/game/kaw_mem.h`, no register
emulation left. Verify mode runs the original next to every translated call
and keeps the original's timing, so a recording replayed in verify mode is
the original run, frame for frame (WRAM compared every 1000 joypad reads),
with every translated call along it checked: the three recordings in
`tests/recordings/` (level 1; the training levels 2 to 6; training 6 to the
first real level: 209,499 frames, about 19 million calls checked, no
difference). The interpreter that is the reference here is itself compared
with MAME (frames and audio, `tools/compare/`). The harness compares against
our own interpreter rather than MAME directly: MAME can't run translated C.
With natives on (not verify), natives take no emulated time, so lag frames
and loading are shorter than the original's; the game's logic is the same,
the frames between differ (`docs/TRANSLATION.md`, "Timing"). Still open, as
ongoing work: paths no recording or test reaches (`kaw-explore` finds them).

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

## Next: features and improvements

Ideas gathered in December 2026, by theme. Nothing here is started yet;
each says what "done" means. Suggested order: multi-select and control
groups first (they change how the game plays most), then releases and the
installable web app (sharing), then the editor's waves and troops (real
level design). Speed on phones (below) is the one most worth doing early if
the game is played on a phone.

### New game modes ([MODES.md](MODES.md), design approved, being built)

- **Hero mode:** each player (human or AI) controls one character like a
  platformer: two teams of up to 8, a king at each tent, kill the other
  king; roles picked on a wheel at the tent, aiming in all directions,
  jumping, unlimited respawns. A new engine of its own (`src/hero/`) that
  reuses only the game's graphics and sounds, deterministic and input-driven
  so it can go online later; a game of its own, chosen before starting (the
  web page's third choice, `--hero`). Phases 1-5 built: every role's sprites
  and animations, the level drawn at any size (`kaw-hero`), its set-up
  screen, a map of hills, a valley and a walkway with both tents and kings,
  the knight running, jumping, walking slopes, landing on one-way planks and
  climbing ladders with a camera that looks ahead, level 2's music; aiming
  with the mouse or a stick, the knight's slash and lunge, the archer's
  arcing arrows and volley, health, death and respawn at the tent, kings
  that fight back, winning, the role wheel, the HUD and the game's sound
  effects; the other roles: the shield man, the builder and the barrel man
  (walls, ladders, barrels, kegs), the white mage (heal, blink, ward,
  rally) and the dark mage (fireball, lightning, ember cloud, hex), whose
  fire burns ladders and barrels away. Phase 6, AI players, under way: they
  walk, jump, climb and fight with every role, on routes over a movement
  graph made with the game's own physics, at three difficulties; builders
  wall their king in, heroes break pieces that block their way, go back to
  their white mage when hurt, and pick the roles their team lacks.
- **Coop** (each player controls 2 troops) and **1v1** (new maps): after
  hero mode.

### Controls and strategy (mouse & keyboard, touch)

- **Selecting several troops at once:** drag a box over them (on a phone:
  a gesture to pick), and order them together; each troop gets its own
  route to the point, spread so they don't all stand on one place.
  *Done when* a box selection of two or three troops takes one right click
  and they all go.
- **Control groups:** Ctrl+1-9 remembers the selected troops, 1-9 selects
  them again (twice: the camera goes to them). *Done when* groups survive
  troops dying and joining, and saves keep them.
- **Hotkeys for the actions:** a key per status bar box (e.g. Q W E R T),
  shown in the Keys screen and mappable. *Done when* every action box can
  be used without the mouse.
- **Queued orders:** Shift + right click adds a waypoint after the current
  order instead of replacing it; the drawn route shows them all. *Done when*
  a troop follows three waypoints in order.
- ~~**A small map of the level**~~ (done: the minimap at the top right,
  [ARCHITECTURE.md](ARCHITECTURE.md), Unit info). Still to do: the goal
  marked on it.
- ~~**Unit information**~~ (done: health bars over the units, each troop's
  size over its leader). Still to do: a tooltip with the troop's type.

### Things that are half done

- **Saves: Download / Upload** (web) and open / save as a file (desktop),
  as the level editor has, to move saves between phone and computer.
  *Done when* a save made on one device loads on another.
- **Level editor, the rest** ([EDITOR.md](EDITOR.md), "Not done yet"):
  naming a level; editing enemy waves, troops per type and camera limits;
  undo; moving objects; winning a test-played level going back to the
  editor. *Done when* a level can be designed from scratch, with its own
  troops and waves, without leaving the editor.
- **Phone layout:** with the on-screen joypad in landscape (not full
  screen), the settings column overlaps the D-pad. *Done when* no control
  overlaps another on common phone sizes.
- **The editor crash** (reported once, not reproduced): find it from a
  level file if it happens again.

### Reaching more players

- **Releases:** a GitHub release per version with downloads for Windows,
  macOS and Linux (instead of build artifacts that expire), ideally signed so
  the systems don't warn. *Done when* there's a release page with three
  downloads that open without errors.
- **Android app** (milestone 7): the same code in a Gradle + NDK wrapper,
  the ROM picked with the system's file picker, touch controls as on the
  web. *Done when* an APK installs and the game plays by touch.
- **Installable web app (PWA):** the site installs to a phone's home screen
  and works offline (the ROM is already kept in the browser). *Done when*
  it opens from the home screen with no network.

### Speed (phones)

Measured in December 2026 (`gprof`, level 1, natives on): drawing the
picture is about 82% of the time (the PPU's background layers 53%,
combining the layers 24%), the CPU (interpreted and translated) under 10%,
sound about 5%. 537 frames a second here; with the PPU drawing only the
status bar lines, 1154; drawing nothing, 2363. On a phone ×2 isn't reached.

- ✅ **Draw only the frames that are shown** (done): above ×1 several frames
  run per screen refresh and only the last is seen; the others draw no
  picture (`snes_set_draw_lines`; the zoom's capture of the PPU state and
  the backdrop per line still happen, so the game runs the same).
- ✅ **Draw only the status bar in the PPU when the zoomed view is on**
  (done; widescreen or zoom: the view draws the level itself from the
  game's data and uses only the status bar from the PPU's frame; the level
  editor, without a status bar, nothing). Measured on the web with the CPU
  slowed 6 times (like a phone): widescreen on, ×1 35 → 61 frames a second
  (full speed), ×2 42 → 114, ×8 39 → 114; widescreen off, ×2 57 → 120.
- ✅ **A faster renderer** (done): the background layers a run of pixels at
  a time (one map entry, flip and tile row per run; rows decoded with a
  lookup table), the layers combined with one pass over them per pixel
  (priority ranks), window masks only when used. Frame hashes unchanged;
  537 → about 950 frames a second here (everything drawn).

### Faithfulness and the long-term goal

- **More translated code** (milestone 3): readable C instead of interpreted
  machine code, towards running with no interpreter at all. It doesn't make
  the game faster any more (measured December 2026: running the game's code
  is under 10% of the time; see "Speed" below). *Done when* milestone 3's own
  criteria are met ([TRANSLATION.md](TRANSLATION.md)).
- **Original passwords:** decode the password format, so passwords from a
  real cartridge work, and the game can show the password for where you
  are. *Done when* every level's password from the original is accepted.

### Polish

- **Blood behind what's in front:** stains drawn under foreground objects
  where the game draws them in front, instead of always on top.
- **Volume settings:** music and sound effects volumes, separately, in
  Options and on the web page.
- **Small touches:** a sound when an order is refused, smoother camera
  following, a clearer marker on the selected troop.

---

## Possible later work

- Other regional versions (European, Japanese), if their code differs little
- iOS build (same approach; installing on iPhones is more restricted)
- Touch-friendly level editor
