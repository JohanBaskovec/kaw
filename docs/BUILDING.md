# Building and running

The code is C11 with CMake. The game itself isn't included: you need your own
King Arthur's World (USA) ROM (see [ROM.md](ROM.md)).

## Desktop (Windows, macOS, Linux)

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/kaw path/to/kaw.sfc        # or run ./build/kaw and pick the file
```

SDL3 is used if it's installed; otherwise CMake downloads the pinned SDL 3.2.10
release and builds it (checksum-verified). On Linux, install the usual SDL
development packages first (X11/Wayland, ALSA/PulseAudio; see
`.github/workflows/build.yml` for the list).

Controls: arrows = D-pad, Z = B, X = A, A = Y, S = X, Q/W = L/R, Enter = Start,
Right Shift = Select (change them in the game: Options > Keys). Gamepads work
automatically (SNES layout). F11 or Alt+Enter = full screen, F3 = 4:3 / square
pixels, F2 = plug in the SNES Mouse, F6 = widescreen, wheel or = / - = zoom,
Esc = quit. You can also drop the ROM file onto the window.

The game's main menu has **Options** (widescreen, zoom, full screen, input,
music speed, keys) and **Load**, and Start in a level opens a **pause menu**
(Save, Load); settings are saved, and so are the saves, beside them: 6 slots
and an autosave at each level's start ([MENUS.md](MENUS.md)). `./build/kaw --faithful path/to/kaw.sfc` runs
the original game only: no translated code, widescreen, zoom or new menus.
`./build/kaw --hero path/to/kaw.sfc` runs hero mode, a game of its own made from
the game's graphics and sound (`docs/MODES.md`): its set-up screen (arrows and
Enter or the mouse; Esc quits), then a match (arrows run, Space jumps, Esc back).
The web page's start screen offers the same three: enhanced, faithful, hero mode.

Speed: F4 cycles ×1 → ×1.5 → ×2 → ×3 → ×5 → ×8 (the web page's toolbar has the
same), hold Tab to fast-forward (×3). With mouse & keyboard or touch, the ×3 / ×5
/ ×8 buttons at the frame's top left (in a level) run the game at that speed
while held (a mouse button or a finger on one; it doesn't reach the game), and
back to the chosen speed when let go. F7 turns blood on / off (enhanced mode:
units bleed when hit and the stains stay; `docs/ARCHITECTURE.md`). By default
the music keeps its normal tempo while the game runs faster; F5 switches to
"everything sped up" (music and effects faster and higher-pitched). At ×1,
timing is exactly the original.

## Web

Needs Emscripten (tested with 3.1.74):

```sh
git clone --depth 1 --branch 3.1.74 https://github.com/emscripten-core/emsdk.git
emsdk/emsdk install 3.1.74 && emsdk/emsdk activate 3.1.74
source emsdk/emsdk_env.sh
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web --parallel
```

`build-web/` then holds `index.html`, `kaw.js` and `kaw.wasm`: static files any
web server (or GitHub Pages) can host. Browsers won't load WebAssembly from
`file://`, so for local testing serve the folder, e.g.
`python3 -m http.server -d build-web`.

The page asks for the ROM, reads it locally, and keeps it in the browser's
storage (IndexedDB). It's never uploaded. Below the game there's a speed
selector, the "music at normal speed" switch and a full-screen button. On
touchscreens an on-screen SNES pad appears (below the game in portrait, beside it
in landscape); it supports several fingers and sliding across the D-pad.

Full screen on the web is the page's own (the stage, or the whole page on a
touchscreen so the controls stay). SDL's web backend also listens for the
document going full screen and takes it for its own window: it then stops
resizing the canvas and draws for the display's size, which stretched or
cropped the picture (and on a phone made the game disappear, with the picture
drawn out of the canvas). The page stops that event at the window, in the
capture phase, before SDL's listener sees it, and sends a `resize` itself
once the layout has settled (the viewport doesn't always change). The
desktop and phone browser tests check the canvas's drawing buffer follows its
size and the picture is still drawn in full screen and after leaving it.

## Deploying the web version (Cloudflare)

`main` is the production branch: pushes to it update the live site. Only the
three web files are published, never game data. Pick one of the options below
(using two would deploy twice).

### Option A: Cloudflare's GitHub integration with Workers (no tokens)

Cloudflare builds and deploys on every push, using `wrangler.jsonc` (a Worker
that serves the `dist/` folder as static files).

1. Cloudflare dashboard → Workers & Pages → Create → **Import a repository**, and
   authorise Cloudflare's GitHub app for this repository.
2. Settings:
   - Project name: `kaw` (must match `"name"` in `wrangler.jsonc`)
   - Production branch: `main`
   - Build command: `bash tools/cloudflare-build.sh`
   - Deploy command: `npx wrangler deploy`
   - Non-production branch deploy command (for preview URLs, optional):
     `npx wrangler versions upload`
3. Save and deploy. The site appears at `kaw.<your-subdomain>.workers.dev`; add a
   custom domain under the Worker's Settings → Domains & Routes.

The build script installs what Cloudflare's build machines lack (CMake and Ninja
through pip, Emscripten 3.1.74 through emsdk), so each build takes a few minutes.

**Pages instead of Workers:** if your dashboard still offers Pages ("Looking to
deploy Pages?" or a Pages tab), connect the repository there with build command
`bash tools/cloudflare-build.sh` and output directory `dist`. Pages ignores
`wrangler.jsonc` (it warns that `pages_build_output_dir` is missing).

### Option B: GitHub Actions + wrangler

CI builds the web version anyway; the `deploy-web` job in
`.github/workflows/build.yml` then publishes it with wrangler. It's skipped until
the repository has two secrets:

1. In Cloudflare: My Profile → API Tokens → Create Token → "Create Custom Token"
   with the permission **Account → Cloudflare Pages → Edit**.
2. Note your **Account ID** (Workers & Pages page, right sidebar).
3. In GitHub: Settings → Secrets and variables → Actions → New repository secret:
   `CLOUDFLARE_API_TOKEN` and `CLOUDFLARE_ACCOUNT_ID`.
4. Optional: a repository *variable* `CLOUDFLARE_PAGES_PROJECT` to use a project
   name other than `kaw`.

The first deploy creates the Pages project. The URL appears in the run summary.

### Manual deploy from your own machine

```sh
bash tools/cloudflare-build.sh     # builds dist/
npx wrangler login
npx wrangler deploy                # Workers (uses wrangler.jsonc)
# or: npx wrangler pages deploy dist --project-name=kaw --branch=main
```

## Headless runner (testing and debugging)

`build/kaw-headless` runs the game without a window:

```sh
./build/kaw-headless rom/kaw.sfc -n 600 -s 600:shot.png     # screenshot at frame 600 (256 x 239: the game uses overscan in levels)
./build/kaw-headless rom/kaw.sfc -n 300 -t trace.txt -T 100000  # CPU trace
./build/kaw-headless rom/kaw.sfc -n 2400 -a audio.raw       # audio, s16le stereo 32 kHz
./build/kaw-headless rom/kaw.sfc -i 700:S -i 703:- ...      # hold Start from 700, release at 703
./build/kaw-headless rom/kaw.sfc -x 2 -a audio.raw ...      # simulate x2 with music at normal speed
./build/kaw-headless rom/kaw.sfc -O ...                     # with the in-game menus (Options, pause)
./build/kaw-headless rom/kaw.sfc -O -G -i 2000:S ...        # press Start until a level runs, then pause
./build/kaw-headless rom/kaw.sfc -O -l 1 -G -g 882 ...      # frames counted from where -G gets into the level (as the regression does)
./build/kaw-headless rom/kaw.sfc -D 1350:mem.bin ...        # dump WRAM, VRAM, CGRAM, OAM after a frame
./build/kaw-headless rom/kaw.sfc -O -l 1 -G -K 1600 -k 1700:150:108:R -k 1704:150:108:- ...   # mouse & keyboard: right click
./build/kaw-headless rom/kaw.sfc -O -l 1 -G -e 1605:noenemies -e 1700:list ...   # the sandbox (docs/SANDBOX.md)
./build/kaw-headless rom/kaw.sfc -O -G -L my.kawlevel ...                          # play a level file (docs/EDITOR.md)
./build/kaw-headless rom/kaw.sfc -O -G -E 1:empty -e 1800:editor:put:House:1900:280 ...   # the level editor
./build/kaw-headless rom/kaw.sfc -N off -I find.inp -S       # replay an input file (kaw-explore's finds, docs/EXPLORE.md)
./build/kaw-headless rom/kaw.sfc -l 5 -n 3000 -J h.txt      # object handlers run, counted (docs/TRANSLATION.md, "Clean subsystems")
```

`build/kaw-explore` (built when zlib is found: `zlib1g-dev` on Debian and
Ubuntu) explores the game for code no test runs and checks the translated
code on it: `docs/EXPLORE.md`.

`build/kaw-hero` works on hero mode (`docs/MODES.md`):

```sh
./build/kaw-hero rom/kaw.sfc capture 2 work/hero/cap   # the base level's VRAM, CGRAM, OAM, WRAM, PPU setup
./build/kaw-hero rom/kaw.sfc sheet 2 work/hero/sheet.png    # every role's animations, both facings, both teams
./build/kaw-hero rom/kaw.sfc compare 2 work/hero/cmp.png    # our level renderer next to the game's frame
./build/kaw-hero rom/kaw.sfc play 600 work/hero/p.png -v 10 -i 0:R -i 120:RJ -i 125:R   # a match headless: hashes, sound, the last view, both kings' health and the winner; -v N: the hero's position and health every N steps, and the sounds (keys L R U D J, W = up + jump, A attack, S secondary, E role wheel, P drop through a plank, Q switch (the builder's other piece, a mage's next power), 1 2 3 a mage's powers, - none; -a STEP:X,Y aims from a step, -a STEP:- stops; -r STEP:X,Y sets the right stick, -r STEP:o a circle, -r STEP:- lets go; -n players a team; -x ACTOR/STEP:KEYS, -y ACTOR/STEP:X,Y drive another hero, -z ACTOR/STEP:X,FEET puts him there, -q ACTOR prints him; the end lists the builders' and barrel men's pieces standing and the tiles burning; the spells' effects and ward, rally, hex show with -v)
./build/kaw-hero rom/kaw.sfc lists work/hero/l.png 4:@9243 3:@9263 0:16FA   # part lists frame by frame on a role's page (hex; @ADDR: the word at 00:ADDR)
./build/kaw-hero rom/kaw.sfc map work/hero/map.png                      # hero mode's whole map
./build/kaw-hero rom/kaw.sfc route 60,352 1990,352                      # the AI's movement graph, and its route between two places (x, feet)
./build/kaw-hero rom/kaw.sfc play 3600 work/hero/ai.png -n 8 -A 1 -p 600 -C 8   # AI players (-A 0 easy, 1 normal, 2 hard): every hero and the kings every 600 steps, the view on actor 8; -W COL,ROW a wall block there at the start, -R ACTOR,ROLE a hero's role
./build/kaw-hero rom/kaw.sfc view 2 1800 300 300 120 work/hero/v.png    # part of a level's map (pixels), a grid every 8 tiles, prints its columns and rows
./build/kaw-hero rom/kaw.sfc app work/hero/a.png -s 300 -k 5:O -k 7:-   # the whole game, menu keys scripted (U D L R O B): its last frame
./build/kaw-hero rom/kaw.sfc font work/hero/font.png                    # the game's font as captured from its main menu
```

## Tests

| Test | What it checks | Needs |
|---|---|---|
| `tests/regress.sh` | Faithful-mode frames haven't changed (hashes in `tests/regress_hashes.txt`); translated code matches the original on all 26 levels; random play doesn't hang; widescreen leaves the game unchanged; in-game menus (Options, pause / resume, back to the main menu), the mouse's pause and pointer, and the mouse & keyboard controls; the recorded playthroughs in `tests/recordings/` replay exactly, and replayed in verify mode have no difference and match the plain replay frame for frame (WRAM every 1000 joypad reads, `-P`); hero mode (the sheet's hash, level 2 against the game's frame, a scripted match twice, where scripted runs take the hero (slopes, ladders, planks), scripted fights (the red king slain, a knight slain and back at his tent), the archer's shots and volley, the role wheel and the lunge, the set-up screen's picture, Start / Esc / Quit); the forced rare paths in `tests/forced.txt` (branches play never takes, forced with sandbox commands) pass verify mode; normal play with natives on (random play on every level, the mouse, menus, title, attract demo; the recordings in 5-second stretches, `kaw-explore -u`) steps no original instruction (empty CPU traces). Runs in parallel, ~30 min on 4 CPUs; `--quick [LEVEL...]` (~35 s): frame hashes, verify on a few levels and the menus; `--forced`: only the forced paths. `KAW_BUILD=DIR` runs another build's binaries (a coverage build: `docs/TRANSLATION.md`, "Coverage") | ROM |
| `tests/web/menus.cjs` | In-game menus in the browser: Options changes the page's widescreen setting, Keys maps a key, pause / resume, faithful mode has no new menus | ROM, Playwright |
| `tests/web/smoke.cjs` | Web build: pick ROM, title screen, gameplay, ROM remembered after reload, wrong file rejected | ROM, Playwright |
| `tests/web/touch.cjs` | Touch controls on a phone emulation: Input "Touch" (no SNES Mouse, pad hidden), tap selects, long press walks (ring shown), one- and two-finger drags scroll, pinch zooms without selecting | ROM, Playwright |
| `tests/web/editor.cjs` | The level editor: main menu > Editor > New Real World, a house placed and partly erased, Save (browser storage), Download, Test, pause > Back to the editor, Exit, My levels, Open a level file | ROM, Playwright |
| `tests/web/rts.cjs` | Mouse & keyboard in the browser: toolbar Input, the tent and a troop, select, right click walks, A / Space / middle drag move the camera, no context menu | ROM, Playwright |
| `tests/web/mouse.cjs` | SNES Mouse in the browser: toggle plugs it in, pointer lock, moves reach the game, motion scaled to game pixels | ROM, Playwright |
| `tests/web/hero.cjs` | Hero mode chosen on the start screen: the game's machine never runs, the game-only toolbar options are hidden, its set-up screen is drawn; Enter starts a match (60 steps a second, its view, Right runs; the mouse held left then right of the hero slashes that way, the cursor hidden), Esc goes back, a click on Start starts one; the choice is remembered, and the enhanced game still starts; on a phone-sized touch screen the joypad is hidden, the touch sticks show in a match, in the bottom corners with Back and Role beside them on screen, the left one runs and stays put, a circle on the right one slashes, a pull held winds up the lunge and let go lunges, Back goes back; the builder gets a Piece button, the dark mage a Power button | ROM, Playwright |
| `tests/web/record.cjs` | Recordings: faithful mode, play into a level (partly at ×2), Save recording and F10; `kaw-headless -N off -I` replays both to the same WRAM hash. Optional 4th argument: the native build directory (default `build`) | ROM, Playwright, native build |
| `tests/web/faithful_mouse.cjs` | SNES Mouse in faithful mode: the right button held at the screen's edges scrolls the view (the page keeps the buttons held) | ROM, Playwright |
| `tests/web/zoom.cjs` | Zoom in the browser: buttons zoom out/in/back, picture at each zoom, 60 fps kept | ROM, Playwright |
| `tests/web/wide.cjs` | Widescreen in the browser: plays into a level, side columns hold picture, 16:9 stage; off gives 4:3 again | ROM, Playwright |
| `tests/web/mobile.cjs` | Phone emulation: pad shown only on touch devices, START/D-pad by touch, ×2 speed reaches 2× frame rate, landscape layout | ROM, Playwright |
| `tools/compare/compare_mame.sh` | Frames vs MAME at the same frame numbers and inputs | ROM, MAME (`tools/setup_mame.sh`) |
| `tools/compare/compare_audio.py` | Audio loudness/spectrum vs a MAME `-wavwrite` recording | ROM, MAME |
| CI (`.github/workflows/build.yml`) | Builds desktop (3 OSes) and web | nothing |

Run `tests/regress.sh --update` only after confirming a change against MAME.
