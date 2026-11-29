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

**Milestone 0, planning.** No code yet. The repository holds only documentation.
Next step: milestone 1 (ROM analysis), which needs the user's ROM.
See `docs/ROADMAP.md`.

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

## Testing notes

- The cloud environment has headless Chromium + Playwright, so the **web build
  can be tested here** (screenshots, automated frame comparisons).
- Android touch controls and the feel of desktop controls need testing on the
  user's own devices.

## Things still to verify (do not state as fact)

- That the game supports the official **SNES Mouse**. We believe it does;
  confirm in milestone 1 by finding the mouse-reading code.
- Whether the game stops updating off-screen units. That would affect zoom-out and widescreen.
- How much level behaviour is data versus hard-coded scripts. That limits the editor.
- ROM internals: code/data layout and any compression (the header is known: LoROM, 512 KB, no save RAM), and whether regional versions differ.
- Whether the game uses passwords (no save RAM in the cartridge suggests so).

## Docs index

- `README.md`: project overview for visitors
- `docs/ROADMAP.md`: milestones and status
- `docs/ARCHITECTURE.md`: technical design, renderer, platform targets, features
- `docs/ROM.md`: how ROMs are handled, by players and by developers
- `docs/LEGAL.md`: legal position and the rules that keep risk low

Keep these docs updated as facts are verified or decisions change.
