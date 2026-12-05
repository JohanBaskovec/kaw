# Sandbox (debugging)

A debugging aid, not a game feature: text commands that change a running
level, so a situation can be set up and replayed exactly, and turned into a
regression test. `src/game/sandbox.c`, driven by `kaw-headless -e
FRAME:COMMAND` (repeatable). It stores no game data: it acts on the level the
game loaded from the user's ROM.

```sh
# level 1 without enemies, flat ground left of the tent, an enemy soldier, the objects listed
build/kaw-headless rom/kaw.sfc -O -l 1 -G -n 2200 -e 1605:noenemies \
  -e 1610:floor:1700:1900:336 -e 1620:spawn:0504:1880:300 -e 2190:list
```

Commands run at the gameplay loop's next wait for VBlank in a level
(`0E:822F`): the game is between frames there, in bank `0E`, so its own
routines can be called the way it calls them. Each prints what it did
(`sandbox: ...` lines).

| Command | What it does |
|---|---|
| `list` | The active objects: address, position, unit type / group, kind, handler, state, movement, target, health; `G` = the player's units (in the unit groups at `07:39`), `E` = enemy soldiers |
| `templates` | The level's enemy wave list (template, how many left) and the unit types' templates (`7E:F340`) |
| `noenemies` | No more enemies come out (the spawn points are removed: `7F:611F` = 0) and every enemy soldier dies as in a fight |
| `kill:OBJ` | That unit dies the same way |
| `army:N0,...,N6` | The troops left of each unit type (the tent's counts, `7F:FF0D`) |
| `floor:X0:X1:Y` | Flat ground from map x X0 to X1: empty above Y, the level's own ground tiles from Y down (the first solid tile found in that range, and the one below it) |
| `spawn:TEMPLATE:X:Y` | An object from a template at map X, Y, with the game's typed spawn (`0E:B7E5`: units get their unit type) |
| `move:OBJ:X:Y` | Put an object at map X, Y |
| `order:OBJ:X:Y` | The unit becomes the leader and gets a right click's order to map X, Y, or says it's refused (needs mouse & keyboard on: `kaw-headless -K`) |
| `walk:OBJ:D` | The game's own walk command for the unit, no route: D = 1 right, -1 left, 0 halt |
| `path:OBJ:X:Y` | The route the planner finds for the unit to map X, Y (`docs/PATHFINDING.md`), or why there's none: its moves (`walk`, `drop`, `up` / `down` a ladder, `door`, `pipe` through a snake pipe); for builders with barrels, `fill` moves over holes and `stack` down drops made safe by barrels |
| `pipes` | The snake pipes (Cloud World): each mouth, the way in, and where the ride lets the unit out (x, y, facing) |
| `attrs[:A]` | The tile attributes in use in the level's map (how many cells, an example cell); with A (hex), every cell that has it |
| `pole:X:Y` | A tent pole at map X, Y (a unit's position there: 16 pixels above the ground), with its picture in the map (`docs/EDITOR.md`). Builders with their tent action that walk onto it, 4 or more, build the tent there. At most 8 poles in a level |
| `place:TEMPLATE:X:Y[:GX[:GY]]` | An object for the level: spawned now, and in the level `savelevel` writes; GX, GY = its goal fields (e.g. a gold pile's amount) |
| `entry:X:Y` | The tent (the start) of the level `savelevel` writes |
| `newlevel:BASE[:empty]` | Start the level `savelevel` writes afresh from level BASE: its map and lists, or an empty map and none |
| `savelevel:PATH` | Write the level as changed by `floor`, `pole`, `place`, `entry` (from the running level: the custom level playing, else the game's own) as a level file, played by `kaw-headless -L PATH` |
| `poles` | The level's tent poles (and the ones built on) |
| `camera:X:Y` | Hold the view's top-left at map X, Y (for screenshots: `-s FRAME:FILE.png`) |
| `peek:ADDR[:N]` | N words (default 1, at most 16) of WRAM from ADDR (hex; bank `7E` unless `7Fxxxx`) |
| `poke:ADDR:V` | write the word V (hex) to WRAM at ADDR (as peek), e.g. `poke:7F6465:1` ends a level as won |
| `force:PC:WHO:OFF:V[:N]` | For N frames (default 1), each time the instruction at PC (24-bit hex) is about to run, write the word V at OFF of: `x` / `y` (the object in that register), `dNN` (the object whose address is in dp NN) or `-` (OFF is a WRAM address); `V = x` writes the X register. Runs before verify mode's snapshot and in both its runs, to force paths never seen in play (`docs/TRANSLATION.md`), e.g. `force:0E9425:-:E4:x:2700`. Arms at once, not waiting for a level, so it reaches a level's loading |
| `pointer[:X:Y]` | The menu pointer and the screen's buttons (selectable objects: position, 16 x 16, action) listed, or the pointer's hot spot put at X, Y (and its target, so it stays): press A after it to press the button there (`tests/regress.sh`, the Sounds screen). Runs at once, in menus too |
| `tiles:X0:X1:Y0:Y1` | The map there as ASCII by tile attribute: `.` empty, `#` solid, `%` solid with bit 1, `H` ladder, `b` burns (not solid), `X` blocks, `?` other |
| `doors` | The doors (map cells whose attribute has `$2008`, what the builders' ram breaks): x, y, attribute, and how many |
| `movetroop:G:X:Y:DX` | Every unit of troop G (its group, hex: 0, 2, 4) to X + i * DX, Y, halted |
| `catapults` | The catapults (handler `0E:D80D`): position, angle (`$0C`, -1 to -10), the builder working it |
| `catapults:leave` | Each catapult's builder 8 pixels up, off it: he goes in, the catapult waits, blinks and goes |
| `statesave:PATH` / `stateload:PATH` | The machine's portable state (as in save files) to / from a file |

OBJ and TEMPLATE are hex, as `list` and `templates` print them.
`kaw-headless -o FRAME` lists the objects too, without the sandbox.

## What it relies on (found while building it)

- **Objects:** an enemy soldier is kind 1 with unit type 8 or more and not in
  the player's groups; the player's units are types 0-6 (the king is 6, the
  troops' groups are in the high byte); other kinds are level objects
  (structures `$16`, cannons `$11`, drops, effects).
- **Dying:** `0E:9DF6` sets the death handler (`0E:9E04`, which frees the
  object once its animation has run) and a sound, then calls `0E:A136` for
  the unit in dp `$59`; it also needs the unit's index in the active list in
  `7E:0114`. `kill` does the same.
- **The map:** 256 x 64 tiles of 8 pixels (2048 x 512 pixels), rows of 512
  bytes from `7E:2000` (`7F:670B` keeps a copy). Each tile number has an
  attribute word at `7E:E100`: 0 = empty, bits 0-2 = solid (ground), bit 1 =
  breaks, bit 6 = ladder, bit 11 = burns, bit 13 = blocks.
- **Spawning:** `0E:B7E5` (X = template) makes the object (`0E:BD56`) and,
  when the template is a unit type's (`7E:F340`), gives it that type.
- **Tent poles** (tested): a list, x at `7E:07AD`, y at `7E:07BD`, `7E:07CF`
  = its size in bytes (8 poles at most), filled at level start by `0D:E999`
  from `0B:B288` (level, x, y; level 1: (1440, 296) and (1096, 344)). A
  builder with the tent action standing exactly on a pole with 3 other
  builders not leaving (counted by `0E:E197`) becomes the tent going up
  (`0D:F860`: the tent's unfolding `1378`, handler `0E:DC5C`, 128 steps); the
  pole's entry becomes (0, 0); then the old tent folds back into a pole
  picture (template `13F8`) and the tent's position (dp `$E6`/`$E8`) moves to
  the new one (`0D:FAD9`). Fewer than 4 builders walk past a pole. The
  pole's picture is map tiles: template `13F8` with its counter at 0 draws it
  and goes, which `pole` uses (the picture alone does nothing: the list
  makes the pole).

## Limits

- `floor` changes the map in WRAM: the widescreen / zoom picture (drawn from
  the map) shows it at once; the original 256 x 224 picture (VRAM) only as
  the camera scrolls over it.
- Enemies placed by the level (not from the wave list) are found by their
  kind and type, which covers the soldiers seen so far; other level objects
  aren't touched.
- Only in a level, with natives on or off (not in verify mode).
