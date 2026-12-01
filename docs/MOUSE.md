# Mouse

King Arthur's World supports the **SNES Mouse** (it plugs into port 1, in
place of the joypad). This port supports it the way the console did, and
with widescreen or zoom the pointer goes anywhere in the window (below). An
improved mouse mode (pointing directly, without pointer capture) comes later.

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
  the game starts is noted and plugged in when it starts.
- `kaw-headless -m` plugs it in from the start, `-M FRAME` at a given frame;
  `-i` letters then mean A = left button, B = right button, U/D/L/R = move 2
  counts a frame.

You can switch at any time, even in the middle of a level: the game checks
for the mouse every frame, as on the console. With it, the game shows its
own pointer (a hand in the menus, an arrow in the levels) and works by
pointing and clicking. Keyboard and gamepad buttons don't reach the game
while the mouse is plugged in (there's no joypad in port 1 then, as on the
console); the front end's own keys (F-keys, zoom, speed) still work.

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
  leader, the view scrolls when the pointer is pushed against a screen edge;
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
