# T6 最終獨立驗證報告（TFT 驅動統一，2026-12-17）

> 角色：verifier（獨立於 T1–T3 實作）。
> 範圍：host／gates、CP-F display build、9 個 panel descriptor 對獨立期望表、
> 9 個 controller 的舊碼差異、QSPI dummy 改動、`tft.c`／`tft_panel.c`／`nc_spi_bus.c`
> code review、RAMS。
>
> **結論：PASS（0 FAIL）。** 14 項已知／已確認差異（PASS*，見 §3）全部有解釋；
> 另列 3 組非阻塞 parser 邊界觀察（§5），建議後續收緊（唔影響今次 DoD）。
> 限制：verifier session 的 WSL 被環境擋（`Wsl/E_ACCESSDENIED`，唔再試 escalation）；
> WSL host tests／build 由 lead 執行，verifier 獨立核對 artifact／log，並用 Windows
> MSVC（本機有）重跑 `panel_test`／`tft_test`（只改測試副本的 GNU 擴充，production code
> 零改動）。本報告會分清「lead 提供」同「verifier 獨立重跑」。

## 1. 驗收閘門（DoD）結果

| # | 項目 | 結果 | 證據（誰跑） |
|---|---|---|---|
| 1 | WSL `bash tools/hosttest/run_all.sh` → 45/45 | **PASS**（lead） | lead 回報 45/45；T1 收緊後 `panel_test` **109/109**、`tft_test` 111/111 |
| 2 | `python3 tools/panel_check.py` → 9（embedded 2＋library 7） | **PASS**（verifier 獨立） | `PASS — 9 panel(s)（embedded 2、library 7）、0 error(s)、0 warning(s)`；另 `--dir tools/hosttest/tft_test/fixtures` PASS 1 |
| 3 | `python3 tools/board.py check ESP32-S3-Control-Panel-F` | **PASS**（verifier 獨立） | `0 個錯誤、2 個警告`（兩個都係 `ports/project/S3/.../sdkconfig.defaults` project 層 build 設定提示；同 baseline 一樣） |
| 4 | `python3 tools/panel_use.py --list`／`--dry-run` | **PASS**（verifier 獨立） | `--list` 9 型號（embedded 2／library 7）；`--dry-run` ST7789（embedded＋`--no-upload`＋overrides）同 RM67162（library）rc=0、冇開 serial、計劃正確 |
| 5 | CP-F display build（WSL、`idf=v6.1.1`） | **PASS**（lead 跑；verifier 核對） | rc=0；457 s；image **1,577,936 B**（`0x1813d0`）；sha256 `5299e167…8bafa`；TFT／`nc_spi_bus`／`nc_cfg` 相關 warning **0**；全 build 18 條 warning 全部係既有非 TFT（見 §2） |
| 6 | 9 個 descriptor 對舊 `TFT.py` 獨立期望表 | **PASS**（verifier 獨立） | `check_descriptors.py`：9 controllers、**218 checks、0 FAIL、14 PASS\***（見 §3）；報告 `t6_descriptor_report.json` |
| 7 | 未上板聲明 | **PASS** | docs 已寫明：9 個 controller 只有 ST7789 上板；ST7796 I80 未上板；7 個型號庫＋QSPI 未上板（見 §6） |
| 8 | `sizeof(nc_panel_t)`／RAMS | **PASS** | 舊 2932 B → 新 **6160 B**（+3228 B≈+3.15 KB；plan 寫約 +3 KB）；`s_r.panel` 靜態、唔上 stack（見 §5.1） |
| 9 | 文件同步（T4） | **PENDING**（T4 仍 in_progress） | `docs/02_guides/driver-config.md`、`docs/03_notes/tft-display.md`、`ports/_panels/README.md`、plan 已寫明 schema v2／未上板／已知差異；plan checkbox 已勾；**`docs/00_pm/status.md` §7.786 仍未见**，交 T4／lead 收尾 |

> 額外獨立 gate（verifier 喺 Windows Python 跑，對應 `run_all.sh` 前置）：
> `gen_state_keys.py --check` PASS、`preset_check.py --quiet` PASS、
> `preset_check.py --check-status --quiet` PASS、`state_budget.py --check` PASS、
> `sync_preset_pairs.py --check` PASS（Windows console cp950 直接跑會因 `↔` 印唔到而
> traceback；`PYTHONUTF8=1` 或 run_all 的 `/dev/null` 重定向下 rc=0）、
> `ui_spec.py check` PASS、`ui_spec.py check-baseline` PASS。

## 2. Build／warning 證據

- **WSL build（lead session）**：指令 `make.py build ESP32-S3-Control-Panel-F
  --project ESP32-S3-Control-Panel-F`（worktree + `GIT_DIR`/`GIT_WORK_TREE`）；
  `idf=v6.1.1 (WSL)`、`PROJECT_VER=0ab0f723-dirty`、clean build dir、457 s。
- **獨立核對**（verifier）：`artifacts/ESP32-S3-Control-Panel-F.bin` 存在、
  size **1,577,936 B**、SHA-256 同 lead 提供一致；log
  `artifacts/logs/ESP32-S3-Control-Panel-F_2026_12_17_10_14_45.log` 內
  `esp_net_core.bin binary size 0x1813d0 bytes`；log 時間 10:14:45→10:22:22＝457 s。
- **Warning**：log 共 **18** 條 `warning:`：
  - `nc_px_engine_program.c` unused function ×1；
  - `nc_render_task.c` static declared never defined ×1；
  - `nc_ui_spec.c` LVGL deprecated ×16；
  - **TFT／`nc_spi_bus`／`nc_cfg` 相關：0 條**。
  - baseline clean build 未取得（T5 開工時 T1 已改 code）；但 18 條全部唔喺改動檔案。
- ⚠ dirty build：T1–T3 未 commit；commit 後 lead 會再 build 一次攞 clean fw/sha。
- ⚠ log 頂部有 `fatal: /usr/lib/git-core/git-submodule cannot be used without a
  working tree.`（worktree 的 `GIT_DIR`/`GIT_WORK_TREE` 環境）；唔阻 build，
  `PROJECT_VER` 由 make.py 明確傳入。
- verifier session 的 WSL／Windows build 失敗記錄保留喺 README §5.2（環境限制，
  唔係 code 問題）。

## 3. 9 個 descriptor 對獨立期望表（`check_descriptors.py`）

**218 checks、0 FAIL、14 PASS\*、204 PASS。** PASS* 全部係已確認差異（lead 2026-12-17 決定／
docs 已寫明），唔係漏 command 或錯數值。

> **數字口徑（以最新重跑為準）**：`checks=218`、`FAIL=0`、`PASS*=14`、`PASS=204`。
> lead 早前 copy 嘅 `artifacts/panel_verify_report_lead.json` 係舊版 **15 PASS\***：
> 當時 ST7789 `init.v1` 未細分、被當成 PASS*；v1 實際 delta=+0、命令流／delay／
> final register 全部一致，最新版改判 PASS（ST7789 PASS* 6→5），所以總數 15→14。
> **docs 請用 14。**

| ID | 結果 | checks | PASS* | 關鍵證據 |
|---|---|---:|---:|---|
| ST7789 | PASS* | 30 | 5 | v0=5、v1=14 條命令完全一致；layers 9/5/2；v2 raw=19 vs 舊 effective=15（+4 條被覆寫的 B7/C0/C2/C3；final register 值、總 delay、舊 (cmd,data) 全集全部一致）；v3 21 vs 17（+4）；rotation 90（舊 config 0）；pre-delay 10ms；reset 210 vs 200 |
| ST7796 | PASS* | 22 | 5 | raw=19（含 `inv`）；移除 inv 後 **18 條同舊一模一樣**（cmd/data/delay）；I80 lanes=8（舊 config 16-pin）；reset 210 vs 舊 I80 120；pre-delay 10ms；320×480（舊 config；class 預設 480×320） |
| ST7735 | PASS* | 23 | 1 | 15 條完全一致；每條 10ms；COLMOD 05/06；MADCTL 00/60/C0/A0；reset 210 vs 200 |
| GC9A01 | PASS* | 23 | 1 | 50 條完全一致；每條 10ms；尾段 teon→inv→dispon→slpout；MADCTL 08/68/C8/A8；reset 210 vs 200 |
| GC9D01 | PASS* | 23 | 1 | 49 條完全一致；0x6E 32 B；最後 list cmd 0x11 delay 205（5+200）；dispon 50；冇 INV；reset 210 vs 200 |
| ILI9341 | **PASS** | 24 | 0 | 21 條完全一致；每條 10ms、最後 0x29 total 130（10+120）；reset {5,20,150,200}=375＝舊 200+175；MADCTL 48/28/88/E8 |
| NV3030B | **PASS** | 25 | 0 | 34 條完全一致；reset {10,10,50,200}=270＝舊 200+70；y_offset=20；BGR＋invert 預設（MADCTL 08…、INV 0x21）；COLMOD 05；0x35 data 00 |
| RM67162 | **PASS** | 24 | 0 | 6 條 × repeat 3 完全一致；reset {10,300,200,200}=710＝舊 200+510；每輪 0x11 120／0x29 20；0x51 00→D0；冇 set_window；QSPI 4-line |
| SH8601 | PASS* | 24 | 1 | 7 條完全一致；reset {10,150,200,200}=560＝舊 200+360；MADCTL 固定 F0；init 內 CASET/RASET；冇 set_window；QSPI 4-line；descriptor `bgr_bit=0x08` 但 `0xF0|0x08=0xF0`，有效值不變（PASS*） |

- reset 對照**用總時間**：舊 base（SPI/QSPI 200ms；I80 120ms）＋舊 init 內 class reset
  （ILI9341 175／NV3030B 70／RM67162 510／SH8601 360）＝ 375／270／710／560ms；
  最終 descriptor 用 `wait_ms=200` 令總時間完全一致。冇 class reset 的面板預設 210ms
  （比舊 200 多 initial high 10ms，PASS*）。
- 命令流／delay 對照係用 descriptor 實際展開（`init_delay_ms`、item `delay_ms`、
  `delay` op、cumulative variants、`init_repeat`）同舊 AST 抽出的
  `commands[].delay_after_ms` 逐條比；MADCTL／COLMOD／INV 用 descriptor 的
  rotation／color_order／invert／color_format 重算後比。
- 對照器：`modules/lab/panel_verify_lab/check_descriptors.py`；完整報告：
  `modules/lab/panel_verify_lab/t6_descriptor_report.json`。

## 4. 獨立 host test 重跑（verifier）

verifier session 的 WSL 被拒、Windows gcc（`C:\ASR_Tools`）缺 `cc1`，所以改用本機
MSVC（VS BuildTools 18，`cl /std:c11 /W4 /WX`）喺 `artifacts/t6_hosttest/` 重跑：

- `panel_test`：**109/109 PASS**（T1 收緊後；復核前版本 102/102 亦已過）。測試副本只做兩個為 MSVC 的等價改動：把 2 個 GNU
  statement expression `({...})` 改成 helper function；generated `nc_panels_gen.c`
  的 `static const unsigned` 改 `enum`（MSVC C 唔接受 const 做 static initializer）。
  **`tft_panel.c`、`panel_test/main.c` 邏輯、descriptor 本身零改動。**
- `tft_test`：**111/111 PASS**（T1 收緊後重跑；同之前一樣）。production `tft.c`／`tft_panel.c`／`tft_ctrl_gpio.c`／
  `tft_test/main.c`／stubs 全部原樣；只改 generated `nc_panels_gen.c` 的 const 長度。
- 兩者 `-W4 /WX` 零 warning 編譯通過；結果同 lead 的 WSL 數字（109/109、111/111）一致。
- 其餘 43 支 host tests 由 lead WSL run_all 跑 45/45；verifier 冇獨立重跑全部（環境限制）。

## 5. Code review：silent fallback／截斷／RAMS

### 5.1 已確認冇問題（T1／T2／T3 改動）

- **QSPI 無參數 dummy**（`nc_spi_bus.c` `dev_cmd_locked()`）：
  - 改動只影響 `dev->qspi` 且 `nparams==0`：送 cmd＋addr＋1 byte `0x00`；`nparams>0`
    完全唔變；非 QSPI 唔變；QSPI frame（0x32）唔變。
  - 同舊 `SpiBusAdapter`：`write_cmd` / `write_cmd_data(cmd, None)` 都係
    `payload = data if data else b'\x00'`；一致。
  - QSPI 只係 TFT backend 用（grep `nc_spi_dev_cmd`／`nc_spi_dev_frame` 只有
    `tft_bus_spi.c`）；冇其他 QSPI 裝置受影響。
  - `dummy` 係 `static const uint8_t`（internal rodata，唔係 PSRAM）；
    `tx_raw()` 用 `spi_device_polling_transmit` 同步送完；lifetime／DMA 安全。
  - **結論：冇發現 side effect**；QSPI 本身仍未上板（舊碼一致，唔可以宣稱真機驗過）。
- **C parser 錯誤路徑**：`cJSON_Delete(root)` 在每個 error path 都有做（包括
  `parse_cmd_item`／`parse_data`／`reset_field` 失敗時的 caller）；FAT buffer 在所有
  path 都有 `free`／`fclose`；`nc_tft_install`／`uninstall` 的 ctrl 分配對稱。
  ⚠ 例外：T1 第一版收緊時 `reset` 未知欄位的 error message 有 use-after-free；
  lead 已修（先 copy key 再 delete），probe 確認訊息 `reset 未知欄位 bogus`（見 §5.2）。
- **FAT JSON 16KB 上限**：`fread` 讀 `NC_PANEL_JSON_MAX+1`；`n > max` 明示 log＋
  拒絕＋fallback 內嵌；`id` 唔配／壞檔／太大都有 log；只喺 FAT 而失敗會明示
  `panel ... 唔存在`（唔黑箱）。
- **caps 唔截斷**：init >64、data >40、variant 每層 >16、JSON >16KB、id／profile
  過長全部明示 error；`init_variant` >層數／>3、`x_offset`／`y_offset`／
  `backlight_active`／`display.xy_bytes` 非法值明示 error（T1 後期補；測試覆蓋）。
- **transport ↔ backend 交叉核對**：kind／lanes／dc 唔配 → `ESP_ERR_INVALID_ARG`；
  WINDOW_CMD／FRAMEBUF caps 檢查；唔會靜默用錯協議。
- **init／delay／repeat／variants**：`init_delay_ms`（item `delay_ms` 包括 0 覆寫）、
  `delay` op 唔加預設、cumulative variants、`init_repeat`、reset 一次（唔跟 repeat）
  ——同 tests 同舊碼對照一致。
- **RAMS**：`sizeof(nc_panel_t)` 2932→6160 B（+3228 B）；`s_r.panel` 係 static
  `renderer_state_t` 成員，`load_panel()` 直接寫入，冇 stack copy；FAT buffer
  16KB+1 係 heap、用完即 free；只 display build（`NC_DISPLAY=ON`）編 TFT。

### 5.2 T1 收緊後重驗（verifier 復核）

> T6 第一次報告指出嘅 parser 寬鬆，lead 已喺 T1 收緊（未 commit）；verifier 用
> `nc_panel_parse()` probe 重跑同一批 cases（`artifacts/t6_hosttest/parser_probe/`）。
> `panel_test` 由 102→**109/109**、`tft_test` 111/111 全部過。

**已修（probe 重驗：全部明示 error／正確 default）**

| 之前寬鬆 case | 之前 | 收緊後（probe） |
|---|---|---|
| `width: 240.9` | 接受→240 | 拒絕 `panel.width/height 無效` |
| `rotation: 90.5` | 接受→90 | 拒絕 `panel.rotation 要 0/90/180/270` |
| `delay_ms: 5.9` | 接受→5 | 拒絕 `delay_ms 無效` |
| `data: [1.5]` | 接受→1 | 拒絕 `data 元素要係 0..255` |
| `init_variant: 1.9`（有 variants） | 接受→1 | 拒絕 `panel.init_variant 無效（0..3）` |
| `regs.slpout: 17.9` | 接受→17 | 拒絕 `regs 項無效` |
| `color_order: 1` | 接受→RGB | 拒絕 `panel.color_order 要係字串 RGB/BGR` |
| `color_format: 1` | 接受→RGB565_LE | 拒絕 `panel.color_format 要係字串` |
| `op: 123` | 當 cmd | 拒絕 `op 要係字串` |
| `mode: 1` | 忽略 mode | 拒絕 `mode 要係字串 madctl/colmod` |
| `qspi.cmd_opcode: "bad"` | 接受→0x02 | 拒絕 `qspi.cmd_opcode 無效` |
| `variants: []` | 忽略 | 拒絕 `variants 要係物件` |
| `reset: {high_ms:1, bogus:2}` | 忽略 | 拒絕 `reset 未知欄位 bogus` |
| `init: []` | 接受 | 拒絕 `init 要係非空 array` |
| 省 `color_format` | RGB565_LE | 接受，`color_format=RGB565_BE`（fmt=1） |
| 省 `rotation` | error | 接受，`rotation=0` |
| 省 `color_order`／`invert`／`backlight_active` | 已正確 default | 0／false／1，不變 |

**發現與修正（UAF，已修、probe 重驗）**

- `reset` 未知欄位嘅 error message 曾有 **use-after-free**：第一版收緊係
  `cJSON_Delete(root)` 之後再 `ERR("reset 未知欄位 %s", rk->string ? ...)`，
  `rk->string` 指向已 free 的 cJSON 字串；probe 當時印 `reset 未知欄位 (?)`。
  lead 已改為先 `char bad[24]` `snprintf` 抄 key、再 `cJSON_Delete(root)`、
  再 `ERR("reset 未知欄位 %s", bad)`。verifier 重建 probe 後實測：
  **`ok=0 err=[reset 未知欄位 bogus]`**（rc=1），訊息正確；其餘 cases 無 regression。
  已 grep 全檔，其他 `ERR(...%s...)` 只有 literal `key`，冇同類 pattern。
- 其餘收緊改動未見 regression：`panel_test` 109/109、`tft_test` 111/111、
  `check_descriptors.py` 0 FAIL、`panel_check` PASS 9、`board.py` 0 error／2 warning。

**保留 follow-up（lead 明示今次唔擴大；probe 確認仍然 accepted）**

- `version: 1` + `init_delay_ms`／`init_repeat`／`reset` → C parser 接受
  （`panel_check` 會 error；docs 寫 v2 欄位只准 version 2）。
- `transport: {kind:"i80", lanes:4, dc:false}` → parser 接受（`panel_check` 擋；
  renderer install 會同 backend 對唔配而失敗）。
- `display` 非物件（例如 `[]`）→ 忽略；`op:"variant"` 額外 `data`、`op:"inv"` 額外
  `cmd`／`data` → 忽略；`panel`／`transport` 多餘未知 key → 忽略。
- `transport.dc` 缺省 → C default false；SPI 1-line descriptor 漏寫會 parser 接受但
  install 時同 backend `has_dc=true` 唔配（明示 error）。
- `desc` >63 字元 → 截 63（`ports/_panels/README.md` 已寫「太長會截短」）。
- 全部唔影響 repo 內 9 份 descriptor／今次 DoD。

## 6. 未上板聲明（docs 已對）

- 9 個 controller：**只有 ST7789 已上板**（Control-Panel-F；2026-12-05 起）；其餘
  ST7796（I80）＋7 個型號庫全部未上板；QSPI（RM67162／SH8601）未上板。
- 已核對 docs：
  - `docs/03_notes/tft-display.md` §7.1／§8：7 個型號庫、ST7796、QSPI 未上板；
    GC9D01 rotation 180/270、NV3030B rotation 90/270 offset 未驗；舊碼差異 PASS* 列表。
  - `docs/02_guides/driver-config.md` §2.5：型號庫表、reset 總時間（375/270/710/560）、
    上板狀態、panel_use 用法。
  - `ports/_panels/README.md`：schema v2、QSPI dummy、ST7796 I80 8-bit 等。
  - `docs/00_pm/tft-driver-unification.md`：設計契約；T6 復核時 checkbox 已勾，
    但 `docs/00_pm/status.md` §7.786 仍未見（T4／lead 收尾）。
- **唔可以宣稱**：7 個型號庫、ST7796 I80、QSPI 已真機驗；ST7789 新 schema v2 行為
  亦只係 host／舊碼對照，未另做新一輪上板目視（docs 已寫明）。

## 7. 結論

- **T6：PASS（0 FAIL）。** DoD 1–8 有證據；DoD 9（docs）等 T4／lead 收尾。
- **T6 復核（T1 收緊後）**：`panel_test` 109/109、`tft_test` 111/111（verifier MSVC
  重跑；lead WSL 亦 109/111）；`check_descriptors.py` 仍然 0 FAIL／14 PASS*；
  `panel_check` PASS 9；`board.py` 0 error／2 warning。之前 3 組 parser 寬鬆已修；
  過程中發現 1 個 error-message UAF（`reset` 未知欄位），lead 已修，probe 確認
  訊息出返 `bogus`；保留 follow-up 見 §5.2。
- 14 項 PASS* 全部係已確認差異：ST7789 rotation 90／cumulative +4／pre-delay 10ms／
  reset 210；ST7796 inv＋I80 8-bit＋reset 210＋pre-delay＋class default；ST7735／
  GC9A01／GC9D01 reset 210；SH8601 bgr_bit 無效值；QSPI kind=spi lanes=4。
- 待 follow-up（非阻塞）：§5.2 保留 follow-up（version1+v2 欄位、I80 lanes-dc、
  unknown keys 等）；commit 後 clean
  build 攞 clean fw/sha；T4 完成 status §7.786；QSPI／7 型號／ST7796 上板驗證。
