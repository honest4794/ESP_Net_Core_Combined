# 統一快取表（nc_cache）host 測試：唔需要板子、唔需要 IDF。
set -e
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
OUT="${TMPDIR:-/tmp}/cache_test"
cc -std=c11 -O2 -Wall -Wextra -Werror \
   -I "$ROOT/firmware/components/sys/cache_tbl/include" \
   "$ROOT/firmware/components/sys/cache_tbl/nc_cache_tbl.c" \
   "$ROOT/tools/hosttest/cache_test/main.c" \
   -o "$OUT"
"$OUT"
