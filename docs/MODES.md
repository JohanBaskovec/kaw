# New game modes

**Status: design approved (December 2026); phases 1 (graphics and renderer), 2 (the mode's shell) and 3 (movement) built, phase 4 (combat and rules) built, phase 5 (the other roles) built: the shield man, the builder, the barrel man and both mages. Hero mode is a game of its own, chosen before starting (the web page's third choice, `--hero` on desktop), with its own set-up screen; the knight runs, jumps, walks slopes, lands on planks and climbs ladders across a map of hills, a valley and a walkway between both teams' tents, aims with the mouse and slashes, or attacks with gestures on a gamepad's right stick or a touch stick (a circle slashes, a pull held and let go lunges); heroes die and come back at their tents, the kings fight back, and killing the other king wins; at the tent or while dead a wheel picks the role: the archer draws and shoots arcing arrows and fires volleys, the knight lunges; the shield man kneels behind his shield (blocking arrows and blows from that side, a step for teammates) and bashes; the builder builds wall blocks and ladders from the level's own tiles (a ghost shows where) and knocks them down with his hammer; the barrel man puts down, stacks and picks up barrels and throws lit kegs that burst; the white mage heals, blinks, wards and rallies; the dark mage throws fireballs, calls lightning and ember clouds, and hexes, and his fire burns ladders and barrels away. Phase 6 (AI players) under way: the heroes no human drives walk, jump, climb and fight with every role's moves, on routes over a movement graph made with the game's own physics.**

Three modes are planned. They are opt-in layers on top of the game, and
faithful mode stays as it is (CLAUDE.md, rule 5):

1. **Hero mode** (this document): each player, human or AI, controls one
   character like a platformer. There are two teams, each with a king
   standing at its tent, and a team wins by killing the other team's king.
2. **Coop** (later): the normal game, where each player controls 2 troops.
3. **1v1** (later): two armies against each other on new maps.

Everything below is about hero mode.

## Hero mode in short

- **Teams and players.** Two teams of up to **8 players** each. AI fills
  the empty places.
- **Spawning and roles.** Each team has a tent with its king standing in
  front of it. You (re)spawn at your tent. Pressing a button there opens a
  wheel where you pick your role: knight, archer, builder, barrel man,
  shield man, white mage or dark mage (any class except the king).
- **Movement.** Characters run much faster than the original's units, jump,
  climb ladders and fall.
- **Aiming.** Attacks and powers are aimed in any direction, with the
  mouse, a gamepad's right stick or a touch stick.
- **Death.** Respawns are unlimited, after a delay.
- **Winning.** The first team to kill the other king wins.
- **Map.** The first map is a flat, Real World-style field with a tent at
  each end.
- **No new art.** Characters, effects and tiles all come from the user's
  ROM at run time. The only additions are drawn on top: a slash arc for the
  knights, aim lines, and the HUD.

## What the investigation found

### The seven classes

The tent's unit picker (level 2 offers all seven) lists the classes in this
order. The class is the troop's `7E:0721[g]`, the tent count is
`7F:FF0D[class]`, and the actions come from `00:8694` (8 per class).

| Class | Tent icon | Template | Original actions (boxes) | In hero mode |
|---|---|---|---|---|
| 0 | man carrying a barrel | `0944` | drops a **powder keg** (template `0204`) that explodes, then goes in (`0E:86EF`) | **barrel man** |
| 1 | builder with a hammer | `07C4` | catapult, tent, ram, barrels, ladder | **builder** |
| 2 | knight (sword, small shield) | `0904` | guard (`0E:9218`, all 5 boxes) | **knight** |
| 3 | archer | `0844` | shoot low / middle / high (`0E:852B`, `8536`, `8541`) | **archer** |
| 4 | man with a tall shield | `0804` | halts with the shield up: collision type `$13` and the type's action animation (`0E:8641`) | **shield man** |
| 5 | white-robed mage | `0884` / `0984` | heal, strength, protection, all on the units on screen (spells 0, 2, 4) | **white mage** |
| 6 | dark-robed mage | `08C4` | storm cloud (fire rain), halve enemies' health, shot, lightning from above, kill all enemies on screen (spells 10-18) | **dark mage** |
| king | king | `0304` | give up; the king's four map spells | stands at the tent |

The stackable barrels belong to the builders in the original. The man
carrying a barrel is a bomber: he drops a lit keg and walks back in.

### Animations every unit type has

Each type has a record of 7 words, copied from `04:9ED6 + template` to
`7E:F228…F318` by type slot:

| Record | Contents |
|---|---|
| `F228` | fighting (the swing) |
| `F250` | climbing |
| `F278` | **falling** |
| `F2A0` | dying |
| `F2C8` | hurt / stunned |
| `F2F0` | health |
| `F318` | strength |

The walk cycle and the class actions (for example the shield man's shield
going up) come on top of these.

So **jumping needs no new art**: the standing pose is used in the air,
with effects drawn around it (a puff of smoke at take-off, a faint trail,
a squash on landing), and the walk cycle, sped up, on the ground.

### Arrows

An arrow (template `0B44`, handler `0E:890B`) picks one of six pictures
from its velocity, mirrored for facing. Each is a single 8 × 8 sprite
(palette 4, priority 2: attribute `$28E0` plus the picture). Unflipped they
point left (checked by drawing them in phase 4); the horizontal flip turns
them right:

| Picture | Points |
|---|---|
| `E0` | down, 60° below level |
| `E1` | down, 30° below level |
| `E2` | level |
| `E3` | up, 30° |
| `E4` | up, 60° |
| `E5` | straight up (with the vertical flip: straight down) |

That covers every direction in steps of 30°. Archers in the original only shoot at three angles
(vertical speed -2, -4 or -6, horizontal ±4).

### Spells and the sprites they use

| Spell | Effect in the original | Sprites |
|---|---|---|
| Heal (0) | the player's units on screen get full health | sparkles |
| Strength (2) | double strength for 600 steps | the unit flashes |
| Protect (4) | no damage for 1200 steps | the unit flashes |
| Storm cloud (10) | a cloud (`00C4`) 125 px left of the caster drops fire (`0744`) | cloud, fire drops |
| Halve (12) | every enemy on screen loses half its health | none |
| Shot (14) | a shot (`13B8`) flies straight at 4 px a frame | fireball |
| Lightning (16) | an object (`0544`) 120 px above the caster | lightning bolt |
| Kill all (18) | every enemy on screen dies | none |

After casting, the mage vanishes (the part list at `0E8B` is empty: it
loops on itself, so nothing is drawn) and reappears at the tent. The puff of
smoke is template `$0404` (part list `16FA`): 4 frames of one 8 x 8 sprite,
tiles `$125` down to `$122`, palette 5. These sprites, plus the explosion, sparks, puffs and blood, are
the material for the new powers.

### Graphics in video memory

- **Units.** A level keeps only some unit graphics in VRAM. The three troop
  type slots (`7E:F340[0, 2, 4]`) get their graphics uploaded from the ROM
  when a troop of that class comes out (`kaw_type_upload*`, `04:CBCD`…).
  The king and the level's enemies have slots of their own. Seven roles at
  once (times two teams) don't fit the original layout, and units spawned
  without their graphics show garbage or nothing (tested).
- **Spell effects.** These were loaded on level 2 (tested).

### Limits of the original engine

- **Objects.** The object pool has **84 slots** (`7E:07E7–1C7C`). Casting is
  refused when fewer than about 3 are free.
- **Sprites.** The SNES draws **128 sprites, 32 per line**. Our widescreen
  layer already builds sprites straight from object records, past OAM's
  limits (`docs/WIDESCREEN.md`).
- **Timing.** Objects update **30 times a second**. Walking is 0.57 px per
  step, about 17 px a second.
- **Map.** 256 × 64 tiles of 8 px (2048 × 512 px) in WRAM at `7E:2000`.
  Each tile number has an attribute word at `7E:E100`: solid, ladder,
  deadly, burns, and so on (`docs/PATHFINDING.md`).

## Architecture: a new engine that reuses only the graphics and sounds

Decided after the first draft: hero mode is **an engine of its own**,
written from scratch, in `src/hero/`. It shares only the platform layer
(window, input, audio output, ROM picker, settings, web build) with the
port, and never touches the original game's state or code. From the game
it takes only assets, extracted from the user's ROM at run time and never
saved or committed (rule 1).

Why:

- **No workarounds.** No frozen game in the background, no map edits pushed
  into the SNES's 256-pixel window, no second sprite source bolted onto the
  emulated graphics chip.
- **No inherited limits.** Any screen size and zoom, any number of objects
  and sprites, 60 steps a second.
- **Online play is easier.** The whole state is our own small structs, so a
  rollback is a copy of a few kilobytes.
- **Faster on phones.** No 65816 emulation runs underneath.
- **Faithful mode can't break.** Verify mode and the regression tests never
  see this code.

### Assets

- **The level's look.** Which tile attributes each level loads is still not
  known, so at mode start our core loads the base level once, headless,
  and the engine copies out what the game has decoded:
  - VRAM (tile graphics, the parallax background's tilemap);
  - CGRAM (palettes);
  - the map (`7E:2000`) and the tile attributes (`7E:E100`).

  Then the emulated machine is thrown away.
- **The roles' sprites.**
  - Each troop class's graphics are stored raw in ROM bank 03, in five
    pieces the game uploads to its type slot's area of VRAM when a troop of
    that class comes out (`04:CBC1` states 1-5: `class * $400 + $B4AC`
    ($400 bytes), `$D0AC` and `$D2AC` ($80 each, by `00:85B6`),
    `class * $400 + $9A2C` and `+ $9C2C` ($40 each)).
  - The engine builds one sprite page per class: the captured VRAM with
    that class's pieces in slot 0's place.
  - The animations are the game's part lists (9-byte records at `00:93B3`,
    mirrored at `00:BE66`; a frame ends with a 0 record, bit 7 = loop),
    which are **per slot, not per class** (`7E:F228…` start the same for
    every class). So one set of lists draws every class from its own page.
- **What building phase 1 found** (`src/hero/`, `kaw-hero`):
  - **The capture** (`hero_capture.c`) warps to the level with natives on,
    waits until play has settled (state 15) and copies VRAM, CGRAM, OAM, WRAM
    and the picture, in about 0.7 s. The PPU registers at the end of a frame
    are the status bar's, so the level's (BG2 characters at word $2000, mode
    1, BG3 with 16 x 16 tiles) come from the view capture at line 100
    (`snes_view_setup`, the same capture widescreen uses).
  - **Walking units are one 16 x 16 sprite**, no part list: tile = the type
    slot, a 6-frame cycle (`03:98AC + class * $400`, rows at `+f * $40` and
    `+$200`) copied into a ring at `7F:3A68` (6 cells of 1 KB) and streamed to
    VRAM every 5 frames. The king's walk cycle isn't raw in the ROM: it comes
    with the level, in the ring's cell 6.
  - **Animations per slot**: defaults at `00:9273 + 8 * slot` (fight, climb,
    fall, die, hurt; the king is slot 6), overridden per template at
    `04:9ED6 + template` when not negative. Health and strength sit at
    `04:9EE0` / `9EE2 + template`. The barrel man has no fight, fall or die
    animation, the archer no fight animation; the fall's frame 0 is the
    in-air pose, frames 1-2 the splat.
  - **Part records**: +0 flags (`& $1F` = 0 ends the frame; bit 1: palette
    and priority from the object, `tile = (tile & $F1FF) | obj_attr`), +1
    dx, +3 dy, +5 OAM tile, +7 size; in the end record bit 6 also draws the
    object's own sprite, bit 7 loops (word at +1). Sprites are drawn at
    `y + dy - camy - 1`.
  - **The sky gradient** is drawn line by line by HDMA, so it isn't in
    CGRAM: the renderer takes each line's colour from the captured picture
    (the commonest colour where neither background draws).
  - **Result**: level 2 drawn by `hero_gfx_render` is the game's picture on
    74% of lines (`kaw-hero compare 2`); the rest is sprites not drawn yet
    (the tent's body, the pointer) and the game's black border. The sheet
    (`kaw-hero sheet 2`) shows every role's animations both ways and team B's
    colours.
- **Team colours.** Team B's palette is team A's with its hue shifted,
  computed at run time.
- **Sound.** The music and effects are a program running on the SNES sound
  chip. The engine keeps our own sound chip and DSP (`apu.c`, `dsp.c`) as
  its synthesizer, loads the game's sound program and samples into it, and
  sends it the same play-music and play-effect commands the game sends.

### The engine

- **Simulation** (`hero_sim`): heroes, kings, projectiles, structures,
  effects and the map's cells. Fixed point, 60 steps a second, inputs in,
  state out, single-threaded (rules 3 and 4).
- **Renderer** (`hero_gfx`): the background layers from the captured
  tiles and map, sprites from the part lists, and the overlays (slash arcs,
  aim lines, role wheel, HUD), into a frame of any size the front end shows.
- **The front end** runs hero mode instead of the game when it's chosen
  before starting: it feeds it inputs each step and shows its frame. The
  game's machine never runs then.

### Built so far (phase 2, the shell)

- **A game of its own**, as the user asked: the web page's start screen
  has three choices (King Arthur's World enhanced, faithful, hero mode;
  remembered), the desktop program takes `--hero` before the ROM path. It
  still needs the ROM: everything it shows and plays comes from it. The
  game's main menu has no hero mode entry.
- **Code**: `src/hero/hero.h` is the whole API the front ends see. Two
  levels: `HeroApp` (`hero_app.c`) is the game as a front end runs it (its
  set-up screen, matches, back), stepped with the menu keys, the pointer
  and the local player's buttons; `HeroAssets` + `HeroGame`
  (`hero_game.c`) are the assets, loaded once, and one match (create with
  settings, step with inputs, the state's hash, render a view of any size),
  for tools and tests. `hero_sim.c` is the simulation's state and step
  (plain data: copying it is a snapshot); `hero_gfx.c` the graphics and
  text.
- **The set-up screen** is ours, drawn over the battlefield (the camera
  panning from tent to tent) in the game's own font: players a team (1-8, 4
  at first), your tent (left or right), the computer players' level,
  Start, and Quit where the front end can quit (desktop). Up / down choose
  a line, left / right change it, Enter starts; the mouse or a finger
  selects the line it's over, a click on a value's left half lowers it, on
  its right half raises it. Esc (or a gamepad's Back)
  goes back from a match to the set-up screen; on it, Esc quits (desktop).
- **The font** is copied while the assets load: the capture holds its
  Start presses until the main menu is up and copies BG1's characters
  through the game's character table (`00:91C1`, ASCII to tile) with the
  menus' text palette (CGRAM 16-31). It's proportional (each glyph's width
  measured); `<` and `>` aren't in it, so the value arrows are drawn.
- **Starting** takes about 1.5 s on the web from the ROM chosen to the
  set-up screen, 0.8 s natively: the capture boots our core into the main
  menu and then level 2 with the translated code. The capture's machine
  drops the hooks that keep a playing machine's level in `src/game`'s own
  state (custom levels, troops sent home, saves).
- **Sound**: that machine is kept, and only its sound chip goes on, on real
  time (the core's decoupled audio, as for "music at normal speed"): level
  2's music plays. Effects will be sent to it as the game sends them
  (port 2 a volume and pan entry from the tables at `00:8FC1` / `00:90C1`,
  port 1 the sound plus a toggle; `0E:BFDC`), from phase 4.
- **The view**: a game pixel is square; 224 lines at zoom 1, as wide as
  the window; the zoom keys and the mouse wheel zoom it. The camera keeps
  the hero a bit below the middle.
- **Movement and controls**: see phase 3 below. Key taps shorter than a
  step still count (the front end latches them).
- **Tests**: `kaw-hero play STEPS OUT.png [-i STEP:KEYS]...` runs a match
  headless and prints the state's hash and the sound's loudness; `kaw-hero
  app OUT.png [-k STEP:KEYS]...` runs the whole game with scripted menu
  keys; `kaw-hero font OUT.png` draws the captured font.
  `tests/regress.sh` checks two runs of a match give the same hash and
  that the music plays, the set-up screen's picture (line `hero_setup`),
  and Start, Esc back, Start again, and Quit. `tests/web/hero.cjs` chooses
  hero mode on the start screen and checks that the game's machine never
  runs, the game-only toolbar options are hidden, the set-up screen is
  drawn, Enter starts a match (60 steps a second, the picture), Esc goes
  back, a click on Start starts one too, and the choice is remembered.

### Built so far (phase 3, movement)

- **The map** (`hero_map_build`, all level 2's own tiles, the left half
  mirroring the right; 256 × 64 tiles):
  - the high ground (row 44) at both ends, with the tents;
  - a slope down (columns 96-101 and 154-159: level 2's own slope, columns
    232-237 there, a 1:4 ramp then 45 degrees) into a valley 3 tiles lower
    (row 47, columns 102-153, level 2's lower ground);
  - a walkway of planks over the valley (row 38, columns 112-143) with a
    ladder down from each end (columns 114 and 140; the level's tip, hole,
    shaft and foot tiles);
  - a plank to jump on near each tent (row 41, columns 208-215 and 40-47).
  `kaw-hero map OUT.png` draws the whole map; `kaw-hero view LEVEL X Y W H
  OUT.png` draws part of a captured level's map (in pixels) with a grid
  every 8 tiles and prints its columns and rows, to find tiles.
- **Collisions** read the tile attributes as the game does (`7E:E100`, one
  word a tile): ground (`$0105`), walls (`$0002`), slopes (`$0004` with the
  profile in bits 3-5, the heights from the level's tables at `7E:F100`, or
  `7E:F180` for flipped tiles), ladders (`$0040` / `$0080`, the left and
  right column; `$0041` / `$0081` the floor with the ladder's hole). Planks
  are ground alone (`$0001`): one-way, you jump up through them and drop
  through with down + jump (or the drop input, `HERO_IN_DROP`: the touch
  stick pulled down); the ground's grass is also `$0001` but has
  walls below it, so down + jump drops only where there's air under the
  plank. The map's sides are walls.
- **Running**: 1.25 px a step at most (2.5 at first, slowed in phase 4 and
  again in phase 6), with acceleration (0.25 px/step² on the ground, 60% of
  that in the air) and braking; the walk cycle
  goes faster with the speed. On the ground the feet follow the surface up
  and down to 6 px a step (slopes, steps), and walk off edges.
- **Jumping**: 34 px held, 12 px tapped (letting go cuts the rise). Six
  steps of grace after walking off an edge (coyote time) and six steps of
  a jump pressed just before landing (a buffer). Gravity 0.35 px/step²,
  falling 6 px a step at most. The head stops at walls above.
- **Ladders**: up grabs a ladder within 6 px of the body's middle (at the
  feet or the chest), down grabs one under the feet while standing on its
  top. Climbing is 2 px a step (the climbing pose, cycling while moving).
  At the top the hero steps onto the floor with the hole; at the bottom
  onto the floor. Left or right steps off, jump (without up) jumps off.
- **The camera** keeps the hero in the middle across, always (it looked
  ahead of him and eased there at first; the map's ends still stop it). Up
  and down it eases (a sixth of the way a step), follows falls at once,
  and keeps him in view when he's high up. It's outside the simulation:
  the simulation's state doesn't depend on it.
- **Controls**: A / D or the arrows run, W or up climbs and jumps, S or
  down climbs down (down + jump drops through a plank), Space (or Z, the
  joypad's B) jumps. On a gamepad the stick or d-pad runs and climbs (up
  never jumps there), the bottom button jumps. Esc or the gamepad's Back
  goes back to the set-up screen.
- **Tests**: `kaw-hero play ... -v N` prints the hero's position, speed,
  feet and state every N steps. `tests/regress.sh` plays two scripted runs
  and checks where the feet are: down the slope into the valley (376),
  up a ladder onto the walkway (304), down the other ladder (376), onto the
  plank by the tent (328), and dropped through it (352).

### Built so far (phase 4, first half: combat and rules)

- **Aiming.** Each step a player's input can carry an aim (a direction from
  the hero's middle); without one he aims where he faces. The mouse aims
  from the hero's middle as last drawn, and the game draws a crosshair
  instead of the cursor; a gamepad's right stick goes before it.
- **The knight's slash**: an 18-step swing (his fighting animation, 6 steps
  a frame) that strikes from its 6th to its 10th step everything of the
  other team within 24 px (plus their half width) in a 90 degree arc along
  the aim, each once; an arc sweeps across it, drawn over the view. He runs
  at half speed while swinging; holding the button swings again 4 steps
  after the last. 20 damage.
- **Health**: barrel man 80, builder 80, knight 100, archer 60, shield man
  140, mages 60, kings 200 (10 slashes). Bars over the heads of the hurt
  (green your team, red the other), both kings' at the top of the screen
  (the left tent's blue, the right tent's red; your king's name in gold),
  yours at the bottom with your role.
- **A hit** plays the game's clash (sound 4, `0E:C93A`) and throws the one
  hit back along the aim, 2 px a step and a little up, without control for
  12 steps. Kings stand their ground.
- **Death**: at 0 health, the death cry (sound `$86`, `0E:9DF6`) and the
  role's dying animation; the body lies there and the hero comes back at
  his tent 5 s later, with full health ("Back in 3" counts down; the view
  jumps there rather than panning across the map). Deadly
  ground (attribute `$0100` on a tile that isn't a wall) and the bottom of
  the map kill (the map has neither yet). Long falls don't hurt yet.
- **The kings** stand behind their tents. One turns and swings (his own
  fighting animation; reach 28 px, 15 damage, every 58 steps) at an enemy
  next to him, and heals 1 health every 20 steps when no one has hit him
  for 5 s.
- **Winning**: a king's death ends the match: "Victory!" or "Defeat", which
  king is dead; no more strikes; Esc, Enter or a click goes back to the
  set-up screen.
- **Sound effects** are the game's own, sent to the kept sound chip as the
  game sends them: port 2 a volume and pan entry from its tables by the
  distance from the view's middle (`00:8FC1` left of it, `00:90C1` right
  of it: `0E:C005`),
  port 1 the sound plus a toggle (`0E:BFDC`); one a step, a death before a
  clash, only those near the view. `snes_apu_port_write` queues the writes
  for the sound chip running on real time.
- **The other players** stand at their tents (phase 6 gives them a mind):
  they can be struck down and come back.
- **Controls**: the mouse aims, its button strikes, its right button will
  be the secondary action; J strikes (where you face) and K the secondary
  on the keyboard; on a gamepad the right trigger or west button strikes,
  the left trigger or east button is the secondary, the right stick aims.
  (The keyboard's joypad keys no longer strike: its Y is the A key, which
  runs.)
- **Tests**: `kaw-hero play ... -a STEP:X,Y` aims from a step (`-a STEP:-`:
  none), `-v N` also prints the health and the sounds, and the end prints
  both kings' health and the winner. `tests/regress.sh` plays two scripted
  fights: a knight past the red king into the corner, striking back at him,
  kills him and the blue team wins; another, striking ahead, is killed
  there and comes back at his tent 5 s later. `tests/web/hero.cjs` holds the
  mouse left and then right of the hero and checks that he slashes that
  way, and that the cursor is hidden.

### Built so far (phase 4, second half: the archer, the role wheel, secondaries)

- **The role wheel.** Standing at his tent (within 40 px of its middle) or
  while dead, E (gamepad X) opens a ring of the seven roles around the
  hero: each role's walking picture, how many of his team have it, the
  chosen one in a gold ring with its name above. The aim picks (when it
  moves: the mouse, the right stick), or left / right step round the ring;
  E again, attack or jump takes it. At the tent the new role starts at
  once, with its full health; while dead it's the role he comes back as.
  He stands while the wheel is open, and it closes if he's thrown away from
  the tent. The HUD says "Press E to change role" at the tent and "Press E
  to choose your next role" while dead. Roles other than the knight and the
  archer slash like the knight until phase 5.
- **The archer** holds the button to draw (his drawing animation, the part
  list at the word at `00:9263`, 4 frames) and lets go to shoot along the
  aim: from the least draw (8 steps) to a full one (40 steps) the arrow
  flies at 3 to 7 px a step and does 8 to 20 damage. It falls under
  gravity (0.15 px a step faster each step), so long shots arc; it hits the
  first of the other team it meets (throwing him back as a slash does), and
  sticks in walls and slopes for 2 s. Its picture follows its flight (the
  arrows' six pictures, above). The game's shooting sound (`$98`) plays
  when it leaves the bow, the clash when it hits. 12 steps between shots;
  48 arrows at most in flight (when full, one stuck in a wall goes).
- **Secondary actions** (right button, K, the left trigger or east button),
  each with its own cooldown, shown under the health bar:
  - the archer's **volley**: three arrows fanned about 9° apart, at
    four fifths of a full draw, every 3 s;
  - the knight's **lunge**: a dash along the aim, 5 px a step for 10 steps
    (not steeper upward than 3 px a step, and without gravity meanwhile,
    so it crosses gaps), striking everything of the other team it passes
    within 14 px for 25 damage, every 1.5 s. He's drawn in the last frame
    of his swing.
- **Controls**: the role wheel on E / the gamepad's north button; the
  keyboard's J and K, and the mouse's buttons, as before.
- **Tests**: `kaw-hero play` takes E (the wheel) and S (the secondary) in
  its `-i` keys. `tests/regress.sh` plays two more scripts: one picks the
  archer with the keys, walks to the red side and shoots (the shot's sound,
  then a hit within 20 steps) and fires a volley (two hits); the other
  aims up in the wheel (the barrel man: no lunge), then steps round to the
  knight with the keys and lunges 50 px.

### Built so far (phase 4, the feel: the jump's look, a slower walk, twin-stick gestures)

- **The jump's look**: in the air the hero keeps his standing picture (the
  falling pose read badly going up). At take-off two puffs of smoke (the
  game's puff, template `$0404`, its 4 frames each 4 steps) drift apart
  from his feet; while in the air or lunging, four faint copies of him
  (every second step back, fading from 28% to 7%) trail behind; landing
  from more than 2 px a step squashes him for 9 steps (up to 28% shorter
  and 14% wider, around his feet, harder for faster falls). The renderer
  draws with alpha and scaling for these (`HeroDraw.alpha`, `scale_x`,
  `scale_y`). All of it is the view's (`hero_game.c`): the simulation and
  its hash don't change.
- **A slower walk**: 2 px a step at most (120 px/s, was 150); slowed again
  in phase 6 to 1.25 px a step (75 px/s).
- **Twin-stick gestures** (`hero_stick.c`, the app's layer: it turns the
  right stick into the simulation's buttons and aim, so the simulation and
  the AI see the same inputs as for the mouse). The stick counts as pushed
  past half way and let go under a quarter. A **circle** is 270° of turning
  within the last 36 steps (0.6 s): it slashes along the stick for 6 steps.
  A **pull** is held at least 5 steps turning less than 36° (72° in all):
  letting go lunges the other way (the secondary, aimed opposite the pull);
  a gold dashed arrow from the hero shows it while pulling. The archer's
  pull draws the bow (aimed opposite the stick) and letting go shoots; his
  circle fires the volley. With the role wheel open the stick picks a role
  and letting go takes it. The gamepad's triggers and buttons still strike
  where the hero aims.
- **Touch**: two sticks (left: move, up jumps, down drops through a plank;
  right: the gestures), and Back and Role buttons; the joypad's buttons are
  hidden in a match. (They floated, appearing where the thumb landed; now
  they stay put: see "Changed after playing on a phone".)
- **Tests**: `kaw-hero play ... -r STEP:X,Y` sets the right stick
  (`-r STEP:o` a circle, `-r STEP:-` let go) and `P` is the drop key in
  `-i`; `-v` prints each new action. `tests/regress.sh` also checks that a
  circle slashes and that a pull let go lunges the other way, and drops
  through the plank by the drop key. `tests/web/hero.cjs` plays a match on a
  phone-sized touch screen: the left stick runs, a circle on the right one
  slashes, a pull lunges, Back goes back.

### Built so far (phase 5, first part: the shield man)

- **The class actions' pictures**: the word at `00:9243` + the type slot
  is the class's action animation (`0E:8641` sets it for the shield man),
  a part list drawn with the class's graphics in that slot: the shield man
  kneeling and turning his tall shield (face, edge, back, edge; looping),
  the builder swinging his hammer, both mages casting with their arms up;
  the barrel man has none. (`kaw-hero ROM lists OUT.png PAGE:@ADDR ...`
  draws any part list.)
- **Shield up** (the primary, held): he kneels behind his shield, turned
  to the aimed side (left or right), the action's frames played back to
  front as it comes round (back, edge, face) and its face held. After 4
  steps it blocks every arrow (its face is 9 px out in front) and every
  blow (slashes, lunges, the kings' swings, bashes) from that side: the
  clash plays, no damage, and a lunge stopped there bounces back. Blows
  from behind land, and a hit drops the shield. He can't run, jump or climb
  while kneeling; teammates can stand on his back (13 px up, 14 px wide)
  and drop off when it comes down.
- **Bash** (the secondary, also from behind the shield): 8 steps forward
  at 3 px a step with the shield out, throwing the other team in front of
  him back at 4 px a step and stunning them for 40 steps, 5 damage, every
  2 s. Kings take the damage but stand.
- **The right stick**: held one way, the shield goes up that way and turns
  with it; a circle bashes.
- **Tests**: `kaw-hero play` takes `-x ACTOR/STEP:KEYS` and `-y
  ACTOR/STEP:X,Y` to drive another hero (`HeroSettings.humans`), and `-q
  ACTOR` to print him. `tests/regress.sh` checks that the shield blocks
  the red king's blows (and not when down), that the bash hits him, that
  it stops the red archer's arrow, and that a teammate stands on his back.

### Built so far (phase 5, second part: the builder and the barrel man)

- **Pieces**: what they put up is part of the map while it stands (the
  simulation's map tiles are changed, the tiles under it kept and put back
  when it goes), up to 96 at once. A **wall block** is 2 × 2 tiles, the
  castle's stone pillar from level 2's capture (`1C92 1C93 / 1CAF 1CB0`,
  solid); a **ladder** section is 2 × 3, the builders' ladder as the game
  keeps it in WRAM (`7E:07DB`, 6 words; its top a floor, its shaft
  climbable); a **barrel** is one tile, the builders' barrel (`$33`,
  solid). A piece goes where the map is empty and nobody stands (a ladder
  can go round people), not on the tents, resting on something (ground, a
  wall, a ladder under a ladder) or against a wall at its side; the aimed
  spot slides down up to 3 tiles to find one. Hit points: a wall 4, a
  ladder or barrel 2; a slash's blade at its strike takes 1.
- **The builder**: the primary builds the chosen piece at the aim (with the
  mouse: where the pointer is, up to 40 px from his middle; a stick: as far
  as it's pushed), 20 steps of hammering (the knock, `$20`, every 6), then
  it's there. He stands while building. Each builder has 12 pieces up at
  once: past that his oldest crumbles. Q, the middle mouse button, a
  gamepad's shoulder button or the touch screen's **Piece** button
  switches between wall and ladder. His secondary, the **hammer**,
  knocks down the first piece along the aim (anyone's, up to 24 px: the
  breaking sound `$9E` and a puff) and hits the other team in front of him
  for 6.
- **The barrel man**: the primary puts a barrel at the aim (up to 20 px),
  or picks up his team's barrel there; barrels stack and are solid (stood
  on, climbed by jumping, they stop arrows). He carries 3 (the HUD shows
  them) and gets them back at his tent, one every half second. His
  secondary throws a **lit keg** (the original's keg, parts `09A3`, its
  fuse sparking), as hard as the aim is long (a mouse pointer near him: a
  lob; a stick: as far as it goes); it falls, bounces, rolls to a stop and
  bursts after 1.5 s (`$9C`): 40 damage close by, less to 32 px, the other
  team thrown back, every piece within 28 px broken, embers (`0E75`) and
  puffs flying, the view shaking; every 4 s.
- **The ghost**: the local builder's (or barrel man's) next piece is drawn
  at the aim, faint green where it can go and red where not; while he
  builds it fills in.
- **The right stick**: held, it aims (the ghost follows); let go, he builds
  or puts there; a circle is the hammer, or the keg.
- **The touch screen**: the right stick's label follows the role, and the
  builder gets a **Piece** button.
- **Tests**: `kaw-hero play -z ACTOR/STEP:X,FEET` puts a hero somewhere (a
  test's set-up), and the end prints the pieces standing.
  `tests/regress.sh` builds a wall and a ladder against a ledge, climbs it
  onto the ledge, knocks the ladder down with the hammer and has a red
  knight's slashes break the wall; builds and hammers with the stick; puts,
  stacks and picks up barrels; and bursts a keg by a barrel and a red hero
  (the barrel breaks, he's hurt).

### Built so far (phase 5, third part: the mages and fire)

- **Casting**: a mage casts for 16 steps, standing, with his class's action
  animation (his arms up); the spell happens at the 8th. Spells go to the
  aimed point within 96 px of his middle (with the mouse: the pointer; a
  stick: as far as it's pushed; without an aim, 40 px ahead); a small ring
  shows the local mage where. The attack button is his **primary** (the
  white mage's heal, the dark mage's fireball); the second button casts
  the **power chosen**: Q, the middle mouse button, a gamepad's shoulder
  button or the touch screen's **Power** button chooses the next; keys
  1, 2, 3 cast each at once. Each power waits its own time; the HUD shows
  the primary's wait, the power chosen with its wait, and 1 2 3 (dim
  while waiting).
- **The white mage**: **heal**, 25 to his team within 48 px (himself, the
  king too), sparkles (parts `12DA`), every 1.5 s. **Blink** to the ground
  under the point, if his body fits there, a puff where he leaves and
  where he lands, 6 s. **Ward**: the ally nearest the point within 24 px
  (else himself) takes half damage for 5 s, tinted blue; 10 s. **Rally**:
  his team's heroes within 48 px deal half as much again for 5 s (blows,
  and the arrows, kegs and spells they start meanwhile), tinted gold; 15 s.
- **The dark mage**: the **fireball** (the original's shot and fire
  sprite, tile `11C`, 8 × 8; `$1C`) flies straight at 4 px a step: 18 to the
  one it hits, 8 to the others within 16 px, a shield turned to it stops
  it; every second. **Lightning**: the ground under the point sparkles for
  half a second, then a bolt strikes (`$08`): 45 to the other team in the
  column above it (10 px each side), the view shaking; 8 s. Its tiles are
  loaded only when the original casts it, so they aren't in the capture:
  the bolt is drawn as a jagged white line with a blue glow. **Ember
  cloud**: dark puffs 56 px over the ground there, dropping five embers
  (parts `0E75`) over 3 s, 8 each to whoever they fall on; 12 s. **Hex**:
  the enemy hero nearest the point within 24 px (none: no cast, no wait)
  is slowed to about half and can't act for 3 s, tinted purple; 10 s.
- **Fire**: the fireball, the blast, the lightning's strike and the embers
  set alight what burns: the map's wooden tiles (attribute `$0800`: level
  2's two ladders) and the builders' ladders and barrels. A tile burns
  for 1.5 s (the fire sprite flickering on it), sets its four neighbours
  alight at half that, then burns away (a piece goes; a map tile becomes
  air), so a whole ladder goes up in a few seconds and can't be climbed
  after. Burning tiles hurt no one (friendly fire is off; it would hurt
  both teams alike).
- **The right stick**: as the builder's: held, it aims; let go, the
  primary there; a circle, the power chosen.
- **Tests**: `kaw-hero play` takes keys 1 2 3 and prints the spells'
  effects (sparkle, blink, bolt, blast, hex), ward, rally and hex on the
  heroes it prints, and the fires burning at the end. `tests/regress.sh`
  has a red knight hit the white mage (he heals; warded, the next blow is
  halved), a rallied teammate hit harder, a blink; the dark mage's
  fireball, lightning, hex (the knight then runs slowly) and embers on a
  red knight; a fireball burning the ladder, which can't then be climbed
  (the same run without it climbs); and the stick casting.


### Changed after playing on a phone (December 2026)

- **The sticks stay put**: they rest in the bottom corners and a thumb
  that lands near one (within its size of its middle) takes it, pushed
  from its middle. A floating stick centred where the thumb lands made the
  slash's circle almost impossible: the thumb starts *on* its own circle,
  and seen from a point on a circle the rest of it spans only half a turn.
  A circle is now 234° of turning within 45 steps (0.75 s), was 270° in 36.
- **The buttons sit by the sticks**: Role and Piece / Power on the inner
  side of the right stick, Back above the left one (clear of it: it
  leaves the match). They were at the top corners, where a phone's browser
  can hide them.
- **The knight's lunge is wound up**: holding the secondary (the right
  button, K, the left trigger, or the right stick pulled and held) winds it
  up (`HERO_ACT_CHARGE`): he stands in his swing's first frame, walks at a
  third of his speed, and shakes, slowly at first and faster and faster
  (a side every 60 / (2t + 1) steps); after half a second
  (`HERO_CHARGE_STEPS`, 30) it's loaded: he shakes every step and glows
  red, pulsing. Let go then, he lunges along the aim; let go sooner,
  nothing (a short wait). The stick's pull starts winding after 10 steps
  (not the start of a slow circle). Tests: the role wheel's run holds K
  for 40 steps; the stick's run lets a short pull go (no lunge) and lunges
  after a long one; the web test holds its pull until he winds up.
- **The knight slashes with an arc, not a circle**: a circle was still not
  read on the phone. Now any arc slashes: the stick turned an eighth of a
  turn (45°) or more within half a second (30 steps), pushed at least a
  third of the way (40 of 127, looser than the 52 the other gestures
  need). The slash goes toward the middle of the arc, halfway between
  where it began and where it got to; going on round slashes again each
  eighth. An arc also wins over the lunge's wind-up: a thumb that rests a
  moment, then sweeps, slashes (the wind-up ends at once, with no lunge
  and no wait, even when loaded). Only letting go lunges. Tests: the
  stick's run slashes an arc from right to up-right (aimed between them)
  and a sweep from a loaded wind-up; the web test slashes a short arc and
  a sweep after resting on the stick.

### Built so far (phase 6: AI players)

`src/hero/hero_ai.c`. The heroes no human drives get inputs from the AI
(a match with `ai` set in its settings: the game always; `kaw-hero play`
only with `-A LEVEL`, so the earlier tests keep their opponents standing).
The simulation takes them as it takes a human's (`HeroSim.ai`); nothing in
it knows the difference. The AI keeps its own state and seeded random
numbers outside the simulation's hash: online play will carry its inputs
like a human's.

- **The movement graph.** A node is a place a body can stand: a map column
  and the surface its feet are on there (at most 8 a column; the first map
  has 304). A place counts when the body fits above it, it isn't deadly
  and a probe body put there stays standing. Each node's edges are found by
  moving a probe body with the simulation's own movement code
  (`hero_sim_probe`, the same `move_actor`): a column walked either way
  (running), stepping off an edge, 20 jumps (each way and straight up; held
  1, 5, 9 or 14 steps; steering all the way or only while rising), a ladder
  climbed up or down, a drop through a plank. A move that ends on another
  node is an edge, costed in steps (never under 6 steps a column, a jump 16
  more and a fall 4 more: no hopping along flat ground); the cheapest of
  each node's ways to each other node are kept, up to 28. Building the
  first map's graph probes about 144,000 steps of movement, 4 ms.
- **Changes.** Every 8 steps the AI compares the map with the one its
  graph was built from; where it changed (a wall or ladder built or
  knocked down, a barrel, a burnt tile) it builds those columns' nodes
  again, and the edges of every node within 24 columns (a long fall's
  drift), and every route is planned again.
- **Routes**: A* over the graph (the estimate: 6 steps a column, a body's
  best speed), followed edge by edge with the buttons the probe held.
  Walks and falls start at once; a jump waits until the body is where the
  probe was and running as fast (backing up for a run-up if it's past the
  spot or too slow); ladders and planks start from the column's middle.
  Landing somewhere else, or taking too long, plans again; stuck for 4 s,
  it jumps somewhere and thinks again.
- **What to go for** (looked at again every 6-56 steps, by difficulty):
  an enemy hero near (130 px; the archer and the dark mage 180), else the
  enemy king. The shield man and the builder defend: any enemy within
  220 px of our king, else they stand by him. The white mage keeps 30 px
  behind a teammate (the most hurt, else the one nearest the enemy).
  Raiders (the barrel man, the second knight) only fight what's in their
  way (40 px) and go for the king. Each role stands at its own distance
  from its target: melee in reach, the barrel man 60 px, the dark mage 80,
  the archer 110.
- **Fighting**, once the target has been in reach for half the reaction
  time: the knight slashes, and (Normal, Hard) winds up and lunges from
  40-64 px; the builder hammers; the shield man raises his shield when an
  enemy facing him swings, draws, winds up or casts, and bashes up close;
  the archer draws in full and aims so the arrow drops onto the target
  (the arrow's flight simulated for the aim), and fires volleys; the barrel
  man throws kegs as hard as lands them by the target (the keg's flight
  simulated); the white mage heals the most hurt teammate in reach, wards
  and rallies a teammate in a fight; the dark mage casts lightning, an
  ember cloud on a group, a hex on one close, else fireballs. Buttons the
  game reads on their press are let go a step between.
- **Building and breaking.** The builder walls our king in: two wall
  blocks, one on the other, on the first column 72 px or more out from the
  king toward the enemy where a block fits on the ground; he stands 22 px
  behind the place and aims at each block's middle (the aim's point is
  where a piece goes), giving up after 6 tries that wouldn't fit. When no
  route reaches a hero's goal (a piece in the way: the graph has no edge
  through it), he looks for the nearest piece ahead at body height
  (64 px): the knight walks up and slashes it, the builder hammers it, the
  barrel man backs off and throws kegs at it; the others wait for a route.
- **Hurt** (a third of his health or less, and no enemy within 30 px):
  he goes back to his white mage, if he has one.
- **Roles.** Dead, an AI hero picks the role he comes back as on the role
  wheel, as a player does (open, step, take: a press every other step):
  his own, unless his team already has as many of it as a team its size
  has by default; then the role it lacks most.
- **Difficulty** (the set-up screen's AI row): Easy, Normal, Hard set the
  reaction time (28, 14, 6 steps, plus up to as many again) and the aim
  error (up to 20°, 8°, 3°); Easy knights don't lunge.
- **Tools**: `kaw-hero route X,FEET X,FEET` prints the graph's size and a
  route; `play -A LEVEL` turns the AI on, `-p N` prints every hero and both
  kings every N steps, `-C ACTOR` puts the last view on him; `-W COL,ROW` puts a wall block
  there at the start, `-R ACTOR,ROLE` sets a hero's role.
- **Tests** (`tests/regress.sh`): routes across the map, up the walkway's
  ladder and onto a plank; one AI knight against an idle human beats him
  and his king; the same over a wall the human builds two blocks high (the
  graph built again); the same through a wall four blocks high, which he
  breaks; with three a side both builders put up their two blocks; a team
  that starts with three barrel men comes back as a knight, an archer and
  a builder; eight a side on Hard for 30 s give the same hash
  twice, with deaths and arrows. The web test checks the other team's
  first hero has left his tent.
- **Found**: AI against AI holds a front line in the valley for minutes:
  the losers of a fight come back at their tent 5 s later, by their king,
  and kings heal when left alone. A human tips it. Still to do in phase 6:
  the builder's ladder where a route is blocked (the base level has
  none: every place is reachable), more players on the web page.

## Rules

- **Teams.** Two teams of 1-8 players each. AI fills the empty places, and
  you can set how many players each team has.
- **The king** stands in front of his tent for the whole match. He has a
  lot of health (about 10 knight hits; to tune), fights back against
  enemies next to him, and slowly heals when no one has hit him for a
  while. Both kings' health is always shown at the top of the screen.
- **Winning.** The match ends when a king dies. A time limit is optional:
  when time runs out, the king with more health left wins.
- **Death.** Characters die from damage and deadly tiles (pits, water,
  spikes). Falls hurt only when very long (to tune).
- **Respawning** is unlimited, at your own tent, after a delay (5 seconds
  to start with; to tune). During the delay you can pick a new role.
  Changing role at other times means walking back to the tent.
- **Friendly fire** is off, so mages' areas and arrows only hurt enemies.

## Roles

Every role has a **primary** action (left click, right trigger, the
attack button), a **secondary** action (right click, left trigger) and, for
the mages, three extra powers. All numbers are starting points to tune by
playing.

| Role | Health | Primary | Secondary |
|---|---|---|---|
| **Knight** | high | **Slash**: a sword strike aimed in any direction. Hits everything in an arc in front of the aim (about 24 px, 90°). The swing animation plays as usual, with a slash arc drawn on top along the aim. Fast. | **Lunge**: a short dash along the aim ending in a stab. Can cross gaps, with a cooldown. |
| **Archer** | low | **Shoot**: hold to draw, release to fire along the aim. Draw time gives range and damage. Arrows arc under gravity, stick in walls for a while and are blocked by shields and barrels. | **Volley**: three arrows in a spread, with a long cooldown. |
| **Builder** | medium | **Build** the chosen piece at the aimed spot, within reach (about 4 tiles): a **wall block** (16 × 16, the level's own solid tiles) or a **ladder** section (the game's ladder, 16 × 24, climbable). Takes a moment to build. Each builder has a limit (12 pieces); past it, his oldest piece crumbles. Q, the middle mouse button, a shoulder button or the touch Piece button switches piece, and a ghost shows where it goes (as for the builders' ghosts now, `docs/MOUSE.md`). (Built.) | **Hammer** (built): knocks down a wall, ladder or barrel, enemy or own. A weak hit against characters. |
| **Barrel man** | medium | **Put down a barrel** at the aimed cell next to him: the builders' barrel tile, solid. Barrels stack, can be stood on and climbed, and block arrows. He carries up to **3**, shown in the HUD, and refills at his tent. (Built.) His primary also **picks up** his team's barrel at the aim. | A **lit keg** (built), the original's bomb, thrown along the aim. It bursts after a fuse, hurting characters and breaking walls, ladders and barrels. |
| **Shield man** | very high | **Shield up** (hold), facing the aimed side, with his own animation (built). It blocks every projectile and melee hit from that side. He can't walk while it's up, but teammates can stand behind him or jump on him. | **Shield bash** (built): pushes enemies in front of him back, a short stun with a cooldown. |
| **White mage** | low | **Heal** (built): teammates within 6 tiles regain health, with sparkles. | Powers (below, built). |
| **Dark mage** | low | **Fireball** (built): flies straight along the aim and bursts into a small explosion. | Powers (below, built). |

Builders and barrel men shape the map during the match: walls to protect
your king, ladders and barrel stairs to get over the enemy's walls. Knights
and builders break them down again, and the dark mage burns wooden ones
(fire burns tiles with the "burns" attribute, as in the original).

## Mage powers

The original's mages hit every unit on screen, so the new powers are aimed
or work in a small area, with cooldowns instead of limited stocks. Each
mage has a primary power (above) plus three powers on keys 1-3, the
second button casting the one chosen (built: a gamepad's shoulder button
and the touch screen's Power button choose; see phase 5's third part).
They use the game's existing sprites, except the lightning bolt.

**White mage (support):**

| Power | What it does | Sprites |
|---|---|---|
| **Blink** | Teleport to the aimed spot within reach (about 12 tiles), if there's room. A puff where you leave and where you arrive. Good for escaping, or for getting a builder's ladder spot. | puff (`$0404`, parts `16FA`) |
| **Ward** | The teammate under the aim (or yourself) takes half damage for 5 seconds. | the original's protection flashing |
| **Rally** | Teammates near you hit 50% harder for 5 seconds. | the original's strength flashing, sparkles |

**Dark mage (attack):**

| Power | What it does | Sprites |
|---|---|---|
| **Lightning** | The aimed spot within reach glows for half a second (sparks), then a bolt strikes it. Heavy damage in a narrow column, a long cooldown. A single target, unlike the original's thunder. | sparks, bolt (`0544`) |
| **Ember cloud** | A small cloud over the aimed spot drops five fire drops over 3 seconds on an area about 6 tiles wide. They burn wooden walls, ladders and barrels. A pocket version of the fire rain. | cloud (`00C4`), fire (`0744`) |
| **Hex** | The enemy under the aim is slowed and can't use actions for 3 seconds. | the original's flashing, darker |

**More ideas** to swap in if some powers don't play well:

- **Gust**: the cloud sprite rushing along the aim, pushing characters and
  arrows away.
- **Mirror**: a short-lived copy of the white mage, using his picture,
  that draws AI attention.
- **Quake**: shakes the screen and drops enemies off ladders.

## Movement

The simulation runs at 60 steps a second. Positions are fixed-point
integers (1/256 px), so the simulation gives the same results on every
platform, the web included.

| | Value (to tune) | For comparison |
|---|---|---|
| Run speed | 1.25 px a step (75 px/s) | the original walks at 17 px/s |
| Air control | 60% of ground acceleration | |
| Jump | 34 px held, 12 px tapped; coyote time and a jump buffer of 6 steps | |
| Gravity | 0.35 px a step², fall speed at most 6 px a step | |
| Ladders | climb at 2 px a step; jump off them | |
| Body | 8 × 20 px, feet at the bottom | |

Collisions use the map's tile attributes as the original does:

- solid tiles block, slopes are walked on;
- ladder tiles can be climbed;
- deadly tiles kill;
- the sideways-pushing tiles (cloud levels) push.

Planks are one-way platforms (ground alone in the tile attributes): jump
up through them, down + jump drops through.

**Animation.**

| When | Pose |
|---|---|
| Running | the walk cycle, sped up with the speed |
| In the air | the standing pose: a puff at take-off, a faint trail, a squash on landing |
| Climbing | the climbing pose |
| Hit | the hurt pose, briefly |
| Dying | the death animation |
| Attacking | the type's fighting or action animation |

## Controls

A SNES joypad can't aim freely, so hero mode needs a mouse, a modern
gamepad or a touch screen. The mode doesn't appear in faithful mode.

| | Mouse & keyboard | Gamepad (twin stick) | Touch |
|---|---|---|---|
| Move | A / D | left stick | left virtual stick |
| Jump | W or Space (W also climbs) | A (bottom button; stick up never jumps) | left stick up |
| Climb | W / S on a ladder | stick up / down | left stick up / down |
| Drop through a plank | S + jump | stick down + A | left stick down |
| Aim and attack | mouse pointer, left button or J | right stick gestures (below), or the right trigger / west button where you aim | right stick gestures |
| Secondary | right button, or K | right stick gestures, or the left trigger / east button | right stick gestures |
| Back to the set-up screen | Esc | Back | Back button |
| Powers / pieces | 1 2 3 cast; Q or the middle button chooses | shoulders choose | Power / Piece button chooses |
| Role wheel (at the tent, or while dead) | E | X (north button) | Role button |

**Right stick gestures** (gamepad and touch): for the knight, an arc (an
eighth of a turn or more, within half a second) slashes toward the arc's
middle; for the other roles a circle is their secondary; pulling the stick one way, holding it until the
knight glows red and letting go lunges the other way, like a slingshot (a
gold arrow shows the lunge while pulling).
The archer draws while the stick is pulled and shoots the other way on
release; his circle is the volley.

All the keys can be changed in the Keys menu (`docs/MENUS.md`).

The **role wheel** is a ring of the seven class icons, taken from the
tent's own picker, around your character. You choose by aiming with the
mouse, the stick or a finger. It shows how many of each role your team
already has.

**The screen.**

- The camera follows your character and uses widescreen and zoom, both
  already done.
- The HUD shows both kings' health at the top; your health, cooldowns,
  barrel count or chosen piece at the bottom; the respawn countdown; and
  the minimap (`info.c`) with team dots.
- Local split screen for 2-4 players is a later step (see questions).

## AI players

The original's pathfinding (`path.c`) can't be used, because it knows no
jumps. AI players use a new planner built from the same movement code the
characters use. That way the AI never plans a jump it can't make, and its
plans change when the physics are tuned.

- **The movement graph.**
  - Each place a character can stand (a run of floor cells) is a node.
  - Edges are walking, climbing a ladder, dropping off an edge, and
    **jumps**: each jump is simulated with the real physics (a few speeds
    and hold times) and kept if it lands on another node.
  - The graph is rebuilt locally when the map changes (a wall, ladder or
    barrel built or broken).
  - Routes are found with A* over the graph and followed by producing
    inputs, just as a human player would.
- **Behaviour per role**, on top of the routes:
  - attack the enemy king;
  - defend our king;
  - escort a teammate;
  - fight what is near.
  - Builders and barrel men add their own: a wall in front of our king,
    and a ladder or stairs where the route to the enemy king is blocked.
  - White mages follow and heal the most hurt teammate nearby; dark mages
    keep their distance and use powers on groups.
- **Difficulty** (Easy / Normal / Hard): reaction time, aim error and how
  well decisions are made.
- **No cheating.** AI players are only input streams, like humans, so the
  simulation treats them the same. They are deterministic, using the
  simulation's seeded random generator.

## Maps

- **The first map** is a flat field the width of a level (2048 px) in the
  Real World 2 style. Each team's tent and king sit about 160 px from
  either end. A few low platforms can be added to make jumping matter.
- **Built (phase 2)**: the map is made at the start from level 2's own
  tiles (`hero_map_build`): its flat ground at the right end repeats every
  6 columns (from column 240, row 44 down), and its tent is background
  tiles (columns 247-251, rows 36-43: the cone in palette 6, the pole, the
  flag in front). The right team gets that tent, the left team a mirrored
  copy (columns reversed, each tile flipped), 1944 px apart. Phase 3 adds
  the valley, the walkway and its ladders, and the planks (above). The right
  team's cone uses background palette 5, which level 2's map never uses,
  filled with palette 6's blues turned red. Each king stands 18 px out
  from his tent's middle, as on level 2.
- **Later maps** come from the level editor (`docs/EDITOR.md`), which gets
  a "Hero mode" setting: the two tents (team A, team B) and the base level
  for the look. The level file keeps only what the author made (rule 6).
  Any of the game's tilesets can be used, as long as the base level's
  graphics are loaded.

## Online, later

What we do from the start so online play can be added later without a
rewrite:

- **Inputs only.**
  - Each player, human or AI, is an input stream: buttons, movement and
    the aim angle (256 steps), each step.
  - The simulation depends only on those inputs and its own state: fixed
    point, a seeded random generator, no clock and no floats.
- **Small state.** The simulation's state is plain structs plus the changed
  map cells, so saving and restoring it is a copy. That is what **rollback
  netcode** needs: re-running a few steps when a remote input arrives late.
- **Replays.** A match is its starting settings plus the input streams. The
  same files serve as regression tests, like the recordings now.
- **Networking itself** comes later: WebRTC data channels for the web, UDP
  on desktop, and a small lobby/relay server. That server is the only part
  that needs hosting.

## Testing

- **Headless.** `kaw-headless` gets a hero-mode switch, input scripts for
  each player, and a per-step **hash of the simulation's state**. Running
  the same inputs twice, or natively versus web, must give the same hashes.
  Screenshots are checked by eye, then pinned by hash.
- **Recorded matches** (AI against AI with a fixed seed, and human inputs)
  go into `tests/regress.sh`.
- **The web build** gets a Playwright test: mode start, the role wheel,
  aiming with the mouse and with touch.
- **Faithful mode and the existing tests are untouched.** Verify mode and
  the faithful frames don't run hero mode. `tests/regress.sh` checks hero
  mode's graphics separately: the sheet's hash (line `hero` in
  `tests/regress_hashes.txt`) and level 2 against the game's frame.

## Build plan

Each phase ends with its tests and a commit; you play it at the end of
phases 3, 4 and 5.

1. **Assets and renderer.**
   - The capture of the base level, the sprite pages, the part lists.
   - A renderer for the level and sprites.
   - A tool that draws a sheet of every role's animations and the level.
2. **The mode's shell.**
   - Its own game: the start screen's choice, its set-up screen (team
     sizes, your tent, AI difficulty).
   - The flat map, both tents and kings, team palettes.
   - The front end showing the engine's frame.
   - Sound through our sound chip.
3. **Movement.** One human hero (the knight): run, jump, fall, ladders,
   the camera; mouse and keyboard, and gamepad.
4. **Combat and rules** (built).
   - Health, damage, death and respawn.
   - The kings, winning, the role wheel and the HUD.
   - The knight's slash and the archer.
5. **The other roles** (built). Builder, barrel man (with the keg), shield
   man, both mages and their powers. Burning tiles.
6. **AI** (first part built). The movement graph with jumps, behaviours,
   filling teams up to 8.
7. **Touch controls and the web.**
8. **Online** (later): rollback, networking, lobby. Local split screen can
   come before it, on the same input streams, if wanted.

Coop and 1v1 come after hero mode.


## Decisions on the open questions

Taken as defaults when building started; easy to change:

1. **The barrel man has the original's lit keg** as his secondary: thrown
   along the aim, it explodes and breaks walls, ladders and barrels. He
   picks barrels up by walking into them.
2. **Local multiplayer** isn't planned before online; the input streams
   make split screen possible whenever it's wanted.
3. **Roles are free choice** in each team, with an option in the setup
   screen to limit each role.
