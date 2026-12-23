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
"$build/watch/zephyr/zephyr.exe" -s="$sim" -d=0 -testid=watch -RealEncryption=1 & a=$!
"$build/phone/zephyr/zephyr.exe" -s="$sim" -d=1 -testid=phone -RealEncryption=1 & b=$!
"$build/phone/zephyr/zephyr.exe" -s="$sim" -d=2 -testid=stranger -RealEncryption=1 & c=$!
./bs_2G4_phy_v1 -s="$sim" -D=3 -sim_length=90e6 >/dev/null & d=$!
rc=0
for pid in $a $b $c $d; do wait "$pid" || rc=1; done
[ $rc = 0 ] && echo "BSIM PASSED" || echo "BSIM FAILED"
exit $rc
