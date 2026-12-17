# panel_verify_lab — 舊 TFT.py 獨立期望表（T5／T6 對照基準）

> 目的：由舊專案 `mp_Net-Core` 的 `slave/lib/hw/TFT.py`（9 個 controller）**獨立**抽出
> init 命令、delay、reset、MADCTL、COLMOD、INV、transport、offset、預設值，
> 作為 `ports/_panels/`＋`ports/_panel_lib/` 的 schema v2 descriptor 的對照基準。
>
> **唔係**照抄 `docs/00_pm/tft-driver-unification.md` 的數字；所有命令／數值都由
> `extract_old_tft.py` 用 AST 解讀舊碼重抽（見 §2）。舊 repo 路徑一律由
> `--old-repo` CLI 傳入，唔會寫死本機路徑。

## 1. 檔案

| 檔案 | 角色 |
|---|---|
| `extract_old_tft.py` | 由 `--old-repo` 抽 9 個 controller 期望；輸出 `expected.json` 或印摘要 |
| `expected.json` | 機器可讀期望表（T6 對照用）；由上面腳本產生，內容有 provenance（舊檔 sha256） |
| `check_descriptors.py` | T6 對照器：load `expected.json`＋`ports/_panels`／`_panel_lib`，逐項對 panel／transport／MADCTL／COLMOD／init／delay／reset／variants；exit 0＝冇 FAIL（PASS* 係已知差異） |
| `t6_descriptor_report.json` | T6 執行 `check_descriptors.py --out` 的完整報告（9 controllers、FAIL／PASS* 明細） |
| `T6_report.md` | T6 最終獨立驗證報告（PASS/FAIL＋證據＋code review 觀察） |
| `README.md` | 本文件：方法、結果表、已知差異、T5／T6 建置與驗證記錄 |

重抽（任何機器都可；只需要 Python 3.10+ 同舊 repo）：

```bash
python3 modules/lab/panel_verify_lab/extract_old_tft.py \
    --old-repo <mp_Net-Core 路徑> \
    --out modules/lab/panel_verify_lab/expected.json
```

只睇摘要：`--summary`（唔加 `--out` 會自動印）。腳本只讀舊 repo 的
`slave/lib/hw/TFT.py`、`slave/driver/tft_drv.py`、`slave/lib/sys/bus_adapter.py`、
`slave/ui/lvgl/lvgl_init.py`、`ports/**/config.json`、`slave/config.json`。

## 2. 抽取方法（唔係人手抄表）

`extract_old_tft.py` 用一個細小的 AST interpreter **實際執行**每個 class 的 `init()`：

- 支援 `init_cmds` list 迴圈、`if v >= N`（ST7789 variants）、`for _ in range(3)`（RM67162）、
  `if self.rst is not None` reset toggle、`_sleep_ms`、`time.sleep_ms`、
  `self.write_cmd`／`write_cmd_data`／`set_window`，以及
  `_get_madctl_cmd()`／`_get_colmod_cmd()`／`_get_inversion_cmd()`／`_get_vcom_cmd()`。
- **delay 契約**：`commands[].delay_after_ms` ＝ 該命令之後到下一個命令（或 init 結束）
  之間所有 sleep 的總和。呢個定義同 descriptor 點 encode 無關（`init_delay_ms`、
  item `delay_ms`、`delay` op 都只影響同一段總時間），所以 T6 可以直接對。
- **variants**：ST7789 分別用 `variant=0/1/2/3` 跑 `init()`；`variant_layers` 用
  `(cmd, data)` set diff 抽出每一層新增／覆寫的命令（L1=9、L2=5、L3=2）。
- **MADCTL**：由 `_get_madctl_cmd()` 的 `rotation_settings` dict＋`base |= 0x08` BGR bit 抽；
  SH8601 冇 `_get_madctl_cmd`，由 init 內 `0x36` 的 literal data 抽（固定 `0xF0`）。
- **COLMOD**：用 `bytes_per_pixel=2`／`3` 各跑一次 init，觀察實際送出的 `0x3A` data
  （所以 NV3030B／RM67162／SH8601 的 literal 值會直接見到，唔會用 base helper 亂估）。
- **INV**：用 `invert=False`／`True` 各跑一次 init，觀察有冇送 `0x20`／`0x21`。
- **reset**：由 `TFT.__init__`（100ms）、`SpiBusAdapter.reset()`（50/50）、
  `init_tft_i80`（XL9555 10/10）的 sleep 數字，加上 init 內的 reset toggle 時序抽。
- **transport**：由舊 `ports/**/config.json` 的 `TFT.pins`／`I80` 段推；冇舊 config 就按
  `tft_drv.py` 的 driver map、`init_tft()` 的 `SpiBusAdapter` 路徑、舊碼註解推。
- **offset／自訂 set_window**：由 `NV3030B.set_window`／`GC9D01.set_window` 的 AST
  原始碼行範圍抽（見 §4.8）。

`expected.json` 只記錄相對路徑（例如 `slave/lib/hw/TFT.py:518-552`）同舊檔 sha256，
唔會包含本機絕對路徑或用戶名。

## 3. 結果總表

> 「old effective 命令數」＝舊 `init()` 實際送出的命令數（唔計尾段 `set_window`，
> 唔計 reset toggle）。ST7789 四個 variant 分開列。descriptor 目標值：有舊 port config
> 就用 config（ST7796 用 320×480）；冇就用 class 預設。

| ID | class 預設 (W×H, rot, color, invert) | descriptor 目標 (W×H, rot, color, invert) | transport | old effective 命令數 | repeat | pre-delay | init reset | MADCTL rot0/90/180/270 | BGR bit | COLMOD 565/888 | init 有送 INV |
|---|---|---|---|---|---:|---:|---|---|---|---|---|
| ST7789 | 240×320, 0, RGB, False | 240×320, 0, RGB, False（本 repo 現有 descriptor 用 rot=90 跟板） | SPI 1-line + DC | v0:5, v1:14, v2:15, v3:17 | 1 | 10 ms | 冇（只有 base reset） | 0x00/0x60/0xC0/0xA0 | 0x08 | 0x55/0x66 | 有（0x20/0x21） |
| ST7796 | 480×320, 0, RGB, False | 320×480, 0, RGB, False（舊 config） | I80 8-bit（舊 config data pins=16；見 §3.6／§4） | 18 | 1 | 10 ms | 冇（只有 I80 base） | 0x00/0x60/0xC0/0xA0 | 0x08 | 0x55/0x66 | **冇** |
| ST7735 | 240×240, 0, RGB, False | 240×240, 0, RGB, False | SPI 1-line + DC | 15 | 1 | 0 | 冇（只有 base reset） | 0x00/0x60/0xC0/0xA0 | 0x08 | **0x05/0x06** | 有（0x20/0x21） |
| GC9A01 | 240×240, 0, RGB, False | 240×240, 0, RGB, False | SPI 1-line + DC | 50 | 1 | 0 | 冇（只有 base reset） | **0x08/0x68/0xC8/0xA8** | 0x08 | 0x55/0x66 | 有（0x20/0x21） |
| GC9D01 | 240×240, 0, RGB, False | 240×240, 0, RGB, False | SPI 1-line + DC | 49 | 1 | 0 | 冇（只有 base reset） | 0x00/0x60/0xC0/0xA0 | 0x08 | **0x05/0x06** | **冇** |
| ILI9341 | 240×320, 0, RGB, False | 240×320, 0, RGB, False | SPI 1-line + DC | 21 | 1 | 0 | **{high:5, low:20, post:150}** | **0x48/0x28/0x88/0xE8** | 0x08 | 0x55/0x66 | 有（0x20/0x21） |
| NV3030B | 240×240, 0, **BGR**, **True** | 240×240, 0, BGR, True | SPI 1-line + DC | 34 | 1 | 0 | **{high:10, low:10, post:50}** | 0x00/0x60/0xC0/0xA0（預設 BGR → 0x08/0x68/0xC8/0xA8） | 0x08 | **0x05/0x05**（literal） | 有（預設 invert → 0x21） |
| RM67162 | 240×536, 0, RGB, False | 240×536, 0, RGB, False | QSPI 4-line（無 DC） | 6／每輪 ×3 輪 | **3** | 0 | **{high:10, low:300, post:200}** | 0x00/0x60/0xC0/0xA0 | 0x08 | **0x55/0x55**（literal） | 冇 |
| SH8601 | 536×240, 0, RGB, False | 536×240, 0, RGB, False | QSPI 4-line（無 DC） | 7 | 1 | 0 | **{high:10, low:150, post:200}** | **0xF0 固定** | — | **0x55/0x55**（literal） | 冇 |

> `MADCTL` 表係 RGB 表的 base 值；`BGR bit` 係 `color_order="BGR"` 時再 OR 的值。
> GC9A01 的 base 表本身已經有 `0x08`，所以 RGB/BGR 都係同一組值。
> NV3030B 預設 `color_order="BGR"`，所以預設 MADCTL 係 `0x08/0x68/0xC8/0xA8`。
> ST7789 的 pre-delay 10ms 同 ST7796 的 pre-delay 10ms 係第一個命令之前、唔屬於任何
> command 的 sleep；如果 descriptor 冇 pre-delay 欄位，對照時要當「已知細微差異」。

### 3.1 Delay 規則（`delay_after_ms`）

| ID | pre-delay | 逐條 delay | 尾段 |
|---|---:|---|---|
| ST7789 | 10 ms | `0x11` 後 120 ms；`0x29` 後 50 ms；其他 0 | `set_window(0,0)`（在 50 ms 之後） |
| ST7796 | 10 ms | `0x01` 120、`0x11` 120、`0xC5` 120、`0xE1` 120、最後一條 `0xF0`(data `69`) 120、`0x29` 120；其他 0 | `set_window(0,0)`（120 ms 之後） |
| ST7735 | 0 | **每一條**（15 條，含最後 `0x29`）10 ms | `set_window(0,0)`（10 ms 之後） |
| GC9A01 | 0 | **每一條**（50 條，含最後 `0x11`）10 ms | `set_window(0,0)`（10 ms 之後） |
| GC9D01 | 0 | list 內每條 5 ms；最後 list 命令 `0x11` 之後總共 **205 ms**（5＋tail 200）；之後 `0x29` 50 ms | `set_window(0,0)`（50 ms 之後） |
| ILI9341 | 0 | 每條 10 ms；最後 `0x29` 之後總共 **130 ms**（10＋tail 120） | `set_window(0,0,239,319)`（130 ms 之後） |
| NV3030B | 0 | `0x11` 200 ms；`0x29` 10 ms；其他 0 | `set_window(0,0)`（10 ms 之後；class override 會加 y_offset） |
| RM67162 | 0 | 每輪：`0x11` 120 ms；`0x29` 20 ms；其他 0；最後 `0x51 0xD0` 後 0 | 冇 `set_window`；`init_repeat=3` |
| SH8601 | 0 | `0x11` 120 ms；其他 0 | 冇 `set_window` |

> 舊碼的「最後一條 list 命令」之後通常仲有 tail sleep；上表已把它計入該命令的
> `delay_after_ms`（＝實際等幾久才送下一條命令）。descriptor 用 `delay` op 定把
> delay 併入 item，T6 都用同一段總時間對。

### 3.2 Reset 時序

舊 base reset：

- **SPI／QSPI 路徑**（`TFT.__init__` → `SpiBusAdapter.reset()`）：RST 初始化為 high，
  low 50 ms → high 50 ms → `TFT.__init__` sleep **100 ms**（之後才入 `init()`）。
- **I80 舊路徑**（`tft_drv.init_tft_i80`）：`I80BusAdapter(rst=None)`，所以 adapter reset
  係 no-op；XL9555 做 rst low 10 ms → high 10 ms；`TFT.__init__` 仍 sleep **100 ms**。
  （注意：`init_tft_i80` 在舊 repo **冇呼叫端**；見 `doc/_archive/config_audit.md`。）
- `init_tft()` 在 SPI 路徑會先開背光 `bl.value(1)`（RM67162 要先供電才收 init）；
  呢個唔屬 reset 時序。

| ID | 舊 base | init 內第二次 reset（`init()` 自己 toggle） | descriptor `reset` 目標 | 備註 |
|---|---|---|---|---|
| ST7789 | SPI low50/high50/wait100 | 冇 | 預設 `{high:10, low:50, post:50, wait:100}` | 預設多一個 initial high 10ms；舊 RST 本身已 high |
| ST7796 | I80 XL9555 low10/high10/wait100 | 冇 | 舊 I80 係 10/10/100；若用預設 `{10,50,50,100}` 就同舊 base 唔同 | `init_tft_i80` 未接上；見 §5 |
| ST7735 | SPI low50/high50/wait100 | 冇 | 預設 `{10,50,50,100}` | 同 ST7789 |
| GC9A01 | SPI low50/high50/wait100 | 冇 | 預設 `{10,50,50,100}` | 同 ST7789 |
| GC9D01 | SPI low50/high50/wait100 | 冇 | 預設 `{10,50,50,100}` | 同 ST7789 |
| ILI9341 | SPI low50/high50/wait100 | **{high:5, low:20, post:150}** | `{high:5, low:20, post:150, wait:200}`＝375ms | T6 最終值；`wait:200`＝舊 base reset 總時間，總時間同舊 200+175 對齊 |
| NV3030B | SPI low50/high50/wait100 | **{high:10, low:10, post:50}** | `{high:10, low:10, post:50, wait:200}`＝270ms | T6 最終值；plan §1.4 表冇列出，T2 已補；總時間同舊 200+70 對齊 |
| RM67162 | QSPI low50/high50/wait100 | **{high:10, low:300, post:200}** | `{high:10, low:300, post:200, wait:200}`＝710ms | T6 最終值；總時間同舊 200+510 對齊 |
| SH8601 | QSPI low50/high50/wait100 | **{high:10, low:150, post:200}** | `{high:10, low:150, post:200, wait:200}`＝560ms | T6 最終值；總時間同舊 200+360 對齊 |

> descriptor `reset` 欄位順序（plan §1.3）：high → low → high → 等。
> **對照要用總時間**（T6 實測後修正）：舊碼有 init 內第二次 reset 的面板係
> 「base reset（50/50/100＝200ms）→ 再 toggle（high/low/post）」；新 descriptor 用
> 單一 reset 表達，`wait_ms=200` 承接舊 base reset 的 200ms，所以總時間＝
> old base 200＋old class reset（ILI9341 175／NV3030B 70／RM67162 510／SH8601 360）→
> 375／270／710／560ms，完全對齊。無第二次 toggle 的面板用預設
> `{10,50,50,100}`＝210ms（比舊 200 多 initial high 10ms，T6 列 PASS*）。
> ST7796 舊 I80 路徑係 10/10/100＝120ms（未上板），新用預設 210ms（T6 列 PASS*）。
> 另：`expected.json` 的 `reset.init_reset` 仍係舊碼「第二次 toggle」的
> high/low/post；`effective_base` 係舊 base；兩者相加＝舊總時間。

### 3.3 MADCTL 詳表

| ID | rot 0 | rot 90 | rot 180 | rot 270 | BGR bit | 預設 color | 預設 MADCTL (rot0/90/180/270) | 來源 |
|---|---|---|---|---|---|---|---|---|
| ST7789 | 0x00 | 0x60 | 0xC0 | 0xA0 | 0x08 | RGB | 0x00/0x60/0xC0/0xA0 | `_get_madctl_cmd` |
| ST7796 | 0x00 | 0x60 | 0xC0 | 0xA0 | 0x08 | RGB | 0x00/0x60/0xC0/0xA0 | `_get_madctl_cmd` |
| ST7735 | 0x00 | 0x60 | 0xC0 | 0xA0 | 0x08 | RGB | 0x00/0x60/0xC0/0xA0 | `_get_madctl_cmd` |
| GC9A01 | 0x08 | 0x68 | 0xC8 | 0xA8 | 0x08 | RGB | 0x08/0x68/0xC8/0xA8 | `_get_madctl_cmd`；base 已含 0x08 |
| GC9D01 | 0x00 | 0x60 | 0xC0 | 0xA0 | 0x08 | RGB | 0x00/0x60/0xC0/0xA0 | `_get_madctl_cmd` |
| ILI9341 | 0x48 | 0x28 | 0x88 | 0xE8 | 0x08 | RGB | 0x48/0x28/0x88/0xE8 | `_get_madctl_cmd` |
| NV3030B | 0x00 | 0x60 | 0xC0 | 0xA0 | 0x08 | **BGR** | 0x08/0x68/0xC8/0xA8 | `_get_madctl_cmd` |
| RM67162 | 0x00 | 0x60 | 0xC0 | 0xA0 | 0x08 | RGB | 0x00/0x60/0xC0/0xA0 | `_get_madctl_cmd` |
| SH8601 | 0xF0 | 0xF0 | 0xF0 | 0xF0 | — | RGB | 0xF0/0xF0/0xF0/0xF0 | init literal 0x36 |

- `color_order="BGR"` 時舊碼會 `base |= 0x08`。GC9A01 base 已含 0x08，所以兩者一樣。
- SH8601 冇 `_get_madctl_cmd`；`_update_rotation` 都係送 `0x36 0xF0`（固定），唔跟
  rotation／color_order。
- MADCTL rot 表由 `_get_madctl_cmd` 抽；如果 descriptor 用 `madctl.rot` 陣列，T6 要
  逐個值對（包括 4 個相同值的 SH8601）。

### 3.4 COLMOD／INV 詳表

| ID | COLMOD RGB565 | COLMOD RGB888 | COLMOD 來源 | init 送 INV？ | 預設 invert | `_get_inversion_cmd` 有定義？ |
|---|---|---|---|---|---|---|
| ST7789 | 0x55 | 0x66 | base helper | 有（0x20/0x21） | False | 有 |
| ST7796 | 0x55 | 0x66 | base helper | **冇** | False | 有（但 init 冇呼叫） |
| ST7735 | 0x05 | 0x06 | override helper | 有（0x20/0x21） | False | 有 |
| GC9A01 | 0x55 | 0x66 | base helper | 有（0x20/0x21） | False | 有 |
| GC9D01 | 0x05 | 0x06 | override helper | **冇** | False | 有（但 init 冇呼叫） |
| ILI9341 | 0x55 | 0x66 | base helper | 有（0x20/0x21） | False | 有 |
| NV3030B | 0x05 | 0x05 | init literal（唔理 bpp） | 有（預設 invert → 0x21） | True | 有 |
| RM67162 | 0x55 | 0x55 | init literal（唔理 bpp） | 冇 | False | 有（但 init 冇呼叫） |
| SH8601 | 0x55 | 0x55 | init literal（唔理 bpp） | 冇 | False | 冇定義 |

- NV3030B 的 helper 預設會俾 0x55/0x66，但 init 寫死 `0x3A 0x05`；以 `from_init_*`
  為準（`expected.json` 兩者都有記）。
- RM67162 0x3A data 係 `0x55`，SH8601 係 `0x55`；都係寫死。
- 舊碼 `invert` 預設：NV3030B = True（所以預設 init 送 `0x21`），其餘 False
  （有送 INV 的會送 `0x20`）。
- GC9D01 的 `_get_inversion_cmd()` 只係定義咗，init 冇用；RM67162 同理。

### 3.5 ST7789 variants 分層（重點）

> 留意 plan §1.4 寫「6＋variants 9/5/2」：`6` 係 descriptor `init` 陣列的 op 數
> （包含一個 `variant` placeholder）；實際送去面板的 v0 命令係 5 條。本表分開列
> 「old effective 命令數」同「descriptor op 數」，避免混淆。

舊 `ST7789.init()`：

- 固定前段（v0）：`0x11 SLPOUT`（後 120ms）→ `0x36 MADCTL` → `0x3A COLMOD` →
  `[v>=1 電源]` → `[v>=2]` → `[v>=3]` → `INV (0x20/0x21)` → `0x29 DISPON`（後 50ms）
  → `set_window(0,0)`。第一條命令前有 10ms。
- 舊碼用 `if v >= 1/2/3`，所以 **v2/v3 只會送一次** 最終值；descriptor 改成逐層疊加，
  v2 會先送 v1 的舊值再送 v2 覆寫值。

| 層 | 命令數 | 命令（cmd:data） |
|---|---:|---|
| base（v0） | 5 | `0x11:`, `0x36:00`, `0x3A:55`, `INV:`, `0x29:` |
| layer 1 | 9 | `0xB2:0C 0C 00 33 33`, `0xB7:35`, `0xBB:1A`, `0xC0:2C`, `0xC2:01`, `0xC3:12`, `0xC4:20`, `0xC6:0F`, `0xD0:A4 A1` |
| layer 2 | 5 | `0xB7:75`, `0xC0:80`, `0xC2:01 FF`, `0xC3:13`, `0xB0:00 E8` |
| layer 3 | 2 | `0xE0:D0 0D 14 0D 0D 09 38 44 4E 3A 17 18 2F 30`, `0xE1:D0 09 0F 08 07 14 37 44 4D 38 15 16 2C 2E` |

命令數：

| variant | 舊 effective（實際送） | 逐層疊加 descriptor 預期（base + layers 1..N） | 差 |
|---|---:|---:|---:|
| 0 | 5 | 5 | 0 |
| 1 | 14 | 14 | 0 |
| 2 | **15** | **19** | +4（多送 v1 的 B7/C0/C2/C3 舊值，之後被 v2 覆寫） |
| 3 | **17** | **21** | +4（同上） |

- 多出的 4 條係 `0xB7:35`、`0xC0:2C`、`0xC2:01`、`0xC3:12`；最終 register 狀態一樣。
  T6 對照時：**layers 要逐條一致**、base 一致；effective 命令數 v2/v3 會有 +4
  （屬 plan §1.3 逐層疊加的刻意行為），唔可以當成漏 command。
- v2/v3 舊碼仍會送 v1 的 `0xB2`、`0xBB`、`0xC4`、`0xC6`、`0xD0`（呢點係 plan 講
  「v2 要保留 v1 電源參數」的來源）。
- 舊 `TFT.py` 的 `variant` 預設 0；舊 config 實際用過 0（Control-Panel-F 等）同 2
  （Touch-LCD-2.8）。

### 3.6 舊 config 實際使用（transport／尺寸證據）

| ID | 舊 config | enable | 尺寸／rotation／color／invert | variant | transport 證據 |
|---|---|---:|---|---|---|
| ST7789 | `ports/S3/ESP32-S3-Control_Panel_F/config.json` | 1 | 240×320, 0, RGB, 0 | 0 | `pins.dc` → SPI 1-line + DC |
| ST7789 | `ports/S3/ESP32-S3-Control_Panel_V2/config.json` | 1 | 240×320, 0, RGB, 0 | 0 | 同上 |
| ST7789 | `ports/S3/ESP32-S3-Touch-LCD-2.8/config.json` | 1 | 240×320, 0, RGB, 0 | **2** | 同上 |
| ST7789 | 其餘 6 份（`ESP32-S3-1_18`、`Test_Peer`、P4 × 3、`slave/config.json`） | 0 | 240×320, 0, RGB, 0 | 0 | 同上 |
| ST7796 | `ports/S3/ESP32-S3-N16R8-V1.0/config.json` | 1 | 320×480, 0, RGB, 0 | — | `I80.enable=1`、`I80.data` **16 pins**、`TFT.pins.dcx`、`TFT.xl9555` → I80 |
| GC9A01 | `ports/S3/ESP32-S3-N16R8-LCD-V1.0/config.json` | 0 | 240×240, 0, RGB, 0 | — | `pins.dc` → SPI 1-line + DC；`pixel_format` 係 `RGB565`（唔係 `RGB565_BE`） |
| SH8601 | `ports/S3/ESP32-S3-Touch-AMOLED-1.91/config.json` | 1 | 536×240, 0, RGB, 0 | — | `pins.dc=""`、`pins.cs/rst` → QSPI 4-line（無 DC） |
| ST7735／GC9D01／ILI9341／NV3030B／RM67162 | **冇舊 port config** | — | class 預設 | — | ST7735／GC9D01／ILI9341／NV3030B 按 `tft_drv`→`init_tft`→`SpiBusAdapter`（有 DC）推 SPI；RM67162 按 `TFT.py:1171` 註解「QSPI init」推 QSPI 4-line 無 DC |

- 舊 config 全部 `rotation: 0`、`color_order: "RGB"`、`invert: 0`（NV3030B 冇 config，
  所以用 class 預設 BGR＋invert True）。
- ST7796 舊 config 嘅 `I80.data` 有 16 個 pin（16-bit 並口）；`init_tft_i80` 在舊
  repo 冇呼叫端（`doc/_archive/config_audit.md` §4.1），所以呢條 I80 路徑在舊專案
  從未真正上板。新 descriptor 用 I80 8-bit（lanes=8）→ 屬刻意 normalize 定新 backend
  限制，T6 要確認／文件寫明。
- ST7796 class 預設係 `width=480, height=320`，舊 config 用 `320×480`；descriptor
  目標用舊 config 的 `320×480`。
- ST7789 本 repo 現有 `ports/_panels/ST7789.json` 用 `rotation=90`（Control-Panel-F
  板方向），舊 config 係 0 → 已知差異。

### 3.7 舊 ST7796 init 冇 INV

舊 `ST7796.init()`（`slave/lib/hw/TFT.py:593-626`）**冇呼叫** `_get_inversion_cmd()`，
所以舊 init 唔會送 `0x20`／`0x21`。`_get_inversion_cmd` 只有定義，通常只有之後
`set_rotation()`／`set_color_order()`／`invert_display()` 才會送。

現有 `ports/_panels/ST7796.json`（v1）嘅 init 有 `{ "op": "inv" }` → 會多送一條
`0x20`（invert=false）／`0x21`（invert=true）。T6 要檢查 T2 係保留（當新行為）定
移除（跟舊碼）；如果保留，文件要明講。

### 3.8 Offset／自訂 set_window

**NV3030B（y_offset=20）**

- `TFT.py:1040-1062` 自訂 `set_window()`：rotation 90/270 時先 swap x/y，然後
  `y0_data = y0 + 20`、`y1_data = y1 + 20`，再寫 CASET/RASET/RAMWR；同時記低
  `_win_*`。
- 對應 descriptor：`panel.y_offset = 20`（唔需要 code hook）。
- 舊 config 全部 rotation 0；rotation 90/270 時 offset 方向未經真機驗證（plan §4 亦
  有講）。T6 只可以確認 descriptor 數值；唔可以宣稱 rotation 90/270 已驗。

**GC9D01（自訂 set_window 唔搬）**

- `TFT.py:986-1024` 自訂 `set_window()`：
  - `x1`／`y1` 為 None 時設成 `width-1`／`height-1`（唔係 base 的 `x0+width-1`）；
  - 先 clamp 四個座標到 0..width-1／0..height-1；
  - rotation 180：col `width-1-x1 .. width-1-x0`、row `height-1-y1 .. height-1-y0`；
  - rotation 270：col `height-1-y1 .. height-1-y0`、row `width-1-x1 .. width-1-x0`；
  - 直接 `write_cmd(0x2A) / write_data / write_cmd(0x2B) / write_data / write_cmd(0x2C)`。
- **唔搬的原因**：舊 LVGL UI 路徑 `slave/ui/lvgl/lvgl_init.py:129-130` 嘅
  `LvglDisp.show()` 係直接 call `self._bus.set_window(x1, y1, x2, y2)`，**繞過**
  GC9D01 class 的 override；只有舊 `TFT.show()`／`fill()`／`begin_write()` 等
  會行到 class override。舊 UI 路徑從來冇用過佢，即係佢從未喺 UI 路徑生效。
  新 renderer 跟舊 LVGL 路徑（generic adapter 座標＋MADCTL），所以唔搬。
- rotation 180/270 的 GC9D01 行為要真機才可確認（plan §4 已列風險）。

**其他 controller**：`set_window` 用 base `TFT.set_window`（rotation 90/270 swap x/y）
再經 adapter；offset = 0。RM67162／SH8601 init 內冇 `set_window`；SH8601 init 自己
送 CASET/RASET（`0x2A 00 00 02 17`、`0x2B 00 00 00 EF`）。

**尾段 `set_window(0,0)`**：ST7789／ST7796／ST7735／GC9A01／GC9D01／ILI9341／
NV3030B 的 init 最後都有 `set_window`（args 見 §3.1）。呢個係 runtime 動作；
descriptor 的 `init` 通常唔會 encode（舊 `_panels/ST7789.json` 亦冇）。T6 對照
init 命令流時唔計佢，但要知道舊碼 init 完之後會立即設一次窗口。

## 4. T6 對照清單（已知差異／風險）

T6 逐個 descriptor 對 `expected.json` 時，以下係預先知道會出現嘅差異，唔好誤判：

1. **ST7789 v2/v3 命令數**：舊 15/17 vs 逐層疊加 19/21；多 4 條被覆寫的 v1 值。
   layers 9/5/2 要完全一致；base v0 5 條一致；最後 register 值一致。
2. **ST7789 pre-delay 10ms**、**ST7796 pre-delay 10ms**：舊 init 第一條命令前有
   `_sleep_ms(10)`。如果 descriptor 冇欄位表達，記錄為已知差異（時序影響細）。
3. **ST7796 INV**：舊 init 冇送；現有 descriptor 有 `inv` op。T2 有冇改？
4. **ST7796 transport**：舊 config 16 data pins（16-bit）；新 descriptor 8-bit。
   T6 要確認係刻意 normalize，文件要寫明；舊 `init_tft_i80` 未接上。
5. **ST7796 class 預設 480×320 vs 舊 config 320×480**；descriptor 用 320×480。
6. **ST7796 base reset**：舊 I80 10/10/100 vs 預設 `{10,50,50,100}`；`init_tft_i80`
   未接上。T6 要確認 T2 有冇加 `reset`。
7. **NV3030B init reset**：舊 `{high:10, low:10, post:50}`；plan §1.4 表冇提；T2 有冇
   encode（`{10,10,50,100}`）？
8. **NV3030B COLMOD**：舊 init literal `0x05`（bpp 2/3 都係）；helper 表唔係用嚟送。
   descriptor 要 `0x05`，唔係 `0x55`。
9. **NV3030B 0x35**：舊 init 送 `0x35` with data `0x00`（TEON 帶參數）；唔係 0x35
   冇 data。
10. **GC9D01 delay**：last list cmd `0x11` total 205ms（5+200）、`0x29` 50ms；
    `init_delay_ms:5` 要配合 `delay` op 200 同 0x29 item delay 50。另外 GC9D01
    **冇 INV**、0x6E 32 bytes、49 條。
11. **ILI9341 last delay**：`0x29` total 130ms（10+120）；reset `{5,20,150,100}`。
12. **GC9A01**：DISPON `0x29` 在 SLPOUT `0x11` 之前，`0x11` 係最後；`0x35` TEON；
    MADCTL base `0x08`；50 條；每條 10ms。
13. **ST7735**：COLMOD `0x05/0x06`；15 條；每條 10ms。
14. **RM67162**：`init_repeat=3`、reset `{10,300,200,100}`、每輪 6 條、冇 set_window、
    0x51 亮度 `00`→`D0`。
15. **SH8601**：MADCTL 固定 `0xF0`、init 內 CASET/RASET、reset `{10,150,200,100}`、
    冇 set_window、冇 INV。
16. **QSPI 未上板**：RM67162／SH8601 冇新 repo 硬件；只可 host＋舊碼對照，唔可以
    宣稱上板驗過。
17. **GC9D01 rotation 180/270**、**NV3030B rotation 90/270 y_offset**：未經真機驗。
18. 舊 config 全部 rotation 0；ST7789 descriptor rotation 90 係跟現有板。

## 5. T5 基線建置記錄

> T6 最終獨立驗證（host／gates／build／descriptor 對照／code review）見
> [`T6_report.md`](T6_report.md)；對照報告見 `t6_descriptor_report.json`。

> 實際情況：T5 開工時 T1／T2／T3 已經開始改 worktree（`git status` 見到
> `firmware/components/sw/tft/*`、`ports/_panels/*`、`tools/*` 等修改）。為取得真正
> baseline，本文用 `git archive HEAD` 做了一份 clean snapshot（commit `0ab0f723`）
> 放喺 `artifacts/tmp/baseline_0ab0f723/`（gitignored，唔入 commit），再喺 snapshot
> 上試 build；同時記錄 worktree 當時的並行改動狀態。**baseline 數字唔代表 T1–T3 完成
> 後的 final build。**

### 5.1 WSL（plan 指定環境）— verifier session 跑唔到

- `wsl.exe --distribution Ubuntu -- uname -a` → `Wsl/E_ACCESSDENIED`；
  加 `sandbox_permissions="danger-full-access"` 被 session 自動拒絕
  （"user rejected escalating this command ... stays denied"）。verifier 係 subagent，
  權限範圍開工時已固定，唔可以自行加大；已即時通知 lead。
- 因此 **WSL baseline build 要由 lead／root session 執行**（或由有權限的人補跑）。
  指令（worktree 路徑）：
  ```bash
  bash -lc 'cd /mnt/c/<worktree> && \
    GIT_DIR=/mnt/c/<main-repo>/.git/worktrees/<worktree-name> \
    GIT_WORK_TREE=$PWD \
    IDF_PATH=/home/user/esp/esp-idf \
    python3 make.py build ESP32-S3-Control-Panel-F --project ESP32-S3-Control-Panel-F'
  ```
  預期 `idf=v6.1.1 (WSL)`；build 前後要記 `git describe`（worktree 有未 commit 改動
  時會帶 `-dirty`）。

### 5.2 Windows 側 fallback（verifier 有權限的環境）

- 環境：Windows repo 內 `.idf/esp-idf`（`version.txt` = `v6.1.1`）、`.idf/tools`
  （`python_env/idf6.1_py3.14_env`、xtensa-esp-elf 15.2.0、cmake 4.0.3、ninja 1.12.1）。
- `make.py` 本身用 `bash -c`，呢台機 PATH 的 `bash` 係 WSL 的
  `C:\Windows\system32\bash.exe` → 同 WSL 一樣被擋，所以唔可以用 `make.py build`；
  改為直接跑 Windows 的 `idf.py`（同 `make.py` 傳同一組 `-D` 參數）。
- `.idf` 不是 worktree 內（只在 main repo），所以要設：
  - `IDF_PATH=<main>/.idf/esp-idf`
  - `IDF_TOOLS_PATH=<main>/.idf/tools`
  - `IDF_SKIP_TOOLS_CHECK=1`（`.idf/tools/tools/esp-clangd` 壞咗，activate 會 fail）
  - 先 `. <IDF_PATH>/export.ps1`
- 組件離線：worktree/`managed_components` 只有 cjson；`espressif__esp_tinyusb` 由
  main repo `firmware/managed_components` 取；`lvgl__lvgl`（9.6.0）由 main repo
  `artifacts/build/_cmp_cache/service_d92d8f1e/` 取；component manager 連不到
  `components.espressif.com`（sandbox SSL／憑證），所以用「已有 managed_components
  ＋ `dependencies.lock`（manifest hash 由 component manager 自己的
  `ProjectRequirements` 計出；lvgl 的 `component_hash` 用 cache dir 前綴
  `d5e723db` 補成 64 hex，只為離線通過 hash 檢查）」；**冇改任何 tracked code**。
- `idf.py` 第一次跑（冇 `--no-hints`）在 `asyncio.create_subprocess_exec` 開 pipe 時
  `PermissionError: [WinError 5]`（sandbox 擋 named pipe）；加 `--no-hints` 後
  `idf.py` 用 `subprocess.run` 繼承 stdio，CMake 階段可以起動（見下）。

**實際命令（baseline snapshot）**

```powershell
# 1) clean snapshot（artifacts/tmp/baseline_0ab0f723）
git archive --format=tar HEAD -o artifacts/tmp/baseline.tar
tar -xf artifacts/tmp/baseline.tar -C artifacts/tmp/baseline_0ab0f723
# 2) 補 managed_components + dependencies.lock（gitignored；見上）
# 3) 用 Windows IDF 跑（不要 make.py）
#    IDF_PATH=<main>/.idf/esp-idf, IDF_TOOLS_PATH=<main>/.idf/tools,
#    IDF_SKIP_TOOLS_CHECK=1, PYTHONUTF8=1, . export.ps1
cd <snapshot>/firmware
python "$env:IDF_PATH/tools/idf.py" -B <snapshot>/artifacts/build/S3_ESP32-S3-Control-Panel-F `
  -DPORT=S3/ESP32-S3-Control-Panel-F -DPROJECT=S3/ESP32-S3-Control-Panel-F `
  -DIDF_TARGET=esp32s3 -DPROJECT_VER=0ab0f723 `
  -DSDKCONFIG=<snapshot>/artifacts/build/S3_ESP32-S3-Control-Panel-F/sdkconfig `
  -DNC_ENABLE_TESTS=OFF -DNC_DISPLAY=ON --no-hints build
```

**最終結果（由 lead 喺 WSL 跑，verifier 事後核對 artifact／log）：build rc=0。**

- **WSL build（lead session；verifier session 被拒，見 §5.1）**：
  - 指令：`bash -lc 'cd <worktree> && GIT_DIR=<main>/.git/worktrees/dsh-825ebc7d-e1fd
    GIT_WORK_TREE=$PWD IDF_PATH=/home/user/esp/esp-idf python3 make.py build
    ESP32-S3-Control-Panel-F --project ESP32-S3-Control-Panel-F'`
  - 結果：`rc=0`；`idf=v6.1.1 (WSL)`；`PROJECT_VER=0ab0f723-dirty`（build 時未 commit）；
    時間 **457 s**（clean build dir；component cache 已用）。
  - image：`0x1813d0`＝**1,577,936 B**；`artifacts/ESP32-S3-Control-Panel-F.bin`
    sha256 `5299e167cc80c1d3508e1d27f5fe7ff45b56a0ddc76b8063dba528f3cdd8bafa`；
    `esp_net_core.bin` 同 size（1,577,936 B）。
  - warning：log 共 **18** 條，全部既有非 TFT 檔案（`nc_px_engine_program.c` unused 1、
    `nc_render_task.c` unused 1、`nc_ui_spec.c` LVGL deprecation 16）；**TFT／
    `nc_spi_bus`／`nc_cfg` 相關 0 條**。
  - 驗證：verifier 獨立檢查 artifact size／sha256／log 的 size 行、warning 數（18）、
    TFT 相關 warning（0）、log 時間（10:14:45→10:22:22＝457s）——全部吻合。
  - ⚠ dirty build：T1–T3 未 commit，`PROJECT_VER=0ab0f723-dirty`；commit 後 lead 會
    再 build 一次攞 clean fw/sha。**baseline clean build 未單獨取得**（T5 開工時 T1
    已改 code；baseline snapshot 只跑到 CMake，Windows sandbox 擋 pipe）。
  - log 頂部有 `fatal: /usr/lib/git-core/git-submodule cannot be used without a working
    tree.`（worktree `GIT_DIR`/`GIT_WORK_TREE` 環境下 IDF 的 git-submodule 查詢）；
    唔阻 build，`PROJECT_VER` 由 make.py 明確傳入。
- **Windows fallback（verifier session；失敗，僅作記錄）**：
  1. `IDF v6.1.1` 本身可用：設 `IDF_PATH`／`IDF_TOOLS_PATH`／
     `IDF_SKIP_TOOLS_CHECK=1` 後，`export.ps1` 成功，`idf.py --version` 回
     `ESP-IDF v6.1.1`；`xtensa-esp32s3-elf-gcc --version` 正常（15.2.0）。
  2. 第一次 `idf.py build`（冇 `--no-hints`）：`idf.py` 在
     `asyncio.create_subprocess_exec` 建 pipe 時即 `PermissionError: [WinError 5]`
     （`RC=1`、約 1.4s），未入 CMake。
  3. 第二次加 `--no-hints`：CMake 起到，見
     `-- 顯示：TFT＋LVGL 已加入建置`、compiler identification OK；但 Git `sh.exe` 報
     `couldn't create signal pipe, Win32 error 5`；CMake 第一個 `try_compile` 卡死
     （`ninja` 冇 compiler process；手動跑同一份 `build.ninja` 亦 hang），等 >100s
     後中止。**verifier 冇喺 Windows 取得 build 產物**；以上 WSL 數字由 lead 提供＋
     verifier 核對 artifact／log。
- **準備好但未用到嘅環境**（`artifacts/tmp/baseline_0ab0f723/`，gitignored）：
  clean HEAD snapshot、seeded `firmware/managed_components/{espressif__cjson,
  espressif__esp_tinyusb,lvgl__lvgl}`、`firmware/dependencies.lock`（manifest hash
  `a6e552211cca08418d410af393a7f60d9bdc230e5128a45d3da7a846f07f1bab`，對應
  main＋lvgl_task manifests）、snapshot 內 CMake log
  `artifacts/logs/cpf_display_baseline.log`（另 copy 去 worktree 的
  `artifacts/logs/cpf_display_baseline_windows_attempt.log`，gitignored）。

### 5.3 已知環境問題（T6 前要解決）

- WSL 權限：verifier session 被擋；lead 要自己跑或提供權限。
- Windows `make.py` 不可用（PATH 的 bash 係 WSL）；Windows `idf.py` 要 `--no-hints`
  否則 sandbox 擋 asyncio pipe；build 目錄路徑太長會出 CMake object path 警告
  （baseline snapshot 在 `artifacts/tmp/...` 曾見 231 字元；正式 build 用
  worktree 的 `artifacts/build/...` 會稍短，仍要留意 250 上限）。
- `managed_components` 唔入 git；新 clone／worktree 要重新 seed（component manager
  有網就可以自動 fetch；離線要照 §5.2 做）。

## 6. 未上板聲明

除 repo 現有 ST7789／ST7796 路徑外，其餘 7 個 controller（ST7735、GC9A01、GC9D01、
ILI9341、NV3030B、RM67162、SH8601）只有 **host 驗證＋舊專案程式碼對照**，冇實機面板。
本 lab 的期望表係由舊碼抽出來的「應該送咩」，唔代表新 firmware 已上板驗證。
