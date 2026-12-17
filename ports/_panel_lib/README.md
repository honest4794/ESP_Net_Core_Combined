# `_panel_lib/` — TFT 型號庫（唔打包入 firmware）

> **一句話**：呢度係**型號庫**——舊專案 `TFT.py` 其餘 7 個 controller 嘅 schema v2 descriptor。
> `tools/panel_pack.py` **唔會** pack 呢個目錄；要上板就用 `tools/panel_use.py` 上傳去裝置 FAT，
> 或者搬入 `ports/_panels/` 再 build（先會內嵌）。
> 腳位**永遠**在 `ports/hardware/<chip>/<board>/wiring.json`，descriptor 唔准有腳位。

## 型號列表（7 個）

| ID | 介面 | 尺寸 | 特別嘢 |
|---|---|---|---|
| `ST7735` | SPI 1-line＋DC | 240×240 | COLMOD 0x05／0x06；`init_delay_ms: 10` |
| `GC9A01` | SPI 1-line＋DC | 240×240 | 50 條 init；`init_delay_ms: 10`；MADCTL base 0x08；0x35 TEON |
| `GC9D01` | SPI 1-line＋DC | 240×240 | `init_delay_ms: 5`；0x6E 用 32 B 參數；尾段 delay 200＋DISPON 50 |
| `ILI9341` | SPI 1-line＋DC | 240×320 | 自訂 `reset` 時序；`init_delay_ms: 10`；MADCTL 4 個方向 |
| `NV3030B` | SPI 1-line＋DC | 240×240 | `y_offset: 20`；預設 BGR＋invert；自訂 `reset`；COLMOD 0x05 |
| `RM67162` | QSPI 4-line（無 DC） | 240×536 | `init_repeat: 3`；自訂 `reset`；0x51 亮度 |
| `SH8601` | QSPI 4-line（無 DC） | 536×240 | 自訂 `reset`；MADCTL 固定 `0xF0`；init 內 CASET／RASET |

- 全部 `version: 2`、`init_variant: 0`、冇 `variants`；`panel.rotation` 跟舊 class 預設（全部 0）。
- 兩個 QSPI 型號嘅 `transport` 係 `{ "kind": "spi", "lanes": 4, "dc": false,
  "qspi": { "cmd_opcode": "0x02", "write_opcode": "0x32" } }`；wiring 要 `SPI.GPIO.data` 4 條、
  `TFT.GPIO.dc = -1`。
- 現有板用嘅 **ST7789**（SPI）同 **ST7796**（I80）唔喺呢度，佢哋係內嵌型號，放喺
  [`ports/_panels/`](../_panels/README.md)。

## 狀態：未上板

- **7 個型號全部未上板**：只有 host 驗證（schema／命令可解析／命令數／參數 bytes／delay／
  reset／repeat／variants／transport）＋舊專案 `TFT.py` 逐項對照（見 `modules/lab/panel_port_lab/`）。
- 本 repo 暫時**只有 ST7789 有真機硬件路徑**；ST7796（I80）同呢 7 個都未有實機面板。
  上真機前要預期可能要調 init、方向／offset、reset 時序；真機驗過之後請更新呢段同
  `docs/03_notes/tft-display.md`。

## 點用

```bash
python tools/panel_use.py --list                          # 睇 embedded（_panels）＋ library（_panel_lib）
python tools/panel_use.py --dry-run --profile GC9A01      # 只印會上傳乜／TFT 會改成點（唔開 serial）
python tools/panel_use.py --port <PORT> --profile GC9A01 --addr 0x<CID>
```

- 真做會：claim FAT（`file_mode=1`）→ 上傳 `/data/panels/<ID>.json` → 讀／改／寫回
  `/data/config/driver.json` 嘅 `TFT` 段 → `confirm`（清 `.bak`）→ `reboot` →
  `status display` 核對 `en=1`／`panel=<ID>`／`src=fat`／`fail=0`。
- `--no-upload`（FAT 已有／已內嵌）、`--no-reboot`（寫完 release，唔重啟）、
  `--rotation`／`--color-order`／`--invert`／`--variant` 覆寫；詳情見
  [`ports/_panels/README.md`](../_panels/README.md) 同 `python tools/panel_use.py --help`。
- 唔使 rebuild；`driver.json:TFT.profile` 指住型號 id 就得。`tools/board.py check` 見到
  profile 只喺 `_panel_lib/` 會 warn「只在型號庫、未內嵌」，叫你上傳 FAT 或者搬入 `_panels/`。
- 想唔用 FAT：把 `<ID>.json` 搬入 `ports/_panels/` 再 build（會由 `panel_pack.py` 內嵌）。

## 加新型號

1. 加 `<ID>.json`（schema v2 完整參考：[`ports/_panels/README.md`](../_panels/README.md)）；
   `id`＝檔名（大小寫不敏感）。
2. `python tools/panel_check.py` → PASS（預設會同時驗 `_panels/`＋`_panel_lib/`；重複 id＝error）。
3. 試機：留喺 `_panel_lib/`，用 `panel_use.py` 上傳 FAT；或者搬入 `_panels/` 再 build。
4. 真機核對 `status display`＋目視；未上板就照上面「狀態」講明。
5. 同型號唔同面板（電壓／porch／gamma）→ 用 `variants` 加層（逐層疊加），`init_variant` 揀層。
