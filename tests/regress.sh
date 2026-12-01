#!/bin/bash
# Regression tests (need the ROM, so they run locally / in cloud sessions, not CI):
#  1. frame hashes of the faithful interpreter (-N off) at fixed points, against
#     tests/regress_hashes.txt (recorded from a run verified against MAME)
#  2. translated code: verify mode on every level and through the menus (joypad
#     and mouse), no differences allowed
#  3. translated code in normal play (-N on) with random input on every level:
#     must not hang (time limit) or abandon natives (escapes)
#  4. widescreen doesn't change the game: same WRAM with and without it
#  5. in-game menus (-O): Options changes a setting, pause / resume, pause /
#     main menu / new game, and random play with them (no hangs)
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
# the menu pointer and buttons run only in menus: verify through them, with
# the joypad (Sounds and Army screens, buttons pressed) and the mouse
menu_pad="-i 1160:S -i 1164:- -i 1360:D -i 1440:- -i 1450:U -i 1470:- -i 1480:D -i 1500:R -i 1520:- -i 1540:A -i 1546:- -i 1800:R -i 1830:- -i 1850:A -i 1856:- -i 1900:D -i 1930:- -i 1940:A -i 1946:- -i 2000:D -i 2100:- -i 2110:A -i 2116:- -i 2400:D -i 2420:R -i 2440:- -i 2450:A -i 2456:- -i 2500:A -i 2504:- -i 2600:L -i 2650:D -i 2700:- -i 2710:A -i 2716:-"
menu_mouse="-m -i 1160:A -i 1164:- -i 1360:D -i 1380:- -i 1400:R -i 1420:- -i 1430:L -i 1436:U -i 1450:- -i 1460:D -i 1500:- -i 1510:A -i 1516:- -i 1700:R -i 1760:U -i 1800:- -i 1810:A -i 1816:- -i 1900:L -i 1950:D -i 2000:- -i 2010:A -i 2016:- -i 2200:D -i 2300:R -i 2350:- -i 2360:A -i 2366:-"
menu_click="-m -i 1160:A -i 1164:- -i 1360:DR -i 1380:- -i 1400:A -i 1406:-"
n=0
for m in "$menu_pad" "$menu_mouse" "$menu_click"; do
  n=$((n + 1))
  if ! "$bin" "$rom" -N verify -n 3200 $m > "$out/verify_menus_$n.log" 2>&1; then
    echo "menus run $n: translated code differs from the original (see $out/verify_menus_$n.log)"; fail=1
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
# 5. in-game menus (pointer moves and presses as in docs/MENUS.md); -G presses
# Start until a level runs
r=$("$bin" "$rom" -O -n 1900 -i 1160:S -i 1164:- -i 1360:D -i 1500:- -i 1510:A -i 1514:- -i 1800:A -i 1804:-)
echo "$r" | grep -q "^option 0 = 0" || { echo "menus: Options > Widescreen didn't change the setting"; fail=1; }
r=$("$bin" "$rom" -O -G -n 2120 -i 2000:S -i 2004:-)
echo "$r" | grep -q "screen 61952" || { echo "menus: Start in a level didn't open the pause menu ($r)"; fail=1; }
r=$("$bin" "$rom" -O -G -n 2400 -i 2000:S -i 2004:- -i 2150:A -i 2154:-)
echo "$r" | grep -q "screen -1, in a level 1" || { echo "menus: Resume didn't go back to the level ($r)"; fail=1; }
r=$("$bin" "$rom" -O -G -n 2450 -i 2000:S -i 2004:- -i 2100:D -i 2200:- -i 2210:A -i 2214:-)
echo "$r" | grep -q "screen 0," || { echo "menus: Main menu didn't go back to the main menu ($r)"; fail=1; }
r=$("$bin" "$rom" -O -G -n 3000 -i 2000:S -i 2004:- -i 2100:D -i 2200:- -i 2210:A -i 2214:- -i 2500:S -i 2504:- -i 2700:S -i 2704:- -i 2740:S -i 2744:-)
echo "$r" | grep -q "in a level 1" || { echo "menus: no new game after Main menu ($r)"; fail=1; }
# the mouse: a click on the status bar's last action box pauses; over the
# zoomed view (-V) the pointer reaches the window's corners, beside the status
# bar too (docs/MOUSE.md)
r=$("$bin" "$rom" -O -l 1 -G -M 1600 -n 1900 -i 1610:DR -i 1720:- -i 1750:A -i 1752:-)
echo "$r" | grep -q "screen 61952" || { echo "mouse: the last action box didn't open the pause menu ($r)"; fail=1; }
"$bin" "$rom" -O -l 1 -G -W 64 -V 0.5 -M 1600 -n 2400 -i 1610:L -i 2000:D -i 2300:- -D 2400:"$out/mouse_wide.bin" > /dev/null 2>&1
read -r px py <<< "$(od -An -td2 -j $((0x1FBD)) -N 4 "$out/mouse_wide.bin")"
[ "${px:-0}" -lt -300 ] && [ "${py:-0}" -gt 230 ] || { echo "mouse: the pointer didn't reach the zoomed view's bottom-left corner (at $px $py)"; fail=1; }
for level in 1 14; do
  rc=0; timeout 600 "$bin" "$rom" -O -l $level -n 7000 -R $((level + 100)) $start > "$out/busy_menus_$level.log" 2>&1 || rc=$?
  if [ "$rc" != 0 ]; then echo "level $level: random play with the menus failed or hung (exit $rc)"; fail=1; fi
  if grep -q escapes "$out/busy_menus_$level.log"; then echo "level $level: natives abandoned with the menus"; fail=1; fi
done
[ $fail = 0 ] && echo "in-game menus: OK"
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
