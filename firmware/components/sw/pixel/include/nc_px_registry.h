// nc_px_registry.h — 靜態 capability registry：效果實作／數值產生器類型 + 參數 schema。
//
// 呢個係「有咩 types、每個要咩輸入」嘅註冊表，唔係實際資產（breathe 等）或 live values。
// 每次開機寫 /data/cache/effect_registry.ncst（NCRED buffer：32 B header＋JSON payload；
// 內容固定，唔跟載入／播放變）。
#pragma once

#include <stdint.h>

#include "esp_err.h"
#include "nc_px_catalog.h"

#ifdef __cplusplus
extern "C" {
#endif

// 完整 JSON 文字（constant，唔使 caller free）。
const char *nc_px_registry_json(void);
// 用 nc_cache_save 寫 NCRED buffer（CRC、.bak、atomic）；同現有 payload 一樣就唔重寫。
esp_err_t nc_px_registry_write(const char *path);

// 掃描後版本：k_registry_json（types + schemas）＋ runtime assets 目錄（effects.json
// 的 catalog）合成一份完整說明書；assets_json 由 caller 生成（例如 nc_px_catalog_build）。
// 回 caller free；NULL = OOM 或底座 JSON 唔合預期。
char *nc_px_registry_json_with_assets(const char *assets_json, uint32_t assets_n);

// 掃描後直接寫 /cache/effect_registry.ncst：caller 提供 .nce 自述 lookup（冇 NCM 可傳 NULL）。
// 內容（包括 assets）冇變就唔重寫；CRC／.bak／atomic 沿用 NCRED。
esp_err_t nc_px_registry_write_scan(const char *path, nc_px_cat_lookup_t get);

#ifdef __cplusplus
}
#endif
