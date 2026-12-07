# King Arthur's World: Native Port

A fan-made native port of the 1993 SNES game **King Arthur's World**, so it runs
directly on modern hardware instead of through an emulator.

> **Status: milestone 3 (translation) done; widescreen and smooth zoom done.**
> The game runs natively on desktop and in the browser, with sound, on this project's
> own SNES core, and its logic is translated to C: in normal play no original
> instruction runs, and the translation is checked frame for frame against the
> original along recorded playthroughs ([docs/TRANSLATION.md](docs/TRANSLATION.md)). Widescreen works at any
> window shape, with smooth zoom from 0.5× to 4× ([docs/WIDESCREEN.md](docs/WIDESCREEN.md)),
> and the SNES Mouse works with your computer's mouse, or you can play with mouse and keyboard
> like a strategy game: click to select, right click to move, WASD to scroll, or on a phone
> tap to select, long press to move, drag (one or two fingers) to scroll, pinch to zoom ([docs/MOUSE.md](docs/MOUSE.md)).
> The game's own menus have Options (widescreen, zoom, full screen, input, keys)
> and a pause menu ([docs/MENUS.md](docs/MENUS.md)).
> A level editor is in the main menu ([docs/EDITOR.md](docs/EDITOR.md)); Android comes later.
> See [docs/ROADMAP.md](docs/ROADMAP.md).

## Build and play

See [docs/BUILDING.md](docs/BUILDING.md). In short:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel
./build/kaw path/to/your/kaw.sfc
```

## Planned features

- **Runs natively** on Windows, macOS, Linux, Android, and in the browser (WebAssembly)
- **Mouse controls** for pointing, clicking and selecting units
- **Touch controls** on phones and tablets: tap, drag to pan, pinch to zoom
- **Widescreen** at any aspect ratio, from 16:9 monitors to ultra-wide phones
- **Smooth zoom** in and out over the battlefield
- **Level editor** with instant playtesting; custom levels can be shared as small files
- **Faithful mode** that matches the original game exactly, pixel for pixel *(available now: `--faithful`, or the choice on the web start screen)*
- **Hero mode**, a new game made from King Arthur's World's graphics and sound: one hero each, two teams, kill the other team's king *(being built: `--hero`, or the web start screen's third choice)*
- **Options and pause menus** inside the game, in its own style, with key mapping *(available now)*
- **Speed-up** (×1.5, ×2, ×3, hold to fast-forward) with the music kept at normal speed *(available now)*
- **On-screen buttons** when playing the web version on a phone or tablet *(available now)*

## You need your own copy of the game

This project **does not include the game**. No graphics, music, levels or other
game data are in this repository or on the website. To play, you provide a ROM
dumped from your own cartridge.

- **Desktop / Android:** the game asks for the ROM file on first launch.
- **Web:** click "Choose ROM" and pick the file. It is read **locally in your
  browser** and never uploaded anywhere. It is remembered for your next visit.

The game checks the file and tells you if it's the wrong version.
See [docs/ROM.md](docs/ROM.md).

## How it works (short version)

The original game's code is translated into C and compiled for each platform.
The SNES graphics and sound hardware are reimplemented in software. A newer
"native renderer" draws the battlefield straight from game data, which is what
makes widescreen and zoom possible. Details: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Licence

The code is MIT-licensed (see [LICENSE](LICENSE)). The licence covers this
repository's code only, not the game.

## Legal

This is an unofficial, non-commercial fan project, not affiliated with Argonaut,
Jaleco, Nintendo, or any current rights holder. See [docs/LEGAL.md](docs/LEGAL.md).
