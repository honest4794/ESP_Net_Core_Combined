# `_panels/` — 面板 descriptor（內嵌型號；schema v2，2026-12-17）

> **一句話**：一份 JSON = 一個型號的完整驅動（初始化指令＋顯示指令＋模式設定）。
> `ports/_panels/` 係**內嵌**型號（build 時 `tools/panel_pack.py` 打包入 firmware）；
> `ports/_panel_lib/` 係**型號庫**（唔打包，用 `tools/panel_use.py` 上傳 FAT，或者搬入
> `_panels/` 再 build 先內嵌）。
> 腳位**永遠**在 `ports/hardware/<chip>/<board>/wiring.json`，descriptor 唔准有腳位。

## 檔案規則

- 檔名 = `id`（大小寫不敏感），例 `ST7789.json`；`id` 只准英數／底線／減號、最長 23 字元
  （`NC_PANEL_ID_MAX 24` 含 NUL）。
- 單一檔 ≤ **16384 B**（16 KiB，`NC_PANEL_JSON_MAX`）；超過＝明示錯誤（FAT 亦會拒絕，唔會截斷）。
- `tools/panel_check.py` 驗證：預設**同時**驗 `ports/_panels/` 同 `ports/_panel_lib/`（其中一個
  目錄唔存在就只驗存在嗰個）；`--dir <path>` 可以單獨驗一個目錄；重複 id（同目錄或跨目錄）＝error。
- `tools/panel_pack.py` **只 pack `ports/_panels/`**；`_panel_lib/` 唔會入 firmware。
- firmware 內建 `_panels/` 全部 descriptor；runtime 可以用 FAT `/data/panels/<ID>.json`
  覆蓋（優先於內嵌；壞檔／太大／id 唔配 → fallback 內嵌＋大聲 log）。
- `driver.json:TFT.profile` 選型號；`width/height/rotation/color_order/invert/init_variant`
  係 board 層 override（預設值喺 descriptor `panel` 段）。`tools/board.py check`：profile 喺
  `_panels/` 或 `_panel_lib/` 都接受；**只喺 `_panel_lib/`** 會 warn「未內嵌」；兩處都冇＝error。

## Schema v2

數值可以係 int 或者 `"0x.."` 字串；`cmd` 可以係 `regs` 名、`"0x.."` 或者 int。
以下 `.jsonc` 例子嘅 `//` 註解只係方便閱讀——真正 descriptor 要係**嚴格 JSON**（唔可以有註解）。

### Root

| 欄位 | 類型 | 必要 | 預設 | 意思 |
|---|---|---|---|---|
| `version` | int | 否 | `1` | 只可以 `1`／`2`；`init_delay_ms`／`init_repeat`／`reset` 只准 `version: 2` |
| `id` | string | 是 | — | 型號 id；要同檔名一致（大小寫不敏感） |
| `desc` | string | 否 | `""` | 人看的說明（firmware 內部 buffer 64 B，太長會截短） |
| `transport` | object | 是 | — | 介面；見下表 |
| `panel` | object | 是 | — | 模式設定；見下表 |
| `madctl` | object | 是 | — | `rot`（4 個值）＋`bgr_bit` |
| `colmod` | object | 是 | — | `RGB565`／`RGB888` 兩個 opcode |
| `regs` | object | 是 | — | 指令 opcode 表；見下表 |
| `init` | array | 是 | — | 初始化序列；非空、**≤64 條** |
| `variants` | object | 否 | `{}` | 逐層疊加嘅 variant 層；見下 |
| `display` | object | 否 | `{ "xy_bytes": 2 }` | CASET／RASET 座標 byte 數（1 或 2） |
| `init_delay_ms` | int | 否（v2） | `0` | **每條 `cmd`／`inv`** 之後嘅預設 delay（0..5000）；item 有寫 `delay_ms`（包括 0）就以 item 為準；`delay` op 唔加 |
| `init_repeat` | int | 否（v2） | `1` | 整個 `init` 重複幾次（1..8；RM67162＝3） |
| `reset` | object | 否（v2） | `{10,50,50,100}` | RST 時序；四個欄位各自 0..5000；可以只寫部分（其餘用預設），唔認得嘅 key＝error |

`reset` 欄位：`high_ms`（RST 初始 high）、`low_ms`（low pulse）、`post_ms`（拉返 high 之後）、
`wait_ms`（之後再等面板內部 reset）。時序：`high → low → high → 等 wait_ms`，喺 init 之前做**一次**
（唔會跟 `init_repeat` 重複）。預設 `{high_ms:10, low_ms:50, post_ms:50, wait_ms:100}`。

### `transport`

| 欄位 | 值 | 意思 |
|---|---|---|
| `kind` | `spi`／`i80`／`rgb`／`dsi` | 介面種類（renderer backend 會交叉核對；SPI descriptor 掛 I80、I80 descriptor 掛 SPI 會拒絕） |
| `lanes` | `1`／`2`／`4`／`8`／`16` | SPI 線寬；I80 只可以 8 或 16 |
| `dc` | bool | 4-wire SPI＝true；QSPI（`lanes` 4、無 DC）＝false；I80 一定 true（寫 false＝error） |
| `qspi` | object，可選 | `{ "cmd_opcode": "0x02", "write_opcode": "0x32" }`；只有 SPI-QSPI 用（opcode 0..255） |

- SPI 單線：`{ "kind": "spi", "lanes": 1, "dc": true }`（`qspi` 可以唔寫）。
- QSPI：`{ "kind": "spi", "lanes": 4, "dc": false, "qspi": { "cmd_opcode": "0x02", "write_opcode": "0x32" } }`。
  有寫 `qspi` 就唔會 warn；`lanes>1`、`dc=false` 而冇 `qspi` 會 warn（用預設 0x02／0x32）。
  backend 現時固定 0x02／0x32，`qspi` 欄位保留；**無參數 QSPI 命令會跟 1 byte dummy
  `0x00`**（對齊舊專案 adapter，例 0x11 SLPOUT／0x29 DISPON；未上板）。
- I80：`{ "kind": "i80", "lanes": 8, "dc": true }`；`transport.qspi` 唔需要（寫咗會 warn）。

### `panel`

| 欄位 | 值 | 預設 | 意思 |
|---|---|---|---|
| `width`／`height` | 1..4096 | 必要 | raw（直向）解析度 |
| `x_offset`／`y_offset` | 0..1024 | `0` | 窗口 offset（例 NV3030B `y_offset: 20`） |
| `rotation` | `0`／`90`／`180`／`270` | `0` | 預設 UI 方向（MADCTL 由 driver 計） |
| `color_order` | `RGB`／`BGR` | `RGB` | 顏色次序（BGR 會 OR 上 `bgr_bit`） |
| `invert` | bool | `false` | inversion；`inv` op 按呢個送 `inv_on`／`inv_off` |
| `color_format` | `RGB565_BE`／`RGB565_LE`／`RGB888` | `RGB565_BE` | pixel format（`BGR565_BE` 唔支援，panel_check 會擋） |
| `init_variant` | `0..3`，而且 ≤ variants 層數 | `0` | 要套用幾多層 variant（逐層疊加）；冇 `variants` 就只准 `0` |
| `backlight_active` | `0`／`1` | `1` | 背光有效電平 |

### `madctl`／`colmod`／`regs`

- `madctl.rot`：4 個 0..255 值，對應 rotation 0／90／180／270 嘅 MADCTL 基底；**可以重複**
  （SH8601 固定 `["0xF0","0xF0","0xF0","0xF0"]`）。`madctl.bgr_bit`：0..255（BGR 時 OR 上去）。
- `colmod.RGB565`／`colmod.RGB888`：0..255；`mode:"colmod"` 會按 `color_format` 揀。
- `regs`：opcode 表，**≤16 項**、名 **1..11 字元**（`NC_PANEL_NAME_MAX 12` 含 NUL）、值 0..255。
  必要項（9 個）：`slpout`、`madctl`、`colmod`、`caset`、`raset`、`ramwr`、`inv_on`、`inv_off`、
  `dispon`。其餘（`swreset`、`slpin`、`dispoff`、`teon`、`brightness`…）可以加，總數唔好過 16。
- 唔准出現 `pins`／`GPIO`／`gpio` 任何 key（腳位只喺 `wiring.json`）。

### `init`

`init` 係有序 array，非空、**≤64 條**。每項係物件，`op` 可以係：

| `op` | 欄位 | 意思 |
|---|---|---|
| `cmd`（預設） | `cmd`（必要）、`data`（可選，≤40 byte）、`delay_ms`（可選，0..5000）、`mode`（可選：`madctl`／`colmod`） | 送一條命令＋參數。`mode:"madctl"`／`"colmod"` 嘅值由 rotation／color_order／color_format 計，唔使寫 `data` |
| `inv` | `delay_ms`（可選，0..5000） | 按 `panel.invert` 送 `inv_on`／`inv_off`；冇寫就跟 `init_delay_ms` |
| `variant` | — | 展開 `variants` 層 `1..init_variant`（逐層疊加，見下） |
| `delay` | `delay_ms`（**必要**，0..5000） | 純延時；唔會再加 `init_delay_ms` |

- **delay 規則（v2）**：`cmd`（包括 `variants` 入面嘅命令）同 `inv` 之後，delay＝
  item 有寫 `delay_ms`（包括 `0`）就用 item，否則用 root `init_delay_ms`。`delay` op 只等自己嘅
  `delay_ms`。`init_delay_ms` 預設 0（＝舊行為）。
- **`init_repeat`**：整個 `init`（連 `variant` 展開出嚟嘅命令、`inv`、`delay` op）重複
  `init_repeat` 次；RM67162 要 3 次。
- 未知 `op`／未知 `mode`／`cmd` 唔喺 `regs` 又唔係 `"0x.."`／`data` 超 40 B／`delay` 冇
  `delay_ms` 全部係明示 error（`panel_check` 同 firmware 都會擋）。

### `variants`（逐層疊加）

```jsonc
"variants": {
  "1": [ { "cmd": "0xB2", "data": ["0x0C", "0x0C", "0x00", "0x33", "0x33"] }, ... ], // 最多 16 條
  "2": [ { "cmd": "0xB7", "data": ["0x75"] }, ... ],
  "3": [ { "cmd": "0xE0", "data": ["0xD0", "0x0D", ...] }, ... ]
}
```

- key 只准 `"1"`／`"2"`／`"3"`，而且要**由 `"1"` 連續**（有 `"2"` 冇 `"1"`＝error；有 `"1"`、`"3"` 冇 `"2"`＝error）。
- 每層係 array、**≤16 條命令**；每項同 `init` 嘅 `cmd` item 一樣（`cmd`／`data`／`delay_ms`；唔使寫 `op`）。
- `init_variant=N` 會依序跑 layer 1 → layer 2 → … → layer N（**累積**；v1 係「只跑第 N 層」，
  v2 已改）。所以 ST7789 `init_variant=2` ＝ layer 1＋layer 2（保留 layer 1 嘅電源參數）。
- 冇 `variants`（或者空 `{}`）就只准 `init_variant=0`；寫其他值＝error（唔再靜默唔送）。
- `init_variant` 超過實際層數＝error。driver.json `TFT.init_variant` 嘅可選值由
  `0 ＋ 1..層數` 推導（`tools/board.py` 會核對）。

### 上限一覽（要同 firmware `nc_tft_panel.h` 一致）

| 項目 | 上限 | 常數 |
|---|---:|---|
| `init` 命令數（整個序列） | 64 | `NC_PANEL_INIT_MAX` |
| 每條命令 `data` | 40 B | `NC_PANEL_PARAM_MAX` |
| `variants` 每層命令數 | 16 | `NC_PANEL_VARIANT_MAX` |
| `variants` 層數 | 3（`"1"`..`"3"`） | `NC_PANEL_VARIANT_LAYERS` |
| `regs` 項數 | 16 | `NC_PANEL_REG_MAX` |
| regs 名長度 | 11 字元（＋NUL＝12） | `NC_PANEL_NAME_MAX` |
| `id` 長度 | 23 字元（＋NUL＝24） | `NC_PANEL_ID_MAX` |
| descriptor 檔大細 | 16384 B（16 KiB） | `NC_PANEL_JSON_MAX` |
| driver.json `TFT.profile` | 23 字元（＋NUL＝24） | `NC_CFG_TFT_PROFILE_MAX` |

所有 cap（包括 `regs` 名長度）由 firmware parser **明示拒絕**，唔截斷、唔靜默跳過；
唯一會截短嘅係 `desc`（內部 buffer 64 B，只影響顯示）。
`tools/panel_check.py` 嘅上限要同 `nc_tft_panel.h` 一致；兩邊都改先好放寬。

## 型號例子

### ST7789（SPI 1-line＋DC；內嵌；真機驗證）

```jsonc
{
  "version": 2,
  "id": "ST7789",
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

### RM67162（QSPI 4-line、無 DC；型號庫；未上板）

```jsonc
{
  "version": 2, "id": "RM67162",
  "transport": { "kind": "spi", "lanes": 4, "dc": false,
                 "qspi": { "cmd_opcode": "0x02", "write_opcode": "0x32" } },
  "panel": { "width": 240, "height": 536, "rotation": 0, "color_order": "RGB", "invert": false },
  "reset": { "high_ms": 10, "low_ms": 300, "post_ms": 200, "wait_ms": 200 },
  "init_repeat": 3,
  "init": [ { "op": "cmd", "cmd": "slpout", "delay_ms": 120 }, ... ],
  "regs": { ..., "brightness": "0x51" }
}
```

QSPI 面板 wiring：`SPI.list[].GPIO.data` 填 4 條、`TFT.GPIO.dc=-1`；`driver.json:TFT.bus`
照舊 `{"type":"spi","index":N}`。

### ST7796（I80 8-bit；內嵌；本板冇 I80 面板，未實機驗）

```jsonc
{
  "version": 2, "id": "ST7796",
  "transport": { "kind": "i80", "lanes": 8, "dc": true },
  "panel": { "width": 320, "height": 480, "rotation": 0, "color_order": "RGB", "invert": false }
}
```

- 腳位來源：`wiring.json` 的 **`I80.list[index]`**（`data[]`／`wr`／`dc`／`freq`）＋
  `TFT.GPIO`（`cs`／`rst`／`bl`）。`driver.json:TFT.bus` 係 `{"type":"i80","index":N}`
  （唔喺 descriptor 寫腳位）。
- `lanes` 只可以 8／16；`dc` 一定 true；`transport.qspi` 唔需要。顯示指令同 SPI 面板一樣
  （CASET／RASET／RAMWR），renderer 唔變。

### 其他 schema v2 特點

- **SH8601**：`madctl.rot` 4 個都係 `0xF0`（固定方向）；`reset` 自訂；QSPI；init 內有 CASET／RASET。
- **NV3030B**：`panel.y_offset: 20`；`color_order: "BGR"`、`invert: true`；自訂 `reset`；冇 `swreset` op。
- **GC9A01／GC9D01／ILI9341／ST7735**：`init_delay_ms` 預設 delay；GC9D01 有 32 B 參數；
  ILI9341 自訂 `reset`。全部喺 `_panel_lib/`（未上板）。

## FAT 覆蓋（runtime descriptor）

- 裝置 FAT：`/data/panels/<ID>.json`；NC4 FILE 路徑係 `/panels/<ID>.json`（FILE 指令以 FAT 根
  `/data` 為基準）。
- **FAT 優先於內嵌**：有檔就用 FAT（`status display` 見 `src=fat`），冇就用內嵌（`src=embed`）。
  所以同一個 id 唔使 rebuild 都可以換內容／換型號。
- FAT 檔壞（JSON 錯／schema 錯／>16 KiB／id 同 profile 唔配）→ **拒絕＋fallback 內嵌＋大聲 log**。
- 如果型號**只喺 FAT**（例如由 `_panel_lib/` 上傳）而檔案壞 → 內嵌搵唔到 → 開機明示
  `panel ... 唔存在`（唔會黑箱）。
- 寫 FAT 要 `file_mode=1` claim（見 `docs/03_notes/fat-ownership.md`）。日常切換用
  `tools/panel_use.py` 就會自動 claim → put → confirm → reboot → 核對。
- `/data/config/driver.json` 唔存在時 `panel_use.py` 會**報錯並停**，唔會建立或覆寫成個 config。

## 型號庫同切換流程

| 目錄 | 角色 | 入唔入 firmware | 點用 |
|---|---|---|---|
| `ports/_panels/*.json` | 內嵌型號（現有板／測試用：ST7789、ST7796） | 會（`panel_pack`） | 直接 build；`driver.json:TFT.profile` 指住佢 |
| `ports/_panel_lib/*.json` | 型號庫（舊專案其餘 7 個 controller；隨時加） | 唔會 | `tools/panel_use.py` 上傳 FAT；或搬入 `_panels/` 再 build |
| `/data/panels/<ID>.json` | runtime descriptor（優先於內嵌） | — | `panel_use` 上傳；`status display` 見 `src=fat` |

### 一鍵切換：`tools/panel_use.py`

```bash
python tools/panel_use.py --list                         # 列 embedded＋library（唔使板、唔使 pyserial）
python tools/panel_use.py --dry-run --profile GC9A01     # 只印會上傳乜／TFT 會改成點
python tools/panel_use.py --port <PORT> --profile GC9A01 --addr 0x<CID>
```

真做流程：本地搵 descriptor（`_panels` 先、`_panel_lib` 後；id 大小寫不敏感；兩邊都有＝error）
→ 用 `panel_check` 同一套規則驗 → `claim`（`file_mode=1`）→ `mkdir /data/panels`
→ 上傳 `/data/panels/<ID>.json` → 讀 `/data/config/driver.json` → 改 `TFT` 段 → 寫返
driver.json → `confirm` 兩個檔（清 `.bak`）→ `reboot` → 等起機 → `status display` 核對
`en=1`／`panel=<ID>`／`src=fat`（上傳時）／`fail=0`。

如果 `driver.json` 唔存在／0 B／壞 JSON／冇 `TFT` 段：**error＋停**，唔會建立新 config、唔會
覆寫 driver.json。此時 panel descriptor 可能已經上傳（FAT 多咗個 descriptor 唔影響現有設定）；
工具會 `confirm` 咗已上傳嘅檔再 `release` FAT，並喺訊息講明。

- `TFT` 段會設：`enable=1`、`profile=<ID>`、`width/height=<descriptor panel>`、
  `rotation/color_order/invert/init_variant=<descriptor 預設>`；driver.json 其他 sections 同
  `TFT` 其他 keys（`bus`／`pipeline`／`brightness`／`_comment`…）保留。
- 覆寫：`--rotation 0|90|180|270`、`--color-order RGB|BGR`、`--invert 0|1`、
  `--variant N`（N ≤ descriptor variants 層數）。
- `--no-upload`：跳過上傳 descriptor（FAT 已有／已內嵌），仍改 driver.json。
- `--no-reboot`：寫完＋confirm＋release FAT（`file_mode=0`），唔 reboot、唔核對。
- `--addr 0x<CID>`：STATUS 單播（廣播 STATUS 預設 DROP）；亦會傳畀 FILE 指令。冇 `--addr`
  就照上傳／reboot，但會跳過開機後核對（明文 warn）。
- 只改 `TFT` 段；**唔改** `TFT.bus`／`wiring.json`。由 SPI 換 I80 型號（例 ST7796）或換 QSPI
  型號（RM67162／SH8601）之前，要自己改 `wiring.json` 嘅 `I80.list`／`SPI.GPIO.data`、
  `TFT.GPIO.dc` 同 `driver.json:TFT.bus.type`；否則開機 init 會失敗（`status display` 核對會報）。
- 唔使 rebuild：只改 FAT config，唔係 OTA。想完全唔用 FAT：把 JSON 放入 `ports/_panels/` 再 build。

## 未上板聲明（2026-12-17）

- **ST7789**：本 repo 唯一有真機硬件路徑嘅面板（Control-Panel-F；舊 profile 已真機驗證）。
- **ST7796（I80）**、**ST7735／GC9A01／GC9D01／ILI9341／NV3030B／RM67162／SH8601**：
  只有 host 驗證（parser／renderer／schema／命令數／參數／delay／reset／variants）＋舊專案
  `TFT.py` 對照；**未上板**。真機前要預期可能要調 init／方向／offset／reset 時序。

## 新增型號 5 步

1. **加 `<ID>.json`**：照上面 schema v2；`id`＝檔名；初始化序列由面板 datasheet／廠商 demo／
   舊 driver 抄。試新嘢先放 `ports/_panel_lib/`；想內嵌就放 `ports/_panels/`。
   腳位唔准寫入 descriptor（去 `wiring.json` 嘅 `TFT.GPIO`／`SPI`／`I80`）。
   QSPI 就 `SPI.GPIO.data` 4 條＋`TFT.GPIO.dc=-1`；I80 就 `I80.list` data／wr／dc。
2. **驗**：`python tools/panel_check.py` → PASS（會同時驗 `_panels`＋`_panel_lib`）。
   如果已經寫咗 `driver.json:TFT.profile`，再跑 `python tools/board.py check <board>`。
3. **揀交付方式**：
   - 留喺 `_panel_lib/`：唔 rebuild，用 `panel_use.py` 上傳 FAT（`src=fat`）。
   - 搬入 `_panels/`：build 後內嵌（`src=embed`）；`board.py` 唔會再 warn「只在型號庫」。
4. **切換**：`python tools/panel_use.py --dry-run --profile <ID>` 睇會改乜；
   再 `python tools/panel_use.py --port <PORT> --profile <ID> --addr 0x<CID>`（需要時加
   `--rotation`／`--color-order`／`--invert`／`--variant`）。
5. **核對＋記錄**：`status display` 要 `en=1`、`panel=<ID>`、`src=fat|embed`、`fail=0`；
   目視顏色／方向／窗口（offset）；同型號唔同面板（電壓／porch／gamma）用 `variants` 加層
   （`init_variant` 揀層）或者另開一個 id；未上板嘅型號要喺 README／notes 講明。

## 相關工具

- `tools/panel_check.py`：schema／caps／id／variants／腳位禁令 gate（run_all 有閘）。
- `tools/panel_pack.py`：build 時只 pack `_panels/` → `nc_panels_gen.c/.h`。
- `tools/panel_use.py`：一鍵切換（`--list`／`--dry-run`／上傳＋改 driver.json＋reboot＋核對）。
- `tools/board.py check`：`TFT.profile` 喺 `_panels`／`_panel_lib` 邊度、`init_variant` 範圍、
  `width/height` 覆核。
- `tools/nc4_file.py`／`tools/nc4.py`：底層 FAT 操作／reboot／`status display`。
