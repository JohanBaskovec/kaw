# Mouse

King Arthur's World supports the **SNES Mouse** (it plugs into port 1, in
place of the joypad). This port supports it the way the console did, and
with widescreen or zoom the pointer goes anywhere in the window (below).
It also adds a third input, **mouse & keyboard**, which plays like a
strategy game on a computer: no pointer capture, click a unit to select it,
right click to send it somewhere (see below).

## Using it

- Desktop: **F2** plugs the SNES Mouse in (and the joypad out) and captures
  the computer's pointer; the left and right buttons are the mouse's two
  buttons. **Esc** releases the pointer (the SNES Mouse stays plugged in;
  click the game to capture it again); **F2** again plugs the joypad back.
  `KAW_MOUSE=1` starts with the mouse plugged in, `KAW_MOUSE_SPEED=<factor>`
  makes it faster or slower.
- Web: the **SNES Mouse** toolbar toggle (or F2; remembered; not shown on
  touch devices), before or during the game. Click the game to capture the
  pointer; Esc releases it, and the next click captures it again. The page
  does the capturing itself: a click on the game asks for pointer lock
  inside that click (browsers only grant it there), and while it holds the
  lock it sends the motion (`movementX` / `movementY`) and buttons to the
  game (`kaw_web_mouse_input`). SDL's relative mouse mode isn't used on the
  web: it can be on without the browser's lock (asked for from the toolbar,
  outside the game), and SDL then drops the motion. A mouse chosen before
  the game starts is noted and plugged in when it starts. The page keeps
  the buttons held from the presses and releases themselves (`e.button`),
  not from each motion's `e.buttons`: under pointer lock headless Chromium
  (and maybe other browsers) reports no buttons in `mousemove` while one is
  held, so every motion released the right button and the game's
  right-button scrolling never started (fixed December 2026,
  `tests/web/faithful_mouse.cjs`).
- `kaw-headless -m` plugs it in from the start, `-M FRAME` at a given frame;
  `-i` letters then mean A = left button, B = right button, U/D/L/R = move 2
  counts a frame.

You can switch at any time, even in the middle of a level: the game checks
for the mouse every frame, as on the console. With it, the game shows its
own pointer (a hand in the menus, an arrow in the levels) and works by
pointing and clicking. Keyboard and gamepad buttons don't reach the game
while the mouse is plugged in (there's no joypad in port 1 then, as on the
console); the front end's own keys (F-keys, zoom, speed) still work.

## Mouse & keyboard (an addition)

The third input (Options > Input "Mouse&KB", the web toolbar's Input
"Mouse & keyboard", or **F2**, which cycles joypad, SNES Mouse, mouse &
keyboard; remembered; `KAW_MOUSE=2` on the desktop). Not in faithful mode.

| Control | What it does |
|---|---|
| **Left click** a unit | It becomes the leader: its troop follows it. A unit that follows another stands for its troop (the troop's free unit leads, as the game's own unit picking does). The camera goes back to following the leader. |
| **Left click** the tent | Unit picking, as X on the joypad: the camera goes to the tent and the status bar shows the unit types; click one (left) and a troop of it comes out. While it's open you can still click a unit (or the tent again, or a unit icon on the status bar): picking closes and the bar shows the leader's actions again. |
| **Right click** | (A builder working a catapult aims it: see below.) The leader goes to the point by the shortest safe route (`docs/PATHFINDING.md`): walking, up and down ladders, off ledges of up to 5 tiles; never onto deadly tiles or off a fatal drop. It fights enemies on the way and goes on. Where there's nowhere to stand, or no way there, it doesn't move and a red cross shows. The route is drawn (dots from its feet through the ladders and drops to a ring on the point). The order belongs to the unit: select another one and the first still goes on to its point; several orders can be under way at once. A dotted path from its feet to the point and a ring on the point show the order until it's done. Clearly above or below it, it also gets the up / down intent (ladders). It doesn't find a route: see below. |
| A new troop | Walks out of the tent to the first free place to its left (36 pixels from the tent's door, then 24 further each time: standable, not a trapdoor, no other unit of yours within 20 pixels, reachable) and stops there, its units gathered. In the original it walks on to the left until told otherwise (in Training 1, onto the trapdoor bridge). Any order given meanwhile replaces this one. Mouse & keyboard and touch only. |
| First box (back to the tent) | The whole troop leaves the status bar at once and its slot is free to recruit into; the units walk home by the planner's route (`docs/PATHFINDING.md`, Troops sent home) and vanish at the tent, or after a few seconds if they have no way. They can't be selected. (The original kept them in the bar and walked them in a straight line.) |
| Builders' **ram** (their fourth box) | Placed like the catapult (below): the ghost snaps to the nearest castle door (shown as the open doorway the ram leaves), red when there's none near, the troop is too small (2) or there's no way. Placed, the troop walks to a place 6 to 3 columns before it, then the action is set and the head walks straight at the door (the game's own walk, no route: a shorter way round can't take it elsewhere); the game's ram halts it 2 columns before the door, the troop gathers and lines up behind it, knocks, and the door breaks; the troop goes home (the ram is used up, as in the original). The door is rammed from the troop's side if that works, else from the other side (where the troop has a way to); neither: red. A side works when the game's ram would start there, as measured on Goblin Underworld's doors (`tests/regress.sh` doors_l6, doors_l8): the halt column on the door's ground row with none of the game's hazard bits near it (`0B:ED44`: slopes have them), a straight walk to it, room to stand in the place (a wall just past it moves it away by 4 pixels, else the head stops short and the job was dropped), and the troop's line behind the head (8 pixels apart, `0E:DD12`) blocked at most once (twice and it never starts). Without the action a door is a wall: an order through it is refused (`docs/PATHFINDING.md`). In the original the action stayed on and the troop used it at the first door it walked into. |
| Builders' **barrels** (fifth box) | Chosen with a drag. The ghost (the barrels as they'll stack) snaps to the nearest hole over deadly tiles or drop that kills (from its edge) and shows the least that makes it a way: the hole full, the drop safe (2 at Cloud World 1's left dome). Pressing there and dragging chooses exactly which cells to fill: the columns from the edge to the pointer's, each full to the edge's height but the last, filled from its ground up to the pointer's row (barrels fall, so a column fills from the bottom, and the next column ahead can only be reached once the one before is full). Releasing places them; a click without a drag places the least. Red when there's nothing near, more barrels than builders, a cell the game won't put a barrel in (a tile with the priority bit) or no way to the edge. Placed, the troop walks to a place 3 columns before the edge, the action is set and the head walks on to the edge, where the game drops them as it always does (a builder each, who leaves the troop; the next one walks on, onto a full column to the next); once as many as chosen are dropped the action ends and the troop halts there. Then it goes where it's sent (a right click: the route uses the barrels). At the dome the original's answer is 4 barrels, up to the middle floor: with 2 the troop lands under it and, walking on, is shut in between the stack and the dome's wall. Touch: a drag (one finger) chooses the barrels instead of scrolling, and a tap on them places them. Without the action a hole is a gap and too high a drop a fall: an order over them is refused, unless the troop has the action on (`docs/PATHFINDING.md`: then the route fills holes and stacks the least barrels under drops itself). In the original the action stayed on and every builder walking into an edge dropped a barrel until the player chose another action. |
| An action chosen again | Cancels it: the troop's chosen action (`7E:0719[g]`, what `0E:9332` runs each step: builders' tent, door, barrels...) goes back to none, or the archers' held attack stops. A red cross (drawn by the front end, `kaw_action_cancel_box`) marks the box whose action is on. Choosing another action replaces it, as in the original. An exec hook on `0E:9302` (the box's action; DB `$011A` = the box) returns at its `rtl` (`930E`) instead of running the action again (`home.c`). Enhanced mode, any input. |
| Archers' attack (their second to fourth boxes) | The troop stops where it is (its move order ends) and shoots, and goes on shooting, a volley after another, until one of its archers gets a move order (a right click), or the troop is gone. (In the original one box was one volley, and the troop walked on.) The original's attack (`0E:854C`, the angle in `$0A`: `$1000` / `$4000` / `$5000`) gives each archer one shot: its secondary handler goes `8E15` (a staggered wait), `8E43` (the bow drawn), shoots, then back to `877D`. An exec hook on `854C` notes the troop and angle; each game step (`0E:8236`), when no archer of it is in `8E15` / `8E43` any more, 8 steps later the same `854C` runs again. Mouse & keyboard only. |
| Builders' **catapult**, **tent** or **ladder** (their second, third and sixth boxes) | The box doesn't build at once: a ghost of the thing (the catapult, the tent, a 2 x 3 tile ladder, in the level's own graphics) follows the pointer, red where it can't be built. A left click places it: the troop's head walks there by the planner's route (the ghost stays, fainter) and, once it's there, the game builds it as it always does. A right click or the same box again cancels (the box has the red cross meanwhile); another box, or a move order elsewhere, forgets what was placed. Touch: a tap shows the ghost there, a second tap there places it, a long press cancels. The rules are the game's own (`src/game/build.c`): the catapult needs 3 builders, no hazard or wall around its place and 5 cells of solid ground ahead; the tent only goes on a tent pole (the ghost snaps to the nearest one), with 4 builders; the ladder needs 4 empty rows above solid ground in its two columns (one builder builds it and leaves the troop, as in the original). Red also when the troop is too small or there's no way there. In the original the thing was built where the troop's head stood when the box was pressed. Mouse & keyboard and touch only (enhanced). |
| **Right click** the catapult's builder | Aims the catapult (builders' second box builds it; one builder works it). In the original "move" never walks him: up / down only raise and lower the angle, a step each. So a right click clearly **above** his head raises the angle one step, **below** it lowers it, and in the dead zone beside him (12 pixels around his middle) it does nothing; no route, no red cross. **Held**, it repeats (after about a quarter of a second, 15 steps a second) towards the pointer, up to the limits (`-1` to `-10`). A tap on a phone (long press) is one step. The catapult object (`0E:D80D`, target = the builder) reads his up / down intent bits (`$0E` bits 14 / 15) each step, as the joypad or a direction click sets them (`04:BFE1` / `BFE5`), and clears them. |
| **Middle drag**, the window's **edges**, **W A S D** | A free camera, kept where it's left (within the level's limits). The edge scrolls from the window's very last pixel (browsers say the pointer "left" there; the last position is kept; on the desktop, just past the edge counts too). Not over the status bar. |
| A left click on the **minimap** (top right) | The camera goes there (held: it follows the pointer); Space brings it back to the leader. Touch: a tap on it. |
| **Space** | The camera follows the leader again. |
| **Esc** / **Enter** | Pause (the status bar's pause box). |
| The **status bar** | As with the SNES Mouse: the leader's actions, the unit types, the pause box. |
| **Menus** | The game's hand pointer sits where the computer's pointer is; click as usual. |

How it works (`src/game/rts.c`): the SNES Mouse stays plugged in, so the
status bar and the menus run the game's own mouse code, but the front end
sends it no motion. Instead it passes the window's pointer (in frame
pixels at zoom 1, the same frame as the whole-window pointer above), the
three buttons and the keys (`kaw_rts_input`), before each frame and on each
mouse or key event, so presses shorter than a frame count. When the game
reads the mouse in a level (`04:BB06`), the pointer is placed where the
computer's pointer is: over the status bar the left button goes to the
game's handling (frames with such a click run at the top level, as they
may wait); over the play area the buttons are taken out and turned into
the game's own routines: the unit pick of `04:BE8C` (the nearest unit,
`|dx| + |dy| < 18`, and `04:BF59` for a troop's free unit), unit picking as
`04:C4BF`, the leader commands `04:BFC1`..`BFFE` (walk left / right, up /
down intent, halt) and the camera's hold mode (7F:646F = 7, the camera
moved within `$55`..`$57` and -16..$14C). In menus the menu pointer
(`0D:ECE0`) is placed at the computer's pointer and the SNES Mouse's buttons
are the computer's. The game's pointer is hidden over the play area
(`wide.c`, as for the whole-window pointer; there it would be an arrow
from the leader), shown over the status bar and in the menus; the
computer's cursor is the opposite: hidden where the game draws its own
pointer (`kaw_rts_game_cursor`: CSS `cursor: none` on the canvas, or
`SDL_HideCursor`), so there's always exactly one cursor; it's hidden on the
title and story screens too (no pointer is needed there: a click anywhere goes
on), so it only shows over a level's play area. The game's
crosshair has its corner at the object, so in this mode it's placed 8
pixels up and left to be centred on the point that clicks.
Only with natives on (the hooks are in translated routines).

### Touch (phones and tablets, web)

On a touch device the web page's Input has two values, Joypad (the on-screen
pad, as before; the default) and **Touch**, the same controls with fingers
(the SNES Mouse isn't offered: it needs the pointer captured, which a phone
can't do). In Touch mode the on-screen pad is hidden.

| Gesture | Same as |
|---|---|
| **Tap** | left click: a unit, the tent, the status bar |
| **Long press** (450 ms, finger still) | right click: the leader walks there. A ring fills at the finger from 150 ms on and pops when the order is given (and the phone buzzes where it can) |
| **Tap**, **tap** again (builders placing) | the ghost of the catapult, tent or ladder there, then placed there (a long press cancels) |
| **One-finger drag** | middle drag: the camera follows the finger |
| **Two-finger drag** | the same, following the fingers' middle (8 pixels of slop first, so a pinch that drifts a little doesn't scroll) |
| **Pinch** | the zoom (as before); it and the two-finger pan can go on together |

A second finger cancels the first finger's tap, long press or drag, and
nothing but the pinch and the two-finger pan happens until all fingers are
up, so a pinch can't select or order. With a finger fewer the pan ends (the
middle would jump).
A finger never counts as "at the window's edge" (no hover on a touchscreen,
so no edge scrolling from where one was). Browsers send mouse events after a
tap too: those are ignored for 700 ms. The page does this with pointer events
on the canvas (`index.html`) and sends them through the same
`kaw_web_rts_mouse` as the mouse; `kaw_web_set_touch` tells the game it's a
touch device (the hint at the start, and the in-game Input option skips the
SNES Mouse). `node tests/web/touch.cjs` drives it with touch events on a
phone emulation: tap on the tent, a troop, the king, a long press with the
ring, a drag, a two-finger drag (no zoom), a pinch that must not select anything.

Unit picking and the leader: the game makes the status bar's unit icons
select a unit but leaves the tent's panel open, so the bar kept showing the
recruits for the unit just chosen. Here, a click on a unit, on the tent or
on a status bar icon closes it as X does (camera mode 1, panel state 0;
`kaw_rts_frame`); a click while the panel is still opening (states 5, 6)
waits for it. A leader falling in a fight changes the leader too, but the
panel stays open then. Positions: a unit's position is its body's top-left,
its middle is 8 pixels down and right of it and its feet 15 down (the king:
10 x 16 pixels), so picks measure from the click point minus 8 (like the
game's crosshair, whose corner is at the pointer) and orders from the unit's
middle: the ground at its feet is not "below" it.

The order's path (`kaw_rts_path`: the leader's feet and the clicked point, in
the game's screen coordinates) is drawn by the front end over the picture
(`draw_order`: yellow dots with a dark edge, the dots march towards a pulsing
ring), through the zoom view, above the status bar only.

Not done: selecting several troops at once (the game has one leader; the
others follow their own types' leaders), and walking to a point that
needs a ladder (a right click only gives the intent).

## How fast the pointer moves

The game adds the mouse's motion counts straight to its pointer position:
one count, one game pixel (04:BD64 converts the sign-magnitude counts,
0D:ECE0 adds them). The front end turns the computer's motion into counts by
the size of a game pixel on screen at zoom 1 (window size, 4:3 or square
pixels and pixel density included), so the pointer follows the computer's
mouse 1:1 with the picture; fractions carry over. Over the zoomed view a
count is a pixel of the frame at zoom 1 (below), so the pointer moves at the
same speed on screen whatever the zoom. A real SNES Mouse reports
about 50 counts per inch at its slow setting, which `KAW_MOUSE_SPEED` can
imitate if you prefer that feel.

## Over the whole window (widescreen and zoom)

The game keeps its pointer in its 256 x 224 screen coordinates and stops it
at x 6-$F0, y $0E-$D2 (`04:BCEC`). With widescreen or zoom, gameplay is
drawn as a view (docs/WIDESCREEN.md) in which the game's screen is only part
of the window: off centre when the view is kept inside the level near its
ends, smaller when zoomed out. So the pointer couldn't leave that part.

Now, while the zoomed view is drawn (`kaw_mouse_view`, from the front ends
as they draw; `kaw-headless -V ZOOM` does the same):

- The pointer lives in the window: in pixels of the frame at zoom 1 (fw x
  224), kept 6..fw-16, 14..210 as the game's limits are. Each frame
  (`04:BB06`, `src/game/mouse.c`) it moves by the counts and is turned into
  the game's coordinates (`$1FBD` / `$1FBF`): over the status bar (its
  centred 256 columns, from line $A8 down) the status bar's own, so its
  boxes work as before; elsewhere the play view's through the zoom, which
  can be beyond 0-255, and below $A8 beside the status bar.
- The game decides between play area and status bar by the pointer's y
  (dp `$2F`, compared with $A8 and $BF): it gets the row the pointer is
  really on ($A7 at most in the play area).
- Pointing, the arrow, clicking a direction and picking a unit use
  positions relative to the leader and the camera (`$9E` / `$A2`), so they
  work anywhere in the view.
- With the right button held, the game keeps the pointer away from the
  screen's edges and scrolls by how far past them it goes (`04:BB5D`, into
  dp `$0C` / `$0E`, added at `04:BBC3`); it now does so at the window's
  edges (`kaw_mouse_scroll` at `04:BB59`).
- Drawing (`src/game/wide.c`): the pointer is screen-fixed with 8-bit
  positions in the game's sprites; the view draws it from its full
  position, in the play view or on the status bar. While it's over the
  play view, the game's own sprites of it would land on the status bar
  (whose lower part comes from the game's frame), so during the sprite pass
  it's made an ordinary object far to the right (culled), and put back as
  the sprites are uploaded.

Without widescreen and zoom, and in faithful mode, the pointer is the
game's own.

## What the game does (found while building this)

- **Detection, every frame** (`04:C15C`, called from the main loop): reads
  the auto-read low byte (`$4218`) and checks the signature (`and #$0f ;
  cmp #$01`). If it isn't a mouse, the mouse state is cleared. When a mouse
  first appears (`$1FB4`), it may set the mouse's speed setting (below).
- **Motion**: then reads 16 more bits serially from `$4016`: Y into `$1FB8`,
  X into `$1FB9` (sign + 7-bit magnitude); buttons from `$4218` bits 6-7
  into `$1FBA`.
- **Speed setting** (`04:C1D9`): only if `$1FB3` is set (an option); then up
  to 16 times: a clock pulse with the latch held (which cycles the mouse's
  setting), latch, read 10 bits, read the 2 setting bits, until they equal
  `$1FB6`. By default the game leaves the mouse at its power-on setting.

## Controls in a level (read from the code, not yet checked in play)

From the game's mouse handler (`04:BB06`, partly translated in
`src/game/mouse.c`). Clicks act on the frame a button changes; positions
are on screen (256 x 224).

- **Play area** (above the status bar): the pointer is an arrow pointing
  from the selected unit (the leader) towards it, in 8 directions (a dead
  zone of about 13-20 pixels around the leader). A **left click** gives the
  leader that direction's command (table `00:8F77`).
- **Right button held** over the play area: with the camera following the
  leader, the view scrolls when the pointer is pushed against a screen edge
  (checked in faithful mode on the web: left, top and bottom here, the right
  edge in `kaw-headless`). There is no click-and-drag scrolling in the
  original. The game puts the pointer back just inside the edge it passed
  (x 8 for an edge at $0D, $E8 for $E3, y $0F for $14, $94 for $8F), so
  while the button stays held the view keeps scrolling by a few pixels a
  frame even with the mouse still; moving away slowly doesn't stop it, a
  quick move away (more than about 5 pixels a frame) or releasing the
  button does. Released, the view goes back to the leader;
  the unit nearest the pointer gets a marker, and a **left click** makes it
  the leader (or, with no unit near, starts the leader's action, the same
  routine as B on the joypad).
- **Status bar, bottom row** (y >= $BF): seven boxes, the leader's unit
  type's actions (in unit picking: the unit types, with the troops left
  shown above); the one under the pointer is picked. **Left click**: that
  action (in unit picking: a troop of that type comes out of the tent);
  **right click**: unit picking (camera mode 2, as X on the joypad). The
  last box (x >= $CD) is the pause for every unit type (table `00:8694`
  points it at `0E:93AA`, the body of the Start pause): it opens the pause
  menu (checked in play: `-O -M`, a click there, then a click on Resume).
- **Status bar, row above** (y $A8-$BE): a click picks one of four zones,
  their edges depending on the leader's unit type (probably that type's
  commands; to verify).
- In unit picking, a **right click** leaves it; holding **left** runs
  `04:C636` (to verify).

## Emulation (`src/core/input.c`)

The 32-bit report: 8 zero bits, right / left button, the 2-bit setting, the
`0001` signature, then Y and X (direction bit + 7-bit magnitude, at most
127). Motion accumulates between reports and resets when the report is
latched (auto-read at VBlank, or a latch strobe). A read with the latch held
cycles the setting 0, 1, 2, as the game's setup routine expects. The
setting's effect on the reported motion isn't emulated (counts are reported
as they are at every setting); the game doesn't change the setting by
default.

## Testing

- Touch: `node tests/web/touch.cjs build-web rom/kaw.sfc work/web` (above).
- Mouse & keyboard: `tests/regress.sh` part 6 (`kaw-headless -K FRAME` and
  `-k FRAME:X:Y:FLAGS`, frame-pixel positions and L R M / w a s d c p held,
  t = a finger, not hovering):
  on level 1 the tent and the status bar give a troop, a click on the king
  selects him, a right click walks him to the point (x 1942 exactly) and
  halts him, A / the window's edge / a middle drag (at zoom 2: half the
  drag) move the camera, Space brings it back, the pause key opens the
  pause menu, and clicks go through the title to Options.
  `node tests/web/rts.cjs build-web rom/kaw.sfc work/web` does the same in
  the browser with its own mouse and keyboard events (the toolbar's Input,
  the tent, a troop, the king, a right click and its path drawn then gone,
  A, Space, a middle drag, no context menu).
  The minimap: `tests/web/rts.cjs` clicks its left end and the camera
  goes to the level's left limit; scrolled up past the level's top, the
  view goes on up into the minimap's room and Space brings it back;
  `info_*` in `tests/regress.sh` check the
  troop sizes (5/5, 4/5 after a death, none for a troop of one), a health
  bar at a third and the minimap's size.
  Builders placing what they build: `build_*`, `barrels_*`, `stack_*`, `doors_*` and
  `pf_barrels` in `tests/regress.sh` (the ram placed on the door at x 384,
  the action on only once the troop is in place, the door broken; barrels
  placed on the hole at x 1144, filled and crossed, the action off after; a
  red ghost away from a hole; at Cloud World 1's left dome the ghost on the
  drop (2 barrels), dragged up to row 27 (4), placed: 4 stacked and the
  last builder halted on the roof, then ordered down to the bottom floor by
  the pipe; the same with a touch drag (no scrolling) and a tap; a
  catapult placed at x 1928 and built there, none before the troop gets
  there, its ghost gone after; a ladder at x 1880, its tiles in the map; the
  ladder's ghost red in a tree; the box again and a right click cancel; a
  move order elsewhere forgets it; `sandbox_pole`: the tent placed on an
  added pole and built there; `catapult_*`: the catapult placed where the
  troop stands, then aimed), and `tests/web/rts.cjs` (the catapult's box,
  the ghost under the browser's pointer, a click, the catapult built).
  Unit picking: `rts_pick_*` in `tests/regress.sh` (the king, a click while
  the panel opens, the tent again and the status bar's icon each leave it;
  without the fix the last one left the king selected with the recruits
  still shown).

- `node tests/web/faithful_mouse.cjs build-web rom/kaw.sfc work/web`: faithful
  mode, the SNES Mouse in level 1 through the page's own events (real right
  button presses, synthetic motion without `e.buttons`): the right button
  held at the left edge scrolls and keeps scrolling, a quick move away
  stops it, releasing brings the view back to the leader, the top edge
  scrolls up. It failed before the page kept the buttons itself.
- `node tests/web/mouse.cjs build-web rom/kaw.sfc work/web`: plays into a
  level with the joypad, plugs the mouse in with the toggle, checks the
  pointer gets captured, that mouse moves reach the game and that motion is
  scaled to game pixels; unplugs it again. (Headless Chromium doesn't report
  real relative motion under pointer lock, so the scaling check feeds motion
  through a test hook into the same code path.) Then it unplugs the mouse,
  plugs it in again, captures with a click and moves the pointer through
  the page's own mousemove handler (synthetic events with movementX / Y);
  and on a fresh page, the toggle switched on before the game starts must
  give a game with the mouse plugged in.
- Headless: the game can be played from boot with the mouse, and the mouse
  plugged in mid-level (`-M`) is picked up at once.
- `tests/regress.sh` (in-game menus part): a click on the last action box
  opens the pause menu; with `-W 64 -V 0.5` the pointer reaches the zoomed
  view's bottom-left corner, beside the status bar (game coordinates about
  -496, 304; before, it stopped at 6, 210). Checked by eye with `-Z`
  screenshots at zoom 1 and 0.5: the arrow in the margins and beside the
  status bar, the hand on the status bar, no stray pointer on the status
  bar; and the right button held at the window's left edge scrolls the view.

### The picture's camera

The game moves its camera (dp `$9E` / `$A2`) in its step and the picture
follows at the next uploads to the PPU (the map scroll dp `$A0` / `$A4` at
`00:80E2`), up to two frames later: after a quick middle drag, 60 pixels
apart for two frames. What's drawn over the picture (the orders' paths and
targets, the blood) and the pointer's map point go by the picture's camera
(`kaw_picture_camera`: the scroll captured at that upload), so they stay on
what's shown while the camera pans. `tests/regress.sh` (`overlay_pan`).

