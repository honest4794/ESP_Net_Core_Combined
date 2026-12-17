# TFT 驅動統一（文件化型號庫）— 設計與落地計劃

> **日期**：2026-12-17（worktree：TFT 驅動）
> **用家要求**：
> 1. 把 TFT 驅動統一成**一個統一 API**；
> 2. 之後**透過更新文件**添加新型號，唔使每個型號寫一份 C；
> 3. **唔需要把所有型號驅動都儲存入 firmware**；
> 4. 切換型號＝**更新設定**（driver.json 的 `TFT.profile`）。
>
> **參考**：舊專案 `mp_Net-Core`（`slave/lib/hw/TFT.py` 的 9 個 controller class＋
> `slave/driver/tft_drv.py` 的 driver map＋`slave/config.json` 的 `TFT` 段）。
> 本 repo 前作：`panel-descriptor-plan.md`（R1/R2 文件化）、`tft-generic-architecture.md`
> （S1/S1.5/S2a）。

## 0. 現況（2026-12-17 開工前）

- 已經有 **panel descriptor（JSON）＋ `nc_tft_*` renderer**：`ports/_panels/ST7789.json`、
  `ST7796.json` 由 `tools/panel_pack.py` 內嵌；FAT `/data/panels/<ID>.json` 可覆蓋。
- 仲留低 **型號 class 層**：`st7789.c`／`st7796.c`＋`tft_class.c`（全部 hook 都係 NULL），
  得 2 個型號；舊專案 9 個 controller 未搬。
- **未夠表達力**：`init` 上限 40 條、參數 16 B；舊專案 GC9A01 有 **50 條**、GC9D01 有
  **49 條＋32 B 參數**；`variants` 而家係「只展開第 N 層」，但舊 ST7789 係**逐層疊加**
  （v2 要保留 v1 的 B2/BB/C4/C6/D0、再加 B0 並覆寫 B7/C0/C2/C3）——現時 v2/v3 少送
  v1 電源參數；舊 driver 有**每條命令預設 delay**、**整個 init 重複 3 次**（RM67162）、
  **面板專屬 reset 時序**（ILI9341／RM67162／SH8601），descriptor 都表達唔到。
- 新 driver 只能靠 FAT 覆蓋；冇型號庫、冇一鍵切換工具；`board.py` 只認 `ports/_panels/`。

## 1. 定案

### 1.1 一個 API、型號＝資料

- 只有一條驅動路徑：`nc_tft_install()` → descriptor（JSON）→ `nc_tft_init()`／
  `nc_tft_set_window()`／`nc_tft_submit()`；SPI／QSPI／I80 都經同一個
  `nc_tft_bus_ops_t`。**移除型號 class 層**（`nc_tft_class*`、`st7789.c`、`st7796.c`、
  `nc_tft_class_id()`）：型號差異全部落 descriptor；加型號＝加 JSON，唔使改 C。
- 保留 `nc_tft_bus_spi`／`nc_tft_bus_i80` 兩個 backend；QSPI（4 線、無 DC）仍由
  `nc_spi_bus` 自動協議（opcode 0x02／0x32，同舊專案一致）。

### 1.2 邊個入 firmware、邊個係型號庫

| 目錄 | 角色 | 入唔入 firmware |
|---|---|---|
| `ports/_panels/*.json` | **內嵌**型號（現有板／測試用：ST7789、ST7796） | ✅ build 時 `panel_pack` 打包 |
| `ports/_panel_lib/*.json` | **型號庫**（舊專案其餘 7 個 controller；隨時加） | ❌ 唔打包；用家按需要複製去 FAT `/data/panels/` |
| `/data/panels/<ID>.json`（裝置 FAT） | runtime descriptor；**優先於內嵌** | — |

- 切換流程：`ports/_panel_lib/<ID>.json` →（`tools/panel_use.py`）上傳去
  `/data/panels/<ID>.json`、改 `/data/config/driver.json` 的 `TFT.profile`（同
  width/height/rotation/…）、reboot → `status display` 見到 `panel=<ID> src=fat`。
- **唔使 rebuild**；只有「要將某型號變成出廠內嵌」或「改 schema／C」才 build。
- 想完全唔用 FAT：把 JSON 放入 `ports/_panels/` 再 build（會內嵌）。

### 1.3 descriptor schema v2（向後相容 v1）

新增（root，全部可選；舊 descriptor 零改動，只係新 descriptor 用 v2）：

| 欄位 | 範圍 | 預設 | 意思 |
|---|---|---|---|
| `version` | 1／2 | 1 | 2＝支援下面新欄位；parser 收 1／2 |
| `init_delay_ms` | 0..5000 | 0 | 每條 `cmd`／`inv` 之後的**預設 delay**；item 有寫 `delay_ms`（包括 0）就以 item 為準；`delay` op 唔加 |
| `init_repeat` | 1..8 | 1 | 整個 `init` 序列重複幾次（RM67162＝3） |
| `reset` | 物件 | `{high_ms:10, low_ms:50, post_ms:50, wait_ms:100}` | RST 時序：high→low→high→等；每個 0..5000 |

- **`variants` 改成逐層疊加**：`init_variant=N` 依序執行 `variants["1"]` … `variants["N"]`；
  冇 `variants` 就只准 `init_variant=0`（設其他值＝明示錯誤，唔再靜默唔送）。layer key
  要由 `"1"` 連續；每層上限 `VARIANT_MAX` 條。
- **上限**：`INIT_MAX 40→64`、`PARAM_MAX 16→40`、`VARIANT_MAX 24→16`（每層；ST7789
  最多 9 條）；`PANEL_JSON_MAX 8 KB→16 KB`（超過＝明示錯誤，唔截斷）；`NC_CFG_TFT_PROFILE_MAX
  12→24`（同 `NC_PANEL_ID_MAX` 對齊）。`nc_panel_t` 靜態大細約 +3 KB（只 display build）。
- `madctl.rot` 可以 4 個相同值（SH8601 固定 `0xF0`）；`bgr_bit` 照舊。
- **descriptor 的 `id` 要同 `TFT.profile`（大小寫不敏感）一致**；FAT 檔案 id 唔對＝拒絕並
  fallback 內嵌。
- 唔變：`transport`（spi/i80/rgb/dsi）、`panel`（width/height/x_offset/y_offset/rotation/
  color_order/invert/color_format/init_variant/backlight_active）、`regs`、`init` ops
  （cmd／variant／inv／delay）、`display.xy_bytes`。
- QSPI opcode 欄位保留；backend 現時固定 0x02／0x32（同所有舊 QSPI 型號一致）。

### 1.4 舊專案 9 個 controller → descriptor

| ID | 位置 | bus | 尺寸 | init 數 | 特別嘢 |
|---|---|---|---|---:|---|
| ST7789 | `_panels` | SPI 1-line＋DC | 240×320 | 6＋variants 9/5/2 | 原地；修 cumulative variants；`version:2` |
| ST7796 | `_panels` | I80 8-bit | 320×480 | 18 | 原地；`version:2` |
| ST7735 | `_panel_lib` | SPI 1-line＋DC | 240×240 | 15 | COLMOD 0x05／0x06；`init_delay_ms:10` |
| GC9A01 | `_panel_lib` | SPI 1-line＋DC | 240×240 | 50 | `init_delay_ms:10`；MADCTL base 0x08；0x35 TEON |
| GC9D01 | `_panel_lib` | SPI 1-line＋DC | 240×240 | 49（48＋DISPON） | `init_delay_ms:5`；0x6E **32 B**；尾段 delay 200＋DISPON 50；舊 class 自訂 set_window **唔搬**（舊 LVGL 路徑本身繞過佢，見 §4） |
| ILI9341 | `_panel_lib` | SPI 1-line＋DC | 240×320 | 21 | `init_delay_ms:10`＋尾 120；`reset {5,20,150,200}`（舊碼 base 200＋class 175＝375）；MADCTL 0x48/0x28/0x88/0xE8 |
| NV3030B | `_panel_lib` | SPI 1-line＋DC | 240×240 | 34 | **`y_offset:20`**；COLMOD 0x05；預設 BGR＋invert；0x11 delay 200、DISPON 10；`reset {10,10,50,200}`（舊碼總 270） |
| RM67162 | `_panel_lib` | QSPI 4-line（無 DC） | 240×536 | 6×3 | `init_repeat:3`；`reset {10,300,200,200}`（舊碼 base 200＋class 510＝710）；0x51 亮度 |
| SH8601 | `_panel_lib` | QSPI 4-line（無 DC） | 536×240 | 7 | `reset {10,150,200,200}`（舊碼 base 200＋class 360＝560）；MADCTL 固定 0xF0；init 內 CASET/RASET |

- 所有 descriptor `version:2`；舊專案 config 全部 `rotation:0`，新 descriptor 保留舊 class
  預設值（ST7789＝rotation 90 跟現有板；其餘＝0）。
- **上板狀態**：**只有 ST7789 已上板**（Control-Panel-F）；ST7796（I80）本板冇 I80 面板、
  只有 host 路徑（R2 起如此）；7 個型號庫＋QSPI 面板**未上板**，只有 host 驗證＋舊碼對照。
- ST7796 舊 N16R8 config 的 `I80.data` 係 16 pins（16-bit）、舊 `init_tft_i80` 冇呼叫端；
  本 repo descriptor 由 R2 起係 I80 8-bit（原地保留，唔喺今輪改）——文件要寫明。

### 1.5 工具

- `tools/panel_check.py`：預設同時驗 `ports/_panels/` ＋ `ports/_panel_lib/`；schema v2
  欄位、上限、variants 連續、`init_variant` 範圍、id／檔名一致、腳位禁令；`--dir` 仍可
  單獨驗一個目錄。
- `tools/board.py`：`TFT.profile` 可以喺 `_panels` 或 `_panel_lib`；只喺 lib 就 warn
  「未內嵌，要上傳 FAT／或搬入 _panels」；`init_variant` 按 descriptor variants 推可選值。
- `tools/panel_use.py`（新）：切換型號一鍵工具。
  - `--list`：列 `_panels`／`_panel_lib` 型號（尺寸、embedded?、desc）。
  - `--port <PORT> --profile <ID>`：搵本地 descriptor → 驗證 → claim FAT → mkdir
    `/data/panels` → put `/data/panels/<ID>.json` → get `/data/config/driver.json` →
    改 `TFT`（`profile`、`width`、`height`、`rotation`、`color_order`、`invert`、
    `init_variant`；其餘 key／其他 device 保留）→ put → reboot → 等起機 →
    `status display` 核對 `panel`／`src`／`en`／`fail`。
  - 選項：`--rotation`／`--color-order`／`--invert`／`--variant` 覆寫；`--no-upload`
    （已喺 FAT 或內嵌）；`--no-reboot`；`--addr 0x<CID>`（STATUS 單播）；`--dry-run`。
  - 唔上板時 `--list`／`--dry-run` 都要跑得（tooling 自測）。
- `tools/panel_pack.py`：不變（只 pack `_panels`）；docstring 補 `_panel_lib` 角色。
- `tools/panel_check.py`、`board.py`、`run_all.sh` 的 gate 保持；`run_all` 仍然 45 支測試
  （唔新增 test binary；panel_test／tft_test 加 assertions）。

## 2. 檔案改動

- **核心 C**（lead）：`firmware/components/sw/tft/{nc_tft_panel.h,tft_panel.c,tft.c,CMakeLists.txt}`、
  `include/nc_tft.h`；刪 `include/nc_tft_class.h`、`tft_class.c`、`st7789.c`、`st7796.c`；
  `firmware/components/sys/config/include/nc_cfg_types.h`（profile 24）。
- **測試**（lead）：`tools/hosttest/panel_test/{main.c,run.sh}`（schema v2＋型號庫解析）、
  `tools/hosttest/tft_test/{main.c,run.sh,fixtures/}`（cumulative variants、repeat、
  init_delay、reset、init_variant 範圍）。
- **型號庫**（legacy-port）：`ports/_panel_lib/{ST7735,GC9A01,GC9D01,ILI9341,NV3030B,
  RM67162,SH8601}.json`、`ports/_panels/{ST7789,ST7796}.json`（version 2）、
  `modules/lab/panel_port_lab/`（舊 TFT.py ↔ JSON 對照工具＋結果）。
- **工具／README**（tooling）：`tools/panel_check.py`、`tools/board.py`、
  `tools/panel_use.py`、`tools/panel_pack.py`（docstring）、`tools/hosttest/run_all.sh`
  （註解）、`ports/_panels/README.md`、`ports/_panel_lib/README.md`。
- **文件**（docs）：`docs/02_guides/driver-config.md`、`docs/03_notes/tft-display.md`、
  `docs/00_pm/tft-generic-architecture.md`、`docs/00_pm/panel-descriptor-plan.md`、
  `docs/README.md`、`AGENTS.md`、`docs/00_pm/status.md`（§7.786）。

## 3. 任務

- [x] **T1 核心**：schema v2 parser＋renderer（cumulative variants、init_delay_ms、
  init_repeat、reset、id 核對、init_variant 範圍、caps）＋移除 class 層＋host tests。
- [x] **T2 型號庫**：7 個 legacy descriptor＋ST7789/ST7796 version 2＋舊 TFT.py 對照
  lab（逐 controller 命令數、參數、delay、reset、madctl、colmod、transport、offset）。
- [x] **T3 工具**：panel_check（雙目錄＋v2）、board.py（lib fallback＋variants）、
  panel_use.py（list／dry-run／上傳＋改設定＋reboot＋驗證）、README。
- [x] **T4 文件**：guides／notes／plans／AGENTS／status（最後填實測數字）。
- [x] **T5 驗證**：WSL `bash tools/hosttest/run_all.sh` → 45/45；`panel_check` PASS；
  `board.py` check；CP-F display build OK（TFT 0 warning；全 build 18 條既有）；獨立對照舊
  TFT.py；未上板要明講。

## 4. 已知取捨／風險

- **GC9D01 自訂 set_window**：舊 class 自己反轉 180/270 座標；但舊 LVGL 路徑用
  `bus_adapter.set_window` 繞過佢（`ui/lvgl/lvgl_init.py` 註解明講），即係從未喺 UI 路徑
  生效。新 renderer 同舊 LVGL 路徑一致（直接邏輯座標＋MADCTL），所以唔搬；rotation
  180/270 要真機才可確認。
- **NV3030B y_offset=20**：descriptor 用 `panel.y_offset`；rotation 90/270 時 offset 方向
  未經真機驗證（舊 config 全部 rotation 0）。
- **QSPI（RM67162／SH8601）**：本 repo 冇 QSPI 面板；`nc_spi_bus` 協議 0x02/0x32 同舊
  專案一致，但未上板。對照時發現舊 `SpiBusAdapter` 對「無參數 QSPI 命令」（0x11／0x29）
  會跟 1 byte dummy `0x00`，而 `nc_spi_bus` 原本送 0 data byte；已喺 `nc_spi_bus.c` 補返
  1 byte dummy（同舊碼一致，未上板）。
- **init 上限 64／參數 40**：超過＝明示 parse 錯誤（唔截斷）；`panel_check` 同步擋。
- **FAT 優先**：`/data/panels/<ID>.json` 壞檔會 fallback 內嵌；如果型號只喺 FAT（例如
  `_panel_lib` 上傳）而檔案壞 → 開機 `panel ... 唔存在`（明示 log，唔會黑箱）。
- **class 層退場**：日後真係有「文件表達唔到」的 code hook 才重新引入；現時 9 個型號
  全部文件化。
- **`panel.init_variant` 越界**：parser 而家明示拒絕（>3 或 > variants 層數）；FAT 手寫
  壞 descriptor 唔會再靜默變 0。
- **未上板**：唔會 OTA 未經同意；新 descriptor 只有 host＋舊碼對照。

## 5. 驗收（Definition of Done）

- [x] Host：`bash tools/hosttest/run_all.sh` → **45/45**（panel_test 109/109、tft_test 111/111）。
- [x] `python tools/panel_check.py` → PASS（2 embedded＋7 lib、0 error／0 warning）。
- [x] `python tools/board.py check ESP32-S3-Control-Panel-F` → 0 error／2 warning（既有 project sdkconfig）；
  新 lib profile 有明文提示。
- [x] `python tools/panel_use.py --list`／`--dry-run` 喺冇板下正常；`--help` OK。
- [x] CP-F display build rc=0（WSL、`idf=v6.1.1`）；TFT 相關 0 warning（全 build 18 條既有非 TFT warning）。
- [x] 獨立對照：9 個 descriptor 同舊 `TFT.py` 逐項一致（命令數／bytes／MADCTL／
      COLMOD／delay／reset／repeat／offset／transport）。
- [x] 文件：README／guides／notes／plan／AGENTS／status 已同步；未上板有明講。
- [x] 本地 commit（code `446a8659`＋本 docs commit；未 push）。

## 6. 實測結果（2026-12-17，worktree `dsh-825ebc7d-e1fd`）

- **Host**（WSL）：`bash tools/hosttest/run_all.sh` → **45/45**；`panel_test` **109/109**、
  `tft_test` **111/111**。
- **工具**：`python tools/panel_check.py` → PASS（9 panels：embedded 2、library 7、0 error／
  0 warning）；`board.py check ESP32-S3-Control-Panel-F` → 0 error／2 warning（既有
  project sdkconfig）；`board.py check` 全部板 → 0 error／34 warning（同 baseline）；
  `panel_use.py --list`／`--dry-run`／`--help` OK（`--list` 9 型號；`--dry-run ST7789`／
  `gc9a01` 正常）。
- **舊碼對照**：`modules/lab/panel_port_lab/compare.py` → 9 controllers：3 PASS
  （ILI9341／NV3030B／RM67162）、6 PASS*、0 FAIL；獨立 `panel_verify_lab/check_descriptors.py`
  → 9 controllers、**218 checks、FAIL=0、PASS* known deviations=14**（`t6_descriptor_report.json`）。
  已知差異：ST7789 rotation 90（本板）／
  cumulative 多送 4 條被覆寫中間值（最終 register 一致）；ST7796 I80 8-bit vs 舊 config 16-bit、
  +1 INV；ST7735/GC9A01/GC9D01 reset +10 ms；SH8601 BGR override；ST7789/ST7796 pre-delay 10ms
  未 encode。
- **Code-review 修正（T6 後）**：`color_format` 缺省 default 改為 `RGB565_BE`（原本
  memset 0＝LE，同 docs 唔一致）；`rotation` 可省（default 0，同 docs／panel_check 一致）；
  parser 收緊——整數欄位拒浮點、非字串 `color_order`／`color_format`／`op`／`mode`、
  `reset` 未知 key、空 `init`、`variants`／`qspi` 非物件、`qspi` opcode 非法全部明示 error。
- **Build**（WSL、`idf=v6.1.1`）：CP-F display（`ESP32-S3-Control-Panel-F`，`NC_DISPLAY=ON`）
  rc=0；**code commit `446a8659` clean rebuild** → `fw=446a8659`、image `0x181760`＝
  **1,578,848 B**、sha256 `a630a0724a1497b4588fb86f14cd6a5c443432076291aa3d85fb2550ad4aa121`；
  260 s（incremental；首次 clean build dir 457 s，`0x1813d0`＝1,577,936 B，係 parser 收緊前）。
  TFT 相關 0 warning；全 build 18 條既有 warning（pixel engine 1、render 1、LVGL
  deprecation 16）。
- **RAM/ROM**：`sizeof(nc_panel_t)` 2,932 → **6,160 B**（+3,228 B static；只 display build）。
  `_panels` 2 個內嵌（ST7789、ST7796）；`_panel_lib` 7 個唔入 firmware。
- **上板**：今輪**冇**新一輪上板／OTA；只有 ST7789 之前已上板；ST7796（I80）＋7 個型號庫＋
  QSPI＋`panel_use.py` 真機 upload/reboot 路徑全部**未上真板**。
- **Commit**：本地 commit `446a8659`（code／descriptor／tools／tests）＋下一個 docs commit
  （docs／status／AGENTS／plan），**未 push**。
