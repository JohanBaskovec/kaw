# Legal position

*This is not legal advice. If the project is going to be promoted widely, it's
worth a quick check with a lawyer.*

## Summary

| Part | Risk | Why |
|---|---|---|
| Players using their own ROM | Their responsibility | They must own the game and dump it themselves |
| The website | Low | Hosts no game data; ROMs are read locally and never uploaded |
| Custom levels | Low | Contain only author-created content |
| This repository's source code | **Grey area** | Translated from the original game code, so it may be considered a derivative work |

## The source code

Decompilation projects (e.g. Super Mario 64, Zelda: A Link to the Past) have
existed publicly for years, but publishers, Nintendo included, have taken down
some fan projects. The risk is lower than distributing ROMs, but it isn't zero.

King Arthur's World was developed by **Argonaut Software** and published by
**Jaleco**. Both companies have since closed or changed hands, and it's unclear
who holds the rights today. That doesn't make the game free to use.

## Project licence

The code is under the **MIT licence** (`LICENSE`). It covers this repository's
code only. The SNES core is written from public hardware documentation, without
code from other emulators. In particular, it doesn't contain Nintendo's 64-byte
SPC700 boot ROM (the "IPL"): `src/core/apu.c` implements the documented upload
protocol instead. The MAME-based analysis tools need that ROM; `tools/setup_mame.sh`
extracts it locally into the git-ignored `work/` folder, and it's never committed.

## Rules that keep risk low

1. **Never charge money or run ads.** No donations tied to the game either.
2. **Never include game data:** ROMs, extracted graphics, music, levels or text.
3. **State clearly that this is an unofficial fan project,** not affiliated with
   Argonaut, Jaleco, Nintendo or any current rights holder.
4. **Tell players they need to own the game** and dump their own ROM.
5. **Respond quickly** if a rights holder ever objects.

## Disclaimer text (for the website and app)

> This is an unofficial, non-commercial fan project. It contains no game data.
> You must own a copy of King Arthur's World and provide your own ROM. King
> Arthur's World and related names are the property of their respective owners.
