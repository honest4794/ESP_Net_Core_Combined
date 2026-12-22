#!/usr/bin/env bash
# modeState_test — mode schedule publisher / subscriber mirror host test。
set -euo pipefail
T="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$T/../../.." && pwd)"
OUT="$T/build"
mkdir -p "$OUT"
cc -std=c17 -Wall -Wextra -Werror -O2 \
    -I"$ROOT/firmware/components/sys/mode/include" \
    "$ROOT/firmware/components/sys/mode/nc_mode_state.c" \
    "$T/modeState_test.c" -o "$OUT/modeState_test"
"$OUT/modeState_test"
