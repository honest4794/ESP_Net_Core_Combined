#!/bin/sh
# tft host test：mock bus＋mock HAL 驗 init／window／draw／交叉核對／schema v2 時序
# ＋ cache 流程（/data/tft/<ID>.json → /data/cache/tft.ncst；刪來源仍可由 cache boot）。
#
# 2026-12-17 cache 流程：tft_cache.c 由來源 JSON 打包 NCTFT cache；loader 只讀 cache。
# host test 用 -DNC_TFT_PANEL_DIR="<temp>/tft" -DNC_TFT_CACHE_PATH="<temp>/cache/tft.ncst"
# 指去模擬 FAT 目錄；cache dict／manifest 整合部分（ESP_PLATFORM）host 唔編。
set -e
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
OUT="${TMPDIR:-/tmp}/tft_test_build"
TFT="$OUT/tft"
CACHE_DIR="$OUT/cache"
# 用 repo 內已追蹤的 cJSON（1.7.19）；fresh clone 唔需要先 fetch managed_components。
CJSON="$ROOT/web_tools/wasm"
rm -rf "$OUT"
mkdir -p "$OUT" "$TFT" "$CACHE_DIR"

python3 "$ROOT/tools/panel_check.py" >/dev/null
python3 "$ROOT/tools/panel_check.py" --dir "$ROOT/tools/hosttest/tft_test/fixtures" >/dev/null
# 模擬 FAT /data/tft/：型號庫＋ test-only fixtures；CACHEPANEL 用嚟試 cache 流程。
cp "$ROOT"/ports/TFT/*.json "$TFT"/
cp "$ROOT"/tools/hosttest/tft_test/fixtures/*.json "$TFT"/
cp "$ROOT/tools/hosttest/tft_test/fixtures/TESTPANEL.json" "$TFT/CACHEPANEL.json"
cc -std=c11 -w -I"$CJSON" -c "$CJSON/cJSON.c" -o "$OUT/cJSON.o"

cc -std=c11 -Wall -Wextra -Werror \
   -D_POSIX_C_SOURCE=200809L \
   -DNC_TFT_PANEL_DIR="\"$TFT\"" \
   -DNC_TFT_CACHE_PATH="\"$CACHE_DIR/tft.ncst\"" \
   -I"$ROOT/tools/hosttest/tft_test/stubs" \
   -I"$ROOT/firmware/components/sw/tft" \
   -I"$ROOT/firmware/components/sw/tft/include" \
   -I"$CJSON" \
   "$ROOT/tools/hosttest/tft_test/main.c" \
   "$ROOT/tools/hosttest/tft_test/stubs/hals.c" \
   "$ROOT/firmware/components/sw/tft/tft.c" \
   "$ROOT/firmware/components/sw/tft/tft_cache.c" \
   "$ROOT/firmware/components/sw/tft/tft_panel.c" \
   "$ROOT/firmware/components/sw/tft/tft_ctrl_gpio.c" \
   "$OUT/cJSON.o" \
   -o "$OUT/tft_test"
"$OUT/tft_test"
