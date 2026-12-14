// nc_cache_tbl.c — 統一快取狀態表（Phase A：記錄＋診斷；冇任何 IO）。
#include "nc_cache_tbl.h"

#include <stdio.h>

typedef struct {
    nc_cache_tbl_state_t state;
    uint32_t key;
    uint32_t build_us;
    uint32_t hits;
    uint32_t misses;
} nc_cache_tbl_ent_t;

static nc_cache_tbl_ent_t s_ent[NC_CACHE_TBL_SLOT_N];

// 名字同 owner 寫死：唔可以由呼叫端改，防止兩個地方講唔同嘅 owner。
static const char *const k_name[NC_CACHE_TBL_SLOT_N] = {
    "cfg", "ui_pages", "px_assets", "px_mode_catalog", "px_names", "px_layout", "res_index",
};

static const char *const k_owner[NC_CACHE_TBL_SLOT_N] = {
    "boot", "lvgl", "pixel_effect", "pixel_effect", "pixel_effect", "pixel_paint", "file_action",
};

const char *nc_cache_tbl_slot_name(nc_cache_tbl_slot_t slot)
{
    return (slot < NC_CACHE_TBL_SLOT_N) ? k_name[slot] : "?";
}

const char *nc_cache_tbl_slot_owner(nc_cache_tbl_slot_t slot)
{
    return (slot < NC_CACHE_TBL_SLOT_N) ? k_owner[slot] : "?";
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

void nc_cache_tbl_note(nc_cache_tbl_slot_t slot, nc_cache_tbl_state_t st,
                       uint32_t key, uint32_t us)
{
    if (slot >= NC_CACHE_TBL_SLOT_N) {
        return;
    }
    s_ent[slot].state = st;
    s_ent[slot].key = key;
    s_ent[slot].build_us = us;
}

void nc_cache_tbl_hit(nc_cache_tbl_slot_t slot)
{
    if (slot < NC_CACHE_TBL_SLOT_N) {
        s_ent[slot].hits++;
    }
}

void nc_cache_tbl_miss(nc_cache_tbl_slot_t slot)
{
    if (slot < NC_CACHE_TBL_SLOT_N) {
        s_ent[slot].misses++;
    }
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
                     "%s\"%s\":{\"state\":\"%s\",\"key\":%u,\"us\":%u,\"hit\":%u,\"miss\":%u,\"owner\":\"%s\"}",
                     (i > 0) ? "," : "", k_name[i], nc_cache_tbl_state_name(e->state),
                     (unsigned)e->key, (unsigned)e->build_us,
                     (unsigned)e->hits, (unsigned)e->misses, k_owner[i]);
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
