# `driver.json`：應用硬件（device）層設定指南

> **這一頁給誰**：要微調 `/data/config/driver.json`（尤其 LED）的人。
> **一句話**：**腳位永遠在 `hardware.json`**；`driver.json` 只講「用邊個 backend、引用邊條 bus、
> 幾多 lane、每 lane 幾粒、線材格式、時序」。
>
> 目前 firmware **LED＋TFT** 已實作（LED 另有 `WS2812`／`led` 別名；TFT 2026-12-05 起，
> 型號＝descriptor，見 §2.5）。PCA9685／SDcard／GT1151Q／HUSB238／uartMotor／XL9555
> 寫 `enable=1` 會開機大聲 warn、唔會生效。
>
> 實際值以 project `data/config/` 為準（`ports/presets/` 已移除；coverage 見 [`schema-coverage.md`](../03_notes/schema-coverage.md)）
> ｜schema 一覽：[`config-schema.md`](config-schema.md) §1
> ｜權威 code：`firmware/components/sys/config/nc_cfg_load.c` 的 `apply_devices()`／`apply_dev_led()`

---

## 1. 三個位置、邊個贏

| 次序 | 位置 | 邊個改 | 幾時生效 | 備註 |
|---|---|---|---|---|
| 1（最高） | 裝置 FAT `/data/config/driver.json` | USB MSC／WebMaster／`nc4_file.py` | **reboot** | B02 讀；舊名 `devices.json` 都接受（只限 FAT） |
| 2 | `ports/project/<chip>/<board>/data/config/driver.json`（project 鏡像） | 開發者 | rebuild＋OTA；裝置已有舊檔要 `fs_format` 才重新 seed | CMake 優先嵌入這個檔；由 `sync_driver_presets.py` 從板層生成 |
| 3（build-time 真相） | `ports/hardware/<chip>/<board>/driver.json` | 開發者 | rebuild（`--fresh`） | `ncportgen` 生成 `preset_driver.json` 嵌入；板子換了就是改這裡 |

- **seed 只補缺**：FAT 已有 `driver.json` 就永遠唔覆蓋；要出廠狀態：
  `nc4_file.py set '{"System":{"fs_format":1}}' 1` → reboot。
- **腳位不在這裡**：LED 的資料腳在 `hardware.json` 的 `I80.list[]`／`SPI.list[]`；
  `driver.json` 用 `bus:{type,index}` 引用。改腳位要改 `hardware.json`（runtime 可改，reboot 生效）。
- 驗證一致性：`status cfg` 的 `act.match`（FAT 的 hardware／driver 同 build 預置一唔一致）、
  `schema.bad`（code 造出的 record 同 schema 有冇 drift）。

---

## 1.5 定案形狀：`LED_WS2812`（2026-11-28；2026-12-03 加 RMT）

> **所有 I80／RMT WS2812 一律用這個形狀**。legacy `LED` 段只保留兩個例外：
> 時脈式燈（WS2801／APA102，走 SPI）同 `backend:"mock"` 測試；舊 I80／RMT `LED`
> 設定已全部遷移，host gate（`portgen_test/test_led_schema.py`）會擋返轉頭。

```json
{
  "version": 1,
  "LED_WS2812": {
    "enable": 1,
    "list": [
      { "bus": { "type": "i80", "index": 0 }, "px": 256, "order": "GRB", "d_stay": 0 },
      { "bus": { "type": "i80", "index": 1 }, "px": 256, "order": "GRB", "d_stay": 0 }
    ]
  }
}
```

- **一份 `LED_WS2812` 只表達一個 backend**（legacy `nc_led_cfg_t` 只有一個 bus）：
  `list[0].bus.type` 決定 family，其餘 item 一定要一致。
- `bus` 引用 hardware 層**同一個名的 list**（腳位永遠不在這裡）：

  | `bus.type` | `bus.index` 意思 | `list` 限制 |
  |---|---|---|
  | `i80` | 第幾條 data line（0..N-1，對 `wiring.I80.list[0].data[]`） | 1..16 項；`lanes` = 項數 |
  | `rmt` | `wiring.RMT.list[]` 的通道 index（gpio 在該通道） | **只可以 1 項**（一條通道一條線；多線 RMT 要等 render 支援多後端） |

- `px` = 每條線幾顆：
  - i80：每條線可以有自己內容／不同 px（frame = Σpx、DMA 時間 = max(px)、短線尾出 reset）；
  - rmt：一條線，`px` 就是整條。
- `order`：`GRB`／`RGB` → `ws2812`；`GRBW`／`RGBW` → `ws2812w`。
- **冇 `timing`／`format`／`backend`／`lanes`**：格式由 `order` 決定、時序由 driver 內建預設。
- `enable=0` = 整組明確唔用（`list` 可以空）；`enable=1` 但 list 空 = invalid。
- runtime：FAT 的 `/data/config/driver.json` 同一個形狀；`apply_devices()` 優先讀
  `LED_WS2812`，冇才讀 legacy `LED`（`devices.json` 係舊名，仍然接受；legacy 只限
  mock／SPI 時脈式燈，唔好再用喺 I80／RMT WS2812）。
- `LED_PCA9685`（2026-12-22）：逐塊獨立 address（`list[].address[]`）、`px` 1..16、
  `d_stay` 12-bit；render_task 內 `pca` backend＋async `drv_i2c` transport
  （唔用 ALLCALL 0x70）；見 status §7.905／§7.906。
  其他系列（`LED_PWM`／`LED_APA102`）config 已預留，backend 未實作。

## 2. 完整可複製範例

### A. S3 + 1 lane × 256 px WS2812（GPIO1，直驅 I80）— 你手上 Zero 類

`hardware.json`（腳位）：

```json
"I80": {
  "enable": 1,
  "list": [ { "data": [1], "freq": 80000000 } ]
}
```

`driver.json`：

```json
{
  "version": 1,
  "LED_WS2812": {
    "enable": 1,
    "list": [
      { "bus": { "type": "i80", "index": 0 }, "px": 256, "order": "GRB", "d_stay": 0 }
    ]
  }
}
```

build 層要開 I80＋相同幾何（`sdkconfig.defaults`；改完 `--fresh`；2026-12-22 起只有直驅版，唔再有 I80_DIRECT 選項）：

```text
CONFIG_NETCORE_PIXEL=y
CONFIG_NETCORE_PIXEL_I80=y
CONFIG_NETCORE_PIXEL_I80_PINS="1"       # 同 hardware.json data 對上（Kconfig 是 fallback）
CONFIG_NETCORE_PIXEL_I80_LANES=1
CONFIG_NETCORE_PIXEL_LEDS=256
CONFIG_NETCORE_CONTENT=y
```

> 直驅版只 route 真正接燈的 lane；`data` 之外的 dummy 腳唔會出現在波形。真面板用同一個
> 直驅 driver，填返 wr／dc／cs 就可以（esp_lcd 路已於 2026-12-22 移除；見 status §7.888）。

### B. 2 lane × 256 px（例：`ports/project/S3/ESP32-S3-Generic-PSRAM/` 設定）

```json
{
  "version": 1,
  "LED_WS2812": {
    "enable": 1,
    "list": [
      { "bus": { "type": "i80", "index": 0 }, "px": 256, "order": "GRB", "d_stay": 0 },
      { "bus": { "type": "i80", "index": 1 }, "px": 256, "order": "GRB", "d_stay": 0 }
    ]
  }
}
```

- `hardware.json` 的 `I80.list[0].data` 要有 **≥ 2 支**（例：`[14, 15]`）；item i 對應第 i 條 data line。
- 總像素 = `lanes × px` = 512；`system.json` 的 `num_pixels` 寫 512（資訊用，方便核對）。
- 環大小 = `64 B 表頭 + px×4` × 3 格 × lane 數。

### C. SPI 時脈式燈（APA102／WS2801；legacy `LED` 例外）

```json
{
  "LED": {
    "enable": 1, "backend": "spi", "bus": { "type": "spi", "index": 0 },
    "lanes": 1, "px": 300, "format": "apa102",
    "timing": { "pclk_hz": 4000000 }
  }
}
```

- `hardware.json` 的 `SPI.list[0]` 要 `enable=1`、`mosi`／`sck` ≥ 0（可選 `baud`；driver 的
  `pclk_hz` 有寫就蓋過 `baud`）。
- 時脈式格式（`ws2801`／`apa102`）一定走 SPI；歸零碼格式（`ws2812*`／`ws2815`）走 I80 或 RMT。

### C2. RMT 單線歸零碼（WS2812／WS2812W／WS2815；2026-12-03）

`hardware.json`（`wiring.json` 同一個形狀；**腳位永遠在這裡**）：

```json
"RMT": { "enable": 1, "list": [ { "gpio": 48, "mode": "tx" } ] }
```

- **`dma` 唔寫＝自動**：driver 按「一幀幾多 symbol」（bytes × 8）決定——
  ≤ 48（通道自己的硬件 RAM）就 no-DMA、唔佔 GDMA；更大才向 GDMA 攞，攞唔到會
  明示降級（W＋照跑）。要強制就寫 `"dma": 0`／`"dma": 1`（escape hatch）。

`driver.json`（定案形狀 `LED_WS2812`）：

```json
{
  "version": 1,
  "LED_WS2812": {
    "enable": 1,
    "list": [
      { "bus": { "type": "rmt", "index": 0 }, "px": 1, "order": "GRB", "d_stay": 0 }
    ]
  }
}
```

- `bus.index` = `RMT.list[]` 的通道 index；**一個通道一條線，list 只可以 1 項**
  （要兩條 RMT 線就要兩份 config／等 render 支援多後端）。
- 格式由 `order` 決定（`GRB`→`ws2812`、`GRBW`→`ws2812w`）；有時脈線的燈
  （WS2801／APA102）**唔可以**走 rmt，一定用 SPI。
- 時序用 driver 內建預設（2.5 MHz × 3 cells：bit 1.2 µs、T0H 0.4、T1H 0.8）；
  RMT tick 解析度係 `CONFIG_NETCORE_PIXEL_RMT_RESOLUTION_HZ`（預設 40 MHz）。
- image 要編 `CONFIG_NETCORE_PIXEL_RMT=y`（**project** 的 sdkconfig.defaults；預設 n，
  大約 +21 KB）。冇編就上板會大聲報錯並跳過 lane。
- RMT 係**單線**：600 px 一幀 ≈ 17.3 ms。大畫面用 I80（多線並行），RMT 留給小鏈
  同「唔想用 I80 一堆 dummy 腳」的板。
- 驗收（1 px、GPIO48；status §7.551）：原 `ESP32-S3-SuperMini-RMT` project 已喺
  2026-12-22 大掃除刪；RMT 設定睇 `ports/hardware/S3/ESP32-S3-SuperMini/wiring.json`／
  `sdkconfig.defaults` 同 `driver.json`（RMT 段）。

### D. 唔點燈但要量 CPU（EffectPerf 類；legacy `LED` mock 例外）

```json
{ "LED": { "enable": 1, "backend": "mock", "lanes": 1, "px": 9600, "format": "ws2812" } }
```

或直接 `enable:0`（有宣告但唔用燈）→ render 只留 mock lane。兩者都唔會碰 GPIO。

---

## 2.5 TFT 面板（2026-12-05 起支援；2026-12-17 驅動統一、FAT 來源＋cache 流程）

> 分層規矩同 LED 一樣：**腳位在 `hardware.json`，參數在 `driver.json`**。
> 唔係「揀 mode」——SPI／QSPI 線寬由 `wiring.json` 的 `SPI.list[].GPIO.data[]` 長度自動決定。
>
> **2026-12-17 定案（FAT 來源＋cache 流程）**：firmware **唔打包任何 TFT 驅動**；**來源**係 FAT
> `/data/tft/<ID>.json`（`ports/TFT/` 係 repo 型號庫；project `data/tft/` 出廠 seed；**每次開機
> 缺檔補回**）。boot 時 `tft_cache.c` 掃 `/data/tft/*.json`、同舊 cache merge，打包成
> **`/data/cache/tft.ncst`（NCTFT ver 1）**；**loader 只讀 cache**，唔再直接讀 `<ID>.json`。
> 所以**有 cache 之後，刪咗 `<ID>.json` 都照 boot**（可以切換去已 cache 嘅另一型號）；來源改咗
> 自動 rebuild；來源壞→丟 entry（active 壞＝明示失敗）；來源同 cache 都冇＝`panel <ID> 唔存在`。
> `status display.src` 一律 **`cache`**（唔再係 `fat`）。
> init／MADCTL／COLMOD／reset 時序／variants／重複次數全部由 JSON 表達；**型號 class 層已移除**
> （舊 `st7789.c`／`st7796.c`／`tft_class.c`）；**`TFT.profile`＝檔名**，JSON 內**冇 `id` 欄位**
> （有都忽略），唔使改內部名；`TFT.profile` 寫 `<ID>` 或 `<ID>.json` 都得（firmware／`panel_use`／
> `board` 會 strip `.json`；建議寫 `<ID>`）。repo 型號庫只有 **`ports/TFT/`**（9 個 controller；唯一來源，
> 唔入 firmware）；出廠預置＝`ports/project/<chip>/<board>/data/tft/<ID>.json`（build 入 seed；
> **每次開機缺檔補回**（同其他 preset；已有檔如改過唔覆蓋；刪咗檔 reboot 會 seed 返；要永久唔 seed
> 就移除 project `data/tft/<ID>.json` 再 build））。**冇** embedded pack／fallback／`_panels`／
> `_panel_lib`／`panel_pack`／labs。
> 完整設計契約見 [`tft-driver-unification.md`](../00_pm/tft-driver-unification.md)。

### 位置一：`wiring.json`（腳位，唯一出處）

```json
"SPI": { "enable": 1, "list": [
  { "baudrate": 80000000, "phase": 0, "polarity": 0,
    "GPIO": { "sck": 21, "miso": -1, "data": [14] } }
] },
"TFT": { "enable": 1, "bus": { "type": "spi", "index": 0 },
         "GPIO": { "cs": 11, "dc": 12, "rst": 13, "bl": 10 } }
```

- `SPI.list[i].GPIO.data[]`：1／2／4／8 條 → 線寬自動（`mosi` 係 `data[0]` 的別名）。
- `TFT.bus.type`：`"spi"` → index 指 `SPI.list`（含 QSPI）；`"i80"` → index 指 `I80.list`
  （data[]／wr／dc／freq 由 I80 段提供，TFT 只補 cs／rst／bl）。
- `TFT.GPIO`：`cs` 必填；`dc` SPI 可 -1（QSPI）、I80 用 I80 段的 dc；`rst`／`bl` 可 -1。
- **TFT 四支腳唔可以再放 `PIN.list`**（兩個 owner claim 同一支腳＝開機 hwcheck 衝突）。

### 位置二：`driver.json`（裝置參數，唔准寫腳位）

```json
"TFT": { "enable": 1, "bus": { "type": "spi", "index": 0 },
         "profile": "ST7789", "width": 240, "height": 320,
         "rotation": 90, "color_order": "RGB", "invert": 0, "init_variant": 0 }
```

| 欄位 | 意思 | 合法值 |
|---|---|---|
| `profile` | 面板型號＝**檔名**（來源 `/data/tft/<PROFILE>.json`；cache entry 同名）；JSON 內冇 `id`（有都忽略）；可寫 `<ID>` 或 `<ID>.json`（會 strip `.json`；建議寫 `<ID>`） | 只准英數／底線／減號、≤23 字元（buffer 24 含 NUL）；repo 來源 `ports/TFT/<PROFILE>.json`；出廠預置 `ports/project/<chip>/<board>/data/tft/<PROFILE>.json`；**loader 只讀 cache** `/data/cache/tft.ncst`（來源由 boot 打包） |
| `width`／`height` | raw（直向）解析度；只作 board 覆核（renderer 用 descriptor 值） | 同 descriptor 一致；例外／窗口版先好改 |
| `rotation` | UI 方向 | 0／90／180／270（本板橫屏＝90；MADCTL 由 driver 算，UI 唔准再送） |
| `color_order` | RGB／BGR | 顏色紅藍互換時改 |
| `invert` | inversion | 0／1 |
| `init_variant` | 初始化深度：**逐層疊加** `variants["1"]`…`variants["N"]`（ST7789 0–3） | 0＝本板（舊專案真機驗證）；1＝v1、2＝v1＋v2、3＝v1＋v2＋v3；descriptor 冇 `variants` 就只准 0（其他值＝明示錯誤） |
| `brightness` | 背光亮度 0–100（預設 100；只係**出廠預設**） | renderer LEDC PWM（GPIO10）；失敗 fallback GPIO 兩級。UI slider 改亮度會經 state manager 寫 NVS（`display/bright`），reboot 保留；想回復預設：`brightness.set 100` 或清 NVS |

### 型號庫、project seed、cache 與切換（2026-12-17）

| 位置 | 角色 | 入唔入 firmware |
|---|---|---|
| `ports/TFT/*.json` | **repo 型號庫**（9 個 controller；唯一來源） | ❌ 唔打包；係上傳 FAT 嘅來源 |
| `ports/project/<chip>/<board>/data/tft/<ID>.json` | **出廠預置**（project seed；目前 CP-F／CP-F-ModeTest 預置 ST7789） | ✅ build 時 `tft_seed_gen.py` 做 FAT seed；每次開機缺檔補回（已有檔唔覆蓋） |
| 裝置 FAT `/data/tft/<ID>.json` | **來源**（boot 由 `tft_cache.c` 掃描／merge；有 cache 後可刪） | — |
| 裝置 FAT `/data/cache/tft.ncst` | **唯一 runtime 驅動來源**（NCTFT ver 1；loader 只讀；`src=cache`） | —（派生 cache；可重建） |

**型號庫列表（9 個；只有 ST7789 已上板）**：

| ID | bus | 尺寸（raw） | 特別嘢 |
|---|---|---|---|
| ST7789 | SPI 1-line＋DC | 240×320 | 唯一已上板（Control-Panel-F）；variants 9／5／2（cumulative） |
| ST7796 | I80 8-bit | 320×480 | 未上板（舊 N16R8 config 16-bit；R2 原地 8-bit）；`init` +1 個 `inv` op |
| ST7735 | SPI 1-line＋DC | 240×240 | COLMOD `0x05`／`0x06`；`init_delay_ms:10` |
| GC9A01 | SPI 1-line＋DC | 240×240 | init 50 條（49 cmd＋inv）；`init_delay_ms:10`；MADCTL base `0x08`；`0x35` TEON |
| GC9D01 | SPI 1-line＋DC | 240×240 | init 49 cmd（＋1 delay）；`0x6E` 參數 32 B；`init_delay_ms:5`；尾段 delay 200＋DISPON 50 |
| ILI9341 | SPI 1-line＋DC | 240×320 | `init_delay_ms:10`＋尾 120；`reset {5,20,150,200}`（375 ms）；MADCTL `0x48`／`0x28`／`0x88`／`0xE8` |
| NV3030B | SPI 1-line＋DC | 240×240 | `y_offset:20`；COLMOD `0x05`；預設 BGR＋invert；`0x11` delay 200、DISPON 10；`reset {10,10,50,200}`（270 ms） |
| RM67162 | QSPI 4-line（無 DC） | 240×536 | `init_repeat:3`；`reset {10,300,200,200}`（710 ms）；`0x51` 亮度 |
| SH8601 | QSPI 4-line（無 DC） | 536×240 | `reset {10,150,200,200}`（560 ms）；MADCTL 固定 `0xF0`；init 內 CASET／RASET |

- **上板狀態**：9 個 controller 只有 **ST7789 已上板**（Control-Panel-F）；ST7796（I80，本板冇 I80
  面板）＋其餘 7 個＋QSPI 未上板（舊碼逐項對照歷史見 status §7.786；labs 已刪）。
  **2026-12-17 真機 USB 驗證（§7.789）**：CP-F `0xEAB4`／COM11；OTA 後 `src=embed`→**`src=cache`**；
  `tft.ncst` 3,452→6,856 B、keys `tft/0` valid、manifest 含 `/cache/tft.ncst`；`panel_use --profile
  ST7789_c` PASS；**刪 `/data/tft/ST7789_c.json` reboot 仍 boot**（cache-only）；restore ST7789 PASS。
- **出廠預置（project seed）**：`ports/project/<chip>/<board>/data/tft/<ID>.json` 喺 build 時嵌做
  FAT seed；**每次開機**（同其他 preset 一樣）檢查 `/data/tft/<ID>.json`，**缺檔才寫、已有檔
  （例如你改過）唔覆蓋**。所以手動刪咗 `/data/tft/<ID>.json` 再 reboot 會自動 seed 返（唔使
  `fs_format`）；要永久唔 seed 就移除 project `data/tft/<ID>.json` 再 build。冇放就唔 seed；
  seed 只係每次開機缺檔補回 `/data/tft/<ID>.json`（**來源**），唔係 runtime fallback；runtime
  只讀 cache（見下面）。
- **冇** embedded pack／fallback／`panel_pack`／`_panels`／`_panel_lib`／labs（舊設計已刪；
  2026-12-17 首版驗證見 status §7.786）。

**cache 流程（`/data/cache/tft.ncst`；NCTFT ver 1）**

- **boot 打包**：`nc_tft_install` 開頭 → `tft_cache.c` 掃 `/data/tft/*.json`（parse 成功、normalize
  CRLF→LF、計 CRC）→ 同舊 `/data/cache/tft.ncst` merge → 寫 cache（atomic tmp→bak→rename；
  內容一樣唔重寫）。
- **merge 規則**：來源改咗（CRC 唔同）→ rebuild 該 entry；新來源 → 加入；來源已刪 → **保留舊 cache
  entry**；來源存在但壞／太大／讀唔到 → 丟該 entry（active 壞＝明示失敗，唔會靜靜用舊 cache）；
  cache 壞 → 由來源重打包；來源同 cache 都冇 → `panel <ID> 唔存在`。
- **cache 記住全部見過嘅 profile**：有 cache 之後刪咗 `<ID>.json` 都照 boot；可以切換去已 cache
  嘅另一型號。
- **格式**：NCTFT ver 1；48 B header（magic `NCTFT\0\0\0`／ver／hdr_size 48／count／payload_len／
  payload_crc）＋多個 entry `{profile[24], source_crc, json_len, json_crc, JSON}`；count ≤32、
  payload ≤64 KB。
- **字典／manifest**：fixed entry kind `tft`（11）／payload `tft.ncst`／owner `tft`（10）／
  `PREDECLARED｜DERIVED`／payload_ver 1；寫 cache 成功 `note_file("/cache/tft.ncst")`（NCMANIF SET）；
  `/data/tft` 來源路徑變 → 字典 TFT entry STALE（下次 boot 重建後 VALID）；`status cache` 7 slots
  不變（TFT 同 schedule 一樣只經字典／manifest，冇 slot）；`cache_admin.py`／WebMaster 可見。
- **loader**：`tft.c` → `nc_tft_cache_load()` 只讀 `/data/cache/tft.ncst`；`status display.src`
  一律 `cache`。刪咗 `/data/cache/tft.ncst` → 下次 boot 由 `/data/tft/*.json` 重打包；來源都冇 →
  `panel <ID> 唔存在`。

**一鍵切換：`tools/panel_use.py`**

```bash
python3 tools/panel_use.py --list                          # 列 ports/TFT 型號（唔使板）
python3 tools/panel_use.py --port <PORT> --profile GC9A01  # 上傳來源 FAT＋改 driver.json＋reboot＋驗 status display
python3 tools/panel_use.py --port <PORT> --profile ST7789 --no-upload   # FAT 已有檔（project seed 或之前上傳）
python3 tools/panel_use.py --port <PORT> --profile GC9A01 --dry-run     # 只印計劃，唔改板
python3 tools/panel_use.py --port <PORT> --addr 0x<CID> --profile GC9A01 --no-reboot
```

- 選項：`--list`／`--profile <ID>`／`--rotation`／`--color-order`／`--invert`／`--variant`
  覆寫；`--no-upload`（FAT 已有檔：project seed 或之前上傳）、`--no-reboot`、`--addr 0x<CID>`
  （STATUS 單播）、`--dry-run`、`--settle <S>`（開埠 settle 秒數）。`--list`／`--dry-run`
  唔使板、唔使 pyserial。
- 冇 `--addr`：照上傳／reboot，但會**跳過** `status display` 核對（STATUS 廣播預設 DROP）；
  `--no-reboot`：寫入＋release FAT、唔 reboot／唔核對；`--no-upload`：假設 FAT 已有檔，但仍會改
  `driver.json`。`--dry-run` 只印計劃，唔改板。
- 流程：讀 `ports/TFT/<ID>.json` → 驗證 → claim FAT → mkdir `/data/tft` → put
  `/data/tft/<ID>.json`（來源）→ get `/data/config/driver.json` → 改 `TFT`
  （**真機注意**：板已喺 `storage.mode=app` 時 `claim` 會回 `FAIL file_mode=1 mode=app (switch failed)`；
  **寫入本身唔需要再 claim**。`panel_use.py` 已容忍（`00c7f3bf`，`_claim_fat()` 見 `mode=app` 就當已
  接管、照寫）；手動 script 見 `mode=app` 可直接寫，唔好當 claim 失敗＝寫唔到。）
  （`profile`、`width`、`height`、`rotation`、`color_order`、`invert`、`init_variant`；其餘 key／
  其他 device 保留）→ put → confirm → reboot →（有 `--addr` 先）等起機 → `status display` 核對
  `en=1`／`panel=<ID>`／`src=cache`／`fail=0`（reboot 時 boot 會打包 `/data/cache/tft.ncst`）。
  - 路徑以**裝置 FAT** 講（`/data/tft/<ID>.json`、`/data/config/driver.json`）；NC4 FILE
    remote 路徑以 FAT 根 `/data` 為基準，即 `/tft/<ID>.json`、`/config/driver.json`
    （寫 `/data/tft/...` 會變 FAT `/data/data/tft/...`）。
- 成功訊號：`status display` 見 `panel=<ID>`、`src=cache`、`en=1`、`fail=0`。**唔使 rebuild**。
- `TFT.profile` 寫**檔名**（＝`<ID>`，唔使改 JSON 內任何 id）；`width/height` 用 descriptor `panel`；
  `rotation`／`color_order`／`invert`／`init_variant` 預設跟 descriptor，CLI 有覆寫就用 CLI。
  `/data/config/driver.json` 唔存在／0 B／壞 JSON／冇 `TFT` 段 → 工具報錯，**唔會**代你建立新 config。

**手動切換（唔用工具）**

1. 上傳 `ports/TFT/<ID>.json` 去 FAT `/data/tft/<ID>.json`：
   - **USB MSC／WebMaster**：用 FAT 路徑 `/data/tft/<ID>.json`；
   - **NC4 FILE（`tools/nc4_file.py`）**：remote 路徑以 FAT 根 `/data` 為基準 →
     `put <local> /tft/<ID>.json`；讀寫 driver 係 `get/put /config/driver.json`
     （寫 `/data/tft/...` 會落去 FAT 的 `/data/data/tft/...`）。
2. 改 `/data/config/driver.json` 的 `TFT`：`profile`（＝檔名）＋`width`／`height`／`rotation`／
   `color_order`／`invert`／`init_variant`（其餘 key 保留）。
3. reboot；boot 會由 `/data/tft/*.json` 打包 `/data/cache/tft.ncst`；`python3 tools/nc4.py --port
   <PORT> --addr 0x<CID> status display` 見 `panel=<ID> src=cache`。
   （project seed 型號每次開機缺檔會自動補回 `/data/tft/<ID>.json`；已移除 project seed 嘅型號
   就先用 `panel_use.py`／NC4 FILE／USB MSC 上傳。有 cache 之後，刪咗 `<ID>.json` 都仲會用 cache boot。）

**出廠預置（project seed）**

1. 複製 `ports/TFT/<ID>.json` 去 `ports/project/<chip>/<board>/data/tft/<ID>.json`（目前
   CP-F／CP-F-ModeTest 預置 `ST7789.json`）。
2. rebuild；`tools/tft_seed_gen.py` 喺 build 時把 `data/tft/*.json` 變 seed 表。
3. **每次開機**（同其他 preset；包括首次開機／factory reset）`seed_presets()` 檢查
   `/data/tft/<ID>.json`，**缺檔才寫、已有檔（例如你改過）唔覆蓋**；刪咗檔 reboot 會 seed 返；
   要永久唔 seed 就移除 project `data/tft/<ID>.json` 再 build。`/data/tft/` 目錄同
   `/data/tft/README.md` 亦會自動建立（缺檔才寫）。冇放 `data/tft/` 就唔 seed。
4. 註：seed 只係「開機寫 FAT」；firmware 唔會由 build 內容 fallback 任何 descriptor。

**新增型號流程**

1. 放 `ports/TFT/<ID>.json`（schema v2；規則見 `ports/TFT/README.md`；檔名＝型號 id，JSON 冇 `id`）。
2. `python3 tools/panel_check.py`（預設驗 `ports/TFT/`＋所有 `ports/project/*/*/data/tft/`；`--dir` 可單獨驗；
   同一個目錄入面大小寫唔分同名＝error；跨目錄同名合法）。
3. 上板：`python3 tools/panel_use.py --port <PORT> --profile <ID>`（上傳來源 FAT＋改 config＋reboot；
   boot 自動入 cache，核對 `src=cache`）。
4. 要出廠預置：複製去 `ports/project/<chip>/<board>/data/tft/<ID>.json` → rebuild（build 入 seed；每次開機缺檔補回）。
5. 靜態檢查：`python3 tools/board.py check ESP32-S3-Control-Panel-F`；profile 只喺 `ports/TFT/`
   （未預載 project seed）會 warn「未預載」；兩處都冇會 warn「要確保 FAT 有檔」（唔會 build fail）。

**微調某個驅動（copy 一份、改名、改內容）**

```bash
cp ports/TFT/ST7789.json ports/TFT/ST7789_slow.json   # 改內容（例如慢一點的 init delay）
# driver.json: "profile": "ST7789_slow"（＝新檔名；JSON 內冇 id，唔使改）
python3 tools/panel_use.py --port <PORT> --profile ST7789_slow
```

- 新檔名＝新型號 profile；**唔使改 C／唔使 rebuild**；上傳後 reboot 會加入／rebuild cache entry
  （有 cache 之後刪咗 `<ID>.json` 都照 boot）。
- 要出廠預置就同時複製去 `ports/project/<chip>/<board>/data/tft/<新檔名>.json` 再 build。
- JSON 內就算有 `id` 都會被忽略；`TFT.profile` 同檔名係同一樣嘢。
- profile 名只准英數／底線／減號、≤23 字元。

**descriptor schema v2 上限（`panel_check` 同步擋；超過＝明示錯誤，唔截斷）**

| 項目 | 上限 |
|---|---|
| `init` 命令 | 64 條（舊專案最多 50：GC9A01） |
| 每條命令參數 | 40 B（GC9D01 `0x6E` 用 32 B） |
| 每層 `variants` | 16 條；layer key 要由 `"1"` 連續 |
| descriptor JSON（FAT） | 16 KB |
| `TFT.profile`（＝檔名） | 23 字元（buffer 24 含 NUL）；只准英數／底線／減號 |
| `init_delay_ms` | 0–5000 ms；item 有寫 `delay_ms`（包括 0）就以 item 為準；`delay` op 唔加 |
| `init_repeat` | 1–8（RM67162＝3） |
| `reset` | `high_ms`／`low_ms`／`post_ms`／`wait_ms` 各 0–5000 ms；預設 `{10,50,50,100}` |

- **FAT 來源＋cache**：`/data/tft/<ID>.json` 係**來源**；runtime 唯一驅動來源係
  `/data/cache/tft.ncst`（NCTFT；loader 只讀 cache）。來源同 cache 都冇／active 來源解析失敗 →
  `panel <ID> 唔存在`／parse error（明示；**唔會** fallback 任何內嵌）；`status display.src`
  一律 `cache`。JSON 冇 `id`（有都忽略）；`TFT.profile`＝檔名。
- **class 層已退場**：舊 `st7789.c`／`st7796.c`／`tft_class.c`、`nc_tft_class*`／`nc_tft_class_id()`
  已移除；日後真有「文件表達唔到」的 hook 才重新引入。
- **QSPI 未上板**：RM67162／SH8601 只有 host＋舊碼對照；本 repo 冇 QSPI 面板。QSPI 無參數命令
  （`0x11`／`0x29`）跟舊 adapter 送 **1 byte dummy `0x00`**（`nc_spi_bus` 已補；同舊專案一致）。

### `driver.json:TFT.pipeline`（顯示緩衝管線；可選，2026-12-06）

```json
"TFT": { "enable": 1, "profile": "ST7789", "width": 240, "height": 320,
         "rotation": 90, "color_order": "RGB", "invert": 0, "init_variant": 0,
         "pipeline": {
           "slots": 3, "tile_lines": 20,
           "stages": [
             { "stage": "fmt" },
             { "stage": "brightness", "percent": 80 },
             { "stage": "gamma", "gamma": 220, "brightness": 100 },
             { "stage": "border", "color": 63488, "width": 2 },
             { "stage": "checksum" }
           ] } }
```

- 缺 `pipeline` 段 = 預設 `["fmt","brightness"(100%)]`、slots 3、tile 20 行。
- `slots` 0–6（0=預設 3）；`tile_lines` 0–24（0=預設 20；LVGL partial 高度＋環 payload 一齊變）。
- stage 按 array 次序執行，全部只食 buffer、in-place；`fmt` 的 target 由 panel descriptor 決定（唔准寫）。
- 可用 stage：`fmt`／`brightness`(percent)／`gamma`(gamma,brightness)／`contrast`(percent)／
  `gain`(r,g,b)／`posterize`(step)／`invert`／`fill`(color)／`border`(color,width)／`checksum`。
- `color` 係 RGB565 0..65535（例 63488 = 0xF800 紅、31 = 0x001F 藍）。
- 改完 `/data/config/driver.json`（NC4 FILE `/config/driver.json`）＋reboot 生效；
  `status display.pipe` 會顯示 `lines`／`slots`／`stages`（例 `fmt,brightness,gamma`）。
- 解析錯（未知 stage／參數超範圍）：`status cfg` invalid＋開機 log 大聲講；可用 stage 照用。

### build gate：`project.json "display": true`

只有 `display:true` 的 project 會 fetch／編 LVGL（`-DNC_DISPLAY=ON`）；其他 project 完全唔見。
Display build 的公共 LVGL 設定（pool／refresh／font／memfs／LV_OS／draw unit／
main task stack）在 `firmware/sdkconfig.display.defaults`，`NC_DISPLAY=ON` 時
自動追加；project `sdkconfig.defaults` 只留 pixel／content 等能力覆寫。

### 驗證

```bash
python3 tools/nc4.py --port <PORT> --addr 0x<CID> status display
# {"display":{"en":1,"panel":"ST7789","src":"cache","w":320,"h":240,"rot":90,
#             "madctl":96,"fmt":1,"qspi":0,"fps":5,"draws":N,"px":N,"fail":0,"flush_fail":0,
#             "ui":{...}}}
python3 tools/nc4.py --port <PORT> --addr 0x<CID> status cfg     # act.run 應有 tft
python3 tools/panel_use.py --list                                 # 睇 ports/TFT 型號
python3 tools/cache_admin.py /cache/tft.ncst                      # 離線睇 NCTFT（magic／ver／entries／CRC）
```

> TFT descriptor 由 **cache `/data/cache/tft.ncst`** 載入（`src` 一律 `cache`）；`/data/tft/*.json`
> 係**來源**，boot 時由 `tft_cache.c` 掃描／merge／打包。冇來源＋冇 cache／active 來源壞＝明示
> error。出廠預置（project `data/tft/`）由 build 入 seed 表；**每次開機缺檔補回** `/data/tft/<ID>.json`
> （已有檔唔覆蓋），唔係 runtime fallback。`fmt` = 0 RGB565_LE／1 RGB565_BE／2 RGB888。
> `profile` 選 profile 名（來源檔名）；descriptor 的 `transport.kind` 會同 config 揀嘅 backend 核對，
> SPI descriptor 掛 I80／I80 descriptor 掛 SPI 會直接拒絕（唔會靜默錯協議）。

> **2026-12-17 真機 USB 驗證（ST7789；status §7.789）**：OTA 後 `status display` 見 `en=1`／
> `panel=ST7789`／`src=cache`／`fail=0`；`panel_use --profile ST7789_c` PASS（cache 6,856 B、count=2）；
> **刪 `/data/tft/ST7789_c.json` reboot 仍 boot**（`panel=ST7789_c`、`src=cache`）；restore ST7789 PASS。
> 只有 ST7789 真機；其餘 8 個／QSPI 未上板；`--no-reboot`／`--no-upload` 未單獨跑。
>
> ⚠ STATUS 預設用**單播**（`--addr`）；FF 廣播 STATUS 預設 DROP（2026-12 政策），
> 「廣播冇回覆」唔代表板死。

### 常見陷阱

| 症狀 | 原因 | 處理 |
|---|---|---|
| 板起但 `status display.en=0` | `wiring.TFT.enable=0`／`driver.json TFT.enable=0`／`display` 任務 level=-1 | 兩處 enable=1；`tasks.json` 加 display entry（或 `fs_format` 重 seed） |
| 黑屏但 `draws` 增加 | 背光／面板供電／接線；或 `bl` 冇填而面板要控制 | 睇硬體；`TFT.GPIO.bl` 填好；比對舊專案接線 |
| 顏色反／方向錯 | `color_order`／`rotation` | 改 `driver.json`（唔使改 code） |
| 開機 hwcheck 腳位衝突 | TFT 腳同時在 `PIN.list` | 由 `PIN.list` 搬去 `TFT.GPIO` |
| `status display` 冇呢個 key | image 唔係 `display:true` 的 project（NC_DISPLAY=OFF） | 確認 project.json＋rebuild |
| 開機 log `panel <ID> 唔存在`／`status display.en=0` | 來源同 cache 都冇該 profile：`/data/tft/<ID>.json` 唔存在（未上傳／未 seed）**且** cache 冇；或 active 來源解析失敗／太大（>16 KB）／讀唔到（壞來源會丟 entry、明示失敗）；或 `TFT.profile` 打錯檔名 | `python3 tools/panel_check.py`；`python3 tools/panel_use.py --port <PORT> --profile <ID>` 上傳（reboot 自動入 cache）；project seed 放 `data/tft/<ID>.json` 再 build；檢查 FAT `/data/tft/` 同 `/data/cache/tft.ncst`（`cache_admin.py`）；NC4 FILE 用 `/tft/<ID>.json` |
| 改完 `profile` 開機仍係舊型號／新 JSON 冇效 | 新來源未上傳／未 reboot；或 driver.json 未更新；或上傳錯檔名（profile 同檔名要一樣）；或切換去一個未 cache 且冇來源嘅 profile | 用 `panel_use.py`；`status display` 核 `panel`／`src=cache`；改咗 `/data/tft/<ID>.json` 要 reboot 等 boot 比 CRC rebuild cache entry；FAT `/data/tft/` 對檔名 |
| 刪咗 `/data/tft/<ID>.json` 但仲開到機／仲切換到 | **正常**：cache 記住全部見過嘅 profile；有 cache 之後刪來源照 boot（`src=cache`） | 唔要個 profile 就清 cache（刪 `/data/cache/tft.ncst` 再 reboot；或 cache_admin／WebMaster）或唔再切換去佢；要換內容就重新上傳來源再 reboot |
| `/data/cache/tft.ncst` 壞／唔見 | boot 會由 `/data/tft/*.json` 重打包；如果來源都冇 → `panel <ID> 唔存在` | 睇 log；`cache_admin.py /cache/tft.ncst`；放返來源（project seed／`panel_use.py`）再 reboot；唔會 fallback 內嵌 |
| 開機 log `init_variant=N 超出 panel 層數` | `TFT.init_variant` 大過 descriptor 的 `variants` 層數（冇 `variants` 只准 0） | 改 `init_variant`（ST7789 0–3）；`panel_check.py` |
| **NC4 FILE 上傳咗 descriptor／driver 但開機唔生效** | `nc4_file.py` remote 路徑以 FAT 根 `/data` 為基準：寫 `/data/tft/<ID>.json` 會落去 FAT 的 `/data/data/tft/...` | 用 `panel_use.py`；或 NC4 FILE 寫 `/tft/<ID>.json`、`/config/driver.json`；USB MSC／WebMaster 才用 `/data/...`；cache 檔係 `/cache/tft.ncst` |
| 開機後 `/data/tft/` 冇 seed 檔 | project `data/tft/` 冇放該型號（或已移除）；或型號只喺 `ports/TFT/`；或刪咗檔未 reboot | 放 `ports/project/<chip>/<board>/data/tft/<ID>.json` rebuild（每次開機缺檔補回）；或 `panel_use.py` 上傳；刪咗檔 reboot 會自動 seed 返；**cache 有該 profile 就照 boot** |

### 2.6 ENC（旋轉編碼器＋兩鍵；2026-12-06 typed、2026-12-14 PCNT）

`wiring.json`（腳位唯一出處）：

```json
"ENC": { "enable": 1, "list": [
  { "GPIO": { "a": 41, "b": 42, "confirm": 9, "back": 8 },
    "invert": false, "steps": 4, "phases": 4, "filter_ns": 1000 }
] }
```

| 欄位 | 意思 |
|---|---|
| `a`／`b` | 正交 A/B（必填，且唔可以同腳） |
| `confirm` | 旋鈕按下（-1 = 冇；本板 GPIO9，舊名 encC） |
| `back` | 返回鍵（-1 = 冇；本板 GPIO8，舊名 btn） |
| `invert` | 反轉旋轉方向 |
| `steps` | **幾個硬件 count 算一個邏輯步**（1–4；0 = 1；預設 4） |
| `phases` | PCNT 硬件解碼倍率：`4`（預設，= 每個正交 edge 都計）／`2`／`1` |
| `filter_ns` | PCNT 硬件 glitch 濾波（ns；0 = 關；預設 1000；上限 12000） |

**默認值＝機械編碼器一格一步**：EC11 類編碼器一格有 4 個正交 edge；`phases=4`
每個 edge 都出一個 count，`steps=4` 再除成一步。UI 只會見到 ±1／格。
如果手上那粒編碼器一格只有 2 個 edge，就寫 `phases=2`（`steps` 唔寫＝跟 `phases`），
而 `phases=1` 就係每格一個 count（同舊專案 MicroPython `machine.Encoder` 預設一致）。
注意 `phases=1` 只計「B 高電平時 A 的下降沿」、`phases=2` 只計 A 的兩條 edge；
若實物 idle 電平係 00（而唔係 11），同一轉向的符號會同 `phases=4` 相反 → 用
`invert: true` 校正（`phases=4` 每個 edge 都計，冇這個問題 —— 本板用 4）。

- `nc_cfg_load` 會 typed 解析（`nc_enc_cfg_t`）；hwcheck 會 claim 四支腳（`enc` owner）。
- `drv_enc` 兩條路：
  1. **PCNT 硬件正交解碼（主路；S3／P4／C6）**：正交解碼在硬件做，**唔會漏格**
     （舊版 1 kHz 軟件輪詢仍有「每幾格跳一批」，status §7.686）。用 IDF 的 overflow
     補償三步：`flags.accum_count = 1` ＋ watch point ±32000（見 IDF 文件
     「Compensate Overflow Loss」；**只開 `accum_count` 唔夠**，冇 watch point 位置每
     32000 count 會跳返 0）。之後 `pcnt_unit_get_count()` 直接讀連貫位置 —— 唔使自己
     睇 overflow。
     參考：舊專案 `mp_Net-Core/slave/driver/enc_drv.py`＋`machine.Encoder`；實作在
     MicroPython fork `mp_Make-Tools/lib/micropython/ports/esp32/modules/machine.py`。
  2. **軟件輪詢 fallback**（冇 PCNT 或 PCNT 開唔到）：1 kHz task 讀 A/B ＋
     `nc_enc_decode_step()` 4-state 表。**會漏格，開機 `ESP_LOGE` 大聲講**（唔靜默降級）。
  按鈕（confirm／back）由 `trigger_task` 每 5 ms polling，700 ms 長按。
- API 分界（2026-12-20 起）：hardware owner `trigger_task` 用
  `nc_enc_drv_take_hw_delta()`／`nc_enc_drv_poll_hw()`；UI `lvgl_task` 只 consume
  `nc_enc_drv_take_ui_delta()`／`take_confirm()`／`take_back()`／`take_home()`；
  診斷 `nc_enc_drv_hw()/counts()/phases()`。
- UI 映射（display_task）：轉→`nc_ui_adjust(±1)`（非 edit 態＝focus 移動）、
  confirm→`nc_ui_confirm()`、back→`nc_ui_exit()`（= page.back）、長按 back→Home。
  `status display.input` 有 `en/src/cnt/phases/edges/presses/longs/virt/raw/pos`：
  `src` = `pcnt`／`sw`／`off`（解碼來源；`off` = 冇 install）、`cnt` = PCNT 累計 count（sw 回 -1）、
  `pos` = 累計 detent 步數。每次有 delta 會 log `ENC delta=%+d pos=%d`，對齊舊
  ControlPanelTask 的 `enc_pos`／`[CP] enc_delta`（2026-12-08）。
- 原 `PIN.list` 的 `encC`／`btn` 已搬入 `ENC.GPIO`（避免兩層 claim 同一腳）。
- **資料流（LVGL 唔會直接碰硬件；2026-12-20 起 trigger_task 做 owner，經 nctx 中間緩衝）**：

  ```text
  A/B(GPIO41/42) ──► PCNT 硬件正交計數（4x、filter 1 µs、accum_count+watch ±32000）
                          │ trigger_task 5 ms: take_hw_delta()／poll_hw()
                          ▼
               nc4_bus_local_send(0x1401 HW_CTL) → nctx（4×256 中間緩衝）→ decode0
                          ▼
               hw_action（enc_delta／VBTN／enc_home）→ nc_enc_drv_inject_*
                          ▼
               lvgl_task display loop（DISP_PERIOD_MS=5 ms）: take_ui_delta()／
                 take_confirm()／take_back()／take_home()
                          │ nc_ui_adjust(±1)／nc_ui_confirm()／nc_ui_exit()／nc_ui_home()
                          ▼
                  LVGL 語意層（focus／slider edit／CP 模式輪）→ invalidate → 重繪
  ```

  · 真硬件經 trigger_task → nctx/hw_action 後，同網頁／NC4 注入**入同一 UI event queue**
    （`virt_delta`／`confirm_hit`／`back_hit`／`home_hit`），UI 分唔到。
    `status display.input.virt` 而家係「經 buffer 注入」累計（包括 trigger 轉發嘅 hardware），
    唔再係「virtual vs 手轉」嘅證據。
  · `take_hw_delta()` 係 trigger_task 讀硬件 count 再減上次快照；UI 的 `take_ui_delta()`
    讀 buffer 返嚟嘅 queue。UI 慢幾拍只會合併成較大 delta，loop 用 `while` 逐格餵
    `nc_ui_adjust`。nctx 滿時 trigger_task 留住 pending 下 loop 重試，唔靜默丟。
  · `trigger_task` core0，同 nctx 的 decode0 同核（`nc4_bus_local_send` kick 唔可以跨核；
    上板 `net.bus[nctx].remote=0`）。按鍵短按用 0x1401 VBTN；長按 back 用新 label `enc_home`。
  · `pos`＝累計 detent 步數（UI 已 consume 的），`edges`＝`|count|` 絕對活動量（含機械彈跳），
    兩者語義唔同。
  · **超出「範圍」點算？分三層**：
    ① 硬件：PCNT 有 ±32000 上限，但 overflow 補償後對外係**單調位置（唔會歸零／跳）**；
    ② driver：`pos` 係 int32 累計、無界（理論上 ~2^31 counts ≈ 5.4 億格才需要理）；
    ③ UI：真正嘅範圍語意由 UI 決定 —— focus／list **clamp 喺首尾**
    （`nc_ui_focus_next`，最頂再上／最底再落都停住並 scroll into view）、slider edit
    **clamp** 0–100、CP 亮度 **clamp** 0–31、CP 模式輪 `% n` 環形。
    只有 reboot／driver reinstall（install 時 `memset`）會將 `pos` 歸零；冇 NC4 reset
    指令，虛擬注入只係加／減 delta。所以「重設」唔係處理超界嘅手段，範圍由 widget 決定。


## 3. LED 10 個 schema key（`driver.json:LED.*`）

| key | JSON 路徑 | 型別 | schema 範圍／enum | 實際 parser（`nc_cfg_load.c`） | 作用 |
|---|---|---|---|---|---|
| `LED_ENABLE` | `LED.enable` | bool | 0..1 | 收 `true/false` 或 `1/0` | 1 = 用這組燈 |
| `LED_BACKEND` | `LED.backend` | enum | none／i80／spi／rmt／parlio／direct／mock | 未知字串 → invalid＋**停用**；缺 → 只留 mock | i80／spi／rmt 係 production；parlio 未實作（lane 停用＋log）；direct／mock 量測用 |
| `LED_BUS` | `LED.bus.index` | i8 | -1..15 | **-1..1**（第 3 點，見 §4） | 引用 `hardware.I80[.]`／`hardware.SPI[.]`；-1 = 冇 bus |
| `LED_LANES` | `LED.lanes` | u8 | 1..16 | 1..16；I80 會 clamp 到實際有效腳數 | 幾條並行資料線（SPI 只 1） |
| `LED_PX` | `LED.px` | u16 | 1..65535 | 1..65535 | **每條 lane** 幾顆；總數 = lanes × px |
| `LED_FMT` | `LED.format` | enum | ws2812／ws2812w／ws2815／ws2801／apa102 | 未知 → invalid＋回落 `ws2812` | 線材格式（GRB／GRBW／時脈式） |
| `LED_CLK` | `LED.timing.pclk_hz` | u32 | 1,000,000..80,000,000 | **100,000..80,000,000**；別名 `clk_hz` | I80 取樣時鐘；SPI 時鐘 |
| `LED_BIT_CELLS` | `LED.timing.bit_cells` | u8 | 1..64 | **0..8**；0 = 用格式預設 | 一個 bit 幾個時鐘 |
| `LED_T0H` | `LED.timing.t0h` | u8 | 0..64 | **0..8**；0 = 用格式預設 | 0 碼高電平 cell 數 |
| `LED_T1H` | `LED.timing.t1h` | u8 | 0..64 | **0..8**；0 = 用格式預設 | 1 碼高電平 cell 數 |

- timing **唔寫／寫 0** → 用格式預設（`nc_px_wave_default()`）；WS2812 常用
  `pclk_hz 2,500,000、bit_cells 3、t0h 1、t1h 2`（1.2 µs/bit）。
- `backend` 同 `bus.type` 要一致（i80 ↔ `"i80"`、spi ↔ `"spi"`、rmt ↔ `"rmt"`）；
  唔一致 → invalid＋停用。
- `bus.index` 指唔到／`hardware` 的對應 bus `enable=false`／腳位不全 → **該 lane 停用＋log**，唔會靜默退 mock。

---

## 4. 已知：schema 範圍同 parser 有出入（2026-11-27）

`nc_state_set_*()` 只驗 schema；`nc_cfg_load.c` 的 JSON parser 有自己一套範圍。兩者未完全對齊：

| 欄位 | schema | parser 實際 | 後果／建議 |
|---|---|---|---|
| `LED.timing.bit_cells` | 1..64 | 0..8 | >8 會被 parser 當 invalid（保留 0 → 用格式預設）。**寫 2..8** |
| `LED.timing.t0h`／`t1h` | 0..64 | 0..8 | 同上；WS2812 通常 1／2 |
| `LED.timing.pclk_hz` | ≥ 1 MHz | ≥ 100 kHz | 寫 ≥1 MHz 最安全 |
| `LED.bus.index` | -1..15 | -1..1 | 現時硬件每個 chip 最多 1–2 條 I80；用 0 最穩 |
| `LED.px`／`lanes` | 1..65535／1..16 | 相同 | ✅ |

> 經 `status set`／`nc_state_set_*()` 寫入的值只驗 schema；如果寫咗 parser 唔收的範圍，
> boot 時 state override 可能直接套入 cfg（繞過 parser）。**微調時以本表「parser 實際」為準**，
> 長遠要對齊 schema ↔ parser（已列入待修）。

---

## 5. 驗證（改完 driver 之後）

```bash
# 1) 靜態：JSON／schema 範圍／四層四任務
python3 tools/schema_coverage.py --write docs/03_notes/schema-coverage.md   # coverage（`preset_check` 已移除）
# 2) 裝置：config 有冇 parse 問題、state hit、schema drift
python3 tools/nc4.py --port <PORT> status cfg
#    → cfg.dev 的 miss/bad/inv/unk；state.hit／schema.bad；act.match
# 3) 燈有冇真係出：show 映像用 0xF06B 取最近一幀
python3 tools/show_verify.py --via http://127.0.0.1:8011 --max-led 40
#    或 python3 tools/nc4.py --port <PORT> raw 0xF06B
# 4) 記憶體：環／packed 在 PSRAM 定 internal
python3 tools/nc4.py --port <PORT> status mem
# 5) 任務：四層四任務 level=4 started=1 running=1
python3 tools/nc4.py --port <PORT> status tasks
```

開機 log 會印（tag `devices`／`render`）：

```text
devices: /data/config/driver.json（led=開 px=256 lanes=1 backend=i80；未支援已開=0）
render: 輸出層就緒：1 道 lane、50 fps（frame_interval_ms=20）；lane0 = i80（環 i80.prd）
```

- `inv` > 0＝有欄位超範圍／型別錯（parser 會用預設值或停用該組）；
- `unk` > 0＝未知欄位（打錯名／未支援段）；
- `未支援已開` > 0＝寫了未實作的 device，firmware 大聲 warn、唔會生效。

---

## 6. 常見陷阱

| 症狀 | 原因 | 處理 |
|---|---|---|
| 燈全黑但 `status tasks` 四條 running | `backend` 寫了未實作值（parlio）→ lane 停用；或 `hardware.I80.enable=0`；或 backend=rmt 但 image 冇編 `CONFIG_NETCORE_PIXEL_RMT` | 改回 `i80`／`spi`／`rmt`（並確認對應 Kconfig）；check log「這道 lane 停用」 |
| 只著一部分 | `lanes` > hardware data 有效腳數（I80 會 clamp）；`px` 同實際鏈長不符 | 對齊 `I80.list[].data` 長度同 `px` |
| 顏色次序錯（紅藍互換） | `format` 寫 `ws2812w`（GRBW）但線材係 GRB | 改 `ws2812`；白通道格式才用 `ws2812w` |
| 改咗 FAT `driver.json` 冇效 | 改錯 layer（改 project 鏡像但冇 rebuild＋`fs_format`） | 直接改 FAT 就 reboot；或 rebuild 後 `fs_format` 重 seed |
| `act.match=0` | FAT 的 driver／hardware 同 build 預置唔同 | 正常（改過 FAT）；想一致就改 build 層或 `fs_format` |
| `px` 改了但畫面舊 | `/data/pixel` 內容、ring 幾何或 `system.num_pixels` 未同步 | 改 system.num_pixels（資訊）＋重上 show 內容；`fs_format` 重 seed |
| 寫 `enable:1` 的 PCA9685／SDcard／GT1151Q 冇反應 | 未實作 | 預期；log 有 warn（鐵律 9：唔靜默） |

---

## 7. 相關

- 中央示範設定 `ports/presets/` 已於 2026-12-17 移除；實際值以 project `data/config/` 為準
  （例 `ports/project/S3/ESP32-S3-Generic-PSRAM/data/config/`、`ESP32-S3-Generic-NoPSRAM`）；
  coverage 見 [`schema-coverage.md`](../03_notes/schema-coverage.md)
- key 一覽：[`config-schema.md`](config-schema.md)｜分層理由：[`config-layers.md`](../03_notes/config-layers.md)
- I80 腳位 schema 與直驅歷史：[`pixel-i80-pin-schema.md`](../03_notes/pixel-i80-pin-schema.md)
- runtime driver 化歷史：status §7.291–.303、`docs/03_notes/state-system.md`
