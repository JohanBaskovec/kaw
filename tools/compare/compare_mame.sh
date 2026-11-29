#!/bin/bash
# Screenshot the native core and MAME at the same frames with the same inputs
# (Start pressed for 3 frames every 40 frames from 700 to 1300), then compare.
# usage: compare_mame.sh "150 400 600 900" [outdir]
set -e
root="$(cd "$(dirname "$0")/../.." && pwd)"
frames="$1"; out="${2:-$root/work/compare}"
mkdir -p "$out/mame"
args=""
for f in $(seq 700 40 1300); do args="$args -i $f:S -i $((f+3)):-"; done
for f in $frames; do args="$args -s $f:$out/ours_$f.png"; done
last=$(echo $frames | tr ' ' '\n' | sort -n | tail -1)
"$root/build/kaw-headless" "$root/rom/kaw.sfc" -n "$last" $args
rm -f "$out"/mame/snes/*.png
KAW_TRACE=0 KAW_SNAPS="$frames" KAW_SNAPDIR="$out/mame" MAME_ROMPATH="${MAME_ROMPATH:-$root/work/mame-roms}" \
  "$root/tools/trace/run_trace.sh" "$root/tools/compare/mame_snaps.lua" /dev/null > /dev/null 2>&1
i=0; fail=0
for f in $(echo $frames | tr ' ' '\n' | sort -n); do
  m=$(printf "%s/mame/snes/%04d.png" "$out" $i)
  python3 -I "$root/tools/compare/compare_frames.py" "$out/ours_$f.png" "$m" "$out/diff_$f.png" || fail=1
  i=$((i+1))
done
exit $fail
