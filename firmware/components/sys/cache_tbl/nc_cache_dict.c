// nc_cache_dict.c — 統一 cache key 字典（NCDICT v1；Option A）。
//
// 設計目標：所有 cache 類型共用一個持久化 key 字典，key = (kind attribute, id)；
// payload 一律 ID-addressed `.ncst`（唔再用 content-key `.ncc`）。固定項 predeclare；
// 動態項由 owner 第一次 discover，之後 incremental 更新。字典唔保管 payload bytes，
// 只保管 key metadata／attributes／locator；build／validate／atomic write 由 owner 做。
#include "nc_cache_dict.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#else
#include "esp_log.h"
#endif

static const char *TAG = "cache_dict";

// 字典會被多個 task 呼叫（main／lvgl／decode／paint／sched）：所有 mutation＋save
// 用 recursive mutex 串行（save 內部會再被 touch／upsert 呼叫）。lookup 都鎖住，
// 但回傳 pointer 只保證「呼叫當刻」；owner 唔應該跨 mutation 持有 pointer。
#if defined(ESP_PLATFORM)
static SemaphoreHandle_t s_mtx;
#define DICT_LOCK()   do { if (s_mtx != NULL) { (void)xSemaphoreTakeRecursive(s_mtx, portMAX_DELAY); } } while (0)
#define DICT_UNLOCK() do { if (s_mtx != NULL) { (void)xSemaphoreGiveRecursive(s_mtx); } } while (0)
#else
#define DICT_LOCK()   do { } while (0)
#define DICT_UNLOCK() do { } while (0)
#endif

// ── 小工具：記憶體／時間／CRC／little-endian ──────────────────────────────
static void *dict_alloc(size_t n)
{
    if (n == 0) {
        return NULL;
    }
#if defined(ESP_PLATFORM)
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p != NULL) {
        return p;
    }
#endif
    return malloc(n);
}

static void dict_free(void *p)
{
    if (p == NULL) {
        return;
    }
#if defined(ESP_PLATFORM)
    heap_caps_free(p);
#else
    free(p);
#endif
}

static uint32_t now_ms(void)
{
#if defined(ESP_PLATFORM)
    return (uint32_t)(esp_timer_get_time() / 1000);
#else
    static uint32_t s_now;
    return ++s_now;
#endif
}

static uint32_t crc32_bytes(const uint8_t *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int b = 0; b < 8; b++) {
            c = (c >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(c & 1u)));
        }
    }
    return ~c;
}

static void wr_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

static void wr_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)(v >> 24);
}

static uint16_t rd_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

// ── fixed descriptors（開機預先設定，唔使 scan）───────────────────────────
typedef struct {
    nc_cache_kind_t      kind;
    nc_cache_tbl_owner_t owner;
    uint16_t             flags;
    const char          *payload;
    uint8_t              payload_ver;
} cache_dict_fixed_t;

static const cache_dict_fixed_t k_fixed[] = {
    { NC_CACHE_KIND_CFG, NC_CACHE_TBL_OWNER_BOOT,
      NC_CACHE_F_PREDECLARED | NC_CACHE_F_DERIVED,
      "cfg.ncst", 2 },
    { NC_CACHE_KIND_STATE, NC_CACHE_TBL_OWNER_STATE,
      NC_CACHE_F_PREDECLARED | NC_CACHE_F_DERIVED,
      "state.ncst", 2 },
    { NC_CACHE_KIND_STORE, NC_CACHE_TBL_OWNER_STATE,
      NC_CACHE_F_PREDECLARED | NC_CACHE_F_PINNED | NC_CACHE_F_AUTHORITATIVE,
      "store.ncst", 2 },
    { NC_CACHE_KIND_UI_REGISTRY, NC_CACHE_TBL_OWNER_LVGL,
      NC_CACHE_F_PREDECLARED | NC_CACHE_F_DERIVED,
      "ui_registry.ncst", 2 },
    { NC_CACHE_KIND_SCHEDULE, NC_CACHE_TBL_OWNER_SCHED,
      NC_CACHE_F_PREDECLARED | NC_CACHE_F_DERIVED,
      "schedule.ncst", 1 },
    { NC_CACHE_KIND_MODE_CATALOG, NC_CACHE_TBL_OWNER_MODE,
      NC_CACHE_F_PREDECLARED | NC_CACHE_F_DERIVED,
      "modes.ncst", 3 },
    { NC_CACHE_KIND_NAME_DICT, NC_CACHE_TBL_OWNER_PIXEL_PAINT,
      NC_CACHE_F_PREDECLARED | NC_CACHE_F_DERIVED,
      "names.ncst", 1 },
    { NC_CACHE_KIND_FILE_INDEX, NC_CACHE_TBL_OWNER_FILE_ACTION,
      NC_CACHE_F_PREDECLARED | NC_CACHE_F_DERIVED | NC_CACHE_F_INDEX,
      "manifest.ncst", 1 },
    { NC_CACHE_KIND_TFT, NC_CACHE_TBL_OWNER_TFT,
      NC_CACHE_F_PREDECLARED | NC_CACHE_F_DERIVED,
      "tft.ncst", 1 },
};

#define FIXED_N (sizeof(k_fixed) / sizeof(k_fixed[0]))

static const cache_dict_fixed_t *fixed_for(nc_cache_kind_t kind, uint32_t id)
{
    if (id != 0) {
        return NULL;
    }
    for (size_t i = 0; i < FIXED_N; i++) {
        if (k_fixed[i].kind == kind) {
            return &k_fixed[i];
        }
    }
    return NULL;
}

static const char *const k_kind_name[] = {
    "none", "cfg", "state", "store", "ui_registry", "schedule",
    "mode_catalog", "name_dict", "file_index", "layout", "mode", "tft",
};

const char *nc_cache_dict_kind_name(nc_cache_kind_t kind)
{
    return ((unsigned)kind < NC_CACHE_KIND_MAX) ? k_kind_name[kind] : "?";
}

const char *nc_cache_dict_owner_name(nc_cache_tbl_owner_t owner)
{
    return nc_cache_tbl_owner_name(owner);
}

const char *nc_cache_dict_state_name(nc_cache_tbl_state_t state)
{
    return nc_cache_tbl_state_name(state);
}

const char *nc_cache_dict_flag_name(uint16_t flag)
{
    switch (flag) {
    case NC_CACHE_F_PREDECLARED: return "predeclared";
    case NC_CACHE_F_PINNED: return "pinned";
    case NC_CACHE_F_DYNAMIC: return "dynamic";
    case NC_CACHE_F_EVICTABLE: return "evictable";
    case NC_CACHE_F_AUTHORITATIVE: return "authoritative";
    case NC_CACHE_F_INDEX: return "index";
    case NC_CACHE_F_DERIVED: return "derived";
    default: return "?";
    }
}

// ── RAM 狀態 ─────────────────────────────────────────────────────────────
static nc_cache_dict_entry_t *s_ent;
static uint32_t s_cap;
static uint32_t s_n;
static uint32_t s_generation;
static bool s_ready;
static char s_dir[96];
static char s_path[128];

static const uint8_t k_magic[8] = { 'N', 'C', 'D', 'I', 'C', 'T', 0, 0 };

static uint32_t find_index(nc_cache_kind_t kind, uint32_t id)
{
    for (uint32_t i = 0; i < s_n; i++) {
        if (s_ent[i].kind == kind && s_ent[i].id == id) {
            return i;
        }
    }
    return UINT32_MAX;
}

static bool payload_name_ok(const char *p)
{
    if (p == NULL) {
        return false;
    }
    if (p[0] == '\0') {
        return true;                      // MODE metadata entry：冇 payload
    }
    const size_t n = strlen(p);
    if (n >= NC_CACHE_DICT_PAYLOAD_MAX || p[0] == '/') {
        return false;
    }
    if (strchr(p, '/') != NULL || strchr(p, '\\') != NULL || strstr(p, "..") != NULL) {
        return false;
    }
    return true;
}

static bool kind_ok(nc_cache_kind_t kind)
{
    return kind > NC_CACHE_KIND_NONE && kind < NC_CACHE_KIND_MAX;
}

// 後面定義（legacy sweep 共用）；load／upsert 都要用嚟驗 kind→payload。
static bool is_canonical_layout_name(const char *fn);
static bool is_layout_like_name(const char *fn);

// 字典唔可以指向／刪除 fixed payload（包括 store.ncst 權威 DB）。正常 owner 唔會
// 寫出呢種 entry；呢層係 defense-in-depth：就算有人上傳畸形 keys.ncst，都唔會令
// cleanup／Web delete 誤刪 fixed 檔。
static bool protected_payload_name(const char *p)
{
    if (p == NULL || p[0] == '\0') {
        return false;
    }
    if (strcmp(p, NC_CACHE_DICT_FILE) == 0) {
        return true;
    }
    for (size_t i = 0; i < FIXED_N; i++) {
        if (strcmp(p, k_fixed[i].payload) == 0) {
            return true;
        }
    }
    return false;
}

// LAYOUT entry 嘅 payload 一定要對應自己嘅 id（canonical 4 位 hex；load 時亦接受
// 舊未補零十進位名 migration）。咁樣畸形 entry 唔可以指向另一個 mode 嘅 layout 檔。
static bool layout_payload_matches_id(const char *p, uint32_t id, bool strict)
{
    if (p == NULL || id > 0xFFFFu) {
        return false;
    }
    char canonical[NC_CACHE_DICT_PAYLOAD_MAX];
    const int n = snprintf(canonical, sizeof canonical, "layout_%04x.ncst", (unsigned)id);
    if (n > 0 && (size_t)n < sizeof canonical && strcmp(p, canonical) == 0) {
        return true;
    }
    if (strict) {
        return false;
    }
    char legacy[NC_CACHE_DICT_PAYLOAD_MAX];
    const int ln = snprintf(legacy, sizeof legacy, "layout_%u.ncst", (unsigned)id);
    return ln > 0 && (size_t)ln < sizeof legacy && strcmp(p, legacy) == 0;
}

// strict=true：owner upsert（LAYOUT 一定要 canonical `layout_<id:04x>.ncst`；
// MODE 一定冇 payload）；strict=false：load（接受舊未補零 `layout_<id>.ncst` migration）。
static bool entry_sane(const nc_cache_dict_entry_t *e, bool strict)
{
    if (e == NULL || !kind_ok(e->kind)) {
        return false;
    }
    if (!payload_name_ok(e->payload)) {
        return false;
    }
    if (e->kind == NC_CACHE_KIND_LAYOUT) {
        if (e->id > 0xFFFFu || protected_payload_name(e->payload)) {
            return false;
        }
        return layout_payload_matches_id(e->payload, e->id, strict);
    }
    if (e->kind == NC_CACHE_KIND_MODE) {
        return e->payload[0] == '\0';
    }
    // 其餘現時全部係 fixed kind；payload 只可以係已知 fixed 名（或空，等 merge_fixed 校正）。
    if (fixed_for(e->kind, e->id) == NULL) {
        return false;
    }
    if (e->payload[0] != '\0' && !protected_payload_name(e->payload)) {
        return false;
    }
    return true;
}

static bool join_path(char *out, size_t cap, const char *base, const char *name)
{
    if (out == NULL || base == NULL || name == NULL || cap == 0) {
        return false;
    }
    const int n = snprintf(out, cap, "%s/%s", base, name);
    return n > 0 && (size_t)n < cap;
}

static bool entry_payload_path(const nc_cache_dict_entry_t *e, char *out, size_t cap)
{
    if (e == NULL || e->payload[0] == '\0') {
        return false;
    }
    return join_path(out, cap, s_dir, e->payload);
}

static bool stat_payload(const nc_cache_dict_entry_t *e, uint32_t *size_out)
{
    if (size_out != NULL) {
        *size_out = 0;
    }
    if (e == NULL || e->payload[0] == '\0') {
        return false;
    }
    char full[160];
    if (!entry_payload_path(e, full, sizeof full)) {
        return false;
    }
    struct stat st;
    if (stat(full, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
        return false;
    }
    if (size_out != NULL) {
        *size_out = (uint32_t)st.st_size;
    }
    return true;
}

static void forget_payload(const nc_cache_dict_entry_t *e)
{
    if (e != NULL && e->payload[0] != '\0') {
        char logical[64];
        const int n = snprintf(logical, sizeof logical, "/cache/%s", e->payload);
        if (n > 0 && (size_t)n < sizeof logical) {
            nc_cache_tbl_forget_file(logical);
        }
    }
}

bool nc_cache_dict_default_payload(nc_cache_kind_t kind, uint32_t id, char *out, size_t cap)
{
    if (out == NULL || cap == 0) {
        return false;
    }
    const cache_dict_fixed_t *f = fixed_for(kind, id);
    if (f != NULL) {
        const int n = snprintf(out, cap, "%s", f->payload);
        return n > 0 && (size_t)n < cap;
    }
    if (kind == NC_CACHE_KIND_LAYOUT) {
        if (id > 0xFFFFu) {
            return false;
        }
        const int n = snprintf(out, cap, "layout_%04x.ncst", (unsigned)id);
        return n > 0 && (size_t)n < cap;
    }
    if (kind == NC_CACHE_KIND_MODE) {
        out[0] = '\0';
        return true;
    }
    return false;
}

bool nc_cache_dict_payload_path(nc_cache_kind_t kind, uint32_t id, char *out, size_t cap)
{
    DICT_LOCK();
    bool ok = false;
    if (out == NULL || cap == 0 || !s_ready) {
        goto out;
    }
    const uint32_t idx = find_index(kind, id);
    if (idx != UINT32_MAX) {
        ok = entry_payload_path(&s_ent[idx], out, cap);
        goto out;
    }
    char name[NC_CACHE_DICT_PAYLOAD_MAX];
    if (!nc_cache_dict_default_payload(kind, id, name, sizeof name) || name[0] == '\0') {
        goto out;
    }
    ok = join_path(out, cap, s_dir, name);
out:
    DICT_UNLOCK();
    return ok;
}

// ── 載入／保存 ───────────────────────────────────────────────────────────
static bool ensure_alloc(void)
{
    if (s_ent != NULL) {
        return true;
    }
    s_cap = NC_CACHE_DICT_MAX_ENTRIES;
    s_ent = (nc_cache_dict_entry_t *)dict_alloc((size_t)s_cap * sizeof(*s_ent));
    if (s_ent == NULL) {
        s_cap = 128;                      // 冇 PSRAM 嘅細板：退 internal 細表，明示 log
        s_ent = (nc_cache_dict_entry_t *)dict_alloc((size_t)s_cap * sizeof(*s_ent));
        if (s_ent != NULL) {
            ESP_LOGW(TAG, "dictionary 用 internal fallback（%u entries）", (unsigned)s_cap);
        }
    }
    return s_ent != NULL;
}

static void reset_ram(void)
{
    s_n = 0;
    s_generation = 0;
}

static void seed_fixed(void)
{
    for (size_t i = 0; i < FIXED_N && s_n < s_cap; i++) {
        if (find_index(k_fixed[i].kind, 0) != UINT32_MAX) {
            continue;
        }
        nc_cache_dict_entry_t *e = &s_ent[s_n++];
        memset(e, 0, sizeof(*e));
        e->kind = k_fixed[i].kind;
        e->flags = k_fixed[i].flags;
        e->owner = k_fixed[i].owner;
        e->state = NC_CACHE_TBL_EMPTY;
        e->payload_ver = k_fixed[i].payload_ver;
        e->id = 0;
        e->gen = 1;
        e->updated_ms = now_ms();
        snprintf(e->payload, sizeof e->payload, "%s", k_fixed[i].payload);
    }
}

// 將 fixed descriptors 套落 table（新增／校正 owner/flag/payload/ver）；
// 保留 state/source_fp/size/crc/gen（由 runtime 維護）。回傳有冇改動。
static bool merge_fixed(void)
{
    bool changed = false;
    for (size_t i = 0; i < FIXED_N; i++) {
        const cache_dict_fixed_t *f = &k_fixed[i];
        uint32_t idx = find_index(f->kind, 0);
        if (idx == UINT32_MAX) {
            if (s_n >= s_cap) {
                ESP_LOGW(TAG, "fixed %s 加入唔到：table 滿", nc_cache_dict_kind_name(f->kind));
                continue;
            }
            nc_cache_dict_entry_t *e = &s_ent[s_n++];
            memset(e, 0, sizeof(*e));
            e->kind = f->kind;
            e->id = 0;
            e->state = NC_CACHE_TBL_EMPTY;
            e->gen = 1;
            e->updated_ms = now_ms();
            e->flags = f->flags;
            e->owner = f->owner;
            e->payload_ver = f->payload_ver;
            snprintf(e->payload, sizeof e->payload, "%s", f->payload);
            changed = true;
            continue;
        }
        nc_cache_dict_entry_t *e = &s_ent[idx];
        if (e->flags != f->flags || e->owner != f->owner ||
            strcmp(e->payload, f->payload) != 0 || e->payload_ver != f->payload_ver) {
            e->flags = f->flags;
            e->owner = f->owner;
            e->payload_ver = f->payload_ver;
            snprintf(e->payload, sizeof e->payload, "%s", f->payload);
            changed = true;
        }
    }
    return changed;
}

// stat 全部 entry 的 payload；fixed：exists→VALID（除 STALE／DEFAULT）、missing→EMPTY；
// dynamic：missing→EMPTY、exists+EMPTY→VALID。MODE（payload=""）保持 caller state。
static bool refresh_stats(void)
{
    bool changed = false;
    for (uint32_t i = 0; i < s_n; i++) {
        nc_cache_dict_entry_t *e = &s_ent[i];
        if (e->payload[0] == '\0') {
            continue;
        }
        uint32_t sz = 0;
        const bool exists = stat_payload(e, &sz);
        const nc_cache_tbl_state_t old = e->state;
        const uint32_t old_sz = e->payload_size;
        if (exists) {
            e->payload_size = sz;
            if (e->state == NC_CACHE_TBL_EMPTY) {
                e->state = NC_CACHE_TBL_VALID;
            }
        } else {
            e->payload_size = 0;
            if (e->state == NC_CACHE_TBL_VALID) {
                e->state = NC_CACHE_TBL_EMPTY;
            }
        }
        if (e->state != old || e->payload_size != old_sz) {
            changed = true;
        }
    }
    return changed;
}

bool nc_cache_dict_refresh_fixed(void)
{
    if (!s_ready || !ensure_alloc()) {
        return false;
    }
    DICT_LOCK();
    bool ok = true;
    bool changed = merge_fixed();
    if (refresh_stats()) {
        changed = true;
    }
    if (changed) {
        ok = nc_cache_dict_save();
    }
    DICT_UNLOCK();
    return ok;
}

static bool load_file(void)
{
    FILE *f = fopen(s_path, "rb");
    if (f == NULL) {
        return false;
    }
    uint8_t hdr[NC_CACHE_DICT_HDR_SIZE];
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr ||
        memcmp(hdr, k_magic, 8) != 0 || rd_u16(hdr + 8) != NC_CACHE_DICT_VER ||
        rd_u16(hdr + 10) != NC_CACHE_DICT_HDR_SIZE ||
        rd_u16(hdr + 12) != NC_CACHE_DICT_REC_SIZE) {
        fclose(f);
        ESP_LOGW(TAG, "keys.ncst header 壞／版本唔夾 → 重建");
        return false;
    }
    const uint32_t count = rd_u32(hdr + 16);
    if (count > s_cap) {
        fclose(f);
        ESP_LOGW(TAG, "keys.ncst count=%u > capacity=%u → 重建", (unsigned)count,
                 (unsigned)s_cap);
        return false;
    }
    if (count == 0) {
        fclose(f);
        return true;
    }
    const size_t bytes = (size_t)count * NC_CACHE_DICT_REC_SIZE;
    uint8_t *buf = (uint8_t *)dict_alloc(bytes);
    if (buf == NULL) {
        fclose(f);
        ESP_LOGW(TAG, "keys.ncst 讀取 buffer 配置失敗");
        return false;
    }
    const size_t got = fread(buf, 1, bytes, f);
    fclose(f);
    if (got != bytes || crc32_bytes(buf, bytes) != rd_u32(hdr + 24)) {
        dict_free(buf);
        ESP_LOGW(TAG, "keys.ncst 長度／CRC 壞 → 重建");
        return false;
    }
    reset_ram();
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *p = buf + (size_t)i * NC_CACHE_DICT_REC_SIZE;
        nc_cache_dict_entry_t e;
        memset(&e, 0, sizeof e);
        e.kind = (nc_cache_kind_t)rd_u16(p + 0);
        e.flags = rd_u16(p + 2);
        e.owner = (nc_cache_tbl_owner_t)rd_u16(p + 4);
        e.state = (nc_cache_tbl_state_t)p[6];
        e.payload_ver = p[7];
        e.id = rd_u32(p + 8);
        e.source_fp = rd_u32(p + 12);
        e.payload_size = rd_u32(p + 16);
        e.payload_crc = rd_u32(p + 20);
        e.gen = rd_u32(p + 24);
        e.built_us = rd_u32(p + 28);
        e.updated_ms = rd_u32(p + 32);
        for (uint32_t k = 0; k < 4; k++) {
            e.attr[k] = rd_u32(p + 36 + k * 4);
        }
        memcpy(e.payload, p + 52, NC_CACHE_DICT_PAYLOAD_MAX);
        e.payload[NC_CACHE_DICT_PAYLOAD_MAX - 1] = '\0';
        if (!entry_sane(&e, false) || find_index(e.kind, e.id) != UINT32_MAX) {
            dict_free(buf);
            ESP_LOGW(TAG, "keys.ncst record %u 唔合法／重複 → 重建", (unsigned)i);
            return false;
        }
        s_ent[s_n++] = e;
    }
    dict_free(buf);
    s_generation = rd_u32(hdr + 20);
    return true;
}

static void encode_record(const nc_cache_dict_entry_t *e, uint8_t *p)
{
    wr_u16(p + 0, (uint16_t)e->kind);
    wr_u16(p + 2, e->flags);
    wr_u16(p + 4, (uint16_t)e->owner);
    p[6] = (uint8_t)e->state;
    p[7] = e->payload_ver;
    wr_u32(p + 8, e->id);
    wr_u32(p + 12, e->source_fp);
    wr_u32(p + 16, e->payload_size);
    wr_u32(p + 20, e->payload_crc);
    wr_u32(p + 24, e->gen);
    wr_u32(p + 28, e->built_us);
    wr_u32(p + 32, e->updated_ms);
    for (uint32_t k = 0; k < 4; k++) {
        wr_u32(p + 36 + k * 4, e->attr[k]);
    }
    memcpy(p + 52, e->payload, NC_CACHE_DICT_PAYLOAD_MAX);
}

bool nc_cache_dict_save(void)
{
    if (!s_ready || !ensure_alloc()) {
        return false;
    }
    DICT_LOCK();
    const size_t bytes = (size_t)s_n * NC_CACHE_DICT_REC_SIZE;
    uint8_t *buf = (uint8_t *)dict_alloc(bytes ? bytes : 1);
    if (buf == NULL) {
        ESP_LOGW(TAG, "dictionary save buffer 配置失敗");
        DICT_UNLOCK();
        return false;
    }
    for (uint32_t i = 0; i < s_n; i++) {
        encode_record(&s_ent[i], buf + (size_t)i * NC_CACHE_DICT_REC_SIZE);
    }
    uint8_t hdr[NC_CACHE_DICT_HDR_SIZE];
    memset(hdr, 0, sizeof hdr);
    memcpy(hdr, k_magic, 8);
    wr_u16(hdr + 8, (uint16_t)NC_CACHE_DICT_VER);
    wr_u16(hdr + 10, (uint16_t)NC_CACHE_DICT_HDR_SIZE);
    wr_u16(hdr + 12, (uint16_t)NC_CACHE_DICT_REC_SIZE);
    wr_u32(hdr + 16, s_n);
    const uint32_t gen = s_generation + 1u;
    wr_u32(hdr + 20, gen);
    wr_u32(hdr + 24, crc32_bytes(buf, bytes));
    wr_u32(hdr + 28, now_ms());

    char tmp[160];
    const int tn = snprintf(tmp, sizeof tmp, "%s.tmp", s_path);
    bool ok = tn > 0 && (size_t)tn < sizeof tmp;
    FILE *f = ok ? fopen(tmp, "wb") : NULL;
    if (f == NULL) {
        dict_free(buf);
        ESP_LOGW(TAG, "keys.ncst 開唔到 tmp：%s", tmp);
        DICT_UNLOCK();
        return false;
    }
    ok = (fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr) &&
         (bytes == 0 || fwrite(buf, 1, bytes, f) == bytes);
    if (fclose(f) != 0) {
        ok = false;
    }
    dict_free(buf);
    if (!ok) {
        (void)remove(tmp);
        ESP_LOGW(TAG, "keys.ncst 寫入失敗");
        DICT_UNLOCK();
        return false;
    }
    (void)remove(s_path);
    if (rename(tmp, s_path) != 0) {
        (void)remove(tmp);
        ESP_LOGW(TAG, "keys.ncst rename 失敗：%s", s_path);
        DICT_UNLOCK();
        return false;
    }
    s_generation = gen;
    DICT_UNLOCK();
    return true;
}

// ── 舊格式 cache 檔 migration（.ncc／.ncr／.layout／names.ncd／舊 layout_<id>）──
// Option A 之後所有 cache 一律 `.ncst`；舊檔唔會再被讀，所以 boot 時一次過
// 清走（同時 forget → manifest DEL）。舊 content-key layout 係 strict 8-hex
// `<key>.ncc`／`.layout`；固定舊名：names.ncc／names.ncd／schedule.ncc／ui_registry.ncr。
static bool is_legacy_hex_layout(const char *fn)
{
    static const char *const suffix[] = { ".ncc", ".ncc.bak", ".ncc.tmp" };
    for (size_t s = 0; s < sizeof(suffix) / sizeof(suffix[0]); s++) {
        const size_t sl = strlen(suffix[s]);
        if (strlen(fn) != 8u + sl || strcmp(fn + 8u, suffix[s]) != 0) {
            continue;
        }
        for (size_t i = 0; i < 8u; i++) {
            const char c = fn[i];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                  (c >= 'A' && c <= 'F'))) {
                return false;
            }
        }
        return true;
    }
    return false;
}

// 新 layout 命名：layout_<mode_id:04x>.ncst（4 位小寫 hex，共 16 字元）。
static bool is_canonical_layout_name(const char *fn)
{
    if (fn == NULL || strlen(fn) != 16u || strncmp(fn, "layout_", 7) != 0 ||
        strcmp(fn + 11, ".ncst") != 0) {
        return false;
    }
    for (size_t i = 7; i < 11u; i++) {
        const char c = fn[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

static bool is_layout_like_name(const char *fn)
{
    const size_t n = (fn != NULL) ? strlen(fn) : 0;
    return n > 12u && strncmp(fn, "layout_", 7) == 0 &&
           strcmp(fn + n - 5, ".ncst") == 0;
}

static bool is_legacy_cache_name(const char *fn)
{
    static const char *const exact[] = {
        "names.ncc", "names.ncc.bak", "names.ncc.tmp", "names.ncd",
        "schedule.ncc", "schedule.ncc.bak", "schedule.ncc.tmp", "schedule.tmp",
        "ui_registry.ncr", "ui_registry.ncr.bak", "ui_registry.ncr.tmp",
    };
    for (size_t i = 0; i < sizeof(exact) / sizeof(exact[0]); i++) {
        if (strcmp(fn, exact[i]) == 0) {
            return true;
        }
    }
    const size_t nl = strlen(fn);
    static const char old_layout[] = ".layout";
    const size_t ol = sizeof(old_layout) - 1u;
    if (nl > ol && strcmp(fn + nl - ol, old_layout) == 0) {
        return true;
    }
// 舊版 layout_<mode_id>.ncst（未補零）／任何唔係 canonical 4 位 hex
// （layout_<mode_id:04x>.ncst）嘅
    // layout_*.ncst：boot 清走；paint cleanup 亦會處理（4 位舊十進位撞 canonical
    // 嘅極端情況由 dictionary／mode reconcile 分辨）。
    if (is_layout_like_name(fn) && !is_canonical_layout_name(fn)) {
        return true;
    }
    // 上次 atomic save 中途斷電留低嘅 `.ncst.tmp`（keys／layout／manifest…）：
    // boot 冇人寫緊，清走免得佔 FAT；正式 `.ncst`／`.bak` 唔碰。
    static const char tmp_suffix[] = ".ncst.tmp";
    const size_t tl = sizeof(tmp_suffix) - 1u;
    if (nl > tl && strcmp(fn + nl - tl, tmp_suffix) == 0) {
        return true;
    }
    return is_legacy_hex_layout(fn);
}

static uint32_t sweep_legacy_cache_files(void)
{
    DIR *d = opendir(s_dir);
    if (d == NULL) {
        return 0;
    }
    uint32_t removed = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        const char *fn = de->d_name;
        if (!is_legacy_cache_name(fn)) {
            continue;
        }
        char full[192];
        if (!join_path(full, sizeof full, s_dir, fn)) {
            continue;
        }
        if (remove(full) == 0) {
            char logical[96];
            if (join_path(logical, sizeof logical, "/cache", fn)) {
                nc_cache_tbl_forget_file(logical);
            }
            removed++;
        } else {
            ESP_LOGW(TAG, "舊 cache 刪唔到：%s（errno %d）", full, errno);
        }
    }
    closedir(d);
    return removed;
}

esp_err_t nc_cache_dict_init(const char *cache_dir)
{
#if defined(ESP_PLATFORM)
    if (s_mtx == NULL) {
        s_mtx = xSemaphoreCreateRecursiveMutex();
    }
#endif
    DICT_LOCK();
    const char *dir = (cache_dir != NULL && cache_dir[0] != '\0')
                          ? cache_dir : NC_CACHE_DICT_DIR_DEFAULT;
    snprintf(s_dir, sizeof s_dir, "%s", dir);
    size_t dl = strlen(s_dir);
    while (dl > 1 && s_dir[dl - 1] == '/') {
        s_dir[--dl] = '\0';
    }
    if (!join_path(s_path, sizeof s_path, s_dir, NC_CACHE_DICT_FILE)) {
        DICT_UNLOCK();
        return ESP_ERR_INVALID_ARG;
    }
    (void)mkdir(s_dir, 0777);
    if (!ensure_alloc()) {
        DICT_UNLOCK();
        return ESP_ERR_NO_MEM;
    }
    reset_ram();
    s_ready = false;
    const uint32_t legacy_removed = sweep_legacy_cache_files();
    const bool loaded = load_file();
    if (!loaded) {
        reset_ram();
    }
    seed_fixed();
    bool changed = merge_fixed();
    if (refresh_stats()) {
        changed = true;
    }
    s_ready = true;
    if ((!loaded || changed) && !nc_cache_dict_save()) {
        ESP_LOGW(TAG, "dictionary init 後首次 save 失敗");
        DICT_UNLOCK();
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "keys.ncst %s：%u entries（fixed %u）", loaded ? "載入" : "重建",
             (unsigned)s_n, (unsigned)FIXED_N);
    if (legacy_removed > 0) {
        ESP_LOGI(TAG, "舊 .ncc／.ncr／.layout migration：清走 %u 個檔", (unsigned)legacy_removed);
    }
    DICT_UNLOCK();
    return ESP_OK;
}

bool nc_cache_dict_ready(void)
{
    return s_ready;
}

const char *nc_cache_dict_dir(void)
{
    return s_dir;
}

const char *nc_cache_dict_path(void)
{
    return s_path;
}

// ── lookup ───────────────────────────────────────────────────────────────
uint32_t nc_cache_dict_total(void)
{
    DICT_LOCK();
    const uint32_t n = s_n;
    DICT_UNLOCK();
    return n;
}

const nc_cache_dict_entry_t *nc_cache_dict_find(nc_cache_kind_t kind, uint32_t id)
{
    DICT_LOCK();
    const uint32_t idx = find_index(kind, id);
    const nc_cache_dict_entry_t *e = (idx == UINT32_MAX) ? NULL : &s_ent[idx];
    DICT_UNLOCK();
    return e;
}

const nc_cache_dict_entry_t *nc_cache_dict_at(uint32_t index)
{
    DICT_LOCK();
    const nc_cache_dict_entry_t *e = (index < s_n) ? &s_ent[index] : NULL;
    DICT_UNLOCK();
    return e;
}

uint32_t nc_cache_dict_count_kind(nc_cache_kind_t kind)
{
    DICT_LOCK();
    uint32_t n = 0;
    for (uint32_t i = 0; i < s_n; i++) {
        if (s_ent[i].kind == kind) {
            n++;
        }
    }
    DICT_UNLOCK();
    return n;
}

const nc_cache_dict_entry_t *nc_cache_dict_at_kind(nc_cache_kind_t kind, uint32_t index)
{
    DICT_LOCK();
    uint32_t seen = 0;
    const nc_cache_dict_entry_t *out = NULL;
    for (uint32_t i = 0; i < s_n; i++) {
        if (s_ent[i].kind != kind) {
            continue;
        }
        if (seen == index) {
            out = &s_ent[i];
            break;
        }
        seen++;
    }
    DICT_UNLOCK();
    return out;
}

// ── mutation ─────────────────────────────────────────────────────────────
bool nc_cache_dict_touch(nc_cache_kind_t kind, uint32_t id, uint32_t source_fp,
                         uint8_t payload_ver, nc_cache_tbl_state_t state,
                         uint32_t payload_crc)
{
    DICT_LOCK();
    bool ok = false;
    if (!s_ready || !ensure_alloc()) {
        goto out;
    }
    const uint32_t idx = find_index(kind, id);
    if (idx == UINT32_MAX) {
        goto out;
    }
    nc_cache_dict_entry_t *e = &s_ent[idx];
    uint32_t sz = 0;
    const bool exists = stat_payload(e, &sz);
    const uint32_t new_sz = exists ? sz : 0;
    // 大部份 boot／load touch 都係「數值冇變」：唔好每次開機都重寫 FAT、
    // 亦唔好無謂 incremen gen（字典只喺真正有更新時寫）。
    if (e->source_fp == source_fp && e->payload_ver == payload_ver &&
        e->state == state && e->payload_crc == payload_crc &&
        e->payload_size == new_sz) {
        ok = true;
        goto out;
    }
    e->source_fp = source_fp;
    e->payload_ver = payload_ver;
    e->state = state;
    e->payload_crc = payload_crc;
    if (exists) {
        e->payload_size = new_sz;
    } else {
        e->payload_size = 0;
        if (e->payload[0] != '\0' && state == NC_CACHE_TBL_VALID) {
            ESP_LOGW(TAG, "touch %s/%u 但 payload 唔存在：%s", nc_cache_dict_kind_name(kind),
                     (unsigned)id, e->payload);
        }
    }
    e->gen++;
    e->updated_ms = now_ms();
    ok = nc_cache_dict_save();
out:
    DICT_UNLOCK();
    return ok;
}

bool nc_cache_dict_upsert(const nc_cache_dict_entry_t *in)
{
    DICT_LOCK();
    bool ok = false;
    if (!s_ready || !ensure_alloc() || in == NULL || !kind_ok(in->kind) ||
        !payload_name_ok(in->payload)) {
        goto out;
    }
    const cache_dict_fixed_t *f = fixed_for(in->kind, in->id);
    if (f == NULL && !entry_sane(in, true)) {
        ESP_LOGW(TAG, "upsert 拒絕唔合法 dynamic entry：%s/%u payload=%s",
                 nc_cache_dict_kind_name(in->kind), (unsigned)in->id, in->payload);
        goto out;
    }
    const uint32_t idx = find_index(in->kind, in->id);
    nc_cache_dict_entry_t *e;
    if (idx != UINT32_MAX) {
        e = &s_ent[idx];
    } else {
        if (s_n >= s_cap) {
            ESP_LOGW(TAG, "dictionary 滿（%u）→ 加唔到 %s/%u", (unsigned)s_cap,
                     nc_cache_dict_kind_name(in->kind), (unsigned)in->id);
            goto out;
        }
        e = &s_ent[s_n++];
        memset(e, 0, sizeof(*e));
        e->kind = in->kind;
        e->id = in->id;
        e->gen = 0;
        if (f != NULL) {
            e->flags = f->flags;
            e->owner = f->owner;
            snprintf(e->payload, sizeof e->payload, "%s", f->payload);
        }
    }
    if (f != NULL) {
        e->flags = f->flags;
        e->owner = f->owner;
        e->payload_ver = f->payload_ver;
        snprintf(e->payload, sizeof e->payload, "%s", f->payload);
    } else {
        e->flags = in->flags;
        e->owner = in->owner;
        e->payload_ver = in->payload_ver;
        snprintf(e->payload, sizeof e->payload, "%s", in->payload);
    }
    e->state = in->state;
    e->source_fp = in->source_fp;
    e->payload_size = in->payload_size;
    e->payload_crc = in->payload_crc;
    e->built_us = in->built_us;
    for (uint32_t k = 0; k < 4; k++) {
        e->attr[k] = in->attr[k];
    }
    uint32_t sz = 0;
    if (e->payload[0] != '\0' && stat_payload(e, &sz)) {
        e->payload_size = sz;
    } else if (e->payload[0] != '\0') {
        e->payload_size = 0;
    }
    e->gen++;
    e->updated_ms = now_ms();
    ok = nc_cache_dict_save();
out:
    DICT_UNLOCK();
    return ok;
}

bool nc_cache_dict_remove(nc_cache_kind_t kind, uint32_t id, bool delete_payload)
{
    DICT_LOCK();
    bool ok = false;
    if (!s_ready || !ensure_alloc()) {
        goto out;
    }
    const uint32_t idx = find_index(kind, id);
    if (idx == UINT32_MAX) {
        goto out;
    }
    nc_cache_dict_entry_t *e = &s_ent[idx];
    if (fixed_for(kind, id) != NULL || (e->flags & NC_CACHE_F_PREDECLARED) != 0 ||
        (e->flags & NC_CACHE_F_PINNED) != 0 || (e->flags & NC_CACHE_F_AUTHORITATIVE) != 0) {
        ESP_LOGW(TAG, "拒絕 remove 固定／pinned key %s/%u", nc_cache_dict_kind_name(kind),
                 (unsigned)id);
        goto out;
    }
    if (protected_payload_name(e->payload)) {
        ESP_LOGW(TAG, "拒絕 remove 指向 fixed payload 嘅 entry：%s/%u payload=%s",
                 nc_cache_dict_kind_name(kind), (unsigned)id, e->payload);
        goto out;
    }
    if (delete_payload && e->payload[0] != '\0') {
        char full[160];
        if (entry_payload_path(e, full, sizeof full)) {
            if (remove(full) != 0) {
                struct stat st;
                if (stat(full, &st) == 0) {
                    ESP_LOGW(TAG, "remove payload 失敗：%s（errno %d）", full, errno);
                    goto out;
                }
            }
            forget_payload(e);
        }
    }
    if (idx + 1 < s_n) {
        memmove(&s_ent[idx], &s_ent[idx + 1], (size_t)(s_n - idx - 1) * sizeof(*s_ent));
    }
    s_n--;
    memset(&s_ent[s_n], 0, sizeof s_ent[s_n]);
    ok = nc_cache_dict_save();
out:
    DICT_UNLOCK();
    return ok;
}

bool nc_cache_dict_mark_stale(nc_cache_kind_t kind, uint32_t id)
{
    DICT_LOCK();
    bool ok = false;
    if (!s_ready || !ensure_alloc()) {
        goto out;
    }
    const uint32_t idx = find_index(kind, id);
    if (idx == UINT32_MAX || s_ent[idx].state != NC_CACHE_TBL_VALID) {
        goto out;
    }
    s_ent[idx].state = NC_CACHE_TBL_STALE;
    s_ent[idx].updated_ms = now_ms();
    ok = nc_cache_dict_save();
out:
    DICT_UNLOCK();
    return ok;
}

void nc_cache_dict_reset_for_test(void)
{
    DICT_LOCK();
    reset_ram();
    s_ready = false;
    DICT_UNLOCK();
}
