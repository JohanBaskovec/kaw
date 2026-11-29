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

**Milestone 1 (ROM analysis) done.** Findings: `docs/ROM_ANALYSIS.md`. Analysis
tools are in `tools/`. Next: milestone 2 (native boot), after the user decides
the project licence. See `docs/ROADMAP.md`.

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

## Planned tech choices

These are planned, and will be confirmed in milestone 2:

| Area | Choice |
|---|---|
| Language | C (C11), plain and portable |
| Platform layer | SDL (SDL3 preferred) for window, input, audio, GPU |
| Build | CMake; Emscripten for web; Gradle + Android NDK for Android |
| Verification | Run native code and a reference emulator side by side, comparing RAM each frame |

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
- Where unit placement and tile attributes are stored.
- Whether regional versions differ.

## Docs index

- `README.md`: project overview for visitors
- `docs/ROADMAP.md`: milestones and status
- `docs/ARCHITECTURE.md`: technical design, renderer, platform targets, features
- `docs/ROM.md`: how ROMs are handled, by players and by developers
- `docs/LEGAL.md`: legal position and the rules that keep risk low
- `docs/ROM_ANALYSIS.md`: milestone 1 findings (memory map, systems, formats) and the milestone 2 plan

Keep these docs updated as facts are verified or decisions change.
