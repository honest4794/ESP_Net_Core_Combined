// tft_cache.c — TFT descriptor 快取：/data/tft/*.json → /data/cache/tft.ncst
//
// 設計（2026-12-17，用家定案：跟其他 cache 一樣走狀態管理員流程）：
//   · boot（nc_tft_install 開頭）owner 掃 /data/tft/*.json，同舊 cache merge 後打包；
//   · loader 只讀 cache（唔再直接讀 /data/tft/<ID>.json）；
//   · cache 記住全部見過嘅 profile：有 cache 之後任何 <ID>.json 刪咗都照 boot
//     （可以切換去已 cache 嘅另一型號）；來源改咗 → 自動 rebuild 該 entry；
//   · 來源存在但壞 → 丟該 entry（active 壞＝明示失敗，唔會靜靜用舊 cache）；
//   · 冇來源、冇有效 cache entry → panel 唔存在（明示）。
//
// 檔案（NCTFT ver 1，little-endian）：
//   0   magic[8]  "NCTFT\0\0\0"
//   8   ver u16 = 1
//   10  hdr_size u16 = 48
//   12  count u16            （≤ 32）
//   14  rsv u16 = 0
//   16  payload_len u32      （48 之後嘅 bytes）
//   20  payload_crc u32      （CRC32(payload)）
//   24..47 reserved（0）
//   payload = N × entry：
//     profile[24]（NUL-padded stem）
//     source_crc u32（CRC32(source JSON，CRLF→LF normalize 後））
//     json_len u32
//     json_crc u32（CRC32(JSON)）
//     json bytes（UTF-8，LF）
//
// 字典：NC_CACHE_KIND_TFT / payload "tft.ncst" / owner NC_CACHE_TBL_OWNER_TFT /
// flags PREDECLARED|DERIVED / payload_ver 1。寫 cache 成功先 note_file（NCMANIF SET）。
#include "tft_cache.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_log.h"
#include "nc_tft_panel.h"

#if defined(ESP_PLATFORM)
#include "nc_cache_dict.h"
#include "nc_cache_tbl.h"
#endif

static const char *TAG = "tft_cache";

#ifndef NC_TFT_PANEL_DIR
#define NC_TFT_PANEL_DIR "/data/tft"
#endif
#ifndef NC_TFT_CACHE_PATH
#define NC_TFT_CACHE_PATH "/data/cache/tft.ncst"
#endif

#define NCTFT_HDR_SIZE      48u
#define NCTFT_ENTRY_HDR     36u
#define NCTFT_MAX_ENTRIES   32u
#define NCTFT_PAYLOAD_MAX   (64u * 1024u)
#define NCTFT_PATH_MAX      320
#define NCTFT_LOGICAL       "/cache/tft.ncst"

static const uint8_t k_magic[8] = { 'N', 'C', 'T', 'F', 'T', 0, 0, 0 };

// ── 細工具 ───────────────────────────────────────────────────────────────
static uint16_t rd_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void wr_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

// 同 esp_rom_crc32_le／zlib.crc32 一樣（自己實作，host test 直接編）。
static uint32_t crc32_le(const uint8_t *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) {
            c = (c >> 1) ^ ((c & 1u) ? 0xEDB88320u : 0u);
        }
    }
    return c ^ 0xFFFFFFFFu;
}

// 1 = 讀到；0 = 唔存在；-1 = 太大／讀取錯。
static int read_file_limited(const char *path, size_t limit, char **out, size_t *len_out)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return 0;
    }
    char *buf = malloc(limit + 2);
    if (buf == NULL) {
        fclose(f);
        return -1;
    }
    const size_t n = fread(buf, 1, limit + 1, f);
    const int bad = ferror(f) || n > limit;
    fclose(f);
    if (bad) {
        free(buf);
        return -1;
    }
    buf[n] = '\0';
    *out = buf;
    *len_out = n;
    return 1;
}

bool nc_tft_profile_stem(const char *in, char *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < 2) {
        return false;
    }
    size_t n = strlen(in);
    if (n > 5) {
        const char *t = in + n - 5;
        if (t[0] == '.' && (t[1] == 'j' || t[1] == 'J') &&
            (t[2] == 's' || t[2] == 'S') && (t[3] == 'o' || t[3] == 'O') &&
            (t[4] == 'n' || t[4] == 'N')) {
            n -= 5;
        }
    }
    if (n == 0 || n >= cap || n >= NC_PANEL_ID_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        const char c = in[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) {
            return false;
        }
    }
    memcpy(out, in, n);
    out[n] = '\0';
    return true;
}

static bool json_parses(const char *json, size_t len)
{
    nc_panel_t *p = (nc_panel_t *)malloc(sizeof(*p));
    if (p == NULL) {
        return false;
    }
    char err[96] = {0};
    const bool ok = nc_panel_parse(json, len, p, err, sizeof err);
    if (!ok) {
        ESP_LOGW(TAG, "descriptor 解析失敗：%s", err);
    }
    free(p);
    return ok;
}

// ── in-memory entry set ───────────────────────────────────────────────────
typedef struct {
    char     profile[NC_PANEL_ID_MAX];
    uint32_t source_crc;
    uint32_t json_len;
    uint32_t json_crc;
    char    *json;
} nctft_ent_t;

typedef struct {
    nctft_ent_t e[NCTFT_MAX_ENTRIES];
    size_t      n;
} nctft_set_t;

static size_t set_find(const nctft_set_t *s, const char *profile)
{
    for (size_t i = 0; i < s->n; i++) {
        if (strcmp(s->e[i].profile, profile) == 0) {
            return i;
        }
    }
    return (size_t)-1;
}

static void set_clear(nctft_set_t *s)
{
    for (size_t i = 0; i < s->n; i++) {
        free(s->e[i].json);
    }
    memset(s, 0, sizeof(*s));
}

static void set_remove(nctft_set_t *s, const char *profile)
{
    const size_t i = set_find(s, profile);
    if (i == (size_t)-1) {
        return;
    }
    free(s->e[i].json);
    s->e[i] = s->e[s->n - 1];
    memset(&s->e[s->n - 1], 0, sizeof(s->e[0]));
    s->n--;
}

// 取得 json 擁有權（success 或 fail 都會 free 咗 json）。
static bool set_put(nctft_set_t *s, const char *profile, uint32_t source_crc,
                    uint32_t json_len, uint32_t json_crc, char *json)
{
    const size_t i = set_find(s, profile);
    if (i != (size_t)-1) {
        free(s->e[i].json);
        s->e[i].json = json;
        s->e[i].source_crc = source_crc;
        s->e[i].json_len = json_len;
        s->e[i].json_crc = json_crc;
        return true;
    }
    if (s->n >= NCTFT_MAX_ENTRIES) {
        ESP_LOGW(TAG, "cache entry 已滿（%u）→ 略過 %s", (unsigned)NCTFT_MAX_ENTRIES, profile);
        free(json);
        return false;
    }
    nctft_ent_t *e = &s->e[s->n++];
    memset(e, 0, sizeof(*e));
    snprintf(e->profile, sizeof(e->profile), "%s", profile);
    e->source_crc = source_crc;
    e->json_len = json_len;
    e->json_crc = json_crc;
    e->json = json;
    return true;
}

static int set_cmp(const void *a, const void *b)
{
    return strcmp(((const nctft_ent_t *)a)->profile, ((const nctft_ent_t *)b)->profile);
}

// ── cache 檔 parse／寫 ────────────────────────────────────────────────────
// 讀 /data/cache/tft.ncst 入 set（全部 entry 都要 header CRC／JSON CRC／parse 過）。
// old_raw 會保留原始 bytes（用嚟比較係唔係一樣，唔使每次開機重寫 FAT）。
static bool load_cache_set(nctft_set_t *s, char **raw_out, size_t *raw_len_out)
{
    char *raw = NULL;
    size_t n = 0;
    if (read_file_limited(NC_TFT_CACHE_PATH, NCTFT_HDR_SIZE + NCTFT_PAYLOAD_MAX,
                          &raw, &n) != 1) {
        return false;
    }
    bool ok = false;
    if (n < NCTFT_HDR_SIZE || memcmp(raw, k_magic, 8) != 0 ||
        rd_u16((const uint8_t *)raw + 8) != 1u ||
        rd_u16((const uint8_t *)raw + 10) != (uint16_t)NCTFT_HDR_SIZE) {
        goto out;
    }
    const uint16_t count = rd_u16((const uint8_t *)raw + 12);
    const uint32_t payload_len = rd_u32((const uint8_t *)raw + 16);
    const uint32_t payload_crc = rd_u32((const uint8_t *)raw + 20);
    if (count > NCTFT_MAX_ENTRIES || payload_len > NCTFT_PAYLOAD_MAX ||
        (size_t)payload_len != n - NCTFT_HDR_SIZE ||
        crc32_le((const uint8_t *)raw + NCTFT_HDR_SIZE, payload_len) != payload_crc) {
        goto out;
    }
    size_t off = NCTFT_HDR_SIZE;
    for (uint16_t i = 0; i < count; i++) {
        if (off + NCTFT_ENTRY_HDR > n) {
            goto out;
        }
        const char *pf = raw + off;
        if (memchr(pf, '\0', NC_PANEL_ID_MAX) == NULL) {
            goto out;
        }
        char stem[NC_PANEL_ID_MAX];
        if (!nc_tft_profile_stem(pf, stem, sizeof stem) || strcmp(stem, pf) != 0 ||
            set_find(s, stem) != (size_t)-1) {
            goto out;
        }
        const uint32_t src_crc = rd_u32((const uint8_t *)pf + 24);
        const uint32_t jl = rd_u32((const uint8_t *)pf + 28);
        const uint32_t jc = rd_u32((const uint8_t *)pf + 32);
        if (jl == 0 || jl > NC_PANEL_JSON_MAX || off + NCTFT_ENTRY_HDR + jl > n ||
            crc32_le((const uint8_t *)pf + NCTFT_ENTRY_HDR, jl) != jc) {
            goto out;
        }
        char *j = malloc(jl + 1);
        if (j == NULL) {
            goto out;
        }
        memcpy(j, pf + NCTFT_ENTRY_HDR, jl);
        j[jl] = '\0';
        if (!json_parses(j, jl) || !set_put(s, stem, src_crc, jl, jc, j)) {
            free(j);
            goto out;
        }
        off += NCTFT_ENTRY_HDR + jl;
    }
    if (off != n) {
        goto out;
    }
    *raw_out = raw;
    *raw_len_out = n;
    raw = NULL;       // ownership 交返 caller
    ok = true;
out:
    if (!ok) {
        set_clear(s);
    }
    free(raw);
    return ok;
}

static bool build_cache_bytes(const nctft_set_t *s, char **out, size_t *out_len)
{
    size_t payload = 0;
    for (size_t i = 0; i < s->n; i++) {
        payload += NCTFT_ENTRY_HDR + s->e[i].json_len;
    }
    if (payload > NCTFT_PAYLOAD_MAX) {
        ESP_LOGE(TAG, "cache payload %u B > 上限 %u B", (unsigned)payload,
                 (unsigned)NCTFT_PAYLOAD_MAX);
        return false;
    }
    const size_t total = NCTFT_HDR_SIZE + payload;
    char *b = malloc(total);
    if (b == NULL) {
        return false;
    }
    memset(b, 0, total);
    memcpy(b, k_magic, 8);
    wr_u16((uint8_t *)b + 8, 1u);
    wr_u16((uint8_t *)b + 10, (uint16_t)NCTFT_HDR_SIZE);
    wr_u16((uint8_t *)b + 12, (uint16_t)s->n);
    wr_u32((uint8_t *)b + 16, (uint32_t)payload);
    size_t off = NCTFT_HDR_SIZE;
    for (size_t i = 0; i < s->n; i++) {
        const nctft_ent_t *e = &s->e[i];
        memcpy(b + off, e->profile, strlen(e->profile));
        wr_u32((uint8_t *)b + off + 24, e->source_crc);
        wr_u32((uint8_t *)b + off + 28, e->json_len);
        wr_u32((uint8_t *)b + off + 32, e->json_crc);
        memcpy(b + off + NCTFT_ENTRY_HDR, e->json, e->json_len);
        off += NCTFT_ENTRY_HDR + e->json_len;
    }
    wr_u32((uint8_t *)b + 20, crc32_le((const uint8_t *)b + NCTFT_HDR_SIZE, payload));
    *out = b;
    *out_len = total;
    return true;
}

static bool write_cache_atomic(const char *buf, size_t len)
{
    char tmp[NCTFT_PATH_MAX];
    char bak[NCTFT_PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s.tmp", NC_TFT_CACHE_PATH);
    snprintf(bak, sizeof bak, "%s.bak", NC_TFT_CACHE_PATH);

    // cache 目錄理論上已由 cache dict init 建好；host test 由 run.sh 建。呢度再保證一次。
    char dir[NCTFT_PATH_MAX];
    snprintf(dir, sizeof dir, "%s", NC_TFT_CACHE_PATH);
    char *slash = strrchr(dir, '/');
    if (slash != NULL) {
        *slash = '\0';
        if (dir[0] != '\0') {
            (void)mkdir(dir, 0777);
        }
    }

    FILE *f = fopen(tmp, "wb");
    if (f == NULL) {
        ESP_LOGW(TAG, "cache 寫入開檔失敗（%s，errno=%d）", tmp, errno);
        return false;
    }
    const size_t put = fwrite(buf, 1, len, f);
    const int close_err = fclose(f);
    if (put != len || close_err != 0) {
        ESP_LOGW(TAG, "cache 寫入唔完整（%u/%u B）", (unsigned)put, (unsigned)len);
        (void)remove(tmp);
        return false;
    }
    // 舊 cache 留一份 .bak（last-known-good），然後 tmp → 正式名。
    (void)remove(bak);
    (void)rename(NC_TFT_CACHE_PATH, bak);
    if (rename(tmp, NC_TFT_CACHE_PATH) != 0) {
        ESP_LOGW(TAG, "cache rename 失敗（errno=%d）", errno);
        (void)remove(tmp);
        return false;
    }
    return true;
}

#if defined(ESP_PLATFORM)
static void cache_dict_touch_state(uint32_t source_crc, nc_cache_tbl_state_t state)
{
    (void)nc_cache_dict_touch(NC_CACHE_KIND_TFT, 0, source_crc, 1u, state, 0);
}

static void cache_note_written(uint32_t source_crc)
{
    (void)nc_cache_tbl_note_file(NCTFT_LOGICAL);
    cache_dict_touch_state(source_crc, NC_CACHE_TBL_VALID);
}

static void cache_note_invalid(void)
{
    (void)nc_cache_tbl_forget_file(NCTFT_LOGICAL);
    (void)nc_cache_dict_mark_stale(NC_CACHE_KIND_TFT, 0);
}

static void cache_note_stale(uint32_t source_crc)
{
    (void)nc_cache_tbl_note_file(NCTFT_LOGICAL);
    cache_dict_touch_state(source_crc, NC_CACHE_TBL_STALE);
}
#else
#ifndef NC_CACHE_TBL_VALID
#define NC_CACHE_TBL_VALID 1
#endif
#ifndef NC_CACHE_TBL_STALE
#define NC_CACHE_TBL_STALE 2
#endif
static void cache_dict_touch_state(uint32_t source_crc, int state)
{
    (void)source_crc;
    (void)state;
}
static void cache_note_written(uint32_t source_crc) { (void)source_crc; }
static void cache_note_invalid(void)                { }
static void cache_note_stale(uint32_t source_crc)   { (void)source_crc; }
#endif

// ── 掃 /data/tft/*.json：valid 就 update／add entry，壞就 drop entry ──────
static void scan_sources(nctft_set_t *set, const char *active, bool *active_bad)
{
    *active_bad = false;
    DIR *d = opendir(NC_TFT_PANEL_DIR);
    if (d == NULL) {
        return;       // 目錄唔存在＝冇來源；舊 cache entries 照留
    }
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        char stem[NC_PANEL_ID_MAX];
        if (!nc_tft_profile_stem(de->d_name, stem, sizeof stem)) {
            continue;
        }
        char path[NCTFT_PATH_MAX];
        snprintf(path, sizeof path, NC_TFT_PANEL_DIR "/%s", de->d_name);

        char *json = NULL;
        size_t len = 0;
        int r = read_file_limited(path, NC_PANEL_JSON_MAX, &json, &len);
        if (r == 1) {
            // CRLF→LF normalize（同 cache 內容／CRC 對齊）。
            size_t w = 0;
            for (size_t i = 0; i < len; i++) {
                if (json[i] != '\r') {
                    json[w++] = json[i];
                }
            }
            json[w] = '\0';
            len = w;
            if (len == 0) {
                r = -1;
            }
        }
        if (r != 1) {
            ESP_LOGW(TAG, "來源 %s %s → 丟 cache entry", path,
                     (r == 0) ? "唔見咗" : "太大／讀唔到／空");
            free(json);
            set_remove(set, stem);
            if (strcmp(stem, active) == 0) {
                *active_bad = true;
            }
            continue;
        }
        if (!json_parses(json, len)) {
            ESP_LOGW(TAG, "來源 %s 壞 → 丟 cache entry", path);
            free(json);
            set_remove(set, stem);
            if (strcmp(stem, active) == 0) {
                *active_bad = true;
            }
            continue;
        }
        const uint32_t crc = crc32_le((const uint8_t *)json, len);
        (void)set_put(set, stem, crc, (uint32_t)len, crc, json);
    }
    closedir(d);
}

// ── boot 打包：來源 JSON → cache（多 profile）──────────────────────────────
esp_err_t nc_tft_cache_boot(const char *profile)
{
    char stem[NC_PANEL_ID_MAX];
    if (!nc_tft_profile_stem(profile, stem, sizeof stem)) {
        return ESP_ERR_INVALID_ARG;
    }

    nctft_set_t set;
    memset(&set, 0, sizeof(set));
    char *old_raw = NULL;
    size_t old_len = 0;
    const bool old_ok = load_cache_set(&set, &old_raw, &old_len);

    bool active_bad = false;
    scan_sources(&set, stem, &active_bad);
    qsort(set.e, set.n, sizeof(set.e[0]), set_cmp);

    const size_t ai = set_find(&set, stem);
    const bool active_present = (ai != (size_t)-1);
    const uint32_t active_src = active_present ? set.e[ai].source_crc : 0u;

    char *new_raw = NULL;
    size_t new_len = 0;
    if (set.n > 0 && !build_cache_bytes(&set, &new_raw, &new_len)) {
        set_clear(&set);
        free(old_raw);
        return ESP_ERR_NO_MEM;
    }
    const bool same = old_ok && new_raw != NULL &&
                      old_len == new_len && memcmp(old_raw, new_raw, new_len) == 0;

    bool wrote = false;
    bool write_failed = false;
    if (new_raw != NULL && !same) {
        wrote = write_cache_atomic(new_raw, new_len);
        if (!wrote) {
            write_failed = true;
            (void)remove(NC_TFT_CACHE_PATH);
            cache_note_invalid();
        }
    }

    esp_err_t ret;
    if (write_failed) {
        ESP_LOGE(TAG, "cache 寫入失敗 → 明示失敗（唔用舊 cache 蓋新來源）");
        ret = ESP_FAIL;
        goto done;
    }
    if (active_bad) {
        if (new_raw == NULL) {
            (void)remove(NC_TFT_CACHE_PATH);
            cache_note_invalid();
        } else {
            cache_note_stale(0);
        }
        ESP_LOGE(TAG, "panel %s 來源壞 → 清該 entry、明示失敗", stem);
        ret = ESP_ERR_INVALID_ARG;
        goto done;
    }
    if (!active_present) {
        if (new_raw == NULL) {
            (void)remove(NC_TFT_CACHE_PATH);
            cache_note_invalid();
        } else {
            if (wrote) {
                cache_note_stale(0);
            } else {
                cache_dict_touch_state(0, NC_CACHE_TBL_STALE);
            }
        }
        ESP_LOGE(TAG, "panel %s：來源同 cache 都冇", stem);
        ret = ESP_ERR_NOT_FOUND;
        goto done;
    }
    if (new_raw == NULL) {
        cache_dict_touch_state(0, NC_CACHE_TBL_STALE);
        ESP_LOGE(TAG, "panel %s：cache build 冇 bytes", stem);
        ret = ESP_FAIL;
        goto done;
    }
    if (wrote) {
        cache_note_written(active_src);
        ESP_LOGI(TAG, "cache rebuilt：/data/cache/tft.ncst（%u profiles，%u B；active=%s）",
                 (unsigned)set.n, (unsigned)new_len, stem);
    } else {
        cache_dict_touch_state(active_src, NC_CACHE_TBL_VALID);
        ESP_LOGI(TAG, "cache hit：/data/cache/tft.ncst（%u profiles，%u B；active=%s）",
                 (unsigned)set.n, (unsigned)new_len, stem);
    }
    ret = ESP_OK;

done:
    set_clear(&set);
    free(old_raw);
    free(new_raw);
    return ret;
}

// ── loader：只讀 cache ────────────────────────────────────────────────────
bool nc_tft_cache_load(const char *profile, char *buf, size_t cap, size_t *len_out)
{
    char stem[NC_PANEL_ID_MAX];
    if (buf == NULL || cap == 0 || !nc_tft_profile_stem(profile, stem, sizeof stem)) {
        return false;
    }
    nctft_set_t set;
    memset(&set, 0, sizeof(set));
    char *raw = NULL;
    size_t raw_len = 0;
    if (!load_cache_set(&set, &raw, &raw_len)) {
        return false;
    }
    bool ok = false;
    const size_t i = set_find(&set, stem);
    if (i != (size_t)-1 && set.e[i].json_len + 1 <= cap) {
        memcpy(buf, set.e[i].json, set.e[i].json_len + 1);
        if (len_out != NULL) {
            *len_out = set.e[i].json_len;
        }
        ok = true;
    }
    set_clear(&set);
    free(raw);
    return ok;
}
