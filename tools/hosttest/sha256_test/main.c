// sha256_test — 驗證 firmware/components/action/ota_action/nc_sha256.c（軟件 SHA-256）。
//
// OTA 的 image 驗證用佢，所以呢支測試係「唔准錯」：FIPS 180-4 已知向量、
// 分段 update（1 byte／奇數 chunk）要同 one-shot 一致、100 KB 隨機資料、
// 1,000,000 個 'a' 的長訊息（跨多個 block、覆蓋長度欄位）。
//
//   bash tools/hosttest/sha256_test/run.sh

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nc_sha256.h"

static int fails;

static void hex(const uint8_t d[32], char out[65])
{
    for (int i = 0; i < 32; i++) {
        snprintf(out + i * 2, 3, "%02x", d[i]);
    }
}

static void expect(const char *what, const uint8_t got[32], const char *want)
{
    char h[65];
    hex(got, h);
    if (strcmp(h, want) != 0) {
        printf("FAIL %s\n  got  %s\n  want %s\n", what, h, want);
        fails++;
    } else {
        printf("ok   %s\n", what);
    }
}

static void test_vectors(void)
{
    uint8_t d[32];

    nc_sha256("", 0, d);
    expect("empty", d, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    nc_sha256("abc", 3, d);
    expect("abc", d, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    const char *s = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    nc_sha256(s, strlen(s), d);
    expect("448-bit", d, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    // 1,000,000 個 'a'：長訊息＋長度欄位
    static uint8_t buf[1000000];
    memset(buf, 'a', sizeof(buf));
    nc_sha256(buf, sizeof(buf), d);
    expect("1M 'a'", d, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

static void test_streaming(void)
{
    // 1 byte 一次
    nc_sha256_t st;
    nc_sha256_init(&st);
    const char *s = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    for (size_t i = 0; i < strlen(s); i++) {
        nc_sha256_update(&st, s + i, 1);
    }
    uint8_t d[32];
    nc_sha256_final(&st, d);
    expect("stream 1B", d, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    // 100 KB 隨機資料，用奇數 chunk 分段 → 要等於 one-shot
    const size_t n = 100 * 1024;
    uint8_t *big = malloc(n);
    if (big == NULL) {
        printf("FAIL malloc\n");
        fails++;
        return;
    }
    uint32_t x = 12345;
    for (size_t i = 0; i < n; i++) {
        x = x * 1103515245u + 12345u;
        big[i] = (uint8_t)(x >> 16);
    }
    uint8_t one[32];
    nc_sha256(big, n, one);

    nc_sha256_init(&st);
    size_t off = 0, step = 3;
    while (off < n) {
        const size_t take = (off + step <= n) ? step : (n - off);
        nc_sha256_update(&st, big + off, take);
        off += take;
        step = step * 3 + 1;          // 3, 10, 31, 94, 283, …
    }
    uint8_t staged[32];
    nc_sha256_final(&st, staged);
    char a[65], b[65];
    hex(one, a);
    hex(staged, b);
    if (strcmp(a, b) != 0) {
        printf("FAIL stream 100KB\n  one-shot %s\n  staged   %s\n", a, b);
        fails++;
    } else {
        printf("ok   stream 100KB == one-shot\n");
    }
    free(big);
}

int main(void)
{
    test_vectors();
    test_streaming();
    if (fails != 0) {
        printf("—— %d 項失敗\n", fails);
        return 1;
    }
    printf("—— sha256_test 全部通過\n");
    return 0;
}
