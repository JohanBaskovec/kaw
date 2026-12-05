#!/bin/bash
# Explore every level (and from power-on) in parallel, then merge.
# usage: tools/explore/run_all.sh SECONDS_PER_LEVEL [OUT_DIR] [extra kaw-explore args]
# needs OUT_DIR/baseline.bin (tools/explore/baseline.sh). Also explores from
# each recording in tests/recordings (and KAW_RECORDINGS, more files).
# KAW_SEED=N: other random seeds than the last round's.
cd "$(dirname "$0")/../.."
# the level IDs ($FE): 9, 10, 19, 20 and 27 are unused, 28 is the attract sequence (docs/ROM_ANALYSIS.md)
LEVELS=${KAW_LEVELS:-"1 2 3 4 5 6 7 8 11 12 13 14 15 16 17 18 21 22 23 24 25 26 28 29 30 31 32"}
t=${1:-120}; out=${2:-work/explore}; shift 2; extra="$@"
E=${KAW_EXPLORE:-build/kaw-explore}
P=${KAW_JOBS:-4}
S=${KAW_SEED:-0}
$E rom/kaw.sfc -o "$out/title" -t $((t * 2)) -r $((7 + S)) -b "$out/baseline.bin" $extra > "$out/title.log" 2>&1 &
for r in tests/recordings/*.inp $KAW_RECORDINGS; do
  $E rom/kaw.sfc -o "$out/rec_$(basename "$r" .inp)" -I "$r" -t $((t * 2)) -r $((3 + S)) -b "$out/baseline.bin" -c $extra > "$out/rec_$(basename "$r" .inp).log" 2>&1 &
  while [ "$(jobs -r | wc -l)" -ge $P ]; do sleep 1; done
done
for l in $LEVELS; do
  $E rom/kaw.sfc -o "$out/l$l" -l $l -t $t -r $((l + S)) -b "$out/baseline.bin" -c $extra > "$out/l$l.log" 2>&1 &
  while [ "$(jobs -r | wc -l)" -ge $P ]; do sleep 1; done
done
wait
python3 tools/explore/covmerge.py "$out/explored.bin" "$out/baseline.bin" "$out"/l*/coverage.bin "$out"/rec_*/coverage.bin "$out"/title/coverage.bin > /dev/null
python3 tools/explore/covmerge.py -c "$out/baseline.bin" "$out/explored.bin"
for d in "$out"/title "$out"/rec_* "$out"/l*; do [ -f "$d/report.txt" ] && echo "$(basename $d): $(grep -m1 "^instructions run" $d/report.txt)"; done; true
