// nc_cache_dict.h — 統一 cache key 字典（NCDICT，shared key dictionary）。
//
// 角色（2026-12-15 Option A）：
//   · 所有 cache 類型共用一個持久化 key 字典：`(kind, id)` → 屬性＋payload 位置。
//   · kind 係「屬性／類型」（cfg／state／store／UI／schedule／modes／names／
//     manifest／layout／mode metadata…）；id 係該類型內 ID（layout＝mode_id）。
//   · 固定項（cfg／state／store／ui_registry／schedule／modes／names／manifest）
//     寫死喺 firmware（PREDECLARED）、唔使 scan；payload 係固定 `.ncst` 檔。
//   · 動態項（layout／mode metadata…）由 owner discover／incremental 更新；
//     字典持久化，開機讀返，唔使每次全掃。
//   · **payload 一律 `.ncst`**、ID-addressed；字典唔再用 `.ncc` content-key 檔名。
//   · 字典只保管 key metadata／payload 位置／屬性，唔保管 payload bytes；
//     build／validate／atomic write 由 owner 負責（cache_tbl 仍然係狀態查詢表，
//     呢個 dictionary 係共用 key index）。
//
// 檔案：`<cache_dir>/keys.ncst`（firmware `/data/cache/keys.ncst`）；NCDICT v1。
// 注意：keys.ncst 自己係 index，唔入 NCMANIF（同 manifest 一樣）；WebMaster
// `/api/cache` 直接下載佢。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "nc_cache_tbl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NC_CACHE_DICT_DIR_DEFAULT   "/data/cache"
#define NC_CACHE_DICT_FILE          "keys.ncst"
#define NC_CACHE_DICT_PATH_DEFAULT  "/data/cache/keys.ncst"
#define NC_CACHE_DICT_VER           1u
#define NC_CACHE_DICT_HDR_SIZE      32u
#define NC_CACHE_DICT_REC_SIZE      84u
#define NC_CACHE_DICT_MAX_ENTRIES   1024u
#define NC_CACHE_DICT_PAYLOAD_MAX   32u

// ── key 類型（屬性）────────────────────────────────────────────────────
// 小型 enum；實際 payload 由 magic/version 再分辨（NCCFGC／NCSTATE／NCSTORE／
// NCRED／NCSCHED／NCMODES／NCNAMES／NCMANIF／NCLAYOUT）。
typedef enum {
    NC_CACHE_KIND_NONE = 0,
    NC_CACHE_KIND_CFG = 1,          // cfg.ncst             fixed
    NC_CACHE_KIND_STATE,            // state.ncst           fixed
    NC_CACHE_KIND_STORE,            // store.ncst           fixed, PINNED/AUTHORITATIVE
    NC_CACHE_KIND_UI_REGISTRY,      // ui_registry.ncst     fixed
    NC_CACHE_KIND_SCHEDULE,         // schedule.ncst        fixed
    NC_CACHE_KIND_MODE_CATALOG,     // modes.ncst           fixed
    NC_CACHE_KIND_NAME_DICT,        // names.ncst           fixed
    NC_CACHE_KIND_FILE_INDEX,       // manifest.ncst        fixed, INDEX
    NC_CACHE_KIND_LAYOUT,           // layout_<mode_id:04x>.ncst dynamic, EVICTABLE
    NC_CACHE_KIND_MODE,             // mode metadata (id=mode_id; no payload) dynamic
    NC_CACHE_KIND_TFT,              // tft.ncst             fixed；boot 由 /data/tft/<ID>.json 打包
    NC_CACHE_KIND_MAX,
} nc_cache_kind_t;

// entry flags（attribute bits）。
enum {
    NC_CACHE_F_PREDECLARED  = 1u << 0,   // firmware 預先設定、唔使 scan；唔可以 remove
    NC_CACHE_F_PINNED       = 1u << 1,   // 唔可以 evict／delete（例：store）
    NC_CACHE_F_DYNAMIC      = 1u << 2,   // per-ID dynamic（例：layout／mode）
    NC_CACHE_F_EVICTABLE    = 1u << 3,   // LRU 可以清（layout）
    NC_CACHE_F_AUTHORITATIVE= 1u << 4,   // 權威用家資料（非 derived）
    NC_CACHE_F_INDEX        = 1u << 5,   // 索引檔（manifest）
    NC_CACHE_F_DERIVED      = 1u << 6,   // 派生 cache（可由來源重建）
};

// MODE entry attr 約定（其他 kind 暫時 0）：
//   attr[0] = name_id
//   attr[1] = mapping_id（map name id；冇 map = BAD_ID / 0）
//   attr[2] = assets_hash（該 mode 引用 assets 的內容 hash；未知 = 0）
//   attr[3] = layout content key（未知／未建 = 0）
#define NC_CACHE_MODE_ATTR_NAME_ID     0u
#define NC_CACHE_MODE_ATTR_MAPPING_ID  1u
#define NC_CACHE_MODE_ATTR_ASSETS_FP   2u
#define NC_CACHE_MODE_ATTR_LAYOUT_KEY  3u

typedef struct {
    nc_cache_kind_t      kind;
    uint16_t             flags;
    nc_cache_tbl_owner_t owner;
    nc_cache_tbl_state_t state;
    uint8_t              payload_ver;   // payload 格式版本（0=未知）
    uint32_t             id;
    uint32_t             source_fp;     // 來源指紋（layout = content key）
    uint32_t             payload_size;  // payload 檔 bytes（0 = 冇／未知）
    uint32_t             payload_crc;   // payload CRC32（0 = 未計）
    uint32_t             gen;           // 每次 update +1
    uint32_t             built_us;
    uint32_t             updated_ms;    // uptime ms（診斷）
    uint32_t             attr[4];
    char                 payload[NC_CACHE_DICT_PAYLOAD_MAX]; // basename（"" = 冇 payload）
} nc_cache_dict_entry_t;

// ── lifecycle ──
// init：載入（或建立）<cache_dir>/keys.ncst；seed fixed descriptors；refresh fixed
// （stat payload → VALID/EMPTY）。cache_dir NULL/"" = /data/cache。
// 損壞／版本唔夾 → 重建（保留可重建 cache 原則，dynamic entries 由 owner 重新 discover）。
esp_err_t nc_cache_dict_init(const char *cache_dir);
bool nc_cache_dict_ready(void);
const char *nc_cache_dict_dir(void);
const char *nc_cache_dict_path(void);

// ── lookup（唯讀；pointer 有效直到下一次 mutation／init）──
uint32_t nc_cache_dict_total(void);
const nc_cache_dict_entry_t *nc_cache_dict_find(nc_cache_kind_t kind, uint32_t id);
const nc_cache_dict_entry_t *nc_cache_dict_at(uint32_t index);
uint32_t nc_cache_dict_count_kind(nc_cache_kind_t kind);
const nc_cache_dict_entry_t *nc_cache_dict_at_kind(nc_cache_kind_t kind, uint32_t index);
const char *nc_cache_dict_kind_name(nc_cache_kind_t kind);
const char *nc_cache_dict_owner_name(nc_cache_tbl_owner_t owner);
const char *nc_cache_dict_state_name(nc_cache_tbl_state_t state);
const char *nc_cache_dict_flag_name(uint16_t flag);

// 取自 dictionary entry（或 fixed/default 命名規則）的 payload full path。
// 唔會創建；entry 冇 payload 時回 false。
bool nc_cache_dict_payload_path(nc_cache_kind_t kind, uint32_t id, char *out, size_t cap);
// 預設 payload basename（fixed table 或 layout_<id:04x>.ncst）；未知 kind＝false。
bool nc_cache_dict_default_payload(nc_cache_kind_t kind, uint32_t id, char *out, size_t cap);

// ── mutation（自動保存 keys.ncst；回 false = 參數錯／固定項／容量／save 失敗）──
// touch：更新已存在 entry 的 source_fp／payload_ver／state／payload_crc；
//        payload_size 由 stat payload 得出；gen++、updated_ms 更新；會自動 save。
bool nc_cache_dict_touch(nc_cache_kind_t kind, uint32_t id, uint32_t source_fp,
                         uint8_t payload_ver, nc_cache_tbl_state_t state,
                         uint32_t payload_crc);
// upsert：新增／更新一條 entry（dynamic 為主；fixed 只准 update metadata，
//         flags／owner／payload 跟 firmware descriptor）。gen 由模組遞增。
bool nc_cache_dict_upsert(const nc_cache_dict_entry_t *e);
// remove：只准 dynamic／非 PINNED；delete_payload=true 會 unlink payload 並
//         forget_file → manifest DEL；fixed entry 回 false。
bool nc_cache_dict_remove(nc_cache_kind_t kind, uint32_t id, bool delete_payload);
bool nc_cache_dict_mark_stale(nc_cache_kind_t kind, uint32_t id);
// refresh_fixed：stat 全部 fixed payload → VALID／EMPTY、payload_size；save if changed。
bool nc_cache_dict_refresh_fixed(void);
bool nc_cache_dict_save(void);

// host test only：清空 RAM entry（唔刪檔）。
void nc_cache_dict_reset_for_test(void);

#ifdef __cplusplus
}
#endif
