# Translating the game to C (milestone 3)

The game runs on the core's 65816 interpreter. Milestone 3 replaces its
routines with C functions one at a time. The game stays fully playable at every
step, and every translated function is checked against the original.

## How it fits together

- **Native functions** (`src/game/`) replace an original routine at its entry
  address (a JSL or JSR target). The core calls the C function instead of
  interpreting the routine (`snes_set_native`, `native_dispatch` in
  `src/core/native.c`).
- **Shared state.** Translated code keeps all game state exactly where the
  original keeps it: WRAM, direct page, registers. So translated and
  interpreted code call each other freely. Readability comes from names and
  comments, not from moving data around (that can come later, once a whole
  subsystem is native).
- **Names** for the game's memory are in `src/game/kaw_mem.h`: object fields
  (`OBJ_X`, `OBJ_HANDLER`, …), direct-page and WRAM variables (`DP_CAMERA_X`,
  `W_ACTIVE_LIST`, …), flag bits and code addresses (`CODE_SPAWN`, …), with
  accessors (`obj_get`, `dp_get`, `wram_get`, `jump_to`). Use them in new code
  and when touching old code; add names there as facts are found. They're names
  only: the state stays where the original keeps it (introducing them left the
  translated code's machine code byte-identical).
- **Registration** is in `src/game/kaw_game.c`; the API for translated code is
  `src/core/snes_native.h` (memory access with side effects, direct page, RTL/RTS).
- **Enhancements** use the same mechanism with `SNES_NATIVE_ALWAYS`: they run
  in every native mode and are never verified, because they change the game on
  purpose (the in-game menus, [MENUS.md](MENUS.md)). They're installed only
  outside faithful mode and verify mode.

Modes (`snes_set_native_mode`, `kaw-headless -N`, `KAW_NATIVE=` in the front ends):

| Mode | What runs | Use |
|---|---|---|
| `off` | the original code only | the faithful reference; frame hashes are taken here |
| `on` (default) | translated functions | normal play |
| `verify` | both, compared at every call | testing |

## Verification

In `verify` mode, at each call of a translated function the core:

1. snapshots the whole machine;
2. runs the original routine until it returns. Line events and NMIs are held
   back, so the routine runs uninterrupted, just as native code does;
3. restores the snapshot and runs the C function;
4. compares CPU registers (and flags, unless the function is marked
   `SNES_NATIVE_FLAGS_DEAD`), all of WRAM, VRAM, CGRAM, OAM, the WRAM port,
   VRAM address, APU ports, DMA and CPU I/O registers, and reports every
   difference (first ones listed in detail);
5. continues from the **original's** result, so verifying never changes how
   the game plays.

Verification nests: when a translated function runs original code that calls
another translated function (the object dispatcher runs interpreted handlers
that call `kaw_terrain`, for example), that inner call is verified on its own
the same way, and the outer function continues from the inner original's
result. So a difference is reported at the function where it starts.

Memory below the final stack pointer isn't compared: it only holds stale
pushes and return addresses that nothing reads again.

`tests/regress.sh` runs verify mode on all 26 levels and fails on any
difference, then plays every level with random input in normal (`-N on`)
mode, failing on hangs and escapes. `tests/regress.sh --busy` also verifies
those random-input runs (slow; run it after each translation). To check the checker, plant a bug: an off-by-one in the
decompressor's match length shows up as thousands of differences.

## Choosing what to translate

```sh
build/kaw-headless rom/kaw.sfc -N off -l 1 -n 3600 -i 700:S -i 703:- ... -p prof.bin
python3 tools/analysis/profile.py prof.bin      # share of working CPU time per function
```

`profile.py` leaves out the VBlank wait loops (idle time) and credits each
instruction to the nearest function entry from the milestone 1 disassembly. Run
it with `-N on` to see what's left to translate.

## Writing a translation

1. Read the routine and its callers in `work/dis/` (`tools/analysis/kawdis.py`).
   Note the M/X flags at entry, how it returns, and which registers and flags
   the callers use afterwards.
2. Translate it **literally first**: same memory, same final register values,
   same side effects (including odd ones, like a 16-bit store that clobbers the
   next byte). Track the carry where results depend on it. Comment each block
   with the original address.
3. Register it in `kaw_game.c` with `SNES_NATIVE_RTL` or `SNES_NATIVE_RTS`.
   Add `SNES_NATIVE_FLAGS_DEAD` only when no caller reads the flags.
4. Run verify mode on several levels, then `tests/regress.sh`.
5. Later, once a subsystem is entirely native, its code can be rewritten
   freely (clearer data structures, no 65816 quirks), still checked against
   the original through the routines around it.

## Timing

Native code takes no emulated CPU time (`nat_charge` exists for when that
matters). So in `on` mode the game spends less time per frame on work and more
idling until VBlank. Results are the same; only lag frames, where the original
couldn't finish a frame's work in time, become rarer. Frame-exact comparisons
with MAME and the frame-hash test use `off` mode.

## Status

Gameplay profile (5 levels, frames 2000-6000, `profile.py` with DMA time
counted apart): interpreted working CPU time went from 169.1 s (`-N off`) to
11.4 s (`-N on`), i.e. **about 93% of the gameplay work now runs as native
C**. DMA transfers (~8-9 s) are hardware time and stay as they are.

| Address | Function | Calls checked (all 26 levels) | Notes |
|---|---|---|---|
| `02:E108` | `kaw_decompress` | 234 | includes `02:E216`, `02:E68E`; level loading |
| `0E:8FCF` | `kaw_obj_alloc` | 3,364 | object slot allocator |
| `0E:8FF9` | `kaw_obj_free` | 1,520 | object slot free |
| `0F:F400` | `kaw_draw_object` | 140,315 | sprite builder, camera culling; ~20% of gameplay work |
| `04:B80A` | `kaw_grid_clear` | 7,449 | occupancy grid: clear cells; ~9% |
| `04:B915` | `kaw_grid_mark` | 7,427 | occupancy grid: mark cells, collisions via `0E:C107` (still original, called with `nat_call_long`); ~13% |
| `0F:ECAD` (+ `0F:ECA7`) | `kaw_build_sprites` | 7,607 | per-frame sprite pass: draws all objects, parks unused sprites, builds the OAM high table; ~8%. `0F:ECA7` is a second entry into the same routine |
| `0E:AC25` | `kaw_apply_velocity` | 30,298 | position += velocity (16.16 fixed point) |
| `0E:AC73` | `kaw_terrain` | 30,298 | terrain response: ground, slopes, falling, landing; uses the tile attribute table `7E:E100`; 93% of its instructions exercised by `-R` random-input runs |
| `0E:AC49`, `0E:AF92`, `0E:AFB0` | `kaw_read_tiles`, `kaw_tile_addr_below`, `kaw_tile_addr` | (inside `kaw_terrain`) | map address / tiles around an object |
| `0E:AE6D` | `kaw_edge_check` | ~85,000 (3 busy levels) | stop at gap edges, turn at walls |
| `04:CFBD` | `kaw_animate_tiles` | ~2,600 | animated map tiles (records from the level-start scan `0D:E5E7`) |
| `0D:F009` | `kaw_scroll_accumulators` | ~680 | 128 scroll accumulators at `7F:F70B` (Cloud World) |
| `0E:875F` | `kaw_update_objects` | 7,635 | per-frame object dispatcher: runs each active object's state handler (field `$24`, bank `0E`); handlers stay original and return by jumping to `0E:877D` (`nat_run_until`) |
| `0E:A1F0` | `kaw_unit_walk` | ~510,000 (12 busy levels) | walking-unit state handler (jump-entered, `snes_set_native_jump`) with its helpers `0E:AFCD`, `A549`, `A4BA`, `A516`, `A3F9`, `A3B6`, `A37B`, `AAF6` (ladders), `A8EE` (pushing), `A5DE` (ropes), `D5AC`, `A9F3`, `A6DA`; rare blocks stay original (see Coverage) |
| `0E:C107` (+ `C22F`, `C24A`) | `kaw_collide`, `kaw_pair_handler`, `kaw_collision_swap` | ~280,000 (12 busy levels) | box test between two objects meeting in a grid cell, then the type-pair handler (original), entered with the original's stack frames |
| `0D:E5E7` | `kaw_find_animated_tiles` | 39 (level starts) | finds the animated map tiles at level start |
| `0E:9379` | `kaw_random` | ~440,000 | random numbers (table at `00:85CC` mixed into `$B0`) |
| `04:CD69` | `kaw_hud_update` | ~29,000 | per-frame status bar update (buffer `7F:5270`) |
| `0D:E858` | `kaw_find_tile_pairs` (`tiles.c`) | ~60 (level starts, all levels) | level setup: finds pairs of tiles side by side in the whole map (was ~10% of the interpreted time in the profile, at level loads) |
| `0E:BCB2` | `kaw_level_map_copy` (`tiles.c`) | ~40 | level setup: keep a copy of the map as loaded, clear the occupancy grid |
| `0E:9A05`, `0E:9A56` | `kaw_drop_fall`, `kaw_drop_splash` (`effects.c`) | ~80,000 / ~9,000 | falling drops (Training 3 and 7) and their splash |
| `0E:D1F7`, `0E:D124` | `kaw_tile_run_anim`, `kaw_tile_column_anim` (`effects.c`) | ~50,000 / ~34,000 | objects animating a row / column of map tiles (Goblin Underworld) |
| `0E:9F54` | `kaw_unit_shoot` (`effects.c`) | ~70,000 | a unit shooting: countdown, then a projectile |
| `0E:D359` | `kaw_unit_idle` (`effects.c`) | ~60,000 | a unit standing still, now and then an idle animation |
| `0E:94B1` | `kaw_near_special` (`effects.c`) | ~70,000 | is an object near the special object (dp `$E4`) |
| `0E:9843` | `kaw_maybe_sparkle` (`effects.c`) | ~80,000 | one time in 16, a sparkle near an object |
| `04:C111` | `kaw_input_mode` (`input.c`) | ~35,000 (incl. mouse runs) | SNES Mouse detection (5 frames of the signature) |
| `04:C595`, `04:C564` | `kaw_find_free_entry`, `kaw_check_lists` (`units.c`) | ~62,000 / ~30,000 | search 4 unit lists for a free entry, then `0E:932E` |
| `04:D0C6`, `04:CED4` | `kaw_status_counts_setup`, `kaw_status_icons` (`hud.c`) | ~6,700 each | status bar counters for the camera mode / leader type; leader health and state icons. Blocks never seen in play hand over to the original (`continue_original`) |
| `0E:82CE` | `kaw_frame_timers` (`timers.c`) | ~30,000 | the gameplay loop's per-frame timers |
| `00:80DB`, `00:82D0`, `00:83A9`, `00:8347`, `00:8377` | `kaw_vblank_*` (`vblank.c`) | ~19,000 / ~19,000 / ~6,700 / 15 / 51 | the VBlank handler's uploads: level rows (23 DMAs) and sprites, streaming, status bar; same register writes in the same order (the core charges DMA time on `$420B` from native code too); the widescreen hooks run at their points (`nat_exec_hooks`); `00:8478` (parallax scroll) folded in. The entry `00:801E` and the end `00:802E` (auto-read wait, `rti`) stay original |
| `0E:8778`, `0E:878A` | `kaw_run_handler2`, `kaw_object_done` (`effects.c`) | ~540,000 / ~15 | the object loop's stubs: run the secondary handler (indirect jump: verified by instruction count, `snes_set_native_steps`); object done |
| `04:D200`, `04:CBC1`, `04:CCD9`, `0E:E258`, `0F:EB33`, `0E:FCB1`, `0F:F3E1`, `0E:9360`, `0E:84F3` | (`mainloop.c`, `timers.c`) | ~1,500 per level each | small routines the gameplay loop calls each frame (unit selection, two dispatch tables, call wrappers, the camera's map address, scroll values, counters) |
| `04:C356` | `kaw_joypad` (`input.c`) | ~28,000 | the joypad in a level (the rest of `04:C33F` after its pause check): camera scroll with L / R, Y, A + left / right (unit type), left / right, up / down, then `04:C48D`. Guarded (`snes_set_native_guard`): when B is newly pressed it runs as original code, because `04:C48D` can then start a unit action that waits for frames |
| `04:D046` | `kaw_hud_counts` | ~4,900 (4 busy levels) | status bar unit counters (two digit tiles each); written clean from the start (names, no flag emulation, exact A/X/Y/flags at exit for the original routine that follows); both paths shown exercised by planted bugs. The first piece of the "no interpreter" order (a per-frame callee) |
| `0E:B309` | `kaw_turn_at_edge` | ~195,000 | handler tail: turn at walls / gaps (jump-entered) |
| `0E:8D29`, `0E:88BA` | `kaw_move`, `kaw_fly` | ~134,000 / ~5,700 | position += velocity; flying-object handler |
| `0E:E98E`, `0E:EA67` | `kaw_pointer_handler`, `kaw_button_handler` (`pointer.c`) | ~3,900 / ~24,000 (menu runs: joypad, mouse, click) | **clean subsystem** (see below): the menu pointer (press, move with `0D:ECE0` folded in, sparkles) and menu buttons (release, action), plain C with names, no flag emulation |
| `0E:890B` | `kaw_fall` | ~35,000 | falling / thrown objects (gravity, landing); rare blocks stay original |
| `0E:BD56` | `kaw_spawn` | ~15,000 | create an object from a template (`04:9EA6`, 24 words) |
| `0F:EB37` | `kaw_camera_follow` | ~15,000 | camera follows the leader (or the marked spot), level limits; the leader marker. **Widescreen**: centring offsets `$72`/`$6A` and the limits live here |
| `0D:F2A8` | `kaw_grid_walk` | ~32,000 (levels 5-8) | grid walker: 2 px/frame towards an 8-aligned target; on arrival (clean C, `grid_arrive`: a sound every 8th frame, then on path tiles $30F-$32D the next step from two direction masks, the first in random order) the walk goes on or it steps down |
| `0E:A257` | `kaw_follow_waypoint` | ~110,000 (4 busy levels) | unit pathfinding over the waypoint graph at `0B:E39A` |

### Toward no interpreter

The end of milestone 3: in normal play the interpreter runs nothing (it stays
for faithful mode and as verify mode's reference). Where things stand
(`kaw-headless -N on -p prof.bin`, boot → title → menus → Training 1 with
random play, 6,000 frames, `profile.py`): 6.5 s of interpreted working CPU
time against 86.1 s with `-N off`, so **~92.5% of the whole session's work is
native** (it was 8.9 s / ~90% before the batch of clean translations listed
in the table above; on four busy levels from frame 2000, 18.2 s → 11.3 s).
The largest remaining pieces when this section was written (before that
batch; the VBlank handlers are now the biggest):

| Share | What | Note |
|---|---|---|
| 16% | `0E:C0A4` sound upload handshake | waits on the sound CPU's ports; a native version must let emulated time pass (`nat_charge`) so the SPC700 answers |
| 12% | `0D:E858` level setup | |
| 13% | VBlank (NMI) handlers `00:801E`, `00:80DB`, `00:83A9`, `00:8478` | DMA uploads, scroll, HUD; per frame |
| 6% | `02:DD24` boot init | once |
| rest | menus, title, HUD, objects' state handlers, collision pair handlers, screen scripts | many small routines |

**The structural part: waits.** The game's main code waits for VBlank in
busy loops on `$AA` (23 places: `0E:822F`/`8273`/`828D`/`82BD` in the
gameplay loop, `0E:E953` the menu loop, `0E:E50D`/`E577` the title, fades
`04:B335`, `0E:93B5`-`93DF`, `0D:E3BA`/`E459`/`E469`/`EC0B`/`EC66`, screen
scripts `04:B51D`/`B549`/`B625`, streaming `0D:F750`, `0E:EF84`, `0E:BC6C`,
`00:8047`). A native routine can't wait (the program advances one frame per
call), so each wait becomes a resume point:

- **Gameplay** (`0E:8219`) runs at 30 frames a second: input and the first
  half (`04:C111` … `04:B80A`), wait for one VBlank, the second half
  (`04:C22A` … `0E:84F3`), wait for the second, brighten if fading in. As a
  per-frame step that is a state machine with two states (plus the fade-out
  at `0E:828D`).
- **Menus, title, fades, screen scripts**: the same, one state per wait.
- Until a flow is native, its natives end by jumping to the original wait
  loop (as object handlers end by jumping to `0E:877D`), so native and
  interpreted parts keep working together at every step.

**VBlank handlers**: their uploads are native (`vblank.c`); the entry
(`00:801E`, `00:8045`) and the end (`00:802E`: it waits for the joypad
auto-read, `$4212`, which takes emulated time native code doesn't spend)
stay original for now. The widescreen layer's hooks inside them (`00:80E2`,
`00:827D`) are run by the natives at the same points (`nat_exec_hooks`).

**Routines that wait for frames** can't run inside native code (VBlank is
held while it runs) nor be checked by verify mode (the reference run holds
VBlank too). Three ways around it, all used: start the native after the
wait (`04:C356`, after `04:C33F`'s pause call), hand the rest of a routine to
the original (`continue_original`), or a **guard** (`snes_set_native_guard`)
that makes the call run as original code when it could reach the wait. If
native code's call to original code runs 50M instructions, the core reports
it (it's almost always such a wait); this is how the B-button path above was
found.

**Measuring**: `profile.py` counts DMA time apart (the core counts it,
whether interpreted or native code started the transfer; profiles end with
that count) and treats the auto-read wait like the VBlank waits (idle).
After the VBlank uploads, the loop's small callees and the joypad: whole
session 4.9 s interpreted of 85.9 s (`-N off`), **~94.3% native**; four busy
levels from frame 2000: 7.1 s (11.3 s before this batch), 6.2 s with the
grid walker's arrival. Largest left: `00:801E` (VBlank entry / end), the
gameplay loop itself (`0E:8219`, listed under `0E:81B4`), `0E:B3EC`, level
loading (`04:B6C0`, `0D:F781`), `0E:9014`. Also a routine that waits
for frames (the pause, the menus) can't be called from native code, as VBlank
is held while native code runs: such calls stay original
(`continue_original` hands the rest of a routine back to the original).

**Order:** what the gameplay loop calls each frame first (the routines still
interpreted in it, object handlers, collision pairs), then the VBlank
handlers, then the loop itself, then menus and the title (the menu pointer
and buttons are done), then loading (level setup, the sound upload), boot
last. A native routine holds VBlank interrupts while it runs, and the
interpreted code it calls takes emulated time; so a native loop that still
called slow interpreted code could push the VBlank work late. Hence the
callees before the loop. Progress is measured with the profile above (interpreted working
time → 0) and checked with verify mode; once the main loop is native, the
lockstep check (native and interpreted runs side by side, WRAM compared each
frame) takes over, with native code charged the original's CPU time where
frame-exact timing matters.

### Clean subsystems

Once a subsystem's routines are all native, they can be rewritten as plain C:
names from `kaw_mem.h`, no instruction-by-instruction flag emulation, only
the registers and flags its callers actually use set exactly. Verify mode
checks them like any translation (it compares memory and the live
registers). The first is the menu pointer and buttons (`src/game/pointer.c`):
the pointer's handler `0E:E98E` with its movement `0D:ECE0` (which replaced
the literal `kaw_cursor_move`) and the button handler `0E:EA67`. The
enhanced mode's faster pointer is a setting of it (`kaw_pointer_set_steps`)
instead of a hook. Writing it found a latent bug in the literal version: its
button search started one list entry early (`ldy $5f ; dey ; dey` taken as
two subtractions of 2); harmless (that entry is the pointer or a sparkle,
never a button), so verify mode couldn't see it. These routines run only in
menus, so `tests/regress.sh` verifies three menu runs (joypad, mouse, a
mouse click) besides the levels.

### Coverage

Verification only checks code that runs. For each translation, measure which
blocks run in busy `-R` runs on all 26 levels (temporary counters, or planted
bugs: a planted bug in a block that runs shows up as a difference). Blocks
that never run stay original: the native code jumps into the original routine
at that block with `jsr_keep(r, addr)`, which is safe when the block ends
with the routine's own `rts`. In `0E:A1F0`'s helpers these are: `0E:A41D` and
`0E:A49B` (walking to a marked spot / fixed position), `0E:A4CA` (target
reached its marker), the tail of `0E:A549` from `0E:A563` (unit leaves the
level; ran 4 times) and the rope grab from `0E:A66C`.

Long busy runs: `kaw-headless -N verify -R SEED -l LEVEL -n 7000` adds random
input (like the MAME monkey script); ten such levels checked ~750,000 calls with
no difference.

Lessons so far:
- Native code that calls an original routine must give it the registers and
  flags the original call had: `0E:C107` misbehaved until A/X/Y and the flags
  matched (the verifier pinpointed the fields it wrote differently).
- Routines can have more than one entry (`0F:ECA7` jumps into `0F:ECAD`'s
  body); look for jumps into a routine and register every entry.
- The profiler attributes time spent in nested original code to the
  instructions that ran it, not to the native caller's entry.
- Some original code doesn't return but jumps to a fixed address (object
  handlers jump back into the dispatcher loop); `nat_run_until` runs it, and
  `snes_set_native_jump` registers such code as a native, with its exits.
- Original code can depend on the exact stack. The pair handler `0E:C702`
  has a `plx` with no `phx` (a bug in the game): it drops `0E:C22F`'s return
  address and returns straight out of `0E:C10B`. Native code that calls
  original code with a made-up frame breaks such code (the game hung on
  level 14). So `kaw_collide` pushes the return addresses the original would
  and ends by jumping into the handler, letting original code finish the call.
  Verify mode supports this: after a native returns, it keeps interpreting
  until the call has really ended (and reports natives that don't finish).
  As a safety net, if original code called from a native unwinds past the
  native's frame anyway, the core abandons the native (`longjmp` back to its
  dispatch) and the interpreter carries on from the machine state, which is
  what the original does when the frames match. Such "escapes" are counted
  and `tests/regress.sh` fails on them, so they get fixed properly.
- To see what original code does at some point, trace from there:
  `kaw-headless ... -N off -t trace.txt -T 200 -H 0EC75A`.
- Routines that test or pass on flags need exact flags: the `op_*` helpers in
  `kaw_util.h` (`op_lda`, `op_cmp`, `op_adc`...) set them as the instructions
  do, and `jsr_keep` calls original code without touching them.
- Carries can survive across loop iterations and even from called routines
  (`04:B915`'s `adc $23` without `clc`); track them.

`tools/analysis/profile.py` reports DMA time (charged to `sta $420b`)
separately: it can't be reduced. Of the rest, the NMI handler `00:801E`
mostly waits for the joypad read.

Next candidates (share of the remaining non-DMA work): `0E:B3EC` (~4%), `0E:94B1`, `04:D046`, `04:D0C6`, `0E:B948`, `04:B6C0`,
`0E:81B4` (2-3% each).

New translated code can use the helpers in `src/game/kaw_util.h` (register
mirror, object fields, DB-relative memory, `call_near` that hands registers to
original code and takes them back).
Not worth translating: the VBlank handlers in bank `00` (~14% by attribution):
their time is almost all DMA, charged to the `sta $420b` that starts it.

Findings from translating: the camera position is dp `$9E` (X) / `$A2` (Y);
`0F:F400`'s culling limits are where widescreen has to widen the view, and
`0F:EB37`'s centring offsets and limits where it has to re-centre the camera.
