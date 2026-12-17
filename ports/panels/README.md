# `ports/panels/` — TFT 型號庫（FAT-only；schema v2，2026-12-17 定案）

> **一句話**：一份 `<ID>.json` = 一個型號嘅完整驅動（初始化指令＋顯示指令＋模式設定）。
> **檔名＝型號 profile＝`TFT.profile`**；JSON 內**冇 `id` 欄位**（有都會被忽略）。
> 呢度係 **repo 型號庫**（唯一來源，唔會入 firmware）；firmware **只讀**裝置 FAT
> `/data/tft/<ID>.json`——冇檔＝明示 `panel <ID> 唔存在`，**冇內建驅動、冇後備**。
> 腳位**永遠**在 `ports/hardware/<chip>/<board>/wiring.json`，descriptor 唔准有腳位。

```text
ports/panels/<ID>.json              repo 型號庫（唯一來源；唔入 firmware）
        │ tools/panel_use.py 上傳
        ▼
裝置 FAT /data/tft/<ID>.json        ★ 唯一 runtime 驅動來源
        │ driver.json: TFT.profile = "<ID>"（＝檔名）
        ▼
nc_tft_*（一個 loader／interpreter；無 class 層）

ports/project/<chip>/<board>/data/tft/<ID>.json
        │ build 時 tft_seed_gen.py 嵌成 FAT seed 表
        ▼
每次開機：缺檔才寫去 /data/tft/<ID>.json（已有檔唔覆蓋；**唔係 runtime 後備**）
```

## 檔案規則

- **檔名＝profile**：`<ID>.json`，`ID` 只准英數／底線／減號、**1..23 字元**（buffer 24 含 NUL）；
  同 `TFT.profile` 完全同一樣嘢。JSON 內**唔使**（亦唔應該）寫 `id`；寫咗都只會忽略。
  - `TFT.profile` 寫 `<ID>` 或 `<ID>.json` 都得（firmware／`panel_use.py`／`board.py` 會 strip
    `.json`）；建議統一寫 `<ID>`（例 `"profile": "ST7789"`）。
- 單一檔 ≤ **16384 B**（16 KiB，`NC_PANEL_JSON_MAX`）；超過＝明示錯誤（FAT 同樣拒絕，唔會截斷）。
- descriptor 係**嚴格 JSON**（唔可以有 `//` 註解）；數值可以係 int 或 `"0x.."`；`cmd` 可以係
  `regs` 名、`"0x.."` 或 int。
- `tools/panel_check.py`：預設驗 **`ports/panels/` ＋ 所有 `ports/project/*/*/data/tft/*.json`**
  （存在嗰啲）；`--dir <path>` 可單獨驗一個目錄。
  - 同一個目錄入面，大小寫唔分嘅同名 profile＝error（FAT／seed gen 都會撞）；
  - **跨目錄同名合法**：`ports/panels/ST7789.json` 同 project seed `data/tft/ST7789.json`
    可以同名但內容微調；project seed 之間同名都合法；各自都要過 schema 驗證。
  - 唔再檢查 `id` 欄位，亦唔要求 id 同檔名一致（根本冇 `id` 欄位；有都忽略）。
- **唯一 runtime 來源**：裝置 FAT `/data/tft/<ID>.json`。冇檔／解析失敗／太大 →
  `panel <ID> 唔存在` 或 parse error（明示）；`status display.src` 一律 `fat`。
- **出廠預置（project seed）**：`ports/project/<chip>/<board>/data/tft/<ID>.json`。
  build 時 `tools/tft_seed_gen.py` 會把該 project 的 `data/tft/*.json` 變 seed 表；
  **每次開機**（同其他 preset 一樣），`main.c` 見 `/data/tft/<ID>.json` 唔存在就寫 seed
  （**缺檔才寫、唔覆蓋**用戶改過嘅檔）。刪咗檔再 reboot 會自動 seed 返；要永久唔 seed 就移除
  project `data/tft/` 再 build。冇放 `data/tft/` 就唔 seed。seed 只係開機寫 FAT，**唔係** runtime 後備。
- `driver.json:TFT.profile` 選 FAT 檔名；`width/height/rotation/color_order/invert/init_variant`
  係 board 層 override（預設值喺 descriptor `panel` 段）。
- `tools/board.py check`（TFT 部分）：
  - `TFT.profile` 只當檔名（同 panel_check 一樣 regex、≤23）；
  - descriptor 來源：project seed `data/tft/<profile>.json` 優先 → 否則 `ports/panels/<profile>.json`；
  - 有 descriptor 就核 `width`／`height`（同 descriptor 唔同→warn）、`rotation`（0/90/180/270）、
    `color_order`（RGB/BGR）、`init_variant`（0..3 且 ≤ variants 層數）；
  - **只喺型號庫、project 冇 seed** → warn「未預載；可放 project data/tft 或上傳 FAT」；
  - **兩處都冇** → warn（唔係 error：FAT-only 之下裝置 FAT 可能有檔）；
  - project seed 有、型號庫冇（微調 copy）→ OK；`profile` 名唔合法＝error。
  - 其他 device 的 `profile` 檢查維持用 `ports/panels/`／`ports/_chips/`；TFT profile 唔要求
    repo 內一定存在。

## Schema v2

### Root

| 欄位 | 類型 | 必要 | 預設 | 意思 |
|---|---|---|---|---|
| `version` | int | 否 | `1` | 只可以 `1`／`2`；`init_delay_ms`／`init_repeat`／`reset` 只准 `version: 2` |
| `desc` | string | 否 | `""` | 人看的說明（≤63 B；太長會被截短） |
| `transport` | object | 是 | — | 介面；見下表 |
| `panel` | object | 是 | — | 模式設定；見下表 |
| `madctl` | object | 是 | — | `rot`（4 個值）＋`bgr_bit` |
| `colmod` | object | 是 | — | `RGB565`／`RGB888` 兩個 opcode |
| `regs` | object | 是 | — | 指令 opcode 表；見下表 |
| `init` | array | 是 | — | 初始化序列；非空、**≤64 條** |
| `variants` | object | 否 | `{}` | 逐層疊加嘅 variant 層；見下 |
| `display` | object | 否 | `{ "xy_bytes": 2 }` | CASET／RASET 座標 byte 數（1 或 2） |
| `init_delay_ms` | int | 否（v2） | `0` | 每條 `cmd`／`inv` 之後嘅預設 delay（0..5000）；item `delay_ms`（包括 0）可覆寫；`delay` op 唔加 |
| `init_repeat` | int | 否（v2） | `1` | 整個 `init` 重複幾次（1..8；RM67162＝3） |
| `reset` | object | 否（v2） | `{10,50,50,100}` | RST 時序；`high_ms`／`low_ms`／`post_ms`／`wait_ms` 各 0..5000；可只寫部分；未知 key＝error |

`reset` 時序：`high → low → high → 等 wait_ms`，喺 init 之前做**一次**（唔會跟 `init_repeat` 重複）。
預設 `{high_ms:10, low_ms:50, post_ms:50, wait_ms:100}`。

### `transport`

| 欄位 | 值 | 意思 |
|---|---|---|
| `kind` | `spi`／`i80`／`rgb`／`dsi` | 介面種類（renderer backend 交叉核對；SPI descriptor 掛 I80、I80 descriptor 掛 SPI 會拒絕） |
| `lanes` | `1`／`2`／`4`／`8`／`16` | SPI 線寬；I80 只可以 8 或 16 |
| `dc` | bool | 4-wire SPI＝true；QSPI（`lanes` 4、無 DC）＝false；I80 一定 true（寫 false＝error） |
| `qspi` | object，可選 | `{ "cmd_opcode": "0x02", "write_opcode": "0x32" }`（opcode 0..255；只有 SPI-QSPI 用） |

- SPI 單線：`{ "kind": "spi", "lanes": 1, "dc": true }`（`qspi` 可唔寫）。
- QSPI：`{ "kind": "spi", "lanes": 4, "dc": false, "qspi": { "cmd_opcode": "0x02", "write_opcode": "0x32" } }`；
  `lanes>1`、`dc=false` 而冇 `qspi` 會 warn（用預設 0x02／0x32）。
  **QSPI 無參數命令**（例 `0x11` SLPOUT／`0x29` DISPON）跟舊 adapter 送 **1 byte dummy `0x00`**；
  協議同舊專案一致（未上板）。
- I80：`{ "kind": "i80", "lanes": 8, "dc": true }`；唔需要 `transport.qspi`（寫咗會 warn）。

### `panel`

| 欄位 | 值 | 預設 | 意思 |
|---|---|---|---|
| `width`／`height` | 1..4096 | 必要 | raw（直向）解析度 |
| `x_offset`／`y_offset` | 0..1024 | `0` | 窗口 offset（例 NV3030B `y_offset: 20`） |
| `rotation` | `0`／`90`／`180`／`270` | `0` | 預設 UI 方向（MADCTL 由 driver 計） |
| `color_order` | `RGB`／`BGR` | `RGB` | 顏色次序（BGR 會 OR 上 `bgr_bit`） |
| `invert` | bool | `false` | inversion；`inv` op 按呢個送 `inv_on`／`inv_off` |
| `color_format` | `RGB565_BE`／`RGB565_LE`／`RGB888` | `RGB565_BE` | pixel format（`BGR565_BE` 唔支援） |
| `init_variant` | `0..3`，而且 ≤ variants 層數 | `0` | 要套用幾多層 variant（逐層疊加）；冇 `variants` 只准 `0` |
| `backlight_active` | `0`／`1` | `1` | 背光有效電平 |

### `madctl`／`colmod`／`regs`

- `madctl.rot`：4 個 0..255 值（rotation 0／90／180／270 嘅 MADCTL 基底）；**可以重複**
  （SH8601 固定 `["0xF0","0xF0","0xF0","0xF0"]`）。`madctl.bgr_bit`：0..255（BGR 時 OR 上去）。
- `colmod.RGB565`／`colmod.RGB888`：0..255；`mode:"colmod"` 按 `color_format` 揀。
- `regs`：opcode 表，**≤16 項**、名 **1..11 字元**、值 0..255。必要 9 個：`slpout`、`madctl`、
  `colmod`、`caset`、`raset`、`ramwr`、`inv_on`、`inv_off`、`dispon`。其餘（`swreset`、`slpin`、
  `dispoff`、`teon`、`brightness`…）可加，總數 ≤16。
- 唔准出現 `pins`／`GPIO`／`gpio` 任何 key（腳位只喺 `wiring.json`）。

### `init`

非空、**≤64 條**；每項係物件，`op` 可以係：

| `op` | 欄位 | 意思 |
|---|---|---|
| `cmd`（預設） | `cmd`（必要）、`data`（可選，≤40 B）、`delay_ms`（可選，0..5000）、`mode`（可選：`madctl`／`colmod`） | 送命令＋參數；`mode` 嘅值由 rotation／color_order／color_format 計 |
| `inv` | — | 按 `panel.invert` 送 `inv_on`／`inv_off` |
| `variant` | — | 展開 `variants` 層 `1..init_variant`（逐層疊加） |
| `delay` | `delay_ms`（**必要**，0..5000） | 純延時；唔會再加 `init_delay_ms` |

- **delay（v2）**：`cmd`（包括 variants 內嘅命令）同 `inv` 之後，item 有寫 `delay_ms`（包括 `0`）
  就用 item，否則用 `init_delay_ms`；`delay` op 只等自己嘅 `delay_ms`。
- **`init_repeat`**：整個 `init`（連 variants 展開嘅命令、`inv`、`delay` op）重複 `init_repeat` 次。
- 未知 `op`／未知 `mode`／`cmd` 唔喺 `regs` 又唔係 `"0x.."`／`data` 超 40 B／`delay` 冇
  `delay_ms` 全部明示 error；數值只收整數（浮點＝error）。

### `variants`（逐層疊加）

```jsonc
"variants": {
  "1": [ { "cmd": "0xB2", "data": ["0x0C", "0x0C", "0x00", "0x33", "0x33"] }, ... ],  // 每層 ≤16 條
  "2": [ { "cmd": "0xB7", "data": ["0x75"] }, ... ],
  "3": [ { "cmd": "0xE0", "data": ["0xD0", "0x0D", ...] }, ... ]
}
```

- key 只准 `"1"`／`"2"`／`"3"`，且**由 `"1"` 連續**（有 `"2"` 冇 `"1"`＝error；有 `"1"`、`"3"` 冇 `"2"`＝error）。
- 每層 array、≤16 條；每項同 `init` 嘅 `cmd` item（`cmd`／`data`／`delay_ms`；唔使 `op`）。
- `init_variant=N` 依序跑 layer 1 → … → layer N（**累積**；ST7789 `init_variant=2`＝layer 1＋layer 2）。
- 冇 `variants`（或空 `{}`）只准 `init_variant=0`；超過層數＝error。

### 上限一覽（要同 firmware `nc_tft_panel.h` 一致）

| 項目 | 上限 | 常數 |
|---|---:|---|
| `init` 命令數（整個序列） | 64 | `NC_PANEL_INIT_MAX` |
| 每條命令 `data` | 40 B | `NC_PANEL_PARAM_MAX` |
| `variants` 每層命令數 | 16 | `NC_PANEL_VARIANT_MAX` |
| `variants` 層數 | 3（`"1"`..`"3"`） | `NC_PANEL_VARIANT_LAYERS` |
| `regs` 項數 | 16 | `NC_PANEL_REG_MAX` |
| regs 名長度 | 11 字元（＋NUL＝12） | `NC_PANEL_NAME_MAX` |
| 檔名／profile（`TFT.profile`） | 23 字元（＋NUL＝24） | `NC_CFG_TFT_PROFILE_MAX` |
| descriptor 檔大細 | 16384 B（16 KiB） | `NC_PANEL_JSON_MAX` |

所有 cap 由 firmware parser **明示拒絕**（唔截斷、唔靜默跳過；`desc` 除外，只影響顯示）；
`tools/panel_check.py` 喺 build／上傳前同步擋。`tft_seed_gen.py` 亦會再驗檔名、JSON 大細同
合法 JSON。

## 型號例子

### ST7789（SPI 1-line＋DC；已上板；variants 9/5/2）

```jsonc
{
  "version": 2,
  "desc": "240x320 ST7789 SPI (Control-Panel-F); on-board verified",
  "transport": { "kind": "spi", "lanes": 1, "dc": true },
  "panel": { "width": 240, "height": 320, "rotation": 90, "color_order": "RGB",
             "invert": false, "color_format": "RGB565_BE", "init_variant": 0 },
  "madctl": { "rot": ["0x00", "0x60", "0xC0", "0xA0"], "bgr_bit": "0x08" },
  "colmod": { "RGB565": "0x55", "RGB888": "0x66" },
  "regs": { "slpout": "0x11", "madctl": "0x36", "colmod": "0x3A", "caset": "0x2A",
            "raset": "0x2B", "ramwr": "0x2C", "inv_on": "0x21", "inv_off": "0x20",
            "dispon": "0x29" },
  "init": [
    { "op": "cmd", "cmd": "slpout", "delay_ms": 120 },
    { "op": "cmd", "cmd": "madctl", "mode": "madctl" },
    { "op": "cmd", "cmd": "colmod", "mode": "colmod" },
    { "op": "variant" },
    { "op": "inv" },
    { "op": "cmd", "cmd": "dispon", "delay_ms": 50 }
  ],
  "variants": { "1": [ /* 9 條 */ ], "2": [ /* 5 條 */ ], "3": [ /* 2 條 */ ] },
  "display": { "xy_bytes": 2 }
}
```

### RM67162（QSPI 4-line、無 DC；未上板）

```jsonc
{
  "version": 2,
  "desc": "240x536 RM67162 QSPI 4-line; legacy TFT.py port (not on board)",
  "transport": { "kind": "spi", "lanes": 4, "dc": false,
                 "qspi": { "cmd_opcode": "0x02", "write_opcode": "0x32" } },
  "panel": { "width": 240, "height": 536, "rotation": 0, "color_order": "RGB", "invert": false },
  "reset": { "high_ms": 10, "low_ms": 300, "post_ms": 200, "wait_ms": 200 },
  "init_repeat": 3,
  "init": [ { "op": "cmd", "cmd": "slpout", "delay_ms": 120 }, ... ],
  "regs": { ..., "brightness": "0x51" }
}
```

- QSPI wiring：`SPI.list[].GPIO.data` 填 4 條、`TFT.GPIO.dc = -1`；`driver.json:TFT.bus` 照舊
  `{"type":"spi","index":N}`。無參數命令送 1 byte dummy `0x00`。
- **SH8601**：`madctl.rot` 4 個都係 `0xF0`；自訂 `reset`；init 內 CASET／RASET。
- **ST7796**：`{ "kind": "i80", "lanes": 8, "dc": true }`（320×480）；wiring 用
  `I80.list[index]`（`data[]`／`wr`／`dc`／`freq`）＋`TFT.GPIO`（`cs`／`rst`／`bl`），
  `driver.json:TFT.bus` = `{"type":"i80","index":N}`。`lanes` 只可 8／16；`dc` 一定 true。
- **NV3030B**：`panel.y_offset: 20`；`color_order: "BGR"`、`invert: true`；自訂 `reset`；COLMOD 0x05。
- **GC9A01／GC9D01／ILI9341／ST7735**：`init_delay_ms` 預設 delay；GC9D01 有 32 B 參數；
  ILI9341 自訂 `reset`。

## 型號庫、FAT 同 project seed

| 位置 | 角色 | 入唔入 firmware | 點用 |
|---|---|---|---|
| `ports/panels/<ID>.json` | **repo 型號庫**（9 個 controller；唯一來源） | ❌ | `panel_use.py` 上傳 FAT；或者複製做 project seed |
| `ports/project/<chip>/<board>/data/tft/<ID>.json` | **出廠預置**（project seed） | build 時做 seed 表 | 每次開機缺檔時寫去 FAT（同其他 preset） |
| 裝置 FAT `/data/tft/<ID>.json` | **唯一 runtime 驅動來源**（`src=fat`） | — | loader 只讀呢度；冇檔＝明示 error |

- 目前 seed：`ports/project/S3/ESP32-S3-Control-Panel-F{,-ModeTest}/data/tft/ST7789.json`。
- **FAT 路徑**：裝置 FAT `/data/tft/<ID>.json`。NC4 FILE 以 FAT 根 `/data` 為基準 →
  `/tft/<ID>.json`（寫 `/data/tft/...` 會變 FAT `/data/data/tft/...`）；USB MSC／WebMaster 用
  FAT 路徑 `/data/tft/<ID>.json`。
- **冇檔／壞檔／>16 KiB**：`panel <ID> 唔存在`／parse error（明示）；`status display` 嘅
  `panel`、`src`（一律 `fat`）、`fail` 會反映。冇任何內建驅動可以後備。

### 一鍵切換：`tools/panel_use.py`

```bash
python tools/panel_use.py --list                          # 列 ports/panels/ 型號（唔使板、唔使 pyserial）
python tools/panel_use.py --dry-run --profile ST7789     # 只印會上傳乜／TFT 會改成點
python tools/panel_use.py --port <PORT> --profile GC9A01 --addr 0x<CID>
python tools/panel_use.py --port <PORT> --profile ST7789 --no-upload --addr 0x<CID>  # FAT 已有（seed／之前上傳）
python tools/panel_use.py --port <PORT> --profile ST7789 --no-reboot
```

真做流程：讀 `ports/panels/<ID>.json`（大小寫不敏感；canonical＝檔名 stem）→ 用 `panel_check`
同一套規則驗 → `claim`（`file_mode=1`）→ `mkdir /data/tft` → 上傳 `/data/tft/<ID>.json`
→ 讀 `/data/config/driver.json` → 改 `TFT` 段 → 寫返 driver.json → `confirm` 上傳咗嘅檔（清
`.bak`）→ `reboot` → 等起機 → `status display` 核對 `en=1`／`panel=<ID>`／`src=fat`／`fail=0`。

- `TFT` 段會設：`enable=1`、`profile=<ID>`、`width/height=<descriptor panel>`、
  `rotation/color_order/invert/init_variant=<descriptor 預設>`；driver.json 其他 sections 同
  `TFT` 其他 keys（`bus`／`pipeline`／`brightness`／`_comment`…）保留。
- 覆寫：`--rotation 0|90|180|270`、`--color-order RGB|BGR`、`--invert 0|1`、
  `--variant N`（N ≤ descriptor variants 層數）。
- `--no-upload`：跳過上傳，假設 FAT 已有該檔（project seed 或之前上傳）；仍改 driver.json。
- `--no-reboot`：寫完＋confirm＋release FAT（`file_mode=0`），唔 reboot、唔核對。
- `--addr 0x<CID>`：STATUS 單播（廣播 STATUS 預設 DROP）；亦傳畀 FILE 指令。冇 `--addr`
  就照上傳／reboot，但跳過開機後核對（明文 warn）。
- 只改 `TFT` 段；**唔改** `TFT.bus`／`wiring.json`。SPI→I80（ST7796）或 QSPI（RM67162／SH8601）
  要自己改 wiring／`TFT.bus`。
- `/data/config/driver.json` 唔存在／0 B／壞 JSON／冇 `TFT` 段：**error＋停**，唔會建立或覆寫
  driver.json；此時 descriptor 可能已上傳（工具會 confirm 已上傳嘅檔再 release FAT，並在訊息講明）。
- 唔使 rebuild（只改 FAT）；要出廠預置才需要把 JSON 放 project `data/tft/` 再 build。

### 微調某個驅動（複製一份、改名、改內容）

```bash
cp ports/panels/ST7789.json ports/panels/ST7789_slow.json
# 改 ST7789_slow.json 內容（例加大 delay／改 gamma）；唔使改任何 id
# 上傳並切換：
python tools/panel_use.py --port <PORT> --profile ST7789_slow --addr 0x<CID>
# 出廠預置（可選）：
cp ports/panels/ST7789_slow.json ports/project/S3/ESP32-S3-Control-Panel-F/data/tft/ST7789_slow.json
```

- 新檔名＝新型號 profile；`TFT.profile` 寫 `ST7789_slow` 就得，**唔使改 C／唔使 rebuild**。
- 原名 `ST7789.json` 可以保留唔動；兩份可以並存（同名跨目錄合法，同目錄唔可以大小寫撞名）。
- JSON 內就算有 `id` 都會被忽略；profile 名只准英數／底線／減號、≤23 字元。

## 未上板聲明（2026-12-17）

- **ST7789**：唯一已上板型號（Control-Panel-F；舊 profile 真機驗證）。
- **ST7796（I80）**、**ST7735／GC9A01／GC9D01／ILI9341／NV3030B／RM67162／SH8601**：
  只有 host 驗證（schema／命令數／參數 bytes／delay／reset／repeat／variants／transport）＋舊專案
  `TFT.py` 逐項對照；**未上板**（QSPI 面板亦未有硬件）。
- **project seed → FAT**（每次開機缺檔補回）同 **`panel_use.py` 真機 upload／reboot 路徑**：
  未上真板；只經 build／host／假 subprocess 層＋code review。真機前要預期可能要調 init／方向／
  offset／reset 時序。

## 新增型號 5 步

1. **加 `<ID>.json`** 去 `ports/panels/`：照上面 schema v2；**檔名＝profile**、唔寫 `id`；
   init 序列由 datasheet／廠商 demo／舊 driver 抄。腳位唔准入 descriptor（去 `wiring.json` 嘅
   `TFT.GPIO`／`SPI`／`I80`）；QSPI 就 `SPI.GPIO.data` 4 條＋`TFT.GPIO.dc=-1`。
2. **驗**：`python tools/panel_check.py` → PASS（同時驗 `ports/panels/`＋所有 project `data/tft/`）；
   `--dir ports/panels` 可單獨驗。如果已寫 `driver.json:TFT.profile`，再跑
   `python tools/board.py check <board>`。
3. **上板**：`python tools/panel_use.py --dry-run --profile <ID>` 睇會改乜；再
   `python tools/panel_use.py --port <PORT> --profile <ID> --addr 0x<CID>`（需要時加
   `--rotation`／`--color-order`／`--invert`／`--variant`）。
4. **出廠預置（可選）**：複製到 `ports/project/<chip>/<board>/data/tft/<ID>.json` → build
   （`tft_seed_gen.py` 做 seed；每次開機缺檔才寫 FAT，唔覆蓋；要永久唔 seed 就移除 project
   `data/tft/` 再 build）。
5. **核對＋記錄**：`status display` 要 `en=1`、`panel=<ID>`、`src=fat`、`fail=0`；目視顏色／方向／
   窗口（offset）；同型號唔同面板（電壓／porch／gamma）用 `variants` 加層或複製改名做微調 copy；
   未上板型號要喺 README／notes 講明。

## 相關工具

- `tools/panel_check.py`：schema／caps／variants／腳位禁令 gate（run_all 有閘；預設驗型號庫＋seeds）。
- `tools/panel_use.py`：一鍵切換（`--list`／`--dry-run`／上傳 FAT＋改 driver.json＋reboot＋核對）。
- `tools/board.py check`：`TFT.profile` 檔名／seed 優先／`init_variant` 範圍／尺寸覆核。
- `tools/tft_seed_gen.py`：build 時把 project `data/tft/*.json` 變 FAT seed 表。
- `tools/nc4_file.py`／`tools/nc4.py`：底層 FAT 操作／reboot／`status display`。
