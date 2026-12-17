# TFT 驅動：FAT-only＋文件化＋cache 流程（2026-12-17 定案）

> **用家定案**：
> 1. **firmware 唔打包任何 TFT 驅動**；來源係 FAT `/data/tft/<ID>.json`，boot 打包成 cache；
> 2. 之後透過 FAT 放新驅動（`/data/tft/<ID>.json`）；
> 3. 燒錄／出廠時可以預先放一份去 FAT（project seed）；
> 4. `TFT.profile` 同檔名係同一樣嘢；**唔使喺 JSON 內部再寫 `id`／綁定另一個名**；
> 5. 有時要微調某個驅動 → 複製一份、改名、改內容、設定揀嗰個檔名就得；
> 6. 臨時要換熒幕 → 放另一個 JSON 上 FAT＋改 `TFT.profile`＋reboot，唔使 rebuild。
>
> **同日用家補正（cache 流程）**：TFT 同其他組件一樣走狀態管理員／cache 流程——
> boot 時掃 `/data/tft/*.json` 打包成 `/data/cache/tft.ncst`（NCTFT）；`tft.c` loader
> **只讀 cache**，唔再直接讀 `<ID>.json`。**有 cache 之後，刪咗 `<ID>.json` 都照 boot**；
> 來源改咗就自動 rebuild。cache 記住全部見過嘅 profile（可以切換去已 cache 嘅另一型號）。

## 0. 一句話

```
ports/panels/<ID>.json            repo 型號庫（唯一來源；唔入 firmware）
        │ panel_use.py 上傳
        ▼
裝置 FAT /data/tft/<ID>.json      ★ 來源（boot 由 tft_cache 掃描／merge）
        │ boot：/data/tft/*.json → /data/cache/tft.ncst（NCTFT；同其他 cache 一樣）
        ▼
裝置 FAT /data/cache/tft.ncst     ★ 唯一 runtime 驅動來源（loader 只讀 cache）
        │ driver.json: TFT.profile = "<ID>"（＝檔名，唔使改 JSON 內任何 id）
        ▼
nc_tft_*（一個 loader／interpreter；無 class、無 embedded pack、無 fallback）
```

- **冇** `panel_pack`、**冇** `nc_panels_gen.c`、**冇** embedded fallback、**冇** `_panels`／`_panel_lib` 分家。
- **cache 流程（2026-12-17 補正）**：
  - boot（`nc_tft_install` 開頭）`tft_cache.c` 掃 `/data/tft/*.json`：來源有就 parse／normalize／
    計 CRC；同舊 `/data/cache/tft.ncst` merge（**來源已刪嘅 entry 保留**；來源改咗→rebuild；
    新來源→加入；來源壞→丟該 entry）；寫 cache（atomic tmp→bak→rename；內容一樣唔重寫）。
  - `NCTFT` ver 1：48 B header（magic／ver／count／payload_len／payload_crc）＋ N 個 entry
    `{profile[24], source_crc, json_len, json_crc, JSON}`；count ≤32、payload ≤64 KB；
    寫 cache 成功先 `nc_cache_tbl_note_file("/cache/tft.ncst")`（NCMANIF SET）；
    字典 fixed entry：`NC_CACHE_KIND_TFT`（11）／payload `tft.ncst`／owner
    `NC_CACHE_TBL_OWNER_TFT`／flags PREDECLARED|DERIVED／payload_ver 1；source_fp＝active
    profile 嘅 source CRC；`/tft` 路徑變 → 字典 TFT entry STALE；下次 boot 重建後 VALID。
  - **loader 只讀 cache**：`tft.c` → `nc_tft_cache_load()` 讀 `/data/cache/tft.ncst`；
    `src` 一律 `cache`（唔再係 fat）。
  - **有 cache 後刪來源**：來源唔存在、cache 有該 profile → 照 boot（連切換去已 cache 嘅
    另一型號都得）。**來源存在但壞** → 丟 entry、active 壞＝明示失敗（唔用舊 cache 蓋）。
    兩樣都冇 → `panel <ID> 唔存在`。
- 加型號＝加一個 `<ID>.json`（放 `ports/panels/` 做來源；上傳 FAT）；切換＝改
  `driver.json` 的 `TFT.profile`（或 `panel_use.py` 一鍵做）。
- **微調**：例如 `cp ports/panels/ST7789.json ports/panels/ST7789_slow.json` → 改內容 →
  `TFT.profile: "ST7789_slow"`；JSON 內唔使改 id（根本冇 id 欄位）。
- **出廠預置（project seed）**：`ports/project/<chip>/<board>/data/tft/<ID>.json`
  會喺 build 時嵌做 FAT seed；**每次開機**缺檔就補去 `/data/tft/<ID>.json`
  （同 `/data/config/*.json` 一樣，**缺檔才寫、唔覆蓋**；刪咗檔 reboot 會補回；要永久唔 seed
  就移除 project `data/tft/` 再 build）。冇放就唔 seed。

## 1. descriptor schema v2（不變）

一個 `<ID>.json`＝一個型號；**檔名＝型號 id＝`TFT.profile`**（只准英數／底線／減號、≤23 字元）。
**冇 `id` 欄位**（有都會被忽略）；其他欄位同之前一樣：

| 欄位 | 意思 |
|---|---|
| `version` | 1／2（新寫 2） |
| `desc` | 人看的說明（≤63 B） |
| `transport` | `{kind:"spi"|"i80"|"rgb"|"dsi", lanes, dc, qspi?}` |
| `panel` | `width`／`height`／`x_offset`／`y_offset`／`rotation`（可省，預設 0）／`color_order`／`invert`／`color_format`（可省，預設 RGB565_BE）／`init_variant`／`backlight_active` |
| `madctl` | `rot`（4 個 0..255；可重複）＋`bgr_bit` |
| `colmod` | `RGB565`／`RGB888` opcode |
| `regs` | 指令表（≤16 項、名 ≤11 字元；必要 9 個：slpout/madctl/colmod/caset/raset/ramwr/inv_on/inv_off/dispon） |
| `init` | 有序 array（非空、≤64 條）；op：`cmd`／`variant`／`inv`／`delay` |
| `variants` | `"1"`..`"3"` 逐層疊加（`init_variant=N` 跑 layer 1..N）；每層 ≤16 條；key 由 "1" 連續 |
| `init_delay_ms` | 每條 `cmd`／`inv` 後預設 delay（0..5000；item `delay_ms` 可覆寫，包括 0）；`delay` op 唔加 |
| `init_repeat` | 整個 init 重複 1..8（RM67162＝3） |
| `reset` | `{high_ms, low_ms, post_ms, wait_ms}`（預設 10/50/50/100）；RST high→low→high→wait，只做一次 |
| `display` | `{xy_bytes: 1|2}` |

- caps：`init` 64、每條 data 40 B、每層 variant 16、JSON 16 KB、profile／檔名 23 字元
  （`NC_CFG_TFT_PROFILE_MAX` 24 含 NUL）。
- 數值只收整數（浮點＝error）；未知 op／mode、非字串欄位、未知 reset key、空 init 全部明示 error。
- **來源路徑**：`/data/tft/<profile>.json`；NC4 FILE 路徑以 FAT 根 `/data` 為基準 →
  `/tft/<profile>.json`（唔係 `/data/tft/...`；USB MSC／WebMaster 才用 `/data/tft/...`）。
  **cache 路徑**：`/data/cache/tft.ncst`（NC4 `/cache/tft.ncst`）。
- 來源冇 + cache 冇／解析失敗／太大（>16 KB）→ `panel <profile> 唔存在`／parse error（明示；
  唔會 fallback 任何內嵌）。
- `status display.src` 一律 `cache`。
- `TFT.profile` 寫 `<ID>` 或 `<ID>.json` 都得（firmware／`panel_use.py`／`board.py` 會 strip
  `.json`）；建議寫 `<ID>`。

## 2. 型號庫（`ports/panels/`）

9 個舊專案 controller 全部文件化（由舊 `TFT.py` 逐項對照）：

| ID | bus | 尺寸 | 備註 |
|---|---|---|---|
| ST7789 | SPI 1-line＋DC | 240×320 | 唯一已上板（Control-Panel-F）；variants 9/5/2（cumulative） |
| ST7796 | I80 8-bit | 320×480 | 未上板（舊 N16R8 config 16-bit；R2 原地 8-bit） |
| ST7735 | SPI 1-line＋DC | 240×240 | COLMOD 0x05／0x06；`init_delay_ms:10` |
| GC9A01 | SPI 1-line＋DC | 240×240 | 50 條 init；`init_delay_ms:10`；MADCTL base 0x08 |
| GC9D01 | SPI 1-line＋DC | 240×240 | 49 cmd；0x6E 32 B；`init_delay_ms:5`；尾 200＋DISPON 50 |
| ILI9341 | SPI 1-line＋DC | 240×320 | `init_delay_ms:10`＋尾 120；reset 5/20/150/200＝375 |
| NV3030B | SPI 1-line＋DC | 240×240 | `y_offset:20`；BGR＋invert；COLMOD 0x05；reset 10/10/50/200＝270 |
| RM67162 | QSPI 4-line | 240×536 | `init_repeat:3`；reset 10/300/200/200＝710；0x51 亮度 |
| SH8601 | QSPI 4-line | 536×240 | reset 10/150/200/200＝560；MADCTL 固定 0xF0；init 內 CASET/RASET |

- **只有 ST7789 已上板**；ST7796（I80）＋7 個型號庫＋QSPI 未上板。
- `ports/panels/` 係 source of truth；**唔會**入 firmware。要出廠預置就複製一份去
  `ports/project/<chip>/<board>/data/tft/<ID>.json`（目前只有 CP-F／ModeTest 預置 ST7789）。
- `ports/_panels/`、`ports/_panel_lib/` 已刪（舊設計）；舊對照 lab（`modules/lab/panel_*`）
  亦已刪（結果保留喺 status §7.786）。

## 3. 工具

- `tools/panel_check.py`：預設驗 `ports/panels/`＋所有 `ports/project/*/*/data/tft/`；
  schema v2／caps／variants／腳位禁令；`--dir` 可單獨驗；**唔再檢查 id／檔名綁定**。
- `tools/panel_use.py`（一鍵切換）：
  - `--list`：列 `ports/panels/` 型號（唔使板、唔使 pyserial）。
  - `--port <PORT> --profile <ID> [--addr 0xCID]`：讀 `ports/panels/<ID>.json` → claim FAT →
    mkdir `/data/tft` → put `/data/tft/<ID>.json` → get `/data/config/driver.json` → 改
    `TFT.profile=<ID>`（＋尺寸／rotation／color／invert／variant；保留其他 key）→ put →
    confirm → reboot →（boot 打包 `/data/cache/tft.ncst`）→ `status display` 核對
    `en=1`／`panel=<ID>`／`src=cache`／`fail=0`。
  - `--dry-run`／`--no-upload`／`--no-reboot`／`--rotation`／`--color-order`／`--invert`／
    `--variant`／`--settle`。`--no-upload` 用喺 FAT 已有檔（例如 project seed 或之前上傳）。
- `tools/panel_pack.py` 已刪（冇 build-time pack）。
- `tools/tft_seed_gen.py`：build 時把 project `data/tft/*.json` 變 seed 表（main/CMakeLists 呼叫）；
  冇 `data/tft/`＝空表。**只係 FAT seed，唔係 runtime fallback**。
- `tools/board.py`：`TFT.profile` 只當檔名；project seed `data/tft/<profile>.json` 或
  `ports/panels/<profile>.json` 有就核尺寸／rotation／variant；只喺 library＝warn「未預載」；
  兩處都冇＝warn「要確保 FAT 有檔」；唔會因為唔喺 repo 而 build fail。
- `tools/cache_admin.py`／`web_tools/webmaster/nccachedict.py`：字典新增 kind `tft`（11）、
  owner `tft`（10）、fixed 9（payload `tft.ncst`、ver 1）；`cache_admin` 有 `NCTFT` parser。
  `cache_admin.py --selftest` OK、WebMaster `test_cache_tool.py` 39 passed。
- `ports/panels/README.md`：加 cache 流程（來源→`tft.ncst`→loader；刪來源仍 boot；多 profile）。

## 4. 檔案改動

- 核心（lead）：`firmware/components/sw/tft/{tft.c,tft_cache.c,tft_cache.h,tft_panel.c,nc_tft_panel.h,CMakeLists.txt}`、
  `firmware/components/sw/tft/include/nc_tft.h`、`firmware/main/{main.c,CMakeLists.txt}`、
  `firmware/components/sys/config/include/nc_cfg_types.h`（profile 24，已做）、
  `firmware/components/sys/cache_tbl/{include/nc_cache_dict.h,include/nc_cache_tbl.h,nc_cache_dict.c,nc_cache_tbl.c}`
  （kind tft 11／owner tft 10／fixed 9／`/tft` path→dict STALE）。
- 資料（lead）：`ports/panels/*.json`（9 個，去 `id`）、`ports/project/S3/ESP32-S3-Control-Panel-F{,-ModeTest}/data/tft/ST7789.json`、
  刪 `ports/_panels/`、`ports/_panel_lib/`、`modules/lab/panel_port_lab/`、`modules/lab/panel_verify_lab/`。
- 工具：`tools/panel_check.py`、`tools/board.py`、`tools/panel_use.py`（src=cache）、
  `tools/cache_admin.py`、`web_tools/webmaster/nccachedict.py`、`ports/panels/README.md`、
  `tools/hosttest/run_all.sh` 註解。
- 測試（lead）：`tools/hosttest/panel_test/{main.c,run.sh}`、`tools/hosttest/tft_test/{main.c,run.sh,fixtures/}`。
- 文件（docs）：`docs/02_guides/driver-config.md` §2.5、`docs/03_notes/tft-display.md`、
  `docs/00_pm/tft-generic-architecture.md`、`docs/00_pm/panel-descriptor-plan.md`、`docs/README.md`、
  `AGENTS.md`、`docs/00_pm/status.md`（§7.787 簡化；§7.786 標歷史／被取代）。

## 5. 驗收

- [x] 冇 driver pack／fallback（`nc_panels_gen`／`panel_pack` 已刪）；firmware 只有 project seed
  （CP-F／ModeTest 嘅 `data/tft/ST7789.json`）嵌做 FAT seed，唔係 runtime driver；
- [x] boot `tft_cache` 掃 `/data/tft/*.json` → `/data/cache/tft.ncst`（NCTFT 多 profile）；
  `tft.c` **只讀 cache**；`src=cache`；有 cache 後刪來源仍 boot；來源改自動 rebuild；
  `TFT.profile` 可寫 `<ID>` 或 `<ID>.json`；
- [x] `TFT.profile`＝檔名；JSON 冇 `id`／唔綁定（有都忽略）；
- [x] CP-F `data/tft/ST7789.json` → `tft_seed_gen.py` → `nc_tft_seed.c` → `/data/tft/ST7789.json`
  seed（build 已見 seed table／`strings` 見 `/data/tft`；每次開機缺檔補回，寫入未上真板）；
- [x] `panel_use.py` 可 list／dry-run／上傳 FAT／改 driver.json（真機路徑未上板）；
- [x] Host `run_all` 45/45；`panel_check` PASS 11（library 9＋seed 2）；`board.py check` 0 error／2 warning；
- [x] CP-F display build 0 error、TFT 0 warning；`strings` 見 `/data/tft`、`/data/tft/%s.json`、
  `/data/tft/README.md`、seed `ST7789`；冇 `/data/panels`；
- [x] 文件同步；未上板聲明；本地 commit、未 push。

## 6. 實測結果（2026-12-17，FAT-only 首版；已被 §7 cache 流程取代）

- **Code commit**：`6235ec10`（`refactor(tft): FAT-only 驅動——firmware 唔打包、只讀 /data/tft；project seed；filename=profile`；含 T10 修正：seed CRLF normalize／length、`tft.c` path 256／過長 `.json` reject）。
  Docs commit：下一個 docs commit（本文件＋guides／notes／plans／README／AGENTS／status）。
- **Host**（WSL）：`bash tools/hosttest/run_all.sh` → **45/45**；`panel_test` **108/108**、
  `tft_test` **114/114**（新增：缺失 panel→`ESP_ERR_NOT_FOUND`、`profile="ST7789.json"` 容忍）。
- **工具**：`panel_check.py` → PASS 11（library 9＋seed 2、0 error／0 warning）；
  `board.py check ESP32-S3-Control-Panel-F` → 0 error／2 warning（同 baseline）；
  `panel_use --list` 9 型號；`--dry-run ST7789／GC9A01／ST7789.json` OK；
  `board.py check` 全部板 0 error／34 warning（同 baseline）。
- **Build**（WSL、`idf=v6.1.1`；code commit `6235ec10` tree clean；build dir 已刪再 rebuild）：
  rc=0、`fw=6235ec10`、image `0x1817d0`＝**1,578,960 B**、sha256
  `3e753e50e549dbcf525cf571559c2354fc23be1d1e3a447a377fdbacd3100b56`（同 `artifacts/ESP32-S3-Control-Panel-F.bin`）；
  246 s（full clean build dir）。TFT 相關 0 warning；全 build 18 條既有非 TFT warning
  （pixel engine 1、render 1、LVGL deprecation 16）。
- **Seed**：`tft_seed_gen.py` 由 `ports/project/S3/ESP32-S3-Control-Panel-F/data/tft/ST7789.json`
  產生 1 個 seed（**3,368 B**，CRLF→LF normalize 後）；probe `declared=3368=strlen`；
  build 生成 `nc_tft_seed.c/.h`；`strings` 見 `/data/tft`、
  `/data/tft/%s.json`、`/data/tft/README.md`、seed `ST7789`；**冇 `/data/panels`**；
  舊 `tft/panel_gen/nc_panels_gen.c` 已唔再生成／連結。
- **T10 獨立驗證（blocker → 已修）**：首版 `e9b54939` 嘅 `tft_seed_gen.py` 對 CRLF 檔用原文
  計 `_len`（3,587）但 C string 丟 `\r`（3,368）→ `seed_bytes` 越界讀／寫壞 seed；已修
  （normalize CRLF→LF＋`c_string` 保留 `\r`）並 clean rebuild；probe `declared=3368=strlen`；
  **verifier 重驗 PASS**（artifact／seed／strings／build dir／`git_dirty=false`）。
- **刪除**：`ports/_panels/`、`ports/_panel_lib/`、`tools/panel_pack.py`、
  `modules/lab/panel_port_lab/`、`modules/lab/panel_verify_lab/`（舊對照結果保留 status §7.786）。
- **未上板**：只有 ST7789 之前已上板；ST7796（I80）＋其餘 7 個＋QSPI＋project seed 每次開機缺檔補回寫入
  ＋`panel_use` 真機 upload／reboot 路徑全部**未上真板**；今輪冇 OTA。
- **限制**：ST7796 I80 8-bit（舊 config 16-bit）、ST7789/ST7796 pre-delay 10ms 未 encode、
  ST7735/GC9A01/GC9D01 reset +10ms、SH8601 BGR override、GC9D01 自訂 set_window 唔搬、
  QSPI dummy 未上板、parser 少數寬鬆位（FAT 直餵繞過 panel_check）——同 §7.786 記錄。

## 7. Cache 流程（2026-12-17 用家補正；`6dcfd938`）

- **Code commit**：`6dcfd938`（`feat(tft): TFT descriptor 走 cache 流程——boot 打包 tft.ncst；loader 只讀 cache`）；
  docs commit：下一個 docs commit（本文件＋guides／notes／cache docs／AGENTS／status §7.788）。
- **新檔**：`firmware/components/sw/tft/tft_cache.c/.h`（NCTFT ver 1；48 B header＋多 profile entry；
  count ≤32、payload ≤64 KB；CRC32）；`tft.c` loader 只讀 `/data/cache/tft.ncst`，`src` 一律 `cache`。
- **行為**：boot（`nc_tft_install` 開頭）掃 `/data/tft/*.json` merge 舊 cache；來源刪→entry 保留；
  來源改→rebuild；新來源→加入；來源壞→丟 entry（active 壞＝明示失敗）；cache 爛→由來源 rebuild；
  全冇→`panel <ID> 唔存在`；有 cache 後刪來源仍 boot，可切換去已 cache 嘅另一型號；內容冇變
  唔重寫 FAT；寫成功先 `note_file("/cache/tft.ncst")`。
- **cache 字典**：`NC_CACHE_KIND_TFT`（11）／`NC_CACHE_TBL_OWNER_TFT`（10）／fixed **9**
  （`tft.ncst`、ver 1、PREDECLARED|DERIVED）；`/tft` 路徑變→字典 TFT entry STALE；
  `status cache` 7 slots 不變（同 schedule 一樣只經字典／manifest）。
- **工具**：`cache_admin.py` kind 11／fixed 9／`NCTFT` parser（selftest **37 checks**）；
  `nccachedict.py` kind 11／fixed／NCTFT sniff；`panel_use.py` 核 `src=cache`；README 改
  cache 流程（來源→`tft.ncst`→loader；刪來源；多 profile）。
- **Host**：`tft_test` **131/131**（cache flow：來源→cache、刪來源仍 boot、切換已 cache 另一型號、
  cache 爛→rebuild、來源改→rebuild（大細 +1）、全冇→NOT_FOUND）；`panel_test` **108/108**；
  `run_all` **45/45**；`cache_test`／`cacheFile_test`／`cacheDict_test` OK（fixed 9／reload 11）；
  `cache_admin --selftest` 37 checks；WebMaster `test_cache_tool.py` **39 passed**；
  `cache_admin.validate_payload(real tft.ncst)` → payload_ok、profiles 11 個（host test cache）。
- **Build**（WSL、`idf=v6.1.1`；code commit `6dcfd938` tree clean；build dir 已刪再 rebuild）：
  rc=0、`fw=6dcfd938`、image `0x183430`＝**1,586,224 B**、sha256
  **`17faa0bfd5af85a5289f9e109210a977c8a87cc38eb28d7e1c5621612fe58f97`**；245 s；
  `git_dirty=false`；warnings **18**（既有非 TFT：px 1／render 1／LVGL 16；TFT 0）。
  `strings`：`NCTFT`、`tft.ncst`、`/data/cache/tft.ncst`、`/cache/tft.ncst`、`tft_cache`、
  `/data/tft`、`/data/tft/%s.json`；冇 `/data/panels`。比 FAT-only 首版 clean（1,578,960 B）
  +7,264 B（cache code／dict／README／多 profile 邏輯）。
- **未上板**：cache 流程（scan／merge／刪來源／切換／dict STALE→VALID／`src=cache`）、seed 寫入、
  `panel_use` 真機 upload／reboot 全部**未上真板**；只有 ST7789 之前已上板；今輪冇 OTA。
- **限制**：NCTFT 最多 32 profiles／64 KB payload；cache 唔會 LRU（同 schedule 一樣，靠 boot
  merge；來源刪咗 entry 保留）；`/data/tft/*.json` 全部會 parse（boot 時間隨檔案數升）；
  cache 內容冇變唔寫（但每次 boot 仍掃／parse 來源）；WebMaster 機器檔檢視器未支援 NCTFT
  （字典頁／verify／cache_admin 支援）。

## 8. 真機 USB 驗證（2026-12-17；CP-F cid 0xEAB4；`6dcfd938`；§7.789）

- **板／環境**：ESP32-S3 Control-Panel-F、cid **0xEAB4（60084）**、Windows **COM11**
  （USB-Serial-JTAG）；**工具鏈／bootloader `ESP-IDF v6.1.1`**；app `status sys.idf=6dcfd938`
  （build env `GIT_DIR`／`GIT_WORK_TREE` 污染 → `IDF_VER`＝project hash；非功能；follow-up
  clean env rebuild 會返 v6.1.1；boot log 見 `ESP-IDF v6.1.1 2nd stage bootloader`）。OTA 前：
  fw `c514c87f-dirty`／app `93886330`／
  display `src=embed`、panel ST7789、en=1（舊 firmware）。
- **OTA**：`python tools/ota.py --port COM11 --addr 0xEAB4 artifacts/ESP32-S3-Control-Panel-F.bin`
  → `WRITE ok（26.4 s，58.6 KB/s）`、`END ok`、`APPLY`；之後 **fw `6dcfd938`／app `d6b78d05`**
  （首次 post-OTA 查詢見過 `rst=3`，未存檔；final `board_sys_final.txt` 係 `rst=11`）。
  `status display` → `en=1, panel=ST7789, src=cache, w=320, h=240, rot=90,
  madctl=96, fmt=1, fail=0`；ui `spec=1, page=control_panel`。**src 由舊 embed → cache**。
  （`board_display_after.txt` 係 partial capture；欄位已見；完整 final JSON 見
  `board_display_final.txt`。）
- **FAT（OTA factory reset 之後首次 boot）**：
  - `/data/tft/ST7789.json` 3368 B（project seed 補回）；
  - `/data/cache/tft.ncst` **3452 B** → `cache_admin` `nctft／tft`、count=1、ST7789、
    magic／ver／header／payload CRC／entry CRC 全部 OK；
  - `/data/cache/keys.ncst` 788 B → `count=9 fixed=9`；**`tft/0 state=valid owner=tft
    flags=predeclared|derived ver=1 payload=tft.ncst size=3452 source_fp=0xaa6ac9c5 gen=2`**；
  - `/data/cache/manifest.ncst` 1277 B、20 SET、含 `/cache/tft.ncst`；
  - `driver.json` TFT `profile=ST7789`、rotation 90、RGB、invert 0。
- **真機工具 bug（已修 `00c7f3bf`，host tool only）**：`panel_use.py` claim FAT 在
  `storage.mode=app` 時回 `FAIL file_mode=1 mode=app (switch failed)`（寫入其實唔需要 claim）→
  工具當錯。修：`_claim_fat()` 見 `mode=app` 當已接管、照繼續；`--no-reboot`／cleanup 不變。
- **真機 `panel_use`＋cache-only**：
  - `--profile ST7789_c`（ST7789 嘅 copy；ST7789_c 冇 project seed）→ **PASS**：
    `en=1, panel=ST7789_c, src=cache, fail=0`（23.6 s）；cache **6856 B／count=2**
    （ST7789＋ST7789_c）；keys `tft/0 valid size=6856 gen=3`。
  - **刪 `/data/tft/ST7789_c.json`**（get → 0 B；冇 seed、唔會補回）→ reboot → **照 boot**：
    `en=1, panel=ST7789_c, src=cache, fail=0`；來源仍 absent；cache 仍 6856 B／count=2。
    → loader 真係只讀 cache（唔係靠來源檔）。（`board_display_cache_only.txt` 係 partial
    capture；欄位已見；完整 final JSON 見 `board_display_final.txt`。）
  - `--profile ST7789` 還原 → **PASS**（23.7 s）；final `en=1, panel=ST7789, src=cache,
    fail=0`；driver `profile=ST7789`；cache 6856 B（ST7789＋ST7789_c）。
  - 開機 log：`tft_cache: cache hit：/data/cache/tft.ncst（2 profiles，6856 B；active=ST7789）`；
    `tft: panel ST7789 來自 cache /data/cache/tft.ncst（3368 B）`。
- **未上板**：ST7796（I80）＋其餘 7 個型號＋QSPI 仍**未上真板**；跨硬件換屏未驗；
  `--no-upload`／`--no-reboot` 真機路徑未單獨跑。ST7789 嘅 cache flow／seed／`panel_use`
  真機路徑今次已驗；artifact 仍然 `fw=6dcfd938`／1,586,224 B／sha `17faa0bf…2fe58f97`／
  `git_dirty=false`（`00c7f3bf` 只改 host tool，唔使 rebuild）。**T15 verifier 證據審核 PASS**。
  詳見 status §7.789。
