#!/bin/bash
# Run MAME with a Lua input script and reduce its CPU trace to coverage TSVs.
# usage: run_trace.sh <script.lua> <out-prefix> [extra mame args...]
# Env: MAME_ROMPATH (dir containing snes/spc700.rom, required)
#      KAW_ROM (default rom/kaw.sfc), KAW_SNAPDIR, KAW_TRACE=0 to disable tracing,
#      KAW_CHUNK (frames per trace chunk, default 120)
set -e
here="$(cd "$(dirname "$0")" && pwd)"; root="$(cd "$here/../.." && pwd)"
script="$1"; out="$2"; shift 2
rom="${KAW_ROM:-$root/rom/kaw.sfc}"
collector="$root/work/tracecollect"
[ -x "$collector" ] && [ "$collector" -nt "$here/tracecollect.c" ] || gcc -O2 -o "$collector" "$here/tracecollect.c"
tdir="$(mktemp -d "$root/work/trace.XXXXXX")"
export KAW_TRACE_DIR="$tdir" KAW_TRACE="${KAW_TRACE:-1}" KAW_LIB="$here/kawlib.lua"
reduce() {  # process finished chunks
  for f in "$tdir"/*.ready; do
    [ -e "$f" ] || continue
    "$collector" "$f" "${f%.ready}" 2>/dev/null && rm -f "$f"
  done
}
( while [ ! -e "$tdir/.stop" ]; do reduce; sleep 1; done; reduce ) &
rpid=$!
/usr/games/mame snes -rompath "${MAME_ROMPATH:?set MAME_ROMPATH}" -cart "$rom" \
  -video none -sound ${KAW_SOUND:-none} -nothrottle -skip_gameinfo -debug -debugger none \
  -snapshot_directory "${KAW_SNAPDIR:-$root/work/snaps}" \
  -autoboot_script "$script" "$@" 2>&1 | grep -v -e XDG_RUNTIME -e ALSA -e seconds_to_run || true
touch "$tdir/.stop"; wait $rpid
rm -f "$tdir"/*.log   # an unfinished chunk, if MAME exited abruptly
if [ "$KAW_TRACE" = 1 ]; then python3 -I "$here/merge.py" "$out" "$tdir"/chunk_*.insn.tsv; fi
rm -rf "$tdir"
