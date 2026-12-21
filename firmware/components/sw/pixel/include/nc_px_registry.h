// nc_px_registry.h — 靜態 capability registry：效果實作／數值產生器類型 + 參數 schema。
//
// 呢個係「有咩 types、每個要咩輸入」嘅註冊表，唔係實際資產（breathe 等）或 live values。
// 每次開機寫 /data/cache/effect_registry.json（內容固定，唔跟載入／播放變）。
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// 完整 JSON 文字（constant，唔使 caller free）。
const char *nc_px_registry_json(void);
// 寫檔：atomic tmp→rename；同現有內容一樣就唔重寫。
esp_err_t nc_px_registry_write(const char *path);

#ifdef __cplusplus
}
#endif
