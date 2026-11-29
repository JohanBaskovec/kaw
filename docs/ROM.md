# ROM handling

The ROM is **never** part of this repository or the website. Everything the game
needs is read from the user's own ROM at runtime.

## Supported version

| Region | Status | Checksum (SHA-256) |
|---|---|---|
| North America (NTSC) | **First target, ROM in hand** | `aca9eb59d6783e2cae3787c69053888fea98f5dfe4c8af8b5a6360e0afb3b5d7` |
| Europe (PAL) | Possibly later | — |
| Japan | Possibly later | — |

### North American ROM details

| Field | Value |
|---|---|
| File name (No-Intro) | `King Arthur's World (USA).sfc` |
| Size | 524,288 bytes (4 Mbit), no copier header |
| SHA-1 | `55d037575affe9a1acae30a395bb4680e76a3e0b` |
| CRC32 | `99BD1FE1` |
| Internal title | `King Arthurs World` |
| Mapping | LoROM (map mode `$20`), header at file offset `$7FC0` |
| Cartridge type | `$00`: ROM only, no battery-backed save RAM, no coprocessor |
| Region code | `$01` (North America) |
| Developer code | `$0A` (Jaleco) |
| Version | 1.0 |
| Internal checksum | `$3ED3` (complement `$C12C`), matches the file, so the dump is clean |

No save RAM means the game can't save to the cartridge; it probably uses
passwords *(to verify)*. The port can add real save files on top.

The game checks the checksum and shows a clear message for a wrong version, a
modified ROM, or a different game, instead of crashing. Headered ROMs (an extra
512-byte copier header, common in `.smc` files) should be detected and the header skipped.

## For players

- **Desktop:** the game asks for the ROM file on first launch.
- **Android:** the system file picker opens on first launch.
- **Web:** click "Choose ROM". The browser reads the file **on your own device**.
  Nothing is uploaded, because the site is static files with no server to
  receive anything. The ROM is kept in browser storage so you only pick it once.

You need to dump the ROM from a cartridge you own.

## For developers

### Rules

- `.gitignore` blocks `*.sfc`, `*.smc`, `*.fig`, `*.swc`, `*.bin` and the `rom/` folder.
  Still check `git status` before committing.
- Never commit anything **extracted** from the ROM either: graphics, audio,
  level data, text, or raw disassembly dumps.
- If a ROM is ever committed, don't push. History must be rewritten first.
  If it was already pushed, rewriting history is required, and forks and clones
  may still have it.

### Why not keep the ROM in this repo, even while private?

- If the repo is ever made public, the ROM remains in every past commit.
- GitHub's terms forbid infringing content even in private repos.
- Keeping it out lets this repo go public at any time without cleanup.

### Getting the ROM into a cloud session

Cloud sessions start from a fresh container, so the ROM has to come in each time:

1. **Recommended:** the separate **private** repository
   [`JohanBaskovec/kaw-rom`](https://github.com/JohanBaskovec/kaw-rom), which must
   never be made public. Claude attaches it at session start (`add_repo`), clones it
   to `/home/user/kaw-rom`, and copies the ROM to `rom/kaw.sfc` here.
2. **Alternative:** attach the ROM file to a message in the session.

Locally, put it at `rom/kaw.sfc` (git-ignored).
