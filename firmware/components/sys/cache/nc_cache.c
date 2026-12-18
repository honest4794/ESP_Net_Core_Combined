#include "nc_cache.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_log.h"

static const char *TAG = "nc_cache";

static const uint8_t k_magic[8] = {'N', 'C', 'R', 'E', 'D', 0, 0, 0};

static uint32_t crc32_of(const void *data, size_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return ~crc;
}

static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

typedef enum {
    RD_OK = 0,
    RD_NOT_FOUND,       // 檔案唔存在／開唔到（唔係壞檔，唔好刪）
    RD_TOO_BIG,         // 檔案大過上限：唔讀，但唔當壞檔刪（可能係另一版本寫大檔）
    RD_BAD,             // 檔案在但太短／讀唔齊（壞檔 → 刪）
} read_res_t;

static read_res_t read_all(const char *path, uint8_t **out, size_t *len)
{
    struct stat st;
    if (stat(path, &st) != 0) {
        return RD_NOT_FOUND;
    }
    if (st.st_size < (long)NC_CACHE_HDR_BYTES) {
        return RD_BAD;
    }
    if (st.st_size > 512 * 1024) {
        return RD_TOO_BIG;
    }
    const size_t n = (size_t)st.st_size;
    uint8_t *buf = (uint8_t *)malloc(n);
    if (buf == NULL) {
        return RD_NOT_FOUND;        // 記憶體不足唔係檔壞：唔好刪
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        free(buf);
        return RD_NOT_FOUND;
    }
    const size_t got = fread(buf, 1, n, f);
    fclose(f);
    if (got != n) {
        free(buf);
        return RD_BAD;
    }
    *out = buf;
    *len = n;
    return RD_OK;
}

esp_err_t nc_cache_load(const char *path, const nc_cache_key_t *key,
                        bool allow_stale, uint8_t **payload, size_t *len,
                        nc_cache_info_t *info)
{
    if (path == NULL || payload == NULL || len == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *payload = NULL;
    *len = 0;
    uint8_t *buf = NULL;
    size_t n = 0;
    const read_res_t rr = read_all(path, &buf, &n);
    if (rr == RD_NOT_FOUND) {
        return ESP_ERR_NOT_FOUND;
    }
    if (rr == RD_BAD) {
        ESP_LOGW(TAG, "%s：太短／讀唔齊 → 刪", path);
        (void)unlink(path);
        return ESP_ERR_INVALID_STATE;
    }
    if (rr == RD_TOO_BIG) {
        ESP_LOGW(TAG, "%s：檔案大過 512 KB → 不讀（保留）", path);
        return ESP_ERR_INVALID_STATE;
    }
    // 版本語義：key!=NULL 時 version 係 key 一部分（用 key->version 比對），
    // 唔可以硬 compare NC_CACHE_VERSION —— 否則 UI registry（ver 2）永遠 miss，
    // 而且每次開機都會被當成「header 壞」刪檔。key==NULL 才用預設版本。
    const uint16_t ver = rd16(buf + 8);
    if (memcmp(buf, k_magic, sizeof(k_magic)) != 0 ||
        rd32(buf + 28) != crc32_of(buf, 28)) {
        ESP_LOGW(TAG, "%s：header／CRC 壞 → 刪", path);
        free(buf);
        (void)unlink(path);
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t codec = buf[10];
    const uint32_t ssize = rd32(buf + 12);
    const uint32_t smtime = rd32(buf + 16);
    const uint32_t plen = rd32(buf + 20);
    const uint32_t pcrc = rd32(buf + 24);
    if (plen != n - NC_CACHE_HDR_BYTES ||
        crc32_of(buf + NC_CACHE_HDR_BYTES, plen) != pcrc) {
        ESP_LOGW(TAG, "%s：payload CRC 壞 → 刪", path);
        free(buf);
        (void)unlink(path);
        return ESP_ERR_INVALID_STATE;
    }
    bool stale = false;
    if (key != NULL) {
        if (key->version != ver || key->codec != codec ||
            key->src_size != ssize || key->src_mtime != smtime) {
            if (!allow_stale) {
                free(buf);          // key 唔夾 ≠ 壞檔：保留檔案，等 caller rebuild 覆寫
                return ESP_ERR_INVALID_STATE;
            }
            stale = true;
        }
    } else if (ver != NC_CACHE_VERSION) {
        // key=NULL：冇 fingerprint 可比，只接受預設版本；版本唔夾唔算壞檔（唔刪）。
        ESP_LOGW(TAG, "%s：version %u != %u（key=NULL）→ 不用（保留檔案）",
                 path, (unsigned)ver, (unsigned)NC_CACHE_VERSION);
        free(buf);
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t *p = (uint8_t *)malloc(plen > 0 ? plen : 1);
    if (p == NULL) {
        free(buf);
        return ESP_ERR_NO_MEM;
    }
    memcpy(p, buf + NC_CACHE_HDR_BYTES, plen);
    free(buf);
    *payload = p;
    *len = plen;
    if (info != NULL) {
        info->version = ver;
        info->codec = codec;
        info->src_size = ssize;
        info->src_mtime = smtime;
        info->payload_len = plen;
        info->stale = stale;
    }
    return ESP_OK;
}

esp_err_t nc_cache_save(const char *path, const nc_cache_key_t *key,
                        const void *payload, size_t len)
{
    if (path == NULL || (payload == NULL && len > 0)) {
        return ESP_ERR_INVALID_ARG;
    }
    const size_t total = NC_CACHE_HDR_BYTES + len;
    uint8_t *buf = (uint8_t *)malloc(total);
    if (buf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    memcpy(buf, k_magic, sizeof(k_magic));
    wr16(buf + 8, key ? key->version : NC_CACHE_VERSION);
    buf[10] = key ? key->codec : NC_CACHE_CODEC_NONE;
    buf[11] = 0;
    wr32(buf + 12, key ? key->src_size : 0);
    wr32(buf + 16, key ? key->src_mtime : 0);
    wr32(buf + 20, (uint32_t)len);
    wr32(buf + 24, crc32_of(payload, len));
    wr32(buf + 28, crc32_of(buf, 28));
    if (len > 0) {
        memcpy(buf + NC_CACHE_HDR_BYTES, payload, len);
    }
    char tmp[192], bak[192];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    snprintf(bak, sizeof(bak), "%s.bak", path);
    FILE *f = fopen(tmp, "wb");
    if (f == NULL) {
        free(buf);
        return ESP_FAIL;
    }
    // 分開做：之前用 && 串住，fwrite 一失敗就會 short-circuit 跳過 fclose（漏 fd）。
    bool ok = (fwrite(buf, 1, total, f) == total);
    if (fflush(f) != 0) {
        ok = false;
    }
    if (fsync(fileno(f)) != 0) {
        ok = false;
    }
    if (fclose(f) != 0) {
        ok = false;
    }
    free(buf);
    if (!ok) {
        (void)unlink(tmp);
        return ESP_FAIL;
    }
    // 舊檔 → .bak（last-known-good）。成功時保留 .bak，同以前一樣。
    (void)unlink(bak);
    const bool had_old = (rename(path, bak) == 0);
    if (rename(tmp, path) != 0) {
        // 某些 VFS（FAT）rename 唔覆蓋既有檔：清走舊檔再試一次。
        (void)unlink(path);
        if (rename(tmp, path) != 0) {
            (void)unlink(tmp);
            if (had_old) {
                (void)rename(bak, path);   // 還原舊檔，唔好連 last-known-good 都冇埋
            }
            return ESP_FAIL;
        }
    }
    return ESP_OK;
}

esp_err_t nc_cache_drop(const char *path)
{
    if (path == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    return (unlink(path) == 0 || errno == ENOENT) ? ESP_OK : ESP_FAIL;
}
