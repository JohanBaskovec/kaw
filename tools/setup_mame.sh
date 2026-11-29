#!/bin/bash
# Set up the analysis environment in a fresh (Ubuntu) container:
#   * installs MAME (SNES emulator + debugger, used for tracing)
#   * extracts the 64-byte SPC700 boot ROM that MAME's SNES driver needs from the
#     Snes9x libretro package, into work/mame-roms/snes/spc700.rom (git-ignored)
#   * builds the trace collector
# Afterwards: export MAME_ROMPATH=$PWD/work/mame-roms
set -e
root="$(cd "$(dirname "$0")/.." && pwd)"
if ! [ -x /usr/games/mame ]; then
  apt-get update -q
  DEBIAN_FRONTEND=noninteractive apt-get install -y -q --no-install-recommends mame
fi
mkdir -p "$root/work/mame-roms/snes" "$root/work/deb"
if ! [ -s "$root/work/mame-roms/snes/spc700.rom" ]; then
  ( cd "$root/work/deb" && apt-get download libretro-snes9x >/dev/null 2>&1 && dpkg-deb -x libretro-snes9x_*.deb x )
  python3 -I - "$root" <<'PY'
import glob, sys, zlib
root = sys.argv[1]
so = glob.glob(root + "/work/deb/x/**/snes9x_libretro.so", recursive=True)[0]
b = open(so, "rb").read()
sig = bytes([0xCD, 0xEF, 0xBD, 0xE8, 0x00, 0xC6, 0x1D, 0xD0, 0xFC])
i = b.find(sig)
while i != -1:
    if zlib.crc32(b[i:i + 64]) == 0x44BB3A40:
        open(root + "/work/mame-roms/snes/spc700.rom", "wb").write(b[i:i + 64])
        print("extracted spc700.rom")
        break
    i = b.find(sig, i + 1)
else:
    sys.exit("spc700 IPL not found")
PY
fi
gcc -O2 -o "$root/work/tracecollect" "$root/tools/trace/tracecollect.c"
echo "ready: export MAME_ROMPATH=$root/work/mame-roms"
