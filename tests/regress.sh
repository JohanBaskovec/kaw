#!/bin/bash
# Regression tests (need the ROM, so they run locally / in cloud sessions, not CI):
#  1. frame hashes of the faithful interpreter (-N off) at fixed points, against
#     tests/regress_hashes.txt (recorded from a run verified against MAME)
#  2. translated code: verify mode on every level, no differences allowed
#  3. translated code in normal play (-N on) with random input on every level:
#     must not hang (time limit) or abandon natives (escapes)
#  4. widescreen doesn't change the game: same WRAM with and without it
#  --busy: also verify with random input on every level (slow, ~1 min per level)
# usage: tests/regress.sh [--update | --busy]   (--update only after checking against MAME)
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
levels="24 23 25 22 29 30 31 32 26 1 2 3 4 5 6 7 8 11 12 13 14 15 16 17 18 21"
for level in $levels; do
  if ! "$bin" "$rom" -N verify -l $level -n 1700 $start > "$out/verify_$level.log" 2>&1; then
    echo "level $level: translated code differs from the original (see $out/verify_$level.log)"; fail=1
  fi
done
jobs=$(nproc 2>/dev/null || echo 2)
# 3. normal play with random input (in parallel)
for level in $levels; do
  ( rc=0; timeout 600 "$bin" "$rom" -N on -l $level -n 7000 -R $level $start > "$out/busy_on_$level.log" 2>&1 || rc=$?
    echo $rc > "$out/busy_on_$level.rc" ) &
  while [ "$(jobs -r | wc -l)" -ge "$jobs" ]; do wait -n; done
done
wait
for level in $levels; do
  rc=$(cat "$out/busy_on_$level.rc")
  if [ "$rc" != 0 ]; then echo "level $level: busy run (-N on) failed or hung (exit $rc)"; fail=1; fi
  if grep -q escapes "$out/busy_on_$level.log"; then echo "level $level: natives abandoned:"; grep escapes "$out/busy_on_$level.log"; fail=1; fi
done
[ $fail = 0 ] && echo "busy runs (-N on): OK"
# 4. widescreen is drawing only
for level in 1 25; do
  a=$("$bin" "$rom" -l $level -n 3000 -R $level $start -S 2>/dev/null | grep '^wram')
  b=$("$bin" "$rom" -l $level -n 3000 -R $level $start -S -W 96 2>/dev/null | grep '^wram')
  if [ -z "$a" ] || [ "$a" != "$b" ]; then echo "level $level: widescreen changed the game state ($a / $b)"; fail=1; fi
done
[ $fail = 0 ] && echo "widescreen leaves the game unchanged: OK"
if [ "$1" = "--busy" ]; then
  for level in $levels; do
    ( rc=0; timeout 1800 "$bin" "$rom" -N verify -l $level -n 7000 -R $level $start > "$out/busy_verify_$level.log" 2>&1 || rc=$?
      echo $rc > "$out/busy_verify_$level.rc" ) &
    while [ "$(jobs -r | wc -l)" -ge "$jobs" ]; do wait -n; done
  done
  wait
  for level in $levels; do
    rc=$(cat "$out/busy_verify_$level.rc")
    if [ "$rc" != 0 ]; then echo "level $level: busy verify failed (exit $rc, see $out/busy_verify_$level.log)"; fail=1; fi
  done
  echo "busy verify:"
  grep -h '^verify [0-9A-F]' "$out"/busy_verify_*.log | awk '{calls[$2" "$3]+=$5; bad[$2" "$3]+=$9} END {for (k in calls) printf "  %-36s %8d calls checked, %d with differences\n", k, calls[k], bad[k]}' | sort
fi
echo "verify (all levels):"
grep -h '^verify [0-9A-F]' "$out"/verify_*.log | awk '{calls[$2" "$3]+=$5; bad[$2" "$3]+=$9} END {for (k in calls) printf "  %-36s %6d calls checked, %d with differences\n", k, calls[k], bad[k]}' | sort
[ $fail = 0 ] && echo "REGRESSION TEST PASSED" || { echo "REGRESSION TEST FAILED"; exit 1; }
