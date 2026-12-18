// nc_cache_tbl.c — 統一快取「狀態登記 + 查詢 dispatch registry」（final v2）。
//
// 只有資料結構＋owner 閘＋lookup dispatch＋路徑失效＋檔案 note ring；
// 冇 IO、冇 parse、唔持有 owner data、唔代 owner build／rebuild／GC。
#include "nc_cache_tbl.h"

#include <stdio.h>
#include <string.h>

#if defined(ESP_PLATFORM)
#include "nc_cache_dict.h"   // /tft 路徑變 → mark 字典 TFT entry STALE
#endif

typedef struct {
    nc_cache_tbl_state_t state;
    uint32_t key;
    uint32_t gen;
    uint32_t build_us;
    uint32_t hits;
    uint32_t misses;
    uint32_t denied;
    uint32_t stale_events;
    size_t   bytes;
    nc_cache_tbl_lookup_t lookup;
    bool     has_lookup;
} nc_cache_tbl_ent_t;

static nc_cache_tbl_ent_t s_ent[NC_CACHE_TBL_SLOT_N];

static const char *const k_name[NC_CACHE_TBL_SLOT_N] = {
    "cfg", "ui_pages", "px_assets", "px_mode_catalog", "px_names", "px_layout", "res_index",
};

// owner 寫死：同實際唯一寫入者對齊（唔可以由呼叫端改）。
static const nc_cache_tbl_owner_t k_owner_id[NC_CACHE_TBL_SLOT_N] = {
    NC_CACHE_TBL_OWNER_BOOT,
    NC_CACHE_TBL_OWNER_LVGL,
    NC_CACHE_TBL_OWNER_PIXEL_PAINT,
    NC_CACHE_TBL_OWNER_MODE,
    NC_CACHE_TBL_OWNER_PIXEL_PAINT,
    NC_CACHE_TBL_OWNER_PIXEL_PAINT,
    NC_CACHE_TBL_OWNER_FILE_ACTION,
};

static const char *const k_owner_name[] = {
    "none", "boot", "lvgl", "pixel_paint", "pixel_effect", "mode", "file_action",
    "state", "sched", "test", "tft",
};

const char *nc_cache_tbl_slot_name(nc_cache_tbl_slot_t slot)
{
    return (slot < NC_CACHE_TBL_SLOT_N) ? k_name[slot] : "?";
}

nc_cache_tbl_owner_t nc_cache_tbl_slot_owner_id(nc_cache_tbl_slot_t slot)
{
    return (slot < NC_CACHE_TBL_SLOT_N) ? k_owner_id[slot] : NC_CACHE_TBL_OWNER_NONE;
}

const char *nc_cache_tbl_owner_name(nc_cache_tbl_owner_t owner)
{
    return (owner < NC_CACHE_TBL_OWNER_N) ? k_owner_name[owner] : "?";
}

const char *nc_cache_tbl_slot_owner(nc_cache_tbl_slot_t slot)
{
    return nc_cache_tbl_owner_name(nc_cache_tbl_slot_owner_id(slot));
}

const char *nc_cache_tbl_state_name(nc_cache_tbl_state_t st)
{
    switch (st) {
    case NC_CACHE_TBL_EMPTY:   return "empty";
    case NC_CACHE_TBL_VALID:   return "valid";
    case NC_CACHE_TBL_STALE:   return "stale";
    case NC_CACHE_TBL_DEFAULT: return "default";
    default:                   return "?";
    }
}

static bool slot_ok(nc_cache_tbl_slot_t slot)
{
    return slot < NC_CACHE_TBL_SLOT_N;
}

static bool owner_ok(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner)
{
    return slot_ok(slot) && owner == k_owner_id[slot];
}

uint32_t nc_cache_tbl_publish(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner,
                              nc_cache_tbl_state_t state, uint32_t key, uint32_t gen,
                              uint32_t build_us, size_t bytes)
{
    if (!slot_ok(slot)) {
        return 0;
    }
    nc_cache_tbl_ent_t *e = &s_ent[slot];
    if (!owner_ok(slot, owner)) {
        e->denied++;
        return 0;
    }
    if (state != NC_CACHE_TBL_VALID && state != NC_CACHE_TBL_DEFAULT) {
        return 0;      // STALE 要用 mark_stale；EMPTY 用 clear
    }
    e->state = state;
    e->key = key;
    e->bytes = bytes;
    e->build_us = build_us;
    e->gen = (gen != 0) ? gen : (e->gen + 1u);
    if (e->gen == 0) {
        e->gen = 1;
    }
    return e->gen;
}

bool nc_cache_tbl_mark_stale(nc_cache_tbl_slot_t slot, const char *why)
{
    (void)why;
    if (!slot_ok(slot)) {
        return false;
    }
    nc_cache_tbl_ent_t *e = &s_ent[slot];
    if (e->state != NC_CACHE_TBL_VALID) {
        return false;
    }
    e->state = NC_CACHE_TBL_STALE;
    e->stale_events++;
    return true;
}

bool nc_cache_tbl_clear(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner)
{
    if (!slot_ok(slot)) {
        return false;
    }
    nc_cache_tbl_ent_t *e = &s_ent[slot];
    if (!owner_ok(slot, owner)) {
        e->denied++;
        return false;
    }
    const uint32_t keep_gen = e->gen;
    const uint32_t keep_hits = e->hits;
    const uint32_t keep_misses = e->misses;
    const uint32_t keep_denied = e->denied;
    const uint32_t keep_stale = e->stale_events;
    nc_cache_tbl_lookup_t keep_lookup = e->lookup;
    const bool keep_has_lookup = e->has_lookup;
    memset(e, 0, sizeof(*e));
    e->state = NC_CACHE_TBL_EMPTY;
    e->gen = keep_gen;
    e->hits = keep_hits;
    e->misses = keep_misses;
    e->denied = keep_denied;
    e->stale_events = keep_stale;
    e->lookup = keep_lookup;
    e->has_lookup = keep_has_lookup;
    return true;
}

static bool path_under(const char *path, const char *root)
{
    if (path == NULL || root == NULL) {
        return false;
    }
    const size_t n = strlen(root);
    return strncmp(path, root, n) == 0 && (path[n] == '\0' || path[n] == '/');
}

// 路徑變更：按前綴 mark_stale 相關 slot（exact 根路徑都算）。
// /cache/... 係派生 cache 自己寫入，唔算來源變，唔 mark 源 slot。
void nc_cache_tbl_on_path_changed(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        return;
    }
    if (path_under(path, "/pixel") || path_under(path, "/data/pixel")) {
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_PX_ASSETS, "file");
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_PX_NAMES, "file");
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_PX_MODE_CATALOG, "file");
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_PX_LAYOUT, "file");
    } else if (path_under(path, "/ui") || path_under(path, "/data/ui")) {
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_UI_PAGES, "file");
    } else if (path_under(path, "/config") || path_under(path, "/data/config")) {
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_CFG, "file");
    } else if (path_under(path, "/tft") || path_under(path, "/data/tft")) {
        // TFT 冇 cache_tbl slot（同 schedule 一樣只經字典／manifest）；來源 JSON 變就
        // 標字典 TFT entry STALE，下次 boot nc_tft_cache_boot() 會比 CRC 重打包。
#if defined(ESP_PLATFORM)
        (void)nc_cache_dict_mark_stale(NC_CACHE_KIND_TFT, 0);
#endif
    }
    if (!path_under(path, "/cache") && !path_under(path, "/data/cache")) {
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_RES_INDEX, "file");
    }
}

// ── 統一檔案索引 hook（SET／DEL）──
#define NC_CACHE_TBL_NOTE_MAX 16
#define NC_CACHE_TBL_NOTE_LEN 64
typedef struct {
    char path[NC_CACHE_TBL_NOTE_LEN];
    bool present;
} nc_note_t;
static nc_cache_tbl_file_hook_t s_file_hook;
static nc_note_t s_notes[NC_CACHE_TBL_NOTE_MAX];
static uint8_t s_note_head, s_note_tail, s_note_count;
static uint32_t s_note_drops;

static bool note_normalize(const char *path, char *out, size_t cap)
{
    if (path == NULL || out == NULL || cap == 0) {
        return false;
    }
    const char *p = path;
    if (strncmp(p, "/data/", 6) == 0) {
        p += 5;                       // "/data/cache/x" → "/cache/x"（manifest key 邏輯路徑）
    }
    if (p[0] != '/' || p[1] == '\0' || strstr(p, "..") != NULL) {
        return false;
    }
    const size_t n = strlen(p);
    if (n >= cap) {
        return false;
    }
    const size_t ln = n;
    if ((ln >= 4 && strcmp(p + ln - 4, ".tmp") == 0) ||
        (ln >= 4 && strcmp(p + ln - 4, ".bak") == 0) ||
        (ln >= 5 && strcmp(p + ln - 5, ".part") == 0) ||
        strcmp(p, "/cache/manifest.ncst") == 0 ||
        strcmp(p, "/cache/keys.ncst") == 0) {
        return false;                 // 暫存／備份／索引檔自己唔入索引
    }
    memcpy(out, p, n + 1);
    return true;
}

static void note_post(const char *path, bool present)
{
    char np[NC_CACHE_TBL_NOTE_LEN];
    if (!note_normalize(path, np, sizeof np)) {
        return;
    }
    if (s_file_hook != NULL) {
        s_file_hook(np, present);
        return;
    }
    if (s_note_count == NC_CACHE_TBL_NOTE_MAX) {
        // 滿：丟最舊（file hook 未註冊前通常只有 boot 早期少量 note；真係爆就計數）。
        s_note_tail = (uint8_t)((s_note_tail + 1u) % NC_CACHE_TBL_NOTE_MAX);
        s_note_count--;
        s_note_drops++;
    }
    snprintf(s_notes[s_note_head].path, sizeof s_notes[0].path, "%s", np);
    s_notes[s_note_head].present = present;
    s_note_head = (uint8_t)((s_note_head + 1u) % NC_CACHE_TBL_NOTE_MAX);
    s_note_count++;
}

void nc_cache_tbl_note_file(const char *path)
{
    note_post(path, true);
}

void nc_cache_tbl_forget_file(const char *path)
{
    note_post(path, false);
}

uint32_t nc_cache_tbl_note_drops(void)
{
    return s_note_drops;
}

void nc_cache_tbl_set_file_hook(nc_cache_tbl_file_hook_t hook)
{
    s_file_hook = hook;
    if (hook == NULL) {
        return;
    }
    while (s_note_count > 0) {
        nc_note_t e = s_notes[s_note_tail];
        s_note_tail = (uint8_t)((s_note_tail + 1u) % NC_CACHE_TBL_NOTE_MAX);
        s_note_count--;
        hook(e.path, e.present);
    }
    s_note_head = s_note_tail;
}

nc_cache_tbl_state_t nc_cache_tbl_state(nc_cache_tbl_slot_t slot)
{
    return slot_ok(slot) ? s_ent[slot].state : NC_CACHE_TBL_EMPTY;
}

uint32_t nc_cache_tbl_gen(nc_cache_tbl_slot_t slot)
{
    return slot_ok(slot) ? s_ent[slot].gen : 0;
}

uint32_t nc_cache_tbl_key(nc_cache_tbl_slot_t slot)
{
    return slot_ok(slot) ? s_ent[slot].key : 0;
}

size_t nc_cache_tbl_bytes(nc_cache_tbl_slot_t slot)
{
    return slot_ok(slot) ? s_ent[slot].bytes : 0;
}

bool nc_cache_tbl_set_lookup(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner,
                             const nc_cache_tbl_lookup_t *ops)
{
    if (!slot_ok(slot)) {
        return false;
    }
    nc_cache_tbl_ent_t *e = &s_ent[slot];
    if (!owner_ok(slot, owner)) {
        e->denied++;
        return false;
    }
    if (ops == NULL || ops->find == NULL) {
        return false;
    }
    e->lookup = *ops;
    e->has_lookup = true;
    return true;
}

static bool lookup_count_hit(nc_cache_tbl_slot_t slot, nc_cache_tbl_ent_t **out)
{
    if (!slot_ok(slot)) {
        return false;
    }
    nc_cache_tbl_ent_t *e = &s_ent[slot];
    if (!e->has_lookup) {
        e->misses++;
        return false;
    }
    if (e->state == NC_CACHE_TBL_VALID) {
        e->hits++;
    } else {
        e->misses++;
    }
    *out = e;
    return true;
}

const void *nc_cache_tbl_find(nc_cache_tbl_slot_t slot, uint32_t kind, const char *query)
{
    if (query == NULL) {
        return NULL;       // 無 query 唔算 hit／miss
    }
    nc_cache_tbl_ent_t *e = NULL;
    if (!lookup_count_hit(slot, &e) || e->lookup.find == NULL) {
        return NULL;
    }
    return e->lookup.find(kind, query, e->lookup.ctx);
}

const void *nc_cache_tbl_at(nc_cache_tbl_slot_t slot, uint32_t kind, uint32_t index)
{
    nc_cache_tbl_ent_t *e = NULL;
    if (!lookup_count_hit(slot, &e) || e->lookup.at == NULL) {
        return NULL;
    }
    return e->lookup.at(kind, index, e->lookup.ctx);
}

uint32_t nc_cache_tbl_count(nc_cache_tbl_slot_t slot, uint32_t kind)
{
    nc_cache_tbl_ent_t *e = NULL;
    if (!lookup_count_hit(slot, &e) || e->lookup.count == NULL) {
        return 0;
    }
    return e->lookup.count(kind, e->lookup.ctx);
}

void nc_cache_tbl_reset_all(void)
{
    memset(s_ent, 0, sizeof(s_ent));
    memset(s_notes, 0, sizeof(s_notes));
    s_note_head = s_note_tail = s_note_count = 0;
    s_note_drops = 0;
}

size_t nc_cache_tbl_status_json(char *buf, size_t cap)
{
    if (buf == NULL || cap == 0) {
        return 0;
    }
    size_t off = 0;
    int n = snprintf(buf, cap, "\"cache\":{\"slots\":{");
    if (n <= 0 || (size_t)n >= cap) {
        return 0;
    }
    off = (size_t)n;
    for (int i = 0; i < NC_CACHE_TBL_SLOT_N; i++) {
        const nc_cache_tbl_ent_t *e = &s_ent[i];
        n = snprintf(buf + off, cap - off,
                     "%s\"%s\":{\"state\":\"%s\",\"key\":%u,\"gen\":%u,\"us\":%u,"
                     "\"hit\":%u,\"miss\":%u,\"bytes\":%u,\"denied\":%u,\"owner\":\"%s\"}",
                     (i > 0) ? "," : "", k_name[i], nc_cache_tbl_state_name(e->state),
                     (unsigned)e->key, (unsigned)e->gen, (unsigned)e->build_us,
                     (unsigned)e->hits, (unsigned)e->misses, (unsigned)e->bytes,
                     (unsigned)e->denied, nc_cache_tbl_owner_name(k_owner_id[i]));
        if (n <= 0 || (size_t)n >= cap - off) {
            return 0;
        }
        off += (size_t)n;
    }
    n = snprintf(buf + off, cap - off, "}}");
    if (n <= 0 || (size_t)n >= cap - off) {
        return 0;
    }
    return off + (size_t)n;
}
