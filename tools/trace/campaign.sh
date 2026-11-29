#!/bin/bash
# Coverage campaign: traced runs of every level plus menus, N jobs in parallel.
# usage: campaign.sh <outdir> [jobs]
here="$(cd "$(dirname "$0")" && pwd)"
out="$1"; jobs="${2:-3}"; mkdir -p "$out"
levels="24 23 25 22 29 30 31 32 26 1 2 3 4 5 6 7 8 11 12 13 14 15 16 17 18 21"
{
  for L in $levels; do echo "KAW_LEVEL=$L KAW_MONKEY=1 KAW_SEED=$L KAW_FRAMES=3600 warp.lua lvl$L"; done
  for M in 1 2 3; do echo "KAW_MENU=$M KAW_FRAMES=2400 menu.lua menu$M"; done
  echo "KAW_LEVEL=24 KAW_MONKEY=1 KAW_SEED=99 KAW_FRAMES=3600 warp.lua mouse24 -ctrl1 mouse"
  echo "KAW_LEVEL=1 KAW_MONKEY=1 KAW_SEED=98 KAW_FRAMES=3600 warp.lua mouse1 -ctrl1 mouse"
} | xargs -P "$jobs" -L 1 bash -c '
  envs=(); while [[ "$1" == *=* ]]; do envs+=("$1"); shift; done
  script="$1"; name="$2"; shift 2
  [ -e "'"$out"'/$name.insn.tsv" ] && exit 0
  env "${envs[@]}" KAW_SNAPDIR="'"$out"'/snaps/$name" "'"$here"'/run_trace.sh" "'"$here"'/scripts/$script" "'"$out"'/$name" "$@" > "'"$out"'/$name.log" 2>&1
  echo "done $name: $(tail -1 "'"$out"'/$name.log")"
' _
echo CAMPAIGN_FINISHED
