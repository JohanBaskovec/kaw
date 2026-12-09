#!/bin/bash
# Regression tests (need the ROM, so they run locally / in cloud sessions, not CI):
#  1. frame hashes of the faithful interpreter (-N off) at fixed points, against
#     tests/regress_hashes.txt (recorded from a run verified against MAME); also
#     hero mode's sheet of animations (kaw-hero, line "hero"), its renderer
#     against the game's frame (at least 84% of the play area the same, 85%
#     with the sprites), a scripted match run twice (the same hash; the
#     music plays), movement (slopes, ladders, planks: the feet's height at
#     given steps of two scripted runs), combat (a scripted knight kills the
#     other king and wins; another dies at the king and comes back at his
#     tent), and the game as a front end runs it (its set-up screen, line
#     "hero_setup"; Start, Esc back, Quit)
#  2. translated code: verify mode on every level and through the menus (joypad
#     and mouse; the Password and Army screens' buttons), no differences allowed
#  3. translated code in normal play (-N on) with random input on every level:
#     must not hang (time limit) or abandon natives (escapes)
#  4. widescreen doesn't change the game: same WRAM with and without it
#  5. in-game menus (-O): Options changes a setting, pause / resume, pause /
#     main menu / new game, the mouse's pause and whole-window pointer, and
#     random play with the menus (no hangs)
#  6. mouse & keyboard controls (-K / -k, src/game/rts.c): the tent and the
#     status bar recruit troops, a click selects, a right click walks to the
#     point, the camera keys / edges / drag and Space, the pause key, menus;
#     pathfinding (src/game/path.c): ladders, the arch over the water, safe and
#     fatal drops, refusals, the turn, an enemy on the way
#  7. recorded playthroughs (tests/recordings/*.inp, docs/EXPLORE.md): the
#     replay (-N off) reaches the recorded state; the same replay in verify
#     mode (every translated call checked) has no difference and keeps the
#     original's timing frame for frame: WRAM as the joypad is latched, every
#     1000 reads, is the same as the replay's (-P)
#  8. forced rare paths (tests/forced.txt): branches play never takes, forced
#     with sandbox commands, pass verify mode
#  9. no interpreter in normal play: the runs of 3 and 5, the title, menus
#     and attract demo with natives on (-N on) step no original instruction
#     (their CPU traces, -t, stay empty); the recordings too, replayed in
#     5-second stretches with natives on (kaw-explore -u: a replay of a
#     whole recording with natives on loses the recording's timing within
#     seconds and plays another game), frame waits aside
# The runs are independent: they go through one pool, as many at a time as
# there are CPUs, and are checked once all have finished (~30 min on 4 CPUs).
#  --quick [LEVEL...]: only 1 and 2, on the given levels (default 1 6 14) and
#     the menus (~1 min): for iterating; run the full set before pushing
#  --busy: also verify with random input on every level (slow, ~1 min per level)
#  --forced: only 8
#  --update: record new frame hashes (only after checking against MAME)
# KAW_BUILD=DIR: the binaries from another build (e.g. a coverage build);
# KAW_REGRESS_OUT=DIR: where the runs' output goes (default work/regress).
# usage: tests/regress.sh [--update | --busy | --forced | --quick [LEVEL...]]
set -e
root="$(cd "$(dirname "$0")/.." && pwd)"
build="${KAW_BUILD:-$root/build}"
bin="$build/kaw-headless"; rom="$root/rom/kaw.sfc"
out="${KAW_REGRESS_OUT:-$root/work/regress}"; mkdir -p "$out"
rm -f "$out"/*.log "$out"/*.rc "$out"/*.out
mode="${1:-}"
levels="24 23 25 22 29 30 31 32 26 1 2 3 4 5 6 7 8 11 12 13 14 15 16 17 18 21"
if [ "$mode" = "--quick" ]; then shift; levels="${*:-1 6 14}"; fi
start=""
for f in $(seq 700 40 1300); do start="$start -i $f:S -i $((f+3)):-"; done
jobs=$(nproc 2>/dev/null || echo 2)

# one run in the pool: run NAME TIMEOUT ARGS... (output in $out/NAME.out, exit
# code in $out/NAME.rc)
run() {
  local name=$1 limit=$2; shift 2
  ( rc=0; timeout "$limit" "$bin" "$rom" "$@" > "$out/$name.out" 2>&1 || rc=$?; echo $rc > "$out/$name.rc" ) &
  while [ "$(jobs -r | wc -l)" -ge "$jobs" ]; do wait -n || true; done
}
run_explore() {      # the same with kaw-explore
  local name=$1 limit=$2; shift 2
  ( rc=0; timeout "$limit" "$explore" "$rom" "$@" > "$out/$name.out" 2>&1 || rc=$?; echo $rc > "$out/$name.rc" ) &
  while [ "$(jobs -r | wc -l)" -ge "$jobs" ]; do wait -n || true; done
}
explore="$build/kaw-explore"
rc_of() { cat "$out/$1.rc" 2>/dev/null || echo missing; }
# a run's CPU trace (9: original code run with natives on), at most 100 lines
tr() { echo "-t $out/$1.trace -T 100"; }

# 8. forced rare paths: one run per line of tests/forced.txt (NAME LEVEL
# FRAMES NATIVE ARGS...), checked by forced_check
forced_runs() {
  local name level frames native args
  while read -r name level frames native args; do
    case "$name" in ""|"#"*) continue;; esac
    case "$level" in
      -) run forced_$name 900 -N verify -n "$frames" $start $args;;
      *.inp) [ -x "$explore" ] && run_explore forced_$name 1800 -o "$out/forced_$name" -I "$root/tests/forced/$level" -t 0 -a -v 1500;;
      *) run forced_$name 900 -N verify -l "$level" -n "$frames" -R "$level" $start $args;;
    esac
  done < "$root/tests/forced.txt"
}
forced_check() {
  local name level frames native args n=0 bad=0
  while read -r name level frames native args; do
    case "$name" in ""|"#"*) continue;; esac
    n=$((n + 1))
    case "$level" in *.inp) if [ ! -x "$explore" ]; then echo "forced $name: skipped (no kaw-explore)"; continue
      elif ! grep -q "(0 not, out of time): 0 with differences" "$out/forced_$name/verify.txt" 2>/dev/null; then
        echo "forced $name: translated code differs from the original, or not all checked (see $out/forced_$name/verify.txt)"; bad=1; continue; fi;; esac
    if [ "$(rc_of forced_$name)" != 0 ]; then
      echo "forced $name: translated code differs from the original, or the run failed (see $out/forced_$name.out)"; bad=1
    elif [ "$native" != - ] && ! grep -Eq "^verify $native [a-z0-9_]+ +calls +[0-9]+ +verified +[1-9][0-9]* +mismatches 0" "$out/forced_$name.out"; then
      echo "forced $name: native $native never checked"; bad=1
    fi
  done < "$root/tests/forced.txt"
  [ $bad = 0 ] && echo "forced rare paths: OK ($n runs)" || fail=1
}
if [ "$mode" = "--forced" ]; then
  forced_runs; wait; fail=0; forced_check
  [ $fail = 0 ] && echo "REGRESSION TEST (FORCED) PASSED" || { echo "REGRESSION TEST (FORCED) FAILED"; exit 1; }
  exit 0
fi

# 1. frame hashes (in the pool too)
frames="60 150 300 600 900 1100 1500 2400"
shots=""
for f in $frames; do shots="$shots -s $f:$out/f$f.png"; done
run frames 300 -N off -n 2400 $start $shots
# hero mode's graphics (docs/MODES.md): every role's animations, and level 2
# drawn by our renderer next to the game's frame
hero="$build/kaw-hero"
if [ -x "$hero" ]; then
  hp="-i 0:R -i 200:RJ -i 205:R -i 400:L -i 520:LJ -i 524:- -i 600:R"   # (runs, jumps, turns, stops)
  hm1="-i 0:R -i 669:- -i 678:W -i 733:- -i 738:R -i 895:- -i 906:D"     # (into the valley, up a ladder, across the walkway, down the other)
  hm2="-i 0:R -i 206:- -i 231:J -i 266:- -i 291:DJ -i 293:- -i 321:J -i 356:- -i 366:P -i 368:-"   # (up through a plank, onto it, down through it; up again, down by the drop key)
  hf1="-n 1 -i 0:R -i 1537:RA -a 1537:-30,0"   # (past the red king to the corner, striking back at him: he dies)
  hf2="-n 1 -i 0:R -i 1435:RA -a 1435:30,0"    # (striking ahead, past him: he kills the knight, who comes back)
  ha1="-n 2 -i 5:E -i 7:- -i 9:R -i 11:- -i 13:J -i 15:- -i 20:R -i 1447:- -i 1469:A -i 1509:- -i 1539:S -i 1541:- -a 1459:100,-10"   # (the archer from the wheel: a shot, a volley)
  ha2="-i 5:E -i 7:- -a 9:0,-30 -i 12:J -i 14:- -a 16:- -i 30:S -i 32:- -i 60:E -i 62:- -i 64:R -i 65:- -i 66:R -i 67:- -i 70:J -i 72:- -i 80:S -i 120:-"   # (the wheel by the aim: the barrel man, no lunge; back to the knight by the keys: the lunge held, let go)
  hs1="-r 30:o -r 60:-120,0 -r 75:- -r 100:-120,0 -r 150:- -r 200:120,0 -r 204:80,-90 -r 208:- -r 250:120,0 -r 290:0,-120 -r 300:-"   # (the right stick: a circle slashes at its first eighth; a short pull does nothing; pulled, held, let go: a lunge the other way; a quick eighth of a turn from right to up-right: a slash along its middle; wound up, then swept: a slash, no lunge)
  sm="-i 5:E -i 7:- -i 9:R -i 11:- -i 13:R -i 15:- -i 17:J -i 19:-"   # (the shield man from the wheel)
  sh1="-n 1 $sm -i 20:R -i 1539:RJ -i 1551:RA -a 1551:30,0 -i 1563:A -i 1781:- -i 1831:S -i 1834:-"   # (jumps at the red king with his shield up: blocks his blows; down: hit; a bash)
  sh2="-n 2 $sm -i 47:A -a 47:30,0 -q 9 -x 1/0:L -x 1/47:- -x 9/0:L -x 9/1407:- -x 9/1417:A -y 9/1417:-100,-20 -x 9/1462:-"   # (the red archer shoots at him kneeling: blocked)
  sh3="-n 2 $sm -i 30:A -a 30:30,0 -i 156:- -q 1 -x 1/60:LJ -x 1/62:J -x 1/78:-"   # (a teammate jumps onto his back, and is let down)   # (the right stick: a circle slashes; pulled left and let go, a lunge to the right)
  bb="-i 5:E -i 7:- -i 9:L -i 11:- -i 13:J -i 15:-"   # (the builder from the wheel)
  aw="$bb -i 20:R -i 146:- -a 156:28,6 -i 158:A -i 160:- -a 196:28,-10 -i 198:A -i 200:- -i 206:L -i 227:-"   # (the builder walls himself in, two blocks high: the AI knight comes all the same)
  bm="-i 5:E -i 7:- -i 9:L -i 11:- -i 13:L -i 15:- -i 17:J -i 19:-"   # (the barrel man)
  bd1="$bb -i 20:R -i 215:- -i 222:A -i 224:- -i 272:Q -i 273:A -a 272:-9,0 -i 275:- -i 312:U -i 362:R -i 376:- -i 396:S -a 396:-30,20 -i 398:- -z 8/416:362,352 -x 8/418:A -y 8/418:-30,0 -x 8/536:-"   # (a wall, a ladder against the ledge: up it and onto the ledge; the hammer knocks the ladder down; a red knight's slashes break the wall)
  bd2="$bb -i 20:R -i 215:- -r 232:-90,0 -r 262:- -r 322:o"   # (the right stick: held left and let go builds there; a circle, the hammer)
  bk1="-q 8 $bm -i 20:R -i 210:- -i 220:A -i 222:- -i 240:A -i 242:- -i 260:A -i 262:- -i 270:L -i 283:- -i 303:S -a 302:30,0 -i 305:- -z 8/373:345,352"   # (two barrels stacked, the top one picked up; a short keg: it breaks the barrel and hurts a red hero near)
  bk2="$bm -i 20:R -i 210:- -r 230:100,0 -r 250:- -r 320:o"   # (the right stick: let go puts a barrel; a circle throws a keg)
  wm="-i 5:E -i 7:- -i 9:R -i 11:- -i 13:R -i 15:- -i 17:R -i 19:- -i 21:J -i 23:-"   # (the white mage from the wheel)
  dm="-i 5:E -i 7:- -i 9:L -i 11:- -i 13:L -i 15:- -i 17:L -i 19:- -i 21:J -i 23:-"   # (the dark mage)
  wm1="-n 8 -q 8 $wm -z 0/40:880,376 -z 7/40:840,376 -z 8/40:900,376 -x 8/50:A -y 8/50:-30,0 -x 8/52:- -i 70:A -a 70:- -i 72:- -i 100:2 -i 102:- -z 0/115:880,376 -z 8/115:900,376 -x 8/120:A -x 8/122:- -i 160:3 -i 162:- -z 7/170:885,376 -z 8/170:900,376 -x 7/180:A -y 7/180:30,0 -x 7/182:- -i 200:1 -a 200:60,0 -i 202:-"   # (a red knight hits him: he heals; warded, half the blow; a rallied teammate hits harder; a blink)
  dk1="-n 2 -q 8 $dm -z 0/40:880,376 -z 8/40:940,376 -i 60:A -a 60:60,0 -i 62:- -z 8/110:940,376 -i 120:1 -i 122:- -z 8/170:940,376 -i 180:3 -i 182:- -x 8/200:R -x 8/240:- -z 8/290:940,376 -i 300:2 -i 302:-"   # (a fireball, lightning, a hex (the red knight runs slowly), an ember cloud, at a red knight)
  dk2="$dm -z 0/40:880,376 -i 60:A -a 60:40,-50 -i 62:- -a 63:- -z 0/600:920,376 -i 610:W -i 700:-"   # (a fireball sets the ladder alight: burnt, it can't be climbed)
  dk3="$dm -z 0/40:880,376 -r 60:100,-20 -r 80:- -r 150:o"   # (the right stick: let go throws a fireball; a circle casts lightning)
  ( rc=0; "$hero" "$rom" sheet 2 "$out/hero_sheet.png" > "$out/hero_sheet.out" 2>&1 &&
    "$hero" "$rom" compare 2 "$out/hero_cmp.png" > "$out/hero_cmp.out" 2>&1 &&
    "$hero" "$rom" play 900 "$out/hero_play1.png" $hp > "$out/hero_play1.out" 2>&1 &&
    "$hero" "$rom" play 900 "$out/hero_play2.png" $hp > "$out/hero_play2.out" 2>&1 &&
    "$hero" "$rom" play 967 "$out/hero_move1.png" -v 1 $hm1 > "$out/hero_move1.out" 2>&1 &&
    "$hero" "$rom" play 391 "$out/hero_move2.png" -v 1 $hm2 > "$out/hero_move2.out" 2>&1 &&
    "$hero" "$rom" play 2100 "$out/hero_fight1.png" -v 20 $hf1 > "$out/hero_fight1.out" 2>&1 &&
    "$hero" "$rom" play 2300 "$out/hero_fight2.png" -v 20 $hf2 > "$out/hero_fight2.out" 2>&1 &&
    "$hero" "$rom" play 1620 "$out/hero_archer.png" -v 30 $ha1 > "$out/hero_archer.out" 2>&1 &&
    "$hero" "$rom" play 150 "$out/hero_wheel.png" -v 2 $ha2 > "$out/hero_wheel.out" 2>&1 &&
    "$hero" "$rom" play 340 "$out/hero_stick.png" -v 2 $hs1 > "$out/hero_stick.out" 2>&1 &&
    "$hero" "$rom" play 1910 "$out/hero_shield1.png" -v 10 $sh1 > "$out/hero_shield1.out" 2>&1 &&
    "$hero" "$rom" play 1550 "$out/hero_shield2.png" -v 50 $sh2 > "$out/hero_shield2.out" 2>&1 &&
    "$hero" "$rom" play 210 "$out/hero_shield3.png" -v 5 $sh3 > "$out/hero_shield3.out" 2>&1 &&
    "$hero" "$rom" route 60,352 1990,352 > "$out/hero_route1.out" 2>&1 &&
    "$hero" "$rom" route 880,376 1000,304 > "$out/hero_route2.out" 2>&1 &&
    "$hero" "$rom" route 1600,352 1700,328 > "$out/hero_route3.out" 2>&1 &&
    "$hero" "$rom" play 3600 "$out/hero_ai1.png" -n 1 -A 1 -p 600 > "$out/hero_ai1.out" 2>&1 &&
    "$hero" "$rom" play 1800 "$out/hero_ai8.png" -n 8 -A 2 -v 100000 > "$out/hero_ai8.out" 2>&1 &&
    "$hero" "$rom" play 1800 "$out/hero_ai8b.png" -n 8 -A 2 > "$out/hero_ai8b.out" 2>&1 &&
    "$hero" "$rom" play 2400 "$out/hero_aiwall.png" -n 1 -A 1 $aw > "$out/hero_aiwall.out" 2>&1 &&
    "$hero" "$rom" play 4800 "$out/hero_aitower.png" -n 1 -A 1 -W 60,42 -W 60,40 -W 60,38 -W 60,36 > "$out/hero_aitower.out" 2>&1 &&
    "$hero" "$rom" play 400 "$out/hero_aibuild.png" -n 3 -A 1 > "$out/hero_aibuild.out" 2>&1 &&
    "$hero" "$rom" play 3200 "$out/hero_airole.png" -n 3 -A 1 -R 9,0 -R 10,0 -p 3200 > "$out/hero_airole.out" 2>&1 &&
    "$hero" "$rom" play 556 "$out/hero_build1.png" -v 10 $bd1 > "$out/hero_build1.out" 2>&1 &&
    "$hero" "$rom" play 372 "$out/hero_build2.png" -v 1 $bd2 > "$out/hero_build2.out" 2>&1 &&
    "$hero" "$rom" play 440 "$out/hero_barrel1.png" -v 10 $bk1 > "$out/hero_barrel1.out" 2>&1 &&
    "$hero" "$rom" play 490 "$out/hero_barrel2.png" -v 1 $bk2 > "$out/hero_barrel2.out" 2>&1 &&
    "$hero" "$rom" play 260 "$out/hero_white.png" -v 10 $wm1 > "$out/hero_white.out" 2>&1 &&
    "$hero" "$rom" play 500 "$out/hero_dark1.png" -v 10 $dk1 > "$out/hero_dark1.out" 2>&1 &&
    "$hero" "$rom" play 720 "$out/hero_dark2.png" -v 20 $dk2 > "$out/hero_dark2.out" 2>&1 &&
    "$hero" "$rom" play 720 "$out/hero_dark2c.png" -v 20 $(echo "$dk2" | sed 's/-i 60:A/-i 60:-/') > "$out/hero_dark2c.out" 2>&1 &&
    "$hero" "$rom" play 260 "$out/hero_dark3.png" -v 1000 $dk3 > "$out/hero_dark3.out" 2>&1 &&
    "$hero" "$rom" app "$out/hero_setup.png" -s 200 -k 3:U -k 5:- -k 7:U -k 9:- -k 11:U -k 13:- -k 15:R -k 17:- > "$out/hero_app1.out" 2>&1 &&
    "$hero" "$rom" app "$out/hero_app2.png" -s 300 -k 5:O -k 7:- -k 200:B -k 202:- -k 250:O -k 252:- > "$out/hero_app2.out" 2>&1 &&
    "$hero" "$rom" app "$out/hero_app3.png" -s 300 -k 5:B > "$out/hero_app3.out" 2>&1 || rc=$?; echo $rc > "$out/hero.rc" ) &
fi

# the runs, longest first
if [ "$mode" != "--quick" ]; then
  # 7. recordings
  for r in "$root"/tests/recordings/*.inp; do
    n=$(basename "$r" .inp)
    run rec_verify_$n 5400 -N verify -I "$r" -Q -P 1000
    run rec_$n 900 -N off -I "$r" -S -P 1000
    [ -x "$explore" ] && run_explore noint_rec_$n 1800 -o "$out/noint_rec_$n" -I "$r" -t 0 -u
  done
  forced_runs
  # the attract demo (the title left alone): its input script played to its
  # end (04:C24F), back to the title (0E:E499); the demo carries a ram (0D:FB91)
  run verify_demo 900 -N verify -n 10500
  # (9: each with a CPU trace of the original code it runs, which must stay empty)
  for level in $levels; do run busy_on_$level 600 -N on -l $level -n 7000 -R $level $start $(tr busy_on_$level); done
  # the SNES Mouse in levels with random input (clicks on every row of the screen)
  for level in 1 12; do run busy_mouse_$level 600 -N on -l $level -n 5000 -R $level $start -M 1600 $(tr busy_mouse_$level); done
  for level in 1 14; do run busy_menus_$level 600 -O -l $level -n 7000 -R $((level + 100)) $start $(tr busy_menus_$level); done
  # the title, the attract demo, the menus (joypad and mouse) with natives on
  run noint_demo 600 -N on -n 10500 $(tr noint_demo)
fi
# 2. verify through the menus: the joypad (Sounds and Army screens, buttons
# pressed, the music one up) and the mouse
menu_pad="-i 1160:S -i 1164:- -i 1360:D -i 1440:- -i 1450:U -i 1470:- -i 1480:D -i 1500:R -i 1520:- -i 1540:A -i 1546:- -i 1800:R -i 1830:- -i 1850:A -i 1856:- -i 1900:D -i 1930:- -i 1940:A -i 1946:- -i 2000:D -i 2100:- -i 2110:A -i 2116:- -i 2400:D -i 2420:R -i 2440:- -i 2450:A -i 2456:- -i 2500:A -i 2504:- -i 2600:L -i 2650:D -i 2700:- -i 2710:A -i 2716:- -i 2720:D -i 2745:L -i 2757:- -i 2800:A -i 2806:-"
menu_mouse="-m -i 1160:A -i 1164:- -i 1360:D -i 1380:- -i 1400:R -i 1420:- -i 1430:L -i 1436:U -i 1450:- -i 1460:D -i 1500:- -i 1510:A -i 1516:- -i 1700:R -i 1760:U -i 1800:- -i 1810:A -i 1816:- -i 1900:L -i 1950:D -i 2000:- -i 2010:A -i 2016:- -i 2200:D -i 2300:R -i 2350:- -i 2360:A -i 2366:-"
menu_click="-m -i 1160:A -i 1164:- -i 1360:DR -i 1380:- -i 1400:A -i 1406:-"
run verify_menus_1 900 -N verify -n 3200 $menu_pad
run verify_menus_2 900 -N verify -n 3200 $menu_mouse
run verify_menus_3 900 -N verify -n 3200 $menu_click
if [ "$mode" != "--quick" ]; then
  run noint_menus_pad 600 -N on -n 3200 $menu_pad $(tr noint_menus_pad)
  run noint_menus_mouse 600 -N on -n 3200 $menu_mouse $(tr noint_menus_mouse)
fi
# the Password screen (a character's button, Done) and the Army screen's Exit
# (menu buttons 0E:EBA9, EB93, ECF7, EBBA, EC23)
run verify_menus_4 900 -N verify -n 2300 -i 1160:S -i 1164:- -i 1360:D -i 1385:- -i 1390:A -i 1396:- -i 1660:U -i 1680:- -i 1700:A -i 1706:- -i 1720:D -i 1740:- -i 1760:A -i 1766:-
run verify_menus_5 900 -N verify -n 2000 -i 1160:S -i 1164:- -i 1360:D -i 1410:- -i 1420:A -i 1426:- -i 1700:A -i 1706:-
# the Sounds screen's buttons, each pressed (the pointer put on it: sandbox
# "pointer"): the effect down (twice: round), up, Play; the tune down, up,
# Play; Surround and Game Music, twice each
snd=""; f=1650
for b in 76:132 76:132 58:132 40:132 76:84 58:84 40:84 190:52 190:52 82:52 82:52; do snd="$snd -e $f:pointer:$b -i $((f+2)):A -i $((f+6)):-"; f=$((f+40)); done
run verify_menus_6 900 -N verify -n $((f+20)) -i 1160:S -i 1164:- -i 1360:D -i 1440:- -i 1450:U -i 1470:- -i 1480:D -i 1500:R -i 1520:- -i 1540:A -i 1546:- $snd
[ "$mode" != "--quick" ] && run verify_mouse_12 900 -N verify -l 12 -n 5000 -R 12 $start -M 1600
# the right button held at the screen's edges (the original edge scroll, 04:BB5B)
[ "$mode" != "--quick" ] && run verify_mouse_edges 900 -N verify -l 1 -n 3300 $start -M 1600 -i 1700:B -i 1702:BL -i 1900:BR -i 2300:BU -i 2450:BD -i 2750:BUL -i 2950:BDR -i 3200:-
# the original pause (Start in a level, menus layer off): dims, waits for Start, brightens
run verify_pause 900 -N verify -l 1 -n 2500 -i 900:S -i 904:- -i 1400:S -i 1404:- -i 1900:S -i 1904:- -i 2200:S -i 2204:-
# the attract demo ended by a button (on to the main menu)
run verify_demo_button 900 -N verify -n 4400 -i 3980:A -i 3984:-
# 2. verify a unit on a hook (0E:BA38): on Cavern 1 the king moved onto the
# hook is carried (0E:C630), and up lets go (play rarely gets there)
run verify_hook 900 -N verify -l 5 -G -g 899 -e 1605:noenemies -e 1700:move:091D:1288:166 -e 1700:walk:091D:0 -i 1900:U -i 1910:- -n 2200
# 2. verify units in Cloud World 1's snake pipes (0E:A703, A786): the king
# walks into a pipe's mouth, rides it (turned at its corners) and comes out
# at its other end, walking right from one pipe and left from the other
run verify_snake_r 900 -N verify -l 12 -G -g 899 -e 1605:noenemies -e 1700:move:091D:60:48 -e 1700:walk:091D:-1 -e 1990:list -n 2000
run verify_snake_l 900 -N verify -l 12 -G -g 899 -e 1605:noenemies -e 1700:move:091D:460:88 -e 1700:walk:091D:-1 -e 2140:list -n 2150
# 2. verify on every level (level order: docs/ROM_ANALYSIS.md)
for level in $levels; do run verify_$level 900 -N verify -l $level -n 1700 $start; done
# 2. verify the units' actions (src/game/actions.c), with the joypad (verify
# mode has no mouse & keyboard layer): on level 1 a troop of builders from the
# tent (X, B), its box chosen (A + right steps it, from the ladder's), run (B);
# the troop walks left from the tent. Frames from T, A first (out of a pause
# -G may leave on); no enemies; each run's outcome is checked below.
# -g: the frames are counted from where -G gets into the level (899 in verify
# mode, 882 with -O: the frames these runs were made with), so translated code
# that makes the way in a frame shorter doesn't move the inputs in the level.
T=2300
at() { echo $((T + $1)); }
act_rec="-l 1 -G -g 899 -i $(at -500):A -i $(at -490):- -e $(at -395):noenemies -i $(at -300):X -i $(at -296):- -i $(at -250):B -i $(at -246):-"
act_box() { local n=$1 t=100 a=""; for ((i=0;i<n;i++)); do a="$a -i $(at $t):AR -i $(at $((t+4))):-"; t=$((t+10)); done; echo "$a -i $(at $t):B -i $(at $((t+4))):-"; }
run verify_act_catapult 900 -N verify $act_rec $(act_box 3) -i $(at 300):U -i $(at 303):- -i $(at 320):U -i $(at 323):- -i $(at 400):D -i $(at 403):- -i $(at 500):B -i $(at 504):- -e $(at 1190):catapults -n $(at 1200)
run verify_act_catapult_left 900 -N verify $act_rec $(act_box 3) -e $(at 700):catapults:leave -e $(at 1090):catapults -e $(at 1290):catapults -n $(at 1300)
act_pick() { local n=$1 d=${2:-R} t=-250 a="-l 1 -G -g 899 -i $(at -500):A -i $(at -490):- -e $(at -395):noenemies -e $(at -390):army:5,5,5,5,5,5,5 -i $(at -300):X -i $(at -296):-"; for ((i=0;i<n;i++)); do a="$a -i $(at $t):$d -i $(at $((t+4))):-"; t=$((t+20)); done; echo "$a -i $(at $((t+20))):B -i $(at $((t+24))):- -e $(at 90):peek:721:1"; }
# (spells: 5 of each in stock, 7F:FF21 + spell; a caster casts once and leaves: a run per spell; their box starts at 1)
spells=""; for i in 0 2 4 6 8 10 12 14 16 18; do spells="$spells -e $(at -380):poke:$(printf '7FFF%02X' $((0x21 + i))):5"; done
# (two enemy soldiers on screen when the spell is cast, for the spells on enemies: 0E:98EF, 0E:9989)
spells="$spells -e $(at 96):spawn:0504:1880:320 -e $(at 96):spawn:0504:1960:320"
run verify_act_class0 900 -N verify $(act_pick 1 L) $(act_box 3) -n $(at 900)
for i in 0 1 2; do run verify_act_spell5_$i 900 -N verify $(act_pick 4) $spells $(act_box $i) -n $(at 700); done
for i in 0 1 2 3 4; do run verify_act_spell6_$i 900 -N verify $(act_pick 5) $spells $(act_box $i) -n $(at 700); done
run verify_act_archers 900 -N verify $(act_pick 2) $(act_box 3) -i $(at 400):AR -i $(at 404):- -i $(at 420):B -i $(at 424):- -i $(at 700):AR -i $(at 704):- -i $(at 720):B -i $(at 724):- -n $(at 1000)
run verify_act_class2 900 -N verify $(act_pick 1) $(act_box 3) -n $(at 600)
run verify_act_class4 900 -N verify $(act_pick 3) $(act_box 3) -n $(at 900)
run verify_act_king 900 -N verify -l 1 -G -g 899 -i $(at -500):A -i $(at -490):- -e $(at -395):noenemies $(act_box 2) -i $(at 130):B -i $(at 134):- -n $(at 400)
run verify_act_ladder 900 -N verify $act_rec $(act_box 0) -e $(at 990):tiles:1800:1990:312:343 -n $(at 1000)
run verify_act_barrels 900 -N verify $act_rec $(act_box 6) -e $(at 3190):list -n $(at 3200)
run verify_act_tent 900 -N verify $act_rec -e $(at -10):pole:1830:328 $(act_box 4) -e $(at 1590):peek:E6:1 -n $(at 1600)
run verify_act_home 900 -N verify $act_rec $(act_box 2) -e $(at 1490):peek:721:1 -n $(at 1500)
run verify_act_door 900 -N verify $act_rec -e $(at -10):movetroop:0:412:344:3 $(act_box 5) -i $(at 200):L -i $(at 204):- -e $(at 1190):doors -n $(at 1200)
if [ "$mode" != "--quick" ]; then
  # 4. widescreen is drawing only
  for level in 1 25; do
    run wide_off_$level 300 -l $level -n 3000 -R $level $start -S
    run wide_on_$level 300 -l $level -n 3000 -R $level $start -S -W 96
  done
  # 5. in-game menus (pointer moves and presses as in docs/MENUS.md); -G
  # presses Start until a level runs
  run menu_option 300 -O -n 1900 -i 1160:S -i 1164:- -i 1360:D -i 1500:- -i 1505:U -i 1509:- -i 1560:A -i 1564:- -i 1800:A -i 1804:-
  run menu_pause 300 -O -G -g 882 -n 2120 -i 2000:S -i 2004:-
  run menu_resume 300 -O -G -g 882 -n 2400 -i 2000:S -i 2004:- -i 2150:A -i 2154:-
  run menu_main 300 -O -G -g 882 -n 2450 -i 2000:S -i 2004:- -i 2100:D -i 2200:- -i 2210:A -i 2214:-
  run menu_new_game 300 -O -G -g 882 -n 3000 -i 2000:S -i 2004:- -i 2100:D -i 2200:- -i 2210:A -i 2214:- -i 2500:S -i 2504:- -i 2700:S -i 2704:- -i 2740:S -i 2744:-
  # the mouse: a click on the status bar's last action box pauses; over the
  # zoomed view (-V) the pointer reaches the window's corners, beside the
  # status bar too (docs/MOUSE.md)
  run mouse_pause 300 -O -l 1 -G -g 882 -M 1600 -n 1900 -i 1610:DR -i 1720:- -i 1750:A -i 1752:-
  run mouse_wide 300 -O -l 1 -G -g 882 -W 64 -V 0.5 -M 1600 -n 2400 -i 1610:L -i 2000:D -i 2300:- -D 2400:"$out/mouse_wide.bin"
  # 6. level 1: the king at x 2014 by the tent (screen 222, 108), camera 1792
  # (the level's right end); the tent at screen 195, 100; the status bar's
  # fourth box (the troop type) at 128, 208
  rts="-O -l 1 -G -g 882 -K 1600 -k 1600:128:90:-"
  recruit="-k 1620:195:100:L -k 1624:195:100:- -k 1680:128:208:- -k 1700:128:208:L -k 1704:128:208:-"
  run rts_recruit 300 $rts $recruit -n 2000
  run rts_select 300 $rts $recruit -k 2000:230:122:- -k 2010:230:122:L -k 2014:230:122:- -n 2050
  # unit picking (the tent's panel, open from ~1960 on, with the troop out):
  # a click on the king, one while the panel still opens, the tent again, and
  # the status bar's own unit icon each leave it, the bar showing the actions
  pick="-k 1900:195:100:L -k 1904:195:100:-"
  run rts_pick_king 300 $rts $recruit $pick -k 1975:230:122:- -k 1980:230:122:L -k 1984:230:122:- -n 2100
  run rts_pick_early 300 $rts $recruit $pick -k 1915:230:122:- -k 1918:230:122:L -k 1922:230:122:- -n 2100
  run rts_pick_tent 300 $rts $recruit $pick -k 1975:195:100:- -k 1980:195:100:L -k 1984:195:100:- -n 2100
  run rts_pick_bar 300 $rts $recruit $pick -k 1970:200:178:- -k 1975:200:178:L -k 1979:200:178:- -n 2150
  run rts_path 300 $rts -k 1700:150:108:R -k 1704:150:108:- -n 1760
  # pathfinding (docs/PATHFINDING.md), level 1 without enemies (sandbox orders = right clicks)
  pf="$rts -e 1605:noenemies"
  run pf_ladder 300 $pf -e 1620:order:091D:1820:400 -n 2700
  run pf_bridge 300 $pf -e 1620:move:091D:1620:296 -e 1640:order:091D:1420:300 -n 2700
  run pf_water 300 $pf -e 1620:move:091D:1620:296 -e 1640:order:091D:1530:340 -n 1800
  run pf_rock 300 $pf -e 1640:order:091D:1900:370 -n 1660
  # the zoomed view (zoom 0.6, widescreen) with the free camera stays put while the king walks
  run zoom_still 300 -O -W 64 -l 1 -G -g 882 -K 1600 -k 1600:192:90:- -e 1605:noenemies -e 1620:move:091D:1620:296 -k 1700:192:90:a -k 1704:192:90:- -e 1720:order:091D:1420:300 -Z 0.6:1730:$out/zoom_still1.png -Z 0.6:2000:$out/zoom_still2.png -n 2001
  run pf_drop 300 $pf -e 1610:floor:1500:1699:312 -e 1610:floor:1700:1950:344 -e 1620:move:091D:1650:296 -e 1640:order:091D:1800:330 -n 2600
  run pf_fatal 300 $pf -e 1610:floor:1500:1699:312 -e 1610:floor:1700:1950:368 -e 1620:move:091D:1650:296 -e 1640:order:091D:1800:350 -n 1660
  run pf_turn 300 $pf $recruit -e 1990:order:1995:1960:330 -n 2500
  run pf_enemy 300 $pf -e 1620:move:091D:1620:296 -e 1625:spawn:0504:1585:296 -e 1640:order:091D:1420:300 -n 3000 -e 1798:list
  # builders (the status bar's second box) put by the 2-tile hole over the
  # deadly tiles at x 1144-1159, halted; their barrels (the fifth box) placed
  # on it (build.c: the ghost snaps to the hole): they walk to a place before
  # it, then with the action on fill it (a builder per column); the action
  # ends and the others halt at its edge; an order then takes them across.
  # Without it an order over it is refused
  recruit_b="-k 1620:195:100:L -k 1624:195:100:- -k 1680:64:208:- -k 1700:64:208:L -k 1704:64:208:-"
  builders="-k 1620:195:100:L -k 1624:195:100:- -k 1680:64:208:- -k 1700:64:208:L -k 1704:64:208:-"
  for u in 1995:1180 1919:1196 1A8D:1212 1ACB:1228 0ACF:1244; do
    builders="$builders -e 1990:move:$u:344 -e 1992:walk:${u%%:*}:0"
  done
  barrels="-k 1995:160:208:- -k 2000:160:208:L -k 2004:160:208:- -e 2005:camera:1050:250 -k 2020:100:100:-"
  run pf_barrels 300 $pf $builders $barrels -k 2050:100:100:L -k 2054:100:100:- -k 2056:200:20:- -e 2699:peek:719:1 -e 2699:tiles:1136:1167:360:367 -e 2699:list -e 2700:order:1A8D:1144:344 -n 3200
  run barrels_ghost 300 $pf $builders $barrels -n 2041
  run barrels_none 300 $pf $builders $barrels -k 2030:190:40:- -n 2041
  run pf_no_barrels 300 $pf $builders -e 2012:order:1995:1100:344 -n 2100
  # a troop sent back to the tent (the first box) on its way to a point: its
  # order ends at once (they're ghosts walking home now), a new one is ignored
  home="-k 2100:32:208:- -k 2105:32:208:L -k 2109:32:208:-"
  # a tent pole added (sandbox) left of five builders; their tent (the third
  # box) placed on it (build.c: the ghost snaps to the pole): they walk there,
  # gather on it and build, the tent moves there ($E6 = $0726 = 1830)
  tent="-k 1995:96:208:- -k 2000:96:208:L -k 2004:96:208:-"
  run sandbox_pole 300 $pf $recruit_b -e 1990:pole:1830:328 $tent -k 2030:60:120:- -k 2050:60:120:L -k 2054:60:120:- -k 2056:200:20:- -e 3199:poles -e 3199:peek:E6:2 -n 3200
  # the catapult (builders' second box): a right click on the builder working it
  # aims instead of walking: above his head the angle goes up (a tap one step,
  # held to the limit -10 = $FFF6), below it down (to -1 = $FFFF); he stays
  # (the catapult placed where the troop stands, at x 1984: built by 2300, its builder at 1960)
  catapult="-k 1995:64:208:- -k 2000:64:208:L -k 2004:64:208:- -k 2010:196:120:- -k 2020:196:120:L -k 2024:196:120:- -k 2400:140:60:-"
  run catapult_tap 300 $pf $recruit_b $catapult -k 2410:140:60:R -k 2412:140:60:- -e 2420:catapults -e 2420:list -n 2421
  run catapult_up 300 $pf $recruit_b $catapult -k 2410:140:60:R -k 2470:140:60:- -e 2475:catapults -e 2475:list -n 2476
  run catapult_down 300 $pf $recruit_b $catapult -k 2410:140:160:R -k 2470:140:160:- -e 2475:catapults -e 2475:list -n 2476
  # builders place what they build (build.c): the box shows a ghost under the
  # pointer, red where it can't go (a ladder in the tree at x 1920); placed,
  # the troop walks there and the game builds it: a catapult at x 1928, a
  # ladder at x 1880 (its tiles in columns 1872-1887, rows 320-343); the same
  # box again, or a right click, cancels; a move order instead forgets it
  ladder="-k 1995:192:208:- -k 2000:192:208:L -k 2004:192:208:-"
  run build_catapult 300 $pf $recruit_b -k 1995:64:208:- -k 2000:64:208:L -k 2004:64:208:- -k 2030:140:120:- -k 2050:140:120:L -k 2054:140:120:- -k 2056:200:20:- -e 2052:catapults -e 2500:catapults -n 2501
  run build_ladder 300 $pf $recruit_b $ladder -k 2030:90:125:- -k 2050:90:125:L -k 2054:90:125:- -k 2056:200:20:- -e 2699:tiles:1872:1887:320:343 -n 2700
  run build_red 300 $pf $recruit_b $ladder -k 2030:130:125:- -n 2041
  run build_again 300 $pf $recruit_b $ladder -k 2030:130:125:- -k 2040:192:208:- -k 2045:192:208:L -k 2049:192:208:- -n 2060
  run build_right 300 $pf $recruit_b $ladder -k 2030:90:125:- -k 2040:90:125:R -k 2044:90:125:- -n 2060
  run build_moved 300 $pf $recruit_b $ladder -k 2030:90:125:- -k 2050:90:125:L -k 2054:90:125:- -k 2070:230:120:R -k 2074:230:120:- -n 2700 -e 2699:tiles:1872:1887:320:343
  # a troop sent home (the first box) leaves the bar at once: slot freed, counts back
  # at the tent, the king the leader; its units walk home as ghosts, no one can
  # select them, they vanish on arrival; the slot takes a new troop meanwhile
  gohome="-k 1995:32:208:- -k 2000:32:208:L -k 2004:32:208:-"
  run home_free 300 $pf $recruit_b $gohome -e 1990:peek:7FFF0D:3 -e 2010:peek:721:4 -e 2010:peek:7FFF0D:3 -e 2010:peek:739:8 -n 2700
  run home_recruit 300 $pf $recruit_b $gohome -k 2060:195:100:L -k 2064:195:100:- -k 2120:128:208:- -k 2140:128:208:L -k 2144:128:208:- -e 2160:peek:721:4 -e 2160:peek:729:4 -n 2700
  # a troop stranded where there is no way home (the castle): freed at once, gone in a few seconds
  castle="-e 1990:move:1995:560:176 -e 1990:move:1919:576:176 -e 1990:move:1A8D:592:176 -e 1990:move:1ACB:608:176 -e 1990:move:0ACF:624:176"
  run home_stranded 300 $pf $recruit_b $castle $gohome -e 2010:peek:721:4 -n 2500
  # Training 1 ($FE 24): archers (fourth box) sent home while they're still coming out of the
  # tent (the click repeated until the bar takes it): the king is selected, never one of them
  t24home=""; for f in $(seq 1720 10 1800); do t24home="$t24home -k $f:32:208:L -k $((f+3)):32:208:- -e $((f+6)):peek:FC:1"; done
  run home_tent 300 -O -l 24 -G -g 882 -K 1600 -k 1600:128:90:- -k 1620:200:105:L -k 1624:200:105:- -k 1680:128:208:- -k 1700:128:208:L -k 1704:128:208:- $t24home -e 1900:peek:721:1 -n 2101
  run pf_home 300 $pf $recruit_b -e 2012:order:1995:1700:320 $home -e 2150:order:1995:1700:320 -n 2250
  # archers (the status bar's fourth box) walking left get their attack (the
  # third box): they stop where they are and shoot again and again; a move
  # order (a right click) ends it and they walk
  attack="-k 2025:96:208:- -k 2030:96:208:L -k 2034:96:208:-"
  run archers_hold 300 $pf $recruit -e 2012:order:1995:1500:328 $attack -e 2100:list -e 2500:list -n 2501
  run archers_move 300 $pf $recruit $attack -k 2300:100:100:- -k 2302:100:100:R -k 2306:100:100:- -e 2900:list -n 2901
  # a new troop walks out of the tent to the first free place to its left and stops there
  # (Training 1, before its trapdoor bridge): three troops of archers, each on its own place;
  # an order given meanwhile wins (the first troop's head, 1159, to x 2002)
  t24="-O -l 24 -G -g 882 -K 1600 -k 1600:128:90:- -e 1605:noenemies"
  trec="-k 1620:200:105:L -k 1624:200:105:- -k 1680:128:208:- -k 1700:128:208:L -k 1704:128:208:-"
  for t in 2400 3000; do trec="$trec -e $((t-10)):camera:1792:286 -k $t:225:80:L -k $((t+4)):225:80:- -k $((t+60)):128:208:- -k $((t+80)):128:208:L -k $((t+84)):128:208:-"; done
  run new_troops 300 $t24 $trec -e 3700:list -n 3701
  run new_troop_order 300 $t24 -k 1620:200:105:L -k 1624:200:105:- -k 1680:128:208:- -k 1700:128:208:L -k 1704:128:208:- -e 1722:order:1159:2002:400 -e 2600:list -n 2601
  # Training 1 ($FE 24): the bridge of three trapdoors left of the tent (x 1840-1887) is open; the
  # king at its edge is ordered across: accepted, he waits at the edge (x 1891 at frame 1900),
  # and crosses as it closes, piece by piece, to the point
  run trap_bridge 300 -O -l 24 -G -g 882 -K 1600 -k 1600:128:90:- -e 1790:noenemies -e 1790:move:091D:1896:400 -e 1792:walk:091D:0 -e 1800:order:091D:1790:400 -e 1900:peek:91D:1 -n 2400
  # saves (docs/MENUS.md): the machine's portable state, saved in level 1 and loaded in a level 2
  # session, plays on exactly as level 1 does (same WRAM 700 frames later)
  # (one after the other: the load reads the file the save writes)
  rm -f "$out/state.bin"
  ( timeout 300 "$bin" "$rom" -O -l 1 -G -g 882 -e 1700:statesave:"$out/state.bin" -n 2400 -S > "$out/state_save.out" 2>&1
    timeout 300 "$bin" "$rom" -O -l 2 -G -g 882 -e 1700:stateload:"$out/state.bin" -n 2400 -S > "$out/state_load.out" 2>&1 ) &
  while [ "$(jobs -r | wc -l)" -ge "$jobs" ]; do wait -n || true; done
  # the pause menu (clicks): Save, slot 1 (the king moved to 1900 first), Back; the autosave is
  # written as the level starts. Then in new runs, from the main menu: Load slot 1, Load the
  # autosave; and in the first run's place: Load slot 1 from the pause menu
  savedir="$out/saves"; rm -rf "$savedir"; mkdir -p "$savedir"
  clicks=""; for f in $(seq 700 40 1100); do clicks="$clicks -k $f:128:112:L -k $((f+3)):128:112:-"; done
  cl() { echo "-k $1:$2:$3:- -k $(($1+4)):$2:$3:L -k $(($1+8)):$2:$3:-"; }
  savep="$rts -Y $savedir -e 1650:move:091D:1900:328 -k 1700:128:90:p -k 1704:128:90:- $(cl 1800 80 104) $(cl 1880 44 32)"
  "$bin" "$rom" $savep $(cl 1960 44 160) $(cl 2020 80 128) $(cl 2080 44 52) -n 2300 > "$out/save_pause.out" 2>&1 || true
  run save_load_1 300 -O -K 2 $clicks -Y $savedir $(cl 1150 80 48) $(cl 1250 44 52) -n 1500
  run save_load_auto 300 -O -K 2 $clicks -Y $savedir $(cl 1150 80 48) $(cl 1250 44 36) -n 1500
  # what's drawn over the picture follows the picture's camera: a quick middle drag moves the
  # game's camera at once, the picture two frames later; the order's target stays on its point
  run overlay_pan 300 $pf -e 1620:order:091D:1900:330 -k 1700:200:90:M -k 1701:20:30:M -k 1720:20:30:- -n 1702
  # blood: one of the player's soldiers (third box) dies: the stains go up, some on his troop
  run blood_mine 300 $rts -k 1620:195:100:L -k 1624:195:100:- -k 1680:96:208:- -k 1700:96:208:L -k 1704:96:208:- -e 1999:peek:91D:1 -n 2100 -e 2000:kill:1995
  # blood isn't drawn over the screens after a level (lost here: outcome 1), the stains still kept
  run blood_end 300 $rts -e 1605:noenemies -e 1610:spawn:0504:1736:304 -e 1640:kill:1A8D -e 1700:poke:7F6465:1 -n 1900
  # pathfinding: Real World 4's sheep (kind 3, like trapdoors: only the
  # blinking floor's handler 0E:9211 is a trapdoor) aren't walls; Cavern 1's
  # hook (0E:BA31 carries the king, handler 0E:BA38): an order from it lets
  # go (the down intent), drops to the ground and walks to the point
  run pf_sheep 300 -O -l 4 -G -g 882 -K 1600 -k 1600:128:90:- -e 1605:noenemies -e 1700:path:091D:300:300 -n 1701
  run pf_hook 300 -O -l 5 -G -g 882 -K 1600 -k 1600:128:90:- -e 1605:noenemies -e 1700:move:091D:1288:166 -e 1700:walk:091D:0 -e 1750:order:091D:1240:190 -n 2200
  # Cloud World 1's snake pipes: an order through one (the king walks into
  # the mouth at x 1136, comes out at 1056 232, walks on to the point); a unit
  # walking into one on its own is halted where it comes out
  run pf_pipe 300 -O -l 12 -G -g 882 -K 1600 -e 1605:noenemies -e 1620:move:091D:1150:408 -e 1640:path:091D:1100:225 -e 1640:order:091D:1100:225 -n 2600
  run pf_pipe_exit 300 -O -l 12 -G -g 882 -K 1600 -e 1605:noenemies -e 1620:move:091D:1150:408 -e 1640:walk:091D:-1 -n 2001
  # the left dome's drop (7 rows, deadly): five builders with the barrels
  # action ordered down it stack 2 barrels in the column past the edge (a
  # builder each), the other 3 drop onto them and walk to the point. The
  # barrels' ghost snaps to the edge (2 barrels); dragged up to row 27 (the
  # middle floor's), 4: the troop drops them and the last builder halts on
  # the roof; ordered to the bottom floor by the pipe at x 256 it goes down
  # the stack, off its left side (to its right it'd be shut in under the
  # middle floor), left through the floor's gap at x 144, and right. The
  # same with touch: a drag chooses the barrels (no scrolling), a tap on
  # them places them
  dome="-O -l 12 -G -g 882 -K 1600 -k 1600:128:90:- -e 1605:noenemies -k 1620:208:100:L -k 1624:208:100:- -k 1680:64:208:- -k 1700:64:208:L -k 1704:64:208:- -e 1995:camera:0:90"
  for u in 16AD:172 1403:166 1539:160 0FA7:162 09D7:164; do
    dome="$dome -e 1995:move:${u%%:*}:${u##*:}:176 -e 1996:walk:${u%%:*}:0"
  done
  dome_box="-k 2000:160:208:- -k 2004:160:208:L -k 2008:160:208:- -k 2030:186:150:-"
  run pf_stack 300 $dome -e 2000:poke:719:4 -e 2001:order:16AD:200:250 -e 2699:peek:719:1 -e 2699:tiles:176:199:224:255 -n 2700
  run stack_ghost 300 $dome $dome_box -n 2041
  run stack_drag 300 $dome $dome_box -k 2040:186:150:L -k 2044:186:130:L -n 2050
  run stack_build 300 $dome $dome_box -k 2040:186:150:L -k 2044:186:130:L -k 2048:186:130:- -e 2699:peek:719:1 -e 2699:tiles:176:199:200:255 -e 2699:list -e 2700:order:09D7:236:270 -n 3500
  run stack_touch 300 $dome -k 2000:160:208:t -k 2004:160:208:Lt -k 2006:160:208:t -k 2030:186:150:Mt -k 2034:186:140:Mt -k 2038:186:130:Mt -k 2040:186:130:t -n 2060
  run stack_touch_tap 300 $dome -k 2000:160:208:t -k 2004:160:208:Lt -k 2006:160:208:t -k 2030:186:150:Mt -k 2034:186:140:Mt -k 2038:186:130:Mt -k 2040:186:130:t -k 2060:186:140:Lt -k 2062:186:140:t -e 2799:peek:719:1 -e 2799:tiles:176:199:200:255 -n 2800
  # unit info (info.c): a troop's size over its head, 5/5, then 4/5 when one
  # dies; none for a troop of one (the fifth box's units, class 4); health
  # bars, a builder's health set to 1 of 3 shows 85/255; the minimap
  run info_troop 300 $rts $recruit_b -n 2100
  run info_hurt 300 $pf $recruit_b -e 2050:kill:1919 -e 2060:poke:7E19CB:1 -n 2100
  run info_lone 300 $rts -k 1620:195:100:L -k 1624:195:100:- -k 1680:160:208:- -k 1700:160:208:L -k 1704:160:208:- -n 2100
  # an action chosen again is cancelled: the archers' attack (third box), the builders'
  # barrels (fifth box); the box of the action that's on is reported (the front end's red cross)
  run archers_again 300 $pf $recruit $attack -k 2195:96:208:- -k 2200:96:208:L -k 2204:96:208:- -n 2400
  run barrels_once 300 $pf $recruit_b -k 1995:160:208:- -k 2000:160:208:L -k 2004:160:208:- -n 2101
  run barrels_again 300 $pf $recruit_b -k 1995:160:208:- -k 2000:160:208:L -k 2004:160:208:- -k 2195:160:208:- -k 2200:160:208:L -k 2204:160:208:- -n 2251
  # builders (second box) right of the castle's door at x 384 (a wall cell, attribute
  # $380A), ordered past it: refused without their door action (the fourth
  # box). Their ram placed on it (build.c: the ghost snaps to the door, from
  # the right): they walk 6 columns back, then with the action on into it,
  # the ram breaks it, and they go home
  doorb="-k 1620:195:100:L -k 1624:195:100:- -k 1680:64:208:- -k 1700:64:208:L -k 1704:64:208:-"
  for u in 1995:412 1919:415 1A8D:418 1ACB:421 0ACF:424; do doorb="$doorb -e 1990:move:${u%%:*}:${u##*:}:344 -e 1992:walk:${u%%:*}:0"; done
  run doors_none 300 $pf $doorb -e 2012:order:1995:378:350 -n 2014
  ram="-e 2005:camera:300:250 -k 1995:128:208:- -k 2000:128:208:L -k 2004:128:208:- -k 2020:90:95:-"
  run doors_ghost 300 $pf $doorb $ram -n 2041
  # Goblin Underworld's doors (docs/MOUSE.md): the ram placed from the
  # side that works. Level 6's door at x 288 from the right (a wall just
  # past the ram's place: the head is 4 pixels further from it), level 8's
  # at 1816 from the right (going round over the top is shorter, the head
  # walks straight at the door), level 6's at 800 from the left (the head
  # would halt on a slope, the game's ram doesn't start there: red)
  gdoor() {  # level, door x, door y, troop x, its step
    echo "-O -l $1 -G -g 882 -K 1600 -k 1600:128:90:- -e 1605:noenemies -k 1620:190:95:L -k 1624:190:95:- -k 1680:64:208:- -k 1700:64:208:L -k 1704:64:208:- -e 1790:movetroop:0:$4:$(($3-8)):$5 -e 1800:camera:$(($2-128)):$(($3-92)) -k 1995:128:208:- -k 2000:128:208:L -k 2004:128:208:- -k 2020:132:96:-"
  }
  gplace="-k 2050:132:96:L -k 2054:132:96:- -k 2056:200:20:- -e 4400:doors -n 4401"
  run doors_l6_ghost 300 $(gdoor 6 288 192 300 3) -n 2031
  run doors_l6 300 $(gdoor 6 288 192 300 3) $gplace
  run doors_l8_ghost 300 $(gdoor 8 1816 144 1828 3) -n 2031
  run doors_l8 300 $(gdoor 8 1816 144 1828 3) $gplace
  run doors_l6_slope 300 $(gdoor 6 800 424 770 -3) -n 2031
  run doors_ram 300 $pf $doorb $ram -k 2050:90:95:L -k 2054:90:95:- -k 2056:200:20:- -e 2100:peek:719:1 -e 2400:peek:719:1 -e 3000:doors -n 3001
  # an order belongs to its unit: a troop's head walks left (to x 1899, the point's middle 1907, short
  # of the level's pit) and the king is selected while it walks; it must still be halted there
  run rts_order_kept 300 $rts -e 1605:noenemies $recruit -k 1990:115:122:R -k 1994:115:122:- -k 2000:230:122:- -k 2003:230:122:L -k 2007:230:122:- -n 2400
  run rts_order 300 $rts -k 1700:150:108:R -k 1704:150:108:- -n 2500
  run rts_keys 300 $rts -k 1700:128:90:a -k 1760:128:90:- -n 1765
  run rts_center 300 $rts -k 1700:128:90:a -k 1760:128:90:- -k 1800:128:90:c -k 1804:128:90:- -n 1900
  run rts_edge 300 $rts -k 1700:2:90:- -n 1760
  run rts_edge0 300 $rts -k 1700:0:90:- -n 1760
  run rts_hud_edge 300 $rts -k 1700:128:223:- -n 1800
  run rts_drag 300 $rts -V 2 -k 1700:100:90:M -k 1710:200:90:M -k 1720:200:90:- -n 1730
  run rts_pause 300 $rts -k 1700:128:90:p -k 1704:128:90:- -n 1800
  # the debugging sandbox (docs/SANDBOX.md): the enemies die, a spawned soldier stands on new flat ground
  run sandbox 300 -O -l 1 -G -g 882 -n 2000 -e 1605:noenemies -e 1610:floor:1700:1900:336 -e 1620:spawn:0504:1880:300 -e 1990:list
  # level files (docs/EDITOR.md), made with the sandbox (saved first, then played):
  # level 1 changed (flat ground for the house, a pole, a gold pile), and an empty
  # level 1 (ground under the tent only, a gold pile)
  lv="-O -l 1 -G -g 882 -e 1605:noenemies"
  "$bin" "$rom" $lv -e 1610:floor:1600:1780:336 -e 1620:pole:1700:320 -e 1620:place:0D38:1650:320:5 \
    -e 1630:savelevel:"$out/changed.kawlevel" -n 1640 > "$out/level_save.out" 2>&1 || true
  "$bin" "$rom" $lv -e 1610:newlevel:1:empty -e 1611:floor:1700:2040:344 -e 1612:place:0D38:1800:328:5 \
    -e 1630:savelevel:"$out/empty.kawlevel" -n 1640 >> "$out/level_save.out" 2>&1 || true
  run level_changed 300 -O -G -g 882 -L "$out/changed.kawlevel" -e 1700:poles -e 1700:tiles:1600:1780:328:344 -e 1700:list -n 1701
  run level_empty 300 -O -G -g 882 -L "$out/empty.kawlevel" -e 1760:tiles:1600:1720:328:352 -e 1760:list -n 1761
  clicks=""; for f in $(seq 700 40 1100); do clicks="$clicks -k $f:128:112:L -k $((f+3)):128:112:-"; done
  run rts_menu 300 -O -K 2 $clicks -k 1150:80:148:- -k 1200:80:148:L -k 1206:80:148:- -n 1400
  # the level editor (docs/EDITOR.md), with clicks: main menu > Editor > New Real World;
  # Buildings > House placed in the play area, Save, then Test (it plays), Exit (the
  # main menu), or Test and the pause menu's "Back to the editor"
  cl() { echo "-k $1:$2:$3:- -k $(($1+4)):$2:$3:L -k $(($1+8)):$2:$3:-"; }
  ed="-O -K 2 $clicks $(cl 1150 80 172) $(cl 1300 48 44) $(cl 1800 20 22) $(cl 1820 89 20) $(cl 1840 150 120) $(cl 1860 20 187)"
  run editor_test 300 $ed $(cl 1880 20 172) -n 2400
  run editor_exit 300 $ed $(cl 1880 20 217) -n 2100
  run editor_back 300 $ed $(cl 1880 20 172) -k 2300:128:90:p -k 2304:128:90:- $(cl 2400 80 108) -e 2700:tiles:1900:2047:280:288 -n 2701
fi
wait

fail=0
# 1.
( cd "$out" && for f in $frames; do python3 -I -c "
import hashlib
from PIL import Image
im=Image.open('f$f.png').convert('RGB'); print('$f', hashlib.sha256(im.tobytes()).hexdigest()[:16])"; done
  [ -f hero_sheet.png ] && python3 -I -c "
import hashlib
from PIL import Image
im=Image.open('hero_sheet.png').convert('RGB'); print('hero', hashlib.sha256(im.tobytes()).hexdigest()[:16])
im=Image.open('hero_setup.png').convert('RGB'); print('hero_setup', hashlib.sha256(im.tobytes()).hexdigest()[:16])" ) > "$out/hashes.txt"
if [ "$mode" = "--update" ]; then cp "$out/hashes.txt" "$root/tests/regress_hashes.txt"; echo "updated"; exit 0; fi
if diff -u "$root/tests/regress_hashes.txt" "$out/hashes.txt"; then echo "frame hashes: OK"
else echo "frame hashes changed"; fail=1; fi
if [ -x "$hero" ]; then
  pct=$(sed -n 's/^best offset .*: \([0-9]*\)\.[0-9]*% .*/\1/p' "$out/hero_cmp.out")
  spr=$(sed -n 's/^with the captured sprites: \([0-9]*\)\.[0-9]*%.*/\1/p' "$out/hero_cmp.out")
  if [ "$(rc_of hero)" = 0 ] && [ "${pct:-0}" -ge 84 ] && [ "${spr:-0}" -ge 85 ]; then
    echo "hero mode graphics: OK (level 2 the same as the game's picture on $pct% of the play area, $spr% with its sprites)"
  else echo "hero mode graphics: kaw-hero failed, or level 2 drawn differently from the game (see $out/hero_cmp.out)"; fail=1; fi
  h1=$(sed -n 's/^end .* hash //p' "$out/hero_play1.out"); h2=$(sed -n 's/^end .* hash //p' "$out/hero_play2.out")
  rms=$(sed -n 's/^sound .* rms \([0-9]*\)/\1/p' "$out/hero_play1.out")
  if [ -n "$h1" ] && [ "$h1" = "$h2" ] && [ "${rms:-0}" -ge 100 ]; then echo "hero mode match: OK (the same inputs give the same game, $h1; the music plays, rms $rms)"
  else echo "hero mode match: two runs differ ($h1 / $h2) or no sound (rms $rms; see $out/hero_play1.out)"; fail=1; fi
  # movement: the feet's height at given steps (ground 352, valley 376, walkway 304, plank 328)
  feet_at() { awk -v s="$2" '$1 == s && $2 == "x" { print $5 ($10 == "ground" ? "g" : "") }' "$out/$1"; }
  mv="$(feet_at hero_move1.out 606) $(feet_at hero_move1.out 735) $(feet_at hero_move1.out 962) $(feet_at hero_move2.out 261) $(feet_at hero_move2.out 306) $(feet_at hero_move2.out 361) $(feet_at hero_move2.out 386)"
  if [ "$mv" = "376.00g 304.00g 376.00g 328.00g 352.00g 328.00g 352.00g" ]; then echo "hero mode movement: OK (down a slope, up a ladder, across, down the other; up through a plank, onto it, down through it, twice)"
  else echo "hero mode movement: feet at $mv, not 376.00g 304.00g 376.00g 328.00g 352.00g 328.00g 352.00g (see $out/hero_move*.out)"; fail=1; fi
  # Start, 193 steps of a match, Esc back to the set-up screen, Start again (49 steps); Esc on it quits
  # combat: the red king's death ends the match (the blue team wins); the knight's death cry, then him back at his tent
  f1=$(grep -c ' sound 86 ' "$out/hero_fight1.out"); w1=$(sed -n 's/^kings .*, winner //p' "$out/hero_fight1.out")
  f2=$(awk '$1 == 1980 && $NF == "dead" { d = 1 } $1 == 2260 && $3 < 200 && $12 == 100 { b = 1 } END { print (d && b) ? "back" : "no" }' "$out/hero_fight2.out")
  if [ "${f1:-0}" -ge 1 ] && [ "$w1" = 1 ] && [ "$f2" = back ]; then echo "hero mode combat: OK (the red king slain, the blue team wins; a knight slain comes back at his tent)"
  else echo "hero mode combat: deaths $f1, winner '$w1', respawn '$f2' (see $out/hero_fight*.out)"; fail=1; fi
  ar=$(awk '$1 == 30 && $NF == 60 { r = 1 } $2 == "sound" && $3 == "98" { s[n++] = $1 } $2 == "sound" && $3 == "04" { if (n == 1 && $1 - s[0] <= 20) h = 1; if (n == 2) v++ }
    END { print (r && h && v >= 2) ? "ok" : "no" }' "$out/hero_archer.out")
  if [ "$ar" = ok ]; then echo "hero mode archer: OK (the wheel picks the archer; an arrow hits, the volley hits twice)"
  else echo "hero mode archer: the role, an arrow's hit or the volley missing (see $out/hero_archer.out)"; fail=1; fi
  wh=$(awk '$1 == 14 && $NF == 80 { a++ } $1 == 40 && $3 == "68.00" { a++ } $1 == 72 && $NF == 100 { a++ } $1 == 140 && $3 == "125.12" { a++ } END { print a + 0 }' "$out/hero_wheel.out")
  if [ "$wh" = 4 ]; then echo "hero mode role wheel: OK (aim up picks the barrel man, who cannot lunge; the keys pick the knight, who lunges)"
  else echo "hero mode role wheel: $wh of 4 checks (see $out/hero_wheel.out)"; fail=1; fi
  st=$(awk '$1 == 34 && $2 == "action" && $3 == 1 { a++ } $1 == 205 && $2 == "action" && $3 == 1 && $5 == "234,-105" { a++ } $1 == 292 && $2 == "action" && $3 == 1 && $5 == "181,-181" { a++ } $2 == "action" && $3 == 3 { n++; if ($1 == 151) a++ } $1 == 170 && $3 > 110 { a++ } END { print a + (n == 1 ? 1 : 0) }' "$out/hero_stick.out")
  if [ "$st" = 6 ]; then echo "hero mode stick gestures: OK (a circle slashes, an eighth of a turn slashes along its middle, even from a wind-up, a short pull does nothing, a pull held and let go lunges the other way)"
  else echo "hero mode stick gestures: $st of 6 checks (see $out/hero_stick.out)"; fail=1; fi
  ai=$(awk 'FILENAME ~ /route1/ && /^route:/ { a++ } FILENAME ~ /route2/ && $1 == "up" { a++ } FILENAME ~ /route3/ && $1 == "jump" { a++ }
            FILENAME ~ /ai1.out/ && /^kings 0 200, winner 2/ { a++ } FILENAME ~ /ai8.out/ && $2 == "sound" && $3 == "86" { d++ } FILENAME ~ /ai8.out/ && $2 == "sound" && $3 == "98" { r++ }
            FILENAME ~ /aiwall/ && /^kings 0 200, winner 2/ { a++ } FILENAME ~ /aiwall/ && /^piece/ { p++ }
            FILENAME ~ /aitower/ && /^kings 0 200, winner 2/ { a++ } FILENAME ~ /aitower/ && /^piece/ { t++ }
            FILENAME ~ /aibuild/ && /^piece/ && $8 == 2 { b2++ } FILENAME ~ /aibuild/ && /^piece/ && $8 == 10 { b10++ }
            FILENAME ~ /airole/ && $2 == "hero" && $5 == 1 { if (!($7 in seen)) n++; seen[$7] = 1; m++ }
            END { print a + (d >= 3 ? 1 : 0) + (r >= 10 ? 1 : 0) + (p >= 1 ? 1 : 0) + (t < 4 ? 1 : 0) + (b2 == 2 && b10 == 2 ? 1 : 0) + (m == 3 && n == 3 ? 1 : 0) }' \
            "$out/hero_route1.out" "$out/hero_route2.out" "$out/hero_route3.out" "$out/hero_ai1.out" "$out/hero_ai8.out" "$out/hero_aiwall.out" \
            "$out/hero_aitower.out" "$out/hero_aibuild.out" "$out/hero_airole.out")
  a8=$(sed -n 's/^end .* hash //p' "$out/hero_ai8.out"); a8b=$(sed -n 's/^end .* hash //p' "$out/hero_ai8b.out")
  if [ "$ai" = 12 ] && [ -n "$a8" ] && [ "$a8" = "$a8b" ]; then echo "hero mode AI: OK (routes across the map, up a ladder, onto a plank; an AI knight beats an idle hero and his king, over a wall built in his way, through a tower he breaks; both builders wall their kings; dead heroes come back as the roles their team lacks; eight a side fight, the same each time)"
  else echo "hero mode AI: $ai of 12 checks, hashes $a8 / $a8b (see $out/hero_ai*.out, $out/hero_route*.out)"; fail=1; fi
  sd=$(awk -v f=1 'FILENAME ~ /shield1/ && $2 == "sound" && $3 == "04" && $1 > 1560 && $1 < 1770 { b++ }
    FILENAME ~ /shield1/ && $1 == 1770 && $2 == "x" && $NF == 140 { a++ } FILENAME ~ /shield1/ && $1 == 1820 && $2 == "x" && $NF == 125 { a++ }
    FILENAME ~ /shield1/ && /^kings 200 195/ { a++ }
    FILENAME ~ /shield2/ && $2 == "sound" && $3 == "04" && $5 == "76,342" { a++ } FILENAME ~ /shield2/ && $1 == 1550 && $2 == "x" && $NF == 140 { a++ }
    FILENAME ~ /shield3/ && $1 == 115 && $2 == "actor" && $7 == 339 && $NF == "ground" { a++ } FILENAME ~ /shield3/ && $1 == 165 && $2 == "actor" && $7 == 352 { a++ }
    END { print a + (b >= 4 ? 1 : 0) }' "$out/hero_shield1.out" "$out/hero_shield2.out" "$out/hero_shield3.out")
  if [ "$sd" = 8 ]; then echo "hero mode shield man: OK (his shield blocks the king's blows and an arrow, a teammate stands on his back, his bash hits)"
  else echo "hero mode shield man: $sd of 8 checks (see $out/hero_shield*.out)"; fail=1; fi
  bd=$(awk 'FILENAME ~ /build1/ && $NF == "built" { b++ } FILENAME ~ /build1/ && $1 == 390 && $2 == "x" && $3 > 318 && $5 == "328.00" { a++ }
    FILENAME ~ /build1/ && $NF == "break" && $5 == "312,340" && $1 < 416 { a++ } FILENAME ~ /build1/ && $NF == "break" && $5 == "336,344" && $1 > 418 { a++ }
    FILENAME ~ /build1/ && $1 == "piece" { p++ }
    FILENAME ~ /build2/ && $1 == 263 && $2 == "action" && $3 == 6 { a++ } FILENAME ~ /build2/ && $NF == "built" { a++ } FILENAME ~ /build2/ && $1 == 337 && $2 == "action" && $3 == 7 { a++ }
    END { print a + (b == 2 ? 1 : 0) + (p == 0 ? 1 : 0) }' "$out/hero_build1.out" "$out/hero_build2.out")
  if [ "$bd" = 8 ]; then echo "hero mode builder: OK (a wall and a ladder built, climbed onto a ledge; the hammer and slashes break them; the stick builds and hammers)"
  else echo "hero mode builder: $bd of 8 checks (see $out/hero_build*.out)"; fail=1; fi
  bk=$(awk 'FILENAME ~ /barrel1/ && $2 == "sound" && $3 == "20" && ($1 == 221 || $1 == 241) { a++ } FILENAME ~ /barrel1/ && $1 == 261 && $2 == "action" && $3 == 8 { a++ }
    FILENAME ~ /barrel1/ && $NF == "burst" { a++ } FILENAME ~ /barrel1/ && $NF == "break" && $5 == "324,348" { a++ }
    FILENAME ~ /barrel1/ && $1 == 440 && $2 == "actor" && $3 == 8 && $9 < 100 { a++ } FILENAME ~ /barrel1/ && $1 == "piece" { p++ }
    FILENAME ~ /barrel2/ && $1 == 251 && $2 == "action" && $3 == 8 { a++ } FILENAME ~ /barrel2/ && $1 == 335 && $2 == "action" && $3 == 9 { a++ }
    FILENAME ~ /barrel2/ && $NF == "burst" { a++ }
    END { print a + (p == 0 ? 1 : 0) }' "$out/hero_barrel1.out" "$out/hero_barrel2.out")
  if [ "$bk" = 10 ]; then echo "hero mode barrel man: OK (barrels put, stacked and picked up; a keg's burst breaks a barrel and hurts the other team; the stick puts and throws a keg that bursts)"
  else echo "hero mode barrel man: $bk of 10 checks (see $out/hero_barrel*.out)"; fail=1; fi
  wh=$(awk '/^ +78 sound 00 .* sparkle$/ { s++ } /^ +80 x .* hp 60$/ { a++ } /^ +130 x .* hp 50 ward$/ { a++ } /^ +190 actor 8 .* hp 70$/ { a++ }
    /^ +210 x +915\.00 / { a++ } / blink$/ { b++ } END { print a + (s >= 1 ? 1 : 0) + (b == 2 ? 1 : 0) }' "$out/hero_white.out")
  if [ "$wh" = 6 ]; then echo "hero mode white mage: OK (he heals, a ward halves a blow, a rallied teammate hits harder, he blinks)"
  else echo "hero mode white mage: $wh of 6 checks (see $out/hero_white.out)"; fail=1; fi
  dk=$(awk 'FILENAME ~ /dark1/ && /^ +80 actor 8 .* hp 82$/ { a++ } FILENAME ~ /dark1/ && /^ +160 actor 8 .* hp 37$/ { a++ }
    FILENAME ~ /dark1/ && /^ +240 actor 8 x +965 .* hex$/ { a++ } FILENAME ~ /dark1/ && /^ +440 actor 8 .* hp 29 ground$/ { a++ } FILENAME ~ /dark1/ && / bolt$/ { b++ }
    FILENAME ~ /dark2\.out/ && /^ +700 x .* feet 376\.00 / { a++ } FILENAME ~ /dark2c/ && /^ +700 x .* feet 304\.00 / { a++ }
    FILENAME ~ /dark3/ && /^ +81 action 10 / { a++ } FILENAME ~ /dark3/ && / blast$/ { a++ } FILENAME ~ /dark3/ && /^ +165 action 10 / { a++ } FILENAME ~ /dark3/ && / bolt$/ { a++ }
    END { print a + (b == 1 ? 1 : 0) }' "$out/hero_dark1.out" "$out/hero_dark2.out" "$out/hero_dark2c.out" "$out/hero_dark3.out")
  if [ "$dk" = 11 ]; then echo "hero mode dark mage: OK (a fireball, lightning, a hex, embers hit; a ladder burnt can't be climbed; the stick casts)"
  else echo "hero mode dark mage: $dk of 11 checks (see $out/hero_dark*.out)"; fail=1; fi
  a2=$(cat "$out/hero_app2.out" 2>/dev/null); a3=$(cat "$out/hero_app3.out" 2>/dev/null)
  if [ "$a2" = "screen match, match steps 49" ] && [ "$a3" = "screen setup, match steps 0, quit" ]; then echo "hero mode set-up screen: OK (Start, Esc back, Start again, Quit)"
  else echo "hero mode set-up screen: '$a2' / '$a3' (see $out/hero_app*.out)"; fail=1; fi
fi
# 2.
for n in 1 2 3 4 5 6; do
  [ "$(rc_of verify_menus_$n)" = 0 ] || { echo "menus run $n: translated code differs from the original (see $out/verify_menus_$n.out)"; fail=1; }
done
for nat in 0EEBA9 0EEB93 0EECF7; do grep -Eq "^verify $nat [a-z0-9_]+ +calls +[1-9]" "$out/verify_menus_4.out" || { echo "menus run 4: $nat never checked"; fail=1; }; done
for nat in 0EEFA2 0EEFBA 0EF020 0EEFCF 0EEFE7 0EF041 0EEFFC 0EF00E 0EC09E; do grep -Eq "^verify $nat [a-z0-9_]+ +calls +[1-9]" "$out/verify_menus_6.out" || { echo "menus run 6: $nat never checked"; fail=1; }; done
for nat in 0EEBBA 0EEC23; do grep -Eq "^verify $nat [a-z0-9_]+ +calls +[1-9]" "$out/verify_menus_5.out" || { echo "menus run 5: $nat never checked"; fail=1; }; done
{ [ "$(rc_of verify_hook)" = 0 ] && grep -Eq "^verify 0EBA38 hooked +calls +[1-9]" "$out/verify_hook.out"; } || { echo "hook: translated code differs from the original, or 0E:BA38 never checked (see $out/verify_hook.out)"; fail=1; }
for r in r l; do
  { [ "$(rc_of verify_snake_$r)" = 0 ] && grep -Eq "^verify 0EA786 snake_ride +calls +[1-9][0-9]" "$out/verify_snake_$r.out" \
    && grep -Eq "091D x= *[0-9]+ y= *[0-9]+ .*handler=A1F0" "$out/verify_snake_$r.out"; } \
    || { echo "snake pipe $r: translated code differs from the original, or the king never came out of the pipe (see $out/verify_snake_$r.out)"; fail=1; }
done
{ [ "$(rc_of verify_demo_button)" = 0 ] && grep -Eq "^verify 04C24F demo_input +calls +[1-9]" "$out/verify_demo_button.out" \
  && grep -Eq "^verify 0EE499 title_demo_end +calls +1 " "$out/verify_demo_button.out"; } \
  || { echo "demo (button): translated code differs from the original, or the demo didn't run and end (see $out/verify_demo_button.out)"; fail=1; }
if [ "$mode" != "--quick" ]; then
  { [ "$(rc_of verify_demo)" = 0 ] && grep -Eq "^verify 04C24F demo_input +calls +[1-9][0-9]{3} " "$out/verify_demo.out" \
    && grep -Eq "^verify 0EE499 title_demo_end +calls +1 " "$out/verify_demo.out" \
    && grep -Eq "^verify 0DFB91 ram_part +calls +[1-9]" "$out/verify_demo.out"; } \
    || { echo "demo: translated code differs from the original, or the demo didn't play to its end (see $out/verify_demo.out)"; fail=1; }
fi
for level in $levels; do
  [ "$(rc_of verify_$level)" = 0 ] || { echo "level $level: translated code differs from the original (see $out/verify_$level.out)"; fail=1; }
done
for k in catapult catapult_left ladder barrels tent home door archers class2 class4 king class0 spell5_0 spell5_1 spell5_2 spell6_0 spell6_1 spell6_2 spell6_3 spell6_4; do
  [ "$(rc_of verify_act_$k)" = 0 ] || { echo "actions ($k): translated code differs from the original (see $out/verify_act_$k.out)"; fail=1; }
done
act_check() { grep -Eq "$2" "$out/verify_act_$1.out" || { echo "actions ($1): $3"; fail=1; }; }
act_check catapult "^sandbox: catapult at [0-9]+ 328 angle FFFA" "the builders built no catapult (or didn't aim it)"
act_check catapult_left "^sandbox: builder [0-9A-F]{4} off catapult" "no builder was taken off the catapult"
act_check catapult_left "^sandbox: 0 catapults" "the catapult left alone wasn't freed"
act_check ladder "^sandbox:  3(20|28|36) .*H" "the builders built no ladder"
act_check barrels "^sandbox: +[0-9A-F]{4} x= *1[01][0-9]{2} y= 344 unit=0[0-9A-F]00 " "the builders didn't fill the hole and cross it"
act_check tent "^sandbox: 7E00E6: 0726" "the builders didn't build the tent on the pole"
act_check home "^sandbox: 7E0721: FFFF" "the troop didn't go back to the tent"
act_check door "^sandbox: 6 door columns" "the builders' ram didn't break the door"
act_check archers "^sandbox: 7E0721: 0003" "no troop of archers"
act_check class2 "^sandbox: 7E0721: 0002" "no troop of class 2"
act_check class4 "^sandbox: 7E0721: 0004" "no troop of class 4"
act_check class0 "^verify 0E86EF drop_bomb +calls +1 " "class 0 dropped no bomb"
n=0; for i in 0 1 2; do grep -Eq "^verify 0E9A66 cast +calls +1 " "$out/verify_act_spell5_$i.out" && n=$((n+1)); done
for i in 0 1 2 3 4; do grep -Eq "^verify 0E9A66 cast +calls +1 " "$out/verify_act_spell6_$i.out" && n=$((n+1)); done
[ "$n" = 8 ] || { echo "actions: only $n of the 8 spells were cast"; fail=1; }
if [ "$mode" != "--quick" ]; then
  # 3.
  for level in $levels; do
    rc=$(rc_of busy_on_$level)
    if [ "$rc" != 0 ]; then echo "level $level: busy run (-N on) failed or hung (exit $rc)"; fail=1; fi
    if grep -q escapes "$out/busy_on_$level.out"; then echo "level $level: natives abandoned:"; grep escapes "$out/busy_on_$level.out"; fail=1; fi
  done
  for level in 1 12; do
    rc=$(rc_of busy_mouse_$level)
    if [ "$rc" != 0 ]; then echo "level $level: busy mouse run (-N on) failed or hung (exit $rc)"; fail=1; fi
    if grep -q escapes "$out/busy_mouse_$level.out"; then echo "level $level: natives abandoned in mouse mode"; fail=1; fi
  done
  [ "$(rc_of verify_mouse_12)" = 0 ] || { echo "mouse (level 12): translated code differs from the original (see $out/verify_mouse_12.out)"; fail=1; }
  [ "$(rc_of verify_mouse_edges)" = 0 ] || { echo "mouse edge scroll (level 1): translated code differs from the original (see $out/verify_mouse_edges.out)"; fail=1; }
  [ $fail = 0 ] && echo "busy runs (-N on): OK"
  # 9.
  ni=0
  for r in "$root"/tests/recordings/*.inp; do
    name=noint_rec_$(basename "$r" .inp); t="$out/$name/untranslated.trace"
    if [ ! -x "$explore" ]; then echo "$name: skipped (no kaw-explore)"
    elif [ "$(rc_of $name)" != 0 ] || [ ! -e "$t" ]; then echo "$name: kaw-explore -u failed (exit $(rc_of $name), see $out/$name.out)"; ni=1
    elif [ -s "$t" ]; then
      echo "$name: original code ran with natives on, $(wc -l < "$t") instructions, first at $(head -1 "$t" | awk '{print $NF}') (see $t)"; ni=1
    fi
  done
  for name in $(for l in $levels; do echo busy_on_$l; done) busy_mouse_1 busy_mouse_12 busy_menus_1 busy_menus_14 noint_demo noint_menus_pad noint_menus_mouse; do
    if [ ! -e "$out/$name.trace" ]; then echo "$name: no trace"; ni=1
    elif [ -s "$out/$name.trace" ]; then
      echo "$name: original code ran with natives on, first at $(head -1 "$out/$name.trace" | awk '{print $NF}') (see $out/$name.trace)"; ni=1
    fi
  done
  [ $ni = 0 ] && echo "no interpreter in normal play: OK" || fail=1
  # 4.
  for level in 1 25; do
    a=$(grep '^wram' "$out/wide_off_$level.out" || true); b=$(grep '^wram' "$out/wide_on_$level.out" || true)
    if [ -z "$a" ] || [ "$a" != "$b" ]; then echo "level $level: widescreen changed the game state ($a / $b)"; fail=1; fi
  done
  [ $fail = 0 ] && echo "widescreen leaves the game unchanged: OK"
  # 5.
  grep -q "^option 0 = 0" "$out/menu_option.out" || { echo "menus: Options > Widescreen didn't change the setting"; fail=1; }
  grep -q "screen 61952" "$out/menu_pause.out" || { echo "menus: Start in a level didn't open the pause menu ($(tail -1 "$out/menu_pause.out"))"; fail=1; }
  grep -q "screen -1, in a level 1" "$out/menu_resume.out" || { echo "menus: Resume didn't go back to the level ($(tail -1 "$out/menu_resume.out"))"; fail=1; }
  grep -q "screen 0," "$out/menu_main.out" || { echo "menus: Main menu didn't go back to the main menu ($(tail -1 "$out/menu_main.out"))"; fail=1; }
  grep -q "in a level 1" "$out/menu_new_game.out" || { echo "menus: no new game after Main menu ($(tail -1 "$out/menu_new_game.out"))"; fail=1; }
  grep -q "screen 61952" "$out/mouse_pause.out" || { echo "mouse: the last action box didn't open the pause menu ($(tail -1 "$out/mouse_pause.out"))"; fail=1; }
  read -r px py <<< "$(od -An -td2 -j $((0x1FBD)) -N 4 "$out/mouse_wide.bin" 2>/dev/null)"
  [ "${px:-0}" -lt -300 ] && [ "${py:-0}" -gt 230 ] || { echo "mouse: the pointer didn't reach the zoomed view's bottom-left corner (at $px $py)"; fail=1; }
  for level in 1 14; do
    rc=$(rc_of busy_menus_$level)
    if [ "$rc" != 0 ]; then echo "level $level: random play with the menus failed or hung (exit $rc)"; fail=1; fi
    if grep -q escapes "$out/busy_menus_$level.out"; then echo "level $level: natives abandoned with the menus"; fail=1; fi
  done
  [ $fail = 0 ] && echo "in-game menus: OK"
  # 6.
  rts_check() {   # NAME PATTERN WHAT
    grep -Eq "$2" "$out/$1.out" || { echo "mouse & keyboard: $3 ($(grep -E '^(rts|menus)' "$out/$1.out" | tr '\n' ' '))"; fail=1; }
  }
  rts_check rts_recruit "^rts: leader (1[0-9A-F]{3}|0[A-F][0-9A-F]{2}) .* panel 0" "the tent and the status bar didn't give a troop"
  grep -q "^rts: leader 091D" "$out/rts_recruit.out" && { echo "mouse & keyboard: recruiting left the king the leader"; fail=1; }
  rts_check rts_select "^rts: leader 091D" "a click on the king didn't select him"
  rts_check rts_order "^rts: leader 091D at 193[3-5] " "a right click didn't walk the king's middle to the point and halt him"
  rts_check rts_order "^rts orders: 0" "the order's path is still shown after arriving"
  rts_check rts_path "^rts orders: 1 [0-9]+,129>150,129!" "the order's route isn't from the leader's feet to the ground under the clicked point"
  rts_check pf_ladder "^rts: leader 091D at 181[1-3] 392," "pathfinding: the king didn't take the ladder down to the walkway and stop on the point"
  rts_check pf_bridge "^rts: leader 091D at 141[1-5] 296," "pathfinding: the king didn't cross the arch over the water to the point"
  rts_check pf_water "^rts: leader 091D at 1620 296," "pathfinding: a click on the water moved the king"
  rts_check pf_water "^rts orders: 0" "pathfinding: (the refused order's cross should be gone)"
  rts_check pf_rock "^rts orders: 1 .*x$" "pathfinding: a click inside rock wasn't refused"
  zs=$(grep "^zoom view" "$out/zoom_still.out" | cut -d: -f2 | sort -u | wc -l)
  [ "$zs" = 1 ] || { echo "mouse & keyboard: the zoomed view moved with the walking king, the camera held ($(grep '^zoom view' "$out/zoom_still.out" | tr '\n' ' '))"; fail=1; }
  rts_check pf_drop "^rts: leader 091D at 17(8[8-9]|9[0-9]) 328," "pathfinding: the king didn't take the 4-tile drop to the point"
  rts_check pf_fatal "^rts orders: 1 .*x$" "pathfinding: a 7-tile drop wasn't refused"
  rts_check pf_fatal "^rts: leader 091D at 1650 296," "pathfinding: the king moved towards a fatal drop"
  rts_check pf_turn " 1995@19(4[8-9]|5[0-9])" "pathfinding: a soldier walking away from the point didn't turn and go there"
  rts_check pf_enemy "^sandbox:   [0-9A-F]{4} x= 158[0-9] y= 296 unit=0008 .*state=4001.* E$" "pathfinding: the king didn't fight the enemy on his way"
  rts_check pf_enemy "^rts: leader 091D at 141[1-5] 296," "pathfinding: the king didn't go on to the point after the fight"
  rts_check pf_barrels "^sandbox:  360 #%%#$" "builders: with barrels placed on the hole they didn't fill it (a barrel a column)"
  rts_check pf_barrels "^sandbox: 7E0719: 0000" "builders: the barrels action is still on after the hole was filled"
  rts_check pf_barrels "^sandbox: +1A8D x= +11[67][0-9] .*move=0002" "builders: the troop didn't halt at the hole's edge once it was filled"
  rts_check pf_barrels "^rts units: 1A8D@113[0-9] 1ACB@113[0-9] 0ACF@113[0-9] 091D" "builders: the troop didn't cross the filled hole when ordered"
  rts_check pf_barrels "^rts orders: 0" "builders: (the order across should be over)"
  rts_check pf_barrels "^build: placing 0$" "builders: the barrels' ghost stayed after the hole was filled"
  rts_check barrels_ghost "^build: placing 4 at 1176 344 ok target 143-144 row 45 side -1 barrels 2 .* tops 45 45$" "builders: the barrels' ghost isn't on the hole at x 1144 (2 barrels), the troop coming from the right"
  rts_check barrels_none "^build: placing 4 .* no$" "builders: the barrels' ghost isn't red away from a hole"
  rts_check pf_no_barrels "^sandbox: order: 1995 to 1100 344 refused" "pathfinding: builders without barrels were ordered over the hole"
  rts_check sandbox_pole "^sandbox: pole 2 at 1830 328" "sandbox: the pole wasn't added"
  rts_check sandbox_pole "^sandbox:   pole 2: built on" "sandbox: the builders didn't build on the added pole"
  rts_check sandbox_pole "^sandbox: 7E00E6: 0726 0148" "sandbox: the tent didn't move to the added pole"
  rts_check catapult_tap "^sandbox: catapult at 1984 328 angle FFFA" "catapult: a right click above the builder didn't raise the angle by one step"
  rts_check catapult_tap "^sandbox:   1995 x= 1960 y= 328 " "catapult: the builder walked when ordered to aim"
  rts_check catapult_up "^sandbox: catapult at 1984 328 angle FFF6" "catapult: the right button held above the builder didn't raise the angle to its limit"
  rts_check catapult_down "^sandbox: catapult at 1984 328 angle FFFF" "catapult: the right button held below the builder didn't lower the angle to its limit"
  rts_check build_catapult "^sandbox: 0 catapults" "builders: the catapult was built before the troop got to its place"
  rts_check build_catapult "^sandbox: catapult at 1928 328 " "builders: the catapult wasn't built where it was placed"
  rts_check build_catapult "^build: placing 0$" "builders: the catapult's ghost stayed after it was built"
  rts_check build_ladder "^sandbox:  320 H#" "builders: the ladder wasn't built where it was placed"
  rts_check build_ladder "^sandbox:  336 Hb" "builders: the ladder wasn't built where it was placed (its foot)"
  rts_check build_red "^build: placing 5 at 1920 328 no" "builders: the ladder's ghost in the tree isn't red"
  rts_check build_again "^build: placing 0$" "builders: the ladder's box again didn't cancel the placing"
  rts_check build_again "^rts cancel box: -1" "builders: the ladder's box is still marked after it was cancelled"
  rts_check build_right "^build: placing 0$" "builders: a right click didn't cancel the placing"
  rts_check build_right "^rts orders: 0" "builders: the right click that cancelled the placing gave an order"
  rts_check build_moved "^build: placing 0$" "builders: the ladder placed is still there after a move order elsewhere"
  rts_check build_moved "^sandbox:  320 \\.\\." "builders: the ladder was built after a move order elsewhere"
  rts_check home_free "^sandbox: 7FFF0D: 0007 0014 " "home: before the order the tent's builders count wasn't 20"
  rts_check home_free "^sandbox: 7E0721: FFFF FFFF FFFF 0007" "home: the troop's slot wasn't freed at once"
  rts_check home_free "^sandbox: 7FFF0D: 0007 0019 " "home: the troop didn't go back to the tent's count"
  rts_check home_free "^sandbox: 7E0739: FFFF FFFF FFFF FFFF FFFF FFFF FFFF FFFF" "home: the troop's units are still in the selectable list"
  rts_check home_free "^rts ghosts: 0" "home: the units didn't get home and vanish"
  rts_check home_free "^rts units: 091D@2014$" "home: only the king should be left in the list"
  rts_check home_recruit "^sandbox: 7E0721: 0003 FFFF FFFF 0007" "home: the freed slot didn't take a new troop"
  rts_check home_recruit "^sandbox: 7E0729: 0005 " "home: the new troop isn't whole"
  rts_check home_recruit "^rts ghosts: 0" "home: the old units didn't vanish"
  rts_check home_stranded "^sandbox: 7E0721: FFFF FFFF FFFF 0007" "home: the stranded troop's slot wasn't freed at once"
  rts_check home_stranded "^rts ghosts: 0" "home: the stranded units didn't vanish"
  rts_check home_stranded "^rts units: 091D@2014$" "home: only the king should be left (stranded)"
  rts_check home_tent "^sandbox: 7E0721: FFFF" "home: archers sent home while coming out of the tent weren't released"
  [ -z "$(grep '^sandbox: 7E00FC: ' "$out/home_tent.out" | grep -vE ': (0FE5|091D)$')" ] || { echo "mouse & keyboard: home: a unit sent home became the leader as it came out of the tent"; fail=1; }
  rts_check home_tent "^rts: leader 091D " "home: the king isn't the leader after the troop left"
  rts_check home_tent "^rts ghosts: 0" "home: the archers sent home from the tent didn't vanish"
  rts_check pf_home "^rts units: 091D@2014$" "pathfinding: a troop sent back to the tent during an order is still in the list"
  rts_check pf_home "^rts ghosts: [0-5]$" "pathfinding: a troop sent back to the tent during an order didn't head home"
  rts_check pf_home "^rts orders: 0" "pathfinding: the order of a troop sent back to the tent didn't end"
  rts_check pf_home "^sandbox: order: 1995 to 1700 320 refused" "pathfinding: a unit going back to the tent took an order"
  rts_check archers_hold "^rts orders: 0" "archers: the attack didn't end the troop's order"
  rts_check pf_enemy "^blood: [0-9]+ drops, [1-9][0-9]+ stains" "blood: the enemy the king fought left no blood on the ground"
  [ "$(grep '^wram' "$out/state_save.out")" = "$(grep '^wram' "$out/state_load.out")" ] && grep -q "^sandbox: state loaded" "$out/state_load.out" || { echo "saves: a state loaded in another session didn't play on the same ($(grep '^wram' "$out/state_save.out") / $(grep '^wram' "$out/state_load.out"))"; fail=1; }
  rts_check save_pause "^save: slot 0 stored" "saves: no autosave as the level started"
  rts_check save_pause "^save: slot 1 stored" "saves: the pause menu's Save didn't store slot 1"
  rts_check save_pause "^rts: leader 091D at 1924 " "saves: Load from the pause menu didn't put the king back"
  rts_check save_load_1 "^rts: leader 091D at 1924 " "saves: Load slot 1 from the main menu didn't put the king back"
  rts_check save_load_1 "^menus: screen -1, in a level 1" "saves: the level loaded from the main menu isn't running"
  rts_check save_load_auto "^rts: leader 091D at 2014 " "saves: the autosave didn't load the level's start"
  rts_check trap_bridge "^sandbox: 091D ordered to 1790 400" "trapdoors: an order across an open trapdoor bridge was refused"
  rts_check trap_bridge "^sandbox: 7E091D: 0763" "trapdoors: the king didn't wait at the edge of the open bridge"
  rts_check trap_bridge "^rts: leader 091D at 17(8[0-9]|9[0-9]) 400" "trapdoors: the king didn't cross the bridge to the point"
  [ "$(grep -cE 'x= 1981 y= 400 unit=0[02468]00 ' "$out/new_troops.out")" = 5 ] && [ "$(grep -cE 'x= 1957 y= 400 unit=0[02468]02 ' "$out/new_troops.out")" = 5 ] && [ "$(grep -cE 'x= 1933 y= 400 unit=0[02468]04 ' "$out/new_troops.out")" = 5 ] || { echo "mouse & keyboard: new troops: the three troops didn't stop each on its own place left of the tent"; fail=1; }
  [ "$(grep -cE 'x= 1996 y= 400 unit=0[02468]00 ' "$out/new_troop_order.out")" = 5 ] || { echo "mouse & keyboard: new troops: an order given as the troop came out didn't win"; fail=1; }
  rts_check overlay_pan "^rts orders: 1 [0-9]+,129>108,129!" "overlays: the order's target moved with the game's camera before the picture did"
  rts_check blood_mine "^blood: [0-9]+ drops, [0-9]+ stains, [1-9][0-9]* on units" "blood: a soldier of the player's dying left none on his troop"
  rts_check blood_mine "^blood shown: [1-9]" "blood: none drawn over the level"
  rts_check pf_sheep "^sandbox: path: [0-9]+ nodes: start\\(992,304\\)" "pathfinding: Real World 4's sheep block the way"
  rts_check pf_hook "^rts units: 091D@12[23][0-9]\\b" "pathfinding: the king ordered off Cavern 1's hook didn't drop and walk to the point"
  rts_check pf_hook "^rts orders: 0" "pathfinding: the order off Cavern 1's hook didn't finish"
  rts_check pf_pipe "^sandbox: path: [0-9]+ nodes: start\\(1152,424\\) walk\\(1136,432\\) pipe\\(1056,232\\)" "pathfinding: no route through Cloud World 1's snake pipe"
  rts_check pf_pipe "^rts units: 091D@109[0-9]\\b" "pathfinding: the king ordered through the snake pipe didn't come out and walk to the point"
  rts_check pf_pipe "^rts orders: 0" "pathfinding: the order through the snake pipe didn't finish"
  rts_check pf_pipe_exit "^rts units: 091D@1056\\b" "pipes: a unit coming out of a snake pipe wasn't halted there"
  rts_check pf_stack "^rts units: .*1539@19[0-9] 0FA7@19[0-9] 09D7@19[0-9]" "barrels: the builders didn't get down the dome's drop onto the stacked barrels"
  for t in pf_stack stack_build stack_touch_tap; do
    rts_check $t "^sandbox:  232 \\.%\\.$" "barrels: no barrel stacked at x 184 y 232 ($t)"
    rts_check $t "^sandbox:  240 \\.%\\.$" "barrels: no barrel stacked at x 184 y 240 ($t)"
    rts_check $t "^sandbox: 7E0719: 0000" "barrels: the action is still on after the stack ($t)"
  done
  for t in stack_build stack_touch_tap; do
    rts_check $t "^sandbox:  216 \\.%#$" "barrels: the 4 barrels chosen don't reach the middle floor (row 27, $t)"
    rts_check $t "^sandbox:  208 \\.\\.\\.$" "barrels: more than the 4 barrels chosen ($t)"
  done
  rts_check pf_stack "^rts orders: 0" "barrels: the order down the stack didn't finish"
  rts_check stack_ghost "^build: placing 4 at 160 176 ok target 23-23 row 24 side 1 barrels 2 .* tops 29$" "barrels: the ghost isn't on the dome's drop (2 barrels, top row 29)"
  rts_check stack_drag "^build: placing 4 at 160 176 ok target 23-23 row 24 side 1 barrels 4 .* tops 27$" "barrels: dragged up to row 27 the ghost isn't 4 barrels"
  rts_check stack_touch "^build: placing 4 at 160 176 ok target 23-23 row 24 side 1 barrels 4 .* tops 27$" "barrels: a touch drag up to row 27 didn't choose 4 barrels"
  rts_check stack_touch "^rts: leader .* camera 0 90 " "barrels: the touch drag choosing them scrolled the view"
  rts_check stack_build "^sandbox: +09D7 x= +15[0-9] y= +176 .*move=0002" "barrels: the last builder didn't halt on the roof after the 4 barrels"
  rts_check stack_build "^rts units: 09D7@22[6-9]\\b" "barrels: the builder ordered past the 4 barrels didn't reach the bottom floor by the pipe"
  rts_check stack_build "^build: placing 0$" "barrels: the ghost stayed after the stack"
  rts_check stack_touch_tap "^build: placing 0$" "barrels: the touch tap on the chosen barrels didn't place them"
  rts_check info_troop "^info: troops 5/5@189,114; [1-9][0-9]* health bars; minimap 256x57 from 0" "unit info: no 5/5 over the builders' head, or no health bars or minimap"
  rts_check info_hurt "^info: troops 4/5@" "unit info: the builders' size didn't go to 4/5 when one died"
  rts_check info_hurt "health bars.* 85@" "unit info: a builder at 1 of 3 health has no bar at a third"
  rts_check info_lone "^info: troops;" "unit info: a troop of one unit has a size shown"
  rts_check blood_end "^blood: [0-9]+ drops, [1-9][0-9]* stains" "blood: the soldier killed before the level ended left no stains"
  rts_check blood_end "^blood shown: 0$" "blood: drawn over the screen after the level"
  rts_check archers_hold "^rts cancel box: 2" "archers: the attack's box isn't marked as the one that cancels"
  rts_check archers_again "^rts attacking: 0, volleys" "archers: the attack chosen again didn't stop it"
  rts_check archers_again "^rts cancel box: -1" "archers: a box is still marked after the attack stopped"
  rts_check barrels_once "^build: placing 4" "builders: the barrels' box didn't start placing them"
  rts_check barrels_once "^rts cancel box: 4" "builders: the barrels' box isn't marked while placing"
  rts_check barrels_again "^build: placing 0$" "builders: the barrels' box again didn't cancel the placing"
  rts_check barrels_again "^rts cancel box: -1" "builders: a box is still marked after the barrels were cancelled"
  rts_check archers_hold "^rts attacking: 1, volleys [4-9]" "archers: the attack wasn't repeated"
  [ "$(grep '^sandbox:   1995 x=' "$out/archers_hold.out" | sort -u | wc -l)" = 1 ] || { echo "archers: the troop didn't stop where it was attacking"; fail=1; }
  rts_check archers_move "^rts attacking: 0" "archers: a move order didn't end the attack"
  rts_check archers_move "^sandbox:   1995 x= 18[0-9][0-9] y= 328 " "archers: a move order after the attack didn't take them there"
  rts_check doors_none "^sandbox: order: 1995 to 378 350 refused" "doors: builders without their door action were sent through a door"
  rts_check doors_ghost "^build: placing 3 at 432 344 ok target 48-48 row 44 side -1 far 47 45" "doors: the ram's ghost isn't on the door at x 384, the troop coming from the right"
  rts_check doors_l6_ghost "^build: placing 3 at 332 184 ok target 36-36 row 24 side -1" "doors: level 6's door at x 288 can't be rammed from the right (the wall past the ram's place)"
  rts_check doors_l6 "^sandbox: 3 door columns" "doors: level 6's door at x 288 wasn't broken from the right"
  rts_check doors_l8_ghost "^build: placing 3 at 1864 136 ok target 227-227 row 18 side -1" "doors: level 8's door at x 1816 isn't rammed from the right (the side the troop is on)"
  rts_check doors_l8 "^sandbox: 1 door columns" "doors: level 8's door at x 1816 wasn't broken from the right"
  rts_check doors_l6_slope "^build: placing 3 at 848 416 no " "doors: the ram placed where the game's ram can't start (level 6's door at x 800 from the left, a slope)"
  rts_check doors_ram "^sandbox: 7E0719: 0000" "doors: the ram's action was on before the troop got to its place"
  rts_check doors_ram "^sandbox: 7E0719: 0080" "doors: the ram didn't start at the door"
  rts_check doors_ram "^sandbox: 6 door columns" "doors: the door wasn't broken"
  rts_check doors_ram "^build: placing 0$" "doors: the ram's ghost stayed after the door was broken"
  rts_check pf_no_barrels "^rts units: 1995@11(79|80) 1919@1196 1A8D@1212 1ACB@1228 0ACF@124(3|4) " "pathfinding: builders without barrels moved"
  for n in king early bar; do
    rts_check rts_pick_$n "^rts: leader 091D .* mode 1, panel 0" "unit picking ($n) didn't end with the king selected and the bar showing his actions"
  done
  rts_check rts_order_kept "^rts: leader 091D" "the king wasn't selected while the soldier walked"
  rts_check rts_order_kept " 1995@(1899|1900)( |$)" "the soldier ordered before another unit was selected didn't stop at his point"
  rts_check rts_order_kept "^rts orders: 0" "the soldier's order is still pending after he stopped"
  rts_check rts_pick_tent "mode [17], panel 0" "a second click on the tent didn't leave unit picking"
  rts_check rts_keys "camera 1[0-6][0-9][0-9] 214 mode 7" "A didn't scroll the camera"
  rts_check rts_center "camera 1792 214 mode 1" "Space didn't bring the camera back to the leader"
  rts_check rts_edge "camera 1[0-6][0-9][0-9] 214 mode 7" "the window's edge didn't scroll the camera"
  rts_check rts_edge0 "camera 1[0-6][0-9][0-9] 214 mode 7" "the window's very first column didn't scroll the camera"
  rts_check rts_hud_edge "camera 1792 214 mode 1" "the pointer on the status bar's bottom row scrolled the camera"
  rts_check rts_drag "camera 1742 214 mode 7" "a middle drag didn't move the camera by the drag over the zoom"
  rts_check rts_pause "^menus: screen 61952" "the pause key didn't open the pause menu"
  rts_check rts_menu "^menus: screen 61440" "clicks didn't reach Options in the main menu"
  rts_check editor_test "^editor: stored slot 0 " "level editor: Save didn't store the level"
  rts_check editor_test "^editor: mode 3, level from 1" "level editor: Test didn't play the level"
  rts_check editor_test "^menus: screen -1, in a level 1" "level editor: the tested level isn't running"
  rts_check editor_exit "^menus: screen 0, in a level 0" "level editor: Exit didn't go back to the main menu"
  grep -q "^editor: mode" "$out/editor_exit.out" && { echo "mouse & keyboard: level editor: still on after Exit"; fail=1; }
  rts_check editor_back "^editor: mode 2, level from 1" "level editor: the pause menu's Back to the editor didn't go back to editing"
  rts_check editor_back "^sandbox:  280 b" "level editor: the house isn't there after testing"
  [ $fail = 0 ] && echo "mouse & keyboard: OK"
  grep -Eq "^sandbox: no more enemies come out; [1-9][0-9]* enemy soldiers die" "$out/sandbox.out" || { echo "sandbox: noenemies didn't kill the enemies"; fail=1; }
  n=$(sed -n '/^sandbox: > list/,$p' "$out/sandbox.out" | grep -c " E$" || true)
  [ "$n" = 1 ] && grep -Eq "^sandbox:   [0-9A-F]{4} x= 1[78][0-9][0-9] y= 320 unit=0008 .* E$" "$out/sandbox.out" || { echo "sandbox: expected only the spawned soldier, standing on the new floor ($n enemies)"; fail=1; }
  lv_check() {   # NAME PATTERN WHAT
    grep -Eq "$2" "$out/$1.out" || { echo "level files: $3"; fail=1; }
  }
  lv_check level_changed "^sandbox:   pole 2 at 1700 320" "the changed level's new pole isn't in the game's list"
  lv_check level_changed "^sandbox:  336 #{23}" "the changed level's flat ground isn't in the map"
  lv_check level_changed "^sandbox:   [0-9A-F]{4} x= 1650 y= 320 unit=[0-9A-F]{4} kind=0016" "the changed level's gold pile isn't there"
  lv_check level_empty "^sandbox:  344 \.{12}#{3}" "the empty level isn't empty, or its ground is missing"
  lv_check level_empty "^sandbox:   091D x= 2014 y= 328 .* G$" "the empty level's king isn't standing by the tent"
  n=$(sed -n '/^sandbox: > list/,$p' "$out/level_empty.out" | grep "^sandbox:   " | grep -vc "kind=0000" || true)
  [ "$n" = 2 ] || { echo "level files: the empty level should have the king and the gold pile only ($n objects)"; fail=1; }
  [ $fail = 0 ] && echo "sandbox: OK"
  # 7.
  for r in "$root"/tests/recordings/*.inp; do
    n=$(basename "$r" .inp)
    want=$(sed -n 's/^# wram //p' "$r"); got=$(sed -n 's/^wram //p' "$out/rec_$n.out")
    [ -n "$want" ] && [ "$want" = "$got" ] || { echo "recording $n: the replay didn't reach the recorded state ($want / $got)"; fail=1; }
    [ "$(rc_of rec_verify_$n)" = 0 ] && grep -Eq "^verify: [0-9]+ calls checked, 0 with differences" "$out/rec_verify_$n.out" ||
      { echo "recording $n: translated code differs from the original in verify mode (see $out/rec_verify_$n.out)"; fail=1; }
    k=$(( $(sed -n 's/^polls //p' "$r") / 1000 ))
    [ "$(grep -c "^poll " "$out/rec_verify_$n.out")" -ge "$k" ] && [ "$(grep "^poll " "$out/rec_verify_$n.out" | head -n "$k")" = "$(grep "^poll " "$out/rec_$n.out" | head -n "$k")" ] ||
      { echo "recording $n: verify mode's timing or state differs from the original's (poll lines in $out/rec_verify_$n.out and rec_$n.out)"; fail=1; }
  done
  [ $fail = 0 ] && echo "recordings: OK"
  # 8.
  forced_check
fi
if [ "$mode" = "--busy" ]; then
  for level in $levels; do run busy_verify_$level 1800 -N verify -l $level -n 7000 -R $level $start; done
  wait
  for level in $levels; do
    rc=$(rc_of busy_verify_$level)
    if [ "$rc" != 0 ]; then echo "level $level: busy verify failed (exit $rc, see $out/busy_verify_$level.out)"; fail=1; fi
  done
  echo "busy verify:"
  grep -h '^verify [0-9A-F]' "$out"/busy_verify_*.out | awk '{calls[$2" "$3]+=$5; bad[$2" "$3]+=$9} END {for (k in calls) printf "  %-36s %8d calls checked, %d with differences\n", k, calls[k], bad[k]}' | sort
fi
echo "verify ($([ "$mode" = "--quick" ] && echo "levels $levels" || echo "all levels")):"
grep -h '^verify [0-9A-F]' "$out"/verify_*.out | awk '{calls[$2" "$3]+=$5; bad[$2" "$3]+=$9} END {for (k in calls) printf "  %-36s %6d calls checked, %d with differences\n", k, calls[k], bad[k]}' | sort
[ $fail = 0 ] && echo "REGRESSION TEST $([ "$mode" = "--quick" ] && echo "(QUICK) ")PASSED" || { echo "REGRESSION TEST FAILED"; exit 1; }
