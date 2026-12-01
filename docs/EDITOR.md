# Level editor (design and status)

An in-game editor, opened from the main menu: make a level in one of the
game's worlds, or change one of its levels, test-play it, save it, and
share it as a file. It's drawn by the game's C code over the picture, with
the mouse / touch and zoom the game already has, so it works the same on
desktop, web and phones (decisions taken with the user).

**Status:** step 1 done: the level file, and playing a custom level
(`src/game/level.c`, `kaw_level.h`; tested from the sandbox and
`kaw-headless -L`). Step 2 (the editor's screens) not started.

## What a level is made of

From the research (`work/editor/research.md`, git-ignored; [T] = seen
running). Level `L` is dp `$FE`.

| Part | Per | Source (ROM) | Loaded by | In RAM |
|---|---|---|---|---|
| Tile graphics, palettes, sky (HDMA), tile attributes, tent tiles, animated tiles, sprites | world (boss levels 4, 11, 21 swap some) | `03:F08C`.., `03:F38C`, `03:F40C`, `03:F746`/`F786` | the load script `$0786`, `0D:EA3C` | VRAM, CGRAM, `7E:E100` |
| Map: 256 x 64 tiles of 8 px, tilemap entries | level | `03:F48C`, compressed | `0D:E3xx` (returns at `0D:E407`) | `7E:2000`, copy `7F:670B` |
| Entry point (the tent) | level | `0B:B208` / `B248` | `0D:F0E3` (before the load; not re-run on a retry) | dp `$E6` / `$E8` |
| Troops per unit type | level | `0B:A142` | `01:FE97` (untranslated) | `7F:FF0D` |
| Unit types in the tent's panel | level | `0B:A742` | `0D:F6EB` (untranslated) | `7F:FF21` |
| Placed units and objects (enemies, traps, pickups, the goal) | level | `0B:B670` (`$C` bytes: level, x, y, goal x, goal y, template) | `kaw_level_units` | objects |
| Enemy waves | level | `0B:AA82` (level, template, count), most at once `0B:A9C2` | `kaw_level_units` | `W_WAVE_*` |
| Tent poles | level | `0B:B288` (level, x, y) | `kaw_level_tables` | `7E:07AD`.. |
| Door / tunnel links | level | `0B:AB5A` | `kaw_level_events` | |
| Enemy spawn points | level kind + map tiles | `03:FC26`, `0B:EADC`, `0B:AA02` | `kaw_level_spawn_points` | `W_SPAWN_*` |
| Camera start, camera limits | level | `03:F50C`/`F54C`, `0B:D528`/`D568` | `kaw_level_camera_setup` | dp `$55` / `$57` |
| Boss parts | level (4, 11, 21) | `08:E7AF` | `kaw_level_objects` | |
| Music, intro text, password | level | `0B:D9C0`, `0B:81FA`, `0B:8000` | | |

Worlds: Real World + Training (levels 1-4, 22-26, 29-32), Goblin Underworld
(5-8, 11), Cloud World (12-18, 21). An empty map cell is tile 0 (Real,
Cloud) or `$0805` (Goblin, the cave backdrop) [T].

A level is won when the king reaches the goal object (the enemy king on
his throne: templates `10F8` / `1138` / `1178` per world, `0D78` in
training), or when the boss is destroyed; lost when the king dies.

## The level file (`.kawlevel`)

It stores only what the author made (project rule 6: no game data, so
files can be shared). Everything else comes from the player's own ROM:

- the **base level**: its number gives the world (graphics, palettes, tile
  attributes, music) and, unless the level started empty, the map and lists
  the changes apply to;
- **map**: the cells the author set (all non-empty cells for a level that
  started empty);
- **lists** (objects, waves, poles): which of the base level's entries are
  kept (bits), and the author's new ones (a moved entry is a removed one
  plus a new one);
- **settings**: entry point, troops per type, camera limits, name.

Binary, little-endian: the magic `KAWLEVEL`, a version word, then chunks
(4-letter id, 32-bit length, data); unknown chunks are skipped.

| Chunk | Data |
|---|---|
| `INFO` | base level (byte), started empty (byte), name (up to 31 bytes + 0) |
| `MAPD` | runs: first cell (word, row * 256 + column), count (word), that many tilemap entries |
| `OBJS` | base entries (byte n, then n bits, 1 = kept), new entries (word n, then x, y, goal x, goal y, template words) |
| `WAVE` | base bits as above, new entries (template, count words); then the most enemies at once (word) |
| `POLE` | base bits, new entries (x, y words) |
| `ENTR` | the tent's x, y |
| `TROO` | troops for the 7 unit types (words) |
| `CAMR` | camera x limits (min, max) |

## Playing a custom level

The level loads as its base level, and each part is swapped as it loads:

- the translated loaders read the custom lists instead of the ROM tables
  (`kaw_level_units`, `kaw_level_tables`, `kaw_level_camera_setup`);
- the map: replaced right after it's decompressed (`0D:E407`), before
  anything reads it (the copy, animated tiles, spawn points, doors and the
  tent's picture all come later);
- the entry point: through `kaw_level_entry` (`0D:F0E3`, before the load;
  a retry keeps the last one, as the original does after a tent was built),
  and the camera's start goes with it (on the king by the tent);
- the troops: written at the map's hook (`01:FE97` has run by then, on a
  retry too).

Only while the level playing is the custom level's base level (dp `$FE`):
another level (the next one, after winning) is the game's own again.

Graphics, palettes, the sky, tile attributes, spawn data, doors, music and
the intro text stay the base level's.

Limits found: a level's units may use 16 different templates at most (more:
the original's lock-up screen); templates only look right in their own
world; things tied to map tiles (goblin doors, spawn points, door links,
chimney smoke, animated tiles) need their tiles placed too.

## The editor (steps 2-3, planned)

- Main menu: **Editor** > New (an empty level in a world, or a copy of one
  of the game's levels), Load (saved levels; upload a file on the web), Back.
- The level frozen, free camera and zoom; a category bar: **Ground** (ready-
  made pieces cut from the world's own levels: grass tops, earth, ladders,
  water, bridges, platforms; defined by their place in a level, so no game
  data in our code), **Buildings**, **Traps**, **Enemies**, **Items** (gold,
  keys), **Poles & tent**, **Goal**.
- Paint / place with the left button or a tap, erase with the right button
  or a long press; test-play; save (browser storage, files on desktop),
  download / upload on the web.

## Tent poles

A pole is two things: an entry in the game's list (`docs/SANDBOX.md`) and
its picture, which is map tiles (the game's maps have them drawn in). Adding
one adds both (`kaw_level_add_pole`): the flag (three animated tiles) in
the row above the pole's top, the top, and six tiles down to the ground,
the same in every level of a world (read from levels 1, 5 and 12; tile
numbers per world in `level.c`). The game's own way of making a pole, the
old tent folding up (template `13F8`), plays an animation and blanks the
area around it, so it isn't used.

## Testing

- `kaw-headless -L FILE` plays a level file.
- The sandbox builds levels: `newlevel:BASE[:empty]`, then `floor`, `pole`,
  `place:TEMPLATE:X:Y[:GX[:GY]]`, `entry:X:Y` change it (and the running
  level), and `savelevel:FILE` writes it (`docs/SANDBOX.md`).
- `tests/regress.sh`: level 1 changed (flat ground for the house, a pole,
  a gold pile) and an empty level 1 (ground under the tent, a gold pile),
  each saved and played back.
