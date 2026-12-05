#!/bin/bash
# The coverage the usual test runs reach (natives off): the title and menus,
# then every level with random play as tests/regress.sh's busy runs do.
# usage: tools/explore/baseline.sh [OUT_DIR]   -> OUT_DIR/baseline.bin
set -e
cd "$(dirname "$0")/../.."
# the level IDs ($FE): 9, 10, 19, 20 and 27 are unused, 28 is the attract sequence (docs/ROM_ANALYSIS.md)
LEVELS=${KAW_LEVELS:-"1 2 3 4 5 6 7 8 11 12 13 14 15 16 17 18 21 22 23 24 25 26 28 29 30 31 32"}
out=${1:-work/explore}; mkdir -p "$out/prof"
H=${KAW_HEADLESS:-build/kaw-headless}
start=""; for f in $(seq 700 40 1300); do start="$start -i $f:S -i $((f+3)):-"; done
jobs=()
$H rom/kaw.sfc -N off -n 3000 $start -p "$out/prof/title.bin" >/dev/null 2>&1 &
for l in $LEVELS; do
  $H rom/kaw.sfc -N off -l $l -n 3000 -R $l $start -p "$out/prof/l$l.bin" >/dev/null 2>&1 &
  while [ "$(jobs -r | wc -l)" -ge 4 ]; do sleep 0.2; done
done
wait
python3 tools/explore/covmerge.py "$out/baseline.bin" "$out"/prof/*.bin
