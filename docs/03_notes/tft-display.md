# TFT 顯示：通用 SPI／QSPI 匯流排＋面板驅動＋LVGL（2026-12-05 落地）

> **用途**：解釋顯示子系統的分層、契約、配置形狀、量測與未做事項。
> **狀態（2026-12-17；FAT 來源＋cache 流程）**：型號全部由 **panel descriptor**（schema v2）驅動，
> **型號 class 層已移除**；firmware **唔打包任何 TFT 驅動**，**來源**係 FAT `/data/tft/<ID>.json`，
> boot 由 `tft_cache.c` 掃描／merge 打包成 **`/data/cache/tft.ncst`（NCTFT ver 1）**；**loader 只讀
> cache**（`src` 一律 `cache`）；有 cache 之後刪咗 `<ID>.json` 都照 boot；來源同 cache 都冇＝明示
> `panel <ID> 唔存在`。repo 型號庫只有 **`ports/TFT/`**（9 個）；出廠預置＝project
> `data/tft/<ID>.json`（**每次開機缺檔補回** seed 去 FAT；已有檔唔覆蓋）。
> **只有 ST7789 已上板**；ST7796（I80，本板冇 I80 面板）＋其餘 7 個＋QSPI 面板**未上板**（§8）。
> M1（驅動＋LVGL＋示波器外可驗的部分）已上板；**async DMA（S2b）與 RGB／DSI（S3）未做**。
> **相關**：[`tft-driver-unification.md`](../00_pm/tft-driver-unification.md)（2026-12-17 統一設計契約）、
> [`driver-config.md`](../02_guides/driver-config.md)（TFT 設定章 §2.5）、
> [`panel-descriptor-plan.md`](../00_pm/panel-descriptor-plan.md)（R1/R2/R4 分期）、
> [`tft-generic-architecture.md`](../00_pm/tft-generic-architecture.md)（S1–S5）、
> [`display-lvgl-plan.md`](../00_pm/display-lvgl-plan.md)（分期）、`firmware/components/ui/lvgl/README.md`（UI 設計正式版本；工具工作區 `web_tools/ui_design/`）。

---

## 0. TL;DR

> **2026-12-06 更新（R1/R2）**：面板層由 C `drv_tft` profile 表改成
> **`tft`＋文件化 panel descriptor**（`ports/_panels/*.json`）；
> **SPI／QSPI／I80 已走同一個 renderer**（I80 未實機驗，見 §5），RGB／DSI 只加 bus backend。
> 舊 `drv_tft` 已移除；新契約見 §2.2、§3 同 [`panel-descriptor-plan.md`](../00_pm/panel-descriptor-plan.md)。
>
> **2026-12-09 更新（S2a）**：`lvgl_task` 只做 LVGL＋頁面生產；**stage 鏈、panel submit、
> 背光全部搬入 `render_task` 的 display backend**（`nc_display_backend.c`）。兩個整頁
> job slot（PSRAM）令 stage／SPI 同 LVGL 下一頁重疊。真機頁率 +38%（status §7.743）。
>
> **2026-12-17 更新（TFT 驅動統一／R4；首版 embedded 設計）**：型號 class 層移除（`st7789.c`／
> `st7796.c`／`tft_class.c`／`nc_tft_class*`）；descriptor 升 **schema v2**（cumulative variants／
> `init_delay_ms`／`init_repeat`／`reset`／caps 64／40／16、JSON 16 KB、profile 23 字元（buffer 24））；
> 9 個 controller 全部文件化（當時：`ports/_panels` 2 內嵌＋`ports/_panel_lib` 7 型號庫）；切換＝
> `tools/panel_use.py`。**只有 ST7789 已上板**；ST7796（I80）＋7 個型號庫＋QSPI 未上板（§8）；
> 首版驗證見 status §7.786（**歷史**）。
>
> **2026-12-17 後續（用家定案：FAT 來源＋cache 流程）**：**冇 build-time embed、冇 fallback、冇雙目錄**。
> `/data/tft/*.json` 係**來源**；boot 時 `tft_cache.c` 掃描／merge 舊 cache → `/data/cache/tft.ncst`
> （NCTFT：多 profile；有 cache 後刪來源照 boot；來源改→rebuild；來源壞→丟 entry、active 壞＝明示
> 失敗）；**loader 只讀 cache**（`src` 一律 `cache`）。repo 型號庫只有 `ports/TFT/`；`TFT.profile`＝
> 檔名（JSON 冇 `id`；寫 `<ID>` 或 `<ID>.json` 都得，會 strip `.json`）；出廠預置＝project
> `data/tft/<ID>.json`（每次開機缺檔補回 seed 去 FAT；已有檔唔覆蓋）；舊
> `ports/_panels`／`ports/_panel_lib`／`tools/panel_pack.py`／`modules/lab/panel_*` 已刪。
> 設計契約見 [`tft-driver-unification.md`](../00_pm/tft-driver-unification.md)、驗證見 status §7.788。

- **四層（現況）**：`drv_spi`（匯流排）→ **`tft`**（panel descriptor v2＋init/window/draw＋
  stage 鏈）→ `lvgl_task`（LVGL／UI／頁面生產者）→ `render_task`（display backend：stage＋submit）。
- **線寬／協議自動**：由「bus 有幾條 data 線＋device 有冇 DC」決定；config 唔使揀 mode：
  | bus data 線 | DC | 行為 |
  |---|---|---|
  | 1 | 有 | 傳統 4-wire SPI：cmd 時 DC=0、param/data DC=1 |
  | 1 | 冇 | 純串流（燈鏈／sensor） |
  | 2/4/8 | 冇 | QSPI/OPI 面板協議：`0x02`+addr（cmd）、`0x32`+addr（RAMWR）、data 多線 |
- **driver 唔綁 LCD**：`drv_spi` 只識 bus／device／相位；`tft` 只識
  panel descriptor 同 backend ops；LVGL 在 `lvgl_task`。
- **面板命令序列係資料（文件）**：repo 型號庫 `ports/TFT/<ID>.json` → 上傳 FAT `/data/tft/<ID>.json`
  （**來源**）→ boot 由 `tft_cache.c` 打包 `/data/cache/tft.ncst`（**唯一 runtime 來源**；loader 只讀
  cache）；出廠預置 `ports/project/<chip>/<board>/data/tft/<ID>.json` 只係每次開機缺檔補回 seed 去
  FAT（已有檔唔覆蓋）。init／regs／variants 表（ST7789 variant 0–3 照舊專案真機值）；**型號 class
  層已移除**；換型號＝`tools/panel_use.py`（上傳來源＋改 `TFT.profile`（檔名）＋reboot）或手動上傳
  ＋改 JSON，唔使改驅動邏輯；**冇 embed／fallback**。
- **上板實測（2026-12-05／06 首次；歷史）**（Control-Panel-F、ST7789 240×320 橫屏）：`panel ST7789 320×240 rot90 MADCTL 0x60`、
  `draws` 持續增加、`fail/flush_fail=0`、45 s soak 0 panic／0 WDT。
  2026-12-06 R1 再驗：同一 firmware 用 FAT `/data/panels/ST7789.json` 改 `color_format`
  → `status display.fmt` 1→0（檔案驅動行為），刪檔 reboot 回復。
  2026-12-06 R2 再驗（host，冇 I80 硬件）：`renderer_test` 用 mock I80 backend＋`ST7796.json`
  跑同一 renderer（init／MADCTL／CASET-RASET／RAMWR／BE swap）71/71；
  `i80_backend_test` 驗 chunk（10 B → 4+4+2）、RAMWR 前導、timeout 22/22。
  **2026-12-17 首版（embedded 設計）驗證見 status §7.786（歷史）；FAT-only 來源版 §7.787（歷史）；
  cache 流程見 §7.788**；只有 ST7789 已上板；ST7796（I80）、其餘 7 個型號同 QSPI 未上板（§8）。

---

## 1. 檔案與責任

| 檔案 | 責任 | 唔應該做 |
|---|---|---|
| `firmware/components/driver/drv_spi/nc_spi_bus.c` `.h` | host install（1/2/4/8 data 自動）＋device（CS／DC）＋`cmd`／`frame` 多相位 transaction | 唔識面板／像素／LVGL |
| `drv_spi/nc_spi_drv.c` `.h` | 舊「同步送位元流」介面（LED 後端）＝新 bus 的相容層 | 唔好再加新功能（新代碼用 `nc_spi_bus.h`） |
| `firmware/components/sw/tft/tft.c` | `nc_tft_*`（install／init／window／draw／backlight／stats）；**所有總線共用**；schema v2 行為（reset 時序／`init_repeat`／`init_delay_ms`／cumulative variants）；boot 叫 `nc_tft_cache_boot()`，**loader 只讀 cache**（`nc_tft_cache_load()` → `/data/cache/tft.ncst`）；冇有效 cache＝明示 error；`src` 一律 `cache`；冇 fallback | 唔識 LVGL／UI／任務／具體總線；唔直接讀 `/data/tft/*.json` |
| `tft/tft_cache.c` `.h` | **TFT cache owner**：boot 掃 `/data/tft/*.json`（parse／normalize CRLF→LF／計 CRC）→ 同舊 cache merge → `/data/cache/tft.ncst`（NCTFT ver 1；多 profile；atomic tmp→bak→rename；內容一樣唔重寫）；寫成功 `note_file("/cache/tft.ncst")`；字典 fixed `tft`／owner `tft`；來源路徑變→mark STALE；提供 `nc_tft_cache_load()` | 唔識 panel 語義／LVGL／硬件；唔係 runtime fallback |
| `tft/tft_panel.c` | descriptor JSON → struct（純 cJSON，host test 可編；schema v1／v2） | 唔識硬件 |
| `tft/st7789.c`／`st7796.c`／`tft_class.c`／`nc_tft_class.h`（**已移除 2026-12-17**） | 舊型號 class 層（`class ST7789(TFT)` 等）；型號差異全部搬入 descriptor，加型號唔使改 C | 已唔喺樹入面；真係有「文件表達唔到」的 hook 才重新引入 |
| `tft/tft_ctrl_gpio.c` | 預設面板控制腳（RST／背光 GPIO／LEDC）；board 可換 expander／PMIC | 唔識面板協議 |
| `tft/tft_bus_spi.c` | SPI／QSPI backend（`nc_spi_bus`） | 唔識面板語義 |
| `tft/tft_bus_i80.c` | I80 backend（`nc_i80_drv`；分 chunk＋同步等 DMA） | 唔識面板語義 |
| `ports/TFT/<ID>.json` | **repo 型號庫**（9 個 controller：ST7789、ST7796、ST7735、GC9A01、GC9D01、ILI9341、NV3030B、RM67162、SH8601）；init／display regs／模式／variants（schema v2；**冇 `id`**） | ❌ 唔入 firmware；係上傳 FAT 嘅來源；唔准有腳位 |
| `ports/project/<chip>/<board>/data/tft/<ID>.json` | **出廠預置**（project seed；目前 CP-F／CP-F-ModeTest 放 `ST7789.json`）；build 時由 `tft_seed_gen.py` 入 seed 表，**每次開機缺檔補回** `/data/tft/<ID>.json`（已有檔唔覆蓋；該檔係 cache 嘅**來源**） | 只係 seed／來源，唔係 runtime fallback |
| 裝置 FAT `/data/tft/<ID>.json` | **來源**（boot 由 `tft_cache.c` 掃描／merge；有 cache 後可刪；刪咗都照 boot） | 唔係 runtime loader 直接讀嘅檔 |
| 裝置 FAT `/data/cache/tft.ncst` | **cache**（NCTFT ver 1；多 profile；**loader 唯一讀取對象**；`src=cache`）；由 `tft_cache.c` 建／重建 | 唔係來源；刪咗下次 boot 由來源重打包 |
| `tools/panel_use.py` | 切換型號一鍵工具（`--list`／`--profile`／上傳來源 FAT `/data/tft/<ID>.json`＋改 `driver.json:TFT`＋reboot＋`status display` 核 `src=cache`） | 唔屬 runtime |
| `tools/panel_check.py` | descriptor 驗證（schema v2／上限／`ports/TFT/`＋所有 project `data/tft/`；run_all gate） | — |
| `tools/tft_seed_gen.py` | build 時把 project `data/tft/*.json` 變 FAT seed 表（main／CMakeLists 呼叫）；冇 `data/tft/`＝空表 | 只係 FAT seed，唔係 runtime fallback |
| `tft/nc_disp_stage.c` `.h` | 顯示 stage 鏈（fmt／brightness／γ／overlay…；純 C） | 唔識面板／硬件 |
| `firmware/components/tasks/lvgl_task/` | LVGL init、UI、flush cb、頁 ring（2 個整頁 slot）＋queue、5 ms 節拍、status JSON | 唔直接改 pixel／NC4；**唔碰 panel／spi／i80／stage** |
| `firmware/components/tasks/render_task/nc_display_backend.c` | display backend：panel boot、stage 鏈、OSD overlay、背光、`nc_tft_submit`、亮度請求 | 唔識 LVGL／UI |
| `firmware/main/main.c` | B04 claim TFT 四支腳；status `cfg.act` 的 `tft` unit；status `display` weak block；每次開機（`seed_presets()`）缺檔補回 `/data/tft/*.json`（project seed／cache 來源；已有檔唔覆蓋） | 唔直接碰面板 |

**腳位 claim**：TFT 四支腳由 `wiring.json` 的 `TFT.GPIO` 提供，B04 用 owner `display` claim；
唔再放 `PIN.list`（2026-12-05 之前的形狀會撞 `hw_gpio` 的 `gpio` owner——第一次 enable PIN 時踩過）。

---

## 2. 契約

### 2.1 `nc_spi_bus_*`（面板與非面板共用）

```c
nc_spi_bus_install(&(nc_spi_bus_cfg_t){ .sck=21, .data={14,-1,...}, .n_data=1,
                                        .clock_hz=80000000, .mode=0 }, &bus);
nc_spi_dev_add(bus, &(nc_spi_dev_cfg_t){ .cs=11, .dc=12 }, &dev);
nc_spi_dev_cmd(dev, 0x2A, caset, 4);            // 命令＋參數（1-lane 用 DC 分相位；QSPI 用 0x02）
nc_spi_dev_frame(dev, 0x2C, rgb565_be, bytes);  // RAMWR＋像素（QSPI 用 0x32 前導＋多線）
nc_spi_dev_raw_tx(dev, bits, nbits);            // 燈鏈用：純位元流
```

- **同步語義**（M1）：`cmd`／`frame` 回來＝整筆送完、CS 已放。非同步 DMA（flush 與 render 重疊）
  係 M1b，契約會另加，唔會偷偷改語義。
- **CS 時序**：同一筆 command 的 cmd／params 用 `SPI_TRANS_CS_KEEP_ACTIVE` 夾住；最後一段放開；
  frame 前導＋分 chunk 資料一樣（單筆上限 32,768 B，會自動分 chunk）。
- **PSRAM buffer**：v6.1.1 的 `spi_master` 對 PSRAM tx buffer 會自動 `heap_caps` 搬內部 + memcpy；
  大幀（LVGL partial 25.6 KB）放 internal DMA，避免每次 copy。

### 2.2 `nc_tft_*`（渲染器；所有總線共用）

```c
// backend（每個總線一份；本例 SPI）
nc_tft_bus_spi_cfg_t sp = { .bus = { .sck=21, .data={14}, .n_data=1,
                                    .clock_hz=80000000, .mode=0 },
                           .dev = { .cs=11, .dc=12 } };
const nc_tft_bus_ops_t *bus;
void *bus_ctx;
nc_tft_bus_spi_install(&sp, &bus, &bus_ctx);

// renderer（panel descriptor 由 driver.json:TFT.profile 揀）
nc_tft_install(&(nc_tft_cfg_t){
    .panel_id = "ST7789", .bus = bus,
    .pin_rst = 13, .pin_bl = 10,
    .rotation = 90, .color_order = 0, .invert = 0, .init_variant = 0 });
nc_tft_init();                              // BL OFF→RST→descriptor init→全屏 window→全屏黑色首幀（仍 OFF）
nc_tft_backlight(true);                     // caller 確認黑色首幀完成後才開背光
nc_tft_draw_bitmap(x, y, w, h, rgb565);     // set_window + RAMWR + 像素（格式轉換）
nc_tft_set_window(x0,y0,x1,y1);             // CASET/RASET（+offset）
nc_tft_write_pixels(buf, bytes);            // RAMWR＋資料（partial flush）
```

- **descriptor ↔ backend 交叉核對**：transport kind／lanes／dc 同 backend 唔配就
  `ESP_ERR_INVALID_ARG`（唔會靜默用錯協議）。
- **MADCTL 只准一邊送**：renderer 按 rotation／color_order 算一次；UI 層唔准再送。
- **顏色**：LVGL native RGB565 LE；renderer 按 descriptor `color_format`
  （`RGB565_BE`／`LE`）做 swap。RGB888 暫未支援（明示 NOT_SUPPORTED）。
- **2026-12-20 開機次序**：render_task `on_start` → `nc_display_backend_boot()` →
  `nc_tft_init()`（唔係 LVGL／render loop）。`nc_tft_init()` 一開始強制背光 OFF，
  完成 descriptor init／全屏 window 後，用 ≤8 KB band 經 `nc_tft_submit()` 寫滿全屏
  黑色首幀，仍然保持背光 OFF。**2026-12-20 7.848 起**唔再喺 boot 完立即開燈；
  `nc_display_backend_boot()` 保持 OFF，等 `lcd_out` 第一張正式 frame 成功 submit
  之後才 `nc_display_backend_first_frame_done()` → `nc_tft_backlight(true)`。
  render_task order 10 早過 lvgl_task order 20，而且 all `on_start` 同步完成先開 loop，
  所以 UI／input 係最後先接手。init／黑幀失敗會回 error（唔會開燈）。
  另為避免「開機第一刻已亮」：`main` 的 `tft_backlight_early_off()` 在 `app_main` 最前
  用 build-time TFT BL pin 先寫 latch0 再開 output（等於舊 `PIN.list tft_bl initial:0`），
  config load 後用實際 hardware.json 再套一次；黑幀每個 band 都以 `spi_device_get_trans_result`
  同步確認送完，唔加固定休眠時間（2026-12-20 用家明文禁止；早前加嘅 20ms 已撤回）。
  LVGL 啟動第一個 tick 只用嚟配置 draw buffer 的預設空 screen（白色）亦要 discard：
  PARTIAL／FULL `flush_cb` 都會喺 `s_ui_pending` 時唔送 job，等起始頁 build 完先送
  第一張正式 UI；否則黑色 boot frame 之後會閃一頁白。
- **腳位**：RST／BL 由 renderer 經 `nc_tft_ctrl_ops_t` 管（預設 GPIO／LEDC；board 可換 expander／PMIC）；
  CS／DC／SCK／data 由 backend／wiring。
- **FAT 來源＋cache 流程（2026-12-17 定案）**：來源＝`/data/tft/<profile>.json`；boot 時
  `tft_cache.c` 掃來源、同舊 cache merge → `/data/cache/tft.ncst`（NCTFT ver 1；多 profile）；
  **loader 只讀 cache**（`nc_tft_cache_load()`）；`status display.src` 一律 `cache`；**冇**內嵌
  pack、**冇** fallback。冇有效 cache entry（來源同 cache 都冇／active 來源壞）→ 開機
  `panel <ID> 唔存在`／parse error（明示 log，唔會黑箱）。JSON 冇 `id`（有都忽略）；`TFT.profile`＝檔名。
- **cache 行為**：有 cache 之後刪咗 `<ID>.json` 都照 boot（可切換去已 cache 嘅另一型號）；來源改咗
  （CRC 唔同）→ rebuild 該 entry；新來源 → 加入；來源壞 → 丟該 entry（active 壞＝明示失敗，唔用舊
  cache）；cache 壞 → 由來源重打包；cache 記住全部見過嘅 profile（§2.4）。
- **backend 選擇**：`wiring.json:TFT.bus.type`（spi／i80）＋`index` 決定；
  SPI 腳位喺 `SPI.list`、I80 腳位喺 `I80.list`（data／wr／dc）＋`TFT.GPIO`（cs／rst／bl）。
- **I80（R2 ✔）**：`tft_bus_i80.c` 把 pixels 分 `slot_bytes` chunk、首 chunk 帶 RAMWR、
  逐 chunk 等 `slot_done`（1 s timeout）；cmd 走 `nc_i80_drv_tx_param`（同步、可 0 param）。
- **型號 class 層退場（2026-12-17）**：`nc_tft_class*`／`nc_tft_class_id()`／`st7789.c`／`st7796.c`／
  `tft_class.c` 已移除；9 個 controller 全部落 descriptor；加型號＝加 JSON（§7）。
- **冇 build-time embed／panel_pack／labs**：`ports/_panels`／`ports/_panel_lib`／`tools/panel_pack.py`／
  `modules/lab/panel_*` 已刪（首版 embedded 設計嘅歷史見 status §7.786）。
- **未做**：RGB/DSI（S3）、read-ID 自動選型號、I80 真機面板、QSPI 真機面板。
- **緩衝管線（2026-12-06 P1 ✔；歷史）**：LVGL flush 只 copy 入 tile 環（3 格），獨立輸出 loop 跑
  stage 鏈（fmt／brightness）再 `nc_tft_submit(buffer)`；renderer 唔再識 LVGL、唔再轉格式。
  **S2a（2026-12-09）起改為 2 個整頁 PSRAM slot＋queue**（見 §0 2026-12-09 更新、status §7.743）；
  P1 的 tile 環已退役。見 [`display-pipeline.md`](display-pipeline.md)、status §7.592。

### 2.3 descriptor schema v2（2026-12-17）

> 完整欄位表、範圍同逐型號對照見 [`tft-driver-unification.md`](../00_pm/tft-driver-unification.md) §1／§2；
> v1 descriptor 零改動（舊 `version:1` 照讀）。新 descriptor 一律 `version:2`。

| 欄位／行為 | 內容 |
|---|---|
| `version` | 1／2；parser 兩者都收 |
| `id` | **冇呢個欄位**（有都忽略）；檔名＝型號 id＝`TFT.profile`；`TFT.profile` 可寫 `<ID>` 或 `<ID>.json`（strip `.json`；建議 `<ID>`） |
| `init_delay_ms` | 每條 `cmd`／`inv` 之後的預設 delay（0–5000）；item 有寫 `delay_ms`（包括 0）就以 item 為準；`delay` op 唔加 |
| `init_repeat` | 整個 `init` 序列重複幾次（1–8；RM67162＝3） |
| `reset` | RST 時序 `{high_ms, low_ms, post_ms, wait_ms}`（預設 `{10,50,50,100}`；每個 0–5000） |
| `variants` | **逐層疊加**：`init_variant=N` 跑 `variants["1"]`…`variants["N"]`；layer key 要由 `"1"` 連續；冇 `variants` 只准 0 |
| caps | `init` 64 條、每條參數 40 B、每層 variant 16 條、FAT JSON 16 KB、`TFT.profile`（＝檔名）23 字元（buffer 24 含 NUL） |
| `madctl.rot` | 4 個值可以相同（SH8601 固定 `0xF0`）；`bgr_bit` 照舊 |

### 2.4 型號庫、project seed、cache 與切換（2026-12-17）

- **四處**：`ports/TFT/`（repo 型號庫：9 個 controller，唯一來源，**唔入 firmware**）／
  `ports/project/<chip>/<board>/data/tft/<ID>.json`（出廠預置：build 入 seed，每次開機缺檔補回
  `/data/tft/<ID>.json`，已有檔唔覆蓋；目前 CP-F／CP-F-ModeTest 放 ST7789）／FAT
  `/data/tft/<ID>.json`（**來源**）／FAT `/data/cache/tft.ncst`（**cache；loader 唯一讀取對象**）。
- **cache 流程（NCTFT ver 1）**：`nc_tft_install` 開頭 → `tft_cache.c` 掃 `/data/tft/*.json`
  （parse、normalize CRLF→LF、計 CRC）→ 同舊 `/data/cache/tft.ncst` merge → atomic 寫 cache
  （tmp→bak→rename；內容一樣唔重寫）。來源改→rebuild；新來源→加入；來源已刪→**保留舊 entry**；
  來源壞→丟 entry（active 壞＝明示失敗）；cache 壞→由來源重打包；兩樣都冇→`panel <ID> 唔存在`。
  - **格式**：48 B header（`NCTFT\0\0\0`／ver 1／hdr_size 48／count／payload_len／payload_crc）＋
    entry `{profile[24], source_crc, json_len, json_crc, JSON}`；count ≤32、payload ≤64 KB。
  - **字典／manifest**：fixed kind `tft`（11）／payload `tft.ncst`／owner `tft`（10）／
    `PREDECLARED｜DERIVED`／payload_ver 1；寫 cache 成功 `note_file("/cache/tft.ncst")`（NCMANIF SET）；
    `/data/tft` 來源路徑變 → 字典 TFT entry STALE；`status cache` 7 slots 不變（TFT 同 schedule
    一樣只經字典／manifest，冇 slot）；`cache_admin.py`／WebMaster 可見。
- **冇** embedded pack／fallback／雙目錄：`ports/_panels`、`ports/_panel_lib`、`tools/panel_pack.py`、
  `modules/lab/panel_*` 已刪；`status display.src` 一律 `cache`。
- **切換**：`python3 tools/panel_use.py --list` 睇型號；`--port <PORT> --profile <ID>` 上傳來源 FAT
  `/data/tft/<ID>.json`＋改 `driver.json:TFT`（`profile`＝檔名／尺寸／rotation／color_order／
  invert／init_variant）＋reboot（boot 打包 cache）＋`status display` 核對 `src=cache`
  （`--addr` 單播；冇 `--addr` 就跳過核對）；
  選項（`--no-upload`／`--no-reboot`／`--dry-run`／`--addr`／`--settle` 等）見
  [`driver-config.md` §2.5](../02_guides/driver-config.md)。
- **微調**：`cp ports/TFT/ST7789.json ports/TFT/ST7789_slow.json` → 改內容 → `TFT.profile:
  "ST7789_slow"` → `panel_use.py --profile ST7789_slow`；JSON 內冇 `id`、唔使改內部名。
- **唔使 rebuild**；要出廠預置就複製去 project `data/tft/` 再 build（seed 去 FAT；唔係 fallback）。
- 只有 ST7789 已上板；其餘 8 個（ST7796＋7 個）＋QSPI 未上板（§8）。

---

## 3. 配置（三處，各司其職）

```jsonc
// ports/hardware/.../wiring.json（腳位唯一出處）
"SPI": { "enable": 1, "list": [
  { "baudrate": 80000000, "phase": 0, "polarity": 0,
    "GPIO": { "sck": 21, "miso": -1, "data": [14] }, "host": -1 } ] },
"TFT": { "enable": 1, "bus": { "type": "spi", "index": 0 },
         "GPIO": { "cs": 11, "dc": 12, "rst": 13, "bl": 10 } }

// ports/hardware/.../driver.json（裝置參數，唔准寫腳位）
"TFT": { "enable": 1, "bus": { "type": "spi", "index": 0 }, "profile": "ST7789",
         "width": 240, "height": 320, "rotation": 90, "color_order": "RGB",
         "invert": 0, "init_variant": 0 }

// ports/project/.../project.json + sdkconfig.defaults（build gate）
"display": true                          // → make.py 傳 -DNC_DISPLAY=ON
CONFIG_LV_MEM_SIZE=98304                 // LVGL 內建 pool；RGB565 partial 由 task 自己配置
CONFIG_LV_DEF_REFR_PERIOD=16

// ports/project/<chip>/<board>/data/tft/<ID>.json（出廠預置；build 入 FAT seed，
// 每次開機缺檔補回 /data/tft/<ID>.json（已有檔唔覆蓋）；該檔係 cache 來源，唔係 runtime fallback）
```

- `SPI.GPIO.data[]` 長度＝線寬；QSPI 寫 4 條就自動切協議（`mosi` 係 `data[0]` 的別名）。
- `NC_DISPLAY` 係 **CMake option** 而唔係 Kconfig：LVGL 係 managed component，
  component manager 喺 `project()` 內先 resolve 依賴，top-level 讀唔到 `CONFIG_*`。
  只有 `display:true` 的 project 會 fetch／編 LVGL（其他板零成本）。
- `profile`＝**檔名**（來源 `/data/tft/<ID>.json`；cache entry／`TFT.profile` 同名；JSON 冇 `id`）；
  repo 來源 `ports/TFT/<ID>.json`，出廠預置 `ports/project/<chip>/<board>/data/tft/<ID>.json`。
  **loader 只讀 cache** `/data/cache/tft.ncst`（boot 由來源打包）。完整 descriptor：init／display
  regs／模式／variants（schema v2）。`board.py` 只當 `profile` 係檔名：project seed 或
  `ports/TFT/` 有檔就核尺寸／rotation／`init_variant`；只喺 `ports/TFT/` 會 warn「未預載」；
  兩處都冇會 warn「要確保 FAT 有檔」（唔會 build fail；裝置 FAT `/data/cache/tft.ncst` 可能有 cache）。

---

## 4. 記憶體與成本（2026-12-05 首次上板實測；歷史）

| 項目 | 數值 |
|---|---:|
| app image（LVGL＋display task） | **1.1 MB**（0x110010；+380 KB vs 純 NC4 716 KB） |
| static bss | 173,760 B（含 LVGL pool 96 KB） |
| data | 39,691 B |
| LVGL draw buffer | 2 × 25,600 B internal DMA（320×40×2） |
| display task stack | 6,144 B（HWM 1,740 B） |
| 開機剩餘 internal heap | 89,403 B（display 已起） |
| boot B08（含面板 init＋LVGL＋UI build） | 400 ms（首次／之後同級） |
| flush／draw | partial flush；45 s soak draws 300、px 913,104、`fail=0`、`fill_fail=0` |

> LVGL 刷新率睇 UI 改動量：靜態 demo 的 `status display.fps` 係 **flush 次數／秒（5）**，
> 唔係 60 Hz 上限；loop 節拍 197 次／秒（5 ms）。

---

## 5. 首次上板驗證清單（2026-12-05；歷史）

| 閘門 | 結果 |
|---|---|
| `make.py build ESP32-S3-Control-Panel-F --project ESP32-S3-Control-Panel-F` | ✔ 1.1 MB、0 warning |
| `bash tools/hosttest/run_all.sh`（33 支＋新 `panel_test`＋TFT cfg 測試） | ✔ 全綠 |
| 上板 boot | B01–B11 ok；`renderer: init 完成 variant 0`；`顯示就緒：panel ST7789（embed）320×240` |
| `status display`（單播 `--addr 0x9830`） | `en=1 panel=ST7789 src=embed 320×240 rot=90 madctl=0x60 fmt=1 qspi=0 draws↑ fail=0`（歷史；其後 FAT-only 為 `src=fat`，現時 cache 流程為 `src=cache`） |
| `status cfg.act.run` | `pin,sdio,spi,tft,usb`（`tft` 已計入） |
| 45 s soak console | 0 panic／0 WDT；UI log 連續；`flush_fail=0` |
| 畫面顏色／方向／可讀性 | **未由 AI 目視確認**（見 §6） |
| QSPI 面板 | **未上板**（冇硬件；架構／host test 已覆蓋） |

> 2026-12-17 首版（embedded 設計）嘅驗證（host 45/45、`panel_check` PASS、CP-F display build OK；
> 舊專案逐項對照 9/9）見 [status §7.786](../00_pm/status.md)（**歷史**）；FAT-only 來源版 §7.787
> （**歷史**）；**cache 流程**驗證見 [status §7.788](../00_pm/status.md)（`tft_test` 131、`panel_test`
> 108、`run_all` 45/45、`cacheDict_test` fixed 9／reload 11、`cache_admin --selftest`（37 checks）、WebMaster cache
> tests 39 passed）；**T13 verifier PASS**。ST7796、其餘 7 個型號同 QSPI **未上板**（§8）。
>
> **2026-12-17 真機 USB 驗證（cache 流程；status §7.789）**：CP-F `0xEAB4`／COM11；OTA `c514c87f-dirty`
> →`6dcfd938`（app `d6b78d05`、`src=embed`→**`src=cache`**）；`/data/cache/tft.ncst` 3,452 B（count=1）
> → 6,856 B（count=2）；`panel_use --profile ST7789_c` PASS；**刪 `/data/tft/ST7789_c.json` reboot
> 仍 boot**（`panel=ST7789_c`、`src=cache`、`fail=0`）＝cache-only 證明；restore ST7789 PASS；
> claim `mode=app` bug 修 `00c7f3bf`（host tool only）。工具鏈／bootloader `ESP-IDF v6.1.1`；app `status
> sys.idf=6dcfd938`（build env `GIT_DIR` 污染；非功能）；`board_display_after`／`board_display_cache_only`
> 係 partial capture（完整 final 見 `board_display_final.txt`）。
> 下面係 2026-12-05 首次上板時嘅記錄，保留作歷史。

**關鍵陷阱（真機踩過／查證）**
1. esptool 直接 flash 完，USJ 板會停 download mode（`boot:0x3 DOWNLOAD`）→ 一定要
   `--after watchdog-reset` 或拔插電；唔係 firmware 死。
2. `NC4` 廣播（addr `0xFFFF`）STATUS 預設 **DROP**（2026-12 的 FF 廣播政策）→ 要
   `tools/nc4.py --addr 0x9830` 單播；廣播查詢「冇回覆」唔等於板死。
3. `display_task` 一定要 `WHOLE_ARCHIVE`：任務用 constructor 自我登記，冇 WHOLE_ARCHIVE
   會被 linker 丟掉——image size 唔會變（好易漏，第一次就中）。
4. renderer 的公開標頭 `nc_tft_bus_spi.h` 用 `nc_spi_bus_cfg_t`，所以 CMake 要 `REQUIRES drv_spi`（唔係 PRIV）。
5. TFT 腳唔可以同時放 `PIN.list`（兩個 owner claim 同一支腳）。

---

## 6. 未做／下一步

- **TFT 驅動統一 ✔（2026-12-17）＋FAT 來源＋cache 流程 ✔（2026-12-17 後續）**：型號 class 層移除、
  schema v2、`ports/TFT/` 型號庫、來源 `/data/tft/<ID>.json`、cache `/data/cache/tft.ncst`
  （NCTFT；loader 只讀；`src=cache`）、project seed、`tools/panel_use.py`；**冇 embed／fallback／
  `_panels`／`_panel_lib`／`panel_pack`／labs**。詳見 §2.4／§7／§8 同
  [status §7.788](../00_pm/status.md)（歷史 §7.787／§7.786）。**S2b／S3 仍然待做。**
- **S2b（下一步）**：`write_pixels` async token＋backend 內 double buffer（stage 同 SPI
  互相重疊）、continuous window（`begin/present`）、32 KB chunk 統一。
  已做 S2a：display backend 搬入 render、兩頁 ring、PSRAM DMA bounce（真機 +38%）。
- **PSRAM→SPI DMA 陷阱（2026-12-09 上板實測）**：S3 由 PSRAM 直 DMA，CPU 同時大量
  讀寫 PSRAM（LVGL 繪頁／pack job／stage）時會出 `spi_master: DMA TX underflow`；
  `spi_device_polling_transmit` 回 `ESP_ERR_INVALID_STATE`，整頁報廢（實測 42%）。
  `drv_spi` 現在對 PSRAM 來源先 copy 入 16 KB internal bounce 再送（lazy：第一次 PSRAM frame 才配）；代價 `h_int` −16 KB。
- **M1b**：非同步 DMA flush（`lv_display_flush_ready` 等 DMA 完成），量重疊前後 FPS。
- **輸入 ✔（2026-12-06／2026-12-14）**：ENC 段已型別化、`drv_enc` 已接；A/B 交
  **PCNT 硬件正交解碼**（無 PCNT 才退回 GPIO 輪詢），confirm／back 兩鍵 polling＋長按。
  詳見 [status §7.769](../00_pm/status.md) 同 [driver-config.md §2.6](../02_guides/driver-config.md)。
- **M2 ✔（2026-12-06）**：`firmware/components/ui/lvgl/` JSON spec runtime＋FAT `/data/ui/page.json` 熱載入＋真機
  中文 binfont（內嵌）。實測 `status display.ui`：`src=embed→fat、reloads=1、errors=0`；詳見
  [status §7.588](../00_pm/status.md) 同 [ui-design.md](../02_guides/ui-design.md)。
- **面板目視驗證**：顏色次序、方向（rotation 90／MADCTL 0x60）、背光、文字清晰度要人眼確認；
  如果方向相反改 `driver.json TFT.rotation`（0/180/270）即可，唔使改 code。
- **QSPI**：等 RM67162／SH8601 類硬件到手，照 §2.1 協議上板驗（已文件化為 `ports/TFT/` descriptor，
  只有 host＋舊碼對照；**未上板**，見 §8）。

---

## 7. 型號庫、cache 流程、切換與新增型號（2026-12-17）

### 7.1 型號庫（`ports/TFT/`；9 個，只有 ST7789 已上板）

| ID | bus | 尺寸（raw） | 特別嘢 | 上板 |
|---|---|---|---|---|
| ST7789 | SPI 1-line＋DC | 240×320 | variants 9／5／2（cumulative）；本板（Control-Panel-F） | **已上板** |
| ST7796 | I80 8-bit | 320×480 | 舊 N16R8 config 16-bit（R2 原地 8-bit）；`init` +1 個 `inv` op | 未上板 |
| ST7735 | SPI 1-line＋DC | 240×240 | COLMOD `0x05`／`0x06`；`init_delay_ms:10` | 未上板 |
| GC9A01 | SPI 1-line＋DC | 240×240 | init 50 條（49 cmd＋inv）；`init_delay_ms:10`；MADCTL base `0x08`；`0x35` TEON | 未上板 |
| GC9D01 | SPI 1-line＋DC | 240×240 | init 49 cmd（＋1 delay）；`0x6E` 參數 32 B；`init_delay_ms:5`；尾段 delay 200＋DISPON 50 | 未上板 |
| ILI9341 | SPI 1-line＋DC | 240×320 | `init_delay_ms:10`＋尾 120；`reset {5,20,150,200}`（375 ms）；MADCTL `0x48`／`0x28`／`0x88`／`0xE8` | 未上板 |
| NV3030B | SPI 1-line＋DC | 240×240 | `y_offset:20`；COLMOD `0x05`；預設 BGR＋invert；`0x11` delay 200、DISPON 10；`reset {10,10,50,200}`（270 ms） | 未上板 |
| RM67162 | QSPI 4-line（無 DC） | 240×536 | `init_repeat:3`；`reset {10,300,200,200}`（710 ms）；`0x51` 亮度 | 未上板 |
| SH8601 | QSPI 4-line（無 DC） | 536×240 | `reset {10,150,200,200}`（560 ms）；MADCTL 固定 `0xF0`；init 內 CASET／RASET | 未上板 |

- 全部 `version:2`；**冇 `id`**（檔名＝型號 id＝`TFT.profile`）。規則見 `ports/TFT/README.md`。
- 型號庫**唔入 firmware**：用 `tools/panel_use.py` 上傳去 FAT `/data/tft/<ID>.json`（**來源**）；
  或者複製去 `ports/project/<chip>/<board>/data/tft/<ID>.json` 做 project seed。
- **FAT 來源＋cache**：runtime loader **只讀 cache** `/data/cache/tft.ncst`（boot 由 `tft_cache.c` 掃
  `/data/tft/*.json`、merge 舊 cache 後打包）；有 cache 之後刪咗 `<ID>.json` 都照 boot；來源同 cache
  都冇＝`panel <ID> 唔存在`（明示；冇 fallback）。
- **QSPI 無參數命令**（`0x11`／`0x29`）跟舊 `SpiBusAdapter` 送 **1 byte dummy `0x00`**
  （`nc_spi_bus` 已補；同舊專案一致；QSPI 仍未上板）。

### 7.2 cache 流程（`/data/cache/tft.ncst`；NCTFT ver 1）

- **boot 打包**：`nc_tft_install` 開頭 → `tft_cache.c` 掃 `/data/tft/*.json`（parse 成功、normalize
  CRLF→LF、計 CRC）→ 同舊 `/data/cache/tft.ncst` merge → atomic 寫 cache（tmp→bak→rename；內容一樣
  唔重寫）。
- **merge 規則**：來源改咗（CRC 唔同）→ rebuild 該 entry；新來源 → 加入；來源已刪 → **保留舊 cache
  entry**；來源存在但壞／太大／讀唔到 → 丟該 entry（active 壞＝明示失敗，唔會靜靜用舊 cache）；
  cache 壞 → 由來源重打包；來源同 cache 都冇 → `panel <ID> 唔存在`。
- **cache 記住全部見過嘅 profile**：有 cache 之後刪咗 `<ID>.json` 都照 boot；可以切換去已 cache 嘅
  另一型號。
- **格式**：NCTFT ver 1；48 B header（magic `NCTFT\0\0\0`／ver／hdr_size 48／count／payload_len／
  payload_crc）＋多個 entry `{profile[24], source_crc, json_len, json_crc, JSON}`；count ≤32、
  payload ≤64 KB。
- **字典／manifest**：fixed kind `tft`（11）／payload `tft.ncst`／owner `tft`（10）／
  `PREDECLARED｜DERIVED`／payload_ver 1；`source_fp`＝active profile 嘅 source CRC；寫 cache 成功
  `note_file("/cache/tft.ncst")`（NCMANIF SET）；`/data/tft` 來源路徑變 → 字典 TFT entry STALE
  （下次 boot 重建後 VALID）；`status cache` 7 slots 不變（TFT 同 schedule 一樣只經字典／manifest，
  冇 slot）；`cache_admin.py`／WebMaster 可見。
- **loader**：`tft.c` → `nc_tft_cache_load()` 只讀 `/data/cache/tft.ncst`；`status display.src`
  一律 `cache`。刪咗 `/data/cache/tft.ncst` → 下次 boot 由 `/data/tft/*.json` 重打包；來源都冇 →
  `panel <ID> 唔存在`。

### 7.3 切換型號

```bash
python3 tools/panel_use.py --list
python3 tools/panel_use.py --port <PORT> --profile GC9A01
python3 tools/panel_use.py --port <PORT> --profile GC9A01 --rotation 0 --no-reboot
python3 tools/panel_use.py --port <PORT> --profile ST7789 --no-upload   # FAT 已有來源檔（project seed 或之前上傳）
python3 tools/panel_use.py --port <PORT> --addr 0x<CID> --profile GC9A01 --dry-run
```

- 一鍵流程：讀 `ports/TFT/<ID>.json` → 驗證 → claim FAT → mkdir `/data/tft` → put
  `/data/tft/<ID>.json`（來源）→ 讀 `/data/config/driver.json` → 改 `TFT`（`profile`＝檔名、
  `width`、`height`、`rotation`、`color_order`、`invert`、`init_variant`；其餘 key 保留）→ put →
  confirm → reboot（boot 打包 cache）→（有 `--addr` 先）等起機 → `status display` 核對
  `en=1`／`panel=<ID>`／`src=cache`／`fail=0`。
- 成功：`status display` 見 `panel=<ID>`、`src=cache`（**一律 cache**）、`en=1`、`fail=0`。
- 選項齊全表（`--rotation`／`--color-order`／`--invert`／`--variant`／`--no-upload`／`--no-reboot`／
  `--addr`／`--dry-run`／`--settle`）同手動步驟（NC4 FILE 用 `/tft/<ID>.json`）見
  [`driver-config.md` §2.5](../02_guides/driver-config.md)。
- `TFT.profile` 寫**檔名**（唔使改 JSON 內任何 id）；`/data/config/driver.json` 唔存在／壞／冇
  `TFT` 段 → 工具報錯，唔會新建。
- 唔使 rebuild；要換型號＝上傳來源＋改 `TFT.profile`＋reboot。有 cache 之後可以切換去已 cache 嘅
  另一型號（就算佢嘅 `<ID>.json` 已經刪咗）。

### 7.4 新增型號／微調

1. 加一份 `ports/TFT/<ID>.json`（schema v2；照 `ports/TFT/README.md`；檔名＝型號 id、JSON
   冇 `id`；初始化序列由面板 datasheet／廠商 demo 抄，腳位唔准寫入 descriptor）。
2. `python3 tools/panel_check.py`（預設驗 `ports/TFT/`＋所有 project `data/tft/`；`--dir` 可單獨驗）→ PASS。
3. 上板：`python3 tools/panel_use.py --port <PORT> --profile <ID>`（上傳來源＋改 config＋reboot；
   boot 自動入 cache，核對 `src=cache`）。
4. 要出廠預置：複製去 `ports/project/<chip>/<board>/data/tft/<ID>.json` → rebuild（build 入 seed；
   每次開機缺檔補回）。
5. **微調某個驅動**：`cp ports/TFT/ST7789.json ports/TFT/ST7789_slow.json` → 改內容 →
   `TFT.profile: "ST7789_slow"` → 上傳來源；新檔名＝新型號，唔使改 C、唔使改 JSON 內 id；reboot
   時 cache 會加／rebuild 該 entry。
6. 新 descriptor 上板前：對照廠商 init 表／舊專案程式碼逐項核（命令數、參數 bytes、delay、reset、
   MADCTL、COLMOD、offset、transport）；`panel_check` 只驗 schema／上限／禁令，唔會證明面板啱。

### 7.5 出廠預置（project seed）

- `ports/project/<chip>/<board>/data/tft/<ID>.json` 喺 build 時由 `tft_seed_gen.py` 入 seed 表；
  **每次開機**（`seed_presets()`；同其他 preset 一樣）檢查 `/data/tft/<ID>.json`，**缺檔才寫、
  已有檔（例如你改過）唔覆蓋**。即係手動刪咗 `/data/tft/<ID>.json` 再 reboot 會自動 seed 返
  （唔使 `fs_format`）；要永久唔 seed 就移除 project `data/tft/<ID>.json` 再 build。
  冇放 `data/tft/` 就唔 seed。
- 目前 CP-F 同 CP-F-ModeTest 預置 `ST7789.json`。
- **seed 只係每次開機缺檔補回 `/data/tft/<ID>.json`（來源），唔係 runtime fallback**：佢係 cache 嘅
  來源；有 cache 之後刪咗來源都照 boot；來源同 cache 都冇先係 `panel <ID> 唔存在`。

---

## 8. 未上板清單（2026-12-17）

9 個 controller 之中只有 **ST7789** 已上板（Control-Panel-F；2026-12-05 起）；其餘 8 個未上板。

| 項目 | 狀態 | 備註 |
|---|---|---|
| ST7796（I80） | **未上板** | descriptor 已有（R2）、host 驗證（`tft_test`／`i80_backend_test`）；本板冇 I80 面板（舊專案 config 16-bit 未接通） |
| ST7735、GC9A01、GC9D01、ILI9341、NV3030B、RM67162、SH8601 | **未上板** | 只有 host 驗證＋舊專案程式碼逐項對照（首版 2026-12-17）；全部 `version:2` descriptor |
| QSPI（RM67162／SH8601） | **未上板** | 本 repo 冇 QSPI 面板；`nc_spi_bus` 協議 `0x02`／`0x32`＋無參數命令 1 byte dummy `0x00` 同舊專案一致，但未有實機 |
| cache 流程（boot 掃來源→`tft.ncst`；刪來源仍 boot／rebuild／壞來源／cache 壞） | **ST7789 真機 PASS（§7.789）** | 2026-12-17 CP-F `0xEAB4`：OTA → `src=cache`；`tft.ncst` 3,452→6,856 B（count=1→2）；**刪 `ST7789_c.json` reboot 仍 boot**＝cache-only；host `tft_test` 131＋`cacheDict_test` fixed 9／reload 11＋`cache_admin`（37 checks）＋WebMaster 39 passed；NCTFT 32 profiles／64 KB；冇 LRU；boot parse 全部來源；WebMaster 機器檔檢視器未支援 NCTFT；其餘 8 個／QSPI 未上真板 |
| project seed → FAT（每次開機缺檔補回） | **ST7789 真機 PASS（§7.789）** | OTA factory reset 後 `/data/tft/ST7789.json` 3,368 B 由 seed 補回；`ST7789_c` 冇 seed → 刪來源後只靠 cache |
| `panel_use.py` 真機 upload／reboot 路徑 | **ST7789 真機 PASS（§7.789）** | `--profile ST7789_c`／`ST7789` PASS（23.6／23.7 s）；真機發現 claim 喺 `mode=app` 回 `switch failed` → 修 `00c7f3bf`；`--no-reboot`／`--no-upload` 未單獨跑 |
| 跨硬件型號切換（不同面板） | **未上真板** | 只有 ST7789 硬件；ST7789→ST7789_c（同一硬件、另一 profile）真機 PASS |
| GC9D01 rotation 180/270 | **未驗** | 舊 class 自訂 `set_window`（反轉座標）未搬；新 renderer 同舊 LVGL 路徑一致（直接邏輯座標＋MADCTL），要真機才確認 |
| NV3030B rotation 90/270 的 offset | **未驗** | `y_offset:20` 只在 rotation 0 對照；旋轉後 offset 方向未經真機 |

- **已上板**：只有 ST7789（Control-Panel-F 240×320 SPI，2026-12-05 首版）。2026-12-17 真機 USB 驗證
  （§7.789）已覆蓋 **cache 流程／seed／`panel_use`／cache-only 開機**；畫面顏色／方向／可讀性仍**未由 AI
  目視確認**（§6）。要上板確認就照 §7.3 切換，`status display` 核 `panel`／`src=cache`／`fail`。
- **舊碼對照（2026-12-17 首版 embedded 設計；labs 已刪，結果保留 status §7.786）**：
  `modules/lab/panel_port_lab/` 9/9 一致（3 PASS＋6 PASS*，0 FAIL）；獨立期望表
  `modules/lab/panel_verify_lab/` 218 checks（204 PASS、14 PASS*、0 FAIL）。PASS* 全部已記錄：
  - ST7789：rotation 90 跟本板（舊 class 預設 0）；v2／v3 逐層疊加會多送 4 條被覆寫的中間值
    （B7／C0／C2／C3；最終 register 值一致；v2 15→19、v3 17→21 條）。
  - ST7796：I80 lanes=8（舊 config 係 16-pin；R2 原地選擇，未上板）；`init` 加 1 個 `inv` op
    （invert=false→INVOFF，舊 class 冇 INV）。
  - ST7735／GC9A01／GC9D01：reset 總時間 +10 ms（新預設 `reset.high_ms=10`；舊 base reset 由 low
    開始）——已接受。
  - SH8601：舊 class 固定 MADCTL `0xF0`；新 descriptor 預設 RGB 仍 `0xF0`，但明示
    `color_order=BGR` 會 `0xF8`（新能力，舊碼冇；未上板）。
  - FAT-only 簡化（去 `id`／project seed）＋cache 流程（來源→`tft.ncst`）只改「來源／cache 機制」，
    descriptor 命令內容不變。
