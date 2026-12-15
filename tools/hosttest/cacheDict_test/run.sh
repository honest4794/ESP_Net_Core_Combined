#!/usr/bin/env bash
# cacheDict_test — NCDICT（統一 cache key 字典）host 測試：唔需要板子／IDF。
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
OUT="${TMPDIR:-/tmp}/cacheDict_test"
cc -std=c11 -O2 -Wall -Wextra -Werror \
   -D_POSIX_C_SOURCE=200809L -D_DARWIN_C_SOURCE \
   -I "$ROOT/tools/hosttest/hostshim" \
   -I "$ROOT/firmware/components/sys/cache_tbl/include" \
   "$ROOT/firmware/components/sys/cache_tbl/nc_cache_tbl.c" \
   "$ROOT/firmware/components/sys/cache_tbl/nc_cache_dict.c" \
   "$ROOT/tools/hosttest/hostshim/mod_host.c" \
   "$ROOT/tools/hosttest/cacheDict_test/main.c" \
   -o "$OUT"
"$OUT"
