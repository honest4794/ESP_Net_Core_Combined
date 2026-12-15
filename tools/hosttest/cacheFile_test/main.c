// cacheFile_test — NCRED representation cache（sys/nc_cache）host test。
//
// 覆蓋（UI registry 用 nc_cache 存 /data/cache/ui_registry.ncst，key version=2）：
//   1. key version 2：save→load 要成功（唔可以硬 compare NC_CACHE_VERSION=1；
//      舊 bug 會令 UI registry 永遠 miss，而且每次開機都把有效 cache 當「header 壞」刪掉）
//   2. version／src_size 等 fingerprint 唔夾：allow_stale=false 回 INVALID_STATE
//      但**保留檔案**（唔算壞檔）；allow_stale=true 回 payload＋info.stale
//   3. key=NULL：用 NC_CACHE_VERSION；版本唔夾唔當壞檔（唔刪）
//   4. header magic／CRC 壞 → 刪檔＋INVALID_STATE
//   5. payload CRC 壞／長度唔夾／檔案太短 → 刪檔＋INVALID_STATE
//   6. 缺檔 → NOT_FOUND；save 失敗清 .tmp；第二次 save 留 .bak
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "nc_cache.h"

static int g_fail;

#define CHECK(cond, ...)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                         \
            printf(__VA_ARGS__);                                                \
            printf("\n");                                                       \
            g_fail++;                                                           \
        }                                                                       \
    } while (0)

static bool exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static void write_file(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        return;
    }
    if (n > 0) {
        (void)fwrite(data, 1, n, f);
    }
    (void)fclose(f);
}

static size_t read_file(const char *path, void *out, size_t cap)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return 0;
    }
    const size_t n = fread(out, 1, cap, f);
    (void)fclose(f);
    return n;
}

static void clean_files(const char *path)
{
    char tmp[256], bak[256];
    (void)snprintf(tmp, sizeof tmp, "%s.tmp", path);
    (void)snprintf(bak, sizeof bak, "%s.bak", path);
    (void)remove(path);
    (void)remove(tmp);
    (void)remove(bak);
}

static nc_cache_key_t key_v2(void)
{
    nc_cache_key_t k = {
        .version = 2,
        .codec = NC_CACHE_CODEC_NONE,
        .src_size = 0x12345678u,
        .src_mtime = 9u,
    };
    return k;
}

int main(void)
{
    char dir[] = "/tmp/nccachefile_test_XXXXXX";
    if (mkdtemp(dir) == NULL) {
        printf("cacheFile_test FAIL：mkdtemp\n");
        return 1;
    }
    char path[200], tmp[220], bak[220], bad[220];
    (void)snprintf(path, sizeof path, "%s/reg.ncr", dir);
    (void)snprintf(tmp, sizeof tmp, "%s.tmp", path);
    (void)snprintf(bak, sizeof bak, "%s.bak", path);
    (void)snprintf(bad, sizeof bad, "%s/no/such/reg.ncr", dir);

    const uint8_t payload[] = {0x02, 0x00, 0x03, 0x00, 'a', 'b', 'c', 0x00, 0x7F, 0xFF};
    const nc_cache_key_t k2 = key_v2();
    uint8_t *got = NULL;
    size_t len = 0;
    nc_cache_info_t info;

    printf("[1] key version 2：save→load 要成功（UI registry 嘅版本）\n");
    memset(&info, 0, sizeof info);
    CHECK(nc_cache_save(path, &k2, payload, sizeof payload) == ESP_OK, "save 失敗");
    CHECK(exists(path), "save 之後應該有檔");
    CHECK(!exists(tmp), "save 之後唔應該留 .tmp");
    uint8_t raw[128];
    const size_t rn = read_file(path, raw, sizeof raw);
    CHECK(rn == NC_CACHE_HDR_BYTES + sizeof payload, "檔案大小 %zu", rn);
    CHECK(raw[8] == 2 && raw[9] == 0, "header version 應該係 2（實際 %u）", (unsigned)raw[8]);
    CHECK(nc_cache_load(path, &k2, false, &got, &len, &info) == ESP_OK, "load 失敗");
    CHECK(got != NULL && len == sizeof payload, "payload len %zu", len);
    CHECK(got != NULL && memcmp(got, payload, sizeof payload) == 0, "payload 唔同");
    CHECK(info.version == 2, "info.version=%u", (unsigned)info.version);
    CHECK(info.codec == NC_CACHE_CODEC_NONE, "info.codec=%u", (unsigned)info.codec);
    CHECK(info.src_size == k2.src_size && info.src_mtime == k2.src_mtime, "fingerprint 欄位");
    CHECK(info.payload_len == sizeof payload, "info.payload_len=%u", (unsigned)info.payload_len);
    CHECK(!info.stale, "唔應該 stale");
    free(got);
    got = NULL;

    printf("[2] fingerprint 唔夾：allow_stale=false 保留檔案；true 回 stale payload\n");
    nc_cache_key_t k1 = k2;
    k1.version = 1;
    len = 0;
    CHECK(nc_cache_load(path, &k1, false, &got, &len, &info) == ESP_ERR_INVALID_STATE,
          "version 唔夾要 INVALID_STATE");
    CHECK(got == NULL && len == 0, "唔應該回 payload");
    CHECK(exists(path), "version 唔夾 ≠ 壞檔：要保留檔案");
    memset(&info, 0, sizeof info);
    CHECK(nc_cache_load(path, &k1, true, &got, &len, &info) == ESP_OK, "allow_stale 要成功");
    CHECK(got != NULL && len == sizeof payload && memcmp(got, payload, len) == 0, "stale payload");
    CHECK(info.stale, "info.stale 要 true");
    CHECK(info.version == 2, "info.version 要 header 嘅 2");
    free(got);
    got = NULL;
    nc_cache_key_t k2_size = k2;
    k2_size.src_size++;
    len = 0;
    CHECK(nc_cache_load(path, &k2_size, false, &got, &len, &info) == ESP_ERR_INVALID_STATE,
          "src_size 唔夾要 INVALID_STATE");
    CHECK(exists(path), "fingerprint 唔夾要保留檔案");
    CHECK(nc_cache_load(path, &k2_size, true, &got, &len, &info) == ESP_OK && info.stale,
          "src_size 唔夾 allow_stale 要 stale");
    free(got);
    got = NULL;
    // 反方向：檔案 version 1、key version 2
    clean_files(path);
    nc_cache_key_t kf1 = k2;
    kf1.version = 1;
    CHECK(nc_cache_save(path, &kf1, payload, sizeof payload) == ESP_OK, "save v1 失敗");
    len = 0;
    CHECK(nc_cache_load(path, &k2, false, &got, &len, &info) == ESP_ERR_INVALID_STATE,
          "key v2 讀 v1 檔要 INVALID_STATE");
    CHECK(exists(path), "v1 檔唔可以當壞檔刪");
    clean_files(path);

    printf("[3] key=NULL：用 NC_CACHE_VERSION；版本唔夾保留檔案\n");
    const uint8_t p2[] = {0xAA, 0xBB, 0xCC};
    CHECK(nc_cache_save(path, NULL, p2, sizeof p2) == ESP_OK, "save key=NULL 失敗");
    const size_t rn2 = read_file(path, raw, sizeof raw);
    CHECK(rn2 == NC_CACHE_HDR_BYTES + sizeof p2, "key=NULL 檔大小 %zu", rn2);
    CHECK(raw[8] == (uint8_t)NC_CACHE_VERSION && raw[9] == 0,
          "key=NULL header version 應該係 NC_CACHE_VERSION（實際 %u）", (unsigned)raw[8]);
    memset(&info, 0, sizeof info);
    CHECK(nc_cache_load(path, NULL, false, &got, &len, &info) == ESP_OK, "key=NULL load 失敗");
    CHECK(got != NULL && len == sizeof p2 && memcmp(got, p2, len) == 0, "key=NULL payload");
    CHECK(info.version == NC_CACHE_VERSION, "info.version=%u", (unsigned)info.version);
    free(got);
    got = NULL;
    clean_files(path);
    CHECK(nc_cache_save(path, &k2, payload, sizeof payload) == ESP_OK, "save v2 失敗");
    len = 0;
    CHECK(nc_cache_load(path, NULL, false, &got, &len, &info) == ESP_ERR_INVALID_STATE,
          "key=NULL 讀 v2 檔要 INVALID_STATE");
    CHECK(got == NULL && exists(path), "版本唔夾（key=NULL）要保留檔案");
    clean_files(path);

    printf("[4] header 壞（magic／CRC）→ 刪檔＋INVALID_STATE\n");
    CHECK(nc_cache_save(path, &k2, payload, sizeof payload) == ESP_OK, "save 失敗");
    size_t bad_n = read_file(path, raw, sizeof raw);
    CHECK(bad_n == NC_CACHE_HDR_BYTES + sizeof payload, "讀檔大小 %zu", bad_n);
    raw[12] ^= 0x01;                         // src_size 改咗但 header CRC 冇更新
    write_file(path, raw, bad_n);
    len = 0;
    CHECK(nc_cache_load(path, &k2, false, &got, &len, &info) == ESP_ERR_INVALID_STATE,
          "header CRC 壞要 INVALID_STATE");
    CHECK(got == NULL && !exists(path), "header 壞要刪檔");
    CHECK(!exists(tmp), "唔應該留 .tmp");
    CHECK(nc_cache_save(path, &k2, payload, sizeof payload) == ESP_OK, "save 失敗");
    bad_n = read_file(path, raw, sizeof raw);
    raw[0] = 'X';                            // magic 壞
    write_file(path, raw, bad_n);
    len = 0;
    CHECK(nc_cache_load(path, &k2, false, &got, &len, &info) == ESP_ERR_INVALID_STATE,
          "magic 壞要 INVALID_STATE");
    CHECK(got == NULL && !exists(path), "magic 壞要刪檔");

    printf("[5] payload 壞／長度唔夾 → 刪檔＋INVALID_STATE\n");
    CHECK(nc_cache_save(path, &k2, payload, sizeof payload) == ESP_OK, "save 失敗");
    bad_n = read_file(path, raw, sizeof raw);
    raw[bad_n - 1] ^= 0x01;                  // payload 最後一個 byte 改咗
    write_file(path, raw, bad_n);
    len = 0;
    CHECK(nc_cache_load(path, &k2, false, &got, &len, &info) == ESP_ERR_INVALID_STATE,
          "payload CRC 壞要 INVALID_STATE");
    CHECK(got == NULL && !exists(path), "payload 壞要刪檔");
    CHECK(nc_cache_save(path, &k2, payload, sizeof payload) == ESP_OK, "save 失敗");
    bad_n = read_file(path, raw, sizeof raw);
    raw[bad_n++] = 0x00;                     // 檔案尾多一個 byte（payload_len 唔夾）
    write_file(path, raw, bad_n);
    len = 0;
    CHECK(nc_cache_load(path, &k2, false, &got, &len, &info) == ESP_ERR_INVALID_STATE,
          "payload 長度唔夾要 INVALID_STATE");
    CHECK(got == NULL && !exists(path), "長度唔夾要刪檔");

    printf("[6] 太短（刪）／過大（保留）／缺檔\n");
    write_file(path, "not-a-cache", 11);
    len = 0;
    CHECK(nc_cache_load(path, &k2, false, &got, &len, &info) == ESP_ERR_INVALID_STATE,
          "太短檔案要 INVALID_STATE");
    CHECK(got == NULL && !exists(path), "太短檔案要刪");
    // 大過 512 KB：唔讀但唔好當壞檔刪（可能係另一版本寫嘅大檔）
    const size_t big_n = 512u * 1024u + 1u;
    uint8_t *big = (uint8_t *)calloc(1, big_n);
    CHECK(big != NULL, "配置過大測試 buffer 失敗");
    if (big != NULL) {
        write_file(path, big, big_n);
        free(big);
        len = 0;
        CHECK(nc_cache_load(path, &k2, false, &got, &len, &info) == ESP_ERR_INVALID_STATE,
              "過大檔案要 INVALID_STATE");
        CHECK(got == NULL && exists(path), "過大檔案唔應該刪");
        (void)remove(path);
    }
    CHECK(nc_cache_load(path, &k2, false, &got, &len, &info) == ESP_ERR_NOT_FOUND,
          "缺檔要 NOT_FOUND");
    CHECK(got == NULL && len == 0, "缺檔唔應該回 payload");
    CHECK(nc_cache_drop(path) == ESP_OK, "drop 缺檔要 OK");
    CHECK(nc_cache_save(path, &k2, payload, sizeof payload) == ESP_OK, "save 失敗");
    CHECK(nc_cache_drop(path) == ESP_OK, "drop 失敗");
    CHECK(!exists(path), "drop 之後檔案要消失");

    printf("[7] 第二次 save 留 .bak；save 失敗清 .tmp\n");
    clean_files(path);
    const uint8_t a[] = {1, 2, 3};
    const uint8_t b[] = {4, 5, 6, 7};
    CHECK(nc_cache_save(path, &k2, a, sizeof a) == ESP_OK, "save A 失敗");
    CHECK(nc_cache_save(path, &k2, b, sizeof b) == ESP_OK, "save B 失敗");
    CHECK(exists(bak), "第二次 save 要留 .bak");
    uint8_t braw[128];
    const size_t bn = read_file(bak, braw, sizeof braw);
    CHECK(bn == NC_CACHE_HDR_BYTES + sizeof a, ".bak 大小 %zu", bn);
    len = 0;
    CHECK(nc_cache_load(path, &k2, false, &got, &len, &info) == ESP_OK && got != NULL,
          "load B 失敗");
    CHECK(len == sizeof b && got != NULL && memcmp(got, b, len) == 0, "主檔應該係 B");
    free(got);
    got = NULL;
    CHECK(nc_cache_save(bad, &k2, payload, sizeof payload) == ESP_FAIL, "路徑唔存在要 FAIL");
    char bad_tmp[256];
    (void)snprintf(bad_tmp, sizeof bad_tmp, "%s.tmp", bad);
    CHECK(!exists(bad_tmp), "save 失敗唔應該留 .tmp");

    clean_files(path);
    (void)rmdir(dir);

    if (g_fail == 0) {
        printf("cacheFile_test OK\n");
        return 0;
    }
    printf("cacheFile_test FAIL（%d 項）\n", g_fail);
    return 1;
}
