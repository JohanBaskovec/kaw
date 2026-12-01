# Mouse

King Arthur's World supports the **SNES Mouse** (it plugs into port 1, in
place of the joypad). This port supports it the way the console did; an
improved mouse mode (pointing directly, with the zoom) comes later.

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
the size of a game pixel on screen (window size, 4:3 or square pixels, zoom
and pixel density included), so the game's pointer follows the computer's
mouse 1:1 with the picture; fractions carry over. A real SNES Mouse reports
about 50 counts per inch at its slow setting, which `KAW_MOUSE_SPEED` can
imitate if you prefer that feel.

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
- **Status bar, bottom row** (y >= $BF): seven boxes, one per unit type;
  the one under the pointer is picked. **Left click**: the leader's action;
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
