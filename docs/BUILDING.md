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
Backspace or Right Shift = Select. Gamepads work automatically (SNES layout).
F11 or Alt+Enter = full screen, F3 = 4:3 / square pixels, F2 = plug in the SNES
Mouse (experimental, milestone 4), Esc = quit. You can also drop the ROM file onto
the window.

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
storage (IndexedDB). It's never uploaded.

## Headless runner (testing and debugging)

`build/kaw-headless` runs the game without a window:

```sh
./build/kaw-headless rom/kaw.sfc -n 600 -s 600:shot.png     # screenshot at frame 600
./build/kaw-headless rom/kaw.sfc -n 300 -t trace.txt -T 100000  # CPU trace
./build/kaw-headless rom/kaw.sfc -n 2400 -a audio.raw       # audio, s16le stereo 32 kHz
./build/kaw-headless rom/kaw.sfc -i 700:S -i 703:- ...      # hold Start from 700, release at 703
```

## Tests

| Test | What it checks | Needs |
|---|---|---|
| `tests/regress.sh` | Frames at fixed points haven't changed (hashes in `tests/regress_hashes.txt`) | ROM |
| `tests/web/smoke.cjs` | Web build: pick ROM, title screen, gameplay, ROM remembered after reload, wrong file rejected | ROM, Playwright |
| `tools/compare/compare_mame.sh` | Frames vs MAME at the same frame numbers and inputs | ROM, MAME (`tools/setup_mame.sh`) |
| `tools/compare/compare_audio.py` | Audio loudness/spectrum vs a MAME `-wavwrite` recording | ROM, MAME |
| CI (`.github/workflows/build.yml`) | Builds desktop (3 OSes) and web | nothing |

Run `tests/regress.sh --update` only after confirming a change against MAME.
