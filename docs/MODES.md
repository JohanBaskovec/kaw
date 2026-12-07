# New game modes

**Status: design, for approval. Nothing is built yet.**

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

So **jumping needs no new art**: the falling pose is used in the air (also
going up), and the walk cycle, sped up, on the ground.

### Arrows

An arrow (template `0B44`, handler `0E:890B`) picks one of six pictures
from its velocity, mirrored for facing:

| Picture | When |
|---|---|
| `E0` | rising steeply |
| `E1` | rising |
| `E2` | level |
| `E3` | falling |
| `E4` | falling steeply |
| `E5` | straight down |

With the sprite's vertical flip as well, that covers every direction in
steps of about 22°. Archers in the original only shoot at three angles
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

After casting, the mage vanishes in a puff (parts `0E8B`) and reappears at
the tent. These sprites, plus the explosion, sparks, puffs and blood, are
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

## Architecture: our own simulation, the game's world and graphics

Two ways were considered:

| | A: hero units are game objects with new handlers | B (chosen): our own simulation drawn with the game's graphics |
|---|---|---|
| Limits | 84 objects, VRAM slots, 30 Hz steps | none of the original's |
| Physics, combat | patched into the original's (which knows no jumps or aims) | written for this mode, fast, 60 Hz |
| Determinism, online | the whole machine's state (~200 KB) per rollback | a few KB of plain structs plus the map's changed cells |
| AI | must work around the original's behaviour | uses the same physics as the players |
| Reuse | drawing, animation, effects, combat for free | drawing (part tables), animations, tiles, sounds, music; effects re-made from their pictures |

**B** fits what you asked for: very fast units, jumping, aiming in all
directions, 16 players plus kings and projectiles, AI and, later, online
play. It builds on things we already have. The level editor already runs a
level "frozen" (`docs/EDITOR.md`). The widescreen layer already draws
sprites from part tables (`00:93B3` / `00:BE66`). Custom levels and
`floor` already write the map.

### How the pieces fit

- **The scene.** Hero mode loads a base level through the game, as custom
  levels do. Level 2 is the first base: its tileset, palettes, background,
  tent and music. Then the game's object update is frozen, as in the
  editor. The game's loop keeps running for the screen and the music, but
  no original unit acts.
- **The simulation** (`src/game/hero.c`, new) owns everything that plays:
  heroes, kings, projectiles, structures and effects. It advances one 60 Hz
  step at a time from the players' inputs (rule 3) and is single-threaded
  (rule 4).
- **The map.**
  - The simulation keeps its own copy of the map's cells and attributes for
    collisions.
  - When it changes a cell (a wall built, a ladder, a barrel, a burnt
    tile), it writes the tile into the game's map in WRAM so it gets drawn.
    The widescreen and zoom picture draws straight from that map. The
    256-pixel path picks it up as the camera scrolls, which we push to the
    screen at once.
- **Sprites.**
  - Each entity is drawn through the game's part tables: position, part
    list, animation frame, facing and palette.
  - The **sprite bank** is new. At mode start, the graphics of all seven
    classes and the king are read from the user's ROM, the same data the
    game uploads per slot, into a host-side bank. The renderer gets this
    bank as a second sprite-graphics source, so every role is on screen at
    once, with no 128-sprite or 32-per-line limit in this mode. Nothing of
    this is saved or committed (rule 1).
  - To check while building: whether those graphics are stored raw in the
    ROM (the upload looks like a DMA straight from it) or compressed (we
    have the decompressor in `lz.c`).
- **Team colours.** Team A uses the player's palette. Team B uses the same
  palette with its hue shifted, computed at run time (blue against red, for
  example), and the second king the same. This is a palette swap, not new
  art.
- **Sound and music.** The level's music keeps playing. Hits, arrows,
  spells and deaths trigger the game's own sound effects through its sound
  driver (the exact call is still to check).
- **The overlays** are drawn by the front end, as blood and health bars
  are now: the slash arcs, aim lines, the role wheel and the HUD.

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
| **Builder** | medium | **Build** the chosen piece at the aimed spot, within reach (about 4 tiles): a **wall block** (16 × 16, the level's own solid tiles) or a **ladder** section (the game's ladder, 16 × 24, climbable). Takes a moment to build. Each builder has a limit (about 12 pieces); past it, his oldest piece crumbles. The mouse wheel or a shoulder button switches piece, and a ghost shows where it goes (as for the builders' ghosts now, `docs/MOUSE.md`). | **Hammer**: knocks down a wall or ladder, enemy or own, fastest of all roles. A weak hit against characters. |
| **Barrel man** | medium | **Put down a barrel** at the aimed cell next to him: the builders' barrel tile, solid. Barrels stack, can be stood on and climbed, and block arrows. He carries up to **3**, shown in the HUD, and refills at his tent. | **Pick up** a barrel next to him. Option (see questions): a **lit keg**, the original's bomb, thrown along the aim. It explodes after a fuse, hurting characters and breaking walls, ladders and barrels. |
| **Shield man** | very high | **Shield up** (hold), facing the aimed side, with his own animation. It blocks every projectile and melee hit from that side. He can't walk while it's up, but teammates can stand behind him or jump on him. | **Shield bash**: pushes enemies in front of him back, a short stun with a cooldown. |
| **White mage** | low | **Heal**: teammates within about 6 tiles regain health, with sparkles. | Powers (below). |
| **Dark mage** | low | **Fireball**: flies straight along the aim and bursts into a small explosion. | Powers (below). |

Builders and barrel men shape the map during the match: walls to protect
your king, ladders and barrel stairs to get over the enemy's walls. Knights
and builders break them down again, and the dark mage burns wooden ones
(fire burns tiles with the "burns" attribute, as in the original).

## Mage powers

The original's mages hit every unit on screen, so the new powers are aimed
or work in a small area, with cooldowns instead of limited stocks. Each
mage has a primary power (above) plus three powers on keys 1-3 (gamepad:
shoulder buttons and Y; touch: three buttons). All of them use the game's
existing sprites.

**White mage (support):**

| Power | What it does | Sprites |
|---|---|---|
| **Blink** | Teleport to the aimed spot within reach (about 12 tiles), if there's room. A puff where you leave and where you arrive. Good for escaping, or for getting a builder's ladder spot. | puff (`0E8B`) |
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
| Run speed | 2.5 px a step (150 px/s) | the original walks at 17 px/s |
| Air control | about 70% of ground acceleration | |
| Jump | about 4 tiles high (32 px); holding the button longer goes higher | |
| Gravity | 0.35 px a step², fall speed at most 6 px a step | |
| Ladders | climb at 2 px a step; jump off them | |
| Body | about 10 × 22 px, feet at the bottom | |

Collisions use the map's tile attributes as the original does:

- solid tiles block, slopes are walked on;
- ladder tiles can be climbed;
- deadly tiles kill;
- the sideways-pushing tiles (cloud levels) push.

There are no one-way platforms at first.

**Animation.**

| When | Pose |
|---|---|
| Running | the walk cycle, sped up with the speed |
| In the air | the falling pose |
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
| Jump | W or Space | A (bottom button) | jump button |
| Climb | W / S on a ladder | stick up / down | stick up / down |
| Aim | mouse pointer | right stick | right virtual stick (drag) |
| Primary | left button | right trigger | release the right stick |
| Secondary | right button | left trigger | button |
| Powers / pieces | 1 2 3, mouse wheel | shoulders, Y | buttons |
| Role wheel (at the tent, or while dead) | E | X | tent button |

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
  the frame hashes don't run hero mode.

## Build plan

Each phase ends with its tests and a commit; you play it at the end of
phases 2, 3 and 4.

1. **Scene and drawing.**
   - The mode's menu entry and setup screen (team sizes, AI difficulty).
   - Load the base level and freeze it.
   - The flat map, both tents and kings.
   - The sprite bank and team palettes.
   - The test: every role of both teams standing, in their animations.
2. **Movement.** One human hero (the knight): run, jump, fall, ladders,
   the camera; mouse and keyboard, and gamepad.
3. **Combat and rules.**
   - Health, damage, death and respawn.
   - The kings, winning, the role wheel and the HUD.
   - The knight's slash and the archer.
4. **The other roles.** Builder, barrel man, shield man, both mages and
   their powers. Burning tiles.
5. **AI.** The movement graph with jumps, behaviours, filling teams up to
   8.
6. **Touch controls and the web.** Then local split screen if wanted.
7. **Online** (later): rollback, networking, lobby.

Coop and 1v1 come after hero mode. They reuse the team palettes, the
sprite bank and the input streams.

## Questions

1. **Barrel man's keg bomb**: should he also have the original's lit keg,
   thrown and exploding, breaking walls? I'd say yes, as his secondary,
   with picking barrels up done by walking into them instead.
2. **Local multiplayer**: do you want several people on one computer
   (split screen, one gamepad each) before online, or you plus AI until
   online play?
3. **Role limits**: any limit per team (for example at most 2 mages of
   each kind), or free choice?
