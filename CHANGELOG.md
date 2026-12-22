# Changelog

## v0.1.0 — 2026-12-22（first developer preview）

第一個公開版本。定位係 **developer preview**：可以上板試 NC4、pixel／NCE、TFT 同 WebMaster，
但未達 production／可外網嘅安全與可靠性要求。

### 支援

- 主要發佈映像：**ESP32-S3-Matrix**（default project，release）。
- 原始碼支援 ESP32-S3／P4／C3 共 14 個 default project；除 Matrix 外，
  其他板未逐一完成 v0.1.0 出貨驗收，當 experimental。
- ESP-IDF **v6.1.1**。

### 主要內容

- NC4 多 transport 通訊核心：USB CDC／USJ、UART、TCP／UDP／WS 等；分核解碼、buffer 契約、OTA 原語。
- Pixel pipeline：效果 → 抖動／配對 → 編碼 → 推送；I80／SPI／RMT 後端；零拷貝 ring。
- NCE／NCM／WAMR 已入 S3 release；`tasks.json` build-time task 開關。
- TFT descriptor→cache 流程、LVGL UI、WebMaster 工作臺、matrix-dvd8 完整 example。
- 47 支 host tests、WebMaster pytest、status 分頁；fresh-clone 驗證；CI workflow 待加。

### 已知限制

- **v0.1.0 全部 default project 已改回單 decoder（`decode0`）**：包括 S3 Mini-Nano／N16R8、
  P4 ETH／NANO／WIFI6-DB。`decode1` 只保留 code／opt-in；若自行開啟，雙 decoder 並行下的
  handler shared-static 限制見 [`docs/03_notes/dual-decoder-reentrancy.md`](docs/03_notes/dual-decoder-reentrancy.md)。
- 安全：network link 冇認證／TLS；OTA 只驗完整性、無 Secure Boot 簽章、無 rollback；
  換 image 會 factory reset `/data`。**只可以喺可信 lab 用，唔好放上網**。
- 可靠性：TLSF heap corruption／`rst=4` 仍有 OPEN 個案；熱上載 12 檔可能 timeout／panic，
  example 用「清 .nce → reboot → 上載 → reboot」避開。
- 0xF06B SHOWFRAME 連續回覆邊界喺非 default px 數有隱患（~313–315 px 配長 mode name）。
- 文件：README／build guide 已做一輪快修，但歷史 status 仍有大量舊連結同舊事；`main.c` 仍係 monolith。

### 升級

- v0.1.0 由 clean tree build：`ESP32-S3-Matrix` release image 1,054,032 B。
- 換 image 會 factory reset `/data`（config／pixel 資產／cache／WiFi 憑證）；**升級前先備份**。
- SHA-256、實際 `fw`／`app` 值見 GitHub Release v0.1.0。
