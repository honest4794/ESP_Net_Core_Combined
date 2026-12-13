# 軟件 SHA-256（nc_sha256.c）host 測試：OTA image 驗證靠佢，唔准錯。
#
# 唔需要板子、唔需要 IDF：
#   · FIPS 180-4 已知向量（空字串／abc／448-bit／1,000,000 個 'a'）
#   · 分段 update（1 byte、奇數 chunk）＝ one-shot
#   · 100 KB 隨機資料分段 vs one-shot
set -e
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
OUT="${TMPDIR:-/tmp}/sha256_test"
cc -std=c11 -O2 -Wall -Wextra -Werror \
   -I "$ROOT/firmware/components/action/ota_action/include" \
   "$ROOT/firmware/components/action/ota_action/nc_sha256.c" \
   "$ROOT/tools/hosttest/sha256_test/main.c" \
   -o "$OUT"
"$OUT"
