// nc_cache_tbl.h — 統一快取「狀態表＋狀態管理器核心」。
//
// 角色（2026-12-14）：由 Phase A 嘅「只記錄＋診斷」擴展成**統一狀態管理核心**：
//   · 一張固定 7-slot 表：名字＋owner 寫死喺 .c，唔可以由呼叫端加／改。
//   · 每個 slot 有：state（EMPTY／VALID／STALE／DEFAULT）、key（輸入 hash／gen）、
//     gen（版本號；每次 publish +1）、build_us、hit／miss、bytes、data（owner 提供嘅
//     RAM 指標／handle；本模組唔解讀佢）。keyed-set（px_layout）另有 KV 表。
//   · **寫入權**：每個 slot 只有一個 owner（見 slot_owner_id）；其他 owner publish
//     會被拒 + 計 denied。這就係「單一 writer」嘅機器閘。
//   · **失效**：任何知道來源有變嘅人可以 mark_stale；owner 用 needs_rebuild()
//     決定要唔要重建，成功 publish 後自動恢復 VALID、gen +1。
//   · **搜尋**：owner 可登記 lookup ops（find／at／count）；所有人經
//     nc_cache_tbl_find／at／count 搜，唔使各自去摸 owner 嘅 array。
//   · status cache JSON（status_put_cache）＋ host 測試。
//
// ⚠ 命名：本檔以前叫 `nc_cache.h`，同既有 `sys/nc_cache`（NCRED representation
//   cache：nc_cache_load／save／drop）撞名 → 本模組叫 `cache_tbl`／`nc_cache_tbl_*`。
//
// 紀律：
//   · 本模組唔會自己讀檔、唔會 parse、唔會代 owner build；build 永遠由 owner 做。
//   · 高階 typed facade／domain 搜尋（cfg／pixel／mode／ui／file index）住
//     `sys/state_mgr`（nc_state_mgr_*）；本模組只係核心表，任何組件都可以用。
//   · 跨任務寫入＋decode 讀 status：欄位 32-bit 對齊；status 係診斷用途，唔保證
//     整筆一致（要一致性將來再加 seqlock）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NC_CACHE_TBL_KV_MAX 16   // px_layout keyed-set 上限（同時記住幾多個 key）

typedef enum {
    NC_CACHE_TBL_CFG = 0,          // /data/config/*.json（owner：boot）
    NC_CACHE_TBL_UI_PAGES,         // /data/ui/pages/*.json（owner：lvgl）
    NC_CACHE_TBL_PX_ASSETS,        // /data/pixel 四層（owner：pixel_paint — 實際 loader）
    NC_CACHE_TBL_PX_MODE_CATALOG,  // 模式目錄（owner：mode — 寫入者）
    NC_CACHE_TBL_PX_NAMES,         // 名字字典（owner：pixel_paint）
    NC_CACHE_TBL_PX_LAYOUT,        // layout 表（owner：pixel_paint；keyed-set）
    NC_CACHE_TBL_RES_INDEX,        // NCMANIF 檔案索引（owner：file_action）
    NC_CACHE_TBL_SLOT_N,
} nc_cache_tbl_slot_t;

typedef enum {
    NC_CACHE_TBL_EMPTY = 0,        // 未建立（開機）
    NC_CACHE_TBL_VALID,            // 可用（hash／gen 對得上）
    NC_CACHE_TBL_STALE,            // 有變更、未重建（舊值仍可讀，owner 要重建）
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
    NC_CACHE_TBL_OWNER_TEST,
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
void nc_cache_tbl_on_path_changed(const char *path);

// ── 基本屬性 ──
const char *nc_cache_tbl_slot_name(nc_cache_tbl_slot_t slot);
const char *nc_cache_tbl_slot_owner(nc_cache_tbl_slot_t slot);       // 字串（status 用）
nc_cache_tbl_owner_t nc_cache_tbl_slot_owner_id(nc_cache_tbl_slot_t slot);
const char *nc_cache_tbl_owner_name(nc_cache_tbl_owner_t owner);
const char *nc_cache_tbl_state_name(nc_cache_tbl_state_t st);

// ── 寫入（owner only）──
// publish：成功回新 gen（>0）；slot／owner 錯 → 0（並計 denied）。
// gen=0 → 自動 gen+1；否則用 caller 指定（通常 0）。
// state 只收 VALID／DEFAULT；要報 STALE 用 mark_stale。
uint32_t nc_cache_tbl_publish(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner,
                              nc_cache_tbl_state_t state, uint32_t key, uint32_t gen,
                              uint32_t build_us, const void *data, size_t bytes);

// 失效：任何知道來源改變嘅人可以叫；VALID → STALE（保留舊值／data）；
// EMPTY／DEFAULT 唔會變 STALE。回傳有冇由 VALID 轉 STALE。
bool nc_cache_tbl_mark_stale(nc_cache_tbl_slot_t slot, const char *why);

// owner 查自己 slot 要唔要重建（EMPTY／STALE／DEFAULT → true；VALID → false）。
bool nc_cache_tbl_needs_rebuild(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner);

// 清空（測試／徹底重置）；owner 限定。
bool nc_cache_tbl_clear(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner);

// keyed-set（px_layout 用）：同一 slot 多個 key。
// kv_publish：owner only；新增／更新一個 key；slot state 變 VALID、gen+1。
// 回傳新 gen；0 = 失敗（owner／slot／滿）。
uint32_t nc_cache_tbl_kv_publish(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner,
                                 uint32_t key, const void *data, size_t bytes);
// kv_get：搵到 → slot hits++、回 data；搵唔到 → misses++、回 NULL。
const void *nc_cache_tbl_kv_get(nc_cache_tbl_slot_t slot, uint32_t key, uint32_t *gen_out);
uint32_t nc_cache_tbl_kv_count(nc_cache_tbl_slot_t slot);
bool nc_cache_tbl_kv_clear(nc_cache_tbl_slot_t slot, nc_cache_tbl_owner_t owner);
bool nc_cache_tbl_kv_key_at(nc_cache_tbl_slot_t slot, uint32_t idx, uint32_t *key_out);

// ── 統一檔案索引（cache 檔自動入 NCMANIF，唔使手動 FILE_SCAN）──
// owner 建立／更新 cache 檔之後叫 nc_cache_tbl_note_file(path)（傳 /cache/... 或
// /data/cache/... 都得）。file_action 註冊 hook，將路徑排入 NCMANIF SET；
// hook 未註冊前嘅 note 會暫存（最多 4 條），註冊時補送。
// present=true：cache 檔新建／更新（NCMANIF SET）；present=false：cache 檔被刪除
// （NCMANIF DEL；例如 layout 清理／LRU 修剪），令 file index 唔會留 ghost entry。
typedef void (*nc_cache_tbl_file_hook_t)(const char *logical_path, bool present);
void nc_cache_tbl_set_file_hook(nc_cache_tbl_file_hook_t hook);
void nc_cache_tbl_note_file(const char *path);
void nc_cache_tbl_forget_file(const char *path);

// ── 讀取／搜尋（任何組件）──
// get：回 owner 嘅 data；state VALID → hits++；STALE → misses++（仍回舊 data，
//      stale-while-revalidate；owner 應該盡快 rebuild）；EMPTY／DEFAULT → misses++、NULL。
const void *nc_cache_tbl_get(nc_cache_tbl_slot_t slot, uint32_t *gen_out);
// 無統計 peek（facade／診斷／主機 boot 期間用）。
const void *nc_cache_tbl_peek(nc_cache_tbl_slot_t slot, nc_cache_tbl_state_t *st_out,
                              uint32_t *key_out, uint32_t *gen_out, size_t *bytes_out);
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

// 相容 Phase A 嘅低階記錄 API（唔經 owner 閘；新 code 用 publish）。
// note：只改 state／key／us；gen 不變。hit／miss：加計數。
void nc_cache_tbl_note(nc_cache_tbl_slot_t slot, nc_cache_tbl_state_t st,
                       uint32_t key, uint32_t us);
void nc_cache_tbl_hit(nc_cache_tbl_slot_t slot);
void nc_cache_tbl_miss(nc_cache_tbl_slot_t slot);

// 測試用：清空全部（含 ops／KV／統計）。
void nc_cache_tbl_reset_all(void);

// status 區塊（自己寫 `"cache":{...}`，跟 main.c 的 status_put_* 契約）。
// 回傳寫入 byte 數；cap 不夠回 0。
size_t nc_cache_tbl_status_json(char *buf, size_t cap);

#ifdef __cplusplus
}
#endif
