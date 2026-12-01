# ROM analysis (milestone 1)

Findings about King Arthur's World (USA) v1.0, from tracing the game in MAME
and from static analysis with the tools in `tools/`. Addresses are SNES CPU
addresses (`bank:address`). This document contains no ROM bytes, only locations
and descriptions.

Confidence markers: **confirmed** = checked against the running game;
*likely* = strong evidence from the code, not yet tested.

## Contents

1. [Tools and workflow](#1-tools-and-workflow)
2. [Cartridge and memory layout](#2-cartridge-and-memory-layout)
3. [Program structure](#3-program-structure)
4. [Input and the SNES Mouse](#4-input-and-the-snes-mouse)
5. [Levels](#5-levels)
6. [Compression](#6-compression)
7. [Level map format](#7-level-map-format)
8. [Objects (units, enemies, effects)](#8-objects-units-enemies-effects)
9. [Text](#9-text)
10. [Sound](#10-sound)
11. [Saving: passwords](#11-saving-passwords)
12. [RAM map](#12-ram-map-known-so-far)
13. [Open questions](#13-open-questions)
14. [Plan for milestone 2](#14-plan-for-milestone-2)

---

## 1. Tools and workflow

| Tool | Purpose |
|---|---|
| `tools/setup_mame.sh` | Installs MAME, extracts the SPC700 boot ROM it needs (from the Snes9x libretro package) into `work/`, builds the trace collector |
| `tools/trace/run_trace.sh` | Runs MAME headless with a Lua script and records a CPU trace in chunks, reduced to unique instructions + control-flow edges |
| `tools/trace/kawlib.lua` | Lua helpers: scripted joypad input, memory access, snapshots, tracing |
| `tools/trace/scripts/*.lua` | `warp.lua` (start any level), `menu.lua`, `monkey.lua` (random play), `dumpdec.lua` (capture decompressor output) |
| `tools/trace/campaign.sh` | Traces all 26 levels, the menus and mouse mode, in parallel |
| `tools/analysis/op65816.py` | 65816 decoder; output checked identical to MAME's on every traced instruction |
| `tools/analysis/kawdis.py` | Trace-seeded recursive disassembler; writes `work/dis/` (listings, code map, summary) |
| `tools/analysis/kawlz.py` | Decompressor for the game's compressed data; **byte-exact** against the game |
| `tools/analysis/render_level.py` | Renders a level map to PNG with its tiles and palette |

Typical session:

```sh
tools/setup_mame.sh && export MAME_ROMPATH=$PWD/work/mame-roms
tools/trace/campaign.sh work/cov 3          # long: ~2 h for everything, resumable
python3 tools/analysis/kawdis.py work/cov/  # -> work/dis/
```

Level warping: starting a game sets `$00FE` to Training 1 (`lda #$18 ; sta $fe`
at `0E:8061`, `0E:8123`, `0E:817F`, `0E:ED61`); the script (and `kaw-headless -l`)
overwrites it right after, so everything that reads it sees the chosen level.
This works for every level. (Until December 2026 it overwrote it later, where
the level intro reads it, `0D:F63C`; but `0D:F0E3` reads it first for the
entry point (`$E6` / `$E8`: the tent and the king), so every warped level
started at Training 1's entry point, in the rock or in mid-air.)

## 2. Cartridge and memory layout

- **LoROM**, 512 KB = 16 banks of 32 KB (`$00`–`$0F`, mirrored at `$80`–`$8F`).
  No save RAM, no coprocessor.
- Code runs from banks `$00`–`$0F` (SlowROM addresses). No code runs from RAM.

| Bank | Contents |
|---|---|
| `00` | Reset, NMI, VBlank handlers (`$8000`–`$8571`), then tables/data |
| `01` | Mostly data: menu text (`$F629`+), small routines at `$FE97` |
| `02` | Init routine (`$DD24`), **decompressor** (`$E108`), data |
| `03` | Per-level resource pointer tables (`$F00C`–`$F6FF`), compressed data |
| `04` | Mixed: code (text, VRAM upload, mouse driver, sound commands) and data |
| `05`–`0C` | Data: graphics, level maps, music, text (no code found) |
| `0D` | Data, then level setup code (`$E198`–`$F7A5`) |
| `0E` | **Almost entirely code**: main program, game logic, object handlers |
| `0F` | Data, then code (`$EB33`–`$F6E5`) |

Estimated total code: ~55–60 KB. **About 42 KB (≈70%) mapped** after the full
coverage campaign (31 traced runs: all 26 levels, menus, mouse; 17,943
instructions, 15,456 of them seen executing). Bank `0E` is 68% mapped. The rest
is code that random play never triggered (win/lose paths, rare unit behaviour,
password screen, etc.).

## 3. Program structure

**Boot (confirmed):** `00:8000` reset: native mode, stack `$01FF`, `jsl 02:DD24`
(hardware init), then `jsl 0E:8000`, the main program, which never returns.

**Main program** `0E:8000`: initialises, uploads the sound driver, sets the
level to Training 1 (`$FE = $18`), runs the title/menu, then loops over levels.
After a level, the game state `$7F6465` selects a handler through the table at
`00:8572` (12 entries, bank `0E`) via `jmp ($00E0)`.

**NMI (confirmed):** `00:801E` saves registers and jumps through the pointer at
direct page `$00`. The game installs different VBlank handlers per mode (in bank
`00`, e.g. `$8045`, `$8051`, `$806A`, `$80A7`, `$80DB`). The common tail at
`$802E` waits for the auto-joypad read, stores joypad 1 in `$F6` and increments
the frame counter `$AA`. The main code waits on `$AA` to pace itself to VBlank.

**Streaming uploads (confirmed):** large VRAM uploads are split across frames:
the main code sets source `$17`–`$19`, size `$0114` and flag `$8C`; the VBlank
handler `$80A7` DMAs one chunk (up to `$BB8` bytes) per frame.

**Interrupts:** only NMI is used. IRQ, COP, BRK point to an `rti`.

## 4. Input and the SNES Mouse

**The game supports the SNES Mouse in controller port 1 (confirmed from code).**
Driver at `04:C15C`:

| Address | Meaning |
|---|---|
| `04:C15C` | Wait for auto-read, read `JOY1L`, check the mouse signature (low nibble = `1`) |
| `$1FB4` | Mouse detected flag; `$1FC1` = "set sensitivity" request on first detection |
| `$1FB8` / `$1FB9` | Y / X movement for this frame (sign + magnitude) |
| `$1FBA`–`$1FBC` | Buttons, with change detection |
| `$1FB6` / `$1FB7` | Wanted / current sensitivity; `04:C1D9` cycles it with the `$4016` strobe trick |
| `$F6` | Joypad 1 (from the NMI tail) |

For the port this means the original cursor and click handling exist already:
milestone 4 only needs to feed PC mouse movement into this driver (or bypass it
and write the cursor position directly for absolute pointing).

## 5. Levels

**Current level: `$00FE`** (16-bit, 1-based level ID). Confirmed by warping.

**Level order (confirmed)**: table `0B:81BA` maps each level ID to the next
(16-bit words, indexed by `ID-1`, `$FFFF` = end of game):

| # | `$FE` | Level |
|---|---|---|
| 1–9 | 24, 23, 25, 22, 29, 30, 31, 32, 26 | Training 1–9 |
| 10–13 | 1–4 | Real World 1–4 |
| 14–18 | 5, 6, 7, 8, 11 | Goblin Underworld: Caverns 1–4, The Steam Hammer |
| 19–26 | 12–18, 21 | Cloud World 1–7, Cloud World 8 (The Demon Overlord) |

IDs 9, 10, 19, 20, 27 are unused; 28 (`$1C`) is the attract/credits sequence.

**Per-level tables**:

| Table | Indexed by | Contents |
|---|---|---|
| `0B:81FA` | `(ID-1)*4` | 24-bit pointer to the level intro text |
| `0B:D4EC` | `(ID-1)*2` | Value copied to `$7F6559` at level start (meaning unknown) |
| `0B:D9C0` | `ID-1` | Music track sent to the sound driver |
| `03:F08C`… | `(ID-1)*2` | Resource pointers: see below |

**Resource tables in bank `03`** (each: 32 address words, then 32 bank words at +`$40`):

| Table | Distinct | Loaded to | Contents |
|---|---|---|---|
| `03:F08C` | 3 | VRAM `$2000` (word) | Background tiles per world, compressed, 32 KB |
| `03:F10C` | 5 | VRAM `$7000` | Tiles, compressed |
| `03:F18C` | 5 | VRAM `$6C00` | Tiles, **uncompressed**, 2 KB |
| `03:F20C` | 3 | ? | Compressed, 6 KB |
| `03:F28C` | 6 | ? | Compressed, 5 KB |
| `03:F30C` | 3 | ? | Small |
| `03:F38C` | 6 | CGRAM | Palette, 512 bytes, uncompressed |
| `03:F40C` | 3 | ? | Compressed, 25 KB output (mostly repetitive) |
| **`03:F48C`** | **17** | **WRAM `7E:2000`** | **Level map**, compressed, 32 KB (see §7) |
| `03:F50C`… | — | — | Further per-level values (not pointers) |

Level setup code: `0D:E1B9`–`0D:E44A`. Loader helpers: `0D:F70D` (decompress →
`7F:670B` buffer → stream to VRAM), `0D:F781` (raw copy → stream), `0D:F79D`
(decompress straight to a WRAM destination).

## 6. Compression

**Routine `02:E108` (confirmed, reimplemented in `tools/analysis/kawlz.py`).**
LZSS with a **static Huffman tree stored in each file's header**, and LZHUF-style
match-position coding. It's a custom variant related to Okumura's LZHUF.

```
+0        u16   uncompressed size (4 bytes reserved; high word unused)
+4        header, $1B1 bytes:
  +$00      tree shape bits (1 = branch, 0 = leaf), MSB-first in byte-swapped words
  +$4F      bit 8 of each leaf symbol, same bit order
  +$77      bits 0-7 of each leaf symbol, one byte per leaf (≤ 314 leaves)
+4+$1B1   code stream: 16-bit little-endian words, consumed LSB-first
```

- Symbols `0`–`255` are literal bytes; `256`–`313` mean "copy `symbol − 253`
  bytes" (3–60).
- Match position: read 8 bits, look up high bits (`02:E28E`, 256 words) and the
  extra-bit count (`02:E48E`), read the extra bits; copy from
  `(r − position − 1)` in a 4096-byte ring buffer (`7E:B3B8`), starting at
  `r = $FC4`.
- Output goes to WRAM through the `$2180` port, so any WRAM destination works.
- Verified byte-for-byte against 12 resources captured from the running game.

## 7. Level map format

The decompressed level map (table `03:F48C`) is **an SNES background tilemap
of 256 × 64 tiles**: 16-bit entries (10-bit tile number, 3-bit palette,
priority, flips), rows of 512 bytes, i.e. a world of 2048 × 512 pixels in
8 × 8 tiles (corrected in December 2026: it was first read as 128 × 128, the
same size; units' x reach ~2040). It stays in WRAM at `7E:2000`–`7E:9FFF`
during play, and the game copies the visible part to VRAM as the camera
moves. Gameplay attributes come from a word per tile number at `7E:E100`
(0 = empty, bits 0-2 solid, bit 6 ladder, bit 11 burns, bit 13 blocks;
`docs/SANDBOX.md`). `render_level.py` draws a recognisable full map (Real World 1:
castle, grounds, underground tunnels).

Still to work out: some tiles render with the wrong graphics, so part of the
tile set comes from another resource (probably `03:F20C`/`F28C`); and where
each level's tile attributes are loaded from (the scene setup only sets
defaults: tile 0 empty, 1-$116 = $1800, the rest = 3).

Implications:
- **Native renderer, widescreen, zoom:** the whole map is in RAM in a simple
  format, so drawing any part of it at any scale is straightforward.
- **Level editor:** terrain is a plain tile grid. Unit/object placement data
  is a separate, still-unlocated structure.

## 8. Objects (units, enemies, effects)

- Object pool: 84 slots of `$3E` bytes at `$07E7`–`$1C7C` (bank `7E`, DB = `$7E`).
  Free list at `$05B7` (index `$5D`), active list at `$0665` (count×2 in `$5F`).
  Allocate `0E:8FCF`, free `0E:8FF9`.
- Known fields: `+$00` X, `+$04` Y (world coordinates), `+$24` state-handler
  pointer (bank `0E`), `+$1C` second handler, `+$0E` flags.
- **Update loop `0E:875F`**: every frame, walks the whole active list and jumps
  to each object's `+$24` handler. There is no visibility check in the loop.
- **Off-screen objects keep updating (confirmed):** in Real World 1 with no
  input, objects at X≈400–480 and X≈1840–1970 moved in the same frames,
  much more than one screen width apart. Widescreen and zoom-out will not show frozen units.
- X values reach ~2040 on a 1024-pixel map, so positions are probably in half
  pixels (or sub-pixel fixed point). *To verify.*

## 9. Text

Text printer `0E:E839`: ASCII-like strings, `$0D` = new line, `$01 n` = set
palette, `$00` = end; characters map to tiles through `00:91C1`. Level intro
texts sit at the ends of banks `08`–`0D`; menu text in bank `01`. All strings
found are listed by a simple scan (printable runs ending in `$00`).

## 10. Sound

- The sound driver is uploaded with the standard IPL protocol at `0E:C0A4`
  (`$BBAA` handshake, block transfer from `[$14]`).
- Afterwards the game sends commands via `$2140` (e.g. the level's music number
  from `0B:D9C0`).
- To keep the original music and effects, the port emulates the SPC700 + DSP
  and runs the game's own sound driver: no need to understand the driver itself.

## 11. Saving: passwords

There's no save RAM. The title menu has **Start, Password, Army, Sounds**; after
each level the game shows "Password for next Level". The password encoding has
not been analysed yet (needed only for compatibility with original passwords).
The port can add real save files on top.

## 12. RAM map (known so far)

| Address | Meaning |
|---|---|
| `$00`–`$01` | Current NMI/VBlank handler pointer |
| `$08`–`$0E` | Scratch pointers (decompressor source `$08`, destination `$0C`) |
| `$17`–`$19`, `$0114`, `$8C` | Streaming VRAM upload: source, size, pending flag |
| `$5D`, `$5F` | Object free-list index, active count×2 |
| `$96` | INIDISP shadow (screen brightness) |
| `$AA` | VBlank counter (main code waits on it) |
| `$E0`–`$E1` | Jump vector for game-state dispatch |
| `$E4` | Pointer to a special object (Arthur? *to verify*) |
| `$9E`, `$A2` | Camera X, Y (world coordinates) |
| `$23` | Grid offset, cycles 0/4/8/12 each frame (occupancy grid) |
| `$F6` | Joypad 1 |
| `$FE` | **Current level ID** |
| `$05B7` | Object free list |
| `$0665` | Active object list |
| `$07E7`–`$1C7C` | Object pool (84 × `$3E` bytes) |
| `$1FB1`–`$1FC1` | Mouse driver state (§4) |
| `7E:2000`–`7E:9FFF` | Level map (128 × 128 tilemap) |
| `7E:A000`–`7E:DFFF` | Object occupancy grid (object pointer per cell) |
| `$1C81`–`$1E60` | Sprite buffer (x, y, tile/attributes), dp `$4D` = fill index |
| `7E:E100`–`7E:E8FF` | Tile attributes (word per tile number) |
| `7E:F100`, `7E:F180` | Slope height profiles (8 x 8 rows each) |
| `7E:B3B8`–`7E:C3B7` | Decompressor ring buffer |
| `7E:F368` | BG3 (HUD/text) tilemap buffer, 2 KB |
| `7F:6465` | Game state after a level (index into `00:8572`) |
| `7F:670B` | Decompression buffer before VRAM streaming |
| `7F:FF49` | Size of last decompressed resource |

## 13. Open questions

- **Unit/object placement data** for each level (needed by the level editor).
- Meaning of each **tile attribute** bit. The table itself is found: 7E:E100,
  one word per tile number, read by the terrain code `0E:AC73` (milestone 3);
  $0001/$0004 solid, $4000 slope direction, bits 2-5 a height profile in
  7E:F100/F180. Where it's loaded from (which resource) is still to confirm.
- **Password algorithm.**
- BG1 scroll path (scroll isn't written by CPU stores; probably DMA'd to the
  PPU registers or HDMA). The camera itself is dp `$9E` (X) / `$A2` (Y), found
  while translating the sprite builder `0F:F400` (milestone 3).
- Meaning of the per-level values in `03:F50C`+ and `0B:D4EC`.
- Unit of object coordinates.
- Remaining ~30% of the code. It's reachable through handler tables and
  pointers that random play hasn't exercised; coverage grows with targeted
  runs and with the playthroughs in milestone 3.
- **Mouse-driven tracing**: with the mouse in port 1, scripted clicks didn't
  get past the title screen (the runs fell into the attract sequence), so
  only part of the mouse driver was traced. Needs real cursor movement
  injection; planned with milestone 4.

## 14. Plan for milestone 2

> **Done** (see `docs/ROADMAP.md`): items 1, 3 and 5 are implemented, item 4
> turned out unnecessary, and the hybrid-execution hooks (item 2) arrive with the
> first translated functions in milestone 3. The licence decision: MIT.

Milestone 2 = "native boot": the game reaching its title screen natively on
desktop and in a browser. Proposed approach, based on the findings above:

1. **Our own SNES core in C** (one codebase, used three ways):
   - *Hardware layer* for the port: PPU (faithful renderer), SPC700 + DSP
     (runs the game's own sound driver), DMA/HDMA, joypad and mouse ports.
   - *65816 interpreter*: runs any game function that hasn't been translated yet.
   - *Reference emulator* for the verification harness: run the original ROM
     and the port side by side, compare RAM every frame.
   Written from public hardware documentation, so the project licence stays our
   choice. The game is simple hardware-wise (LoROM, no coprocessor, only NMI,
   standard IPL upload), so the core can be small.
2. **Hybrid execution:** start with 100% interpreted code, then replace
   functions with translated C one by one, using the code map from this
   milestone. The game stays bootable at every step, and each translated function
   is checked against the interpreter. This is how the translation in milestone 3
   becomes incremental and testable.
3. **Platform layer:** SDL3; per-frame `step()` entry point; desktop and
   Emscripten builds from the start; ROM picked at startup and checked against
   the SHA-256 in `docs/ROM.md`.
4. **Asset extraction:** none needed up front. The interpreter reads the ROM
   directly, and `kawlz.py` documents the format for later native code (C port
   of the decompressor in milestone 3).
5. **CI:** build both targets and run a headless "boots to title in N frames"
   check on every push (the ROM can't be in CI, so CI builds only, and the boot
   test runs in sessions that have the ROM).

Things to decide before starting milestone 2:
- **Project licence** (e.g. MIT vs GPL). This decides whether existing emulator
  code can be reused or whether the core is written from scratch.
- **SDL3** confirmed as the platform layer.
