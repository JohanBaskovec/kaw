#!/bin/bash
# Regression tests (need the ROM, so they run locally / in cloud sessions, not CI):
#  1. frame hashes of the faithful interpreter (-N off) at fixed points, against
#     tests/regress_hashes.txt (recorded from a run verified against MAME)
#  2. translated code: verify mode on every level, no differences allowed
# usage: tests/regress.sh [--update]   (--update only after checking against MAME)
set -e
root="$(cd "$(dirname "$0")/.." && pwd)"
bin="$root/build/kaw-headless"; rom="$root/rom/kaw.sfc"
out="$root/work/regress"; mkdir -p "$out"
frames="60 150 300 600 900 1100 1500 2400"
start=""
for f in $(seq 700 40 1300); do start="$start -i $f:S -i $((f+3)):-"; done
args="$start"
for f in $frames; do args="$args -s $f:$out/f$f.png"; done
"$bin" "$rom" -N off -n 2400 $args
( cd "$out" && for f in $frames; do python3 -I -c "
import hashlib
from PIL import Image
im=Image.open('f$f.png').convert('RGB'); print('$f', hashlib.sha256(im.tobytes()).hexdigest()[:16])"; done ) > "$out/hashes.txt"
if [ "$1" = "--update" ]; then cp "$out/hashes.txt" "$root/tests/regress_hashes.txt"; echo "updated"; exit 0; fi
if diff -u "$root/tests/regress_hashes.txt" "$out/hashes.txt"; then echo "frame hashes: OK"
else echo "REGRESSION TEST FAILED (frames changed)"; exit 1; fi

# translated code vs the original, on every level (level order: docs/ROM_ANALYSIS.md)
fail=0
for level in 24 23 25 22 29 30 31 32 26 1 2 3 4 5 6 7 8 11 12 13 14 15 16 17 18 21; do
  if ! "$bin" "$rom" -N verify -l $level -n 1700 $start > "$out/verify_$level.log" 2>&1; then
    echo "level $level: translated code differs from the original (see $out/verify_$level.log)"; fail=1
  fi
done
grep -h '^verify [0-9A-F]' "$out"/verify_*.log | awk '{calls[$2" "$3]+=$5; bad[$2" "$3]+=$9} END {for (k in calls) printf "  %-36s %6d calls checked, %d with differences\n", k, calls[k], bad[k]}' | sort
[ $fail = 0 ] && echo "REGRESSION TEST PASSED" || { echo "REGRESSION TEST FAILED"; exit 1; }
