#!/bin/sh
# tft host test：mock bus＋mock HAL 驗 init／window／draw／交叉核對／schema v2 時序。
set -e
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
OUT="${TMPDIR:-/tmp}/tft_test_build"
GEN="$OUT/gen"
PANELS="$OUT/panels"
CJSON="$ROOT/firmware/managed_components/espressif__cjson/cJSON"
rm -rf "$OUT"
mkdir -p "$OUT" "$PANELS" "$GEN"

python3 "$ROOT/tools/panel_check.py" >/dev/null
# 內嵌包（正式 _panels）＋ test-only fixtures（repeat／delay／reset／cumulative）
cp "$ROOT"/ports/_panels/*.json "$PANELS"/
cp "$ROOT"/tools/hosttest/tft_test/fixtures/*.json "$PANELS"/
python3 "$ROOT/tools/panel_check.py" --dir "$ROOT/tools/hosttest/tft_test/fixtures" >/dev/null
python3 "$ROOT/tools/panel_pack.py" --dir "$PANELS" --out "$GEN" >/dev/null
cc -std=c11 -w -I"$CJSON" -c "$CJSON/cJSON.c" -o "$OUT/cJSON.o"

cc -std=c11 -Wall -Wextra -Werror \
   -D_POSIX_C_SOURCE=200809L \
   -I"$ROOT/tools/hosttest/tft_test/stubs" \
   -I"$ROOT/firmware/components/sw/tft" \
   -I"$ROOT/firmware/components/sw/tft/include" \
   -I"$GEN" -I"$CJSON" \
   "$ROOT/tools/hosttest/tft_test/main.c" \
   "$ROOT/tools/hosttest/tft_test/stubs/hals.c" \
   "$ROOT/firmware/components/sw/tft/tft.c" \
   "$ROOT/firmware/components/sw/tft/tft_panel.c" \
   "$ROOT/firmware/components/sw/tft/tft_ctrl_gpio.c" \
   "$GEN/nc_panels_gen.c" \
   "$OUT/cJSON.o" \
   -o "$OUT/tft_test"
"$OUT/tft_test"
