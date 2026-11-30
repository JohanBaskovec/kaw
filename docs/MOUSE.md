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
  touch devices). Click the game to capture the pointer; Esc releases it.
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
  through a test hook into the same code path.)
- Headless: the game can be played from boot with the mouse, and the mouse
  plugged in mid-level (`-M`) is picked up at once.
