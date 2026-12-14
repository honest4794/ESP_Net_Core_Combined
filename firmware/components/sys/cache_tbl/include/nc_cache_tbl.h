// nc_cache_tbl.h — 統一快取「狀態表」（Phase A：只登記狀態＋診斷，唔改任何讀取路徑）。
//
// 為什麼要有它：pixel／UI／config 各有快取，但一直冇一張表講清楚
// 「而家每個快取係咩狀態、對應邊個輸入 hash、上次建立用咗幾耐」。
// 本 component 只做三件事：
//   · 一張固定 slot 表（名字＋owner 寫死喺 .c，唔可以由呼叫端加）
//   · 記錄 API（note／hit／miss）
//   · status JSON（status cache）
//
// ⚠ 命名：本檔以前叫 `nc_cache.h`，同**既有**的 `sys/nc_cache`（representation
//   artifact cache：nc_cache_load／save／drop，NCRED 檔案格式）撞名。兩個
//   component 都喺 include path 上，同名 header 會令編譯器揀錯檔 —— 所以
//   本模組改名 `cache_tbl`／`nc_cache_tbl_*`，同 rep cache 分開。
//
// 紀律：
//   · 本模組唔會自己讀檔、唔會自己 parse、唔會代任何 owner build；
//     build 永遠由各 slot 嘅 owner 做（見 slot_owner），本模組只係記錄結果。
//   · 狀態機：EMPTY → VALID ⇄ STALE → DEFAULT（Phase B/C 才由 owner 真正驅動）。
//   · 跨任務寫入（boot／paint）＋ decode 任務讀；欄位係 32-bit 對齊寫入，
//     status 係診斷用途，唔保證整筆一致（未來要一致性再加 seqlock）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NC_CACHE_TBL_CFG = 0,          // /data/config/*.json（owner：boot）
    NC_CACHE_TBL_UI_PAGES,         // /data/ui/pages/*.json（owner：lvgl）
    NC_CACHE_TBL_PX_ASSETS,        // /data/pixel 四層（owner：pixel_effect）
    NC_CACHE_TBL_PX_MODE_CATALOG,  // 模式目錄（派生自 PX_ASSETS）
    NC_CACHE_TBL_PX_NAMES,         // 名字字典（派生自 PX_ASSETS）
    NC_CACHE_TBL_PX_LAYOUT,        // layout 表（owner：pixel_paint；keyed-set）
    NC_CACHE_TBL_RES_INDEX,        // NCMANIF 檔案索引（owner：file_action）
    NC_CACHE_TBL_SLOT_N,
} nc_cache_tbl_slot_t;

typedef enum {
    NC_CACHE_TBL_EMPTY = 0,        // 未建立（開機）
    NC_CACHE_TBL_VALID,            // 可用（hash 對得上／缺檔但有 cache）
    NC_CACHE_TBL_STALE,            // 有變更、未重建
    NC_CACHE_TBL_DEFAULT,          // 用出廠預設（損毀／冇檔又冇 cache）
} nc_cache_tbl_state_t;

// 記錄一個 slot 嘅狀態。key = 輸入 hash 或 gen（0 = 未提供）；us = 今次建立耗時。
void nc_cache_tbl_note(nc_cache_tbl_slot_t slot, nc_cache_tbl_state_t st,
                       uint32_t key, uint32_t us);
// 命中／未命中計數（診斷用，唔改狀態）。
void nc_cache_tbl_hit(nc_cache_tbl_slot_t slot);
void nc_cache_tbl_miss(nc_cache_tbl_slot_t slot);

const char *nc_cache_tbl_slot_name(nc_cache_tbl_slot_t slot);
const char *nc_cache_tbl_slot_owner(nc_cache_tbl_slot_t slot);
const char *nc_cache_tbl_state_name(nc_cache_tbl_state_t st);

// status 區塊（自己寫 `"cache":{...}`，跟 main.c 的 status_put_* 契約）。
// 回傳寫入 byte 數；cap 不夠回 0。
size_t nc_cache_tbl_status_json(char *buf, size_t cap);

#ifdef __cplusplus
}
#endif
