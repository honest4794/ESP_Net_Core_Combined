# `ports/TFT/` — TFT 驅動手冊（明文）

> **呢度係人睇嘅明文文件**（Markdown），唔會入 firmware、唔會喺 runtime 讀。
> Runtime 真正嘅驅動資料係 `ports/panels/<ID>.json`（schema v2；`TFT.profile`＝檔名）。
> 本手冊逐個型號把 JSON 展開：介面、腳位、reset 時序、init 指令、variants、MADCTL／COLMOD、
> 注意事項。想改驅動 → 改 JSON；想睇明個 driver 做乜 → 睇呢度。

## 型號一覽

| ID | 介面 | 解像度 | 預設 rot | offset | 顏色／invert | 初始化 | variants | 上板 |
|---|---|---|---|---|---:|---|---|---|
| [`GC9A01`](GC9A01.md) | SPI 1-line＋DC | 240×240 | 0° | x0／y0 | RGB／no-inv | delay 10／repeat 1／reset 210 ms | — | — 未上板 |
| [`GC9D01`](GC9D01.md) | SPI 1-line＋DC | 240×240 | 0° | x0／y0 | RGB／no-inv | delay 5／repeat 1／reset 210 ms | — | — 未上板 |
| [`ILI9341`](ILI9341.md) | SPI 1-line＋DC | 240×320 | 0° | x0／y0 | RGB／no-inv | delay 10／repeat 1／reset 375 ms | — | — 未上板 |
| [`NV3030B`](NV3030B.md) | SPI 1-line＋DC | 240×240 | 0° | x0／y20 | BGR／inv | delay 0／repeat 1／reset 270 ms | — | — 未上板 |
| [`RM67162`](RM67162.md) | QSPI 4-line | 240×536 | 0° | x0／y0 | RGB／no-inv | delay 0／repeat 3／reset 710 ms | — | — 未上板 |
| [`SH8601`](SH8601.md) | QSPI 4-line | 536×240 | 0° | x0／y0 | RGB／no-inv | delay 0／repeat 1／reset 560 ms | — | — 未上板 |
| [`ST7735`](ST7735.md) | SPI 1-line＋DC | 240×240 | 0° | x0／y0 | RGB／no-inv | delay 10／repeat 1／reset 210 ms | — | — 未上板 |
| [`ST7789`](ST7789.md) | SPI 1-line＋DC | 240×320 | 90° | x0／y0 | RGB／no-inv | delay 0／repeat 1／reset 210 ms | 1:9＋2:5＋3:2 | ✅ 真機 |
| [`ST7796`](ST7796.md) | I80 8-bit＋DC | 320×480 | 0° | x0／y0 | RGB／no-inv | delay 0／repeat 1／reset 210 ms | — | — 未上板 |

（上表「上板」：**ST7789 已上 CP-F 真板**（cache flow／seed／`panel_use` 2026-12-17 驗過）；其餘 8 個只有 host 驗證＋舊 `TFT.py` 對照，未上真板。）

### 逐個型號

- [`GC9A01.md`](GC9A01.md) — 240x240 GC9A01 SPI 1-line+DC; legacy TFT.py (not on board)
- [`GC9D01.md`](GC9D01.md) — 240x240 GC9D01 SPI 1-line+DC; legacy TFT.py (not on board)
- [`ILI9341.md`](ILI9341.md) — 240x320 ILI9341 SPI 1-line+DC; legacy TFT.py (not on board)
- [`NV3030B.md`](NV3030B.md) — 240x240 NV3030B SPI; y_offset=20; legacy TFT.py (not on board)
- [`RM67162.md`](RM67162.md) — 240x536 RM67162 QSPI 4-line; legacy TFT.py port (not on board)
- [`SH8601.md`](SH8601.md) — 536x240 SH8601 QSPI 4-line; legacy TFT.py port (not on board)
- [`ST7735.md`](ST7735.md) — 240x240 ST7735 SPI 1-line+DC; legacy TFT.py (not on board)
- [`ST7789.md`](ST7789.md) — 240x320 ST7789 SPI (Control-Panel-F); on-board verified
- [`ST7796.md`](ST7796.md) — 320x480 ST7796 I80 8-bit; legacy TFT.py port (not on board)

## 架構一句話

```
ports/panels/<ID>.json            型號庫（schema v2；唯一 source of truth）
        │ panel_use.py 上傳
        ▼
/data/tft/<ID>.json               來源（FAT；project data/tft/ seed 每次開機缺檔補回）
        │ boot：tft_cache 掃描／merge 舊 cache
        ▼
/data/cache/tft.ncst              NCTFT v1 cache（多 profile；loader 只讀呢個）
        │ driver.json：TFT.profile = "<ID>"
        ▼
nc_tft_* loader（tft.c）→ panel init／window／draw
```

- **`TFT.profile`＝檔名**：`<ID>` 或 `<ID>.json` 都得（strip `.json`；建議 `<ID>`）；JSON **冇 `id`**。
- **boot**：`tft_cache.c` 掃 `/data/tft/*.json`、同舊 `/data/cache/tft.ncst` merge：
  新來源→加入；來源改（CRC 唔同）→rebuild；來源壞→丟該 entry（active 壞＝明示失敗）；
  來源刪→**保留 cache entry**。有 cache 後刪咗 `<ID>.json` **都照 boot**（可切換去已 cache 嘅另一型號）。
  兩樣都冇→`panel <ID> 唔存在`。
- **loader 只讀 cache**：`tft.c` 唔直接讀 `/data/tft`；`status display.src` 一律 `cache`。
- **cache 管理**：字典 kind `tft`（11）／owner `tft`（10）／fixed 9（`tft.ncst`、ver 1、
  `PREDECLARED|DERIVED`）；寫 cache 成功 `note_file("/cache/tft.ncst")`（NCMANIF SET）；
  `/tft` 路徑變→字典 TFT entry STALE。`status cache` 7 slots 不變（TFT 同 schedule 一樣只經字典／manifest）。
- **出廠預置**：`ports/project/<chip>/<board>/data/tft/<ID>.json`；每次開機缺檔補回（唔覆蓋用戶改過嘅檔）。
- **切換**：`python tools/panel_use.py --port <PORT> --profile <ID> --addr 0x<CID>`
  （上傳來源→改 driver.json→reboot→核 `src=cache`；`claim` 遇到 `mode=app` 會 `switch failed`，
  寫入唔需要 claim，工具已容忍）。`--dry-run`／`--list` 唔使板。
- **微調**：`cp ports/panels/ST7789.json ports/panels/ST7789_slow.json` → 改內容 →
  `TFT.profile: "ST7789_slow"`；JSON 內唔使改 id。要出廠預置就複製去 project `data/tft/`。
- **新增型號**：加 `ports/panels/<ID>.json`（schema v2）→ `python tools/panel_check.py` →
  `panel_use.py --dry-run --profile <ID>` → 上板。腳位只喺 `wiring.json`。
- **冇內嵌 pack／冇 fallback／冇 class**：firmware 只有 `tft.c` loader＋`tft_cache.c`；
  型號差異全部係資料（JSON）。

## Descriptor schema v2（欄位速查）

| 欄位 | 意思 |
|---|---|
| `version` | 1／2（新寫 2）；`init_delay_ms`／`init_repeat`／`reset` 只准 v2 |
| `desc` | 人看說明（≤63 B） |
| `transport` | `{kind:"spi"|"i80"|"rgb"|"dsi", lanes, dc, qspi?}` |
| `panel` | `width`／`height`／`x_offset`／`y_offset`／`rotation`（可省 0）／`color_order`（RGB/BGR）／`invert`／`color_format`（可省 RGB565_BE）／`init_variant`／`backlight_active` |
| `madctl` | `rot`（4 個 0..255，對應 0/90/180/270）＋`bgr_bit` |
| `colmod` | `RGB565`／`RGB888` opcode |
| `regs` | 指令表（≤16 項、名 ≤11 字元；必要 9 個：slpout/madctl/colmod/caset/raset/ramwr/inv_on/inv_off/dispon） |
| `init` | 有序 array（非空、≤64 條）；op：`cmd`／`variant`／`inv`／`delay`；`cmd` 可帶 `mode: madctl|colmod`、`data[]`、`delay_ms` |
| `variants` | `"1"`..`"3"` 逐層疊加（cumulative；`init_variant=N` 跑 1..N）；每層 ≤16 條；key 由 "1" 連續 |
| `init_delay_ms` | 每條 `cmd`／`inv` 後預設 delay（0..5000；item `delay_ms` 可覆寫，包括 0）；`delay` op 唔加 |
| `init_repeat` | 整個 init 重複 1..8（RM67162＝3） |
| `reset` | `{high_ms, low_ms, post_ms, wait_ms}`（預設 10/50/50/100）；RST high→low→high→wait，只做一次 |
| `display` | `{xy_bytes: 1|2}` |

- caps：`init` 64、每條 data 40 B、每層 variant 16、JSON 16 KB、profile／檔名 23 字元（英數／底線／減號）。
- 數值只收整數（浮點＝error）；未知 op／mode／reset key、非字串欄位、空 init 全部明示 error。
- 完整 schema／QSPI／I80／小陷阱：`ports/panels/README.md`；設計與驗證：`docs/00_pm/tft-driver-unification.md`、`docs/00_pm/status.md` §7.786–§7.789。

## 未上板／已知限制

- **只有 ST7789 已上真板**（Control-Panel-F 240×320 SPI）；cache 流程／seed／`panel_use` 已真機驗。
- **ST7796（I80）＋ ST7735／GC9A01／GC9D01／ILI9341／NV3030B／RM67162／SH8601**：host 驗證＋舊
  `TFT.py` 逐項對照（首版 lab；結果保留 status §7.786），**未上真板**。QSPI 面板未有硬件。
- 逐型號注意事項見各 `<ID>.md` 嘅「驗證／備註」。

