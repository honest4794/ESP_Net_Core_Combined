// tft_cache.h — TFT descriptor 快取（2026-12-17）：/data/tft/*.json → /data/cache/tft.ncst
//
// 同其他 cache 一樣：owner 喺 boot 掃來源 JSON、打包 cache（atomic：tmp→bak→rename）；
// runtime loader **只讀 cache**。cache 一次過記住全部見過嘅 profile：
//   · 有 cache 之後，來源 <ID>.json 刪咗都照 boot（甚至可切換去已 cache 嘅另一型號）；
//   · 來源存在但改咗 → 比 CRC 後自動 rebuild 個 entry；新來源 → 加入 cache；
//   · 來源存在但壞 → 丟該 entry（active profile 壞＝明示失敗，唔會靜靜用舊 cache）；
//   · 冇來源、冇有效 cache entry → panel 唔存在（明示）。
// cache 檔格式：NCTFT ver 1（48 B header＋N 個 {profile, source_crc, json_len,
// json_crc, JSON} entries）。字典：NC_CACHE_KIND_TFT / "tft.ncst" / owner TFT。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

// profile 名（檔名 stem）：只准英數／底線／減號、1..23 字元；容忍輸入帶 ".json"。
bool nc_tft_profile_stem(const char *in, char *out, size_t cap);

// boot（nc_tft_install 開頭）呼叫：掃 NC_TFT_PANEL_DIR/*.json，同現有 cache merge、寫返；
// active profile 必須喺結果入面（來源有效或舊 cache 有）先回 ESP_OK。
esp_err_t nc_tft_cache_boot(const char *profile);

// loader 用：只讀 /data/cache/tft.ncst，搵返 profile 個 JSON（驗 header／CRC）。
bool nc_tft_cache_load(const char *profile, char *buf, size_t cap, size_t *len_out);
