# 面板文件化＋統一渲染器 — 設計與落地計劃

> 2026-12-09：component `display_renderer` 改名 `sw/tft`；`nc_renderer_*` → `nc_tft_*`；型號 class 目錄後續加（下文歷史名稱保留）。
> 2026-12-17：**R4 ✔（TFT 驅動統一）**——descriptor **schema v2**、型號 class 層退場、9 個 controller 全部文件化
> （首版：2 內嵌＋7 型號庫；只有 ST7789 已上板）；`tools/panel_use.py` 一鍵切換。**同日用家定案改
> FAT-only**（來源 `/data/tft/<ID>.json`、repo 型號庫 `ports/panels/`、project seed）；再補正
> **cache 流程**：boot 由 `tft_cache.c` 掃來源打包 `/data/cache/tft.ncst`（NCTFT；loader 只讀 cache；
> `src=cache`；有 cache 後刪來源照 boot）；`TFT.profile`＝檔名（JSON 冇 `id`）；
> `ports/_panels`／`ports/_panel_lib`／`tools/panel_pack.py`／labs 已刪。首版驗證 status §7.786
> （歷史）、FAT-only 來源版 §7.787（歷史）、cache 流程 §7.788；細節見
> [`tft-driver-unification.md`](tft-driver-unification.md)。**下文 §1–§6 係 2026-12-06／09 設計歷史
> （v1、embed 年代）**，v2／FAT 來源＋cache 現況見 §7。


> **狀態**：2026-12-06 起草；**R1 ✔**（SPI/QSPI＋ST7789 文件化＋renderer，上板，status §7.589）；
> **R2 ✔**（I80 backend＋config 鏈＋ST7796 I80 descriptor，host 驗證，status §7.591；本板冇 I80 硬件未實機驗）。
> **R4 ✔（2026-12-17）**（schema v2＋型號庫＋class 層退場；同日 FAT-only 簡化＋cache 流程補正；
> 只有 ST7789 已上板，其餘 8 個只有 host＋舊碼對照；首版 status §7.786、FAT-only §7.787、cache §7.788；
> **2026-12-17 真機 USB 驗證（§7.789）：ST7789 cache 流程／seed／`panel_use` PASS（刪來源 reboot 仍 boot）**）。
> **目標板**：`ports/hardware/S3/ESP32-S3-Control-Panel-F`（ST7789 240×320 SPI）。
> **前置**：M1/M2 已完成（`drv_spi`＋`drv_tft`＋LVGL＋JSON UI runtime；status §7.587／§7.588）。

## 0. 用家定案（2026-12-06）

> 「型號之間的差異其實只有**初始化指令**、**顯示指令**兩種，然後就是**設定模式**這些，
> 所以完全可以用文件表達一個型號的驅動。……另一個設計就是**渲染器**，我們應該透過渲染器
> 來顯示；我的目標是**所有這些總線都會透過它來顯示**。」

⇒ 兩個正交的「多樣性」要分開：

| 多樣性 | 放邊 | 表達方式 |
|---|---|---|
| **總線種類**：SPI／QSPI／OPI／I80／RGB／DSI／I2C | **renderer bus backend**（C，少量） | 一個 backend 一組 ops；renderer 唔知線材細節 |
| **面板型號**：ST7789／ST7735／GC9A01／ILI9341… | **panel descriptor file**（JSON，多份） | init／display／mode 全部資料化；加型號＝加 JSON |

## 1. Panel descriptor v1（`ports/_panels/<ID>.json`；歷史）

> 2026-12-17 起用 **schema v2**（見 §7）；下面保留 v1 原稿作歷史，唔好照抄嚟加新型號。

一份 descriptor = 一個型號嘅完整驅動資料。分四塊：

```jsonc
{
  "version": 1,
  "id": "ST7789",
  "desc": "240×320 SPI 面板（本板 Control-Panel-F）",

  // ① 介面（renderer 用；腳位仍然只在 wiring.json）
  "transport": {
    "kind": "spi",              // spi | i80 | rgb | dsi（backend 家族）
    "lanes": 1,                 // 1/2/4/8 → 線寬自動
    "dc": true,                 // 4-wire SPI（false = QSPI 協議）
    "qspi": { "cmd_opcode": "0x02", "write_opcode": "0x32" }
  },

  // ② 設定模式（board 可 override；預設放呢度）
  "panel": {
    "width": 240, "height": 320,
    "x_offset": 0, "y_offset": 0,
    "rotation": 90,             // 0/90/180/270
    "color_order": "RGB",       // RGB｜BGR
    "invert": false,
    "color_format": "RGB565_BE",
    "init_variant": 0,
    "backlight_active": 1
  },

  // ③ 顯示指令（regs：opcode 對照）＋ ④ 初始化指令（init：有序 sequence）
  "regs": {
    "slpout": "0x11", "madctl": "0x36", "colmod": "0x3A",
    "caset": "0x2A", "raset": "0x2B", "ramwr": "0x2C",
    "inv_on": "0x21", "inv_off": "0x20", "dispon": "0x29"
  },
  "init": [
    { "op": "cmd", "cmd": "slpout", "delay_ms": 120 },
    { "op": "cmd", "cmd": "madctl", "mode": "madctl" },   // 值由模式設定計
    { "op": "cmd", "cmd": "colmod", "mode": "colmod" },
    { "op": "variant" },                                   // 展開 variants[N]
    { "op": "inv" },                                       // inv_on／inv_off
    { "op": "cmd", "cmd": "dispon", "delay_ms": 50 }
  ],
  "variants": {
    "1": [ { "cmd": "0xB2", "data": ["0x0C","0x0C","0x00","0x33","0x33"] } ],
    "2": [ ... ], "3": [ ... ]
  },

  // ⑤ 顯示層參數（window 格式；多數面板 2-byte 座標）
  "display": { "xy_bytes": 2 }
}
```

- 數值接受 `"0x.."` 字串或十進位；`cmd` 可以係 `regs` 名或直接數值（特殊命令）。
- `op` 種類：`cmd`（raw 命令）、`variant`（展開 variant 表）、`inv`（按模式選 inv_on/off）、
  `delay`（純延時）。
- 新增型號 = 加一份 JSON（＋`panel_check` 驗證＋上板目視）；**唔使改 C**。
- 新增總線 = 加一個 renderer backend（`cmd`／`write_pixels`／`wait`）。

## 2. 渲染器（renderer）

```
LVGL / UI / JPEG / 任何畫面來源
        │  draw_bitmap(x,y,w,h,pixels)（native 或指定 format）
        ▼
┌───────────────────────────────────────────────┐
│ components/display/renderer                    │
│  · panel descriptor 解讀（madctl/colmod/inv）  │
│  · RST／背光 GPIO、init sequence、delay        │
│  · set_window：caset/raset（+offset）          │
│  · draw：ramwr＋像素（色彩格式轉換）           │
│  · 統計／last_err／status                      │
├───────────────────────────────────────────────┤
│ nc_render_bus_ops_t（每個總線一個 backend）     │
│  cmd(cmd,param,n)  write_pixels(ramwr,buf,len) │
└───────┬──────────────┬──────────────┬──────────┘
     bus_spi        bus_i80        bus_rgb/dsi…
   （nc_spi_bus）  （nc_i80_drv）    （後續）
```

- **LVGL 只識 renderer**（不再直接 call drv_spi／drv_tft）。
- renderer 唔識 pixel／LED／NC4；renderer 唔直接寫 register（交 backend）。
- 腳位仍然只在 `wiring.json`；descriptor 唔准有腳位（`panel_check` 會擋）。
- panel 選擇：`driver.json:TFT.profile` → descriptor id；runtime 可以 FAT
  `/data/panels/<id>.json` 覆蓋（壞檔 fallback 內嵌＋大聲 log，避免 boot loop）。

## 3. 檔案佈局（目標）

```
ports/_panels/
  README.md                 schema／規則
  ST7789.json               ← 由 drv_tft 的 C 表搬過來（真值）
  ST7735.json ...           之後逐型號加
firmware/components/display/renderer/
  include/nc_renderer.h     public API（display_task 用）
  include/nc_render_bus.h   backend contract（bus_spi／bus_i80…實作）
  nc_renderer.c             init／window／draw／backlight／stats
  nc_renderer_panel.c       descriptor JSON → struct（可 host test）
  bus_spi.c                 SPI/QSPI backend（nc_spi_bus）
  bus_i80.c                 R2：I80 backend（nc_i80_drv）
  nc_panels_gen.c           由 tools/panel_pack.py 生成（所有 descriptor 內嵌）
tools/panel_pack.py         ports/_panels/*.json → C 表（build 時）
tools/panel_check.py        schema／規則驗證（run_all gate）
```

> **2026-12-17 現況（FAT 來源＋cache 流程）**：`ports/panels/`（9 個 controller 型號庫，唔入
> firmware）＋`ports/project/<chip>/<board>/data/tft/`（出廠預置；目前 CP-F／CP-F-ModeTest 放
> ST7789）；來源 FAT `/data/tft/<ID>.json` → boot 由 `tft_cache.c` 打包 **`/data/cache/tft.ncst`**
> （NCTFT；**loader 只讀 cache**；`src=cache`）；`TFT.profile`＝檔名、JSON 冇 `id`。`sw/tft/` 已移除
> 型號 class 檔（`st7789.c`／`st7796.c`／`tft_class.c`）；新增 `tft_cache.c`、`tools/panel_use.py`、
> `tools/tft_seed_gen.py`；`ports/_panels`／`ports/_panel_lib`／`tools/panel_pack.py` 已刪。
> 詳見 §7。

**移除**：`firmware/components/driver/drv_tft/`（C profile 表退役；邏輯搬 renderer）。

## 4. 驗收（R1：SPI/QSPI＋ST7789）

- [x] `panel_check` 全 PASS；ST7789 descriptor 同舊 C 表數值一致（panel_test 24/24）。
- [x] `panel_pack` 生成表；renderer 由 JSON 完成 init／window／draw。
- [x] display_task 只用 renderer；LVGL flush 照舊；`status display` 加 `panel`／`src`／`fmt`。
- [x] build 0 warning；host tests 全綠（panel_test 改 parser／pack 測試；run_all 33/33）。
- [x] 上板：畫面與 §7.588 一致（中文 settings 頁）、`draws=6 fail=0`、reboot 穩定；
      UI 熱載入不受影響。
- [x] 改 descriptor：FAT `/data/panels/ST7789.json` 改 `color_format` → `status display.fmt` 1→0；
      刪檔 reboot 回復 `embed/fmt=1`（證明文件驅動，唔使 rebuild）。

## 5. 里程碑

| 階段 | 內容 |
|---|---|
| **R1** | descriptor schema＋packer＋renderer＋SPI/QSPI backend；ST7789 文件化；上板回歸 |
| **R2 ✔** | I80 backend（同一 renderer／descriptor；`transport.kind=i80`）＋config 鏈（TFT.bus.type）＋ST7796 descriptor；drv_i80 補 cmd 相位 API；host 驗（renderer_test 71／i80_backend_test 22）；真機待 I80 面板 |
| **R3** | RGB/DSI backend 介面預留（P4）、read-ID probe（有 MISO 時自動選 profile）、多 panel 同時？、descriptor 熱載入 |
| **R4 ✔（2026-12-17）** | **TFT 驅動統一＋FAT 來源＋cache 流程**：descriptor schema v2（cumulative variants／`init_delay_ms`／`init_repeat`／`reset`／caps）、移除型號 class 層、9 個 controller 全部文件化；首版 embedded（`_panels` 2 內嵌＋`_panel_lib` 7 型號庫），同日用家定案改 **FAT-only**（來源 `/data/tft/<ID>.json`、repo 型號庫 `ports/panels/`、project `data/tft/` seed、`TFT.profile`＝檔名、冇 `id`／冇 embed／冇 fallback），再補正 **cache 流程**（boot 掃來源→`/data/cache/tft.ncst`（NCTFT）；loader 只讀 cache；`src=cache`；有 cache 後刪來源照 boot）；`tools/panel_use.py`（`--list`／`--profile`／`--dry-run`…）；**只有 ST7789 已上板**，ST7796（I80）＋其餘 7 個＋QSPI **未上板**；詳見 [`tft-driver-unification.md`](tft-driver-unification.md)／status §7.786（首版歷史）／§7.787（FAT-only 歷史）／§7.788（cache 流程） |

## 6. 風險

| 風險 | 對策 |
|---|---|
| FAT 冇檔／壞檔 → 開機黑屏（2026-12-17 FAT-only／cache 後） | **冇 fallback**：來源同 cache 都冇／active 來源壞＝明示 `panel <ID> 唔存在`／parse error；有 cache 之後刪來源照 boot；出廠預置靠 project `data/tft/` seed，換型號用 `panel_use.py` 上傳來源 |
| JSON 解析喺 main task（8 KB stack） | R1 上板量 main HWM；必要時 renderer init 搬 display task loop |
| descriptor 表達力不足（業界面板有奇葩命令） | `regs` 只係常用名；`init` 准直接數值 cmd；真係唔够就升 `schema version` 加 op |
| 移除 drv_tft 影響其他 board | 只有 display:true project 用；其他 project 唔編 display；`drv_tft` 無其他引用（先 grep 確認） |
| 行為回歸 | 上板目視＋`status display` draws／fail／spec 對照 §7.588 |

---

## 7. Schema v2 與 FAT 來源＋cache 型號庫（2026-12-17 落地；cache 流程為現況）

> 呢節係 **R4 現況**；§1 的 v1 schema 保留作歷史。完整設計契約見
> [`tft-driver-unification.md`](tft-driver-unification.md)。
> 2026-12-17 首版用 build-time embed（`ports/_panels`＋`ports/_panel_lib`＋`panel_pack`）；
> 同日用家定案改 **FAT-only**：**冇 build-time embed／冇 fallback／冇雙目錄**。首版驗證見
> status §7.786（歷史），FAT-only 來源版見 §7.787（歷史）；再補正 **cache 流程**：boot 由
> `tft_cache.c` 掃 `/data/tft/*.json`、merge 舊 cache → `/data/cache/tft.ncst`（NCTFT；多 profile）；
> **loader 只讀 cache**（`src=cache`）；有 cache 後刪來源照 boot；來源改→rebuild；來源壞→丟 entry
> （active 壞＝明示失敗）；cache 壞→由來源重打包；兩樣都冇→`panel <ID> 唔存在`。現況驗證見
> §7.788。`ports/_panels`、`ports/_panel_lib`、`tools/panel_pack.py`、`modules/lab/panel_*` 已刪。

### 7.1 為何要 v2

舊專案 9 個 controller 有 v1 表達唔到的嘢：ST7789 的 `variants` 係**逐層疊加**（v2 要保留 v1 的
電源參數再覆寫）、GC9A01 init 50 條、GC9D01 參數 32 B、每條命令的預設 delay、RM67162 整個
init 重複 3 次、ILI9341／RM67162／SH8601 面板專屬 RST 時序。

### 7.2 v2 新增欄位（root，全部可選；v1 descriptor 零改動）

| 欄位 | 範圍 | 預設 | 意思 |
|---|---|---|---|
| `version` | 1／2 | 1 | 2＝用下面新欄位；parser 收 1／2 |
| `init_delay_ms` | 0..5000 | 0 | 每條 `cmd`／`inv` 之後的預設 delay；item 有寫 `delay_ms`（包括 0）就以 item 為準；`delay` op 唔加 |
| `init_repeat` | 1..8 | 1 | 整個 `init` 序列重複幾次（RM67162＝3） |
| `reset` | 物件 | `{high_ms:10, low_ms:50, post_ms:50, wait_ms:100}` | RST 時序：high→low→high→等；每個 0..5000 |

- **`variants` 改逐層疊加**：`init_variant=N` 依序執行 `variants["1"]`…`variants["N"]`；冇 `variants`
  就只准 `init_variant=0`（設其他值＝明示錯誤）。layer key 要由 `"1"` 連續；每層最多 16 條。
- **上限**：`init` 64 條、每條參數 40 B、每層 variant 16 條、FAT descriptor JSON 16 KB、
  `TFT.profile`（＝檔名）23 字元（buffer 24 含 NUL；`NC_CFG_TFT_PROFILE_MAX` 12→24）。
  超過＝明示 parse 錯誤（唔截斷）；`panel_check` 同步擋。
- **冇 `id` 欄位**：檔名＝型號 id＝`TFT.profile`（只准英數／底線／減號）；JSON 內就算有 `id` 都
  忽略；唔使改內部名。
- **FAT 來源＋cache 規則**：來源 `/data/tft/<profile>.json`；boot 由 `tft_cache.c` 打包
  `/data/cache/tft.ncst`（NCTFT ver 1；loader **只讀 cache**）；冇有效 cache entry（來源同 cache 都
  冇／active 來源壞）→ `panel <profile> 唔存在`／parse error（明示；**冇** fallback）；
  `status display.src` 一律 `cache`。
- **`madctl.rot`** 可以 4 個相同值（SH8601 固定 `0xF0`）；`bgr_bit` 照舊。
- 數值只收整數（浮點＝error）；未知 op／mode、非字串欄位、未知 reset key、空 `init` 全部明示 error。

### 7.3 目錄佈局（FAT 來源＋cache）

| 位置 | 角色 | 入唔入 firmware |
|---|---|---|
| `ports/panels/*.json` | **repo 型號庫**（9 個 controller；唯一來源；冇 `id`） | ❌ 唔打包 |
| `ports/project/<chip>/<board>/data/tft/<ID>.json` | **出廠預置**（project seed；目前 CP-F／CP-F-ModeTest 預置 ST7789） | ✅ build 入 seed；**每次開機缺檔補回**寫去 FAT（已有檔唔覆蓋） |
| `/data/tft/<ID>.json`（裝置 FAT） | **來源**（boot 掃描／merge；有 cache 後可刪） | — |
| `/data/cache/tft.ncst`（裝置 FAT） | **cache**（NCTFT ver 1；多 profile；**loader 唯一讀取對象**；`src=cache`） | —（派生；可重建） |

- 新增型號：放 `ports/panels/<ID>.json` → `python3 tools/panel_check.py` → `panel_use.py --profile <ID>`；
  要出廠預置就複製去 project `data/tft/` 再 build；上傳來源後 reboot 自動入 cache。
- **微調**：`cp ports/panels/ST7789.json ports/panels/ST7789_slow.json` → 改內容 →
  `TFT.profile: "ST7789_slow"`；唔使改 C／唔使改 JSON 內 id。
- 型號 class 層已退場：`include/nc_tft_class.h`、`tft_class.c`、`st7789.c`、`st7796.c` 已刪；
  `nc_tft_class*`／`nc_tft_class_id()` 移除；型號差異全部落 descriptor。
- **冇** embedded pack／fallback／`nc_panels_gen`／`panel_pack`／`_panels`／`_panel_lib`／labs；
  build 只會由 `tools/tft_seed_gen.py` 將 project `data/tft/` 變 FAT seed（只係 seed／來源，唔係 runtime
  fallback）。cache 由 `tft_cache.c` 喺 boot 由來源打包（NCTFT）；字典 fixed `tft`（11）／owner
  `tft`（10）／payload `tft.ncst`／ver 1；寫 cache 成功 `note_file("/cache/tft.ncst")`；
  `/data/tft` 路徑變→字典 TFT entry STALE；`status cache` 7 slots 不變（TFT 同 schedule 一樣冇 slot）。

### 7.4 R4 完成狀態

- **9 個 controller 文件化**（`ports/panels/`）：ST7789、ST7796、ST7735、GC9A01、GC9D01、ILI9341、
  NV3030B、RM67162、SH8601；全部 `version:2` descriptor。
- **只有 ST7789 已上板**（Control-Panel-F；2026-12-17 cache 流程／seed／`panel_use` 真機 PASS，§7.789）；
  ST7796（I80）＋其餘 7 個＋QSPI **未上板**。
- 首版（embedded 設計）驗證：status §7.786（歷史；舊碼對照 9/9、T6 218 checks／0 FAIL；labs 已刪）。
- FAT-only 來源版驗證：status §7.787（歷史）。
- **cache 流程 host 驗證：status §7.788（`tft_test` 131、`cacheDict_test` fixed 9／reload 11、
  `cache_admin --selftest`、WebMaster cache tests 39 passed、build／strings）。**
- **ST7789 真機 USB 驗證：status §7.789（CP-F `0xEAB4`：OTA→`src=cache`；`tft.ncst` 3,452→6,856 B；
  `panel_use --profile ST7789_c` PASS；刪 `ST7789_c.json` reboot 仍 boot；restore ST7789 PASS；claim bug
  `00c7f3bf`）→ cache 流程／seed／`panel_use` PASS；其餘 8 個／QSPI 未上真板。**
- 已知未驗：GC9D01 rotation 180/270（舊 class 自訂 set_window 未搬，見 `tft-driver-unification.md` §4）、
  NV3030B rotation 90/270 的 y_offset 方向。
