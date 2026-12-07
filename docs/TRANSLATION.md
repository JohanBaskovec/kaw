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
2. runs the original routine until it returns as the interpreter runs it
   (`-N off`): with the scheduler between instructions (line events, HDMA,
   VBlank, the joypad's auto-read) and interrupts taken when they come. This
   is the result the run continues from. An interrupt's handler isn't part
   of the call: it runs as in play, with its translated routines run and
   verified in their turn (most VBlanks come during some verified call, so
   the NMI handler's routines would go unchecked otherwise);
3. restores the snapshot and runs the original again, with line events and
   NMIs held back, so the routine runs uninterrupted, just as native code
   does: this is the result the C function must match;
4. restores the snapshot and runs the C function;
5. compares CPU registers and flags (less what the function's flags say its
   callers never read: `SNES_NATIVE_FLAGS_DEAD` the flags, `_CV_DEAD` C and V,
   `_A_DEAD` A, `_AXY_DEAD` A, X, Y and the flags, `_C_ONLY` all of those but
   the carry, `_NZV_DEAD` N, Z and V), all of WRAM, VRAM, CGRAM, OAM, the WRAM port,
   VRAM address, APU ports, DMA and CPU I/O registers, and reports every
   difference (first ones listed in detail) between 3 and 4;
6. continues from the **original's** result (2), so verifying never changes
   how the game plays, nor when: a replay in verify mode is the same as in
   `off` mode at every frame (WRAM as the joypad is latched, frame numbers),
   while every translated call along it is checked. That is how the
   recordings are checked (below).

Running the handlers' routines in verify this way found three exits that
differ only in states forced by the sandbox: the NMI entry (`00:801E`) took
DB as 0 where the original pulls it (`pha ; plb`: open bus when the stack
pointer is off RAM); `lda field,x` on an object past the low WRAM mirror
reads the operand byte as open bus (`obj_get` puts it on the bus first, as
the instruction does); and a box action that lands on the pause (`0E:93AA`,
which waits for frames) can't be compared, so `kaw_box_action_checkable`
leaves it to the original.

(Until step 2 was added, the original ran only without the scheduler, and
the run continued from that: a routine that crossed VBlank took its NMI
late, so a verify replay drifted from the original's timing, 37 frames by
the first joypad read, and a recording's inputs landed elsewhere. The frame
buffers aren't part of the snapshots: only step 2 draws lines, so its
pictures are the ones to keep, and the snapshots are a third of the size,
which made verify mode faster despite the extra run.)

Verification nests: when a translated function runs original code that calls
another translated function (the object dispatcher runs interpreted handlers
that call `kaw_terrain`, for example), that inner call is verified on its own
the same way, and the outer function continues from the inner original's
result. So a difference is reported at the function where it starts.
Inside native code (or another verified call) there's no scheduler, so
there steps 2 and 3 are one run.

Stack bytes pushed during the call, below the final stack pointer, aren't
compared: they only hold stale pushes and return addresses that nothing
reads again. Only those: the core tracks the lowest stack pointer each run
reaches (`sp_low`), and the range from there up to the final stack pointer
is skipped. (Until this was fixed, a fixed 2 KB below the stack pointer was
skipped, and as the stack is at `$01xx` that covered the whole direct page:
natives' direct-page writes weren't compared. Turning the check on found no
differences in the regression runs or with random input on every level.)

`tests/regress.sh` runs verify mode on all 26 levels and fails on any
difference, and six runs that use the units' actions with the joypad
(`verify_act_*`: on level 1 a troop of builders from the tent, X then B; its
box chosen with A + right, run with B: the catapult and its aim, the
ladder, the barrels, the tent on an added pole, back to the tent, the ram at
a door, a catapult left alone; archers with their three boxes, classes 2, 4
and 0, the king's first box twice, each of the 8 spells; troops of the
classes level 1's tent doesn't have come from the sandbox's `army:`, spells
from `poke`), each outcome checked (verify mode has no mouse & keyboard layer,
and the units' object numbers vary with timing: the sandbox's `movetroop`
moves a troop by its group), then plays every level with random input in normal (`-N on`)
mode, failing on hangs and escapes. Its runs go through one pool, as many at
a time as there are CPUs (about 3 minutes on 4). `tests/regress.sh --quick
[LEVEL...]` runs only the frame hashes and verify on the given levels
(default 1, 6, 14) and the menus (about 35 seconds): for iterating, with the
full set before pushing. `tests/regress.sh --busy` also verifies those
random-input runs (slow). To check the checker, plant a bug: an off-by-one in the
decompressor's match length shows up as thousands of differences.

### Paths never seen in play

Branches that never run in testing used to be left to the original (the
native set the PC there and returned). They are being translated too, each
one forced and checked in verify mode:

- `-e FRAME:poke:ADDR:V` sets a variable at a frame (a camera mode, a panel
  state, the follow camera);
- `-e FRAME:force:PC:WHO:OFF:V[:N]` (sandbox, `docs/SANDBOX.md`) writes a
  word each time the instruction at PC is about to run, for N frames: in an
  object's field (the object in X or Y, or the one in a direct-page
  variable), at a fixed address, or the X register itself (`V = x`). Exec
  hooks run before verify's snapshot, and in both of its runs (the
  original's and the native's, for a PC inside a verified call), so both
  start from the forced state. Unlike the other sandbox commands, which wait
  for a level, `force` arms at once, so it reaches a level's loading (e.g.
  `-e 1:force:04D3C6:-:5D:A8:1500`, a full object pool as the units are
  placed);
- a temporary `fprintf` in the new branch shows it ran, then verify must
  report no differences (`work/` holds the scripts used).

Hooks run where the interpreter or a native's dispatch reaches the PC.
For a routine translated inside another native (a pair handler, for
instance), force at the NMI entry (`00:801E`, every frame) or at a caller
that is dispatched; `kaw_collide` runs the hooks at each pair handler's
address itself. N counts the machine's frames, which in verify mode run
ahead of the `-e` frame numbers: give a generous window (e.g. 9000).
A pair handler that no level runs is reached by rewriting the collision
pair table (`7E:FB68` + type A x 64 + type B x 2, the same on every level)
at `kaw_collide`'s entry, `0E:C107`: on level 11, the `0E:CC85` entries
(`+$BC`, `+$1BC`, `+$784`, `+$78C`) pointed at `0E:CD7C` or `0E:CFEE`.
Several forces at one PC all run. Forced states can send a read to unmapped memory where play never does:
natives must give such reads the original's open-bus value (`s->mdr` set to
the operand's last byte, e.g. `kaw_find_free_entry`'s list reads, found
with the roller forced on level 26).

Tile attributes (`7E:E100` + 2 x tile) are forced the same way, e.g. a
tile made a wall or one that burns again. Forcing can reach states the game
never makes (a unit of type `$FF` as the leader); natives then reading off
their tables must match the original's open bus too (the last byte the
instruction fetched: the operand's bank byte for `long,x`, its high byte for
`abs,x`), which `kaw_leader_panel`, `kaw_status_counts_setup` and the sprite
builder now do. A few paths stay original on purpose, the game's fatal
error screens (endless loops of colours): the type-`$14`-and-up death
(`0E:9D9F`), a level with more than 16 unit types (`04:D4D2`) and a full
screen-script call stack (`04:B7CA`).

Some "never seen" paths turned out to be seen once the right part of the
game ran: level `$1C` is the attract sequence (`-l 28`), whose loading sets
pointer mode 2 and waits 4 frames more.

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
2. Translate it **literally first**: same memory, same final register values
   (set from the values the original last loaded, compared or added: `a_set`,
   `x_set`, `cmp_flags`, `nat_adc16`, in `kaw_util.h`), same side effects (including odd ones, like a 16-bit store that clobbers the
   next byte). Track the carry where results depend on it. Comment each block
   with the original address.
3. Register it in `kaw_game.c` with `SNES_NATIVE_RTL` or `SNES_NATIVE_RTS`.
   Add `SNES_NATIVE_FLAGS_DEAD` (or `_CV_DEAD`, `_A_DEAD`, `_AXY_DEAD`, `_C_ONLY`, `_NZV_DEAD`)
   only when no caller reads them (`liveness.py --after`, below).
4. Run verify mode on several levels, then `tests/regress.sh`.
5. Later, once a subsystem is entirely native, its code can be rewritten
   freely (clearer data structures, no 65816 quirks), still checked against
   the original through the routines around it.

## Timing

Native code takes no emulated CPU time (`nat_charge` exists for when that
matters). So in `on` mode the game spends less time per frame on work and more
idling until VBlank. Results are the same; only lag frames, where the original
couldn't finish a frame's work in time, become rarer, and loading is
quicker (40 to 50 frames sooner to level 1). So a recording made in one mode
replays in the other by joypad reads (`pN:` lines), not by frames; its
inputs then land at the same point of the game's logic, but the frames
between differ, as on a faster console. Frame-exact comparisons with MAME
and the frame-hash test use `off` mode, and translated code is checked frame
for frame in `verify` mode, which keeps the original's timing (above):
`tests/regress.sh` replays each recording in `tests/recordings/` in
verify mode and compares it with the `off` replay every 1000 joypad reads
(`kaw-headless -P 1000`: a WRAM hash as the joypad is latched).
`kaw-headless` numbers frames by the machine's frame count, so a run's
frame-numbered inputs and sandbox commands land on the same frames in
verify and `off` mode (a verified call that crosses VBlank runs to its end
inside one `snes_run_frame`, and the frame it ran into isn't run again).

## Status

**Milestone 3 is done (December 2026).** In normal play the interpreter
steps no original instruction ("Toward no interpreter" below; the
regression's CPU traces check it). No translation emulates registers any
more ("Clean subsystems"). Every translated call along the recordings in
`tests/recordings/` (209,499 frames: level 1, the training levels 2 to 6,
training 6 to the first real level) is checked in verify mode, about 19
million calls with no difference, on the original's timeline frame for frame
("Verification", "Timing"). What's left is ongoing: paths no recording or
test reaches (`kaw-explore -u`, forced paths), more recordings, readability.
The history below is kept as it happened.

Early gameplay profile (5 levels, frames 2000-6000, `profile.py` with DMA time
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
| `0E:A1F0` | `kaw_unit_walk` | ~510,000 (12 busy levels) | walking-unit state handler (jump-entered, `snes_set_native_jump`) with its helpers `0E:AFCD`, `A549`, `A4BA`, `A516`, `A3F9`, `A3B6`, `A37B`, `AAF6` (ladders), `A5DE` (snake pipes' mouths, with its tile test `A66C`), `A8EE` (the level-table pipes' mouths), `D5AC`, `A9F3`, `A6DA`; `0E:A549` is also a native of its own (`kaw_exit_at_marker`, called by the climbing handler `0E:87F5`) |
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
| `0E:B3EC` | `kaw_fall_to_ground` (`effects.c`) | ~20,600 (levels 5-8) | a unit dropping to the ground: walls (look 8 px higher), gravity, flat and sloped landing (slope tables `7E:F100`/`F180`), special tiles hand over to `0E:B637`; jump native, exits `0E:877D`/`0E:B65D` |
| `0E:9014` | `kaw_spawn_units` (`units.c`) | ~2,800 per busy level | enemy waves: picks the open spawn point with the lowest score (random 0-255 + distances to the units in the first 24 group-list slots, with the original's carry quirks) and brings out the wave's next unit there (`0E:B7E5`); names `W_SPAWN_*`, `W_WAVE_*` in `kaw_mem.h`. Its exits never seen in play (no point with units left, the point's map tiles changed) return as the original does (forced on level 3) |
| `0E:9F07` | `kaw_unit_ready_shoot` (`effects.c`) | ~5,700 (level 24) | a walking unit, one time in 32, stops and gets ready to shoot (`0E:9F54`) |
| `0E:B896`, `0E:B92A` | `kaw_unit_fire`, `kaw_spawn_puff` (`effects.c`) | ~14,000-19,000 / ~150-1,300 (levels 5-8) | a unit firing one time in 128: a puff of smoke and a shot moving 4 px a frame; the shot's x picks up the puff's carry, as in the original |
| `0E:95E3` | `kaw_free_when_done` (`effects.c`) | ~5,700-12,000 | an effect object freed once its part list is done |
| `0E:DBD8` | `kaw_map_put` (`tiles.c`) | ~4,000 per level start | put a tile into the level map and its copy (`7F:670B`); when the tile there is one of six kept tiles (`0E:DBEA`) only the copy is written (never seen in play; forced through the NMI entry) |
| `0E:830B` | `kaw_leader_panel` (`mainloop.c`) | ~1,800-2,800 per level | the status bar panel for the leader's unit type: a state machine (dp `$21`, table `00:8580`) that swaps the panel graphics (2 KB to VRAM `$6000`, `00:8377`) and the status bar layout (`00:83A9`) in timed steps when the leader's type changes, through the VBlank job in dp `$90`. The three states and two waits never seen in play are translated too (checked forced) |
| `0E:C107` (update) | `kaw_collide` | | the usual empty pair handler (`0E:C249`, an `rts`) and its return path (`rts`, `jmp $c22e`, `rts`, `rtl`) now finish natively |
| `0E:C107` (clean) | `kaw_collide` (`collide.c`) | ~13,000 per busy level | rewritten as plain C (see "Clean subsystems") |
| `0E:C93A`, `0E:C702`, `0E:C3BD` (+ `CB58`, `CB44`, `CA45`, `CA1E`, `C271`, `C292`, `C2A8`) | `pair_fight`, `pair_hurt`, `pair_hit` (`combat.c`, run by `kaw_collide`); `kaw_knock`, `kaw_face_by_speed`, `kaw_spark_at`, `kaw_spark_and_knock`, `kaw_damage`, `kaw_unit_note5`, `kaw_unit_note_m17` | fights on levels 5, 6, 14-16, 25, 26 | **combat**: two units fighting (strength + a random roll, the loser sparked and knocked about, the winner hurt), a unit hurt by what it runs into (thrown back, a puff), a hit on a kind-`$0A` object. The pair handlers are entered by `0E:C22F`'s `jmp` with the original's stack, and `0E:C702` returns from `0E:C10B` directly (`plx ; rts`), which verify can't follow for a native at the handler; so they are C functions `kaw_collide` calls, and verify checks the whole collision call (checked by planting a counter in each: verify reported it on levels 5, 14, 15). The helpers are natives of their own. Paths never seen hand over |
| `0E:C3FB`, `C4E8`, `C5C0`, `C5E7`, `C6C5` | `pair_hit2`, `pair_touch`, `pair_carry`, `pair_pick_up`, `pair_hit3` (`combat.c`, run by `kaw_collide`) | levels 2-7, 13-16, 26 | more pair handlers: a kind-2 object hit, a kind-1 touched, an object carried along by another's speed, a walking unit picking something up (seven times in eight), a kind-`$20` object hitting another. `0E:C6C5` isn't in the analyser's listing (its traces never ran it), decoded by hand. Each checked with a planted counter |
| `0E:CA8A`, `0E:C2E1` | `kaw_recover`, `kaw_shooter` (`combat.c`) | ~540-880 per busy level / ~30 | object states: a unit knocked about (`0E:CB58`) waits out its timer or animation, then goes back to its unit type's own state (records `04:9EB4`..`9ECE`); an object that shoots each frame while its timer runs (then `0E:C358`) |
| `0E:B9BE`, `0E:BA29`, `0E:BA9B` | `kaw_shoot_chance`, `kaw_handler_d4ac`, `kaw_carried` (`combat.c`) | ~2,800-8,500 / 1 / ~170-215 per level | a unit shoots one time in 128 (object `$0644` in front of it); a handler set to `0E:D4AC`; something carried by a unit (its `$08`) follows it, and one time in 256 the carrier is hit and lets it go |
| `0E:B969`, `0E:B286` | `kaw_gunner`, `kaw_drop` (`combat.c`) | ~25-8,500 / ~2-29 per level | a unit with a weapon: maybe a shot, every 10 frames a puff and a sound in front of it, then turning at edges (`0E:B309`); something dropped below an object (handler `0E:B2CF`) |
| `0E:95F3`, `0E:85D1` | `kaw_burst_at`, `kaw_action_done` (`combat.c`) | ~40 / ~13-340 per level | a burst at an object (handler `0E:9638`); a unit finishing an action walks again once its animation ends (its type's timer, flags) |
| `0E:DB82`; `0E:D39F` (rest) | `kaw_puff_below` (`combat.c`); `kaw_idle_anim` (`effects.c`) | ~1,800 / ~250 in the suite | a puff below an object at random on even frames; an idle unit's spit (one time in 8) and its return to `0E:D359`, which were handed over |
| `0E:AFCD`, `0E:9B87`, `0E:9BB9`, `0E:9BF6`, `0E:AFE7` | `kaw_effects`, `kaw_effect_health`, `kaw_effect_strength`, `kaw_type_palette`, `kaw_turn_flag` (`combat.c`) | ~120 / ~20-50 per level | a unit's temporary effects each frame: a countdown in `$3C` flipping its palette, health capped at half its type's (bit 2 of `$12`) or strength doubled (bit 1), then back to the type's values and palette; the walking units' copy (`handlers.c`) calls the step natives too |
| `0E:A136` | `kaw_start_dying` (`combat.c`) | ~33 in the suite | a unit starts dying: its type's palette, a sound, its type's death animation, a new handler, and `0E:86BD` |
| `0B:ECEE` | `kaw_push_limit` (`combat.c`) | ~10-60 per fight level | a fight's push: none when one of the three map tiles that way is solid |
| `0E:D0EB` | `kaw_mover_start` (`combat.c`) | ~90 in the suite | an object's first state: its kind (`0D:F5C4`), its packed settings in `$0A` unpacked (speed, which handler, a value) |
| `0E:C8C7`, `0E:C8FE` | `kaw_special_walk`, `kaw_special_done` (`combat.c`) | levels 8, 18 | the special object, once the leader, walks left to its stopping point, waits 90 frames, then sets the level's outcome (`7F:6465`) to its kind |
| `0E:B257`, `0E:D4AC`, `0E:85A8` | `kaw_settle`, `kaw_break_up`, `kaw_hit_anim` (`combat.c`) | ~1,500 / 1 / ~130 | something placed waits, then wanders; something that breaks up into 16 pieces when `0E:A061` allows; a unit's hit animation (then `0E:85D1`) |
| `0E:9FD8`, `0E:A061` | `kaw_die_anim`, `kaw_spawn_offset` (`combat.c`) | rare | a unit's death animation (an action; handler `0E:A013`); an object `$12F8` at an offset from another |
| `04:BF5B`; `0E:9EB1` | `kaw_find_unit_of_type` (`units.c`); `kaw_unit_recover` (`effects.c`, rest) | mouse sessions / thousands | the last free unit of a type (not the leader, no target, not busy), used by the status bar's unit picking; the recovering unit's shot, which was handed over |
| `04:B588` | `kaw_text_screen_setup` (`levelsetup.c`) | ~56 in the suite | a text screen's PPU setup (tile base, BG mode 9, BG1 only, window 1), NMI on, the screen on. `04:B541` (a frame loop) stays original; `04:B517`'s steps are natives that hand the waits over (below) |
| `04:B5B7`, `04:B407` | `kaw_cutscene_hdma`, `kaw_text_buffer_clear` (`levelsetup.c`) | ~1-3 per level | a cutscene screen's start: three indirect HDMA channels (brightness from `7F:65CF`, BG2 scroll from `00:8D68` / `00:0067`), NMI on; a jump native ending at its VBlank wait (`04:B623`), which stays original with the two instructions after it. Clearing the text buffer (`7E:F368`, 2 KB) |
| `0E:E4BA` | `kaw_scene_driver_end` (`levelsetup.c`) | ~29 in the suite | the end of the scene driver (`0E:E446`, which loops over frame-waiting scenes; its steps are natives that hand the waits over, below): VBlank handler `$8051`, BG2 + OBJ on, HDMA and NMI off, screen blanked. A native placed at a branch target: nothing is pushed since the driver's entry, so it returns with the caller's `rtl` |
| `0E:BCF1` | `kaw_make_king` (`units.c`) | once per level | King Arthur: unit type 10's slot, the unit beside the entry point, made the leader, its health and strength into the type's tables |
| `0E:B764`, `0E:B7E5` | `kaw_tiles_free`, `kaw_spawn_typed` (`units.c`) | ~40 / ~10-30 per level | whether a 2 x 2 block of map tiles is free (attribute bits 0-1); a new object whose unit type is found by its template (the type records at `7E:F340`) |
| `0E:8D67` | `kaw_unit_leave` (`units.c`) | rare (level 26) | a unit leaving its type's group: the follower that targeted it takes its target, its slot is cleared and the type's count goes down; a type's last unit frees the type's slot (back on the free list `7F:645F`); an unusual follower target (never seen) hands over |
| `0E:9D32` | `kaw_kill` (`combat.c`) | rare | a unit or creature killed: off the leader / box links (`7F:646F`), out of its group, the level's count `7F:6417`, then the type's death routine (from `04:9EE4` or `7F:6709`); types `$14` and up hand over at `0E:9D9F` |
| `0E:BA38`, `0E:AA1F` | `kaw_hooked`, `kaw_troop_unit_at` (`combat.c`) | ~550 / ~470 a run | a unit held on a hook (follows the hook's position); the troop member standing at the point `$45`/`$47`, walking and idle (`0E:D5AC` for each slot) |
| `0E:B38E`, `0E:B3CF`; `0E:AFFD` (rest) | `kaw_turn_round`, `kaw_turning` (`units.c`); `kaw_unit_wander` (`effects.c`) | ~210 / ~120 in the suite | a unit turns round (speed negated, facing flipped; with a weapon, a 23-frame turn); the wandering unit's random drop and turn, which were handed over |
| `0E:E272` | `kaw_group_alloc` (`units.c`) | ~60 in the suite | a free unit group for a unit type (its six slots cleared); taken groups are skipped (checked forced) |
| `0E:BC7B`; `0E:946C` (rest) | `kaw_level_kind_setup` (`loading.c`); `kaw_special_meets` (`effects.c`) | once per level / rare | a level's start by its kind (`03:FDF6`): `0D:E68B` for kind 2, then `0D:E752` (for any kind, as the original); the special object arriving and becoming the leader (handed over before) |
| `0D:E8ED`, `0D:E999`, `0D:EA62`, `0D:EAC1`, `0D:E578`, `0D:EC80` | `kaw_level_camera_setup`, `kaw_level_tables`, `kaw_level_events`, `kaw_unit_slots_init`, `kaw_panel_tables_init`, `kaw_hdma_tables` (`levelsetup.c`) | once per level | a level's starting tables from the ROM's per-level records: camera start and limits, sprite buffers, palette words, spawn entries, a 256-byte block, six words, scripted events, the unit type slots, the status bar's tables; three HDMA channels and their 512-byte table. The routines next to them that decompress (`0D:EA3C`, `EAEE`, `EB5C`) wait for frames and stay original |
| `0D:F04D`, `0D:F0E3`, `0D:F0F5` | `kaw_number_tiles`, `kaw_level_entry`, `kaw_level_options` (`levelsetup.c`) | ~400 on level 26 / once per level / levels 8, 18 | a number as two digit tiles (8 x 16, at 7F:5270); the level's entry point (dp `$E6` / `$E8`); the level's 16 option bytes (digits in `0B:8000`'s records) |
| `0D:F0A9`, `01:FE97`, `01:FEF2` | `kaw_number5`, `kaw_level_tent`, `kaw_tile_addr_left` (`levelsetup.c`) | the score screen / once per level / bombs (~400 on level 30) | a five-digit number into the text buffer (`7E:F368`, digits from DB `$9259`); the level's units in the tent (`7F:FF0B`, `7F:FF0D`..`FF1B`, from `0B:A142` / `0B:A35E`); the map address of the tile left of an object (a falling bomb) |
| `04:C636`, `04:C4DB` | `kaw_assign_unit_type` (`units.c`), `kaw_joypad_y` (`input.c`) | ~6-11 / ~30-150 per level | giving the picked unit the type chosen in the status bar (count taken from the type, the last ones or none found (`0E:935C` returns `$FFFF`: the count goes back), its picture, type record and animation tables `7E:F228`..`F318` rewritten; reached from `04:C5E9`, B while picking, which runs as original code); Y with a direction: camera mode 1 and the nearest unit that way (`04:C7DE`) |
| `04:CBCD`, `CBFF`, `CC35`, `CC6B`, `CCA1` | `kaw_type_upload1`..`5` (`units.c`) | one sequence per type change | the unit type change's five upload steps (states of the table at `04:CBC1`): each waits for the VBlank job to be idle, queues one of the new type's picture uploads (source, size, VRAM address) and moves on; the last ends unit picking |
| `04:C029`, `04:C034`, `04:C055`, `04:C09E`; `0E:B6D8` (rest) | `kaw_joypad_right`, `kaw_joypad_left`, `kaw_turn_right`, `kaw_turn_left` (`units.c`); `kaw_respawn_wait` (`effects.c`) | ~10-17 per level / ~500-2,400 | the joypad's left / right: the leader turns (speed $91D5 that way, facing bit, turning flags) unless bit 7 or 11 of `$0E`; the unit maker's spawn (the next of 16 slots: a unit there, walking left or right), which was handed to the original |
| `0E:E5F2`, `E5FC`, `E614`, `E62A`, `E649`, `E651`, `E659`, `E666`, `E6CF`, `E6FC` (+ `E709`), `E710`, `E75B`, `E777`, `E78A`, `E7A8`, `E7C3`, `E7F0` | `kaw_script_*`, `kaw_clear_text_long` (`script.c`) | the attract demo and tutorials | **the input script engine's opcodes** (scripted play: position `7F:6575` in bank 0A's script from `$E7B8`): advance, pick a unit, wait (state 1, or 10: `E62A`, found by `kaw-explore` on level 21), states, send out a unit type from the tent (`E6CF`, through `04:C658`, which shares `04:C636`'s tail `04:C6C3`), a box as the leader's action (`E6FC`: `0E:9302` can wait for frames, so the call is handed over and `E709` is a native of its own), the leader, text, the VBlank handler, a value up / down to a limit, call / return (a stack at `7F:657F`). Entered by a jump with X = the position, each ends with `rts`. `E808` (a nested `04:B633` call) is native: it calls the screen script natively, as nothing in it waits there |
| `0E:E72C`, `ED7D`, `EE5F`; `EDA1`, `EE34`, `EE4D`; `0D:F12E` | `kaw_script_routine`, `kaw_script_tally`, `kaw_script_flag`; `kaw_score_box`, `kaw_score_to_zero`, `kaw_score_up`; `kaw_options_texts` (`script.c`) | the score screen; the original Sounds screen | more of the script's opcodes (table `0A:F393`): `$10` calls a routine (the position and the step's state kept around it), `$11` counts the shown score towards its target (1/32 of the way a frame, `0E:EEED`, with a tick: the sound command `0E:BFDC`), `$16` sets `7F:6573`; the routines the score screen calls: the score box, adding the points to the total (counting down to 0 / up to it). The original main menu's Sounds screen's texts (music, surround). The opcodes not seen in testing (`$03`, `$04`, `$07`-`$09`, `$0A`, `$17`-`$19`) stay original |
| `0E:EAB9`, `EAD2`, `EAEB`, `EAFB`, `E839`; `0E:823A` | `kaw_script_operands`, `kaw_menu_operands`, `kaw_menu_text`, `kaw_menu_button`, `kaw_text` (`script.c`); `kaw_gameplay_after_input` (`mainloop.c`) | menus | the menu engine's script (bank 01 from `$F972`, its loop at `0E:EA9C` dispatching each opcode): operands, a text, writing a text into the text buffer (`7E:F368`; control bytes: 1 attribute, `$0D` next row, 0 end), a button (object `$1238`: position, action, kind, the option's current value); and the gameplay loop after the input as a native of its own, which the original reaches when the input was handed over |
| `0E:9638`, `0E:9698`, `0E:D491` | `kaw_sparks`, `kaw_free_when_done2`, `kaw_triple_sparkle` (`effects.c`) | ~370-1,200 / ~5,000-8,800 / ~1,800-2,800 | sparks spread over a box while a countdown lasts (with the original's carries); an object freed when its parts are done; three sparkle chances per frame |
| `00:801E`, `00:8045`, `00:8038` | `kaw_nmi_entry`, `kaw_nmi_level`, `kaw_nmi_exit` (`vblank.c`) | ~2,800 each (3,000 frames) | the NMI handler's fixed parts: save the registers and jump to the first VBlank part; in a level, streaming only when the main code is behind, else the second part; after the joypad auto-read wait (which stays original: it waits for emulated time), joypad, VBlank count, registers back, `rti`. Verified by instruction count |
| `0E:8219`, `0E:8236`, `0E:827A` | `kaw_gameplay_first_half`, `kaw_gameplay_second_half`, `kaw_gameplay_next_frame` (`mainloop.c`) | ~900 each per 3,000 frames | **the gameplay loop** between its VBlank waits: each native runs from just after one wait to the next wait loop (jump natives ending at `0E:822F`, `0E:8273`, or the fade-out `0E:828D`); the waits stay original. On a frame where the input may wait for frames (Start or B newly pressed, a mouse click or the left button held: the pause, unit actions), the second half hands its call to `04:C22A` over, so the input runs at the top level, where the original can wait; the routines it calls still run natively. Verify mode runs such frames as original code (guards), as its reference run can't pass a frame wait |
| `04:C22A` | `kaw_input_frame` (`input.c`) | ~870 per 3,000 frames | per-frame input: status bar counters, newly pressed buttons, the joypad routine. When the input may wait for frames it runs from its second instruction as original code (reached at the top level, as above) |
| `0D:F547`, `0D:F5C4`, `0E:9211` | `kaw_blink_tiles`, `kaw_map_offset` (`tiles.c`), `kaw_blink_handler` | ~3,700-5,700 | blinking map tiles: a 2 x 2 block switching between the level as loaded and four other tiles |
| `0E:BB2F` | `kaw_roll` (`effects.c`) | ~2,400 (level 1) | a rolling object's state handler; breaking, the slope the other way and moving left (never seen in play) are translated too, checked forced |
| `0E:C005` | `kaw_sound_at` (`effects.c`) | ~50-2,600 | positional sound: volume / pan entry by distance from the view's centre, sent to the sound CPU's ports |
| `0E:FCB5`, `0E:932E`, `0E:BA31` | `kaw_camera_offset`, `kaw_unit_group_action` (`mainloop.c`), `kaw_grid_walk_handler` | ~2,300 / ~2,600 / ~950-20,000 | small per-frame pieces; the camera offset of levels `$15` / `$0B` (drawn with a moving layer) is inline now; a unit group action not reached in testing hands over to the original |
| `02:DD24` | `kaw_boot_init` (`mainloop.c`) | once, at power-on | the hardware's start: every PPU and CPU I/O register, VRAM (all of it, twice), OAM (sprites at -2, -2), the direct page and WRAM from `7E:2000` cleared (verify compares VRAM, OAM and CGRAM too) |
| `00:84B3`, `00:8406` | `kaw_bg3_window` (`vblank.c`, and inline in `kaw_vblank_level`) | every frame on levels `$0B`, `$15` | the two levels drawn with a moving BG3 layer: its window as an HDMA table at `7F:65CF` (the window's top `$48` above the layer's scroll, its bottom `$A8` below; parts over 127 lines split in two), the window's edges (dp `$EA`) from the horizontal scroll, BG3's scroll, mode 1 |
| `0E:D75A` | `kaw_catapult_troop` (`actions.c`) | a catapult built (the regression's catapult runs) | the troop at the head's place around the new catapult: three walk off to work it (handler2 `0E:D7E8`, work positions `$FF`, then `$24` less each), the next stops waiting |
| `0E:9ADB`, `994E`, `9AC4`, `9989`, `98EF`; `0E:9C1F`, `9C48` | `kaw_spell_strength`, `kaw_spell_heal`, `kaw_spell_protect`, `kaw_spell_halve`, `kaw_spell_kill`; `kaw_spell_cloud`, `kaw_spell_cloud_step` (`actions.c`) | each spell in the regression's spell runs (once each); spell 10's object ~300-1,200 frames | the spells that act on every unit on screen of one side (the loop `0E:9AE9`, side in dp `$0E`: 0 = the player's units, state bit 0 clear; effect from `00:8746`): spell 2 strengthens the player's units (state bit 1 for 600 steps, `$3A` doubled: probably attack strength); spell 0 heals them (full health, state bit 2 for 4 steps); spell 4 protects them (state bit 2 for 1200 steps: no damage, health kept at half at least); spell 12 halves the enemies' health (minus 1; they die below 0) and stops them; spell 18 kills the enemies. Spell 10 makes an object 125 pixels left of and 100 above the caster that drops another object (template `$0744`) one frame in 16 at random until its `$1E` runs out. The regression's spell runs put two enemies on screen for the enemy spells |
| `0D:E35F`, `0D:E473` | `kaw_level_load_start`, `kaw_level_load_end` (`loading.c`) | once per level | a level's loading routine before its first wait (palette, VRAM uploads, screen registers) and after its last fade-out wait (level `$1C` first sets pointer mode 2; seven upload / copy loops; an RTL native, nothing being pushed there); the waits and the middle stay original |
| `0E:890B` (update) | `kaw_fall` | | the block at `0E:8A23` (objects with movement flag `$40`: the tile under them) is native up to its common end |
| `0E:DA38` | `kaw_block_draw` (`tiles.c`) | 112 per block | a block of map tiles drawn row by row as its counter rises (54 tile writes a frame through `0E:DBD8`) |
| `0E:B948`, `0E:8F3A`, `0E:E75F`, `0E:9375` | `kaw_rise`, `kaw_spark_fall` (`effects.c`), `kaw_clear_text` (`hud.c`), `kaw_random_long` | ~1,100-3,100 / ~500-1,000 / ~6-14 / ~14,000 | a rising object; a spark then a fall; clearing the 2 KB text buffer; the random routine's `jsl` entry |
| `0E:B637`, `0E:B65D`, `0E:B6D8`, `0E:AFFD`, `0E:99C3`, `0E:BB03`, `0E:BB0F`, `0E:C358`, `0E:B81A` (+ `0E:B856`, `0E:B87A`), `0E:D435`, `0E:91A1`, `0E:946C`, `0E:94F9` | `kaw_drift`, `kaw_landed`, `kaw_respawn_wait`, `kaw_unit_wander`, `kaw_maybe_appear`, `kaw_bob_start`, `kaw_bob`, `kaw_countdown_parts`, `kaw_drip` (+ `kaw_drip_setup`, `kaw_drip_spawn`), `kaw_unit_throw`, `kaw_tile_watch`, `kaw_special_meets`, `kaw_special_waits` (`effects.c`) | ~70-9,400 each | more object state handlers: their frequent paths (countdowns, random checks, drifting, bobbing, drips, throws, objects appearing near the view); rarer branches not seen in testing hand over to the original at their first instruction |
| `04:C48D`, `04:C5C7` | `kaw_joypad_actions`, `kaw_camera_pick` (`input.c`) | ~1,000-1,400 / ~600-900 | the joypad's action and camera-mode-2 checks: B's tests, entering mode 2 with X (all four paths shown checked by planted bugs), leaving it with X; only a unit action starting (`jsl $0e9302`, which can wait for frames) hands over, at `04:C4A6`, and those frames are the original's in verify mode only (guard `kaw_joypad_actions_guard`); Left / Right in mode 2 hand over |
| `0E:87F5`, `0E:8EF0`, `0E:9E73`, `0E:9E42`, `0E:9E14`, `0E:D39F`, `0E:B070`, `0E:B199` | `kaw_climb`, `kaw_spark_fall2`, `kaw_unit_recover`, `kaw_unit_pause_chance`, `kaw_unit_knocked`, `kaw_idle_anim`, `kaw_unit_action_end`, `kaw_random_spot` (`effects.c`) | ~150-3,100 | more object handlers: climbing a ladder (leaving it hands over), sparks, recovering, idle animations, end of an action, random map spots; branches not seen in testing hand over |
| `0D:EECA`, `0D:EF17`, `0D:EF4B`, `0D:EC3C`, `0D:EC1B` | `kaw_panel_rebuild`, `kaw_panel_blank_pictures`, `kaw_panel_boxes`, `kaw_text_upload`, `kaw_scene_setup_grid` (`loading.c`) | once per level | the status bar panel's graphics and boxes rebuilt (copy loops), the text buffer to VRAM, the occupancy grid cleared (a jump native ending before `0D:EAEA`, which waits for frames, as `0D:EB5C`'s decompression does) |
| `04:CCD8`, `04:CD68`, `00:802E`, `00:8344` | `kaw_table_idle`, `kaw_nmi_end`, `kaw_vblank_job` | each frame | single instructions run every frame: the per-frame tables' idle state (`rtl`), the VBlank end's `rep #$30` and its job dispatch (`jmp ($0090)`) |
| `04:C15C`, `04:BD64`, `04:BCEC`, `04:BB06` | `kaw_mouse_read`, `kaw_mouse_motion`, `kaw_mouse_clamp`, `kaw_mouse_level` (`mouse.c`) | ~1,700 per mouse session | **the SNES Mouse in levels**: reading it (serial motion bits, buttons, the frame they change), the pointer moving and kept on screen, the arrow pointing from the leader and the hand over the status bar. Clicks on every row are native too: a left click on the play area jumps to the direction's command (`jmp ($0008)`), the right button held scrolls (through the menus layer's `04:BB59`), a click on the middle rows picks the type's nearest unit (`04:BF5B`) or toggles unit picking, the bottom row picks the unit type (DB `$011A`). Handed over: frames with no leader where the original reads it, and two calls that can leave by other ways than their return (`04:BF8D` in unit picking, at `04:BE3D`; the action `0E:9302`, at `04:BE37`): calling them from a native hung normal play (verify can't see that: the original doesn't return there either), so the regression now has mouse sessions in normal play (`busy_mouse_1`, `busy_mouse_12`) and verified (`verify_mouse_12`). The frame guard now lets mouse frames run natively too (buttons unchanged and the left one not held). `04:C1D9` (`kaw_mouse_speed`): setting the mouse's speed (reads with the latch held until the 2 speed bits match `$1FB6`, at most 16 tries) |
| `0E:8AFE`, `0E:8C48` | `kaw_fire`, `kaw_fire_spread` (`effects.c`) | ~30-380 per level with fire | **fire**: a burning object tries to spread to the four tiles around it (a burnable tile, attribute bit 11, not yet burning, W_MAP_COPY bit 13, catches: template `$0144`), retries every 5 frames up to 90 times, then the tile burns out (its burnt version from `7E:E900`); translated whole; a burnt tile that burns again (never seen in play) starts over, checked forced (tile 0 given attribute bit 11) |
| `04:C87A`, `0E:FCF4` (first part) | `kaw_picture_copy` (`hud.c`), `kaw_level_objects` (`loading.c`) | rare / once per level | a unit type's picture block (an unrolled copy, 12 rows of 32 words); the level's fixed objects from the table at `08:E7AF` (allocated, 20-odd fields filled, chained); the rest of `0E:FCF4` stays original |
| `04:D3C6`, `0D:E752` | `kaw_level_units`, `kaw_level_spawn_points` (`loading.c`) | once per level | **level setup**: the enemy waves (`0B:AA82`) and the level's units (`0B:B670`: spawned, a unit-type slot each, new types' data from `04:9ED6`, position and goals); the spawn chance, the level's settings entry, the spawn points (tile pairs) and each point's goal and unit count from the nearest entry in `0B:EADC`. A failed spawn (no free object, forced) goes on from offset `$000B` of the table, as the original; a full type table (the original's lock-up screen) hands over |
| `0D:E1E3`, `0D:E198`, `0D:E1B9`, `0D:E1C9`, `0E:E2B0` | `kaw_init_objects`, `kaw_init_65cf`, `kaw_init_6559`, `kaw_init_fb68` (`loading.c`), `kaw_make_unit` (`units.c`) | once per level / 10 (level 26) | the object pool and unit tables reset at a level's start (free list, group lists, the first four unit types), three small table setups; making a new unit at the focus point (from unit picking): fields, group list, type values |
| `04:D2C5`, `0D:F66E`, `0D:E68B` | `kaw_hdma_setup` (`loading.c`), `kaw_tiles_ahead`, `kaw_find_doors` (`tiles.c`) | once per level / ~50-100 | the HDMA channels and windows set up at a level's start (levels `$15` / `$0B`: channel 7 and BG3's window too); whether the three tiles ahead of a unit block it; the map's door tile pairs (`$1C8`/`$1C9`, `$1CA`/`$1CB`) |
| `0E:E4F0`, `0E:E4FA`, `0E:E514`, `0E:E533`, `0E:E57E` | `kaw_scene_*` (`mainloop.c`) | each title / attract frame | **the title / attract scene loop** (`0E:E4D8`) between its VBlank waits, like the gameplay loop: the scene script's command, objects, sprites; a button press skips (script to `$05BC`); the natives end where the original pushes / pulls the leader or waits; mouse mode hands over |
| `0E:E3BD`, `0E:E424`; `0E:E673`, `0E:E677`, `0E:E71E`; `0D:F1E8`, `0D:F229` | `kaw_ending_*` (`mainloop.c`), `kaw_script_spawn_*`, `kaw_script_credits_text`, `kaw_credits_text`, `kaw_text_cell` (`script.c`) | the ending, after the last level | **the ending**: its scene loop (one frame in two, the wait at `0E:E41D` a resume point), the script commands that make the parade's objects and units, and the credits' text writer (a byte per tile into the tile buffer, 1 = a new attribute word). Reached with the targeted run in "Forced rare paths" (level 21, `poke:7F6465:2`) |
| `0E:D0B8`, `0E:D0E3` | `kaw_boss21_attr_clear`, `kaw_attr_clear` (`combat.c`) | level 21's boss hit | attribute bits `$0E00` cleared on the seven parts at DB `$0775`-`$0781` (from the pair handlers `0E:CC85` and `0E:CF4D` on level `$15`); the last original code exploration round 5 found (555 finds, all checked without differences) |
| `0E:BE11`, `0E:BEE0` | `kaw_hud_objects`, `kaw_pointer_objects` (`hud.c`) | once per level | the status bar's objects (marker, leader's picture, type box) and the mouse pointer and its marker |
| `04:B6C0` | `kaw_script_vram_copy` (`loading.c`) | level loads | screen-script VRAM copy |
| `0D:F782` | `kaw_copy_to_buffer` (`loading.c`) | level loads | copy into the streaming buffer; jump native ending at the stream (`0D:F724`, below) |
| `0D:F724`, `F70E`, `F754` | `kaw_stream_start`, `kaw_unpack_stream`, `kaw_stream_next` (`loading.c`) | level loads (~30 per level) | **the streaming to VRAM split at its wait**: a buffer (`7F:670B`) handed to the VBlank handler in chunks of `$BB8` bytes, one a frame (dp `$17`, `$0A` left, `$8C` = 1). The natives end at the wait loop (`0D:F750`, `lda $AA : beq`, which stays original so frames pass); the one after it picks up where the loop exits, adds the next chunk and ends at the wait again or at the `plp : rts` (`0D:F765`). `F70E` unpacks (`02:E108`) into the buffer first, its size from `7F:FF49` |
| `0D:F79D`, `0D:EA3C`, `0D:EB5C` | `kaw_unpack`, `kaw_level_attrs`, `kaw_unpack_2000` (`loading.c`) | level loads | the decompressor's wrapper (`02:E108` from dp `$08`/`$0A` to `$0C`/`$0E`); the level's tile attributes (`03:F746` / `F786`) to `7E:E100`; `0F:F6E6` to `7E:2000` |
| `0D:EAEE`, `EB0D`, `EB1F`, `EB38` | `kaw_level_gfx_1` .. `_4` (`loading.c`) | level loads | the level's graphics to VRAM in four steps around the streaming calls (each a jump native ending at the `jsr` to the stream, so the stream's waits stay where the original has them): the level's tiles (`03:F30C` / `F34C`), `01:8000`, the level's packed tiles (`03:F28C` / `F2CC`), and the last one (`03:F20C` / `F24C`) unpacked to `7F:3A68` |
| `0D:E3BE`, `E3E4`, `E40C`, `E42B` | `kaw_load_fade_in`, `kaw_load_map`, `kaw_load_tiles`, `kaw_load_tiles_2` (`loading.c`) | level loads | the rest of a level's loading (`0D:E35F`) after its first wait: the fade in over 15 frames (dp `$96`, the wait `0D:E3BA` stays original), then the level's tiles (`03:F08C` / `F0CC`) streamed to VRAM `$2000`, its map (`03:F48C` / `F4CC`) unpacked to `7E:2000`, `03:F10C` / `F14C` to VRAM `$7000` and `03:F18C` / `F1CC` to `$6C00`, each native ending at the `jsr` to the stream; the map's one ends at `0D:E407`, where the "map loaded" hooks are (`home.c`, `level.c`, `save.c`) |
| `0D:E44B`, `0D:E46D`, `0D:E460` | `kaw_fade_out_start`, `kaw_fade_out_step`, `kaw_fade_out_1c` (`loading.c`) | level loads | the fade out before the end of the loading, split at its wait (`0D:E469`): dp `$96` down one a frame, then `0D:E473` (`kaw_level_load_end`). Level `$1C` (the attract sequence) waits 4 frames more (`0D:E459`, original), then `kaw_fade_out_1c` (`0D:E460`) sets dp `$00` |
| `0E:C0AD`, `C0C5`, `C0D5`, `C0FE` | `kaw_sound_upload` (`effects.c`) | at boot (~25,000 bytes) | **the sound CPU's program upload** (`0E:C0A4`, the SPC700 boot ROM's protocol): natives at its four waits for the sound CPU's echo. They poll the port while letting emulated time pass (the read when the original's `cmp` reads it: 30 master cycles in), so the sound CPU runs and answers; in normal play a call goes on through the bytes until the end of the scanline, then leaves at the wait it's at, so line events and frames go on as usual; under verify it does one step. Under verify, a guard (`kaw_sound_upload_ready`) runs them only once the echo is there, so verify checks the steps (one byte in 16, ~1,600 a boot, since every verify run boots) rather than ~340,000 polls (an unguarded run verified all four, block and header steps included, with no mismatch). The audio after it matches the interpreter's apart from phase |
| `0D:EB84`, `EC0F`, `EC32` | `kaw_text_screen`, `kaw_text_screen_fade`, `kaw_text_screen_end` (`loading.c`) | before each level | the text screen's setup (`0D:EB79`) split around its screen script (original: it waits), its fade-in wait (`0D:EC0B`) and the streaming (`0D:EAEA`): VBlank handler, VRAM `$7C00` cleared, the palette, the text (`01:F82F` the first time, marked by `$5422` in `00:012C`, then `01:F8D4`) written and uploaded; after the fade in `7E:A000` cleared, the level's graphics; then `0F:F6E6` unpacked and the VBlank handler `$8051` |
| `0E:E8AF` | `kaw_menu_setup` (`mainloop.c`) | each menu screen | a menu screen's setup after its screen script (`0E:E8A4`, `04:B633`: its commands wait for frames, so that part stays original), up to the menu loop's top (`0E:E92B`): the VBlank handler `$806A`, screen `$0148`'s extra (`0E:ED74`), brightness 0, the script words cleared. Screens `$0356` (two texts, `0E:E839`), `$02CC` (`0D:F12E`) and `$0380` (`0D:F238`), never seen in play, forced |
| `0E:93AA`, `93BC`, `93CE`, `93E6` | `kaw_pause_start`, `kaw_pause_dim`, `kaw_pause_input`, `kaw_pause_brighten` (`mainloop.c`) | each original pause (menus layer off) | the original pause split at its two-frame waits: dims 15 → 8, reads the input (`04:C111`, `04:C15C`, `0E:E974`) until it says to go on, brightens back (the step `0E:93EF` is `menus.c`'s). Regression run `verify_pause` |
| `0E:E92F`, `0E:E957` | `kaw_menu_frame`, `kaw_menu_after_vblank` (`mainloop.c`) | each menu frame | **the menu loop split at its VBlank wait** (`0E:E92B`..`E96F`): the frame's work up to the wait (`0E:E953`, or `0E:E940` when the menu ends), then after the wait up to the loop's top (`0E:E92B`) or the fade (`0E:E96F`). They start after the `E92B` hook (which can load a save) and leave the `E96F` fade native (`menus.c`) in place |
| `0E:EE7B` | `kaw_scene_setup` (`loading.c`) | level loads | scene setup before a level |
| 22 frame waits (`04:B335` .. `0E:EF84`, `0E:BC6C`) | `kaw_frame_wait` (`mainloop.c`, table `frame_waits`) | every wait | **the frame waits**: every `lda $aa : beq *` or `lda $aa : cmp #n : bcc *` loop (16- or 8-bit) is one native that reads the VBlank counter and, until it's there, lets the loop's own time pass (54, 78 or 62 master cycles a pass) up to the end of the scanline, then leaves at the loop, so line events, the NMI and the frame go on as usual; once the count has come it leaves at the loop's exit with A and the flags as the loop leaves them. Under verify one pass, and a guard verifies only the pass that leaves. Level 6 after 6,000 frames: the same WRAM as without them |
| `0E:8004`, `0E:803C`, `0D:F039` | `kaw_boot_setup`, `kaw_boot_delay`, `kaw_flags_641b_init` (`mainloop.c`) | once, at power-on | the game's start after the sound upload: sound and unit state, then the `$FA00`-pass delay loop (88 master cycles a pass, ~16 frames) for the sound driver, done like a frame wait (time charged, resumes at the loop; only the last pass verified), then command `$10` to the sound CPU |
| `0E:BF95`, `0E:BFA4` | `kaw_copy_sound_data` (`loading.c`) | once, at power-on | banks 05 and 06 (64 KB of sound data) copied to `7E:2000` / `7E:A000` a word at a time. They take ~13 frames each in the original, so they charge each pass's time (146 master cycles) and resume at the loop like the waits: without that the whole boot ran several frames early and every later frame of a scripted run differed (WRAM hash after 3,000 frames on level 6), with it the hash is the same as before |
| `0E:8294`, `0E:82C4` | `kaw_gameplay_fade_out`, `kaw_gameplay_end` (`mainloop.c`) | each level left | the gameplay loop's end after `7F:6465`: the screen dims a step per two-frame wait, then forced blank, windows and HDMA off, the 5-frame wait, NMI off, `0D:E198`, the loop's `rtl` |
| `0E:BC3B`, `0E:BC72` | `kaw_level_display_start`, `kaw_level_display_on` (`loading.c`) | level loads | a level's display starts: DMA, HDMA and NMI off, windows (`04:D2C5`), VBlank handler `$8051`, brightness 0, NMI on; the 10-frame wait (8-bit, a frame wait); then its HDMA channels (`03:F706` by level) on |
| `0D:E333`, `0D:EF9C`, `04:B67D`, `04:B6AE`, `04:B798`, `00:80A7` | `kaw_level_palette`, `kaw_unit_blocks_init` (`loading.c`), `kaw_screen_palette`, `kaw_screen_vram_address`, `kaw_screen_call` (`loading.c`), `kaw_vblank_text` (`vblank.c`) | level loads, text screens | a level's palette (511 bytes to CGRAM); four `$120`-byte blocks at `7F:E70B` (the variant from `04:8706` never seen: original); screen script steps (palette, VRAM address, call with the return stack at `7F:657F`; a full stack hands over); the text screens' VBlank handler (brightness, one queued DMA) |
| `0E:E598` | `kaw_script_step` (`script.c`) | each frame of a scripted scene | the input script's step: a wait counting down, or the next opcode's handler (`0A:F393`, entered by its `jmp ($0008)`; the handlers are natives); state `$0A`, the same wait that a button ends (never seen in play, forced) |
| `0E:F192`, `F1DB`, `F6A0`, `F6EA`, `F731`, `FB47` | `kaw_boss_hold`, `kaw_boss_go_right`, `kaw_boss_walk_left`, `_right`, `kaw_boss_stop`, `kaw_spark` (`bosses.c`) | levels 4, 11 | more of the bosses' script actions (head held or moving, parts animated or stopped by state bits `7F:078F`) and the Steam Hammer's sparks. The spark's exit when no slot is free (`0E:FB52`, a `jmp` to an `rts`) was forced and run natively and checked against the bytes, but verify can't check it: the full pool left behind makes an enclosing call's original wait past verify's limit (verify holds NMIs back) |
| `0E:C581`, `0E:C630`, `0E:CC85` | `pair_carry_hurt`, `pair_pick_up_6`, `pair_cc85` (`combat.c`, run by `kaw_collide`) | levels 5, 6, 7, 11, 21 | an object of kind 5 carrying the other and hurting it; a unit of collision type 6 picking the other up; a type-`$1E` object meeting another (the hurt paths, never seen in play, forced) |
| `0E:A09D` | `kaw_random_near` (`effects.c`) | level 6: 90 | an object (`0E:A0D1`) at a random offset (-15..16) from another |
| `0E:A013`, `0E:B15A`, `0E:B176`, `04:CCE5`, `04:CD23` | `kaw_followed_countdown` (`units.c`), `kaw_trail_start`, `kaw_trail` (`effects.c`), `kaw_list_upload_3`, `_2` (`units.c`) | 1-121 a run | an object the camera follows until its count ends the level; a 30-frame object leaving effect `$0AC4` behind; the unit lists' uploads. `kaw_roll` (`0E:BB2F`) now does its slope and moving-right paths too, and `kaw_status_counts_setup` the unit types `$0A` / `$0C` (army counts from `7F:FF21` / `FF2B`) |
| `04:BE8C` | `kaw_mouse_pick` (`units.c`) | mouse runs (41 on level 14) | the SNES Mouse code's search for the unit nearest the point (`|dx| + |dy|` below 18, the leader excluded). Finding one (the marker on it; a click makes it the leader) and a click on nothing (the leader's action, `0E:9302`) were never seen in play; translated and checked forced (a unit slot and the pointer poked). Normal-play mouse runs end with the same WRAM as without it |
| `04:B75A` | `kaw_screen_jsl` (`loading.c`) | ~50-190 a run | the screen script's call step: the operand's routine entered as by `jsl` with its return (`04:B784`, original) and the saved cursor and state pushed by hand. Some of the routines it calls wait for frames (level load start, fades, the text screen, the gameplay start, the level display), so verify could not see them return and spun to its bound; a guard (`kaw_screen_jsl_checkable`) leaves those calls to the original under verify only |
| `00:8074`, `00:827D` | `kaw_vblank_level_first`, `kaw_vblank_sprites` (`vblank.c`) | each level's first frames | the VBlank handler's first frame in a level (2 KB from `7E:F368` to VRAM `$7800`, then the level handler `$80DB`), and the sprite upload it jumps to (the level handler's tail, now shared) |
| `0E:F1A6`, `0E:F625`, `0E:A02D` | `kaw_boss_go_left`, `kaw_boss4_puff` (`bosses.c`), `kaw_burst_pieces` (`effects.c`) | levels 3, 4, 11, ... | the boss head moving left (the mirror of `F1DB`); the puff and spark when level 4's boss eats; a burst and three pieces, then the object done. `kaw_unit_blocks_init` now does level 8's variant (`$240` bytes from `04:8706`) too |
| `04:C7DE`, `0E:8D44`, `0E:E231`, `0E:8F74` | `kaw_unit_step`, `kaw_leader_handover`, `kaw_troop_new` (`units.c`), `kaw_piece` (`effects.c`) | levels 1, 4, 6, 11, 12, 14 | the nearest free unit in a direction (the four tests `C824`/`C838`/`C84D`/`C863`, picked by dp); handing the leader over; a new troop (A = -1 at `E254` when it's already one or no group is free; checked forced); a piece flying off at a random speed. `kaw_status_icons` now does the dead and health-1 icons, `kaw_camera_pick` left, right and B |
| `0D:F6EB`, `0D:F767`, `0D:F636`, `0E:BC1C`, `0E:EF96` | `kaw_level_words_ff21`, `kaw_copy_long_45`, `kaw_level_title` (`loading.c`), `kaw_panel_start` (`mainloop.c`), `kaw_clear_text_long` | each level's load | the level's 10 words to `7F:FF21`; a copy of `$45` bytes from `[$08]` to `[$0C]` (an odd count: original) (these two charge the original's time: without it a level loaded about half a frame sooner, and the mouse & keyboard tests, which click at fixed frames, failed); the level's title text; the gameplay's panel and VBlank handler set up; `EF96` is another `jsr $e75f : rtl` |
| `04:B6EB`, `04:B70C` | `kaw_screen_poke8`, `kaw_screen_poke16` (`loading.c`) | ~2,000-11,000 a run | screen script steps: a byte / a word written to a 24-bit address |
| `0E:D2BB`, `0E:D2E0`, `0E:E38A`, `0E:93F4`, `0E:BBDD` | `kaw_count_to_d2e0`, `kaw_anim_to_a1f0`, `kaw_count_to_a1f0`, `kaw_copy_speed_0771`, `kaw_burst_to_8cba` (`combat.c`) | levels 1, 12, 13, 21, 26 ... | state handlers: count down then an animation; wait for the animation then walk (facing right never seen in play, checked forced); count down then walk (a free unit becomes the followed one); copy the speeds of the object in `7E:0771`; a sound, a burst and three pieces |
| `0E:9417`, `0E:C2BE`, `0E:F2F3`, `0E:F7F0`, `0E:A4F6`, `04:BF8D` | `kaw_new_1438` (`effects.c`), `kaw_shooter_start` (`combat.c`), `kaw_puff_near`, `kaw_new_0444` (`bosses.c`), `kaw_leave_troop` (`actions.c`), `kaw_mouse_panel_click` (`units.c`) | all levels / 1, 4, 11 / mouse runs | a new object at `$1F40`; a shooter's start; a puff near an object; level 11's object `$0444`; a builder leaving its troop (a new leader when it was in none of its places); a right click while the panel changes. Paths now translated in natives that handed them over: `kaw_unit_knocked` (`9E35`), `kaw_unit_pause_chance` (`9E50`), `kaw_climb` off the ladder (`889C`), `kaw_leader_panel` new layout (`8392`), `kaw_status_counts_setup` level 8's box (`D165`) |
| `04:B646`, `04:B675`, `04:B7F2`, `0E:EF68`, `04:D5E5` | `kaw_screen_step`, `kaw_screen_end`, `kaw_screen_return`, `kaw_menu_pointer_place`, `kaw_sound_cmd4_once` (`loading.c`) | every screen, menu and level load | the screen script's loop: the step's type and its handler (an indirect jump; under verify the call step `B729` and calls that wait are the original's, guard `kaw_screen_step_checkable`), the script's end, the return from a script call (cursor and flags pulled from `7F:657F`); the three charge the original's time. The menu pointer placed; a sound command sent once. A write to `$4200` from `kaw_screen_poke8` / `16` that enables the NMI in VBlank leaves the routine as the original is right after its store (P pushed, `04:B702` / `B721` next), so the NMI is taken there; it returns to `kaw_screen_poke_end` |
| `04:B660`, `0E:EA9C` | `kaw_script_skip_a` (`loading.c`), `kaw_menu_loop` (`script.c`) | every screen / every menu | the screen script's position + A's low byte (the original step handlers' "next"); the menu script's loop (opcode 0 ends it, else its handler, which jumps back). Both charge the original's time |
| `04:BB5B` | `kaw_mouse_edge_scroll` (`mouse.c`) | mouse sessions (right button held) | the original edge scroll (faithful mode, or the menus layer off): the pointer past the left, top or bottom edge put back and the view scrolled by how far it went, then the unit under it picked (`04:BE8C`). The right edge and a negative pointer, never seen under verify, were forced (the guard now only wants 16-bit registers); a regression run (`verify_mouse_edges`) holds the right button at the edges |
| `0E:E547` | in `kaw_scene_checks` (`mainloop.c`) | title / attract scenes in mouse mode | the scene loop's mouse branch: the mouse read (`04:C15C`) and its button bit (DB `$1FBB`) as the button that skips. (Folding the leader's push / pull, `0E:E4F7` / `E530`, into the neighbouring natives was tried: verify ends a jump native at the stack depth it started at, so the original never "returned"; they stay original) |
| `04:C4AA`, `0E:E974`, `0E:EF9A`, `0E:DF76`, `0E:86BD` | `kaw_joypad_after_action` (`input.c`), `kaw_menu_buttons` (`pointer.c`), `kaw_menu_script_long` (`script.c`), `kaw_barrels_action_near`, `kaw_object_step_8d67` (`actions.c`) | joypad play / menus / levels | the rest of the joypad's action checks after a unit action that waited (X into camera mode 2, as `kaw_joypad_actions`); the menu's buttons read for the script (the pointer's or the joypad's, the original's time charged); the menu script called from another bank; the barrels' "near" test from bank 0E; an object's step that runs `8D67` and `8D44` when bit 0 of its field `$12` is clear (set: forced) |
| `04:C22A` (part), `0E:D345`, `0E:B2CF`, `0E:B2E0`, `0E:A08D` | `kaw_input_frame` (`input.c`), `kaw_anim_to_a1f0_short`, `kaw_count_to_b2e0`, `kaw_anim_then_free`, `kaw_wander_then_free` (`combat.c`) | joypad play / levels with those objects | the input routine: on a frame that may wait it now runs the status bar counters and hands over only the call that can wait (`04:C33F`, or `04:BB06` with the mouse), instead of the whole routine; its end (`plp`, `rtl` at `04:C24D`) stays original (a native there pulls a byte from outside its own frame, which verify can't follow); four state handlers (wait for the animation then `A1F0`; count down then `B2E0`; wait for the animation then free the object; count down, wandering, then free it). `kaw_pair_run`'s `0E:C702` now translates its death path (`C78D`: the other knocked, the death sound) |
| `0E:9E04`, `0E:DBCB`, `0E:A054`, `0E:CA7D`, `0E:9425`, `0E:C66D`, `0E:8CBA`, `0E:EB89`, `0E:EBDC` | `kaw_anim_then_free`, `kaw_anim_then_free_y`, `kaw_wait_near_special`, `kaw_wait_1e`, `kaw_free_now`, `kaw_set_6603_e973`, `kaw_set_6601_2cc` (`combat.c`) | most levels (`DBCB` ~2 million a run) | more state handlers: wait for the animation then free the object (with Y = DB `$0114`, or Y as it is); wait while not near the special object / while `$1E` is 0 (the other sides, never seen in play, translated and checked forced); free the object at once; the level-end timer and script (7F:6601 / 6603) |
| `0E:C39B`, `0E:8ACE`, `0E:EF5C`, `0E:D5BD`, `04:D5FD` | `kaw_camera_mode3_done` (`combat.c`), `kaw_new_11b8` (`script.c`), `kaw_catapult_start_near`, `kaw_spawn_tent_here` (`actions.c`) | levels / menus | the camera in mode 3 on this object goes to mode 4 for `$3C` frames (two copies); a new object from template `$11B8` into 7F:65F7 (the original's time charged); `0D:F7A6` from bank 0E; the tent at dp `$E6` / `$E8`. `kaw_group_alloc` now searches on past a taken group (A = 1 when none is free) |
| `0E:84E4`, in `0E:91A1`, `0E:9014`, `04:BB06` | `kaw_pointer_to_box` (`units.c`); paths in `kaw_tile_watch` (`effects.c`), `kaw_spawn_units` (`units.c`), `kaw_mouse_level` (`mouse.c`) | levels / mouse sessions | the pointer object to the status bar box chosen (its x from 00:F5A8); paths now seen and translated: a watched tile that changed frees its object (`91D6`), a wave entry with no units left only steps the index on (`9136`), and in unit picking the panel click (`04:BE3D`) calls `04:BF8D` natively unless its left-button branch (which leaves another way) would run |
| `0E:D32C`, `0E:D41C`, `0E:B2F0`, `0E:B0A9`, `0E:B0C4`, `0E:A0D1`, `0E:C857` | `kaw_start_23c2`, `kaw_start_2a4c`, `kaw_count_to_b199`, `kaw_pair_b0a9`, `kaw_pair_b0c4` (`combat.c`), `kaw_new_12b8`, `kaw_pieces_c857` (`effects.c`) | levels with those enemies | two state starts (an animation), count down then `B199`, a pair of linked objects (when the count runs out, `B0DA`: killed and linked; checked forced), a new object at `$12B8`, pieces (while slots are free: `C86D`, checked forced). `kaw_fall`'s landings on tiles `E1`, `E2`, `E5` and `8947`'s end; fire's `8C16` path |
| `0D:F65A`, `04:BFC1`, `04:BFD9`..`04:BFFE`, `04:C005`, `04:C017`, `04:C33F` | `kaw_clear_move_bit7`, `kaw_leader_stop`, `kaw_jl_*`, `kaw_joypad_up`, `kaw_joypad_down` (`units.c`), `kaw_joypad_new` (`input.c`) | levels (joypad play) | the leader's joypad directions (seven entries: one or two directions each), stopping, up / down; a move flag cleared; the joypad's newly pressed buttons (`C33F`; under verify a new Start or B is the original's: they can pause or start an action that waits) |
| `0E:94B1` | `kaw_near_special` (`effects.c`) | ~70,000 | is an object near the special object (dp `$E4`) |
| `0E:9843` | `kaw_maybe_sparkle` (`effects.c`) | ~80,000 | one time in 16, a sparkle near an object |
| `04:C111` | `kaw_input_mode` (`input.c`) | ~35,000 (incl. mouse runs) | SNES Mouse detection (5 frames of the signature) |
| `04:C595`, `04:C564` | `kaw_find_free_entry`, `kaw_check_lists` (`units.c`) | ~62,000 / ~30,000 | search 4 unit lists for a free entry, then `0E:932E` |
| `04:D0C6`, `04:CED4` | `kaw_status_counts_setup`, `kaw_status_icons` (`hud.c`) | ~6,700 each | status bar counters for the camera mode / leader type; leader health and state icons. The king's boxes for 7F:6559 bits 0-2 (never seen in play) are translated, and the state-bit-3 icon (`04:CF5B`, never seen, forced) |
| `0E:82CE` | `kaw_frame_timers` (`timers.c`) | ~30,000 | the gameplay loop's per-frame timers |
| `00:80DB`, `00:82D0`, `00:83A9`, `00:8347`, `00:8377` | `kaw_vblank_*` (`vblank.c`) | ~19,000 / ~19,000 / ~6,700 / 15 / 51 | the VBlank handler's uploads: level rows (23 DMAs) and sprites, streaming, status bar; same register writes in the same order (the core charges DMA time on `$420B` from native code too); the widescreen hooks run at their points (`nat_exec_hooks`); `00:8478` (parallax scroll) folded in. The entry and the end are listed above |
| `0E:8778`, `0E:878A` | `kaw_run_handler2`, `kaw_object_done` (`effects.c`) | ~540,000 / ~15 | the object loop's stubs: run the secondary handler (indirect jump: verified by instruction count, `snes_set_native_steps`); object done |
| `04:D200`, `04:CBC1`, `04:CCD9`, `0E:E258`, `0F:EB33`, `0E:FCB1`, `0F:F3E1`, `0E:9360`, `0E:84F3` | (`mainloop.c`, `timers.c`) | ~1,500 per level each | small routines the gameplay loop calls each frame (unit selection, two dispatch tables, call wrappers, the camera's map address, scroll values, counters) |
| `04:C356` | `kaw_joypad` (`input.c`) | ~28,000 | the joypad in a level (the rest of `04:C33F` after its pause check): camera scroll with L / R, Y, A + left / right (unit type), left / right, up / down, then `04:C48D`. When B is newly pressed, `04:C48D` (or `04:C5C7`) can start a unit action that waits for frames: the call is handed over (its return address pushed, PC set), and in verify mode the frame runs as original code (guard) |
| `04:D046` | `kaw_hud_counts` | ~4,900 (4 busy levels) | status bar unit counters (two digit tiles each); written clean from the start (names, no flag emulation, exact A/X/Y/flags at exit for the original routine that follows); both paths shown exercised by planted bugs. The first piece of the "no interpreter" order (a per-frame callee) |
| `0E:B309` | `kaw_turn_at_edge` | ~195,000 | handler tail: turn at walls / gaps (jump-entered) |
| `0E:8D29`, `0E:88BA` | `kaw_move`, `kaw_fly` | ~134,000 / ~5,700 | position += velocity; flying-object handler |
| `0E:E98E`, `0E:EA67` | `kaw_pointer_handler`, `kaw_button_handler` (`pointer.c`) | ~3,900 / ~24,000 (menu runs: joypad, mouse, click) | **clean subsystem** (see below): the menu pointer (press, move with `0D:ECE0` folded in, sparkles) and menu buttons (release, action), plain C with names, no flag emulation |
| `0E:890B` | `kaw_fall` | ~35,000 | falling / thrown objects (gravity, landing); the rare blocks too (bit 9's break, the falling sprites: forced) |
| `0E:BD56` | `kaw_spawn` | ~15,000 | create an object from a template (`04:9EA6`, 24 words) |
| `0F:EB37` | `kaw_camera_follow` | ~15,000 | camera follows the leader (or the marked spot), level limits (y from -16 to `$14C`), the count-down mode 4; the leader marker; mode 3 (looking at the object in `7F:6475`) and no leader, never seen in play, checked forced. **Widescreen**: centring offsets `$72`/`$6A` and the limits live here |
| `0D:F2A8` | `kaw_grid_walk` | ~32,000 (levels 5-8) | grid walker: 2 px/frame towards an 8-aligned target; on arrival (clean C, `grid_arrive`: a sound every 8th frame, then on path tiles $30F-$32D the next step from two direction masks, the first in random order) the walk goes on or it steps down, or stops at a dead end when it was walking (`0D:F413`, never seen in play, forced) |
| `0E:A257` | `kaw_follow_waypoint` | ~110,000 (4 busy levels) | unit pathfinding over the waypoint graph at `0B:E39A` |
| `0E:930F`, `0E:932E` | `kaw_box_action`, `kaw_troop_action` (`actions.c`) | 12 / ~12,000 (action runs) | **the units' actions**: the status bar's box run as the troop's class's action (table `00:8694`, 8 per class), and each step the troop's chosen action (`07:19[g]`; none 0, busy `$80`) for its head; both end by jumping to the action (`0E:932E` was native for "none" only) |
| `0E:E213` / `E20F`; `0B:ED44`, `EDA5`, `EE03`, `EE43`, `EEB7`, `EF66` | `kaw_map_addr_*`; `kaw_test_hazards`, `_walls`, `_door`, `_ground`, `_ladder`, `_ahead` (`actions.c`) | ~120 / ~1,400 / 2-1,000 | a unit's map address (`7E:2200` + row * 512 + column * 2: one column left of its middle, its body's lower row); the builders' tests of the map around the head (dp `$E2` = 1: no) |
| `0D:F7A6`, `F7F0`, `F8F7`, `F964`, `F9AB`; `0D:F8C9`, `FA80`, `FAD9`, `FB11` | `kaw_catapult_start`, `kaw_tent_action`, `kaw_ram_action`, `kaw_barrels_action`, `kaw_ladder_action`; `kaw_pole_here`, `kaw_catapult_init`, `kaw_tent_moved`, `kaw_barrel_init` (`actions.c`) | 4-1,500 | **the builders' five actions** (catapult, tent, ram, barrels, ladder: what each tests and starts, docs/MOUSE.md) and the objects they make |
| `0E:D5AC`, `D59F`/`D59B`, `E16B`, `E19B`/`E197`, `E1D9`/`E1D5`, `E13C`, `DA1E`, `DA24`, `E08E`/`E08A`, `DF67`, `D73D`/`D735`/`D731` | `kaw_troop_unit`, `kaw_action_clear_*`, `kaw_troop_workers`, `kaw_troop_gathered_*`, `kaw_troop_take_*`, `kaw_troop_release_follower`, `kaw_spawn_pole`, `kaw_spawn_tent`, `kaw_spawn_piece_*`, `kaw_map_copy_put`, `kaw_work_anim*` (`actions.c`) | 1-2,100 | the troop's helpers: its units by place, the action cleared, builders who can work, those gathered on a spot, taken for a tent, a follower let go; spawns; a tile into the map's copy; the working animation |
| `0E:D5C2`, `D639`, `D6C7`, `D7E8`, `DC5C`, `DC9B`, `DD7D`, `DE40`, `DECE`, `DF7B`, `E019`, `E0AE` | `kaw_catapult_wait`, `_make`, `_worker`, `_helpers`, `kaw_tent_up`, `kaw_ram_gather`, `_carry`, `_knock`, `kaw_door_open`, `kaw_barrel_drop`, `kaw_barrel_fall`, `kaw_ladder_build` (`actions.c`) | 1-1,000 | the handlers the builders' actions hand their units to: the catapult's wait, making and worker; the tent going up; the ram's gathering, carrying and knocking, the door opening; a barrel dropped and falling; the ladder built. (The door opening for a troop facing right isn't exercised by the runs) |
| `0E:D80D`, `D9E4`, `D9F8`; `0E:D542`, `0D:FA5C`, `0E:D56E` | `kaw_catapult`, `kaw_catapult_left`, `kaw_catapult_blink`; `kaw_walk_towards`, `kaw_unit_drop_out`, `kaw_ram_troop_home` (`actions.c`) | ~470 per catapult run | **the catapult object**: the angle from its builder's up / down intent (-1 to -10), the aim marker while he's the leader, a rock every 128 steps (the camera follows it); left alone it waits, blinks and goes. A unit turned to walk towards an x (used by going home, the ram, the ladder, the catapult), leaving its troop, a ram's troop dropping out. (`0E:D4E4`, going home, stays original: `home.c` replaces it in enhanced mode, and the first native at an address wins) |
| `0E:852B`, `8536`, `8541`, `854C`, `8E15`, `8E43`, `8FAC` | `kaw_archers_low` / `_mid` / `_high`, `kaw_archers_attack`, `kaw_archer_wait`, `kaw_archer_shoot`, `kaw_spawn_arrow` (`actions.c`) | 2-120 | **the archers**: their three boxes (angle bits `$1000` / `$4000` / `$5000` in `$12`), the round (each free archer halts and draws after a stagger), drawing (`00:9263`), the shot (vy -2 / -4 / -6, vx +-4) |
| `0E:850C`, `9218`, `8641`, `86A1` | `kaw_king_give_up`, `kaw_guard_action`, `kaw_class4_action`, `kaw_class4_acting` (`actions.c`) | 1-385 | the king's box 0 (twice in a row: the level is given up), class 2's and the king's box 1, class 4's action (collision type `$13`, its animation `00:9243`, until it moves). Still original: class 0's (`0E:86EF`), classes 5 and 6 (`0E:9940`.., `9C16`..: not in level 1's tent) |
| `0E:86EF`, `8797`, `8EDF` | `kaw_drop_bomb`, `kaw_bomb`, `kaw_debris` (`actions.c`) | 1-211 | **class 0**: its box drops a bomb (template `$0204`) and the unit goes in; the bomb's fuse, then (or with no ground under it) a burst of five pieces of debris |
| `0E:9A66`, `9550`; `9940`, `9AD2`, `9ABB`, `9C16`, `9980`, `9894`, `990C`, `98E6`; `96A5`, `96F1` | `kaw_cast`, `kaw_cast_start`; `kaw_cast_0` .. `kaw_cast_18`; `kaw_spread_source`, `kaw_spread` (`actions.c`) | 1 per spell; ~5,800 for the spread | **spells** (classes 5 and 6, a box each): one of the spell in stock (`7F:FF21` + spell, 0-18) and room for objects; the caster leaves and starts casting, the spell's routine (`00:8732` + spell) runs. Spell 10's spreading effect (pieces that flicker and spawn neighbours) was the busiest code left. The spells' own routines stay original (cheap) |
| `0E:C816` | `pair_treasure` (`combat.c`, run by `kaw_collide`) | every frame a unit stands on one | a unit touching a treasure (kind `$16`): only the king takes it (its value into the score `7F:6567`) |
| `0E:C7A2` | `pair_roller` (`combat.c`, run by `kaw_collide`) | level 26 | an object of type `$1F` meeting another: standing, it starts rolling the way the other faces; rolling faster than 1, it costs the other 10 health (hit animation). The other protected (it bounces) or killed (`0E:9D32`), never seen in play, forced |
| `0E:A993`, `AA7F`, `AADB` | `kaw_pipe_wait`, `kaw_pipe_enter`, `kaw_pipe_leave` (`handlers.c`) | level 21: ~470 / 14 / 14 | the pipes of the level's table (`0E:A8EE`: entered going up or down): at a mouth the unit waits for its troop (its type's last unit, the next one at its place, or `$120` frames), goes in and comes out at the pipe's other end (the level's pipe table `7F:6609`..`66C9`, `7F:655B` of them), then walks on |
| `0E:A703`, `A786` | `kaw_snake_wait`, `kaw_snake_ride` (`handlers.c`) | levels 12, 13: ~190 / ~1,700 | Cloud World's snake pipes: the troop gathers at the mouth, then each unit rides 4 pixels a frame (up, down, right, left from `0E:A8CB`), turned by the pipe's corner tiles (`0E:A82E`, table `0E:A889`), and walks out at the other end (`0E:A7A0` facing left, `0E:A7EE` facing right; both checked by `verify_snake_l` / `_r`) |
| `0E:957B`, `95B6`, `95CF` | `kaw_cast_after`, `kaw_cast_appear`, `kaw_cast_resume` (`actions.c`) | each cast (60 / 30 / 50 frames) | a caster after its spell: it waits, is put back at the tent's spot (dp `$E6` / `$E8`), shows, then walks again. An enemy caster is freed instead (never seen in play, forced) |
| `0E:D4E4` | `kaw_action_home` (`actions.c`) | each "back to the tent" | the first action of every troop: no target, walking towards the tent's x (dp `$E6`), `$1E` = `$7F`; a unit being made only gets its flag; a troop with the ram first sends its ram units in (`0E:D56E`) |
| `0E:81B4` | `kaw_gameplay_start` (`mainloop.c`) | once per level | the gameplay loop's start: the cutscene script and score state cleared, the status bar's unit type 1, the leader's state, the level's music to the sound CPU (`0B:D9C0`), then the loop (`0E:8219`). Music 1 when `7F:65E7` is 0 (never seen in play, forced) |
| `0E:CD7C`, `CE6F`, `CEC8`, `CF02`, `CF4D`, `CFEE` | `pair_cd7c`, `pair_ce6f`, `pair_cec8`, `pair_cf02`, `pair_cf4d`, `pair_cfee` (`combat.c`, run by `kaw_collide`) | levels 4, 11 | the bosses' pair handlers (collision types `$17`-`$1C`): a boss part catching a critter (`0E:F406`), a critter hit or knocked down, a part's hit taking strength from the other's countdown. The branches never seen in play (the types the other way round, other levels, health below 0: a part or the boss beaten) are translated too, forced through exec hooks that `kaw_collide` now runs at each handler's address |
| `0E:F481`, `F406`, `F440`, `F52E`, `F58C`, `F563`, `F5A7`, `F5B4`, `F5E2`, `F30B` | `kaw_critter_roam`, `_held`, `_carried`, `_fall`, `_hit`, `_knocked`, `_gone`, `kaw_boss4_catch`, `kaw_boss4_eat`, `kaw_to_position_of` (`bosses.c`) | ~26,000 / 4-260 on level 4 | **level 4's critters** (unit type `$0A`, kind 3, fifteen of them): roaming at random (sit, run left or right, stand), caught and carried off by the boss, dropped and falling, hit, knocked down; the boss part catching and eating. The roaming runs every frame for each of them |
| `0E:F652`, `F75F`, `F79A`, `F7D5` | `kaw_hammer`, `kaw_hammer_left`, `_right`, `kaw_hammer_spawner` (`bosses.c`) | ~1,900 each on level 11 | **the Steam Hammer** (level 11): its head each frame (the parts' sprite attributes, the win when its state bits `7E:078F` & `$043E` are clear), two parts facing left and right (firing a spark every `$80` frames unless bit 4 of `$078F`: never seen in play, forced), one spawning every `$200` frames |
| `0E:F05A`, `FC6C`, `F16B` (+ `F158`, `FECE`) | `kaw_boss_script`, `kaw_boss_parts`, `kaw_part_palette` (+ `kaw_boss4_palette`, `kaw_boss21_palette`) (`bosses.c`) | every frame on boss levels | **the bosses' framework**: the script (`7E:0791`..`0797`, table `0E:F0D9`; readers `F086`/`F09B`/`F0B0` and the action `F141` inline, others hand over), the parts list (`7E:0771`, its objects follow the boss), the parts' palettes; the boss table `08:EABD` is read at the level's start (the tail of `0E:FCF4`, `kaw_level_objects`) |
| `0E:F144`, `F80C`, `F834`, `F842`, `F866`, `FAEB` | `kaw_boss4`, `kaw_hammer_rise`, `_top`, `_drop`, `_steam`, `_spark` (`bosses.c`) | every frame on levels 4 / 11 | level 4's boss body (its bounds `F176`); the Steam Hammer rising, at the top, dropping, its steam and sparks |
| `0E:FE3B`, `FEF9`, `FF43`, `FF90` | `kaw_boss21`, `_gun`, `kaw_home_in`, `kaw_boss21_cycle` (`bosses.c`) | every frame on level 21 | level 21's boss: its body, its gun, shots homing in on a point, its cycle of attacks |
| `04:D221`, `04:D255` | `kaw_select_next_unit`, `kaw_nearest_unit` (`mainloop.c`) | on a key / when the leader goes | the unit type selection stepping right (wrapping after 6); the nearest free unit in the unit groups becomes the leader (else the king) |
| `0E:80C0`, `80D2`, `8107`, `8123`; `0E:817F`, `818C` | `kaw_won_level`, `kaw_won_score`, `kaw_won_training`, `kaw_won_last`; `kaw_outcome_restart`, `_end` (`mainloop.c`) | 1-4 per run (forced outcomes, `level1.inp`) | **a level won** (`7F:6465` = 2): the level's score into the total, the next level from `0B:81BA`, the "Well done" screen and the password; training levels (`$FE` >= `$16`) and the last level (21) their own way. Outcome 3: back to the first level. Found by `kaw-explore`; the calls between them are glue (`glue.c`) |
| `04:B353`, `B37A`, `B38A`, `B39C`, `0E:E3A8`; `04:B43F`, `B453`, `B467`, `B47B`, `B48F`, `B541`, `B543`, `B547`, `B550` | `kaw_screen_*`, `kaw_scroll_script_*` (`mainloop.c`) | 1 per screen; hundreds per scroll | the text screens (`04:B419` with a text id in `7F:6575`) and the scrolling text scripts (`04:B541`'s loop: a step of `0E:E594`, a frame, the scroll every second frame). `04:B43F` (text `$05D0`) first ran in the fourth exploration round (level 1) |
| `0E:923A`, `9248`, `9256`, `9264`; `04:D60A` | `kaw_king_spell_1` .. `_4`, `kaw_place_block` (`actions.c`) | 1-14 per run (forced: `force:0E9248:-:7F6559:F`, `force:0E92D7:-:0008:3CF`, `..:000A:3CF`) | **the king's boxes 2-5**: a spell he has (`7F:6559` bits 0-3) cast where he stands. The two map words under him are looked up in the level's magic spots (`03:F954`, from `03:FE36` by level: two words, a block, the spell; levels 1-8, 12-18, 21, 23-32); at a spot whose spell it is, `04:D60A` puts the block's 2x3 tiles in the map and its copy. A solid tile under him makes the original search from his object's address instead (kept). Replaces the glue that tested bit 0 |
| `0E:B0FB` | `kaw_held_object` (`combat.c`) | found by `kaw-explore` (level 6) | an object `pair_b0c4` used up: held at its killer's x (offset by its frame, `03:F8AE` / `03:F8CE`) for `$3C` frames, then freed (`0E:8CBA`) |
| `0E:E897`; `0D:EE73`, `0E:ED74`; `0E:EB93`, `EBA9`, `EBBA`, `EBCB`, `EBED`, `EC08`, `EC23`, `ECEA`, `ECF7` | `kaw_text_upload_later`; `kaw_option_digits` (+ `_near`); `kaw_password_flip`, `kaw_set_menu_*`, `kaw_option_down` / `_up`, `kaw_menu_back`, `kaw_password_check` (`mainloop.c`, `combat.c`) | found by `kaw-explore` (title, menus) | **the original menus' buttons**: the BG1 text upload at the next VBlank; menu `$148`'s six digits (`7F:FF35`, 1 to 6, shown at column 20); the password screen's 16 switches (`7F:641B`) and its OK, which looks the password up at `0B:8000` (17 bytes each: the level, 16 characters) and starts that level or the first; the buttons that switch menus (`7F:6601`) or go back (sound command 4) |
| `0E:989D` | `kaw_spell_shot` (`actions.c`) | found by `kaw-explore` (level 6) | a spell's routine (from `00:8732`): a shot (template `$13B8`) from the leader, flying at 4 pixels a frame the way he faces |
| `0E:C47A` | `pair_c47a` (`combat.c`, run by `kaw_collide`) | busy runs; the kill path found by `kaw-explore` (level 3) | a hit that pushes the other 8 pixels the hitter's way, costing the hitter a point of strength (`$36`); used up, or both facing the same way, the hitter is killed |
| `0E:D4E3` | (`kaw_rts_only`) | level 17, `level1.inp` | an `rts` that action tables point at (a box with no action) |
| `0E:CC41` | `pair_wake` (`combat.c`, run by `kaw_collide`) | found by `kaw-explore` | a pair handler that wakes the other object (its handler, timers and animation reset) |

### Toward no interpreter

The end of milestone 3: in normal play the interpreter runs nothing (it stays
for faithful mode and as verify mode's reference). Where things stand
(`kaw-headless -N on -p prof.bin`, boot → title → menus → Training 1 with
random play, 6,000 frames, `profile.py`): 6.5 s of interpreted working CPU
time against 86.1 s with `-N off`, so **~92.5% of the whole session's work is
native** (it was 8.9 s / ~90% before the batch of clean translations listed
in the table above; on four busy levels from frame 2000, 18.2 s → 11.3 s).
Measured again later by instructions (`coverage.py`, `-N off` against `-N on`,
levels 1, 5, 12, 21, 26 and 31, 5,000 frames of busy play each): of the
15,740 instruction addresses the game ran, **99.7% ran natively**; the 48
left are the wait loops that stay original on purpose (the VBlank waits
`0E:822F` / `8273`, the title's, the fades', the screen scripts', the sound
handshake `0E:C0C5`, the joypad wait `00:8030`) and a few single
instructions where a native hands back to them. Code no test run reaches
isn't counted. The largest remaining pieces when this section was first
written (before that batch; the VBlank handlers were then the biggest):

| Share | What | Note |
|---|---|---|
| 16% | `0E:C0A4` sound upload handshake | native now (waits that let emulated time pass, table above) |
| 12% | `0D:E858` level setup | |
| 13% | VBlank (NMI) handlers `00:801E`, `00:80DB`, `00:83A9`, `00:8478` | DMA uploads, scroll, HUD; per frame |
| 6% | `02:DD24` boot init (native now) | once |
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
  (`04:C22A` … `0E:84F3`), wait for the second, brighten if fading in. Done
  as natives that each run from just after one wait to the next wait loop
  (`0E:8219`, `0E:8236`, `0E:827A`); the wait loops themselves stay original
  (idle time), so the program still advances one frame per call. The
  fade-out at the level's end (`0E:828D`) stays original.
- **Menus, title, fades, screen scripts**: the same, one state per wait.
- Until a flow is native, its natives end by jumping to the original wait
  loop (as object handlers end by jumping to `0E:877D`), so native and
  interpreted parts keep working together at every step.

**VBlank handlers**: their uploads are native (`vblank.c`), and so are the
entry (`00:801E`, `00:8045`) and the end after the joypad auto-read wait
(`00:8038`); the wait itself (`00:8030`, on `$4212`) stays original, as it
waits for emulated time native code doesn't spend. The widescreen layer's hooks inside them (`00:80E2`,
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

A guard can be needed by verify mode only: the input routine and the
gameplay loop hand a frame that may wait (Start, B, a mouse click) over to
the original **at the top level** (the call's return address pushed, PC set,
in each native from the outermost one down), so the original waits there
and its callees still run natively; their guards decline such frames in
verify mode alone (`snes_native_mode`). Checked: with natives on, memory
after 5,000 frames of random play is the same as with the guards (only
leftover bytes below the stack differ), joypad and mouse.

**Measuring**: `profile.py` counts DMA time apart (the core counts it,
whether interpreted or native code started the transfer; profiles end with
that count) and treats the auto-read wait like the VBlank waits (idle).
After the VBlank uploads, the loop's small callees and the joypad: whole
session 4.9 s interpreted of 85.9 s (`-N off`), **~94.3% native**; four busy
levels from frame 2000: 7.1 s (11.3 s before this batch), 6.2 s with the
grid walker's arrival, 5.2 s with `0E:B3EC` and the loading routines,
4.4 s with unit spawning, firing and the map writes, 3.0 s with the status
bar panel, the NMI handler's fixed parts and more object handlers, 2.4 s
with the gameplay loop's natives, 2.1 s with blinking tiles, positional
sound and a few more, 1.3 s with level loading's upload loops, the block
drawer and more handlers, 0.9 s with the frequent paths of thirteen more
object handlers and the joypad's action checks, 0.6 s with the panel
rebuild loops and eight more handlers (~99.3% native). Left: once-per-level
setup (`04:D3C6`, `0D:E1C9`, ~4-6% each), then object handlers and small
pieces at 1-3.5%.

**Two measures, read both.** The figures above are *CPU time* in joypad
play on four busy levels: they show how much of the running game is native
there, which is dominated by a few hot routines. *Coverage by code* is
different: `tools/analysis/coverage.py` compares profiles with natives off
and on (same inputs) and counts the instructions the game runs that still
run as original code. From boot through the title, menus and all 26 levels
with random play (plus three mouse sessions): **about 99.7% of the
instructions used are translated** (December 2026: 18,529 instructions used,
50 still original; 64% earlier in the month, 70.9% before the bosses'
batches, 74%, 77.4% and 81% after them, 86.4% after the waits, 87.9%, 91.3%, 92.4%, 95.1%, 96.1%, 96.3%, 96.6%, 97.0%, 97.3%, 98.5% and 99.1% with
the long tail). (The profiles charge a native's own time, `nat_charge`, to its entry address, so the few natives that charge it, about 15, count as original there; about 0.1%.) The waits are resume points now (the menu
loop, level loading and streaming, the text screen, the pause, the sound
CPU upload), and the frame waits' own loops are natives too, as are the
power-on delay and copies (which charge their time): a normal-play profile
(`-N on -p`, level 5, 5,000 frames) has 46 addresses with time, and all but
two are those natives' loops (the time they let pass is charged there).
The two: `0E:C10A`, the collision call's `rtl` after a pair handler that
returns through the original's path (now glue), and the screen script's
store to `$4200` (`04:B6FE`), which was left to the original so that an
NMI it enables comes right after the store (native since: the native stops
where the original's store ends and the NMI returns to a native for the
rest). What's left is a long
tail of small blocks (each 1-2% of the remaining instructions: the mouse
code's rarer paths, object handlers, cutscene pieces), natives that charge the original's time (they count as original here), and the code that runs only in faithful mode or hands over on
paths never seen.

December 2026, after the ending: profiles with natives on (`-N on -p`)
from power-on through the title and menus, and six levels (1, 5, 9, 14,
18, 26) with random play, 7,000 frames each, have **no original code
left but the waits' own loops** and the menu fade's loop (`0E:E96F`)
(and the `$4200` store, `04:B6FE`, native since): every instruction normal
play runs there is native. What remains original is in rare paths (the explorer's finds,
`docs/EXPLORE.md`) and in faithful mode. Those profiles press Start on the
title, so they missed the **attract demo** (the title left alone: the story,
then level `$1C` played by a script): its input (`04:C24F`, `W_POINTER_MODE`
2, `kaw_demo_input`: steps that wait or hold buttons for some frames, from
`0F:FD82`; a button ends it), its start and end on the title (`0E:E465` to
`E499`, `kaw_title_demo*`) and a ram part (`0D:FB91`) were original until
December 2026; they are native now (`verify_demo`, `verify_demo_button`),
and an idle run to frame 10,500 has nothing original left but waits and
natives' entries. **No interpreter in normal play, checked by trace** (December 2026). The
profiles above charge a native's own time to its entry address, so they
can't tell a native that waits from original code; a CPU trace can (`-t`
logs only instructions the interpreter steps). The whole regression run
with natives on and a trace per run (verify runs switched to `-N on`;
forced runs left out, since what they force isn't play) found the last
pieces: the fades into the menu (`0E:E96F`) and the pause (`0E:93EF`)
outside enhanced mode, the step after the enhanced fade-out (`04:B33B`),
a joypad check (`04:BFF0`), the mouse's follow-up to an action
(`04:BE55`), the main menu's count to 100 (`0E:8155`), two glue pieces
(`04:C7DA`, `0E:8169`), level 4's boss catching and carrying a unit (the
pair `0E:CE34`, handlers `0E:F37B` / `F3B3`) and the tent's drawing
(`0E:DAD5`, with `DC2B`, `DC14` and `0D:FA2F` inlined). Run again after
them: all 181 runs, and the recorded playthrough, step no original
instruction. `tests/regress.sh` keeps it so (section 9): the busy runs on
every level, the mouse and menu runs, the title, menus and attract demo
with natives on must leave their traces empty, and so must the recordings
replayed in 5-second stretches (`kaw-explore -u`, below). Original code
still runs in faithful mode, as verify mode's reference, on paths forced
or never seen, and in code no test reaches.

**The recordings' check was blind until December 2026.** It replayed each
recording whole with natives on and wanted an empty trace, but natives on
is shorter than the original (lag, loading), so the replay loses the
recording's timing within seconds and plays another game: one that mostly
stands around in the first level. The first recordings of the real world
(`realworld1_2.inp`, `realworld2_cavern1.inp`) showed it: verify mode had
no difference along them (it runs the original where nothing is
translated), but `kaw-explore -u` (each 5-second stretch replayed from its
state with natives on) found about 300 instructions of game logic still
interpreted: the handlers `0E:8CC3` (something falling until it lands),
`0E:9C94` / `9CAA` / `9D1A` (a unit type's own death: it bursts into 8
sparkling pieces), the beaten bosses' smoke (`0E:F20D`, `F322`, `FC16`,
with `F2D0` and `FC49` inlined) and the collision pairs `0E:C50E`,
`C8A4`, `CEB2` and (in `training2_6.inp`, once) `C56F`. All translated
now. Section 9 checks the recordings that way: `kaw-explore -u` also
writes `untranslated.trace`, the instructions the interpreter ran once
each stretch is idle (frame waits aside: they're native resume points, and
the pass of a wait loop a stretch's state was saved in is left out), which
must be empty. The code the old build left interpreted along
`realworld1_2.inp` shows in it as 103,641 instructions at 164 addresses.

About 660 entry points have natives (and 90 glue entries; about 475 when the analyser count below was taken),
of roughly 500 entry points the analyser knows (286 functions, 221
jump-table targets; it only knows code that ran in traces).

**Natives must not change what the game copies by accident.** Level `$13`'s
map-data pointer is 0 (not `$FFFF`), so `0D:E473` copies 512 bytes from
address 0 (the direct page and the stack) into `7F:5F1F`, including the
return address its `jsr` pushed; a native calling the copy pushes a different
one. `kaw_level_load_end` hands that call to the original when the source is
low WRAM. Verify found it (the regression's inputs didn't reach it).

**The level warp was wrong until December 2026** (`-l`, `warp.lua`): it set
the level after `0D:F0E3` had read it, so every warped level started at
Training 1's entry point (the tent and the king in the rock or in mid-air),
a state the game never reaches. Verify still compared like with like, but
on mixed-up levels. With the warp fixed (`docs/ROM_ANALYSIS.md`), the levels
that end a world (4, 11, 21) crashed in the original code too: an object's
grid cell (`$34`) was never written, so `04:B8FB` cleared address `$0000` (the
VBlank handler) and the next NMI jumped to 0. MAME runs them: its WRAM starts
filled with `$55`, ours was zeroed. The core now fills it with `$55` too.
That made two open-bus reads matter, which natives now reproduce: native
memory accesses keep the data bus value (`nat_r8` / `nat_w8`), and
`rd_long` puts the operand's bank byte on the bus first, as `lda long,x`
does (a garbage waypoint index in level 11 reads past the table).

**Coverage runs must enter the level properly**: use the regression test's
inputs (Start presses from frame 700, as `tests/regress.sh`), not `-l` with
`-R` alone. Without them the run goes through the attract demo and warps from
there, a path the game never takes; on level 9 that leaves fill bytes in the
wave and unit-type tables, and the original code then spawns a unit with a
garbage type and later jumps through a bad pointer (it hangs with natives on,
as the original would from that state). Not a translation bug. Also a routine that waits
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
menus, so `tests/regress.sh` verifies menu runs (joypad, mouse, a mouse
click; the Password screen's buttons and the Army screen's Exit) besides
the levels.

The second is the collision test (`src/game/collide.c`: `0E:C107`, `C10B`,
`C22F`, `C24A`): the other object's position and layer, the three box
tests, the pair's handler from the table. What its callers use is exact
and nothing more: memory; the carry, which leaks out of `0E:C107` into the
occupancy grid's next cell address (`04:B915` adds it, a quirk of the
original that changes which cell an object is put in); and the registers
`0E:C22F` hands a pair handler that isn't translated (A = the handler, X =
`$7B`, Y = the index, N/Z/C/V). `04:B915`, a native, is its only caller and
reads nothing else, so `0E:C107` has `SNES_NATIVE_C_ONLY`: verify compares
the carry and no other register or flag. Writing it found two things the literal
version got right only because its helpers copied the 65816's behaviour:
a stray object (at `$002C`, seen on level 11) has fields over the
variables being written, so the writes must stay in the original's order;
and the pair table index can carry an `abs,y` read into bank `$7F`
(`7E:FB68` + `$786` = `7F:02EE`).

The pair handlers (`combat.c`, the 24 that `kaw_pair_run` dispatches) are
plain C on top of that: `obj_get` / `obj_set` on the two objects (dp `$79`
/ `$7B`, re-read where the original re-reads them), calls with only the
registers the callee reads. Each path ends with the carry the original's
leaves: its own last comparison or addition (`set_c`, `sub16`, `add16`), or
the carry of the routine it called last, since calls pass the flags
through (the sound `0E:C005` keeps P, so a sound at the end leaves the
carry before it). Two registers leak into memory and are kept: the spark
`0E:CA45` (and `0E:CA1E`) puts the spark one pixel further with the carry
it's called with (in a fight, the strength comparison's; in `0E:C6C5`'s
second spark, the first one's); and `0B:ECEE` stores Y in dp `$0C`, so Y
is never set and passes from callee to callee as in the original. The
stack below `0E:C107`'s return is dead (verify doesn't compare stale
bytes below the final stack pointer), so the original's `phx` / `plx`
around a burst and `0E:C702`'s `plx` aren't copied. One quirk: `0E:C581`
stores into dp `$08` the A its opening test left, the kind of the object
`$7B` held before the swap.

The helpers only they call followed: the facing `0E:CB44`, the knock
`CB58`, the spark `CA45` and `CA1E` (spark, then knock). Every `jsr` to
them in bank `0E` (a byte scan) is in a pair handler, `0E:CA8A` or each
other, all native, so what's live after them is what that C reads: X (the
object, kept), Y (never written, so it passes through to `0B:ECEE`) and,
after the spark, the carry (`0E:C6C5` sparks twice, the second with the
first's carry): `SNES_NATIVE_A_DEAD | _FLAGS_DEAD`, and for the spark
`_A_DEAD | _NZV_DEAD`. The spark's sums keep the original's missing `clc`:
each adds the carry the step before left, the caller's, then the random
routine's. Verify continues from the original's result after each native,
so it can't see a register a later native reads that the mask hid; for
that, natives-on runs with the literal and the clean versions were
compared after 6,000 frames of random play on levels 2, 4, 5, 6, 11, 14,
25 and 26: the same WRAM but for stale bytes below the stack.

**Handlers' exit state is dead.** Most object handlers are jump natives
that end by going back to the dispatch loop: `0E:877D` (the next object:
`ldy $0114 ; dey ; dey`, then `ldx $0665,y ; jmp ($0024,x)`, or `plb ; plp ;
rts` after the last one) or `0E:8778` (the object's secondary handler:
`ldx $59 ; jmp ($001C,x)`). `tools/analysis/liveness.py` shows, statically
from the ROM, that nothing reads A, X, Y or a flag there before writing it:
none of the 142 handlers (the 28 secondary ones with Y live too) reads one
first, the loop's `plp` restores the flags after the last object, and its
four callers (`0E:8257`, `E401`, `E51A`, `E93A`) read neither A nor X (the
one X read reported, at `0E:9332`, is reached only when `04:C595` returned
non-zero, and that path sets X). Pushes and pulls count as save/restore,
so a `php` or `phy` at a routine's start isn't a read. The handler list
comes from `kaw-headless -J` over the levels and every `lda #imm ; sta
$24,x` / `$1C,x` in the ROM (all handler stores have that form). So the
132 handler natives whose exits are only `877D` / `8778` have
`SNES_NATIVE_AXY_DEAD`: verify compares memory and S/D/DB/PC and the M/X/I/D
bits, and a plain-C rewrite of a handler needn't leave the original's
registers or flags.

The third clean piece uses that: the small state handlers in `combat.c`
(`0E:D0EB` the movers' start, `C8C7` / `C8FE` the special object's walk
and the level's end, `B257`, `D4AC`, `D2BB`, `D2E0`, `D345`, `E38A`,
`93F4`, `BBDD`, `B2F0`, `B2CF`, the animate-then-free ones and the menu
buttons `EB93`, `EBA9`-`EBDC`, `EC23`): plain C on the object's fields
(`obj_get` / `obj_set`), no register mirror. The routines they call get
only what they read (`liveness.py`: X = the object; A for the sound
`0E:C005` and the pieces `0E:C857`; Y for `0E:8FF9`), and `--writes` shows
which of them keep X, so the handler can keep the object in a local.
The pipe handlers (`handlers.c`: `0E:A993`, `AA7F`, `AADB`, the snake
pipes' `A703` and the ride `A786` with its corner turn and exit) and the
walking unit `0E:A1F0` with its helpers are written the same way, and the handlers in `effects.c`, plain
C already, no longer set A and X as the original leaves them for the last
object of a frame (that was thought live; the analysis shows it isn't).
Later batches did the same for the larger handlers: in `combat.c` a unit
getting back to its type's state (`0E:CA8A`, a loop over the type's
tables), the shooter (`C2E1`), a unit on a hook or carried (`BA38`, `BA9B`), the end
of an action (`85D1`, with its quirk for the record at `$0844`), the waits
and the password check (`0E:ECF7`: the loop over the 17-byte entries at
`0B:8000`; its "found" path was checked by hand, since the tests don't
type a password); in `handlers.c` the turn at a ledge (`0E:B309`) and the
flying and falling objects (`88BA`, `890B`); in `units.c` the turn
(`B3CF`) and the followed countdown (`A013`); in `effects.c` the rolling
object (`BB2F`), the unit maker (`B6D8`) and the special object's waits
(`946C`, `94F9`) and the trail (`B176`: an effect at its position each frame); every handler in `bosses.c` (the routines there that
return with `rts` stay literal: their callers may read what they leave);
and the 24 handlers of the units' actions in `actions.c` (the builders'
catapult, tent, barrels, ladder and ram, the archers, class 4, class 6's
spreading effect, the bomb, the casters). Where the original passes on the
X a callee leaves (the new object from `0E:8FCF`, or what `0D:FB11` and
`0E:A4F6` leave), the C does too, and a handler that frees itself with
`0E:8FF9` without loading Y keeps the Y it was entered with.
Two carries turned out to come from the routine itself, not from the
caller: the random routine `0E:9379` adds with the carry of its own index
test (so no carry is passed in), and a falling object that sticks to a
special tile is placed with an `adc` that has no `clc`, so the carry left
by `0E:8ACE` (its `cmp` / `cpx`) can put it one pixel further right. The
hook is checked by its own verify run (`verify_hook`: the king moved onto
Cavern 1's hook, carried, then let go with up), and so are the snake pipes
(`verify_snake_r`, `verify_snake_l`: on Cloud World 1 the king walks into a
pipe's mouth, rides it and comes out at the other end, walking right from
one pipe and left from the other).

**Routines that return (`rts`) have callers to check.** `liveness.py
--after ADDR` finds every `jsr` / `jsl` to a routine by a byte scan of the
ROM (data can match, which only adds callers) and reports what the code
after each call reads; where that code returns first with a register still
unwritten, it follows the enclosing routine's callers in turn. Callers
reached only through jump tables (the collision pair handlers, the object
handlers) can't be found that way and are reported as `LIVE?`, and calls
from translated C (`nat_call_near`) aren't seen at all, so those are
checked by hand. The busiest literal routines were done this way: the
effects `0E:AFCD` (with `9B87` / `9BB9`, which it only tail-jumps to; its
callers read X, kept: `SNES_NATIVE_A_DEAD | _FLAGS_DEAD`), the waypoints
`0E:A257` (one caller, `0E:A1F0`, reads nothing: `_AXY_DEAD`), the marker
exit `0E:A549` (its callers test Z, and use X when the unit stays:
`_CV_DEAD`, A = 1 / 0 and X kept as the original leaves them) and the
palette `0E:9BF6` (callers not all found: its exit is the original's, A =
the new `$22`). The end of the object loop (`plb ; plp ; rts`) is shown dead
for A and the flags as above, so a code path that runs on into it doesn't
make a register live. Table reads in plain C go through `long_get` (`kaw_mem.h`):
an `lda table,x` whose index runs past the ROM reads open bus, the
operand's bank byte, and the waypoints of level 12 do that
(`tests/forced.txt`: `waypoint_bus`, no force needed; the 1,700-frame
verify run of level 12 doesn't get there), and so does a falling object
(`0E:890B`) in level 13's last map rows, its cell past `7F:670B` reaching
`80:6xxx` (`fall_bus`, a kaw-explore find).

**Routines whose callers can't all be found keep the original's exit, from
values.** The third batch of clean C took the rest of `combat.c` and
`effects.c`, the random routine `0E:9379`, the object loop `0E:875F` and
the status bar's `04:CD69` off the register mirror. Many of them return
with `rts` to code that isn't all traced (the damage `0E:C271`, the kill
`9D32`, the dying `A136`, the drop `B286`, the burst `95F3`, the new
objects `8F74`, `A0D1`, `9417`, `0B:ECEE` ...), so they still leave A, X,
Y and the flags as the original does, but computed from the values the
original last loaded, compared or added, not by copying each instruction:
`a_set` (an `lda`: A and N/Z), `cmp_flags`, `sbc_carry` / `adc_carry` (an
`sbc` / `adc` with the carry as it is: N, V, Z, C) and `nat_adc16` for a
`clc ; adc` (all in `kaw_util.h`), and N/Z from X where the routine ends
with `plx` or `ldx $59`. A callee gets the registers the original hands it
(A, X, the flags), so what a callee passes through, V from the random
routine for one, comes out the same. Where the exit is dead the C is
plain: the camera `0F:EB37` (its caller `0F:EB33` is native and `0E:FCB1`,
next, reads no register: `SNES_NATIVE_AXY_DEAD` for both), the gunner
`0E:B969` (`0E:B309`, where it goes on, reads only X) and the handlers'
pieces (`0E:B673`, `B01E`, `B033`, `D3B4`, `B1E2`, `9EB1`). DB-relative
words (`lda $0114`) are `db_get` / `db_set`. As before, natives-on runs
of the old and new builds were compared after 6,000 frames of random play
on eight levels.

**No register mirror is left.** The fourth and fifth batches took the rest
off the `Regs` mirror (the struct and its `op_*` instructions are gone
from `kaw_util.h`): the SNES Mouse in levels, the tiles, the VBlank
uploads, the handlers, the main loop and loading, the bosses' routines,
the script engine (`script.c`: every opcode, the menu loop, the tally and
the score boxes), the level setup (`levelsetup.c`), the units
(`units.c`) and the rest of the actions (the dispatch, the builders'
actions and their routines, the archers, the king, the spells). Each still
ends with A, X, Y and the flags as the original leaves them where callers
may read them, worked out from the original's last instructions (as
above; `x_set` for an `ldx` / `tax` / `plx`, `dbx_get` / `dbx_set` for an
`lda abs,y` through DB, which carries into the next bank, and
`long_get` for an `lda long,x`). A loop keeps the C and V of its last
`adc` by writing its step with `nat_adc16`. Pushes are dropped where only
natives run before the pull; the ones the original uses as return
addresses (`0E:932E`'s chosen action, returning to the `rtl` at `9331`; the joypad
calls, the king's spell) are kept. Routines whose callers are known to
read nothing (the bosses' script actions, the game and menu setup) are
plain C with `SNES_NATIVE_AXY_DEAD`. Two exits came out wrong at first and
verify caught them: the bosses' script (`0E:F05A`) with a step that has no
action (`F141` jumps back to its `ldx $59 ; rts`, so A is the step's time:
level 21's random play), and the ram's door opening (`0E:DECE`, whose rows
end with `tya ; sbc ; tay`, so A is the last map address), which the
random play doesn't reach: the recording `tests/recordings/training2_6.inp`
caught it, where the ram breaks a door. A third came from the forced
rare paths (`roller_slow`, `roller_killed`): a unit leaving its troop
(`0E:8D67`) with a slot index of $FFFF stores to `$0739,y`, which with DB
= $7E is 7F:0738, past the bank. An `lda abs,x` / `abs,y` adds the index
to DB:operand in 24 bits, so its translation is `dbx_get(s, operand,
index)`, not `db_get` of a 16-bit sum (which wraps inside the bank); the
two only differ when the sum passes $FFFF, so every such site was changed
to the operand / index form. Where the original adds to the register
first (`iny ; iny ; lda $0000,y`) the 16-bit sum is right and stays.

```sh
build/kaw-headless rom/kaw.sfc -l 5 -n 3000 -J work/handlers/5.txt   # handlers run (counts)
python3 tools/analysis/liveness.py rom/kaw.sfc --handlers work/handlers/5.txt
python3 tools/analysis/liveness.py rom/kaw.sfc --defined "" 0E8257  # what code after an address reads
python3 tools/analysis/liveness.py rom/kaw.sfc --after 0EAFCD     # what the routine's callers read after it
```

### Coverage

Verification only checks code that runs. For each translation, measure which
blocks run in busy `-R` runs on all 26 levels (temporary counters, or planted
bugs: a planted bug in a block that runs shows up as a difference). Blocks
that never run stay original: the native code jumps into the original routine
at that block with `jsr_keep(r, addr)`, which is safe when the block ends
with the routine's own `rts`. In `0E:A1F0`'s helpers every block is
translated now (`0E:A41D`, `0E:A49B`, `0E:A4CA` and the exit count from
`0E:A563`: busy runs on 19 levels reach each of them, from 1 to ~300 times;
the snake pipes' mouth test `0E:A66C`: the `verify_snake_*` runs).

**Which translated lines never ran** (gcov): build with coverage, run the
tests with those binaries, then list per C function the lines never
executed, with the nearest original address from the comments:

```sh
cmake -S . -B work/build-cov -DCMAKE_C_FLAGS="--coverage -O1 -g" -DKAW_SDL=OFF && cmake --build work/build-cov -j4
KAW_BUILD=$PWD/work/build-cov KAW_REGRESS_OUT=$PWD/work/regress-cov tests/regress.sh --busy
python3 tools/analysis/natcov.py work/build-cov --min 3          # --list: the lines; --all: the new features' files too
```

The coverage binaries are several times slower (the full `--busy` run
takes hours). `GCOV_PREFIX=DIR` gives one run its own counts (copy the
build's `.gcno` files next to them, then point `natcov.py` at
`DIR/<build path>`): that's how a forced run or a `kaw-explore` find is
shown to reach a branch. Lines never run get a forced run in
`tests/forced.txt` (`tests/regress.sh` part 8), a find that reaches them, or
stay listed here as unreached.

Result of the full `--busy` run with forced paths (before the ending was
translated): 12,584 translated lines with code, 376 never run (3.0%). The
largest gaps: the pair handlers `pair_c47a`, `pair_cfee`, `pair_cf4d`,
`pair_cc85` (rare collision pairs; the `pair_c47a_l3.inp` find reaches most
of `c47a`), branches of the leader's panel (`kaw_leader_panel`), doors
opened by builders, `kaw_read_tiles` (a tile reader no level calls),
`kaw_mouse_pick`, the ram dropping out, `kaw_burst_to_8cba`, the password
screen's `option_step` and `kaw_password_flip`, and the ending's
`kaw_screen_05fe` / `kaw_won_last` (now run by the `ending` forced entry).
Everything else is a few lines per function (error paths, full pools).
Since then, forced entries cover the bosses' parts dying (`cc85_dead_11`,
`cfee_dead_11`, `cfee_4`, `cf4d_11`: the hit part's countdown zeroed at the
handler), the panel's states 8-10 (`panel_8`), the end of a level and the
story's scroll script (`won_1`) and the training levels' end
(`won_t1`, `won_t1_score`) and a level lost, its score screen (`lost_1`, `lost_1_score`), each confirmed with a coverage build
(`GCOV_PREFIX`). Still unreached: `kaw_read_tiles`, a ram troop dropping out
on a hazard, some door and mouse-picking branches.

Long busy runs: `kaw-headless -N verify -R SEED -l LEVEL -n 7000` adds random
input (like the MAME monkey script); ten such levels checked ~750,000 calls with
no difference.

Lessons so far:
- A screen script step that calls a routine which waits for frames (the
  "call" command, `04:B75A`, `jml [$07D3]`) must have that routine listed in
  `screen_jsl_waits` (`loading.c`): otherwise verify mode checks the whole
  step, and the routine with it, as one call whose reference run never
  returns ("the original didn't return"), so the natives inside it (the
  ending, `0E:E3BD`) are never entered on their own. With it listed, the
  step stays original and the routine's natives are checked.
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
- Calls that wait for frames (the screen scripts `04:B633`, `04:B419`,
  `04:B517`, `04:B5B7`, the sound program upload) can't be called from a
  native, as the native would have to wait inside. The native does the work
  before the call, pushes the return address the `jsl` / `jsr` would, and
  ends by jumping to the callee (a jump native); the code after the call
  (often just `rtl` / `rts`) is a native of its own. `snes_set_native_frame`
  tells verify how the stack differs at the exit (-3 for a pushed `jsl`
  return, +2 for a word pulled that an earlier native pushed), and for a
  return native how many bytes sit above its return address when it is
  entered (5 for `04:B784`, which ends a script command called with a
  pushed frame).
- The game's main flow (`0E:804E`..`0E:8152`: new game, title, menus, each
  level, its outcome) and the reset code (`00:8000`) are such chains of
  hand-overs too. An exec hook that moves the PC (the status bar's action
  hook at `0E:9302`) now keeps the native at the old address from running;
  the new PC is dispatched in its turn.
- Translated code can change *when* things happen in `on` mode (never what):
  the main flow's and the screen script's natives made the way into a level
  through the in-game menus a frame shorter (a lag frame gone), which moved
  every input of the mouse & keyboard tests by a frame against the game and
  picked other units. `kaw-headless -g FRAME` numbers the frames from where
  `-G` gets into the level, and the regression's runs use it (882 with `-O`,
  899 in verify mode), so their inputs keep their place in the level.
- What was left between translated pieces was mostly glue: `jsr X : rtl`
  wrappers, `jsl X : rts`, a `jsr` to a decompressor that waits, the `rts`,
  `rtl` or `plp : rts` after a call, `jmp` / `bra` back into a loop.
  `src/game/glue.c` lists each with its target (one native runs them all),
  with the few small pieces around them that test something. The joypad
  auto-read waits in the NMI handler (`00:8030`, `00:805A`) are wait natives
  like the frame waits: the busy flag is read at the cycle the original
  reads it, so `on` mode's timing is unchanged (checked: the same WRAM after
  3,000 frames with and without them). What's left (about 50 instructions)
  is the waits and the natives that charge the original's time (both count
  as original in the profiles). The screen script's store to `$4200`
  (`04:B6FE`) is native too: enabling the NMI in VBlank takes it right
  after the store, so the native does the store, leaves P pushed and the PC
  at the original's next instruction (`04:B702` / `B721`), and the NMI
  returns to `kaw_screen_poke_end` there.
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

Next candidates: see "Toward no interpreter" above.

New translated code can use the helpers in `src/game/kaw_util.h` (register
mirror, object fields, DB-relative memory, `call_near` that hands registers to
original code and takes them back).
Not worth translating: the VBlank handlers in bank `00` (~14% by attribution):
their time is almost all DMA, charged to the `sta $420b` that starts it.

Findings from translating: the camera position is dp `$9E` (X) / `$A2` (Y);
`0F:F400`'s culling limits are where widescreen has to widen the view, and
`0F:EB37`'s centring offsets and limits where it has to re-centre the camera.
