#!/bin/sh
# tft host test：mock bus＋mock HAL 驗 init／window／draw／交叉核對／schema v2 時序。
#
# FAT-only（2026-12-17）：tft.c 只讀 /data/tft/<profile>.json；host test 用
# -DNC_TFT_PANEL_DIR="<temp>/tft" 指去模擬 FAT 目錄（ports/panels/*.json＋fixtures）。
set -e
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
OUT="${TMPDIR:-/tmp}/tft_test_build"
TFT="$OUT/tft"
CJSON="$ROOT/firmware/managed_components/espressif__cjson/cJSON"
rm -rf "$OUT"
mkdir -p "$OUT" "$TFT"

python3 "$ROOT/tools/panel_check.py" >/dev/null
python3 "$ROOT/tools/panel_check.py" --dir "$ROOT/tools/hosttest/tft_test/fixtures" >/dev/null
# 模擬 FAT /data/tft/：型號庫＋ test-only fixtures（repeat／delay／reset／cumulative）
cp "$ROOT"/ports/panels/*.json "$TFT"/
cp "$ROOT"/tools/hosttest/tft_test/fixtures/*.json "$TFT"/
cc -std=c11 -w -I"$CJSON" -c "$CJSON/cJSON.c" -o "$OUT/cJSON.o"

cc -std=c11 -Wall -Wextra -Werror \
   -D_POSIX_C_SOURCE=200809L \
   -DNC_TFT_PANEL_DIR="\"$TFT\"" \
   -I"$ROOT/tools/hosttest/tft_test/stubs" \
   -I"$ROOT/firmware/components/sw/tft" \
   -I"$ROOT/firmware/components/sw/tft/include" \
   -I"$CJSON" \
   "$ROOT/tools/hosttest/tft_test/main.c" \
   "$ROOT/tools/hosttest/tft_test/stubs/hals.c" \
   "$ROOT/firmware/components/sw/tft/tft.c" \
   "$ROOT/firmware/components/sw/tft/tft_panel.c" \
   "$ROOT/firmware/components/sw/tft/tft_ctrl_gpio.c" \
   "$OUT/cJSON.o" \
   -o "$OUT/tft_test"
"$OUT/tft_test"
