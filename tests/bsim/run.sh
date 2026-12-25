#!/usr/bin/env bash
# Builds the watch and a test phone for a simulated radio (BabbleSim) and runs
# them together. Setup: docs/development.md.
set -euo pipefail
: "${BSIM_OUT_PATH:?}" "${BSIM_COMPONENTS_PATH:?}" "${ZEPHYR_BASE:?}"

here="$(cd "$(dirname "$0")" && pwd)"
build="${BUILD_DIR:-$here/../../build-bsim}"
sim="ynotificator_$$"

build_role() {
  west build -b nrf52_bsim/native -d "$build/$1" "$here" -- -DROLE="$1" >"$build/$1.log" 2>&1 ||
    { grep -E "error|Error|undefined" -A5 "$build/$1.log" | head -60; return 1; }
}
mkdir -p "$build"
build_role watch & w=$!
build_role phone & p=$!
wait $w; wait $p

cd "$BSIM_OUT_PATH/bin"
# run <watch test> <path loss in dB>: next to the watch, then at the end of its range
run() {
  local id="${sim}_$1" pids=() rc=0
  "$build/watch/zephyr/zephyr.exe" -s="$id" -d=0 -testid="$1" -RealEncryption=1 & pids+=($!)
  "$build/phone/zephyr/zephyr.exe" -s="$id" -d=1 -testid=phone -RealEncryption=1 & pids+=($!)
  "$build/phone/zephyr/zephyr.exe" -s="$id" -d=2 -testid=stranger -RealEncryption=1 & pids+=($!)
  ./bs_2G4_phy_v1 -s="$id" -D=3 -sim_length=90e6 -argschannel -at="$2" >/dev/null & pids+=($!)
  for pid in "${pids[@]}"; do wait "$pid" || rc=1; done
  return $rc
}
run_alone() {
  local id="${sim}_alone" pids=() rc=0
  "$build/watch/zephyr/zephyr.exe" -s="$id" -d=0 -testid=watch_alone & pids+=($!)
  ./bs_2G4_phy_v1 -s="$id" -D=1 -sim_length=90e6 >/dev/null & pids+=($!)
  for pid in "${pids[@]}"; do wait "$pid" || rc=1; done
  return $rc
}
run_lost() {
  local id="${sim}_lost" pids=() rc=0
  "$build/watch/zephyr/zephyr.exe" -s="$id" -d=0 -testid=watch_lost -RealEncryption=1 & pids+=($!)
  "$build/phone/zephyr/zephyr.exe" -s="$id" -d=1 -testid=phone_lost -RealEncryption=1 & pids+=($!)
  ./bs_2G4_phy_v1 -s="$id" -D=2 -sim_length=40e6 >/dev/null & pids+=($!)
  for pid in "${pids[@]}"; do wait "$pid" || rc=1; done
  return $rc
}
rc=0
run watch 60 & near=$!
run watch_far 92 & far=$!
run_alone & alone=$!
run_lost & lost=$!
wait $near || rc=1
wait $far || rc=1
wait $alone || rc=1
wait $lost || rc=1
[ $rc = 0 ] && echo "BSIM PASSED" || echo "BSIM FAILED"
exit $rc
