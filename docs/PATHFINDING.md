# Pathfinding for the mouse & keyboard controls (design)

Status (December 2026): **steps 1-3 done**: the planner (`src/game/path.c`)
and the route executor (orders in `src/game/rts.c`) are in, with tests
(`tests/regress.sh`, `pf_*`). Step 4 (changes while walking beyond
re-planning: waiting for trapdoors, fires) and step 5 (trap objects) are not.
Goal, as asked: a right click sends a troop to the point by the shortest
path; it avoids traps and never takes a fatal fall; it refuses to move when
the point can't be reached; it does move when only enemies are in the way;
it crosses bridges while they're there and refuses once they're gone.

The facts below come from the translated code, disassembly, WRAM dumps of
all levels and sandbox runs (`docs/SANDBOX.md`). "Tested" = measured in the
game; "code" = read from the code only; "unverified" = a guess.

## 1. How a unit moves (what the planner must model)

**Timing.** Objects update 30 times a second (the gameplay loop waits for
two VBlanks per step). Walking: 0.57 px per step (tested). Climbing: 1 px per
step (code).

**Where a unit stands.** Position X, Y is the body's top-left. Foot column
F = (X+4)/8, body rows R = Y/8 and R+1, feet at Y+16 on row R+2 (code,
tested). Only rows R+1 and R+2 are checked while walking: the upper half of
the body is never tested against walls.

**Tile attributes** (a word per tile number at `7E:E100`; the map is
256 x 64 tiles of 8 px at `7E:2000`):

| Bits | Meaning for a walker | Evidence |
|---|---|---|
| `$0105` (any) | ground under the feet | code, tested |
| `$0002` | wall at lower-body height (the unit turns round), not ground | code, tested |
| `$4005` at lower-body height | a step up of 8 px (taken in one step) | code |
| `$0004` + bits 3-5 | slope; bits 3-5 pick one of 8 height profiles (tables at `7E:F100`, `7E:F180` when the tile is flipped); 45°, 1:2 and 1:4 ramps | code, tested on a 1:4 ramp |
| `$0040` / `$0080` | ladder, left / right column (ladders are 2 tiles wide); `$0041`/`$0081` = floor with a ladder hole | code, all levels |
| `$0100` | **deadly**: pits, water, lava, spikes, cloud bottoms. It counts as ground, but standing on it (foot column or the one left of it) kills at once; at lower-body height it takes 2 health per step | code, tested |
| `$0800` / `$1000` | burns / has a burnt version (`7E:E900` per tile) | code |
| `$2000` | blocks knock-back | code |
| `$4000` | pushes a standing unit sideways ~0.3 px per step (cloud levels) | code |

**Walls and edges.** A walker turns round at a `$0002` tile ahead at
lower-body height. It never stops at a cliff edge: it walks off and falls
(code). So a path executor must stop it itself.

**Falls.** Gravity adds 0.25 px per step to the fall speed. At speed 5
(after 20 steps, about 48 px) the unit is marked doomed, and landing then
kills it (`0E:9D32`). Landing after 3-5 tiles costs a short hurt pause.
Measured with the soldier and the king: **47 px always survives, 48 px
depends on the unit's sub-pixel height, 49 px and more always kills.** For
tile ledges: drops of up to 5 tiles are safe, **6 or more count as fatal**.
Walking off a ledge keeps horizontal speed for about 12 steps (~7 px), then
the fall is straight down (code). The map has no bottom limit for walkers
(treat the bottom row as fatal).

**Ladders.** A walking unit grabs a ladder when it has an up or down intent
(`$0E` bit 14 / 15, given by `04:C005` / `04:C017`) and its X/8 is the
ladder's left column. Going up needs ladder tiles at both body rows; going
down needs one under the feet. It then climbs to the end and steps off; the
intent is cleared (code, tested: down from the surface to the walkway in
level 1, and back up). It can't stop half-way; a ladder through a floor is
climbed past it.

**Followers.** A troop's other units follow the one ahead (`$08`), walking
towards it and setting up / down intents when it's more than 18 px above or
below (`0E:A3B6`, code). Tested: a troop of five followed its leader down
level 1's ladder to the walkway, one after the other.

**Turning (a bug in the first orders).** The walk commands (`04:C055` /
`04:C09E`) only *start* a turn when the unit walks the other way: it stays
halted ("turning", `$0E` bit 1) until the command comes again, which then
completes the turn and sets it walking. The joypad repeats it while the
direction is held; a single order didn't, so a unit walking away from the
point just stopped. Tested: the order given twice walks it round.

**Measured in step 1** (sandbox, level 1): walking off a ledge, the unit
keeps 3 px of horizontal motion and lands in the first column past the edge
(a 4-tile drop: the hurt pause, then it walks on); the 45° slope between
level 1's upper and lower ground is walked down and up smoothly (slope tiles
`$0004` on the diagonal, `$0001` under them, walls inside).

## 2. What changes the map while playing

- **Burnable bridges** (level 1's drawbridge: tiles `$164`/`$165`, attribute
  `$1801`): solid until a fire on them burns out, then they become their
  burnt version, which for bridges is a gap (code). Fire comes from fire
  objects (kind `$0A`), e.g. a cannon's flaming shot. A tile on fire has bit
  13 set in the map copy at `7F:670B`.
- **There are no lever-operated drawbridges** (code: the only player-made map
  change, `04:D60A`, swaps tiles that don't affect walking).
- **Trapdoors** (kind 3 objects): a 2 x 2 floor that opens and closes on a
  timer (`OBJ_GOAL_Y` frames open, `OBJ_GOAL_X` closed).
- **Cloud levels:** rows that become solid cloud for a while (temporary
  platforms), columns that become deadly bolts (`$0108`) for a while.
- **Built ladders** (burnable; they revert when burnt), and the player's
  tent built at level start.
- The attribute table itself never changes during play. **The live map plus
  the attribute table is the exact walkability now.** The future comes from
  the trapdoors' timers and the fires.

**Trap objects** (harm on contact; collision pair table `7E:FB68`): crushers
(kind `$14`, kill), rolling boulders (`$1F`, 10 health while moving),
falling objects (`$20`) and shots (kind 2), track riders (kind 5), fire
(`$0A`, 2 health per hit), cannons (`$11`, fire when touched).

## 3. The planner

A graph over **standing places**, rebuilt from the live map when needed
(256 x 64 = 16 384 cells: an A* search costs well under a millisecond).

- **Node** = (column, ground row): the tile has `$0105` and not `$0100`, the
  tile left of it isn't `$0100`, and the two body tiles above have no `$0002`
  and no `$0100`.
- **Walk** to the next column on the same row, or one row up / down when the
  step or slope allows it (a step up needs `$4005` at lower-body height and
  ground under it). Blocked by `$0002` at lower-body height.
- **Ladder** edges between the floor at its top (the tile with the hole) and
  the first floor at its bottom, in the ladder's left column. Intermediate
  floors the ladder passes through are not stops.
- **Drop** edges off a ledge to the first ground below, about one column
  further, **only when the drop is at most 5 tiles** and doesn't land on `$0100`.
- **Costs** in game steps: walking 1/0.57 per px, climbing 1 per px, a drop
  its fall time, plus the hurt pause for 3-5 tile drops. A* with a distance
  heuristic.
- **Not obstacles:** enemies and other units (the unit walks on and fights
  when it meets them, as the game does).
- **Hazards excluded or penalised:** tiles on fire now; cells a crusher or
  boulder can reach (their track is known from the object) as a high cost
  rather than forbidden, so a path still exists if it's the only way
  (unverified how far to go; first version: tiles only).

**The clicked point.** It's snapped to the standing place below it (the
first ground under the point, a few tiles at most) or the nearest within a
small radius. No standing place there, or **no path: the order is refused**:
no command is given, and a red cross shows briefly where it was clicked.

## 4. Carrying out a path

The path becomes a list of moves, each given with the game's own commands
(the ones a right click uses today):

| Move | Command | Done when |
|---|---|---|
| walk to x | walk left / right (`04:BFD9` / `BFDD`) | the unit's middle reaches x (then the next move, or halt at the end) |
| climb up / down | walk towards the ladder with the up / down intent (`04:C005` / `C017`); the game grabs it in its left column | the unit is back on its walking handler at the other end |
| drop | walk off the ledge | landed (and the hurt pause over) |

Each step the executor checks the unit against the path: on the expected
node or between two consecutive ones. Off the path (pushed by a fight,
knocked back), or a cell ahead no longer walkable: **halt, then plan again**
from where it is. If the new plan fails, it stays halted and the order shows
as refused. A trapdoor or temporary platform that's open now but will close
could be waited for (its timer is known); first version: re-plan, and wait
in place while the only way is closed for a few seconds.

Fighting: when the unit stops because it's in a fight, the "stuck" timeout
must not cancel the order; it goes on when the fight is over.

The path is drawn as the dotted line already used for orders, following the
route (ladders and drops included). A refused order: a red cross.

## 5. Plan of work

1. **Measure what's still unverified with the sandbox** (done: followers on
   ladders, landing column, slopes; the `$0100` left-column rule is taken
   from the code).
2. **Planner** (`src/game/path.c`, pure C reading the map and attributes, no
   game state written) and its sandbox command (`path:OBJ:X:Y` prints the
   route), with tests on fixed situations: level 1's ladder to the
   walkway, a ledge too high (goes round or refuses), water / pits, a point
   inside rock (refused).
3. **Executor** in `rts.c` (orders get a route), the drawing of the route, the
   refusal cross; tests that run the troop to the point through ladders and
   drops and check it arrives alive.
4. **Changes while walking:** a burning bridge (the sandbox can set a tile on
   fire or burn it), trapdoors, cloud platforms; tests for each.
5. Trap objects as costs; tuning on real levels (your feedback).

Steps 1-3 are the core; 4-5 can follow separately. Faithful mode is
untouched (this is only in the mouse & keyboard layer).

## 5b. What's implemented (steps 2-3)

- **Planner** (`kaw_path_find`): A* over standing places with the moves and
  costs of section 3; a clicked point snaps to the first standing place at or
  below it through open space (a click inside rock finds nothing), or in the
  2 columns next to it. `kaw_path_still_valid` re-checks a route against the
  live map.
- **Executor** (`order_exec` in `rts.c`), each game step: follows the unit
  along its route; walks with the game's walk commands, given twice when the
  unit must turn (the turn bug above); sets the up / down intent only within
  a column of the ladder (so it doesn't take another one on the way) and
  clears it otherwise; waits while climbing or falling; halts the unit with
  its middle on the point. Off the route (or no longer standing on it) it
  plans again; every 10 steps it re-checks the rest of the route and, if the
  map changed, halts and plans again; not moving for 3 s it plans again
  unless an enemy soldier is next to it (a fight). More than 4 re-plans, or
  none possible: halted, and the red cross.
- (With mouse & keyboard and touch, the ram is placed with a ghost,
  `src/game/build.c`: the troop walks to a place before the door with no
  action, then gets the action and the head walks straight at the door,
  with the game's own walk and no route; which side, and when it works, in
  `docs/MOUSE.md`. The barrels are chosen with a drag, cell by cell (`docs/MOUSE.md`):
  the troop drops exactly those at the edge and halts; routes after that
  just use the barrels in the map.)
- **Builders with their barrels action** (the troop's class `7E:0721[g]` = 1,
  its chosen action `7E:0719[g]` = 4, g = the unit's `$20` low byte; both
  tested) may cross a hole: a floor gap with deadly tiles as the first ground
  below it (`kaw_path_hole`) is a way for them (a `fill` move, cost 74 a
  column). In the game the first builder to reach each column fills it with
  a barrel (the tile becomes ground); that builder then leaves the troop (its
  `$08` = `$8000`, `$0E` bit 7: it walks off and is removed) and the order
  goes on with the troop's new head (the builder that followed the one that
  left, or one whose target has left: the game makes it head, `$08` = 0, a
  frame or so later; the others follow it, so the order must drive it), else
  the nearest builder left. The troop's size isn't checked for holes: if it
  runs out of builders on the way, the order just ends.
- **Barrels down a deadly drop** (tested; Cloud World 1's left dome, the
  Training ground with `floor`): the same action stacks barrels. At an edge
  the head drops a barrel into the column ahead whenever that column is empty
  at body and ground height (`0D:F964` > `0B:EF66`, at `X & 3 = 1`) and
  leaves the troop; the barrel (kind 5, handler `0E:E019`) falls to the first
  ground (`& $010F`, deadly included) and becomes a solid barrel tile on the
  cell above (dp `$33`; not on a cell with the priority bit `$2000`), so the
  builders that come after stack them one column wide. A drop of h rows that
  kills (more than 5, or onto deadly ground) is a way for the troop when
  h - 5 barrels (1 onto deadly ground) make it safe, and the troop has that
  many builders plus one to go down (`kaw_path_stack`; flags
  `KAW_PATH_BARRELS(n)`: n = the troop's size less one): a `stack` move to
  the stack's top, cost 60 a barrel. The dome's drop is 7 rows: 2 barrels
  (the least: where the troop goes after is the route's business; at the
  dome, units that walk off the 2-barrel stack to the right are shut in
  under the middle floor, so the route to anywhere else leaves it to the
  left, but followers can stray. The player's way is 4 barrels, up to the
  middle floor, chosen with the barrels' drag).
  The executor counts the barrels landed and still falling in that column;
  once the stack will be high enough it ends the action (`7E:0719[g]` = 0),
  so no more builders are spent and the rest walk off onto the stack.
  Falling units keep their walking speed and followers catch up faster, so
  from the edge they'd drift past a one-column stack: for 15 s after, a unit
  of the troop falling in the column past the stack, above its top, is kept
  over the stack (`stack_guard_step`). The order's flags stay on until it
  ends (the last barrels are still falling when the action ends, and the
  route checks would find the drop deadly until they land).
- **Snake pipes** (Cloud World, levels `$0B`-`$15`; tested on Cloud World 1):
  a pipe's mouth is two cells whose tiles (`& $3FF`) are `$294` / `$295`
  with attribute `$0200`, at the height of a unit's body. A unit walking
  into it (`0E:A5DE`, the cell at its `(X >> 3, Y >> 3)`, entered at
  `X & 7 = 0` walking right, 7 walking left) gathers (`0E:A703`) and rides
  (handler `0E:A786`): 4 pixels a frame, turning at aligned cells by the
  corner tiles `$2B8`, `$2BD`, `$304`, `$307` (`0E:A82E`, turn table
  `0E:A889`), until an exit tile (`0E:A7A0`: `& $43FF` = `$4296` / `$4295`
  out facing left, `$0295` / `$0296` facing right), where it comes out
  walking (handler `0E:A1F0`). The planner simulates the ride exactly
  (`pipe_ride`) and a walk into a mouth is a `pipe` move to where it comes
  out (or the ground below it, within a safe drop), cost 80 plus 4 a cell; a
  walk never goes past a mouth (it would go in). The executor walks the unit
  in the way whose ride comes out at the next place, and waits while it's in
  the pipe. Units come out walking (the game clears their halt) and would
  walk on, into a pit or past the point: the player's units are halted as
  they come out (`pipe_exit_step`, enhanced mode), and an order walks its
  unit on from there. The sandbox's `pipes` lists every mouth's ride.
- **Builders with their door action** (class 1, action `7E:0719[g]` = 3, two
  builders at least; tested) may go through doors. A door is map tiles: the
  bottom cell of a wall column whose attribute has both bits `$2008` (`$380A`
  in the Real World's castles; the sandbox's `doors` lists them; level 1 has
  7, Goblin Underworld's levels 3, 4, 2 and 2 door columns (`-l 5` to `8`,
  rammed from both sides where it works, `docs/MOUSE.md`); Cloud World
  none). It's at lower-body height, so
  it's a wall to everyone else. For them it's a way (a `door` move, cost 314).
  The game does the rest: while action 3 is chosen, `0E:9332` runs the
  action (`0E:DC96` > `0D:F8F7`) each step; when the troop's head is at
  `X & 7 = 1` with a door in the next column ahead at lower-body height
  (`0B:EE03`, via `0E:E213`: facing left that's x 401 for the door at x 384;
  facing right the column 4 ahead of the test's point, which comes to x 553
  for the door at x 568: 2 columns before it either way), nothing else around it (`0B:ED44`), and
  two builders or more not leaving (`0E:E16B`), the troop's action becomes
  `$80`, the head halts and waits (`DC9B`, up to `$120` steps) for the troop
  to gather, the others line up behind it carrying the ram (`DD7D`), and the
  head knocks (`DE40`, every 16 frames, `$1E` times) until `0E:DECE` turns the
  door's cells into an open doorway. Then the troop goes home (`0E:DEA0` calls
  the first action, `D4E4`): the ram is used up, as in the original. The
  order waits while the action is `$80`, and ends when the troop leaves. If
  the troop doesn't gather in time, `0E:DCDA` clears the action, and the
  order plans again without doors (refused, the red cross).
- **Trapdoor bridges** (tested; Training 1's first puzzle): trapdoors are
  kind 3 objects, a 2 x 2 cell floor at the object's position (map pixels:
  x 1840 is column 230), that open and close on their timers; open, the live
  map has no ground there. Training 1 has three side by side left of the
  tent (x 1840-1887, row 52, over a deadly pit): they open one after another
  from the tent's side, stay open, close one after another in the same
  order, stay closed about 10 s, and open again. The planner counts a
  trapdoor's cells as ground even while it's open (`kaw_path_trap_open` says
  which are open now), so an order across an open bridge is accepted. The
  executor walks as far as it safely can, and when the next place on the
  route is an open trapdoor it halts there and waits (not counted as stuck),
  walking on as soon as it closes: start moving while the bridge forms and
  the troop crosses right behind it. A trapdoor that opens under a unit
  still drops it (the planner doesn't time the openings).
  Only kind 3 objects with the blinking floor's handler (`0E:9211`) are
  trapdoors: sheep, catapults and other kind 3 objects aren't (they used to
  be taken for closed-then-open floors, walls on the map; Real World 4's
  sheep blocked every order; tested, `pf_sheep`).
- **Moving hooks** (Cavern 1; tested, `pf_hook`): the hooks that carry units
  across the cavern are kind 5 objects walking a grid (handler `0E:BA31`); a
  unit on one has handler `0E:BA38` and isn't on the map's ground, so it
  used to have no start node and every order was refused. Now a unit off
  the ground (and not falling or climbing) plans from where it is, its own
  place counted as ground (`kaw_path_set_free_start`); the first step lets
  go: on a hook the up / down intent (`$0E` bits 14 / 15, which `BA38`
  checks) drops the unit, which falls (it must land within the safe drop)
  and follows the rest of the route. Riding the hook to somewhere else
  isn't planned: jump off where it is.
- **New troops** (tested, Training 1): once the troop's head is out of the
  tent (its handler leaves `0E:E38A`), it gets a quiet order (no red cross)
  to the first free place left of the tent's door, not on a trapdoor, and
  stops there; the troop gathers on it. Three troops in a row stop 24
  pixels apart. Any order replaces it.
- **Units leaving their troop** (target `$08` with bit 15 set, `$0E` bit 7;
  tested): sent back to the tent (every troop's first action: `$08` = `$FFFF`;
  the game walks it home and it can't be cancelled, as in the original), or a
  builder that filled a hole (`$08` = `$8000`). Their order ends at once (no
  red cross) and they take no new one. While leaving, the game ignores the
  walk commands anyway.
- **Troops sent home** (first box of every troop, `0E:D4E4`; `src/game/home.c`):
  the original marks only the leader (`$08` = `$FFFF`, `$0E` bit 7) and the
  rest follow; each unit then walks straight at the tent's spot (`$E6`/`$E8`;
  ladder intents by height, no route), and leaves there or the moment it is
  off the camera's screen (`0E:A549`, via `0E:A563` and the leave routine
  `0E:8D67`, which also frees the troop's slot when the last one goes).
  In a castle with floors that doesn't find its way: they circle, still in
  the bar, until they happen to be off screen. Now (enhanced mode only) the
  whole troop is released at once, as the last leaving does it: its places
  in the list (`07:39`), count (`07:29`) and class (`07:21`) go, the slot is
  put on the freed list (`7F:645D` / `645F`, `7F:65E3` + `$41`), each unit
  returns to the tent's count (`7F:FF0D`, `0D:EF4B` redraws a counter that
  was 0), and the leader becomes the nearest unit or the king (`04:D255`).
  The units go on as *ghosts*: the position byte of their `$20` is `$FF` (the
  group byte kept for their stats), no target, no troop. `kaw_unit_leave`
  ignores ghosts (their death would otherwise clear a place in whatever
  troop has that slot now). They can't be selected (not in the list) and
  walk to the tent's door (where the king comes out) by the planner's route;
  on arrival they're freed; with no way home, or stuck (3 s without moving 4
  times, as for orders), or after 2 minutes, they're freed too, like the
  original's units that wandered off screen. Units still coming out of the
  tent (handler `0E:E38A`, which makes a unit with no target the leader as
  it comes out) are put out at once, without that; and a ghost is never left
  the leader (the king is then, as `04:D255` does with no unit left).
  Faithful mode keeps the original action.
- **A builder working a catapult** (his secondary handler `0E:D6C7`, the
  catapult object `0E:D80D` targeting him) takes no route: the original's
  "move" there only changes the angle, and he never walks. The right click
  aims instead (`docs/MOUSE.md`) and drops any order he had.
- **Archers attacking** stop: their attack ends the troop's orders, and it
  goes on (volley after volley) until a move order (`docs/MOUSE.md`). Orders,
  ghosts and held attacks are forgotten when a level loads (`0D:E407`, a
  retry too).
- **Drawing:** the route from the unit's feet through its turns, ladders and
  drops, the ring at the end only; a refused order: a red cross for 1.5 s.
- **Tests** (level 1, sandbox orders = right clicks): down the ladder to the
  walkway; over the stone arch, not into the water under it; a click on the
  water and inside rock refused; a 4-tile drop taken, a 7-tile drop refused;
  a soldier walking away from the point turns round; the king fights an enemy
  soldier in his way and goes on; builders with barrels fill the 2-tile hole
  at x 1144 and the other three cross to the point, without barrels the same
  order is refused; five builders with barrels at the top of Cloud World 1's
  left dome stack 2 barrels down its 7-row drop and the other three reach
  the point (ordered, and placed with the ghost); the king ordered through
  a snake pipe comes out at x 1056 and walks to the point, and walking into
  it on his own he's halted where it lets him out; builders right of the castle door at x 384 ordered past
  it: refused without their door action, with it the ram breaks the door and
  they go home.

## 6. Open questions

- Whether 6-tile drops should stay forbidden for all unit types (no type is
  exempt in the code; some objects are).
- How far to avoid moving trap objects (cost vs refusal).
- Whether builders fill other holes too (a hole wider than the troop, a
  one-column gap over a fatal drop with ground on both sides): holes over
  deadly tiles and barrels stacked down a drop past an edge are tested and
  planned for.
- How the other actions mix with routes. Builders with their tent action
  build when 4 or more of them meet a tent pole (the action itself sends
  them nowhere; `docs/SANDBOX.md`, Tent poles). Tested with a route over a
  pole: the game wins, they stop on it and build, and the order ends when
  they've gone into the tent (its route stays drawn meanwhile). With 3 they
  walk past and the route goes on. The pipes of the level's table (`0E:A8EE`:
  a unit going up or down at a mouth comes out at the other end) are untested. With mouse & keyboard and touch, the catapult, tent and
  ladder are placed with a ghost instead (`src/game/build.c`, `docs/MOUSE.md`):
  the head gets an order to the place and the action is set only once it's
  there, so nothing is built on the way.
