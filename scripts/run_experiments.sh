#!/bin/bash
# Runs every Headroom experiment and writes results/<run>/{bench,killer}.jsonl.
# Needs root, cgroup v2, PSI and a zram module. Restores the machine's swap setup when done.
#
#   sudo scripts/run_experiments.sh [build-dir]
set -euo pipefail

BUILD=${1:-build}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
RESULTS=$ROOT/results
CG=/sys/fs/cgroup/headroom
APPS=$CG/apps
META=/run/headroom/meta

# Every memory mode gets the same RAM budget; only how it is used changes.
BUDGET_MB=1600   # RAM the apps may use in total
ZRAM_MB=400      # in zram mode, this much of the budget holds compressed pages instead
SCALE=0.6        # shrink the catalogue's app sizes to fit this machine (about 3.2 GB in total)
ZIPF_LAUNCHES=120

DISK_SWAP=$(swapon --show=NAME --noheadings | grep -v zram | head -1 || true)

restore() {
  swapoff /dev/zram0 2>/dev/null || true
  echo 1 > /sys/block/zram0/reset 2>/dev/null || true
  [ -n "$DISK_SWAP" ] && swapon "$DISK_SWAP" 2>/dev/null || true
  pkill -x headroomd 2>/dev/null || true
  rmdir "$APPS"/* 2>/dev/null || true
  rmdir "$APPS" "$CG" 2>/dev/null || true
}
trap restore EXIT

swap_mode() {
  swapoff /dev/zram0 2>/dev/null || true
  echo 1 > /sys/block/zram0/reset
  case $1 in
    none) [ -n "$DISK_SWAP" ] && swapoff "$DISK_SWAP" 2>/dev/null || true ;;
    disk) [ -n "$DISK_SWAP" ] && { swapon "$DISK_SWAP" 2>/dev/null || true; } ;;
    zram)
      [ -n "$DISK_SWAP" ] && swapoff "$DISK_SWAP" 2>/dev/null || true
      echo lzo-rle > /sys/block/zram0/comp_algorithm
      echo $((BUDGET_MB * 2))M > /sys/block/zram0/disksize   # room for uncompressed pages
      echo ${ZRAM_MB}M > /sys/block/zram0/mem_limit          # ...but only this much real RAM
      mkswap /dev/zram0 >/dev/null
      swapon -p 100 /dev/zram0 ;;
  esac
}

# run <name> <mode> <workload> <killer settings...> [-- extra flashbench args]
run() {
  local name=$1 mode=$2 workload=$3; shift 3
  if [ -n "${ONLY:-}" ] && [[ $name != $ONLY ]]; then return; fi   # ONLY=pattern runs a subset
  local killer_args=() bench_args=()
  while [ $# -gt 0 ] && [ "$1" != "--" ]; do killer_args+=("$1"); shift; done
  [ "${1:-}" = "--" ] && { shift; bench_args=("$@"); }

  local out=$RESULTS/$name
  rm -rf "$out"; mkdir -p "$out"
  swap_mode "$mode"

  local budget=$BUDGET_MB swap=0
  case $mode in
    disk) swap=4096 ;;
    zram) budget=$((BUDGET_MB - ZRAM_MB)); swap=$((BUDGET_MB * 2)) ;;
  esac
  # --generous: give the apps far more memory than they need, so any kill is a wrong kill.
  local kept=()
  for extra in ${bench_args[@]+"${bench_args[@]}"}; do
    if [ "$extra" = "--generous" ]; then budget=6000; else kept+=("$extra"); fi
  done
  bench_args=(${kept[@]+"${kept[@]}"})

  mkdir -p "$APPS" "$META"
  echo +memory > "$CG/cgroup.subtree_control"
  echo $((budget << 20)) > "$APPS/memory.max"
  echo $((swap << 20)) > "$APPS/memory.swap.max"
  sync; echo 3 > /proc/sys/vm/drop_caches

  "$BUILD/headroomd" "$APPS" "$META" "$out/killer.jsonl" "${killer_args[@]}" 2>"$out/killer.err" &
  local killer=$!
  sleep 0.5
  "$BUILD/flashbench" --apps-cgroup "$APPS" --meta "$META" --appsim "$BUILD/appsim" \
    --out "$out/bench.jsonl" --workload "$workload" --launches $ZIPF_LAUNCHES --scale $SCALE \
    ${bench_args[@]+"${bench_args[@]}"} | tee "$out/summary.json"
  kill -TERM $killer; wait $killer || true
  echo "{\"run\":\"$name\",\"mode\":\"$mode\",\"workload\":\"$workload\",\"budget_mb\":$budget,\"killer\":\"${killer_args[*]}\"}" > "$out/run.json"
  rmdir "$APPS"/* 2>/dev/null || true
  rmdir "$APPS" 2>/dev/null || true   # a fresh cgroup per run, so its counters start at zero
}

[ -e /sys/block/zram0 ] || modprobe zram num_devices=1
mkdir -p "$CG"
echo +memory > /sys/fs/cgroup/cgroup.subtree_control

echo "== 1. Memory density: same RAM, used three ways (MemFusion-style disk swap vs MemCompress-style zram)"
for mode in none disk zram; do
  run "density-$mode-flash30" $mode flash30 policy=lru
  run "density-$mode-zipf" $mode zipf policy=lru
done

echo "== 2. Kill policy, with zram"
for policy in heaviest frequency mru; do
  run "policy-$policy-flash30" zram flash30 policy=$policy
  run "policy-$policy-zipf" zram zipf policy=$policy
done

echo "== 3. Killing on every partial stall vs only when swap can't absorb it"
run killer-alone-flash30 zram flash30 policy=lru partial_stall_alone=on
run killer-alone-zipf zram zipf policy=lru partial_stall_alone=on

echo "== 4. Compaction churn with plenty of free memory (the crDroid bug)"
run churn-naive zram zipf policy=lru churn_guard=off -- --generous --pageout-bg --wake-pct 5
run churn-guarded zram zipf policy=lru churn_guard=on -- --generous --pageout-bg --wake-pct 5

echo "== 5. A bad setting is clamped, not fatal"
run bad-config zram flash30 policy=lru psi_full_ms=1500 psi_window_ms=100

echo "done: results in $RESULTS"
