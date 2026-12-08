# CLAUDE.md

Guidance for Claude (and other contributors) working in this repository.

## What this project is

A native, multi-platform port of the SNES game **King Arthur's World**
(Argonaut Software / Jaleco, 1993). The game logic is translated from the
original 65816 machine code into C, and the SNES hardware (graphics, sound, DMA)
is reimplemented in software. The result is a normal program that runs on
Windows, macOS, Linux, Android and the web (WebAssembly), with new features:
mouse and touch controls, widescreen at any aspect ratio, smooth zoom, and a
level editor.

This is the same family of projects as snesrev's `zelda3` / `smw` (reverse-engineered
SNES ports) and the N64 "recomp" projects (static recompilation). See
`docs/ARCHITECTURE.md` for how the pieces fit.

## Current status

**Milestone 3 (translation) done**: normal play runs no original instruction along every test and recording (new recordings can still find code no test reached), and verify mode checks
every translated call along the recorded playthroughs, frame for frame against the original's timing;
**widescreen and zoom done** (`docs/WIDESCREEN.md`);
SNES Mouse support and mouse & keyboard (RTS-style) controls done (`docs/MOUSE.md`);
in-game Options / Keys / pause menus done, with saves (6 slots and an autosave; `docs/MENUS.md`);
level editor done, first version (main menu > Editor; `docs/EDITOR.md`);
hero mode (a game of its own on a new engine, `src/hero/`, reusing only the game's graphics and sound) being built: phases 1-5 of 8 done (shell, graphics, movement, combat and rules, the other roles: shield man, builder, barrel man, both mages and burning tiles), with twin-stick gestures and touch sticks, phase 6 (AI players) under way
(the web start screen's third choice, `--hero` on desktop; `docs/MODES.md`).
The whole game runs natively on desktop and web on our own SNES core. Translated C functions (`src/game/`)
replace the original routines; the interpreter stays for faithful mode, as verify mode's
reference, and for paths no test reaches.
Process, verification and status: `docs/TRANSLATION.md`. Licence: **MIT** (code
only, never game data).

## Hard rules

1. **Never commit the ROM or any data extracted from it.** That includes graphics,
   music, level data, text, and disassembly listings with ROM bytes. `.gitignore`
   blocks the common file types; still check `git status` before every commit.
   The program extracts what it needs from the user's own ROM at runtime.
2. **Never write the ROM into git history, even temporarily.** If it ever gets
   committed, stop and tell the user. History must be rewritten before any push.
3. **The game advances one frame at a time.** The main loop must be a per-frame
   step function the platform layer calls, never an infinite loop that owns the
   thread. This is required for the web build (Emscripten main loop).
4. **Single-threaded core.** Threads are optional extras only. The web build
   must work without `SharedArrayBuffer` (GitHub Pages cannot send COOP/COEP headers).
5. **Keep a faithful mode.** The original 256×224 rendering path and original game
   behaviour must stay available and verifiable against a reference emulator.
   New features (widescreen, zoom, editor, raised limits) are opt-in layers on top.
6. **No game data in custom level files.** Custom levels store only what the
   author created, so they can be shared freely.

## Where the ROM is

The ROM is not in this repo. In a cloud session it comes from one of these places:

- the **private** repository `JohanBaskovec/kaw-rom` (file
  `King Arthur's World (USA).sfc`). Attach it with `add_repo`, clone it to
  `/home/user/kaw-rom`, then copy the file to `rom/kaw.sfc` here, or
- a file the user attached to the conversation.

`rom/` is git-ignored. Verify the SHA-256 before using the file:
`aca9eb59d6783e2cae3787c69053888fea98f5dfe4c8af8b5a6360e0afb3b5d7`
(North American v1.0, LoROM, 512 KB, unheadered; full details in `docs/ROM.md`).
Never commit to, or change the visibility of, `kaw-rom`.

## Tech choices (confirmed in milestone 2)

| Area | Choice |
|---|---|
| Language | C (C11), plain and portable; MSVC, GCC, Clang |
| Platform layer | SDL 3.2.10 (found, or fetched by CMake with a pinned SHA-256) |
| Build | CMake; Emscripten 3.1.74 for web; Gradle + Android NDK for Android (later) |
| Verification | MAME comparisons (frames, audio) now; RAM-per-frame harness in milestone 3 |

## Code layout

| Path | What |
|---|---|
| `src/core/` | SNES core, no platform deps. `snes.h` is the public API |
| `src/core/cpu.c` | 65816 interpreter (bus timing per access) |
| `src/core/bus.c`, `dma.c` | LoROM memory map, CPU I/O registers, DMA/HDMA |
| `src/core/ppu.c` | PPU registers + scanline renderer (the faithful renderer) |
| `src/core/apu.c`, `dsp.c` | SPC700, timers, clean-room boot protocol; S-DSP |
| `src/core/input.c` | Joypad and SNES Mouse ports |
| `src/core/sha256.c` | ROM identification (`kaw_check_rom`) |
| `src/core/state.c` | The machine's state as portable bytes, for save files (`snes_state_write` / `read`) |
| `src/core/native.c`, `snes_native.h` | Native-function dispatch, verify mode, API for translated code |
| `src/game/` | Translated game code (`kaw_game.c` registry, one file per subsystem) |
| `src/game/kaw_mem.h` | Names for the game's memory (object fields, variables, code addresses) and accessors |
| `src/platform/sdl/main.c` | SDL3 front end (desktop + web), SDL callback model; three games: enhanced, `--faithful` (records the joypad, F10 saves, `docs/EXPLORE.md`), `--hero` |
| `src/platform/web/index.html` | Web page: ROM picker, the choice of game (enhanced, faithful, hero mode), IndexedDB, canvas |
| `src/tools/headless.c` | `kaw-headless`: screenshots, CPU traces, audio dumps, input-file replays (`-I`) |
| `src/tools/explore.c`, `tools/explore/` | `kaw-explore`: coverage-guided explorer that finds code no test runs, with cheats, and checks the translated code on what it finds (`docs/EXPLORE.md`) |
| `src/game/wide.c` | Widescreen and zoom: the game-specific half (core half in `ppu.c`, `snes.h`) |
| `src/game/menus.c` | In-game menus (main menu entries, Options, Keys, pause) on the game's menu engine |
| `src/game/pointer.c` | Menu pointer and buttons: the first clean (plain C) subsystem |
| `src/game/mouse.c` | The SNES Mouse in levels (reading it, the pointer, the arrow) |
| `src/game/rts.c` | Mouse & keyboard controls (select, move, free camera) on top of the SNES Mouse |
| `src/game/actions.c` | The units' actions, translated: the dispatch (`00:8694`), the builders' five actions, their tests and handlers (`docs/TRANSLATION.md`) |
| `src/game/bosses.c` | Translated boss levels: the bosses' script and parts, level 4's critters and boss, level 11's Steam Hammer, level 21's boss |
| `src/game/build.c` | Builders place what they build: the catapult, tent, ladder, ram and barrels ghosts, the game's own rules, the troop sent there (`docs/MOUSE.md`) |
| `src/game/path.c` | Pathfinding over the level map for the right-click orders (`docs/PATHFINDING.md`) |
| `src/game/level.c`, `kaw_level.h` | Custom levels: the level file, playing one (`docs/EDITOR.md`) |
| `src/game/editor.c`, `kaw_editor.h` | The level editor: catalogue, editing a frozen level, its panels (a display list the front end draws) |
| `src/game/lz.c` | The game's decompressor on the host (other levels' maps, for the editor's pieces) |
| `src/game/save.c` | Saves: the save file, the slots, the autosave, loading (`docs/MENUS.md`) |
| `src/game/info.c` | Unit info: the minimap, health bars, troop sizes (overlays the front end draws; `docs/ARCHITECTURE.md`) |
| `src/game/blood.c` | Blood when units (both sides, creatures) are hit and die: drops, stains on the map and units (an overlay the front end draws; `docs/ARCHITECTURE.md`) |
| `src/game/glue.c` | The calls, jumps and returns left between translated pieces (a table) and the small tests around them |
| `src/hero/` | Hero mode's new engine (`docs/MODES.md`): `hero.h` (the API front ends use), `hero_app.c` (the game as a front end runs it: its set-up screen, matches), `hero_game.c` (the assets, loaded once; a match: simulation, view, sound), `hero_sim.c` (the simulation as plain data: the map, movement, combat, the roles), `hero_stick.c` (the right stick's gestures turned into the simulation's inputs), `hero_ai.c` (AI players: the movement graph from the simulation's own physics, routes, behaviour by role), `hero_capture.c` (the base level's decoded graphics and its sound machine, from a headless run), `hero_gfx.c` (sprite pages, part lists, renderer of any size, text in the game's font) |
| `src/tools/hero_tool.c` | `kaw-hero`: the AI's graph and routes, capture a level, draw the sheet of every role's animations, compare our renderer with the game's frame, play a match headless (hash, sound, picture, the hero's position; other heroes scripted), draw part lists, draw the map or part of a level's, run the whole game with scripted menu keys, draw the captured font |
| `src/game/sandbox.c` | Debugging sandbox: commands that change a running level (`kaw-headless -e`, `docs/SANDBOX.md`) |
| `tests/` | `regress.sh` (frame hashes, verify, busy runs, widescreen, menus, recordings in `recordings/`, forced rare paths in `forced.txt`), `web/smoke.cjs`, `web/mobile.cjs`, `web/wide.cjs`, `web/zoom.cjs`, `web/mouse.cjs`, `web/faithful_mouse.cjs`, `web/menus.cjs`, `web/rts.cjs`, `web/touch.cjs`, `web/editor.cjs`, `web/saves.cjs`, `web/record.cjs`, `web/hero.cjs` (Playwright) |
| `tools/` | Milestone 1 analysis tools, MAME comparisons (`tools/compare/`) |
| `wrangler.jsonc`, `tools/cloudflare-build.sh` | Web deploy to Cloudflare (Workers static assets); `main` = production |

Translation rules (details in `docs/TRANSLATION.md`): game state stays where
the original keeps it, named in `src/game/kaw_mem.h` (use the names, add new
ones there); translate literally first; every translated function must
pass verify mode on all levels (`tests/regress.sh`) before it's committed.

Core rules: keep `src/core` free of platform code; never add Nintendo's SPC700
IPL ROM to the core (`apu.c` implements the protocol instead); the frame-hash
regression test must pass, and `--update` it only after checking against MAME.

## Build and test

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=$PWD/work/deps/sdl3 && cmake --build build -j4
tests/regress.sh                                  # everything, ~30 min on 4 cores (needs rom/); before pushing (hero-only changes: see below)
tests/regress.sh --quick 5 6                      # frame hashes, verify levels 5 6 + menus, ~35 s
tools/explore/baseline.sh && tools/explore/run_all.sh 180 work/explore -v 120   # find untested code, verify it (docs/EXPLORE.md)
build/kaw-headless rom/kaw.sfc -N verify -l 1 ... # check translated code on one level
python3 tools/analysis/profile.py prof.bin        # what to translate next (-p prof.bin)
python3 tools/analysis/coverage.py OFF.bin ON.bin  # share of used instructions translated
python3 tools/analysis/natcov.py work/build-cov     # translated C lines never run (a coverage build's test runs; docs/TRANSLATION.md)
python3 tools/analysis/liveness.py rom/kaw.sfc ADDR  # registers/flags code reads before writing (is a native's exit state dead?); --after ADDR: what its callers read after it
tools/compare/compare_mame.sh "300 900 1500"      # vs MAME (needs tools/setup_mame.sh)
source /home/user/emscripten-core/emsdk/emsdk_env.sh   # if installed in this container
emcmake cmake -S . -B build-web && cmake --build build-web -j4
node tests/web/smoke.cjs build-web rom/kaw.sfc work/web
node tests/web/mobile.cjs build-web rom/kaw.sfc work/web
node tests/web/wide.cjs build-web rom/kaw.sfc work/web
node tests/web/zoom.cjs build-web rom/kaw.sfc work/web
node tests/web/mouse.cjs build-web rom/kaw.sfc work/web
node tests/web/faithful_mouse.cjs build-web rom/kaw.sfc work/web
node tests/web/menus.cjs build-web rom/kaw.sfc work/web
node tests/web/rts.cjs build-web rom/kaw.sfc work/web
node tests/web/touch.cjs build-web rom/kaw.sfc work/web
node tests/web/editor.cjs build-web rom/kaw.sfc work/web
node tests/web/saves.cjs build-web rom/kaw.sfc work/web
node tests/web/record.cjs build-web rom/kaw.sfc work/web build   # faithful-mode recording, replayed by kaw-headless
node tests/web/hero.cjs build-web rom/kaw.sfc work/web           # hero mode: start screen choice, set-up screen, a match, back
```

Hero-only changes (`src/hero/`, `src/tools/hero_tool.c`, hero mode's own code in
`src/platform/sdl/main.c` and `index.html`, its tests and docs) don't touch the
translated game, so before pushing them `tests/regress.sh --quick 5 6` (it runs
every hero check) and the hero, smoke and touch web tests are enough. Anything
touching `src/core`, `src/game` or front-end code the other games use still needs
the full `tests/regress.sh`.

In a fresh cloud container: SDL3 isn't packaged on Ubuntu 24.04, so either let
CMake fetch it or build it into `work/deps/sdl3`. Emscripten: clone emsdk at tag
3.1.74 (public repo, readable through the session's git proxy) and install it.
Details: `docs/BUILDING.md`.

## Analysis tools (milestone 1)

```sh
tools/setup_mame.sh && export MAME_ROMPATH=$PWD/work/mame-roms   # every new container
tools/trace/run_trace.sh tools/trace/scripts/warp.lua work/x      # KAW_LEVEL=<$FE value>
tools/trace/campaign.sh work/cov 3                                # all levels, resumable
python3 tools/analysis/kawdis.py work/cov/                        # listings -> work/dis/
python3 tools/analysis/kawlz.py <addr>                            # decompress a resource
```

- Everything generated goes to `work/` (git-ignored; it contains ROM bytes).
- MAME expressions are **hex by default** and single letters can be registers:
  write `0e`, not `e`, for a memory offset.
- MAME read taps stop firing after boot on this driver; use debugger
  watchpoints/breakpoints with `printf` and read `manager.machine.debugger.consolelog`.
- Pipe-based tracing is very slow; `run_trace.sh` writes chunked files instead.

## Testing notes

- The cloud environment has headless Chromium + Playwright, so the **web build
  can be tested here** (screenshots, automated frame comparisons).
- Android touch controls and the feel of desktop controls need testing on the
  user's own devices.

## Things still to verify (do not state as fact)

Confirmed in milestone 1: SNES Mouse support (port 1), off-screen objects keep
updating, passwords (no save RAM), compression format, level map format.

- How much level behaviour is data versus hard-coded scripts. That limits the editor.
- Where unit placement is stored, and where each level loads its tile attributes from (the attribute table itself is at `7E:E100`, `docs/SANDBOX.md`).
- Whether regional versions differ.

## Docs index

- `README.md`: project overview for visitors
- `docs/ROADMAP.md`: milestones and status
- `docs/ARCHITECTURE.md`: technical design, renderer, platform targets, features
- `docs/ROM.md`: how ROMs are handled, by players and by developers
- `docs/LEGAL.md`: legal position and the rules that keep risk low
- `docs/ROM_ANALYSIS.md`: milestone 1 findings (memory map, systems, formats) and the milestone 2 plan
- `docs/BUILDING.md`: building, running, tests
- `docs/TRANSLATION.md`: milestone 3 process, verification, status
- `docs/WIDESCREEN.md`: widescreen and zoom: how they're drawn, what was found, tests
- `docs/MOUSE.md`: SNES Mouse support: controls, what the game does, emulation, tests
- `docs/MENUS.md`: in-game menus (Options, Keys, pause), faithful mode, the game's menu engine, tests
- `docs/SANDBOX.md`: debugging sandbox (no enemies, flat ground, spawning, troops), objects, map format
- `docs/EDITOR.md`: level editor: what a level is made of, the level file, playing custom levels, plan
- `docs/PATHFINDING.md`: pathfinding design: how units walk, climb, fall and die; hazards, bridges; the plan
- `docs/MODES.md`: new game modes (hero mode: one character per player, two teams, kill the king; coop, 1v1 later): design, findings, plan
- `docs/EXPLORE.md`: `kaw-explore`, the coverage-guided explorer: how it works, input files, checking finds in verify mode

Keep these docs updated as facts are verified or decisions change.
