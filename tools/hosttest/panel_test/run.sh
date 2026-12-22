#!/bin/sh
# 面板 descriptor＋型號庫的 host 測試（POSIX；唔需要 IDF／板）。
# FAT-only（2026-12-17）：冇內嵌 pack；descriptor 由 ports/TFT/*.json 直接讀。
set -e
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
OUT="${TMPDIR:-/tmp}/panel_test_build"
# 用 repo 內已追蹤的 cJSON（1.7.19）；fresh clone 唔需要先 fetch managed_components。
CJSON="$ROOT/web_tools/wasm"
rm -rf "$OUT"
mkdir -p "$OUT"

# 1) descriptor schema 驗證（ports/TFT＋project data/tft）
python3 "$ROOT/tools/panel_check.py" >/dev/null

# 2) cJSON（第三方：關警告）
cc -std=c11 -w -I"$CJSON" -c "$CJSON/cJSON.c" -o "$OUT/cJSON.o"

# 3) parser＋型號庫＋測試
cc -std=c11 -Wall -Wextra -Werror \
   -D_POSIX_C_SOURCE=200809L \
   -I"$ROOT/firmware/components/sw/tft" \
   -I"$CJSON" \
   "$ROOT/tools/hosttest/panel_test/main.c" \
   "$ROOT/firmware/components/sw/tft/tft_panel.c" \
   "$OUT/cJSON.o" \
   -o "$OUT/panel_test"
"$OUT/panel_test" "$ROOT/ports/TFT"
