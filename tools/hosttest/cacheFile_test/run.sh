#!/usr/bin/env bash
# nc_cache 檔案層（NCRED header／version／CRC／stale／atomic save）host 測試。
set -e
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
OUT="${TMPDIR:-/tmp}/cacheFile_test"
cc -std=c11 -O2 -Wall -Wextra -Werror \
   -D_POSIX_C_SOURCE=200809L -D_DARWIN_C_SOURCE \
   -I "$ROOT/tools/hosttest/hostshim" \
   -I "$ROOT/firmware/components/sys/nc_cache/include" \
   "$ROOT/firmware/components/sys/nc_cache/nc_cache.c" \
   "$ROOT/tools/hosttest/hostshim/mod_host.c" \
   "$ROOT/tools/hosttest/cacheFile_test/main.c" \
   -o "$OUT"
"$OUT"
