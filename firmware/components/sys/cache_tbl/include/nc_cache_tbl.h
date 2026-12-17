// nc_cache_tbl.h — 統一快取「狀態登記 + 查詢 dispatch registry」（final v2）。
//
// 角色（2026-12-15）：
//   · 呢個模組**唔係 cache owner**：唔持有 data、唔讀寫檔、唔 parse、唔做 GC、
//     唔代 owner build／rebuild、唔提供跨任務鎖。
//   · 一張固定 7-slot 表：名字＋owner 寫死喺 .c，唔可以由呼叫端加／改。
//   · 每個 slot 有：state（EMPTY／VALID／STALE／DEFAULT）、key（診斷用輸入 hash）、
//     gen（版本號；每次 publish +1）、build_us、hit／miss、bytes、denied；另可登記
//     lookup ops（find／at／count）畀所有人經 manager 查 owner 資料。
//   · **寫入權**：每個 slot 只有一個 owner（見 slot_owner_id）；其他 owner publish／
//     clear／set_lookup 會被拒 + 計 denied。呢個只係「邏輯角色」閘，唔係 task ownership：
//     同一個 owner 可以有多個 task 寫（例如 mode catalog）；caller 要自己同步。
//   · **失效**：任何知道來源有變嘅人可以 mark_stale（或經 on_path_changed 前綴映射）。
//     Owner 自己決定要唔要 rebuild / 幾時 publish；manager 唔會代做。
//   · **搜尋**：owner 登記 lookup ops；所有人經 nc_cache_tbl_find／at／count 查。
//     Lookup 回傳嘅 pointer 係 owner 嘅 data，生命周期由 owner 管。
//   · **診斷**：status cache JSON；跨任務冇 lock／seqlock，唔保證整筆一致。
//   · **檔案索引**：owner 寫完／刪完 cache 檔叫 note_file／forget_file；file_action
//     註冊 hook 接收（未註冊前暫存 ring，容量 NOTE_MAX）。
//
// ⚠ 命名：本檔以前叫 `nc_cache.h`，同既有 `sys/nc_cache`（NCRED representation
//   cache：nc_cache_load／save／drop）撞名 → 本模組叫 `cache_tbl`／`nc_cache_tbl_*`。
//
// 紀律：
//   · 本模組唔會自己讀檔、唔會 parse、唔會代 owner build；build 永遠由 owner 做。
//   · 高階 typed facade／domain 查詢住各 domain（cfg／pixel／mode／ui／file_action）；
//     佢哋經呢張表登記 lookup ops，唔使各自再 expose 一套 status。
//   · 唔好再為「方便」加 data／get／KV：owner data 點樣生存由 owner 負責；manager 只
//     登記狀態。要 cache 真正統一，應該由持久化／index service 做，唔係塞入呢張表。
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
    NC_CACHE_TBL_PX_ASSETS,        // /data/pixel 四層（owner：pixel_paint — 實際 loader）
    NC_CACHE_TBL_PX_MODE_CATALOG,  // 模式目錄（owner：mode — 寫入者）
    NC_CACHE_TBL_PX_NAMES,         // 名字字典（owner：pixel_paint）
    NC_CACHE_TBL_PX_LAYOUT,        // 最新 layout 表（owner：pixel_paint；內容 hash key）
    NC_CACHE_TBL_RES_INDEX,        // NCMANIF 檔案索引（owner：file_action）
    NC_CACHE_TBL_SLOT_N,
} nc_cache_tbl_slot_t;

typedef enum {
    NC_CACHE_TBL_EMPTY = 0,        // 未建立（開機）／已 clear
    NC_CACHE_TBL_VALID,            // 可用
    NC_CACHE_TBL_STALE,            // 來源有變、未重建（owner 要自己 rebuild）
    NC_CACHE_TBL_DEFAULT,          // 用出廠預設（損毀／冇檔又冇 cache）
} nc_cache_tbl_state_t;

typedef enum {
    NC_CACHE_TBL_OWNER_NONE = 0,
    NC_CACHE_TBL_OWNER_BOOT,
    NC_CACHE_TBL_OWNER_LVGL,
    NC_CACHE_TBL_OWNER_PIXEL_PAINT,
    NC_CACHE_TBL_OWNER_PIXEL_EFFECT,
    NC_CACHE_TBL_OWNER_MODE,
    NC_CACHE_TBL_OWNER_FILE_ACTION,
    NC_CACHE_TBL_OWNER_STATE,
    NC_CACHE_TBL_OWNER_SCHED,
    NC_CACHE_TBL_OWNER_TEST,
    NC_CACHE_TBL_OWNER_TFT,        // TFT 面板 cache（tft.ncst；boot 由 tft_cache 打包）
    NC_CACHE_TBL_OWNER_N,
} nc_cache_tbl_owner_t;

// 搜尋 ops：owner 登記之後，所有人經 manager 搜（唔使識 owner 內部結構）。
// kind 由 domain 定義（例：pixel 0=mode、1=map；UI 0=page；file 0=path）。
typedef struct {
    const void *(*find)(uint32_t kind, const char *query, void *ctx);
    const void *(*at)(uint32_t kind, uint32_t index, void *ctx);
    uint32_t (*count)(uint32_t kind, void *ctx);
    void *ctx;
} nc_cache_tbl_lookup_t;

// 路徑變更觸發（file_action manq 用）：按前綴 mark_stale 相關 slot。
// 同時支援 exact 根路徑（/pixel、/ui、/config）同 /data/... 變體。
void nc_cache_tbl_on_path_changed(const char *path);

// ── 基本屬性 ──
const char *nc_cache_tbl_slot_name(nc_cache_tbl_slot_t slot);
const char *nc_cache_tbl_slot_owner(nc_cache_tbl_slot_t slot);       // 字串（status 用）
nc_cache_tbl_owner_t nc_cache_tbl_slot_owner_id(nc_cache_tbl_slot_t slot);
const char *nc_cache_tbl_owner_name(nc_cache_tbl_owner_t owner);
const char *nc_cache_tbl_state_name(nc_cache_tbl_state_t st);

// ── 寫入（owner only）──
// publish：成功回新 gen（>0）；slot／owner 錯 → 0（並計 denied）。
// gen=0 → 自動 gen+1（wrap 跳 0）；否則用 caller 指定（通常 0）。
// state 只收 VALID／DEFAULT；要報 STALE 用 mark_stale。
// bytes 係診斷用（例如 cache payload bytes／項目數）；manager 唔解讀。
uint32_t nc_cache_tbl_publish(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner,
                              nc_cache_tbl_state_t state, uint32_t key, uint32_t gen,
                              uint32_t build_us, size_t bytes);

// 失效：任何知道來源改變嘅人可以叫；VALID → STALE（保留舊 metadata；
// owner 自己決定 rebuild）；EMPTY／DEFAULT 唔會變 STALE。回傳有冇由 VALID 轉 STALE。
bool nc_cache_tbl_mark_stale(nc_cache_tbl_slot_t slot, const char *why);

// 清空（owner 限定）：→ EMPTY；保留 gen／hit／miss／denied／stale_events／lookup ops。
bool nc_cache_tbl_clear(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner);

// ── 讀取（任何組件）──
nc_cache_tbl_state_t nc_cache_tbl_state(nc_cache_tbl_slot_t slot);
uint32_t nc_cache_tbl_gen(nc_cache_tbl_slot_t slot);
uint32_t nc_cache_tbl_key(nc_cache_tbl_slot_t slot);
size_t   nc_cache_tbl_bytes(nc_cache_tbl_slot_t slot);

// 搜尋 ops（owner only）。成功回 true。
bool nc_cache_tbl_set_lookup(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner,
                             const nc_cache_tbl_lookup_t *ops);
const void *nc_cache_tbl_find(nc_cache_tbl_slot_t slot, uint32_t kind, const char *query);
const void *nc_cache_tbl_at(nc_cache_tbl_slot_t slot, uint32_t kind, uint32_t index);
uint32_t nc_cache_tbl_count(nc_cache_tbl_slot_t slot, uint32_t kind);

// ── 統一檔案索引（cache 檔自動入 NCMANIF，唔使手動 FILE_SCAN）──
// owner 建立／更新 cache 檔之後叫 nc_cache_tbl_note_file(path)（傳 /cache/... 或
// /data/cache/... 都得）。file_action 註冊 hook，將路徑排入 NCMANIF SET；
// hook 未註冊前嘅 note 會暫存（capacity 16，真正 16 格；滿咗丟最舊，計入 note_drops）。
// present=true：cache 檔新建／更新（NCMANIF SET）；present=false：cache 檔被刪除
// （NCMANIF DEL；例如 layout 清理／LRU 修剪），令 file index 唔會留 ghost entry。
typedef void (*nc_cache_tbl_file_hook_t)(const char *logical_path, bool present);
void nc_cache_tbl_set_file_hook(nc_cache_tbl_file_hook_t hook);
void nc_cache_tbl_note_file(const char *path);
void nc_cache_tbl_forget_file(const char *path);
uint32_t nc_cache_tbl_note_drops(void);   // hook 註冊前 ring 丟棄數（診斷／測試）

// 測試用：清空全部 slot＋pending note ring；保留已註冊 hook。
void nc_cache_tbl_reset_all(void);

// status 區塊（自己寫 `"cache":{...}`，跟 main.c 的 status_put_* 契約）。
// 回傳寫入 byte 數；cap 不夠回 0。
size_t nc_cache_tbl_status_json(char *buf, size_t cap);

#ifdef __cplusplus
}
#endif
