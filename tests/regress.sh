#!/bin/bash
# Regression test: run the headless core with a fixed input script and compare
# frame hashes against tests/regress_hashes.txt (recorded from a run verified
# against MAME). Needs the ROM, so it runs locally / in cloud sessions, not CI.
# usage: tests/regress.sh [--update]
set -e
root="$(cd "$(dirname "$0")/.." && pwd)"
out="$root/work/regress"; mkdir -p "$out"
frames="60 150 300 600 900 1100 1500 2400"
args=""
for f in $(seq 700 40 1300); do args="$args -i $f:S -i $((f+3)):-"; done
for f in $frames; do args="$args -s $f:$out/f$f.png"; done
"$root/build/kaw-headless" "$root/rom/kaw.sfc" -n 2400 $args
( cd "$out" && for f in $frames; do python3 -I -c "
import hashlib,sys
from PIL import Image
im=Image.open('f$f.png').convert('RGB'); print('$f', hashlib.sha256(im.tobytes()).hexdigest()[:16])"; done ) > "$out/hashes.txt"
if [ "$1" = "--update" ]; then cp "$out/hashes.txt" "$root/tests/regress_hashes.txt"; echo "updated"; exit 0; fi
if diff -u "$root/tests/regress_hashes.txt" "$out/hashes.txt"; then echo "REGRESSION TEST PASSED"; else echo "REGRESSION TEST FAILED (frames changed)"; exit 1; fi
