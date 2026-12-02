# In-game menus

The game's own menus gain new entries and screens, built with the game's
menu engine so they look and behave like the originals (same font, buttons,
pointer, background and fades):

- **Main menu**: Start, **Load** (greyed: saves come later), Password, Army,
  Sounds, **Options**, **Editor** (the level editor, `docs/EDITOR.md`: its
  screen and **My levels** are ours too; the rows start higher to fit seven
  above line 170).
- **Options**: Widescreen (on / off), Zoom (bigger / smaller arrows: 0.5× to
  4×), Full screen (on / off), Input (Joypad / SNES Mouse / mouse & keyboard, shown "Mouse&KB"), Music speeds up
  (on: music follows the game speed; off: normal tempo when sped up), Keys.
- **Keys**: one row per SNES button with the computer key it's on. Press a
  row's button, then the new key (Esc cancels). A key already used by
  another row swaps with it. Reset puts the defaults back. F1-F12 and Tab
  are the front end's own keys and can't be mapped.
- **Pause menu** (Start in a level, or the last box of the status bar's
  action row, the game's own pause for the SNES Mouse): Resume, Options,
  **Save** and **Load** (greyed: later), Main menu. The pointer starts on
  Resume, so Start, A or a click resumes at once. Resume was added to the two
  buttons asked for: with the SNES Mouse plugged in there's no Start button
  to leave the pause with. While a level made in the editor is test-played:
  Resume, Options, **Back to the editor**, Main menu.

Menus are also quicker than the original's (not in faithful mode): the
pointer glides between buttons 3 times as fast with the joypad (with the
mouse it follows the mouse as before), and the fade between screens changes
the brightness 3 steps a frame instead of 1, so a screen change takes about
17 frames instead of 37 (the pause's fade out and back in too).

Settings are saved: on desktop in `settings.txt` in the user's preferences
folder (SDL's pref path, `kaw/King Arthur's World`), on the web in the
browser's storage (the page's toolbar shows the same settings and stays in
step). Zoom isn't saved.

## Faithful mode

Chosen before the game starts, as it can't be switched on in the middle of
a game: `kaw --faithful rom.sfc` on desktop, the **Faithful mode** checkbox
on the web start screen (remembered). It runs the original game only: no
translated code, no widescreen or zoom, no new menus (the original main menu
and pause). The toolbar's widescreen and zoom controls are hidden.

## How it's done

Found while building it (bank `0E` unless noted):

- **Showing a menu screen**: `E8A4` loads the menu scene (screen script
  `0x852` at `0B:D9EA`, run by `04:B633`: graphics, palettes, the background),
  then runs the menu loop at `E92B` until a button sets the next mode in
  `7F:6603`: `E8A4` (another screen; `7F:6601` says which) or `E973` (an
  `rtl`: leave the menus). Changing screens fades out (`04:B331`) first.
- **Screen items**: the scene script calls `EA8D` (through `EF9A`, which
  saves the script cursor `7F:6575`), which reads the screen's items from
  `01:F972 + 7F:6601`: type 1 = text (x, y, pointer, bank), type 2 = button
  (x, y, tile, action, arg, kind). Text goes into the BG1 buffer `7E:F368`
  through the character table `00:91C1` (`E839`; code 1 = attribute, `0D` =
  new line); `E897` has it uploaded at the next VBlank (VBlank handler
  `00:8074`). Buttons (`EAFB`) are objects from template `0x1238`: type
  `$1E`, handler `EA67`, action at field `$1C`, tile 3 = square, 7 = up
  arrow, `0B` = down arrow. The first button sets where the pointer starts
  (`7F:65F1`/`65F3`).
- **Pressing**: the pointer object (`7F:65F7`; moved by the D-pad or the
  mouse, `0D:ECE0`) presses a type-`$1E` object when the pointer's x + 22
  and y + 2 fall within the button's 16 x 16 square (`E98E`); the button
  looks pressed (tile + 2) until released, then `EA67` jumps to the action,
  which ends with `jmp $877D` (next object). The pointer stays within x
  17-211, y 17-193, so buttons must be at x 24-233; the game draws no
  sprite below line 170.
- **The game's screens**: main menu = offset 0, Password `0x4E`, Army
  `0x148` (also `0x380`), Sounds `0x2CC`, post-level password `0x1D2`.
- **The game's pause**: `04:C34D` (Start newly pressed in a level) calls
  `93A6`, which ignores it unless the screen is fully bright (`$96` = 15),
  dims to 8, waits for any button and brightens again (`93DF`).
- **Back to the main menu from a level**: outcome 3 at `817F` (load the menu
  scene, `0DE1B9`, sound command 4, `jmp $806A`).

What's replaced (`src/game/menus.c`, natives flagged `SNES_NATIVE_ALWAYS`:
they run in every native mode and are never verified, since they're
additions, not translations; not installed in faithful mode or verify
mode):

- `EA8D`: for the main menu and our screens (`7F:6601` ≥ `0xF000`) it places
  our items: text written as `E839` does, buttons made as `EAFB` does (the
  object spawned by `0E:BD56`). Other screens run the original.
- Our buttons all jump to one native at `0E:FFD2` (never-executed padding),
  which reads the action from the button's field `$38`.
- Greyed items: text in BG palette 3 and buttons in OBJ palette 7, greyed
  copies of the text and button palettes (the menu scene doesn't use those
  palettes); greyed buttons get type `$20`, which the pointer ignores.
- Speed: the menu pointer is native (`src/game/pointer.c`); in enhanced
  mode it runs its move (`0D:ECE0`) 3 times a frame when it glides (`$07AB`
  = 0: joypad), set with `kaw_pointer_set_steps`; the fade steps `04:B339` (`dec $96`, fading out,
  `04:B331`), `0E:E96F` (`inc $96`, the menu loop fading in) and `0E:93EF`
  (the pause's fade back in) move by 3, kept within 0-15.
- Values (On / Off, zoom, key names) are redrawn when they change, checked
  each frame of the menu loop (exec hook at `E92B`).
- `93A6` (pause): if the screen is fully bright, saves the whole machine
  state (`snes_save_state`), fades out (`04:B331`) and runs `E8A4` with the
  pause screen, through two continuation natives at `0E:FFE0`/`FFE1`
  (reached by `rtl`). **Resume** restores the saved state and runs the end
  of the game's own pause (`93DF`: brighten, `rts`, `rtl`), so the level
  carries on exactly where it stopped, music included. **Main menu** leaves
  through `817F` from the main flow's stack (recorded at `806A` at boot).
  The pause screen ignores buttons until the ones held when it opened are
  released (joypad and mouse). Without that, a Start held a little longer
  than one game step went on as a press, and the pointer pressed Resume at
  once (found on a slow machine, where the web test's presses lasted ~27
  frames).

The front end gives the settings through `KawFrontend` (`kaw_game.h`):
get / set an option, key names, start a key capture, reset the keys.

## Testing

- `tests/regress.sh` (headless, `kaw-headless -O`; `-G` presses Start until
  a level runs, whatever the timing): Options > Widescreen
  changes the setting; Start in a level opens the pause menu; Resume goes
  back to the level; Main menu goes back to the main menu and a new game
  starts; random play with the menus on two levels (no hangs). The faithful
  frame hashes and verify runs don't install the menus and are unchanged.
- `node tests/web/menus.cjs build-web rom/kaw.sfc work/web`: main menu →
  Options; the Widescreen button changes the page's toolbar, saved setting
  and stage shape; Keys: a row waits for a key and the key pressed is
  saved; pause and resume in a level; faithful mode has no new menus and
  hides the widescreen toggle.
- Web tests that press Start blindly to get into a level resume if a press
  opened the pause menu.
