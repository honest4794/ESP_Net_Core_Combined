// nc_cache_tbl.c — 統一快取狀態表＋狀態管理器核心（Phase B/E 核心）。
//
// 只有資料結構＋owner 閘＋搜尋 dispatch；冇 IO、冇 parse、唔代 owner build。
#include "nc_cache_tbl.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t key;
    uint32_t gen;
    const void *data;
    size_t bytes;
} nc_kv_t;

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
    const void *data;
    nc_kv_t  kv[NC_CACHE_TBL_KV_MAX];
    uint32_t kv_n;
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
    "none", "boot", "lvgl", "pixel_paint", "pixel_effect", "mode", "file_action", "test",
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
    case NC_CACHE_TBL_EMPTY:
        return "empty";
    case NC_CACHE_TBL_VALID:
        return "valid";
    case NC_CACHE_TBL_STALE:
        return "stale";
    case NC_CACHE_TBL_DEFAULT:
        return "default";
    }
    return "?";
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
                              uint32_t build_us, const void *data, size_t bytes)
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
    e->data = data;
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

bool nc_cache_tbl_needs_rebuild(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner)
{
    if (!slot_ok(slot)) {
        return false;
    }
    if (!owner_ok(slot, owner)) {
        s_ent[slot].denied++;
        return false;
    }
    return s_ent[slot].state != NC_CACHE_TBL_VALID;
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

uint32_t nc_cache_tbl_kv_publish(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner,
                                 uint32_t key, const void *data, size_t bytes)
{
    if (!slot_ok(slot)) {
        return 0;
    }
    nc_cache_tbl_ent_t *e = &s_ent[slot];
    if (!owner_ok(slot, owner)) {
        e->denied++;
        return 0;
    }
    nc_kv_t *slotkv = NULL;
    for (uint32_t i = 0; i < e->kv_n; i++) {
        if (e->kv[i].key == key) {
            slotkv = &e->kv[i];
            break;
        }
    }
    if (slotkv == NULL) {
        if (e->kv_n >= NC_CACHE_TBL_KV_MAX) {
            return 0;
        }
        slotkv = &e->kv[e->kv_n++];
        slotkv->key = key;
    }
    slotkv->data = data;
    slotkv->bytes = bytes;
    slotkv->gen = e->gen + 1u;
    if (slotkv->gen == 0) {
        slotkv->gen = 1;
    }
    e->gen = slotkv->gen;
    e->state = NC_CACHE_TBL_VALID;
    e->key = key;
    e->bytes = e->kv_n;
    e->data = NULL;
    return e->gen;
}

const void *nc_cache_tbl_kv_get(nc_cache_tbl_slot_t slot, uint32_t key, uint32_t *gen_out)
{
    if (!slot_ok(slot)) {
        return NULL;
    }
    nc_cache_tbl_ent_t *e = &s_ent[slot];
    for (uint32_t i = 0; i < e->kv_n; i++) {
        if (e->kv[i].key == key) {
            if (e->state == NC_CACHE_TBL_VALID) {
                e->hits++;
            } else {
                e->misses++;
            }
            if (gen_out != NULL) {
                *gen_out = e->kv[i].gen;
            }
            return e->kv[i].data;
        }
    }
    e->misses++;
    return NULL;
}

uint32_t nc_cache_tbl_kv_count(nc_cache_tbl_slot_t slot)
{
    return slot_ok(slot) ? s_ent[slot].kv_n : 0;
}

bool nc_cache_tbl_kv_clear(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner)
{
    if (!slot_ok(slot)) {
        return false;
    }
    nc_cache_tbl_ent_t *e = &s_ent[slot];
    if (!owner_ok(slot, owner)) {
        e->denied++;
        return false;
    }
    memset(e->kv, 0, sizeof(e->kv));
    e->kv_n = 0;
    e->state = NC_CACHE_TBL_EMPTY;
    e->data = NULL;
    e->bytes = 0;
    return true;
}

static bool has_prefix(const char *path, const char *pfx)
{
    return path != NULL && strncmp(path, pfx, strlen(pfx)) == 0;
}

void nc_cache_tbl_on_path_changed(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        return;
    }
    if (has_prefix(path, "/pixel/") || has_prefix(path, "/data/pixel/")) {
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_PX_ASSETS, "file");
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_PX_NAMES, "file");
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_PX_MODE_CATALOG, "file");
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_PX_LAYOUT, "file");
    } else if (has_prefix(path, "/ui/") || has_prefix(path, "/data/ui/")) {
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_UI_PAGES, "file");
    } else if (has_prefix(path, "/config/") || has_prefix(path, "/data/config/")) {
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_CFG, "file");
    }
    if (!has_prefix(path, "/cache/") && !has_prefix(path, "/data/cache/")) {
        (void)nc_cache_tbl_mark_stale(NC_CACHE_TBL_RES_INDEX, "file");
    }
}

bool nc_cache_tbl_kv_key_at(nc_cache_tbl_slot_t slot, uint32_t idx, uint32_t *key_out)
{
    if (!slot_ok(slot) || idx >= s_ent[slot].kv_n) {
        return false;
    }
    if (key_out != NULL) {
        *key_out = s_ent[slot].kv[idx].key;
    }
    return true;
}

// ── 統一檔案索引 hook（SET／DEL）──
#define NC_CACHE_TBL_NOTE_MAX 8
#define NC_CACHE_TBL_NOTE_LEN 64
typedef struct {
    char path[NC_CACHE_TBL_NOTE_LEN];
    bool present;
} nc_note_t;
static nc_cache_tbl_file_hook_t s_file_hook;
static nc_note_t s_notes[NC_CACHE_TBL_NOTE_MAX];
static uint8_t s_note_head, s_note_tail;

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
        strcmp(p, "/cache/manifest.ncst") == 0) {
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
    const uint8_t next = (uint8_t)((s_note_head + 1u) % NC_CACHE_TBL_NOTE_MAX);
    if (next == s_note_tail) {
        s_note_tail = (uint8_t)((s_note_tail + 1u) % NC_CACHE_TBL_NOTE_MAX);
    }
    snprintf(s_notes[s_note_head].path, sizeof s_notes[0].path, "%s", np);
    s_notes[s_note_head].present = present;
    s_note_head = next;
}

void nc_cache_tbl_note_file(const char *path)
{
    note_post(path, true);
}

void nc_cache_tbl_forget_file(const char *path)
{
    note_post(path, false);
}

void nc_cache_tbl_set_file_hook(nc_cache_tbl_file_hook_t hook)
{
    s_file_hook = hook;
    if (hook == NULL) {
        return;
    }
    while (s_note_tail != s_note_head) {
        nc_note_t e = s_notes[s_note_tail];
        s_note_tail = (uint8_t)((s_note_tail + 1u) % NC_CACHE_TBL_NOTE_MAX);
        hook(e.path, e.present);
    }
}

const void *nc_cache_tbl_get(nc_cache_tbl_slot_t slot, uint32_t *gen_out)
{
    if (!slot_ok(slot)) {
        return NULL;
    }
    nc_cache_tbl_ent_t *e = &s_ent[slot];
    if (gen_out != NULL) {
        *gen_out = e->gen;
    }
    if (e->state == NC_CACHE_TBL_VALID) {
        e->hits++;
        return e->data;
    }
    e->misses++;
    if (e->state == NC_CACHE_TBL_STALE) {
        return e->data;        // stale-while-revalidate
    }
    return NULL;
}

const void *nc_cache_tbl_peek(nc_cache_tbl_slot_t slot, nc_cache_tbl_state_t *st_out,
                              uint32_t *key_out, uint32_t *gen_out, size_t *bytes_out)
{
    if (!slot_ok(slot)) {
        if (st_out != NULL) *st_out = NC_CACHE_TBL_EMPTY;
        if (key_out != NULL) *key_out = 0;
        if (gen_out != NULL) *gen_out = 0;
        if (bytes_out != NULL) *bytes_out = 0;
        return NULL;
    }
    const nc_cache_tbl_ent_t *e = &s_ent[slot];
    if (st_out != NULL) *st_out = e->state;
    if (key_out != NULL) *key_out = e->key;
    if (gen_out != NULL) *gen_out = e->gen;
    if (bytes_out != NULL) *bytes_out = e->bytes;
    return e->data;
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
    nc_cache_tbl_ent_t *e = NULL;
    if (!lookup_count_hit(slot, &e) || e->lookup.find == NULL || query == NULL) {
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

void nc_cache_tbl_note(nc_cache_tbl_slot_t slot, nc_cache_tbl_state_t st,
                       uint32_t key, uint32_t us)
{
    if (!slot_ok(slot)) {
        return;
    }
    s_ent[slot].state = st;
    s_ent[slot].key = key;
    s_ent[slot].build_us = us;
}

void nc_cache_tbl_hit(nc_cache_tbl_slot_t slot)
{
    if (slot_ok(slot)) {
        s_ent[slot].hits++;
    }
}

void nc_cache_tbl_miss(nc_cache_tbl_slot_t slot)
{
    if (slot_ok(slot)) {
        s_ent[slot].misses++;
    }
}

void nc_cache_tbl_reset_all(void)
{
    memset(s_ent, 0, sizeof(s_ent));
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
                     "\"hit\":%u,\"miss\":%u,\"bytes\":%u,\"denied\":%u,\"n\":%u,\"owner\":\"%s\"}",
                     (i > 0) ? "," : "", k_name[i], nc_cache_tbl_state_name(e->state),
                     (unsigned)e->key, (unsigned)e->gen, (unsigned)e->build_us,
                     (unsigned)e->hits, (unsigned)e->misses, (unsigned)e->bytes,
                     (unsigned)e->denied, (unsigned)e->kv_n,
                     nc_cache_tbl_owner_name(k_owner_id[i]));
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
