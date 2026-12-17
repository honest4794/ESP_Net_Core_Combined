# panel_port_lab — 舊 `TFT.py` ↔ schema v2 descriptor 對照（T2 型號庫）

> **性質**：一次性驗證 lab（T2 型號庫移植），唔係 firmware、唔會入 build、唔改 C／tools／docs。
> 對應 [TFT 驅動統一 plan §1.4／§3 T2](../../../docs/00_pm/tft-driver-unification.md)。
> 保留可以做 regression；唔要就成個目錄刪走。

## 目的

舊專案 `mp_Net-Core` 嘅 9 個 controller class（`slave/lib/hw/TFT.py`）係「真值」，
本 repo 要將佢哋搬成 schema v2 panel descriptor（`ports/_panels/`＋`ports/_panel_lib/`）。
呢個 lab 唔係靠肉眼抄表：

1. **真正執行**舊 `TFT.py`：用 `--old-repo` 指向本機 mp_Net-Core，注入 fake
   `machine`／`time`／`SpiBusAdapter`，真係 `new` 舊 class、行佢嘅 `init()`，
   記錄每一條 cmd、data bytes、delay、RST 時序、`set_window`。
2. **按新 C 語意模擬** descriptor：跟 `firmware/components/sw/tft/tft.c` 嘅
   `nc_tft_init()`（reset → `init_repeat` 次 init、`init_delay_ms`、item `delay_ms`、
   `delay` op、variants 逐層疊加、madctl／colmod 計算）行一次。
3. 逐 controller 比對：**init 命令數／每條 cmd 嘅 data bytes、delay（總 ms＋逐條）、
   reset（high/low/post/wait＋總時間）、init_repeat、MADCTL 表（4 rotation × RGB/BGR）、
   COLMOD（565/888）、transport、offset／window、panel 幾何**；ST7789 另外逐層驗
   cumulative variants（v1=9／v2=5／v3=2 對舊 `v>=1/v>=2/v>=3`）。
4. 舊 repo 有 port config 嘅型號（ST7789／ST7796／GC9A01／SH8601）順手讀舊
   `ports/.../config.json` 做 transport／panel 旁證。

**唔係**實機驗證：冇面板、冇像素輸出、冇 QSPI wire framing、冇電壓／時序實測。
「未上板」嘅型號只有舊碼對照＋host／schema 驗證（見下面「未上板」一節）。

## 怎麼跑

```bash
# 全部 9 個 controller；--old-repo 指去 mp_Net-Core checkout（要有 slave/lib/hw/TFT.py）
python modules/lab/panel_port_lab/compare.py --old-repo <path-to-mp_Net-Core>

# 只睇某幾個
python modules/lab/panel_port_lab/compare.py --old-repo <path-to-mp_Net-Core> \
    --id ST7735 --id GC9D01

# 抽出舊 TFT.py 嘅 init 序列／bytes（逐條 cmd、data、delay_after）
python modules/lab/panel_port_lab/compare.py --old-repo <path-to-mp_Net-Core> \
    --show-old NV3030B

# 睇 descriptor 模擬出嘅序列
python modules/lab/panel_port_lab/compare.py --old-repo <path-to-mp_Net-Core> \
    --show-new NV3030B

# README 結果表／機器可讀 JSON（Windows 擷取中文用 --out 寫 UTF-8 檔）
python modules/lab/panel_port_lab/compare.py --old-repo <path-to-mp_Net-Core> \
    --markdown --out out.md
python modules/lab/panel_port_lab/compare.py --old-repo <path-to-mp_Net-Core> \
    --json --out out.json
```

- **冇寫死任何本機路徑／用戶名**：舊 repo 一定要用 `--old-repo` 傳入；README／腳本
  只用 placeholder。Windows 用 `python`（Linux／WSL 可用 `python3`）。
- 退出碼：`0`＝冇 FAIL、`1`＝有 FAIL、`2`＝用法／路徑問題。
- 結果分三種：
  - `PASS`：所有比較一致（可能有已解釋嘅等價寫法／時序摺合）。
  - `PASS*`：只有**有意圖／已記錄**嘅差異（下面逐項列明）。
  - `FAIL`：有未解釋差異（會列第一個 diff 位置）。

### 腳本點抽舊碼

- 舊 base reset 由舊 `slave/lib/sys/bus_adapter.py` 嘅 `SpiBusAdapter.reset()`
  （low 50 ms → high 50 ms）＋`TFT.__init__` 嘅 `_sleep_ms(100)` 抽；class 自訂 reset
  （ILI9341／NV3030B／RM67162／SH8601）由事件流拆。
- `set_window` 有 wrapper：base class 記 `win_eff`（舊 adapter 收到嘅實際座標）；
  GC9D01／NV3030B 自訂 `set_window` 直接寫 raw `0x2A/0x2B/0x2C`，由 raw bytes 反推。
- 舊 class signature 嘅 `width/height/rotation/color_order/invert` 用 `inspect.signature`
  讀，唔靠人手抄。

## 結果（2026-12-17，worktree TFT 驅動）

| ID | 位置 | init 命令（舊→新） | data bytes（舊／新） | reset 新（high/low/post/wait＝ms） | repeat（舊→新） | reset+init 總 ms（舊→新） | MADCTL 4×rot／COLMOD 565/888 | transport | 對照 | 上板 |
|---|---|---|---|---|---:|---|---|---|---|---|
| ST7789 | `ports/_panels/ST7789.json` | 5→5（v0）<br>v1 14→14、v2 15→19、v3 17→21<br>層 9/5/2（cumulative） | 2 / 2 | 10/50/50/100＝210 | 1→1 | 380→380 | 00/60/C0/A0；bgr 08／55/66 | spi 1L+DC | PASS* | **已上板**（CP-F） |
| ST7796 | `ports/_panels/ST7796.json` | 18→19（+INVOFF） | 50 / 50 | 10/50/50/100＝210 | 1→1 | 930→930 | 00/60/C0/A0；bgr 08／55/66 | i80 8L+DC | PASS* | 未上板（I80 冇面板） |
| ST7735 | `ports/_panel_lib/ST7735.json` | 15→15 | 25 / 25 | 10/50/50/100＝210 | 1→1 | 350→360（+10） | 00/60/C0/A0；bgr 08／05/06 | spi 1L+DC | PASS* | 未上板 |
| GC9A01 | `ports/_panel_lib/GC9A01.json` | 50→50 | 134 / 134 | 10/50/50/100＝210 | 1→1 | 700→710（+10） | 08/68/C8/A8；bgr 08／55/66 | spi 1L+DC | PASS* | 未上板 |
| GC9D01 | `ports/_panel_lib/GC9D01.json` | 49→49 | 136 / 136 | 10/50/50/100＝210 | 1→1 | 690→700（+10） | 00/60/C0/A0；bgr 08／05/06 | spi 1L+DC | PASS* | 未上板 |
| ILI9341 | `ports/_panel_lib/ILI9341.json` | 21→21 | 62 / 62 | 5/20/150/200＝375 | 1→1 | 705→705 | 48/28/88/E8；bgr 08／55/66 | spi 1L+DC | PASS | 未上板 |
| NV3030B | `ports/_panel_lib/NV3030B.json` | 34→34 | 94 / 94 | 10/10/50/200＝270 | 1→1 | 480→480 | 00/60/C0/A0；bgr 08／05/05 | spi 1L+DC | PASS | 未上板 |
| RM67162 | `ports/_panel_lib/RM67162.json` | 18→18 | 12 / 12 | 10/300/200/200＝710 | 3→3 | 1130→1130 | 00/60/C0/A0；bgr 08／55/55 | spi 4L no-DC（QSPI 0x02/0x32） | PASS | 未上板 |
| SH8601 | `ports/_panel_lib/SH8601.json` | 7→7 | 11 / 11 | 10/150/200/200＝560 | 1→1 | 680→680 | F0/F0/F0/F0；bgr 08／55/55 | spi 4L no-DC（QSPI 0x02/0x32） | PASS* | 未上板 |

**9 controllers：3 PASS、6 PASS*、0 FAIL**（`python tools/panel_check.py` 另外 PASS：9 panels、0 error、0 warning）。

> 表內「init 命令」係舊 class 實際送出嘅 cmd 數 vs descriptor 模擬出嘅 cmd 數（default 配置）。
> ST7789 嘅 data bytes 係 v0 數；variant 層數另列。`+INVOFF` 同 `（+10）` 見下面 PASS* 解釋。

### PASS* 係咩（全部係有意圖／已記錄差異）

1. **ST7789 — rotation 90**：descriptor 跟本板 Control-Panel-F 用 `rotation: 90`；舊 class
   預設同舊 config 都係 `rotation: 0`（plan §1.4 保留 90）。其餘（w/h、RGB、invert、
   MADCTL 4 rot、COLMOD、reset、delay、variants）全部一致。
2. **ST7796 — I80 lanes 8 vs 舊 config 16**：descriptor 由 R2 起係 `i80 lanes: 8`
   （「原地」今次冇改）；舊 `ports/S3/ESP32-S3-N16R8-V1.0/config.json` 嘅 `I80.data`
   有 **16 條**（16-bit 並口），而且舊 `init_tft_i80` 全專案冇呼叫端（舊
   `doc/_archive/config_audit.md` §4.1）。另外舊 class signature 預設 `width=480,
   height=320`（w/h 對調），舊 config 用 `320×480`（同 descriptor）；lab 以舊 config
   為準並註明。已標記，未上板。
3. **ST7735／GC9A01／GC9D01 — reset 總時間 +10 ms**：新 default
   `reset.high_ms: 10` 多咗一段 initial high；舊 base reset 係直接 low→high（low 50／
   high 50／wait 100＝200 ms）。init 命令／bytes／每條 delay 全部一致，只係 reset 多
   10 ms（lead 已接受；`ST7789`／`ST7796` 因為舊 init 開頭有 10 ms，摺埋後總時間一樣）。
4. **SH8601 — BGR override**：舊 class 完全唔理 `color_order`／rotation，init 永遠寫
   `0x36 0xF0`；新 descriptor `madctl.rot = 4×0xF0`＋`bgr_bit 0x08`，預設 RGB → `0xF0`
   （同舊碼一致），但 driver.json 明確寫 `color_order: "BGR"` 會變 `0xF8`（舊碼冇呢個
   capability；RGB 4/4 一致、BGR 0/4 係超集）。

### 時序／命令對照重點

- **reset 摺合**：4 個自訂 reset 型號（ILI9341／NV3030B／RM67162／SH8601）舊碼係
  「base reset（200 ms）＋class 自己 reset」兩段；新 descriptor 摺成一次
  `high→low→high→wait`，`wait_ms = 200`（＝舊 base 總時間），**總時間完全一致**：
  ILI9341 375、NV3030B 270、RM67162 710、SH8601 560 ms。
- **ST7789／ST7796**：舊 init 開頭各有一個 `_sleep_ms(10)`；依 lead 指示「原地」唔加
  `delay` op，而新 default `reset.high_ms: 10` 剛好令 reset+init 總時間一致
  （ST7789 380→380、ST7796 930→930 ms）；lab 有註明。
- **所有 init delay 總和舊／新一致**：ST7789 170、ST7796 720、ST7735 150、GC9A01 500、
  GC9D01 490、ILI9341 330、NV3030B 210、RM67162 420、SH8601 120 ms。
- **delay 表達方式**（`--show-old`／正常輸出 "delay" 行都會列）：
  - ST7735／GC9A01：`init_delay_ms: 10`；ILI9341：`init_delay_ms: 10`＋尾 `delay` op 120；
    GC9D01：`init_delay_ms: 5`＋`delay` op 200＋dispon `delay_ms: 50`；
  - NV3030B：slpout item `delay_ms: 200`、dispon item `delay_ms: 10`（無預設 delay）；
  - RM67162：slpout `delay_ms: 120`、dispon `delay_ms: 20`、`init_repeat: 3`；
  - SH8601：slpout `delay_ms: 120`；ST7789／ST7796：全部用 item `delay_ms`。
- **ST7789 variants**：層 1／2／3＝9／5／2 條，逐條同舊 `v>=1`／`v>=2`／`v>=3` 對齊
  （層 2 係 B7 0x75、C0 0x80、C2 01 FF、C3 0x13、B0 00 E8；層 3 係 E0／E1）。
  舊 v1／v2／v3＝14／15／17 條；新 cumulative＝14／19／21 條——v2／v3 會多送 4 條
  被覆寫嘅中間值（B7／C0／C2／C3），**effective 最終 register 值一致**，非零 delay
  （slpout 120／dispon 50）位置一致。舊 v0 係 5 條；descriptor `init[]` 係 6 項
  （5 cmd＋1 `variant` op），plan 表「init 6」數嘅係 items。
- **ST7796**：舊 18 條 → 新 19 條（多一條 intentional `{op:"inv"}`，invert=false →
  `INVOFF 0x20`；舊 class init 冇送 INV）。保留令 `driver.json` 嘅 `invert` override
  有作用、default 0x20 同 reset 後反轉關一致。data bytes 50／50、delay 720／720。
- **data bytes**：全部 init 命令逐條 data 一致；總數見表。最大單條：GC9D01 `0x6E` 32 B
  （≤40）；GC9A01 最大 12 B；init 最多 GC9A01 50 條（≤64）。
- **COLMOD 忠於舊碼**：舊碼硬編碼嘅型號照填——NV3030B `0x05/0x05`、
  RM67162／SH8601 `0x55/0x55`；ST7735／GC9D01 `_colmod_value_for_bpp` → `0x05/0x06`；
  GC9A01／ILI9341 `0x55/0x66`；ST7789／ST7796 `0x55/0x66`。
- **MADCTL**：9 個型號 4 個 rotation × RGB／BGR 全部同舊碼一致（SH8601 BGR 例外，見
  PASS* #4）。GC9A01 base `0x08`（`0x08/0x68/0xC8/0xA8`）、ILI9341
  `0x48/0x28/0x88/0xE8`、SH8601 4×`0xF0`、其他 `0x00/0x60/0xC0/0xA0`；`bgr_bit 0x08`。
- **offset／window**：NV3030B 舊 custom `set_window` 加 `+20` 落 y（raw y 20..259）→
  descriptor `panel.y_offset: 20`，新 expected window `(0,20,239,259)` 一致；NV3030B
  init 第一條 `0x36 0x08` 保留（之後再送 mode madctl）。其他型號 offset 0，window 一致。
  RM67162／SH8601 舊 init 冇 `set_window`（新 renderer init 後自己設全屏窗口），已註明。
- **GC9D01**：舊 class 自訂 `set_window` 嘅 180/270 座標反轉**唔搬**（舊 LVGL 路徑本身
  繞過佢，plan §4）；rotation 0 窗口一致，rotation 180/270 要真機才可確認。
- **transport**：ST7789／GC9A01 有舊 config 旁證（1-line＋DC）；SH8601 舊 config
  `pins.dc=""`＋`SPI.data_pins` 4 條 → QSPI 4-line 無 DC；RM67162 舊 repo 冇 port
  config，按舊 class 註解（Waveshare `rm67162_qspi_init`）＋舊 `SpiBusAdapter` QSPI 路徑
  （`lane_count > 1`＋`dc=None`）定 QSPI 4-line；ST7735／GC9D01／ILI9341／NV3030B
  冇舊 config，按舊 `tft_drv` 用 `SpiBusAdapter`＋DC 定 1-line＋DC。

### 逐 controller 特別嘢（全部已由 lab 核對）

| ID | 舊碼 → descriptor 對應 |
|---|---|
| ST7789 | init 6 項＝5 cmd（slpout 120／madctl／colmod／inv／dispon 50）＋`variant` op；variants 層 1/2/3＝9/5/2 條，對舊 `v>=1`（B2,B7,BB,C0,C2,C3,C4,C6,D0）／`v>=2`（B7 0x75,C0 0x80,C2 01 FF,C3 0x13,B0 00 E8）／`v>=3`（E0,E1）；rotation 90（本板）。 |
| ST7796 | 18 條＋intentional `inv`（0x20）；SWRESET 120／SLPOUT 120；F0 0xC3→0x96；E0/E1 各 14 B；C5、E1、F0 0x69、DISPON 各 120 ms；320×480（舊 class signature 係 480×320，舊 config 320×480）、I80 lanes 8。 |
| ST7735 | 15 條；0x01 SWRESET、0x11；0xB1/B2/B3 等 porch；COLMOD 0x05/0x06；`init_delay_ms: 10`。 |
| GC9A01 | 50 條；第 19 條 `0x3A 0x55`、第 44 條 `0x36` madctl base `0x08`、第 47 條 `0x35` TEON、inv、0x29、最後 `0x11`；`init_delay_ms: 10`；最大 data 12 B（0x62/0x63）。 |
| GC9D01 | 48 條＋`delay` 200＋DISPON 50；`0x3A 0x05`（colmod，第 19 條）；`0x6E` **32 B**；`0x36` 第 47 條、`0x11` 第 48 條；冇 inv；`init_delay_ms: 5`；舊 custom `set_window` 唔搬。 |
| ILI9341 | 21 條；reset `{5,20,150,200}`＝375 ms；`0x36` 0x48/0x28/0x88/0xE8、`0x3A` 0x55/0x66；E0/E1 各 15 B；`0x11`→inv→`0x29`；每條 10 ms＋尾 `delay` 120。 |
| NV3030B | 34 條；**第一條 `0x36 0x08` 保留**；`0x3A 0x05`、`0x35 0x00`、madctl（預設 BGR→0x08）、inv（預設 invert→0x21）；`0x11` 200 ms、`0x29` 10 ms；`y_offset: 20`；reset `{10,10,50,200}`＝270 ms。 |
| RM67162 | 6 條 × `init_repeat: 3`＝18 條；`0x11` 120 ms→`0x36`→`0x3A 0x55`→`0x51 0x00`→`0x29` 20 ms→`0x51 0xD0`；reset `{10,300,200,200}`＝710 ms；QSPI 4-line 無 DC（0x02/0x32）。 |
| SH8601 | 7 條；`0x11` 120 ms→`0x36 0xF0`（madctl 4×0xF0）→`0x3A 0x55`→`0x2A 00 00 02 17`（CASET 0..0x217）→`0x2B 00 00 00 EF`（RASET 0..0xEF）→`0x51 0xFF`→`0x29`；reset `{10,150,200,200}`＝560 ms；QSPI 4-line 無 DC。 |

### 未上板（重要）

- **只有 ST7789 已上板**（本 repo Control-Panel-F SPI，2026-12-05 起真機驗證）。
- **ST7796**：本 repo 有 I80 host 路徑（`renderer_test`／`i80_backend_test`），但**本板
  冇 I80 面板**；舊 N16R8 嘅 I80 路徑本身未接通（舊 config_audit §4.1）。→ 標「未上板」。
- **`_panel_lib` 7 個（ST7735／GC9A01／GC9D01／ILI9341／NV3030B／RM67162／SH8601）**：
  只有 host／schema 驗證＋本 lab 舊碼對照，**全部未上板**。
- 上真機前要預期可能要調：init 電壓／gamma、方向／offset、reset 時序、QSPI 協議。
  真機驗過之後請更新 `ports/_panel_lib/README.md`、`docs/03_notes/tft-display.md`、
  `docs/00_pm/tft-driver-unification.md` 嘅「未上板」狀態。

### 已知風險（未上板，唔喺 lab 自動判定）

1. **QSPI 無參數命令 wire-level（已修，2026-12-17；仍未上板）**：lab 比對係 `TFT.py`
   邏輯命令（data 空）。對照時發現舊 `slave/lib/sys/bus_adapter.py` 嘅 `SpiBusAdapter`
   QSPI 分支對 `write_cmd_data(cmd, None)`／`write_cmd(cmd)` 會送 1 byte dummy `0x00`，
   而當時新 `nc_spi_bus.c` QSPI `nparams=0` 送 0 data bytes。**已修**：lead 喺
   `firmware/components/driver/drv_spi/nc_spi_bus.c` 嘅 QSPI `dev_cmd_locked()` 改成
   `nparams==0` 送 1 byte dummy `0x00`（有 params 不變），同舊 `SpiBusAdapter` 一致。
   原先受影響命令：RM67162 init `0x11`／`0x29`、SH8601 init `0x11`／`0x29`（有 data 嘅
   `0x36`／`0x3A`／`0x51`／CASET／RASET 本身冇影響）。**仍未上板**，真機要驗；lab 只
   比對 `TFT.py` 邏輯命令，唔會自動驗 wire framing（見上面「唔係實機驗證」）。
2. **ST7796 並口闊度**：舊 N16R8 config 16 條 data pins（16-bit）；新 descriptor
   8-bit（R2 原地）。如要對舊 N16R8 接線，要另改 `transport.lanes` 同 wiring。
3. **GC9D01 rotation 180/270**：舊自訂 `set_window` 反轉唔搬；預設 rotation 0 已對齊
   舊碼，但 180/270 行為未經真機確認。
4. **NV3030B rotation 90/270**：舊 `set_window` 係先 swap x/y 再加 y_offset；舊 config
   全部 rotation 0，新 descriptor 用 `panel.y_offset`（renderer 對 90/270 嘅 offset
   方向未經真機驗）。
5. **SH8601 BGR**：舊碼冇 BGR override；新 descriptor 寫 BGR 會 MADCTL `0xF8`（未上板）。
6. **QSPI opcode 欄位**：descriptor 保留 `0x02／0x32`；舊 `SpiBusAdapter` QSPI 用
   `0x02` 送 cmd／params、`0x32` 送 RAMWR，同新 backend 一致（lab 有核對 qspi 欄位）。

## 檔案

- `compare.py` — 對照腳本（舊 `TFT.py` 動態執行＋schema v2 模擬＋比對／輸出）。
- `README.md` — 本文件（結果表、PASS* 解釋、風險、未上板聲明）。

## 私隱／清理

- 唔會寫死本機絕對路徑、真實用戶名：舊 repo 由 `--old-repo` 傳入；例子用
  `<path-to-mp_Net-Core>`。
- 一次性 lab：唔入 build、唔影響 firmware／tools。要移除就刪成個
  `modules/lab/panel_port_lab/`；**唔好**刪 `ports/_panel_lib/` 或 `ports/_panels/` 嘅
  descriptor（佢哋係 T2 交付物）。
