# TFT／顯示架構通用化（2026-12-09 起草）

> **用家指示**：「TFT 的架構問題。舊專案、參考專案這些是參考資料，
> 我想把大多數東西保持通用。」
>
> **狀態（2026-12-09）**：**S1（契約 v2＋控制腳抽象）＋ S1.5（改名 sw/tft＋型號 class）＋
> S2a（display backend 搬入 render_task＋雙頁 ring）已落地並上板驗證**（status §7.741–§7.743）；
> S2b（async token／continuous window／32 KB chunk 統一）起逐期做。
> 呢份文件係現況審計＋目標架構＋分期；每期都要 build＋host test＋上板回歸。
>
> **2026-12-17 更新（TFT 驅動統一／R4；FAT 來源＋cache 流程）**：**型號 class 層已退場**——
> `nc_tft_class*`／`st7789.c`／`st7796.c`／`tft_class.c` 已移除，型號差異全部落 **descriptor
> schema v2**（cumulative variants／`init_delay_ms`／`init_repeat`／`reset`／caps）。用家定案
> **FAT 來源＋cache 流程**：firmware 唔打包任何 TFT 驅動；**來源**係 FAT `/data/tft/<ID>.json`，
> boot 時 `tft_cache.c` 掃描／merge 打包成 **`/data/cache/tft.ncst`（NCTFT ver 1；多 profile）**，
> **loader 只讀 cache**（`src` 一律 `cache`；有 cache 後刪來源照 boot；來源改自動 rebuild；來源壞
> 丟 entry、active 壞＝明示失敗；來源同 cache 都冇＝`panel <ID> 唔存在`）。repo 型號庫＝
> `ports/panels/`（9 個 controller，唔入 firmware）；出廠預置＝project `data/tft/<ID>.json`
> （**每次開機缺檔補回** seed 去 FAT；已有檔唔覆蓋）；`TFT.profile`＝檔名（JSON 冇 `id`）。
> **冇** embed／fallback／`_panels`／`_panel_lib`／`panel_pack`／labs。**只有 ST7789 已上板**；
> ST7796（I80，本板冇 I80 面板）＋其餘 7 個＋QSPI 未上板。首版（embedded 設計）驗證見 status
> §7.786、FAT-only 來源版 §7.787、cache 流程 §7.788；**2026-12-17 真機 USB 驗證（§7.789）：ST7789
> cache 流程／seed／`panel_use` PASS（CP-F `0xEAB4`；`src=cache`；刪來源 reboot 仍 boot）**；細節見
> [`tft-driver-unification.md`](tft-driver-unification.md)。**S2b／S3 仍然待做。**
>
> **參考**：
> - 舊專案：`slave/lib/hw/TFT.py`（通用 TFT＋panel 子類）、
>   `slave/lib/sys/bus_adapter.py`（SPI/I80/I2C/RGB adapter 同一組 API）、
>   `doc/02_guides/04_lcd_bus.md`／`05_tft_usage.md`（async DMA、chunk、present）。
> - 參考專案：C 層通用總線模組（SPI/I80/RGB/DSI/I2C）、非同步 queue、
>   frame_buffer／flush、off-bus control pins。
> - 本 repo 現有：`docs/00_pm/panel-descriptor-plan.md`（R1/R2 已完成）、
>   `docs/00_pm/display-pipeline-plan.md`、`docs/03_notes/tft-display.md`。

---

## 1. 現況（2026-12-09 S2a 之後；2026-12-17 TFT 驅動統一）

```
lvgl_task（只生產）── job／2 頁 ring（PSRAM slot）──► render_task
  · LVGL＋UI                                · display backend（nc_display_backend.c）
  · 持久整頁 frame／dirty rect                 · 面板 boot／背光／stage 鏈／OSD overlay
  · OSD 內容（文字／bars）                     · tft submit → bus_spi／bus_i80
                                                     ├─ panel descriptor（cache /data/cache/tft.ncst ← 來源 /data/tft）
                                                     ├─ cmd／write_pixels（nc_tft_bus_ops_t）
                                                     └─ RST／背光 GPIO＋LEDC（tft ctrl）
```

- **輸出層只有一個**：`render_task` 的 `lcd_out` loop；`lvgl_task` 唔再摸 panel／總線／
  stage 鏈，只交 `{slot,px,rect,fmt,seq,OSD overlay}` job（`include/nc_display_out.h`）。
- **雙頁 ring**：2 個整頁 slot（PSRAM，各 153,600 B）＋queue；render stage／submit
  上一頁時，LVGL 可以畫下一頁。冇空 slot 就保留 dirty（背壓，唔掉頁）。
- **stage 鏈**（`nc_disp_stage`，純 C）搬入 `sw/tft`，由 render 的 display backend
  按 `driver.json:TFT.pipeline` 建鏈；overlay 每頁由 job 帶入。
- **PSRAM DMA 陷阱（上板實測）**：雙頁 ring 之後 CPU（LVGL／pack／stage）同 SPI DMA
  同時讀寫 PSRAM，`spi_master` 報 `DMA TX underflow`；`drv_spi` 加 16 KB internal
  bounce（PSRAM 來源先 copy 再 DMA）後 fail=0。代價 `h_int` 48.5→31.6 KB。

- **面板型號＝資料**：`ports/panels/<ID>.json` 的 init／regs／MADCTL／COLMOD／variants；
  加型號唔使改 C（R1/R2 已完成）。**2026-12-17（R4）**：schema v2 加 cumulative variants／
  `init_delay_ms`／`init_repeat`／`reset`／caps；**型號 class 層已移除**（`st7789.c`／`st7796.c`／
  `tft_class.c`／`nc_tft_class*`），9 個 controller 全部文件化。
- **FAT 來源＋cache 流程（2026-12-17 用家定案）**：firmware **唔打包任何 TFT 驅動**；來源＝FAT
  `/data/tft/<ID>.json`；boot 時 `tft_cache.c` 掃來源、同舊 cache merge → `/data/cache/tft.ncst`
  （NCTFT ver 1；多 profile；atomic tmp→bak→rename）；**loader 只讀 cache**（`src` 一律 `cache`；
  冇 embedded fallback）。有 cache 後刪來源照 boot（可切換已 cache 型號）；來源改→rebuild；新來源→
  加入；來源壞→丟 entry（active 壞＝明示失敗）；cache 壞→由來源重打包；兩樣都冇＝`panel <ID> 唔存在`。
  repo 型號庫＝`ports/panels/`（9 個，唔入 firmware）；`TFT.profile`＝**檔名**（JSON 冇 `id`）；
  出廠預置＝project `data/tft/<ID>.json`（**每次開機缺檔補回** seed 去 FAT；已有檔唔覆蓋；
  要永久唔 seed 就移除 project `data/tft/` 再 build）。
  切換／微調用 `tools/panel_use.py` 上傳來源＋改 `TFT.profile`＋reboot（或複製改檔名）；
  `ports/_panels`／`ports/_panel_lib`／`tools/panel_pack.py`／`modules/lab/panel_*` 已刪。
  **只有 ST7789 已上板**（2026-12-17 cache 流程／seed／`panel_use` 真機 PASS，§7.789）；ST7796（I80）＋其餘 7 個＋QSPI 未上板。
- **總線種類＝backend**：`nc_tft_bus_ops_t` 有 `cmd()`／`set_window()`／`write_pixels()`／
  `present()`／`wait_idle()`／`lanes()`／`has_dc()`＋`caps`；CASET／RASET 交 backend，
  renderer 管 offset／rotation／MADCTL／init。
- **輸出**：同步；`nc_tft_submit()` 回嚟＝整筆送完。S2a 後 LVGL 交整頁 job（2 個 PSRAM slot），
  output loop 逐頁等 SPI／I80 完成——stage 同 SPI 未真重疊（S2b）。
- **控制腳**：RST／BL 經 `nc_tft_ctrl_ops_t`（預設 GPIO／LEDC 實作；board 可換 expander／PMIC）；
  `main.c` 用 B04 claim。
- **支援度**：SPI（1/2/4/8 線）／I80 命令面板；RGB／DSI 只有 enum，冇 backend。
- **實測**（Control-Panel-F ST7789 320×240 SPI）：`fail=0／flush_fail=0`；
  動畫 busy 時 ~23 頁/s（見 status §7.676 之後），有撕裂／殘影風險。

## 2. 架構問題（通用性）

| # | 問題 | 證據／影響 |
|---|---|---|
| P1 | **window／RAMWR 協議綁死 renderer** | `tft.c` 直接送 CASET／RASET／RAMWR；RGB／DSI 面板冇呢組命令（framebuffer 直接掃描），所以加 backend 都入唔到 renderer。**✅ 已處理（S1）**：`set_window` 交 bus backend，renderer 唔再砌 CASET／RASET。 |
| P2 | **bus 契約太窄** | `nc_tft_bus_ops_t` 冇「視窗」「present」「完成等待」「能力」概念；總線差異（SPI 命令相位／I80 DC／RGB no-op）滲入 renderer。**◐ 部分（S1）**：已加 `caps`／`set_window`／`present`／`wait_idle`；RGB／DSI backend 未實作（S3）。 |
| P3 | **同步輸出、冇 async token** | `write_pixels()` 阻塞；舊專案 `write→wait/pending`＋double buffer 可令 DMA 同 stage／LVGL 重疊（舊專案 25→31 fps）。**❌ 未做（S2b）**。 |
| P4 | **冇 TE／vsync 同步** | 動畫更新同 panel scan 冇對齊 → 撕裂／殘影；舊專案 RGB 有 VSYNC 回調，I80 有 `on_color_trans_done`。**❌ 未做（S2b／S3）**。 |
| P5 | **panel 控制（RST／BL／TE）直接 GPIO＋LEDC** | 板子用 I2C expander（XL9555）／PMIC 就唔通用；亦令 `sw/` 直接摸 GPIO，違反「硬件擁有權」。**◐ 部分（S1）**：`nc_tft_ctrl_ops_t`＋GPIO／LEDC 預設實作；expander／PMIC 未有實作。 |
| P6 | **panel descriptor 只覆蓋 command panel** | 冇 `mode: framebuffer`／frame buffer 尺寸／porch／pclk 等 RGB／DSI 參數；RGB 面板資料無處可放。**❌ 未做（S3）**。 |
| P7 | **read-ID／自動選型未做** | 同一 firmware 換 panel 要改 `driver.json`；舊專案有 read-ID probe 計劃（R3）。**❌ 未做**（換型號仍要改 `TFT.profile`／`panel_use.py`）。 |
| P8 | **型號庫太少** | 只有 ST7789／ST7796；舊專案 9 個控制器（ST7735／GC9A01／ILI9341／NV3030B／RM67162／SH8601…）。**✅ 已處理（R4 2026-12-17）**：9 個 controller 全部文件化（repo 型號庫 `ports/panels/`；FAT 來源＋cache）；ST7789 cache 流程真機 PASS（§7.789），其餘 8 個未上板。 |
| P9 | **chunk／PSRAM 記憶體策略散落** | 32 KB 分塊、PSRAM 直送、DMA-capable buffer 規則喺各 backend／task 各寫一次；舊專案有 `buffer_alloc`／chunked session 統一。**◐ 部分（S2a）**：PSRAM→SPI internal bounce 已落地；chunk 32 KB 統一未做（S2b）。 |

## 2.5 輸出層邊界（用家提醒 2026-12-09）

> 「留意 `firmware/components/tasks/render_task`，最終會有他來交出所有緩衝。」

- **`render_task` 係最終唯一嘅 buffer 交付者**：pixel／LED 同 LCD／TFT 都經佢交硬件；
  `lvgl_task` 只負責生產頁面 buffer（同 pixel 生產者對等），唔應該自己摸 panel／總線。
- 而家嘅 `render_task.lcd_out` 已經係「硬體提交喺 render 任務 context」；但
  `nc_display_out_step()` 仍住喺 `lvgl_task`（stage 鏈＋renderer submit）。呢個係過渡：
  目標係將「display backend」搬入 `render_task`（同 pixel backend 同一個輸出層），
  `lvgl_task` 只交 `{px,x,y,w,h,bytes,fmt,seq,ready}` job／環格。
- 所以下面嘅 `display_core`（panel＋bus ops＋panel ctrl）**唔會**再開一條自己嘅
  輸出 loop／task；佢只係 render_task 其中一個 backend 用嘅**面板／總線庫**。
  分期 S2（render_task display backend）就係完成呢個邊界。

```
lvgl_task（生產頁面） ──job/環──► render_task（唯一輸出層）
                                   ├─ pixel backend（LED）
                                   └─ display backend（TFT；用 display_core）
```

## 3. 目標架構（通用核心）

```
board wiring.json / driver.json        ← 只有「事實」：腳位、bus index、panel profile、控制腳
        │
        ▼
┌──────────────────────────────────────────────────────────────┐
│ display_core（與 chip／board 無關）                           │
│                                                              │
│  nc_panel_t（descriptor）                                    │
│    · command panel：init／regs／MADCTL／COLMOD／offset        │
│    · framebuffer panel：width/height/porch/pclk/TE            │
│    · mode：command | framebuffer                              │
│                                                              │
│  nc_tft_bus_ops_t（總線能力＋動作）                        │
│    caps：WINDOW_CMD | FRAMEBUFFER | ASYNC | TE                │
│    cmd()                                                      │
│    set_window(win_desc, x,y,w,h)   ← 命令總線送 CASET/RASET； │
│    write_pixels(rect, buf, bytes)      RGB 只記 rect／no-op    │
│    present()／wait(token)          ← framebuffer flush／DMA   │
│    lanes()／has_dc()                                          │
│                                                              │
│  nc_tft_ctrl_ops_t（控制腳抽象）                            │
│    reset(pulse)  backlight(on,pct)  wait_te(timeout)          │
│    實作：GPIO/LEDC、I2C expander（XL9555）、PMIC（AXP）…       │
└──────────────────────────────────────────────────────────────┘
        │
        ▼
bus_spi / bus_i80 / bus_rgb / bus_dsi（司機層；esp_lcd 或自研）
```

**責任邊界**
- `display_core` 只識 descriptor＋caps＋ops；唔識 GPIO／SPI 寄存器／board 名。
- 總線 backend 只識「送命令」「送資料」「等完成」「framebuffer flush」；
  唔識面板型號（descriptor 話俾佢聽 window 命令）。
- 控制腳由 board 提供 `nc_tft_ctrl_ops_t`；renderer 唔再 `gpio_set_level`。
- UI／pipeline／pixel 全部唔變：`nc_tft_submit({pixels,rect,fmt})` 仍是唯一入口。

**相容策略**
- SPI／I80 命令面板：`caps=WINDOW_CMD`，行為同今日一樣（CASET/RASET 由 backend 送，
  RAMWR 仍由 `write_pixels` 帶）；舊 descriptor 唔使改。
- RGB／DSI：`caps=FRAMEBUFFER|TE`，`set_window` 只記 rect，`write_pixels` blit 入
  frame buffer，`present()` 等 vsync；renderer 自動唔送 CASET／RASET。
- 控制腳：`nc_tft_cfg_t` 新增 `ctrl`（NULL＝今日的 GPIO/LEDC 預設實作），
  舊 board 零改動。

## 4. 分期

| 期 | 內容 | 驗收 |
|---|---|---|
| **S1 ✅** | 契約 v2：`caps`／`set_window`／`present`／`wait`（optional）；SPI／I80 backend 實作；renderer 唔再砌 CASET／RASET；`nc_tft_ctrl` 抽象＋GPIO/LEDC 預設實作 | S3 ST7789 行為不變（`status display` 同一組數字、上板目視）；renderer_test／panel_test／i80_backend_test 全綠；build 0 warning |
| **S1.5 ✅** | 型號 class 改名／落地：component `display_renderer`→`sw/tft`；`nc_renderer_*`→`nc_tft_*`；`st7789.c`／`st7796.c` class＋`nc_tft_class_t` registry；bus adapter→`tft_bus_spi.c`／`tft_bus_i80.c`；控制腳→`tft_ctrl_gpio.c` |
| **S2a ✅** | display backend 搬入 `render_task`（面板／stage 鏈／overlay／submit／亮度）；`lvgl_task` 只生產頁面 job；2 頁 ring（PSRAM double buffer）＋背壓；PSRAM→SPI internal bounce | 已達：host 41/41、build 0x18a5f0；上板 `fail=0`／`drops=0`、underflow 0；滾動頁率 13.4→18.5 頁/s（+38%）、靜止 14.1→20.6（+46%）；`h_int` 48.5→31.6 KB（最終 lazy 30.9）；display-only（pixel=n）補 LCD-only render task，production OTA `en=1/fail=0` |
| **S2b** | async 輸出：`write_pixels` 回 token；backend 用 double buffer／等待上一筆完成；continuous window（`begin/present`）；chunk 32 KB 統一 | stage 同 SPI 真重疊；`fail=0`；host test＋上板 soak |
| **S3** | RGB framebuffer backend（P4 用 esp_lcd／IDF 6.1）＋ TE 同步；descriptor schema 加 framebuffer 段 | P4 RGB 面板上板（有硬件才做）；模擬／host 測試 |
| **S4 ◐（R4 ✔ 2026-12-17；FAT 來源＋cache 流程；ST7789 真機 ✔）** | **型號庫（由舊專案搬 9 個 controller）已落地**：descriptor schema v2；**FAT 來源＋cache**——repo 型號庫 `ports/panels/`（9 個，唔入 firmware）、來源 FAT `/data/tft/<ID>.json`、`tft_cache.c` 打包 `/data/cache/tft.ncst`（NCTFT；loader 只讀；`src=cache`）、`TFT.profile`＝檔名（JSON 冇 `id`）、project `data/tft/` seed；`panel_use` 切換；冇 embed／fallback／`_panels`／`_panel_lib`／`panel_pack`／labs；**read-ID probe／自動選 profile 未做** | 首版 R4 驗證（embedded 設計）見 status §7.786；FAT-only 來源版 §7.787；cache 流程 §7.788；**ST7789 真機 §7.789（cache 流程／seed／`panel_use`／cache-only PASS）**；ST7796（I80）＋其餘 7 個＋QSPI 未上板 |
| **S5** | 多 display／mirror／rotation 組合（如需要） | 按需求 |

## 5. 主要風險

| 風險 | 對策 |
|---|---|
| 改 window 責任會影響所有 panel | S1 保持命令序列 byte-for-byte 一致；用 renderer_test mock 驗 CASET/RASET 順序，再上板對照 |
| async 令 buffer 生命週期複雜 | token＋pipeline slot 擁有權；timeout／error 明示；先 S3（S3 板）後 P4 |
| 控制腳抽象拖慢現有板 | 預設 GPIO/LEDC 實作同今日一樣；board 唔提供 ctrl 就自動用預設 |
| RGB／DSI 冇硬件 | 只落 backend＋unit test；有 P4 面板才上板，唔靠估 |
| 一次改太多 | 每期獨立可 build／可回退；S1 唔 touch pipeline／UI |

> **R4 完成備註（2026-12-17）**：S4 的「型號庫」部分由 **TFT 驅動統一** 完成——型號 class 層退場、
> schema v2、9 個 controller 文件化、`tools/panel_use.py` 切換；首版用 build-time embed，用家同日
> 定案改 **FAT-only**（來源 `/data/tft/<ID>.json`、`ports/panels/` 型號庫、project seed），及後
> 補正 **cache 流程**（boot 掃來源→`/data/cache/tft.ncst`、loader 只讀 cache、`src=cache`）；
> 舊 `_panels`／`_panel_lib`／labs 已刪。read-ID 自動選型仍屬未做。設計契約
> [`tft-driver-unification.md`](tft-driver-unification.md)、首版數字 status §7.786（歷史）、
> FAT-only 來源版 §7.787（歷史）、cache 流程 §7.788、真機 §7.789、未上板清單
> [`tft-display.md`](../03_notes/tft-display.md) §8。

## 6. 需要用家拍板

> 2026-12-17：下面三項已按 S1／S2a／R4 落地（保留原文作歷史）。

1. **總線責任**：同意「window／present／wait 由 bus ops 負責，renderer 變薄」？
   （舊專案做法；推薦）
2. **先做邊期**：S1（契約＋控制抽象，低風險）→ S2（async／TE）→ S3（RGB/DSI）？
3. 有冇**具體痛點**要優先：P4 RGB 上屏？S3 動畫撕裂？expander 控制腳？型號庫？
