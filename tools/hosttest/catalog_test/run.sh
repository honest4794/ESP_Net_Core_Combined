#!/usr/bin/env bash
# catalog_test — effects.json 的 "catalog" 目錄（生成／併入／寫檔）host 測試。
set -euo pipefail
cd "$(dirname "$0")/../../.."

CC=${CC:-cc}
PXF=firmware/components/sw/pixel
T=tools/hosttest/catalog_test
OUT="$T/build"
SHIM=tools/hosttest/pxLayer_test/include
mkdir -p "$OUT"

"$CC" -std=c17 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -O1 \
    -I"firmware/components/sys/cache/include" \
    -I"$PXF/include" -I"$SHIM" \
    "$PXF/asset/nc_px_json.c" \
    "$PXF/asset/nc_px_asset.c" \
    "$PXF/asset/nc_px_name_dict.c" \
    "$PXF/asset/nc_px_catalog.c" \
    "$PXF/asset/nc_px_registry.c" \
    "$T/catalog_test.c" "firmware/components/sys/cache/nc_cache_tbl.c" \
    "firmware/components/sys/cache/nc_cache.c" -o "$OUT/catalog_test"
"$OUT/catalog_test"
