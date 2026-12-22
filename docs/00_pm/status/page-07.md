# status · 第 07 頁 / 共 10 頁（§7.601–§7.700）

> **分頁**：[← 上一頁](page-06.md) · [索引](../status.md) · [下一頁 →](page-08.md)
> **日期**：2026-12-06 – 2026-12-07　｜　**節數**：101　｜　每頁 100 個 §；原封由 `status.md` 切出。

---
<a id="7-601"></a>

### 7.601 2026-12-06（items binding／list widget：launcher 由 page meta 自動生成；真機模擬輸入驗證）

**背景**：launcher 之前係硬寫 8 張卡，加頁要改 JSON；`items` binding 一直未做。今輪做
items provider＋list widget，令頁面清單由資料生成，並加 dev 輸入模擬 action 做自動化驗證。

**實作**
- **page packer**：`tools/ui_page_pack.py` 除 page JSON 表外，生成 `nc_ui_page_meta_t`
  （id/title/desc/icon/accent/order）＋`nc_ui_pages_meta()`。
- **items providers**（`nc_ui_data`）：`nc_ui_items_known/count/get`；`ui.pages`（排除 launcher，
  按 meta.order 排序）／`pixel.modes`（示範 5 個模式）。
- **list widget**（`nc_ui_spec`）：`{type:"list",id,x,y,w,row_h,items,on_press}`；每列 icon＋title＋
  chevron、自動加入 nav；on_press 每列自動用 `item.id` 做 arg（page.enter 唔使寫 arg）。
  修正 `load_nav()` 唔可以清零 `s_nnav`（list build 期間已加 row）。
- **頁面**：launcher 改成 `ui.pages` list（加頁自動出現）；pixel_controller 改成 `pixel.modes` list。
- **validator/preview**：list 檢查（items 要喺 bindings.json 且 type=items；page.enter 無 arg 合法）；
  preview 畫 list（用 page meta／mode 名）。
- **dev 輸入模擬**：新 action `ui.rotate`（arg=±N）、`ui.confirm`、`ui.back`——/ui/action 檔即可
  全自動驗證 focus／list 導覽。status 加 `ui.nav`。

**真機驗證（Control-Panel-F、fw `1ed2484`／app `26eb8b90`）**
- boot：launcher `nav=8`、widgets=1、errors=0（list 由 8 頁生成）。
- dev action `ui.confirm`（focus row0 = pixel_controller）→ page=pixel_controller、nav=6（5 modes＋back）、
  history=1、errors=0。
- `ui.back` → launcher、nav=8、history=0；`ui.rotate 2`＋`ui.confirm` → pixel_lab_pca（nav=1）、errors=0。
- ui_spec 9 頁 0 error；baseline 15 檔 OK；清 /ui/action。

**未做**：list 動態更新（items provider 目前開機靜態；FAT page 新增 meta 要 rebuild）；
overlay、async DMA。

<a id="7-602"></a>

### 7.602 2026-12-06（OSD overlay 圖層：pipeline overlay stage＋雙緩衝 bar；真機開關驗）

**背景**：之前 overlay stage 只係 host test 有，未接真 UI。今輪做 OSD 圖層：UI 側畫一條
狀態 bar，output 時由 pipeline overlay stage 合成，demonstrate「第二 layer 經效果器鏈」。
順手修 dev action watcher 一個會 skip 重複 action 嘅 bug。

**實作**
- **stage 鏈**：`build_stage_chain()` 兩條 path 都喺鏈尾 append `overlay` stage（alpha 0 = no-op），
  `pipe.stages` 會顯示 `...,overlay`；stage pool +1 位（8 config + overlay）。
- **overlay stage 優化**：先計 tile∩layer 交集，只掃交集像素；完全唔重疊 → 回 true no-op。
  `src=NULL`／alpha=0 亦係 no-op（唔再當錯誤）。
- **OSD 雙緩衝**（display_task）：2×320×18 RGB565 internal（≈11.5 KB）；每秒畫
  free-heap／brightness／fps 三條 bar → 寫非 active buffer → swap → 更新 stage params；
  UI 每秒 `lv_obj_invalidate()` 令靜態頁都重新 flush，OSD 先會真上屏。
- **API/action**：`nc_display_osd_toggle/enabled/updates`；action `osd.toggle`；
  `status display.osd/osd_n`；toggle ON/OFF 都 invalidate 一次（舊 bar 即走）。
- **bug fix（dev action watcher）**：之前用內容字串去重，同一個 action 連續觸發（例：
  兩次 `osd.toggle`）會被 skip；改成只靠 mtime／size。
- **host test**：disp_pipeline 加 3 項（唔重疊 no-op／關閉 no-op／tile offset 交集）→ 56/56。

**真機驗證（Control-Panel-F、fw `681858a`／app `eac06ded`）**
- boot：`osd=0 osd_n=0`、`stages=fmt,brightness,overlay`、errors=0、draws 12。
- `osd.toggle` → `osd=1 osd_n=5`、draws 60、fps 11、stage_us 2364／out_us 4155、errors=0。
- 再 `osd.toggle` → `osd=0 osd_n=7`、draws 96、errors=0（舊 bar 已清）。
- 清 /ui/action；drops=0。

**未做**：OSD 文字（要 LVGL canvas 或 bitmap font；今次係 bars）、config 開關（目前 dev action）、
async DMA。

<a id="7-603"></a>

### 7.603 2026-12-06（Light／Dark 內嵌雙主題＋UI 切換＋NVS 記憶；真機驗）

**背景**：theme 熱載入已做，但內嵌只有 light 一份；用家起身想直接試風格要上傳 FAT。
今輪內嵌 dark 主題＋UI 按鈕切換＋NVS 記住選擇。

**實作**
- CMake 內嵌 `theme_dark.json`（`_binary_ui_theme_dark_json_*`）；FAT `/ui/theme.json` 仍最優先。
- `nc_ui_spec`：`s_theme_dark` 偏好＋NVS state（`disp.theme`，ns display/key theme）；
  `nc_ui_theme_toggle()`／`nc_ui_theme_set("light"/"dark")` → 載入對應內嵌 theme＋
  `reload_theme_and_page()`（theme＋page rebuild）；toggle/set 寫 NVS＋commit。
  FAT theme 存在時 toggle 只會 rebuild FAT 主題（文件已註明）。
- `status display.ui.theme_mode`；action `theme.toggle`／`theme.set`；設定頁加「切換主題」button＋nav。
- validator／actions／baseline 更新。

**真機驗證（Control-Panel-F、fw `e9b47ac`／app `6fae200d`）**
- boot：theme=traework、theme_mode=light、errors=0、draws 12。
- `theme.toggle`：theme=traework-dark、mode=dark、draws 24、errors=0（即時換風格）。
- reboot：仍 theme=traework-dark／dark（NVS 記住）。
- `theme.set light`：回 traework／light、errors=0。
- `page.enter settings`：nav=3（wifi_sw／切換主題／返回）、widgets=9、errors=0。
- ui_spec 9 頁 0 error；baseline 15 檔；清 /ui/action。

**未做**：第三方 theme 驗證器只驗 `theme.json`（theme_dark 只入 baseline）；自訂 theme 多過兩份；
OSD 文字、async DMA。

<a id="7-604"></a>

### 7.604 2026-12-06（OSD 文字狀態列＋OSD 偏好 NVS；真機驗）

**背景**：§7.602 嘅 OSD 只有三條 bar，冇文字；開關亦只靠 dev action，reboot 會消失。
今輪加 LVGL top-layer 文字狀態列＋NVS 記住開關。

**實作**
- **top layer 狀態列**：`lv_layer_top()` 上建 320×18 深色 bar＋label，內容
  `OSD heap 81K bright 100% fps 11`（zh 字型 ascii；頁面 rebuild／熱載入都唔受影響）。
  每秒同 pipeline overlay bars 一齊更新；`display_stop` 刪物件。
- `nc_ui_spec` 暴露 `nc_ui_font_zh()`（C 側要用 zh 字型時唔再偷 s_font_zh）。
- **OSD 偏好 NVS**：`nc_display_settings_init` 登記 state `disp.osd`（display/osd）；
  toggle 寫入＋commit；開機讀回，UI 起好後自動 `osd_toggle()` 恢復。
- `status display.osd_text`（top layer 可見狀態）；`osd_n` 繼續數 redraw。
- LVGL 9 棄用 API 順手改：`lv_obj_set_hidden()`／`lv_obj_is_hidden()`（原本 add/remove/has flag 有 warning）。

**真機驗證（Control-Panel-F、fw `21e6772`／app `105dcdb5`）**
- boot：osd=0 osd_text=0、draws 12、errors=0。
- `osd.toggle` → osd=1 osd_text=1 osd_n=5、draws 60、errors=0（見到文字＋三條 bar）。
- reboot → osd=1 osd_text=1 osd_n=7、draws 84（NVS 自動恢復）。
- 再 `osd.toggle` → osd=0 osd_text=0、draws 132、errors=0（文字／bar 都清）。
- 清 /ui/action；pages errors=0、drops=0。

**未做**：OSD 內容可配置（位置／欄位）、config 開關、async DMA。

<a id="7-605"></a>

### 7.605 2026-12-06（設計驅動 OSD：`osd.json` 熱載入＋theme token 解析；真機驗）

**背景**：OSD 幾何／欄位／顏色之前硬寫喺 C；用家要「之後思考怎樣組合配置」，所以把 OSD
變成設計資料：`ui_design/osd.json`（內嵌）＋FAT `/data/ui/osd.json` 熱載入。

**實作**
- `ui_design/osd.json`：`align(top/bottom)`、`x/y/w/h`、`bg/fg`（theme token 或 0xRRGGBB）、
  `prefix`、`fields`（heap/bright/fps ≤3）、`bars`、`bar_colors`。
- `nc_ui_spec`：`load_osd_config()`（FAT 優先、內嵌 fallback；無效 JSON 保留舊配置）；
  theme token → RGB565（`lv_color_to_u16`）；theme 熱載入會 re-resolve 顏色；
  tick 每秒 watch `/ui/osd.json` mtime/size；`nc_ui_osd_cfg()`＋`nc_ui_osd_gen()`。
- `display_task`：OSD 幾何／顏色／文字欄位／bars 全部由 cfg 決定；gen 變就 rebuild
  buffers／top layer／overlay rect（OSD 開住時 1 tick 內生效）；status `osd_gen/osd_h`。
- validator：`osd.json` schema（幾何、align、fields、color token）＋baseline 收錄。
- CMake 內嵌 osd.json（`_binary_ui_osd_json_*`）。

**真機驗證（Control-Panel-F、fw `a8a7d12`／app `9ccd1981`）**
- boot：osd=0、osd_gen=0、osd_h=0、errors=0。
- `osd.toggle` → osd_gen=2、h=18、osd_text=1、draws 60、errors=0。
- 上傳 `/ui/osd.json`（bottom、h=24、prefix OSD2、fields bright/fps、bar_colors danger/primary）
  → 1 秒內 osd_gen=3、h=24、osd_n 5→13、draws 144、errors=0。
- 刪檔 → osd_gen=4、h=18、osd_n 20、errors=0（回內嵌）。
- toggle off → osd=0、osd_text=0；清 /ui/action；ui_spec 9 頁 0 error。

**未做**：OSD 多行／自訂字串格式／icon；list 動態 provider；async DMA。

<a id="7-606"></a>

### 7.606 2026-12-06（list 動態 provider＋第 10 頁 ports＋滾動焦點；真機驗）

**背景**：items binding 之前只有 `ui.pages`／`pixel.modes`（build-time）；想示範「真正由 config
資料生成頁面內容」，同時測試「加頁唔使改 launcher」。今輪加 NC4 links／routes providers＋
新頁 ports＋list 滾動。

**實作**
- items providers（`nc_ui_data.c`，runtime 讀 `system.json`）：
  - `nc4.links`：name／kind（`nc_cfg_kind_name`）／index／enable／managed。
  - `nc4.routes`：in → out（最多列 3 個 out）。
- 新頁 `ui_design/pages/ports.json`（線路／路由）：兩個 list（links h48、routes h72）＋back；
  `project.json` 加 `pages/ports.json`；page meta order=8 → launcher 自動多一行（10 頁）。
- list widget：加 `scroll` bool（容器可滾動）；nav focus 時 `lv_obj_scroll_to_view()`
  （焦點喺畫面外會自動滾入）；launcher list 改 h=190／scroll=true 應付 9 行。
- preview 支援新 providers 樣本；bindings 加 item provider 宣告；baseline 16 檔→17 頁檔。
- ui_spec 10 頁 0 error。

**真機驗證（Control-Panel-F、fw `3ca82d6`／app `786ccdb1`）**
- boot：`pages=10`、launcher `nav=9`、widgets=1、errors=0（launcher 多咗 ports 一行）。
- dev `ui.rotate 8`＋`ui.confirm` → page=ports（nav=5 = links1+routes3+back、widgets=3、
  history=1、errors=0）；`ui.back` → launcher（nav=9、history=0）。
- 資料來源真：ports 頁 links 顯示 usb0（system.json 唯一 link），routes 顯示 nctx/usb0/outbound。
- 清 /ui/action；ui_spec 10 頁 0 error、run_all 37 支、board 0 error。

**未做**：list runtime 更新（config 改要 reboot）、provider 參數化（例如只列某類 link）、async DMA。

<a id="7-607"></a>

### 7.607 2026-12-06（UI rebuild 非阻塞自測＋soak 工具；實測修 task watchdog reboot）

**背景**：想驗證 UI rebuild（page／widget／binding／nav／list）冇漏、冇累積錯誤。最初用
同步 loop 連續 load_page，結果 **task watchdog reboot**（`rst=6`）——正好證明 soak 有價值。

**事故與修正**
- 同步版 `test.pages 20`（200 次 load_page）塞住 UI loop >5 s → TWDT reboot；`rst=6`、
  ram 重開。
- 改成**非阻塞狀態機**：`nc_ui_selftest_start(N)` 只排程，`nc_ui_tick` 每 tick load 一頁；
  完成後還原原本頁；累計 counters + `selftest_left`。
- action `test.pages N`（dev／soak）；status `ui.selftest_pages/fails/left`。

**工具**
- 新 `tools/ui_soak.py --port … --addr 0x9830 --cycles N`：上傳 `/ui/action`（加 timestamp
  令 size 一定變，避 FAT mtime 低解像度）→ poll status → 比對 fails/errors/drops/rst/heap，
  印 PASS/FAIL。實測 `--cycles 2` PASS（Δheap +124 B）。

**真機驗證（Control-Panel-F、fw `abd8d79`／app `adc11b74`）**
- 20 輪＝200 頁：selftest_pages 200、fails 0、errors 0、page 還原 launcher、
  heap 98,923 → 98,503 B（Δ−420）、rst 1→1（冇 reboot）。
- 50 輪＝500 頁（累計 700）：fails 0、errors 0、drops 0、heap 98,471 B、rst 不變、約 57 s。
- 期間 draw／page 切換正常；`ui.errors` 保持 0（page_reset 清 action binds 嘅修正有效）。
- ui_spec 10 頁 0 error；清 /ui/action。

**未做**：theme／font／OSD 熱載入 soak（NVS 寫入要考慮 flash 壽命）；list runtime refresh；
async DMA。

<a id="7-608"></a>

### 7.608 2026-12-06（theme／fonts 熱載入 soak：再修 TWDT＋PSRAM 零漏；真機驗）

**背景**：§7.607 soak 只覆蓋 page rebuild。今輪加 theme／font 熱載入 soak，用 PSRAM 前後
對比驗 binfont 重建有冇漏。同步版再一次撞 task watchdog（同 §7.607 同一類問題）。

**事故與修正**
- 同步 `test.fonts 30`（30 次 binfont 重建＋page rebuild）塞 UI loop >5 s → **rst=6 task watchdog**。
- theme／fonts soak 全部改**非阻塞狀態機**（`nc_ui_theme_soak_start/N`、`nc_ui_font_soak_start/N`；
  tick 每拍做一次）；`test.themes/test.fonts` action 只排程；status 加
  `selftest_themes/selftest_fonts/selftest_theme_left/selftest_font_left`。
- soak 版本**唔寫 NVS**（theme toggle volatile），避免 flash 寫入壽命／磨損。

**工具**
- `tools/ui_soak.py --kind pages|themes|fonts --cycles N`：自動上傳 action、poll 對應 left counter、
  完成後比對 heap／PSRAM／errors／drops／rst；`fonts` 會印 PSRAM 前後。

**真機驗證（Control-Panel-F、fw `cd466a5`／app `0a22a47c`）**
- `test.fonts 50`：50 次、0 fail、errors=0、rst 1→1；heap 98,859→98,387（Δ−472）、
  **PSRAM 8,242,544→8,242,544（Δ0，零漏）**；約 15 s。
- `test.themes 50`：50 次、errors=0、rst 1→1；完結 theme 回 light（偶數）、heap 98,359、
  PSRAM baseline；約 9 s。
- `ui_soak.py --kind fonts -c2`／`--kind themes -c2` PASS（PSRAM Δ0／±516 B 來回）。
- 清 /ui/action；ui_spec 10 頁 0 error。

**未做**：OSD 開關 soak（NVS 寫入）、list runtime refresh、async DMA。

<a id="7-609"></a>

### 7.609 2026-12-06（輸入路徑 soak：rotate／confirm／back 逐頁進出；真機驗）

**背景**：page／theme／font soak 已覆蓋 rebuild，但未覆蓋「經輸入入頁／返回」嘅完整路徑
（launcher list nav → page.enter → history → page.back）。今輪加輸入 soak。

**實作**
- `nc_ui_input_soak_start(N)`＋tick 狀態機：每 tick 一 step，
  `home → rotate(1+cycle%9) → confirm → back`；完成後檢查返到 launcher（否則 fails++）。
- action `test.input N`；status `selftest_inputs/selftest_input_fails/selftest_input_left`。
- 非阻塞（同 §7.607／§7.608 同一原因：同步會塞 UI loop → TWDT）。
- `tools/ui_soak.py` 加 `--kind input`（poll left counter、比對 fails/errors/drops/rst/heap/PSRAM）。

**真機驗證（Control-Panel-F、fw `0a098ca`／app `b905568e`）**
- `test.input 40`（40 輪 = 160 steps）：fails=0、errors=0、drops=0、rst 1→1、
  heap 98,859→98,511（Δ−348 B）、PSRAM Δ0、約 25 s；完成後 page=launcher。
- `ui_soak.py --kind input --cycles 40` PASS。
- 清 /ui/action；ui_spec 10 頁 0 error。

**未做**：slider edit／brightness 路徑 soak（會寫 NVS，要另做 volatile）、OSD 開關 soak、
async DMA。

<a id="7-610"></a>

### 7.610 2026-12-06（OSD 開關 soak＋OFF 釋放資源＋設定頁 OSD 按鈕；真機驗）

**背景**：§7.604 OSD OFF 只係 alpha=0，buffer＋top layer 一直留住（≈23 KB heap）；亦冇
OSD 開關 soak。今輪 OFF 釋放資源，加 volatile soak，同埋令用家可以由設定頁直接開關。

**實作**
- `osd_set(on, persist)` 重構：ON 配置 buffer／top layer；**OFF 刪 top layer＋free 2×buffer**
  （再開會重新配置）；persist 控制是否寫 NVS。
- `nc_display_osd_toggle_volatile()`（soak 用，唔寫 NVS）；`nc_display_osd_soak_start(N)`：
  display loop 每輪 toggle 一次，非阻塞；status `osd_soak/osd_soak_left`。
- action `test.osd N`；`ui_soak.py --kind osd`（display 根 counters）。
- 設定頁加「OSD 顯示」button（on_press osd.toggle）；版面重排（theme 90–116、OSD 120–146、
  back 150–184）；nav=4。
- 文件／actions／baseline 更新。

**真機驗證（Control-Panel-F、fw `d05a89e`／app `ad931647`）**
- `test.osd 40`：40 次開關、fails=0、errors=0、rst 1→1、**heap 98,859→98,751（Δ−108 B）**、
  PSRAM 8,242,544（Δ0）、約 3 s；完結 OSD off。
- 對比：未釋放版本同樣 40 次後 heap Δ−24,256 B（buffer＋layer 長留）；修正後幾乎全還。
- `page.enter settings`：nav=4（wifi_sw／切換主題／OSD 顯示／返回）、widgets=10、errors=0。
- ui_spec 10 頁 0 error；清 /ui/action。

**未做**：slider/brightness edit soak（NVS 寫入）、list runtime refresh、async DMA。

<a id="7-611"></a>

### 7.611 2026-12-06（slider edit 路徑 soak：volatile 亮度＋NVS 中性；真機驗）

**背景**：輸入／page／theme／font／OSD soak 已做，但未覆蓋 slider edit（confirm 入 edit→
旋鈕改值→on_change action）呢條路徑；正常 brightness.set 會寫 NVS，soak 要避免磨 flash。

**實作**
- `nc_ui_slider_soak_start(N)`＋tick 狀態機：載入 control_panel（焦點=slider）→
  confirm 入 edit → adjust(+5) → adjust(−5) → confirm 退出；N 次後還原原本亮度＋原本頁。
- soak 期間 `nc_ui_soak_active()` 為 true，`brightness.set` 走 **volatile**（renderer only，
  唔寫 NVS）；狀態機每 tick 一 step（非阻塞，避免 TWDT）。
- status `selftest_sliders/fails/left`；action `test.slider N`；`ui_soak.py --kind slider`。
- **工具 race fix**：`ui_soak.py` 上傳 `/ui/action` 後即刻 poll 可能見到 left=0（未開始）就當完成；
  改成先等「left>0 或 count 增加」（最多 8 s），完成後再檢查 count delta 最少等於預期。

**真機驗證（Control-Panel-F、fw `9f65ee2`／app `36e4ed28`）**
- 先 `brightness.set 40` 寫入 NVS；跑 `test.slider 20`（第一次工具 race，只做 17 次就 reboot
  中斷，已修工具）→ 再跑 3 次：`slider=23`、fails=0、errors=0、left=0、PSRAM Δ0、
  heap Δ−20 B、rst 不變。
- soak 完成後 page=launcher、brightness=40（還原）；**reboot 後仍 40** → 證明 volatile soak
  冇改 NVS；最後 `brightness.set 100` 回復。
- ui_spec 10 頁 0 error；清 /ui/action。

**未做**：OSD 內容 runtime 變更 soak、list runtime refresh、async DMA。

<a id="7-612"></a>

### 7.612 2026-12-06（chart widget＋第 11 頁 system：即時 heap 歷史；真機驗）

**背景**：UI 只有 label／switch／slider／list 等靜態 widget；想補一個「即時數據」視覺化組件，
順便再驗一次「加頁唔使改 launcher」。

**實作**
- 新 `chart` widget（`nc_ui_spec`）：`lv_chart` LINE；spec 欄位 `source`（數值 binding key）、
  `div`（raw ÷ div，`sys.heap` bytes→KB）、`points`、`range_max`；style 用 theme token。
- 新 bind kind `BIND_CHART`：每次 `update.every` tick 讀 key → `lv_chart_set_next_value`
  （chart 自己 invalidate，唔使 page rebuild）。
- 新頁 `ui_design/pages/system.json`：heap 歷史 chart＋節拍／開機秒；`project.json` 加一行，
  launcher 自動多一行（11 頁）。
- validator：chart type／source 必須已登記且非 str／items、points≥2；preview 畫 grid＋曲線佔位。
- baseline 17→18 檔（pages/system.json）。

**真機驗證（Control-Panel-F、fw `060ec88`／app `68df27fd`）**
- boot：pages=11、launcher nav=10、errors=0。
- `page.enter system`：nav=1（back）、widgets=3、history=1、errors=0、draws 59。
- 停留 6 秒：draws 59→125（chart 每 20 tick 推 sample＋invalidate）、drops=0、
  heap 102,031 B／PSRAM 8,242,544 B。
- `ui.back` → launcher（nav=10、errors=0）；ui_spec 11 頁 0 error；清 /ui/action。

**未做**：chart 多 series／時間軸 label、list runtime refresh、async DMA。

<a id="7-613"></a>

### 7.613 2026-12-06（探索性建置收尾：11 頁＋總覽文件＋最後 smoke／soak）

**背景**：由 2026-12-06 凌晨起按「把所有想得到的東西一次建立」做咗一輪探索性建置／測試；
今輪收尾：寫總覽文件、跑最後一輪 on-board smoke＋quick soak、確認板狀態乾淨。

**新增文件**
- `docs/00_pm/ui-feature-matrix.md`：11 頁總表、widget／items／chart、輸入模型、
  熱載入／NVS 矩陣、驗證工具、實測數字、未做清單；`docs/README.md` 加索引。

**最後 on-board smoke（fw `060ec88`／app `68df27fd`）**
- reboot 後：pages=11、launcher nav=10、theme=traework/light、font embed/embed、bright=100、
  osd=0、input.en=1、errors=0、drops=0、heap 97,467 B、PSRAM 8,242,544 B、pipeline
  `fmt,brightness,overlay`。
- quick soak：`input 3` PASS（heap Δ−412 B、rst 不變）；`osd 3` PASS（volatile，最後手動
  toggle 回 OFF，heap 97,043 B）；清 `/ui/action`。
- `ui_spec 11 頁 0 error`、baseline 18 檔、`run_all 37 支`、`board check 0 error`。

**已知未做（留俾用家之後決定）**
- async DMA（P3）、list runtime refresh、chart 多 series／時間軸、pixel／ESP-NOW 子系統實作、
  config 熱重載（pipeline／TFT 幾何仍要 reboot）、touch（硬體冇）。

<a id="7-614"></a>

### 7.614 2026-12-06（舊 hw_actions 遷移：NC4 0x1401 HW_CTL／0x1402 HW_QUERY；真機命令轉頁驗）

**背景**：用家指出舊專案 `mp_Net-Core/slave/schema/hw.json` 同 `slave/action/hw_actions.py`
有「直接操作／模仿硬件」嘅 NC4 命令（encoder delta、VBTN、PIN、PWM），之前未遷移到新韌體。
要求照舊做法遷移，**唔新增指令 ID**。

**實作**
- 新 component `firmware/components/action/hw_action/`（加入 `firmware/CMakeLists.txt` 正式組件）：
  - `0x1401 HW_CTL`：payload `type u8`／`id u8`／`label str_u16len`／`value u16`；
    單向、廣播 `EXEC_SILENT`（跟舊專案）。
    - `enc_delta`（type `0xFE` 或 label）：`value` 當 signed u16，`drv_enc` 注入 delta。
    - `VBTN`（8）：`id0=back`、`id1=confirm`；active-low，1→0 邊沿注入一次。
    - `PIN`（0）：`label btn/back`→back、`encC/confirm`→confirm；其他 label 經 `hw_gpio` owner 做輸出。
    - `PWM`（1）：`nc_pwm_drv_set(id,value)`；PWM 未 install 明示 log。
    - I2C（3）／SPEED_SET 0x1403–0x1408 未遷移（query 回 `i2c_not_migrated`／speed 由 config 決定）。
  - `0x1402 HW_QUERY` → `0x1409 HW_QUERY_RSP`（`ok/type/id/json`）；PWM 查詢實作，I2C 未遷移。
  - wire 解析獨立成 `nc_hw_ctl.c`＋host test（16 項）。
- `drv_enc` 新增 `nc_enc_drv_inject_delta/confirm/back()`：同 ISR 入同一組 counters／latch，
  UI 完全分唔到真硬件定命令注入；`nc_enc_drv_virtual()` 帳面接入 `status display.input.virt`。
- 舊專案語義對照：`VBTN0=btn(back)`、`VBTN1=encC(confirm)`、`enc_delta` signed u16、
  `PIN` label 映射、PWM duty、單向廣播。

**驗證**
- host：`hw_action_test` 16/16（valid／truncated／label 長度邊界／多餘 bytes）；
  run_all 由 37→**38 支**全綠。
- 真機（fw `0ed125c`、release image，tests OFF）用 NC4 raw 0x1401 實測：
  - VBTN0 按下／放開 → 由 detail page back 去 launcher（`virt` +1、history 0）。
  - `enc_delta +9` → launcher 焦點移到第 9 行；VBTN1 按下／放開 → **轉去 system 頁**
    （nav=1、history=1、errors=0、`virt=4`）。
  - `PIN label=encC` 按下 → 當 confirm；system 頁按 back → launcher（`virt=5`）。
  - `0x1402 HW_QUERY type=PWM id=0` → 收到 `0x1409` `{"err":"no_pwm"}`（本板冇 PWM 配置）。
  - 全程冇新增 command ID；用返舊專案 0x1401／0x1402。

**未解問題（要跟進）**
- 測試前塊板已連續運行 8.5 小時，UI loop 卡死：`draws`／`ui.events` 唔再變、`/ui/action` 同
  `/ui/start` 都冇反應；`0x100F REBOOT` 後即恢復。長時間 idle 後嘅 hang 未查根因
  （唔關今次 HW_CTL，重啟後即正常）。

**未做**：舊 hw_actions 嘅 I2C query／SPEED_SET 系遷移、VBTN 長按注入（目前只短按邊沿）、
UI loop idle hang 根因。

<a id="7-615"></a>

### 7.615 2026-12-06（WebMaster LVGL Studio：JS 模擬＋設計目標＋真機操作分開）

**背景**：用家要求喺網頁工具建立 LVGL 區域：一邊 JS 模擬 LVGL、一邊設計目標，可以儲存不同
設計；如果連咗板，亦要可以喺嗰度操作按鍵，而且**真機操作同模擬 UI 操作要分開**。

**實作**
- WebMaster 加「LVGL」rail 同 `/lvgl` view（iframe `static/lvgl/`；`/lvgl` route）。
- **JS 模擬器**：canvas 320×240（2×）+ 真機 `zh_hant_16.bin`／`icons_16.bin`；解 `ui_design`
  page JSON；支援 screen/obj/label/icon/button/switch/slider/bar/list/chart；focus、list 自動
  nav／焦點捲動、switch 切換、slider edit、page history；theme light/dark。
- **設計目標（右）**：頁面 JSON 編輯＋「套用到模擬」／格式化／還原；元件樹（type/id/座標尺寸）；
  設計版本（儲存／載入／刪除／匯出）→ `ui_design/variants/<slug>.json`（包 pages＋theme mode＋start）。
- **操作分兩組**（底部）：模擬 UI（只改 canvas；鍵盤 ←→/Enter/Esc）／真機硬件
  （經 `POST /api/lvgl/hw` 送舊 `0x1401 HW_CTL`：enc_delta、VBTN confirm/back；只有連實板才啟用）。
- Server API：`/api/lvgl/design`（project/pages/theme/icons/osd/items）、`/api/lvgl/font`、
  `/api/lvgl/designs`（GET/POST/GET file/DELETE）、`/api/lvgl/hw`。
- 新 `tests/test_lvgl_studio.py` 4 項（design／fonts／designs roundtrip／hw sim）。

**驗證**
- WebMaster pytest：**303 passed, 1 skipped**。
- Headless Chrome + CDP 實測 Studio：
  - 模擬：rotate focus 1→2；confirm 入 `control_panel`（pageMeta 更新）；back 回 `launcher`；
    theme 切 dark；硬體按鈕喺 sim 裝置 disabled（hint 明示）。
  - 真機（WebMaster 連 `/dev/cu.usbmodem11201`）：經 Studio「真機硬件」旋鈕 9 格＋確認 →
    板 `launcher→system`、`input.virt=10`；VBTN back → `launcher`、history=0；
    同時左邊模擬 focus 只係由 1→2（唔影響板）。
  - 設計版本：UI 儲存 `cdp-test-design`（11 pages）→ API 清單可見 → 已刪除測試檔。
- 嵌入 Screenshot：`docs/assets/lvgl-studio-embedded-2026-12-06.png`。

**限制**
- 模擬器只覆蓋目前用到的 widget 子集；冇 flex/grid、動畫、touch、真正 scroll 容器。
- binding 值係模擬值；右邊 JSON 改動只係工作副本，儲存設計版本或手動 copy 去 pages 才入 repo/firmware。
- 真機操作需要 firmware 有 `action/hw_action`（fw `0ed125c` 之後）。

<a id="7-616"></a>

### 7.616 2026-12-06（LVGL Studio 併入 WebMaster：iframe → SPA view）

**背景**：用家指出 §7.615 只係「縫」上去——`/lvgl` 係另一份 HTML＋iframe，自己一套 header／色／
按鈕，同外殼完全唔共享狀態。要求把 Studio 的設計概念同原本工具框架結合，唔好再係兩套 UI。

**實作**
- 刪 `static/lvgl/`（index.html／studio.css／studio.js／lib/font.js）同 `.lvgl-frame` iframe；
  `/lvgl` 改 **307 → `/#lvgl`**（舊連結／書籤照用，唔會再有第二份 HTML）。
- Studio 變成 SPA view：`<section class="view" data-view="lvgl">`（rail「LVGL」）＋
  `static/js/79-lvgl.js`；字型解析搬去 `static/js/78-lvfont.js`（ES module → IIFE 掛
  `window.LVFontLib`，解析邏輯 byte-for-byte 不變）。CSS 入 `index.html`，全部用 `--bench-*` token。
- 用返外殼元件：`.card`／`.card-h`／`.btn`／`.chip`／`.sel`／`.tab`＋CodeMirror（JSON 編輯器）；
  三組資訊分區：左模擬器（真機 .bin 字型）、右設計目標（JSON／元件樹／設計版本）、
  底部「模擬 UI 操作」（led 色）＋「真機硬件操作」（amber 色，連模擬裝置 disabled）。
- 共用外殼狀態：`setConnected()` 通知 `LvglStudio.syncConnection()`（唔再自行 poll `/api/info`）；
  真機 HW_CTL 送出寫入終端 `logLine`，server activity 亦入「活動」分頁。
- `switchView("lvgl")` 叫 `LvglStudio.onShow()`；第一次入 view 才載入字型／設計（lazy），
  切走再返保留頁面／焦點／JSON 工作副本。
- 順手修兩個原版 bug：`BinFont.measure()` 回傳**數字**但舊 code 當 `{w,h}` 物件 → label 寬度
  NaN（元件樹顯示 `NaN×19`）＋button 文字置中 NaN；套用 JSON 後 footer 仍讀舊 `p.meta`
  （改為 `doc.meta`，頁面 select 標題同步）。
- `tests/test_frontend.py` 模組清單加 78／79；`tests/test_lvgl_studio.py` 加 2 項
  （`/lvgl` 轉向、view 唔再用 iframe／舊 dir 已刪）。

**驗證**
- WebMaster pytest：**305 passed, 1 skipped**（原 303＋2）。
- Headless Chrome（1280×813、sim 裝置）實測：
  - rail「LVGL」入 view；canvas CSS 386×290（真機字型渲染 11 頁 launcher、focus 1/10）。
  - 模擬：旋鈕 → focus 1→2；確認 → `控制面板`（nav=1／history=1）；返回 → launcher（history 0）；
    鍵盤 ArrowRight 同樣 focus 1→2；theme light→dark。
  - 設計目標：JSON 套用（改 title）→ footer／頁面 select 即時更新、dirty「有未套用修改」→「已同步」；
    還原回工作副本；元件樹 14 行（`label x14 y8 · 144×19`，NaN 已修）。
  - 設計版本：UI 儲存 `ui-smoke-test`（11 pages）→ `ui_design/variants/ui-smoke-test.json` 出現 →
    DELETE → 清單回復空；測試檔已刪。
  - 真機組：sim 裝置下 4 個按鈕 disabled、hint「而家係模擬裝置：真機操作要連實板」。
  - 終端見到 `LVGL Studio：重新載入設計（11 頁）`／`已儲存設計版本 ui-smoke-test`（共用外殼 log）。
  - `/lvgl` → 307 `http://127.0.0.1:8011/#lvgl`；`/static/lvgl/index.html` → 404（舊頁已移除）。
- 未改 firmware／`ui_design/`；未上板（純 web UI 改動唔需要）。

**限制**
- 同 §7.615：widget 子集／模擬值／工作副本；真機需 `action/hw_action`（fw `0ed125c` 之後）。
- 未做「一鍵把設計版本套用去 `ui_design/pages/`＋入 build」；仍然係手動 copy。

<a id="7-617"></a>

### 7.617 2026-12-06（LVGL 設計目標＝HTML 稿：可編輯＋即時預覽、多項目×多分頁）

**背景**：用家指「設計目標」區真正意思係——用 HTML 表達設計容易好多：先喺 HTML 版討論出稿，
再要 agent 照稿做。之前右邊只有 JSON／樹／版本；要保留，但加按鈕切換。

**實作**
- 右邊預設 **HTML 設計目標**：CodeMirror（HTML tag 高亮）＋浮動即時預覽 iframe（srcdoc／sandbox；
  320×240、1×／2×、可拖、可收）；改完 1.2 s 自動儲存、Ctrl/Cmd+S 即刻存、dirty chip
  「未儲存／已同步」。
- 多個**設計項目**（＝一整個設計），每個項目自己一組**分頁**：項目 select／＋項目／刪除；
  分頁 tabs／＋分頁／✕分頁；切換前有未存改動會 flush（重新載入先問）。
- 原本 JSON／元件樹／設計版本保留喺 **JSON 設計**模式；模擬器 header 加
  `⇄ JSON 設計`／`⇄ HTML 目標` 按鈕切換（localStorage 記住）；預覽開關／zoom 亦記住。
- Server：`/api/lvgl/targets` 5+1 條（list／create／get／put／delete；slug 去重、分頁 id
  驗證、孤兒 `.html` 清理、512 KiB／頁上限）；starter HTML。存
  `ui_design/targets/<項目>/project.json ＋pages/<id>.html`，**唔入 build**
  （`ui_page_pack --check` 11 pages OK、`ui_spec check` 0 error、baseline 18 檔一致）。
- tests：`test_lvgl_studio` +3（CRUD roundtrip／同名 dedupe／validation）；frontend 測試
  放寬 iframe 規則（預覽係 srcdoc，唔再嵌舊獨立頁）。

**驗證**
- WebMaster pytest：**308 passed, 1 skipped**。
- Headless Chrome 1280×813（sim）實測：
  - 首次入 HTML 模式自動建立「設計目標」項目（1 分頁）＋starter 稿；預覽 render 正常。
  - 改 `<h1>` → dirty「未儲存」；1.2 s 後「已同步／已自動儲存 16:24:45」，`page-1.html`
    內容落地、`updated_at` 更新、preview srcdoc 同步。
  - Ctrl/Cmd+S：即時儲存（dirty 復位、hint「已儲存」、檔案有）。
  - ＋項目（第二個項目）→ select 兩項、磁碟兩個 dir；＋分頁 → 2 tabs／`page-2.html`／
    `start=page-2`；切分頁內容跟住換；✕分頁 → 剩 1 tab、`page-2.html` 已清、start 回復。
  - 刪項目 → 清單／磁碟只剩「設計目標」。
  - `⇄ JSON 設計`：HTML hidden／JSON 模式（頁面 JSON／元件樹／設計版本）正常；切返 HTML 正常。
  - 預覽 1×→2×（iframe 638×480）、可拖、關／開正常；reload 後模式／項目／內容／預覽開關
    全部記住。
- 未改 firmware；ui_spec／page pack／baseline 全過（targets 目錄被忽略）。

**限制**
- HTML 係設計稿，唔會自動變 LVGL JSON；要 agent 翻譯＋`ui_spec`＋build 才落地。
- 預覽用系統字型（同真機 `.bin` 字型 px 有少少差）；widget 只覆蓋現有子集。

<a id="7-618"></a>

### 7.618 2026-12-06（LVGL：HTML 預覽固定在「設計目標」位置；編輯器讓位用按鈕切）

**背景**：用家指預覽唔應該浮動——「它應該是設計目標的位置」，而原本嘅設計目標（編輯器）
應該讓位；模擬器那邊的按鈕切過去（按鈕本身已經有，之前係喺自己一格顯示）。

**實作**
- 右邊「設計目標」位置預設＝**HTML 預覽**：320×240 設計稿喺 device frame 內固定顯示，
  唔再係浮動窗（刪 floating markup／CSS／drag／zoom／close／位置記憶）。
- 模擬器 header 由單一 `⇄ JSON 設計` 改成兩個掣：
  - `✎ 編輯`／`◱ 預覽`：右邊位置切換 HTML 編輯器 ⇄ 預覽（有未存改動照舊 1.2 s 自動存）。
  - `JSON`：切去原有 JSON 設計（頁面 JSON／元件樹／設計版本）。
  模式記入 localStorage（`preview`／`edit`／`json`；舊值 `html` → `preview`）。
- 預覽 render 改 **data URL**：iframe 隱藏（編輯／JSON 模式）再顯示後，重設同一
  `srcdoc` 值 Chrome 唔會 reload → 白畫面；data URL 每次真導航，實測來回切換都畫到。
- 項目 toolbar／分頁 tabs／儲存／重新載入喺預覽與編輯之間共用。

**驗證**
- WebMaster pytest：**308 passed, 1 skipped**。
- Headless Chrome（1280×813、sim）：
  - 預設入 view＝預覽：右邊 320×240 device frame 顯示設計稿；浮動 `#lvglPreview` 已不存在。
  - `✎ 編輯` → 同一位置變 CodeMirror；改 `<h1>` → `◱ 預覽`：新內容即時 render、
    dirty「未儲存」→「已同步」、`page-1.html` 落地（測試字已還原）。
  - `JSON` → 頁面 JSON／元件樹／設計版本；再按返 → 預覽，iframe 正常 render。
  - 預覽↔編輯↔JSON 來回（含隱藏後再顯示）唔會白畫面（data URL 修正前實測會白）。
  - reload 後模式（preview）／項目／內容保持。
- 未改 firmware；只係 web UI／docs。

**限制**
- 同 §7.617（HTML 係設計稿，要 agent 翻譯；預覽用系統字型）。

<a id="7-619"></a>

### 7.619 2026-12-06（LVGL 版面：兩欄由 1.18/0.82 改平均 1fr/1fr）

**背景**：用家指左右分配唔均衡——模擬器佔太多位，但 320×240 畫面其實用唔到咁闊；
右邊預覽／編輯器反而要擠 toolbar。

**實作**
- `.lvgl-shell` 兩欄 `1.18fr/.82fr` → **`1fr / minmax(340px, 1fr)`**（1280 實測 445/445＝1.00）。
- 左邊 card header `gap` 收窄（10→6）、頁面 select max-width 150→118、stage padding 14→10；
  footer 由「會換行」改成**單行**（文字 ellipsis）——唔再偷 canvas 高度。
- fitCanvas 結果：canvas CSS **386×290 → 411×308**（左卡細咗但畫面反而大咗）；右邊
  preview 320×240 置中、編輯器 CodeMirror **353→443 寬**、JSON 編輯器同寬。
- 窄窗（≤1000px）stacked 版面改 `grid-template-rows:auto auto auto`＋`align-content:start`
  ＋外層可捲＋card min-height（320／430），避免預覽 240 高被夾扁裁走。

**驗證**
- Headless Chrome（1280×813、sim）：left 445 / right 445（ratio 1.00）；stage 443×349；
  canvas 411×308；preview 320×240；三條 header／toolbar 都 `scrollWidth == clientWidth`
  （冇被夾）；編輯器 443×279、JSON 編輯器 443×314；預覽↔編輯↔JSON 往返正常、render 正常。
- WebMaster pytest 全綠（308 passed, 1 skipped）；未改 firmware。

**限制**
- 窄窗 stacked 版面未能在真機視窗實測（ego 瀏覽器 viewport 固定 1280×813），只按 CSS 計算；
  桌面寬度（≥1000px）已實測。

<a id="7-620"></a>

### 7.620 2026-12-06（LVGL：左右畫面同大、上下對齊；預覽工具列收入 header）

**背景**：用家指兩個畫面「一高一低」，而且真正 HTML 顯示比旁邊（模擬器）細——雖然兩欄已經
50/50，但右邊預覽固定 1×（320 CSS px）而左邊 canvas 會放大，加上右邊 toolbar／tabs／foot
佔了三行，預覽區矮過左邊 stage。

**實作**
- 預覽 pane 改成同 `fitCanvas` 同一概念：`fitPreview()` 計 k，**reference＝左邊 canvas 的實際
  CSS 闊度**（兩邊畫面一樣大），再 clamp 到 pane 可用空間；外框 `.lvgl-preview-fit` 定尺寸、
  device `transform: scale(k)`；`320×240` 設計稿維持 1:1 比例縮放。
- 預覽模式**工具列／分頁收起**：項目／分頁改用 header 兩個 dropdown（唔另佔一行）；
  ＋項目、刪除、＋分頁、✕分頁、儲存、重新載入等只喺**編輯模式**出現。
- 兩個 card header 強制同高 40px；`fitCanvas` 扣埋 device padding/border（20+18）再四捨五入
  ——之前 CSS `max-width` 會再夾一次，canvas 會輕微變形（405×308 → 405×304、比例 1.333）。
- 預覽 foot 只顯示「即時預覽 · 已自動儲存 HH:MM」＋320×240 chip。

**驗證**
- Headless Chrome（1280×813、sim）量到：
  - card 兩邊 445×433、header 40/40、stage＝pane＝443×358 同一 y。
  - **canvas 405×304 @ y136；preview 404×303 @ y136**（top 相同、大小差 ≤1px、比例 1.333）。
  - 編輯模式：toolbar／tabs／CM 443×280／儲存 foot 正常；header dropdown 隱藏、dir chip 顯示。
  - JSON 模式往返正常；預覽 header dropdown 可切項目／分頁（加 page-2 → 切換 → 刪返 →
    磁碟只剩 page-1、start=page-1）。
- WebMaster pytest 全綠；未改 firmware。

**限制**
- 預覽縮放係 CSS transform（同 canvas 一樣做法）；極端細窗會 cap 0.5×。

<a id="7-621"></a>

### 7.621 2026-12-06（UI 風格提案：三系參考 → 3 個 HTML 設計項目 × 2 頁）

**背景**：用家提供三個「有特色、設計得不錯」的專案（RenderDock／A股 AMOLED 看板／餃子游），
要求按風格設計。用返 §7.616–7.620 建好的 HTML 設計目標流程落地。

**做法**
- 抽三系視覺語彙（色板／字級／節奏／元件語彙），各自落成 **320×240、繁中、2 頁**
  （主頁＋設定／狀態）：`ui_design/targets/renderdock-glass`、`ashare-amoled`、`dumpling-jade`。
- 內容用我們的裝置語言（渲染任務／管線階段／Pixel 幀率／Heap／PSRAM／燈鏈／設定…），
  只借鑒風格，無抄版面／素材。
- 設計文件 `docs/03_notes/ui-style-directions-2026-12-06.md`：每系色板 hex、節奏、
  我們的落法、**LVGL 落地需要補什麼**（等寬數字、漸層、正圓按鈕、彩色 group label）。
- 對比圖：`docs/assets/ui-style-proposals-2026-12-06.png`（三主頁 2×）＋
  `ui-style-secondary-2026-12-06.png`（三次頁）。

**驗證**
- 在 WebMaster `/#lvgl` 用「設計項目」下拉逐一預覽 6 頁；兩頁初版有溢出（RenderDock 主頁卡 2、
  A股設定尾行被裁），收間距後 6 頁全部 320×240 內完整顯示（2× 截圖核對）。
- `ui_design/targets` 仍唔入 build：`ui_spec check` 11 pages 0 error、`ui_page_pack --check`
  11 pages OK、baseline 18 檔一致；WebMaster pytest 全綠。

**未做**
- 未揀方向、未轉 `ui_design/pages/*.json`／theme；未上板。等用家揀邊個方向（或混搭）才實作。

<a id="7-622"></a>

### 7.622 2026-12-06（設計目標結構：一項目＝一完整設計；分頁分「主控／分頁」；＋項目返嚟）

**背景**：用家指三件事——(1) 選咗 RenderDock 玻璃風格；(2) 不同風格要用**不同項目**承接
（唔好一個項目開幾個分頁），並發現預覽介面**冇咗「＋項目」掣**；(3) 舊設計係「主頁＋
動態分頁分支」，但有時要**開機直接入某一頁**（例如當播放器而唔係 control panel），
所以每頁要有欄位標明「係主控畫面定係普通分頁」。

**實作**
- **項目／分頁模型確認**：一個項目＝一整個設計；三系風格本身已係三個項目（`renderdock-glass`／
  `ashare-amoled`／`dumpling-jade`），今次再喺 UI 講清楚，並喺**預覽 footer 補返 `＋ 項目`**
  （唔再收埋喺編輯模式）。預覽 footer 亦有 `★ 設為主控`。
- **分頁角色**：`pages[].role = home | page`；`project.json` 升 v2（`home` 欄＋每頁 `role`）。
  一個項目只有一個 `home`（server normalize：冇→第一頁、多個→只留第一個）；舊格式只有
  `start` 會自動當 `home` migrate。開項目＝入主控畫面；喺項目內切頁唔會改主控。
- 設主控：預覽 footer `★ 設為主控`／編輯分頁列 `★ 主控`；★ 標記出現喺分頁 dropdown／tabs。
  任何一頁都可以係主控（例：`renderdock-glass` 的 `player`——開機即播放器）。
- **RenderDock 項目重做**（按 `mp_Net-Core/slave/ui/lvgl` 需求：launcher 動態分頁＋三層導覽）：
  4 頁 `home`（主控控制台，列出播放器／設定／系統狀態／未啟用的 Pixel 實驗）／`player`（播放器）／
  `settings`（設定）／`status`（系統狀態）；全部玻璃卡、mint／amber／blue 狀態 chip。
- Server：`/api/lvgl/targets` 回 `home`＋`pages[].role`；PUT 收 `home`／`role`（舊 `start` 兼容）；
  新項目第一頁 role=home。
- 文件：`docs/02_guides/lvgl-studio.md`（項目 vs 分頁、role 表、project.json v2、API）、
  `ui_design/targets/README.md`、`docs/03_notes/ui-style-directions`（已選 RenderDock＋最終圖）、
  `ui-feature-matrix` §7.5。

**驗證**
- WebMaster pytest：**309 passed, 1 skipped**（targets CRUD 改 role/home 斷言＋新增
  home 規則／舊格式 migrate 測試）。
- Headless Chrome：renderdock 分頁 dropdown 顯示 `★ 主頁`；選 `player` 後 `★ 設為主控` 可按 →
  `project.json home=player`、roles 交換、dropdown 變 `★ 播放器`；reload 後再開該項目**直接入
  播放器**（證明「開機入主控」語義）；再設返 `home` 成功。
- `＋ 項目` 實測：建立「UI 測試項目」（1 頁、role home）→ 項目清單 5 個 → 已刪除測試項目。
- RenderDock 4 頁 320×240 預覽正常；`ui_spec` 11 pages 0 error、page pack 11 pages OK、
  baseline 18 檔一致。
- 未改 firmware、未轉 `ui_design/pages`、未上板。

**未做**
- RenderDock 方向落 `ui_design/pages/*.json`＋theme token（下一步）；HTML 稿仍係 320×240
  設計目標，唔入 build。

<a id="7-623"></a>

### 7.623 2026-12-06（LVGL 工具化：頂部「設計項目（風格）」bar＋左邊 HTML 設計模擬器）

**背景**：用家指見唔到「以風格分開的項目選擇按鈕」，而且項目切換要同模擬器一齊；
並強調呢個係**工具**——先在模擬器做好，之後才翻譯去核心，唔需要考慮 firmware 整合。

**實作**
- 頂部「設計項目（風格）」bar：每個項目一個掣（名＋頁數）＋ `＋ 項目`；撳一個＝項目＋分頁＋
  左右兩邊一次過切（取代原本 preview header 項目 dropdown 同 footer ＋項目）。
- 左邊由 canvas／ui_design JSON 模擬器 → **HTML 設計模擬器**（same-origin iframe）：
  - `fitScreens()` 左右同一個 scale（各自放得入自己格）＋ translateY 對齊 top；
  - focus 環由模擬器注入；旋鈕／←→ 移焦點；確認＝跳頁／click；返回＝返主控；
  - 稿件約定：`data-page`（跳頁）／`data-action="home"`（返主控）／`data-nav`（可聚焦）／
    `button`·`a` 自動入清單；唔使寫 JS。
- 左邊頁面 select 同右邊分頁 select 同步；左 footer 顯示頁名／焦點／「主控畫面｜分頁」。
- 移除舊 canvas 渲染器同 78-lvfont 字型庫（已無用）；JSON 模式（ui_design JSON／樹／版本）
  保留但唔再影響左邊；JSON 頁面 select 移入 JSON 工具列。
- RenderDock／A股／餃子游頁面加 `data-page`／`data-action`，做「主控→分頁→返回」模擬示範。

**驗證**
- WebMaster pytest：**309 passed, 1 skipped**（frontend 模組清單／SPA 結構測試更新）。
- Headless Chrome：項目 bar 4 個掣；撳 RenderDock → 左右同時切到 home（379×284、top 一致）；
  焦點 1/3 `→ player`；確認 → 左右一齊轉 player（footer「分頁」）；返回 → 主控；
  左右分頁 select 同步；頁名／焦點／主控 chip 正常。
- `ui_spec` 11 pages 0 error、`ui_page_pack --check` OK、baseline 18 檔一致；未改 firmware。

**未做**
- 翻譯去 `ui_design/pages/*.json`／C（下一步）；模擬器唔支援真正滾動容器／動畫（HTML 本身有）。

<a id="7-624"></a>

### 7.624 2026-12-06（設計項目選擇：膠囊按鈕 → 下拉選單）

**背景**：用家要求唔好用膠囊／pill 按鈕揀項目，改用**下拉選單**。

**實作**
- 頂部「設計項目」bar：`#lvglProjSel` `<select>`（`名稱（N 頁）`）＋ `＋ 項目`；保留
  「揀項目 → 模擬器＋設計目標＋分頁一齊切」行為。移除 pill 按鈕 render／CSS。
- 同步影響：`renderProjBar()` → `renderProjSel()`；binding 改 `change`；其他（專案／主控／
  模擬器）不變。

**驗證**
- WebMaster pytest：**309 passed, 1 skipped**。
- Headless Chrome：下拉 4 個選項；由 A股 揀 RenderDock → 左右同時切 home（分頁 select 同步、
  焦點 1/3 `→ player`）；＋項目仍在。
- uitags：`ui_spec` 11 pages 0 err、page pack OK、baseline 一致；未改 firmware、未上板。

<a id="7-625"></a>

### 7.625 2026-12-06（RenderDock 設計項目：9 頁全補齊）

**背景**：用家選定 RenderDock 玻璃風格後，要求「把所有分頁補齊」。

**實作**
- `renderdock-glass` 由 4 頁 → **9 頁**：
  - `home`（★ 主控控制台）：改為 **8 行分頁清單**（可捲、focus 可 scrollIntoView）；
  - 原有 `player`／`settings`／`status` 保留（status 加 ‹ 返回）；
  - 新增 5 頁：`control`（亮度／OSD／模式 + 3 格數值）、`pixel`（4 模式狀態：執行中／排隊／
    已暫停／待機）、`lab`（RGB WS2812／APA102／PCA9685 三介面）、`network`（Wi-Fi／IP／RSSI＋
    ESP-NOW 節點 3/8）、`remote`（usb0/tcp1/ws0 幀數＋Sync Breath 進度）。
  - 每頁加 `data-action="home"`（‹ 返回）＋底部 3 格 mini tiles；全部 320×240 無溢出。
- 文件：風格提案 note 更新 9 頁＋全頁 montage（`docs/assets/ui-renderdock-pages-2026-12-06.png`）。

**驗證**
- 用 WebMaster 模擬器逐頁行：home 焦點 1/8 → 旋鈕 → 控制面板 → 確認 → 左右同步轉頁 →
  返回主控；分頁 select 9 項（★ 主頁）。
- 量度 9 頁 iframe 內容：全部 320×240、scrollHeight/Width 無溢出。
- WebMaster pytest：309 passed, 1 skipped；ui_spec／page pack／baseline 全過（targets 唔入 build）。
- 未修改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-626"></a>

### 7.626 2026-12-06（LVGL 工具：一個模擬器＋主控滾動選單＋四個操作）

**背景**：用家三個問題——(1) 操作唔到，變成有兩個模擬器、兩邊行為唔同；
(2) 主控畫面一頁顯示晒所有嘢太擠，螢幕細，應該用滾動選單；
(3) 介面操作只有四個按鈕／四個操作，參考舊項目設計理念。

**實作**
- **取消右邊第二個模擬器**：右邊「設計目標」只做 **HTML 編輯器（預設）／JSON**；
  可以操作嘅畫面只有左邊一個。刪 preview pane／preview foot／`renderPreview`／
  `schedulePreview`／`#lvglPreviewPageSel`；`fitScreens` 只計模擬器。
- **操作只有四個**：旋鈕 ◀／旋鈕 ▶／確認／返回（鍵盤 ←→／Enter／Esc 同步）；
  模擬器 iframe **唔再接收滑鼠 click**（同舊項目 encoder 操作一致）。
- **主控頁改滾動選單**：8 個分頁、每行約 46px，一屏約 3–4 行，其餘 scroll；
  focus 移動會 `scrollIntoView`（實測 focus 6/8 時 scrollTop 70）。
- 編輯器常駐（HTML mode 唔再有 preview 切換）；左 header 按鈕改 `HTML`／`JSON`；
  右邊分頁 tabs 與左邊分頁 select 同步。
- 文件：`docs/02_guides/lvgl-studio.md`（單模擬器／四操作／滾動選單）、ui-feature-matrix；
  截圖更新 `docs/assets/ui-simulator-2026-12-06.png`。

**驗證**
- Headless Chrome：冇 `#lvglPreviewFrame`；home 清單 scrollHeight 318 > client 168（可捲）；
  旋鈕 ×5 → focus 6/8、scrollTop 70 → 確認入 remote → 返回主控；右邊編輯器顯示 HTML。
- WebMaster pytest：**309 passed, 1 skipped**。
- ui_spec 11 pages 0 err、page pack OK、baseline 一致；未改 firmware、未翻譯去 pages。

<a id="7-627"></a>

### 7.627 2026-12-06（LVGL 工具回到「兩種格式」：左 LV 模擬器、右 HTML 設計）

**背景**：用家澄清——唔係要只有一個畫面，而係要**兩種格式各自一個畫面**：
左邊 LVGL 模擬器（`ui_design` 真實資料源）、右邊 HTML 設計（彈性大、改得快）。
工作流：先改 HTML 風格，再一步一步令 LV（`ui_design`→firmware）跟上；風格其他人已設計好，
所以落地相對容易，但唔係一開始兩邊就一樣。

**實作**
- 還原 LVGL 視圖（由 b3f9780）：左邊 **canvas LVGL 模擬器**（`78-lvfont.js` 真機 `.bin` 字型、
  `ui_design` JSON、focus／list 導覽、頁面 select、theme），右邊 **HTML 設計**（項目＋分頁預覽、
  `編輯` 切 HTML 編輯器、`JSON` 切 ui_design JSON／樹／版本）。
- 保留：HTML 主控頁**滾動選單**（8 行、一屏 3–4 行）；**操作只有四個**（旋鈕◀／▶、確認、返回）；
  **canvas 唔接受滑鼠點擊**。
- 版面：左右各半、畫面同尺寸對齊；header 單行唔換行；項目下拉 label 只顯示名稱（頁數放 title）。
- 文件：`lvgl-studio.md` 重寫成「兩種格式」；matrix／style note／status／AGENTS 更新；
  截圖更新 `docs/assets/ui-simulator-2026-12-06.png`。

**驗證**
- Headless Chrome：左邊 canvas 有畫（pixel sample 非空、focus 1/10 `menu:pixel_controller`）；
  右邊 HTML 預覽 RenderDock home（9 分頁 dropdown）；旋鈕 ×2 → 左邊 focus 3/10，右邊
  preview src 不變（兩邊獨立）；`編輯`／`JSON` 切換正常。
- WebMaster pytest：**309 passed, 1 skipped**。
- ui_spec 11 pages 0 err、page pack OK、baseline 一致；未改 firmware、未翻譯去 pages。

<a id="7-628"></a>

### 7.628 2026-12-06（回到「左右都顯示設計」那版：9 頁＋頂部風格下拉）

**背景**：上一版（7.627）退得太遠——回到最初 LV canvas（`ui_design`）＋右邊 HTML，變成
睇唔到風格／揀唔到項目（只見到最原初版本）。用家只要回到**一回合前**：左右都顯示設計、
頂部可以揀風格那版。

**實作**
- 還原 5e07b3c 的視圖（9 頁＋頂部「設計項目」下拉＋＋項目）：左邊 **設計模擬器**（HTML 設計稿，
  focus／導覽）、右邊 **HTML 設計目標**（預覽／編輯），兩邊同一項目／分頁同步。
- 保留：主控頁**滾動選單**、**操作只有四個**、**模擬畫面唔食滑鼠點擊**。
- 移除：LV canvas 模擬器＋`78-lvfont.js`（上一版加返嘅嘢）。
- 文件：`lvgl-studio.md` 改回「左右都顯示設計」；matrix／style note／status／AGENTS；
  截圖更新。

**驗證**
- Headless Chrome：頂部下拉 4 個項目；揀 RenderDock → 左 6.1k HTML、右 preview 11.3k、
  兩邊都係 home；確認 → 左右一齊去 player；返回 → 主控；模擬操作只有 4 個。
- WebMaster pytest：**309 passed, 1 skipped**；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-629"></a>

### 7.629 2026-12-06（UI 上移除「返回」：返回係機身操作，唔係畫面元素）

**背景**：用家指裝置唔係觸控，UI 上唔應該有「返回」；返回係實體按鍵／旋鈕操作。

**實作**
- RenderDock 全部 8 個分頁移除 `‹ 返回`（`data-action="home"` span）；標題改為**絕對置中**。
- 其他設計項目同步：A股 AMOLED 設定頁移除返回、標題置中；餃子游設定頁移除底部「返回」pill。
- 保留 `data-action="home"` 支援（其他用途），但文件寫明**唔好用嚟畫返回掣**；
  返回由模擬器四個操作／真機按鍵直接返主控。
- 文件：lvgl-studio.md（§2 新規則＋§3.1 設計稿約定）、targets README、matrix、style note、
  status、AGENTS；9 頁 montage 更新 `docs/assets/ui-renderdock-pages-2026-12-06.png`。

**驗證**
- 9 頁 320×240 量度無溢出；每頁 `[data-action="home"]` 元素數 = 0；標題置中。
- 模擬器：主控 focus 2/8 → 確認入控制面板（分頁冇焦點項目）→ 按「返回」返主控（左右同步）。
- WebMaster pytest：309 passed, 1 skipped；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-630"></a>

### 7.630 2026-12-06（滾動選單：focus 環與最頂／最底邊框唔再被遮蓋）

**背景**：用家指滾動邏輯入面，最頂／最高嗰項嘅淺色邊框無法完整顯示、被遮住。

**原因**：focus 環用 `outline`（畫喺元素外面），清單 `overflow-y:auto` 會喺 scrollport
邊界剪走；最頂／最底嗰項亦貼住邊界，1px 邊框被切一半。

**實作**
- focus 環改 **inset box-shadow**（`inset 0 0 0 3px #2fe0a8`＋內側微光），永遠畫喺元素內部，
  滾動唔會被剪。
- 主控清單 `.list` 加 `padding:3px 0`＋`scroll-padding:6px 0`，`.item` 加 `scroll-margin:5px 0`；
  focus 捲到最頂／最底時仍留有邊距，淺色邊框完整。
- 文件：lvgl-studio.md（focus 環／滾動邊距規則）、status、AGENTS；截圖更新
  （`ui-simulator` 同 9 頁 montage）。

**驗證**
- 模擬器：focus 1/8（最頂）與 8/8（最底，scrollTop=156=scrollMax）截圖，focus 環四邊完整，
  第一行同最後一行邊框冇被切。
- WebMaster pytest：309 passed, 1 skipped；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-630-2"></a>

### 7.630 2026-12-06（滾動選單：最頂焦點環被 clip 修正）

**背景**：用家指主控頁的滾動清單，最頂／最上邊的淺色邊框（focus 環）被容器遮蓋，無法完整顯示。

**原因**：`.list` 係 `overflow-y:auto` 的 scroll container，clip 邊界就係 viewport；focus 環要
3px outline＋2px offset＋6px 光暈（≈11px），原本只有 3px padding＋5px scroll-margin，所以第一行
最頂同左右的光暈被切走。

**實作**（`renderdock-glass/pages/home.html`）
- `.list` padding 由 `3px 0` 加到 `8px 7px`；`scroll-padding: 9px 7px`。
- `.item` `scroll-margin: 9px 7px`（捲動時焦點項目都保持呢個距離）。
- 保留 `overflow-y:auto`／隱藏 scrollbar；行高／可見行數不變（一屏約 3.5 行）。

**驗證**
- 模擬器（左邊）主控：焦點 1/8 時第一行 focus 環四邊完整；焦點 8/8（設定）時最後一行
  焦點環完整，最底有 8px 緩衝。
- 9 頁 320×240 無溢出；WebMaster pytest 309 passed, 1 skipped；
  ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 9 頁 montage 同工具截圖更新；未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-631"></a>

### 7.631 2026-12-06（第一頁改成控制面板：模式／計時／亮度，暫時無播放器）

**背景**：用家要求第一頁＝**控制面板**，暫時唔需要播放器；控制面板只顯示不同的模式、
計時、亮度，其他按鈕暫時不需要（參考原本控制面板的佈局）。

**實作**
- `renderdock-glass` 的 `home` 重寫成 **控制面板**（role home，第一頁／開機進入）：
  - 模式卡：4 個模式（Sweet Rain 執行中／Aurora 排隊／Ember 已暫停／Tide 待機），
    每行 `data-nav`（旋鈕揀模式）；
  - 計時卡：`00:30` 倒數、每 20 ms 節拍、60% 進度；
  - 亮度卡：65%＋bar；
  - **冇播放器、冇設定／網路等按鈕**（其他分頁暫時只喺頁面 select 見到）。
- 刪除 `player`（播放器）同獨立 `control` 頁；項目由 9 頁 → **7 頁**（home 控制面板＋
  pixel／lab／network／remote／status／settings）。
- 版面由 272px 收到 **240px**（模式列 padding 3px、header 去 subtitle、glass padding 4px）：
  一頁完整顯示，唔需要 scroll。
- 模擬器 focus label 對模式列顯示 `.mname`（例：`Sweet Rain`）而唔係整行文字。
- 文件／assets：style note（7 頁＋home 控制面板）、status、AGENTS；montage／工具截圖更新。

**驗證**
- 模擬器：項目 7 頁、第一頁「控制面板」、焦點 1/4 `Sweet Rain`；縮放後 320×240 無溢出。
- WebMaster pytest：309 passed, 1 skipped；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-632"></a>

### 7.632 2026-12-06（保留開頭選擇頁；選單第一項＝控制面板）

**背景**：用家更正——**開頭選擇頁（控制台）要保留**，只係它眾多選項中的**第一項**應該係
控制面板（上一版 7.631 錯誤地把控制面板變咗第一頁、刪走選單）。

**實作**
- `home` 還原為**控制台選單**（★ 主控、滾動選單、7 項）：第一項＝**控制面板**（`data-page="control"`），
  之後 Pixel 實驗／PixelLab／網路／遠端遙控／系統狀態／設定；**播放器已移除**。
- 新增 `control` 分頁：之前做好的控制面板設計（模式 4 個、計時 00:30、亮度 65%），role=page。
- `project.json`：8 頁（home role=home ＋ control／pixel／lab／network／remote／status／settings）。
- 文件和 assets：style note（8 頁）、status、AGENTS；montage／工具截圖更新。

**驗證**
- 模擬器：項目 8 頁、第一頁「主頁」清單 7 項、第一項控制面板（焦點 1/7）；
  確認 → control 頁（焦點 1/4 Sweet Rain）→ 返回 → 主頁。
- 8 頁 320×240 量度無溢出；WebMaster pytest 309 passed, 1 skipped；
  ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-633"></a>

### 7.633 2026-12-06（控制面板：iOS 輪式模式選擇＋可調亮度）

**背景**：用家參考 `mp_Net-Core/slave/ui/lvgl/page/control_panel.py`（原本：左邊模式 list、
右邊亮度 slider、倒數 arc）。要求：控制面板要**選模式＋控制亮度**；模式顯示要夠矚目；
只需要**上一個／下一個**，運行中的模式永遠在焦點位置——好似 iOS 日期輪選單。

**實作**（`renderdock-glass/pages/control.html`）
- 模式卡改 **3 行輪式**：上一個（Aurora，dim）／目前（Sweet Rain，大字＋mint 焦點帶＋執行中）／
  下一個（Ember，dim）＋右上 `1 / 4`；用上下漸變遮罩做出輪感。
- **亮度卡**：65%＋雙色 bar，標「旋鈕調整」；可聚焦（data-nav）。
- 計時卡保留（00:30、倒數中、每 20 ms 節拍）。
- 焦點只有兩個（模式輪、亮度），維持四操作；UI 上冇返回掣。
- 模擬器 focus label 支援 `.nm`（顯示 Sweet Rain；之前會連整行文字）。
- 文件：style note／status／AGENTS；montage／工具截圖更新。

**驗證**
- control 頁 320×240 無溢出；焦點 1/2 `Sweet Rain`；頁面 select 有 control。
- 8 頁全部 320×240；WebMaster pytest 309 passed, 1 skipped；
  ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-634"></a>

### 7.634 2026-12-06（控制面板兩段式操作＋保留列表版）

**背景**：用家指操作未完善——應該「進入後先選操作區塊，然後再設置數值」；而家只能選區塊。
同時要保留上一個版本（列表式）讓他可以揀。

**實作**
- **模擬器支援兩段式調整**（`79-lvgl.js`）：
  - `data-edit="mode"|"brightness"`：確認＝進入調整（focus 環轉琥珀、footer「調整中：⋯」）；
  - 調整中旋鈕＝呼叫頁面 `window.simAdjust(kind, delta)`，唔會搬焦點；確認＝完成；
  - 返回鍵調整中先離開調整；頁面渲染由頁面自己負責（唔會改 HTML 檔）。
- `control`（輪式）：模式輪＋亮度卡都可 `data-edit`；頁面 script 實作模式輪（prev/cur/next／
  `1-4`）同亮度（65%±5，bar 同步）。
- **保留列表版**：新增 `control-list`（上一版 4 行模式 list＋計時＋亮度），role=page；
  頁面有亮度 `data-edit`＋script（模式列維持 focus）。
- 項目 9 頁：home＋control（輪式）＋control-list（列表）＋pixel／lab／network／remote／status／settings。
- home 副標改「7 項」（選單 7 個入口）；模擬器 focus label 對 data-edit 顯示「模式／亮度」。
- 文件／assets：guide §3.1／§5、style note、status、AGENTS；新增
  `docs/assets/ui-control-edit-2026-12-06.png`（調整中截圖）、montage／工具截圖更新。

**驗證**
- 輪式：焦點 1/2「模式」→ 確認（調整中：模式）→ 旋鈕 → Sweet Rain→Ember（prev/next、3/4 同步）
  → 確認完成；焦點 2/2「亮度」→ 確認 → 旋鈕 → 65→70%（bar 同步）→ 確認完成。
- 列表版：亮度卡可調整；9 頁 320×240 無溢出。
- WebMaster pytest：309 passed, 1 skipped；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-635"></a>

### 7.635 2026-12-06（控制面板：外框選取、確認才切換、原點、計時進度、亮度 0–31）

**背景**：用家四個修正——(1) 選取區應該是**整個外框**，進入後才亮裏面的框（而家直接選內框）；
(2) 旋鈕只移動選擇，**按確認才真正切換**；用原點表達目前運行模式（選擇中唔好跳走）；
(3) 計時要有**進度條**（跟之前版本）；(4) 亮度**唔係 0–100**，舊 project 是 0–31。

**實作**
- 模式卡（外框）＝可選取單位 `data-edit="mode"`；`.cur`（內框）只在 `sim-editing` 時亮
  （頁面 CSS `.modecard.sim-editing .cur` 琥珀內框）。亮度卡同理（外框 select、內 track 亮）。
- 頁面 script 分 `active`（運行模式）／`cursor`（待選）：
  - 旋鈕只移動 `cursor`；中心輪顯示待選、**原點（mint）留在 active 模式嗰行**（前／後行都會顯示）；
  - footer 提示「現在：X · 確認切換」；
  - 確認（`simCommit`）才 `active = cursor`，原點移到新行；返回（唔 commit）＝取消選擇。
- 模擬器新增 `window.simEnter/simCommit` hook（`simAdjust` 只改待選值）。
- 計時卡加回進度條（60%）。
- 亮度改 0–31：預設 20 / 31，旋鈕 ±1，bar 按比例；列表版同步（20 / 31）。
- 9 頁 320×240 無溢出；文件／assets 更新（含選擇中截圖）。

**驗證**
- 輪式：焦點「模式」（外框 mint）→ 確認（外框＋內框琥珀）→ 旋鈕（Sweet Rain→Ember；原點
  仍在 Sweet Rain、footer 現在：Sweet Rain）→ 確認（原點移到 Ember）→ 完成。
- 亮度：20 / 31 → 確認 → 旋鈕 → 21…31（bar 同步）。9 頁全部 320×240。
- WebMaster pytest 309 passed, 1 skipped；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-636"></a>

### 7.636 2026-12-06（控制面板收斂：內框唔變色、去「執行中」、灰→綠點、點統一左邊）

**背景**：用家三個修正——
(1) 模式選完之後，內框唔需要再改顏色（外框已經表示切換，能力已足夠）；
(2) 「執行中」chip 仍然跟住選擇走，好跳脫；而且綠點唔是人人都有——應該全部預設灰色、
    選中才變綠，咁就唔需要「執行中」字；
(3) 上下移動時綠點一時在文字左邊、一時在右邊。

**實作**（`renderdock-glass/pages/control.html`）
- 移除 `.modecard.sim-editing .cur`／`.bcard.sim-editing .track` 內框變色；只剩模擬器外框環。
- 移除中心行「執行中」chip；綠點即係「已選中（運行）模式」。
- 三行（前／中／後）都固定喺**文字左邊**一粒 `.dot`：預設 `#3d4450` 灰，`active` 那行 `.on` 綠；
  點用固定尺寸，唔會因為隱藏／出現而令文字左右跳。
- 旋鈕只移 `cursor`；綠點跟 `active`；確認 `active=cursor` 後綠點移到新行；footer 選擇時顯示
  「現在：X · 確認切換」。
- 計時卡高度 38→42、`.track` 加 `flex:0 0 auto`（之前 flex 收縮成 0，進度條睇唔到）。
- 9 頁 320×240 無溢出；文件／assets（正常＋選擇中截圖）更新。

**驗證**
- 正常：Aurora 灰／Sweet Rain 綠／Ember 灰、無「執行中」chip、計時進度條 4px 可見。
- 選擇中：游標移到 Ember（中心）、Sweet Rain（上一行）綠點、footer 現在：Sweet Rain；
  確認後綠點移到 Ember；返回取消。
- WebMaster pytest 309 passed, 1 skipped；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-637"></a>

### 7.637 2026-12-06（控制面板排版：文字等長居中、點對齊；亮度逐格 31 格）

**背景**：用家兩個細節——
(1) 因為完全居中，模式文字長短唔一，點的左右位置會跟住變；要求先量度所有文字，
    補到一樣長度再居中（點排成同一垂直線）；
(2) 亮度要用「一格一格」的設計（旋鈕一格一格調）。

**實作**（`renderdock-glass/pages/control.html`）
- 模式三行（前／中／後）用同一個 `.wcell`（寬度由 JS 量度最長模式名＋dot/gap/padding 計算，
  設 CSS 變數 `--wcell`，clamp 150–230px）；dot 固定左邊、label `flex:1;text-align:center`，
  三粒點量到同一 x（實測 96/96/96px）。
- 外層透明邊框對齊中心行（1px border）避免 1px 偏差。
- 亮度改 **31 格 segmented**（0–31，每格＝旋鈕一步）：`#bSegs` 由 JS 建 31 個 `i`，
  `on` 亮綠、其餘灰；數值仍然顯示 `20 / 31`。
- 亮度卡高度 36→38；計時進度條保留。
- 9 頁 320×240 無溢出；assets（正常／選擇中截圖）更新。

**驗證**
- 量度：三粒 dot left 都是 96px；label 起點 110/111/110（≤1px）。
- 亮度：31 格、亮 20 格；旋鈕 ±1 逐格加減。
- 選擇中：游標 Ember、Sweet Rain 綠點、footer 現在：Sweet Rain；確認後綠點移 Ember。
- WebMaster pytest 309 passed, 1 skipped；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-638"></a>

### 7.638 2026-12-06（模式輪回復半弧形：透視收縮＋中心半圓 pill）

**背景**：用家指把欄寬統一後，模式輪變成「一條直板」，失去中間聚焦的半弧形體驗。

**實作**（`renderdock-glass/pages/control.html`）
- `.wheel` 加 `perspective:420px`；上下行 `.wrow.p/.n` 用 `rotateX(±24deg) scale(.9)`＋
  `opacity:.62`，中心行 `.wrow.c` 不動 → 視覺上係圓筒／半弧形，中心聚焦。
- 中心行 pill 由 `border-radius:11px` 改 **23px**（半圓端），配合透視更似 iOS 選取器。
- 上下行加入漸變遮罩（10px），加強捲入感；上下行的點縮到 5px、中心 8px，保留「點在左邊」。
- 點仍然由量度欄寬定位（中心 96px、上下約 102px，因縮放自然向中心靠攏＝弧形），
  唔會再左右亂跳。
- 9 頁 320×240 無溢出；assets（正常／選擇中）更新。

**驗證**
- 1x：中心 Sweet Rain pill（mint 亮）、Aurora/Ember 縮小變暗並向中心收；外框選取環正常。
- 選擇中：游標 Ember、Sweet Rain 綠點（上一行）、footer 現在：Sweet Rain；確認後綠點移 Ember。
- WebMaster pytest 309 passed, 1 skipped；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-639"></a>

### 7.639 2026-12-06（模式輪＝真 iOS 日期輪：中間大、上下細；取消膠囊改貫穿漸變帶）

**背景**：用家澄清「半弧」不是選框的圓角，而是 iOS 日期元件那種**中間大、上下細**的輪；
因為中間大，它的點應該向外一點、上下點向內一點。上一版把文字硬對齊令點也對齊，變得死板。
另外綠色的膠囊框可以不要（限制左右空間），改用**左右貫穿的淺色漸變**會更一體。

**實作**（`renderdock-glass/pages/control.html`）
- 移除 `--wcell` 量度／共同欄寬；三行改為內容置中：中心 label 17.5px bold、上下 8.5px；
  中心點 9px、上下點 4.5px。因為中心內容更闊，中心點自然向外，上下點向內——形成弧。
- 取消綠色膠囊（`.cur` 背景／邊框）；中心行用 **左右貫穿** 的橫向漸變帶
  `linear-gradient(90deg, transparent, #3ddc9712 20%, #42c2ff10 50%, …)`，兩邊 bleed 出 card。
- 保留上下行 `rotateX(±16deg) scale(.86)`、opacity .55 同 8px 漸變遮罩（更似 iOS 輪）。
- 確認／待選行為不變（綠點跟 active、確認才切換；亮度 31 格、計時進度條）。
- 9 頁 320×240 無溢出；assets（正常／選擇中）更新。

**驗證**
- 點位置：中心約 103px、上下約 143px（1x，弧形收攏）；中心字 17.5px、上下 8.5px。
- 中心漸變帶左右貫穿 card；無膠囊邊框。
- 選擇中：游標 Ember、Sweet Rain 綠點、footer 現在：Sweet Rain；確認後綠點移 Ember。
- WebMaster pytest 309 passed, 1 skipped；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-640"></a>

### 7.640 2026-12-06（維持 iOS 弧形＋點唔再被文字長度推走）

**背景**：用家滿意中間大、上下細的 iOS 弧形，但指文字長度仍會影響原點位置（之前試過
統一欄寬但變成死板直線；今次要在**保留弧形**的前提下解決文字長短推走點的問題）。

**實作**（`renderdock-glass/pages/control.html`）
- 每個**行大小**各自量度最長模式名：中心用 17.5px bold、上下用 8.5px，計出兩個固定欄寬
  `--wcell-c`（約 129px）／`--wcell-s`（約 84px），套落 `.wcell.c/.s`。
- dot 在固定欄寬內左邊、label `flex:1` 置中：**換唔同模式名，點位置都唔變**；
  而中心欄闊過上下欄 → 中心點仍自然向外、上下點向內（弧形保留）。
- 中心大字、上下細字、`rotateX(±16deg) scale(.86)`、貫穿漸變帶、無膠囊全部保留。
- 9 頁 320×240 無溢出；assets（正常／選擇中）更新。

**驗證**
- 連續轉 4 次模式，量三粒點 left 都固定（132/101/132，1x）；文字由 Aurora→Sweet Rain→…
  點都唔會左右跳。
- 弧形仍在：中心點 101、上下 132（中心向外約 31px）。
- 選擇中：游標 Ember、Sweet Rain 綠點、footer 現在：Sweet Rain。
- WebMaster pytest 309 passed, 1 skipped；ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-641"></a>

### 7.641 2026-12-06（模式輪加輕微滾動動畫；點固定唔郁）

**背景**：原點位置已固定，用家希望上下撥動時加少少動畫，令切換有輪式手感。

**實作**（`renderdock-glass/pages/control.html`）
- 撥動模式（`simAdjust("mode", ±1)`）時，`.wheel` 加 `roll-up`／`roll-down` class：
  `.wcell` 內容由 ±5px 輕微滾入＋淡出→淡入，`160ms ease-out`；190ms 後移除 class。
- 內容滾動、**點保持原位**（`.dot` 唔喺動畫範圍）；中心點變綠時加 `dotPulse 280ms`。
- 亮度、計時、佈局不變；9 頁 320×240 無溢出。

**驗證**
- 撥動後 40ms：`.wheel` = `wheel roll-up`，三個 `.wcell` 各 1 個 animation；260ms 後 class 已移除。
- 靜態版面同尺寸不變（240px）；WebMaster pytest 309 passed, 1 skipped；
  ui_spec 11 pages 0 err、page pack OK、baseline 一致。
- 未改 firmware、未翻譯去 `ui_design/pages`、未上板。

<a id="7-642"></a>

### 7.642 2026-12-06（實機 Control-Panel-F：MAC／UI 熱載入／配對現況盤點）

**背景**：用家要求把現在畫面放進連接中的機器、記下 MAC，並先檢查配對與取模式邏輯。

**實機**（esptool＋NC4 實讀）
- ESP32-S3 **Control-Panel-F**、`/dev/cu.usbmodem11401`、**MAC `68:EE:8F:41:98:30`**、
  cid `0x9830`、fw `0ed125c`／app `4dcfc745`、16 MB flash、ST7789 320×240、11 頁 light theme。
- 記錄在 `docs/03_notes/control-panel-f-device-2026-12-06.md`。

**把 RenderDock 控制面板上屏（FAT 熱載入）**
- 翻成 LVGL spec（`ui_design/targets/renderdock-glass/fw/control_panel.json`，唔入 build），
  經 WebMaster 檔案 API 上傳 `/ui/pages/control_panel.json`（實際 `/data/ui/...`）＋
  `/ui/start`=control_panel，再 reboot。
- 結果：`display.ui={page:"control_panel", src:"fat", reloads:1, errors:0}` —— 已由 FAT 載入上屏。
- 限制：spec 冇 iOS 輪式動畫；`disp.brightness` 實機 0–100（設計稿 0–31）；`nav=0`
  （模式列 label 未入焦點、slider 未有 edit 行為）。

**配對／取模式盤點**
- ✅ 0x100D/0x100E 發現（抖動＋去重）、0x1016 SET_MASTER（NVS master_cid＋套 decoder）、
  0x3101/0x3102 模式清單。
- ❌ 0x3107/0x3108 模式細節；❌ 配對語意（0xFFFF 解除／雙邊對稱／0x1101 驗證／衝突政策）；
  ❌ 配對 UI。
- 參考：`mp_Net-Core` 的 `net_actions.py`／`remote.py`／`todo/04`、`todo/05`（107 tests）。

**驗證**
- MAC 由 esptool `read_mac` 實讀；reboot 後 `up_s` 重設、UI 由 FAT 載入。
- WebMaster pytest 未受影響（純文件／設計稿）；ui_spec／page pack／baseline 照跑。
- 未改 firmware、未 flash、未上板。

<a id="7-643"></a>

### 7.643 2026-12-06（實機操作改用網頁 API：0x100D 取 MAC，免 esptool）

**背景**：用家指可以直接用 WebMaster 的網頁 API 執行，權限需求更少。

**實作／驗證**
- MAC 改用 `POST /api/cmd {"cmd":"0x100D","payload_hex":"01ffff000000","expect":["0x100E"]}`
  → 解 `0x100E`：cid `0x9830`、role=slave、MAC **`68:EE:8F:41:98:30`**（同 esptool 一致）。
- 其餘操作本來已係 HTTP API：`/api/connect`、`/api/status`、`/api/file`（頁面上傳）、
  `/api/reboot`。只有 WebMaster **程序本身**需要序列埠權限。
- 文件：`docs/03_notes/control-panel-f-device-2026-12-06.md` 加「MAC／身份：只用網頁 API」。

<a id="7-644"></a>

### 7.644 2026-12-06（兩塊實機配對實驗：discovery 0x100D／SET_MASTER 0x1016／解除）

**背景**：用家新增第二塊 ESP（SuperMini）作配對實驗場景，要求測試配對效果。

**做法**
- 兩塊板都重燒 `fw 9064b16`、**tests（IDs 0,1,2）＋WiFi** 映像（ESP-NOW 測試指令在 NC_TEST_ALLOW_2）。
- CP（Control-Panel-F，cid 0x9830，MAC 68:EE:8F:41:98:30）用 **bare（無 display）**：
  有 display＋WiFi 時 heap 只剩 ~16 KB，ESP-NOW init 會 timeout；bare 後 ~122 KB，init OK。
- SM（SuperMini，cid 0x52E4，MAC b4:3A:45:AD:52:E4）bare tests。
- 全部經 WebMaster HTTP API（0xF028 init ch1／0xF029 送 frame／0xF02A stats），冇用 esptool。

**結果（真機無線）**
- `0x100D` 由 CP 送出 → SM 收到並回 `0x100E`（cid 0x52E4、role slave、MAC b4:3a:45:ad:52:e4）；
  兩端 peers=1、hello 持續增長。
- 定向 `0x1016`（master=0x9830）→ 之後 SM 的 `0x1102` 回覆**位址變成 0x9830**（master 單播）；
  未配對時是 FFFF 廣播 → **配對效果可觀察**。
- 定向 `0x1016 FFFF` 解除 → 回覆位址回 FFFF → **可逆**。

**注意**
- 詳細 frames／hex 記錄在 `docs/03_notes/pairing-lab-2026-12-06.md`。
- CP 目前係 bare（冇畫面）；要「UI＋WiFi」同時存在，需再處理 LVGL／WiFi 的 internal heap 預算。
- 未改 firmware source；只燒測試映像。

<a id="7-645"></a>

### 7.645 2026-12-06（實機控制面板排版修正：字型變大後的重疊／裁切）

**背景**：用家指實機畫面同模擬器差很遠，主要是位置／大小／比例重疊。

**原因**
- 翻譯稿沿用 HTML 的細位（6.5–15.5px），但裝置只有 **16px 中文字**＋Montserrat 12/16/22/28；
  字一放大，原本貼邊的 row／bar 就互相壓住、底部被裁。
- 例如：模式卡 prev row 同中心 band 重疊、next row 超出卡片；計時卡 00:30（numL）壓住進度條。

**修正**（`ui_design/targets/renderdock-glass/fw/control_panel.json`）
- 模式卡 h104：模式標題 y6、prev y22、中心 band y40 h42、next y84（全部留 ≥4px 字高）；
  計數 `2 / 4` 移入 x250 避免出界。
- 計時卡 h46：00:30 改 numM、進度條 y40（不再壓字）。
- 亮度卡 h40：slider y24，label/value y4–5，全部留在卡內。
- CP 重燒 **release display**（無 tests／WiFi）令頁面可上屏；FAT `/ui/pages/control_panel.json`
  上傳新版，reboot 後 `page=control_panel, src=fat, errors=0`。
- 注意：`nav=0`（模式列仍係 label、slider 未入 nav）；頁面「真機硬件操作」送 0x1401 有到板，
  但 UI 未有 focus/事件，下一步要加 nav／action。

**驗證**
- 版面用 320×240 近似 render 檢查（無重疊）；實機 `display.ui` errors=0。
- pytest 309 passed；ui gates 不涉 build。
- 未改 firmware source；CP 暫時係 release display（WiFi 配對實驗要再燒 tests 版）。

<a id="7-646"></a>

### 7.646 2026-12-06（回到預設雙版面：左 LVGL JS 模擬器、右 HTML 設計）

**背景**：用家要求按預設計劃，一邊 LVGL 模擬器（JS 版）、一邊 HTML 版。

**工具**
- 由 `c9a0d44` 還原三個靜態檔：`static/index.html`、`static/js/78-lvfont.js`、
  `static/js/79-lvgl.js`；快取版號 `v=20261206lv1`。
- 版面：左邊 `#lvglScreen`（canvas 640×480 backing，320×240 邏輯，載入 `.bin` 字型）＝
  **LVGL JS 模擬器**；右邊 `#lvglPreviewFrame`＝**HTML 設計目標**（RenderDock）。
- 注意：左邊是 **JS 重新實作的 LVGL widget 子集**（canvas + binfont），**唔係真正 LVGL／WASM**；
  同實機仍有差異，但同一份 ui JSON／座標／字型，比 HTML 接近。

**頁面**
- 把翻譯稿（`ui_design/targets/renderdock-glass/fw/control_panel.json`）載入
  `ui_design/pages/control_panel.json`，左邊模擬器直接顯示同一頁；右邊 HTML 控制面板對照。
- `ui_spec check` 11 頁 0 err、page pack OK；baseline 已更新（embedded control_panel 改為翻譯稿）。
- 左邊 footer 仍顯示「焦點 —」＝ `nav=0`（模式列 label／slider 未入 nav），四個操作未有著力點。

**截圖**：`docs/assets/tool-lvgl-html-2026-12-06.png`。

<a id="7-647"></a>

### 7.647 2026-12-06（還原「設計項目」頂欄＋LVGL/HTML 雙版面；開源 LVGL JS 調研）

**工具**
- 在 LVGL Studio 頂部加回「設計項目」下拉 `#lvglProjSel`＋「＋ 項目」`#lvglProjAdd`；
  與右邊 HTML 設計的項目切換同步（`selectTarget`）；原本 c9a0d44 已有的
  新增／刪除項目、新增／刪除分頁、設為主控畫面按鈕全部仍在。
- 版面維持：左 `#lvglScreen`（LVGL JS canvas）、右 `#lvglPreviewFrame`（HTML 設計）。
- 截圖：`docs/assets/tool-lvgl-html-projbar-2026-12-06.png`。

**開源 LVGL JS 調研（未接入）**
- `lvgl/lv_web_emscripten`：官方 Emscripten port，真 LVGL→WebAssembly；要 emsdk 自行 build。
- `espressif/esp-claw` `tools/lua_lvgl_web_sim`：已 build 的 LVGL 9.5 wasm（Lua API），可省 build。
- `lvgl/lv_binding_js`：真 LVGL 的 JS binding（QuickJS／txiki，React 式 API），非瀏覽器 wasm。
- `@richardmcquiston01/lvgl-simulator`：純 TS 重新實作，唔係真 LVGL。
- 結論：要「真 LVGL」就要 build／接 wasm（官方 lv_web_emscripten 或 esp-claw 預編），
  不是 drop-in JS 檔；下一步再揀路線。

**驗證**
- 版面 reload 後兩個 pane 正常、項目下拉可切 RenderDock；pytest 309 passed, 1 skipped。
- 左邊 `nav=0` 仍未解（四操作未有 focus 對象）。

<a id="7-648"></a>

### 7.648 2026-12-06（真 LVGL WebAssembly：emsdk＋官方 port 已 build／驗證）

**背景**：用家選定路線 1（官方 lv_web_emscripten，真 LVGL wasm），要求開始。

**已完成**
- 安裝 emsdk **7.0.3**（`~/emsdk`）；`emcc --version` OK。
- Clone `lvgl/lv_web_emscripten`，LVGL submodule pin 到 **v9.6.0**（同 firmware）。
- 修正 build：關 LOTTIE／VECTOR_GRAPHIC／THORVG，移除 `lvgl_thorvg`；
  關 `SINGLE_FILE`（single-file base64 wasm decode 失敗）。
- Build 成功：`index.js` 360K、`index.wasm` 1.5M；瀏覽器實跑 LVGL v9.6.0 Widgets demo。
- 截圖 `docs/assets/lvgl-wasm-demo-2026-12-06.png`；重現步驟
  `docs/03_notes/lvgl-wasm-simulator.md`。

**未做（下一步）**
- 自訂 `sim_main.c`：320×240、讀 `ui_design` JSON、載入 `zh_hant_16.bin`、rotary/confirm 輸入。
- 接入 WebMaster 左 pane；先做 `control_panel` 一頁 proof。

**驗證**
- `emcc --version` → 7.0.3；wasm demo 畫面正常（非 JS 重寫）。
- 未改 repo firmware；build 全部在 `/tmp/lv_web_emscripten`。

<a id="7-649"></a>

### 7.649 2026-12-06（真 LVGL wasm 已接入 WebMaster 左 pane；control_panel 上畫）

**已完成**
- `sim_main.c`：SDL 320×240、cJSON 讀 page JSON、建 obj/label/slider/bar、
  載入 `zh_hant_16.bin`／`icons_16.bin`、SDL mouse/keyboard 入 group。
- 打包 `control_panel.json`＋字型做 `index.data`；build 出 `index.js` 371K、`index.wasm` 1.4M。
- 產物放入 `web_tools/webmaster/static/wasm/lvgl/`；WebMaster 左 pane 加
  `<iframe id="lvglWasmFrame">`＋「真 LVGL」切換（可切回 JS canvas）。
- 實機頁面（control_panel）在真 LVGL 9.6 wasm 內正常顯示：標題／模式卡／亮度 slider／計時卡。
- 截圖 `docs/assets/lvgl-wasm-in-webmaster-2026-12-06.png`；
  重建步驟 `web_tools/wasm/README.md`、source `web_tools/wasm/sim_main.c`。

**未做（下一步）**
- 左 pane 的 page 選擇／項目切換未通知 wasm（page 固定 control_panel）。
- rotary／confirm／back 未接 LVGL group；slider 值綁定／主題切換未做。
- 右邊 HTML 項目預設仍 A股；要同步 RenderDock（手動切）。

**驗證**
- pytest 309 passed, 1 skipped。
- 真 LVGL wasm 在 WebMaster iframe 內實際畫出我們的 control_panel JSON（非 JS 重寫）。

<a id="7-650"></a>

### 7.650 2026-12-06（wasm 左 pane：頁面切換＋四操作可用）

**已完成**
- wasm 打包全部 `ui_design/pages/*.json` 做 `/data/pages/`；新增 C API
  `sim_load_page(id)`／`sim_rotary(delta)`／`sim_confirm()`／`sim_back()`（EXPORTED_FUNCTIONS）。
- WebMaster `#lvglPageSel` 切頁會用 `Module.ccall("sim_load_page", id)` 通知 wasm；
  wasm 未 ready 時自動 retry。
- 四個模擬操作：wasm active 時走 `sim_*`；slider 加入 LVGL group（CLICK_FOCUSABLE）。
  confirm＝進入 edit、rotary＝UP/DOWN 改值、back＝退出 edit。
- 實測：control_panel slider 65 → confirm → rot+ → 66（畫面同時顯示 focus 橙框）。
- 截圖 `docs/assets/lvgl-wasm-controls-2026-12-06.png`。

**仍未做**
- 模式列（label）未入群組，rotary 只聚焦到 slider。
- 右邊 HTML 項目仍預設 A股；項目切換未同步 wasm 頁。
- slider 的「20 / 31」label 未綁值（wasm 內仍是靜態字）。

**驗證**
- ccall debug：confirm→rot+ 值 65→66；UI 按鈕路徑同樣生效（橙框可見）。
- pytest 309 passed, 1 skipped。

<a id="7-651"></a>

### 7.651 2026-12-06（wasm：模式列入 group＋亮度 label 綁定；選模式可見）

**已完成**
- page JSON 加 id：`mode_prev`／`mode_cur`／`mode_next`／`bright_val`；
  slider 加 `min:0,max:31,value:20`（ui_spec 仍 0 err）。
- sim_main.c：mode label 加 `LV_OBJ_FLAG_CLICK_FOCUSABLE` 並入 LVGL group；
  confirm 對 mode 執行 `select_mode()`（選中文字轉白、其餘灰）；
  slider 加 `LV_EVENT_VALUE_CHANGED` → 更新 `bright_val` 文字（`<v> / 31`）。
- sim_load_page 會 reset pointers、loading 後 focus slider。
- 實測：載入 control_panel → confirm（slider edit）→ rot+ ×2 → label 由 `20 / 31`
  變 **`22 / 31`**；另測 rotary 移到 Aurora、confirm 後 Aurora 轉白（選中）。
- 截圖 `docs/assets/lvgl-wasm-mode-bind-2026-12-06.png`。

**仍未做**
- mode label 冇 focus 外框（LVGL label 預設唔畫 outline）；要另外加 style。
- `2 / 4` 計數未跟選中模式更新。
- 項目切換（HTML）未同步 wasm 頁；右邊仍預設 A股。

**驗證**
- ccall debug：confirm→rot+×2 → value 22；畫面 label 同步 22/31。
- `ui_spec check` 11 頁 0 err；pytest 309 passed, 1 skipped；baseline 更新。

<a id="7-652"></a>

### 7.652 2026-12-06（wasm：mode focus 外框＋2/4 計數；項目同步；wasm 版本化避 cache）

**已完成**
- mode label focus 外框：`FOCUSED/DEFOCUSED` 設 `outline_width=2`、綠色；只處理這兩個
  event（之前用 `LV_EVENT_ALL` 會在 DELETE 改 style → wasm OOB crash）。
- `2 / 4` 加 id `mode_count`；`select_mode()` 更新成 `1..3 / 4`。
- 項目同步：`PROJ_PAGE` 映射 `renderdock-glass → control_panel`；
  `selectTarget()` 後自動切左頁＋wasm；`ensureTargets()` 預設選 RenderDock。
- wasm 產物改用版本化檔名 `index_20261206e.*`，iframe src 指新檔；
  避免舊 js 配新 wasm 導致 abort／空白。
- 截圖 `docs/assets/lvgl-wasm-focus-counter-2026-12-06.png`。

**實測**
- rot+ → Aurora 出現綠色 focus 外框；confirm → 計數 `1 / 4`、Aurora 轉白。
- 預設載入 RenderDock＋左 pane control_panel。

**仍未做**
- 右邊 HTML 分頁切換（home/control）未同步 wasm 頁。
- 實機 pixel 對照（下一步）。

**驗證**
- ui_spec 11 頁 0 err；baseline 更新；pytest 309 passed, 1 skipped。

<a id="7-653"></a>

### 7.653 2026-12-06（wasm 與 HTML 分頁雙向同步）

**已完成**
- `applyPreviewPage(pageId)`：右邊 HTML 分頁（home/control/control-list/pixel/lab/network/
  remote/status/settings）→ 對應 firmware 頁（control_panel／pixel_controller／
  pixel_lab_rgb／now_setting／remote／system／settings），同步左 `#lvglPageSel`＋wasm。
- `syncLeftToRight(fwId)`：左邊選頁（pixel_controller 等）→ 反向切右邊 HTML 分頁
  （只限 RenderDock 現有分頁，避免 A股 空白）。
- 實測：右選 Pixel 實驗 → 左變 pixel_controller；左選 pixel_controller → 右變 Pixel 實驗。
- 截圖 `docs/assets/lvgl-wasm-page-sync-2026-12-06.png`。

**仍未做**
- 實機 framebuffer 截圖對照（device 未有 dump 指令）。
- mode 選中只改字色；wheel 中心字／上下行未跟隨。
- control-list 暫時映射 control_panel（列表版未有 firmware 頁）。

**驗證**
- 左右頁 select 值互相跟隨；wasm 畫面同步切頁；pytest 未跑（純 JS；稍後一併）。

<a id="7-654"></a>

### 7.654 2026-12-06（wasm 輪式模式：中心字輪換／計數／dot；runtime ready 修正）

**已完成**
- page JSON：3 個 `●` 加 id（`dot_prev`／`dot_cur`／`dot_next`）。
- sim_main.c：`MODE_NAMES[4]`＋`s_active_mode`；`select_mode()` 依 prev/cur/next 轉 active，
  `apply_wheel()` 更新三個 label（prev/cur/next 文字）、dot 顏色、`n / 4` 計數。
- 實測：rot+ 到 Aurora、confirm → 中心變 **Aurora**、上行 **Tide**、下行 **Sweet Rain**、
  計數 **1 / 4**、中心 dot 綠。
- 修正 wasm 啟動：WebMaster 太早 ccall 會在 runtime 未 init 時 abort（左 pane 空白）。
  C 在 main_loop 前設 `window.__lvready=true`；JS `wasmCall` 只在 `__lvready` 才呼叫，
  否則 retry。版本化檔名 g。
- 截圖 `docs/assets/lvgl-wasm-wheel-2026-12-06.png`。

**仍未做**
- mode label focus 外框只在 focus 時；選中 wheel 後焦點仍在原 label。
- 實機 framebuffer 對照。

**驗證**
- 中心／上下行／計數／dot 全部跟隨；ui_spec 11 頁 0 err；pytest 309 passed, 1 skipped。

<a id="7-655"></a>

### 7.655 2026-12-06（實機視覺修正＋由 HTML 設計開始搬遷 LV 版面）

**背景**：用家實機測試發現「同模擬器完全不一樣、按鈕冇反應」。兩個根因已修。

**Firmware 修正**
- `nc_ui_spec.c apply_obj_style()` 只接受字串 radius，**數字 radius 被忽略** →
  實機卡片／膠囊全部變直角；改為數字直接套用。
- 預設 `pad_all=0`（之前子元素被預設 padding 推歪）＋移除 object scrollable。
- 頁面補 `nav`（`mode_prev/mode_cur/mode_next/bright_sl`），實機 `nav=4`；
  旋鈕可移動焦點、slider 確認入 edit、再轉改值、返回退出。
- 已重燒 CP display release、上傳頁面、reboot；`page=control_panel, src=fat, nav=4, errors=0`。

**HTML → LVGL 搬遷（第 1 步：版面）**
- 依 HTML 控制面板比例重排 LVGL 頁：mode 卡 96、亮度 38、計時 38、
  底部 hint＋heap（`旋鈕選區塊 · 確認調整 · 返回`）。
- 移除 8-digit alpha 邊框色（schema 只收 0xRRGGBB），改 0x3DDC97。
- wasm 重建（index_20261206h.*）；WebMaster 開機時左右都同步去 control 頁。
- 截圖 `docs/assets/lvgl-html-migrate-2026-12-06.png`。

**下一步（未做）**
- Wheel 的 cursor／active 兩態、roll 動畫（HTML 版有）。
- 亮度 31 格 segments（HTML）vs LVGL 連續 slider（firmware 0–100）。
- HTML 漸變／玻璃陰影（LVGL 無 gradient，只能近似）。

**驗證**
- 實機 ui `nav=4, errors=0`；wasm 畫面同步新版面；pytest 309 passed, 1 skipped；
  ui_spec 11 頁 0 err；baseline 更新。

<a id="7-656"></a>

### 7.656 2026-12-06（HTML→LV 第 2 步：漸變／陰影／透明度／12px 中文字／31 格亮度）

**背景**：用家指模擬器（左）同 HTML（右）只有六成似，漸變／選取效果未做出。
逐項找 LVGL 對應元件搬遷。

**LVGL 元件對應（已實作 firmware＋wasm host）**
- 漸變：`bg_grad_color`＋`bg_grad_dir`（hor／ver）→ style `bg2`／`grad`
- 半透明：`bg_opa`（style `opa`）、`border_opa`
- 玻璃陰影：`shadow_width/color/opa/ofs_y`（style `shadow*`）
- 小字：新增 **`zh_s` 12px binfont**（`lv_font_conv --range 0x20-0x7E`＋HTML 字集，
  `ui_design/fonts/zh_hant_12.bin` 15K；project.json fonts 加 role）

**版面／效果**
- 標題、模式／亮度／計時、運行中、footer 改用 `zh_s`；center 模式字改 numM。
- 模式 dot 由「●」字改 **7–9px 圓形 obj**（同 HTML 一樣大小）。
- 中心帶改用 hor 漸變、無邊框；卡片加 `opa=204`＋`border_opa=20`＋陰影。
- 計時「倒數中」改成藍色 chip obj。
- 亮度改 **31 格 segment obj**（id `seg_0..30`）；wasm `update_segments()` 跟 slider 值
  實時上色（實測 confirm→rot+ ×2：20→22 格、label 22/31）。
- 背景加兩層全屏漸變 obj 近似 HTML radial gradient。
- wasm 重建 `index_20261206l.*`；截圖 `docs/assets/lvgl-html-migrate2-2026-12-06.png`。

**仍然做唔到／未做**
- LVGL 冇 CSS radial gradient／perspective 3D／backdrop blur；只能線性漸變近似。
- Wheel cursor／active 兩態＋roll 動畫（HTML 有）未搬。
- **firmware 未載入 zh_s**（未知 role 會 fallback zh 16）；實機要再 build 一次。
- 實機 segments 未會跟 slider 更新（wasm 已做）。

**驗證**
- ui_spec 11 頁 0 err（3 字型）；page pack OK；baseline 更新；pytest 309 passed, 1 skipped。

<a id="7-657"></a>

### 7.657 2026-12-06（依用家回饋修中心選取帶／移除 footer／對齊）

**用家回饋**
- 中心選取位置應係「長條形、差唔多去到底」，唔係半弧形框。
- 漸變應該中間最亮、越往邊緣越暗。
- 最底層「旋轉按鈕區／確認調整返回／90 多 K」唔需要顯示，騰空間。
- 很多東西對唔準、歪歪斜斜。

**修正**
- 中心帶改成 **x=8、w=288（卡闊 296）長條 pill**，移除邊框；
  用 48 條無 id 的垂直 obj（x=40 起、每條 5px）做 **中間亮、兩邊暗** 的漸變，
  外層 pill 保留圓角，避免方角。
- 移除底部 footer（hint＋heap 98K）；卡片重新分配高度：
  mode y30 h104、亮度 y138 h40、計時 y182 h40，底部留 18px。
- prev／next dot 同 label 統一 x（110／126）；中心 dot x18、字 x36；
  header／chip／value 基線對齊。
- wasm 重建版本 p；截圖 `docs/assets/lvgl-html-migrate3-2026-12-06.png`。

**仍未做**
- 48 條 strip 係離散步進，近看仍有輕微 banding；LVGL 冇 radial gradient。
- firmware 未載 zh_s／segments 同步；實機頁未上傳最新版。
- wheel cursor/active 兩態＋roll 動畫。

**驗證**
- ui_spec 11 頁 0 err；page pack OK；baseline 3 字型；pytest 309 passed, 1 skipped。

<a id="7-658"></a>

### 7.658 2026-12-06（文字／chips 上下左右置中；align=center 支援）

**用家回饋**：運行中／倒數中／中心模式字偏左上，HTML 應該上下左右置中。

**修正**
- UI 頁新增 `align:"center"`（＋`dx`／`dy`）語意；firmware `nc_ui_spec.c` 同 wasm
  `sim_main.c` 都支援 label／obj 用 `lv_obj_align(LV_ALIGN_CENTER, dx, dy)`。
- `運行中`／`倒數中` chip 文字改 align center（水平＋垂直都由 LVGL 對齊）。
- 中心模式字 align center（dy=6，對中心帶）；prev／next 字 align center（dy=-28／36）；
  dot 用 align center＋dx 對應（prev/next dx=-40、cur dx=-64）。
- 中心帶維持 48 條漸變 strip（中間亮、邊緣暗、長條 pill）。
- 截圖 `docs/assets/lvgl-html-align-2026-12-06.png`。
- firmware 已 compile 過（release display）；未上傳新頁／未重燒。

**仍未做**
- 中心字用 object 對齊而非固定 cell，不同字寬時左右位置會有些微差異（HTML 用固定 cell）。
- strip 仍有輕微 banding；LVGL 冇 radial gradient。
- firmware 未載 zh_s／segments 同步；實機頁仍是舊版。

**驗證**
- ui_spec 11 頁 0 err；baseline 3 字型；pytest 309 passed, 1 skipped；firmware build OK。

<a id="7-659"></a>

### 7.659 2026-12-06（wasm 兩層操作：選區塊 → 入 edit → 旋鈕調整 → 確認／返回）

**用家回饋**：而家只可以在模式中選擇，唔係開頭設計的一層一層操作。

**實作（wasm sim_main.c）**
- 新增 state machine：`s_section`（0=mode、1=brightness）、`s_edit`、
  `s_cursor_mode`（轉住睇）、`s_active_mode`（確認後生效）、`s_bright`。
- 頁面加 card id：`mode_card`／`bright_card`。
- Level 0（選區塊）：rotary 切 mode／brightness 卡片，綠色 outline。
- confirm 進入 edit：該卡轉琥珀色 outline；mode 入 edit 時 cursor=active。
- Edit 內：
  - mode：rotary 改 cursor（wheel 中心字跟 cursor，dot 指示 active）；
    confirm 提交 active=cursor 並退出；back 取消（cursor 回 active）。
  - brightness：rotary 改 0–31（label＋31 格 segments 同步）；confirm 退出；back 退出。
- 移除 LVGL group focus 路徑，改由 state machine 控制（避免一次過在 label/slider 間跳）。
- wasm 版本 r；截圖 `docs/assets/lvgl-hierarchy-2026-12-06.png`。

**仍未做**
- **firmware 仍然用 flat nav**（mode_prev/cur/next/bright_sl 逐個 focus），未搬兩層 state machine。
- wheel roll 動畫、fixed-cell 精準對齊。

**驗證**
- 實測：初始 mode 卡綠框 → rot+ 轉 brightness 卡 → confirm 琥珀框（edit）→
  rotary 改值；層級正確。
- ui_spec 11 頁 0 err；pytest 309 passed, 1 skipped；baseline 更新。

<a id="7-660"></a>

### 7.660 2026-12-06（更豐富漸變＋wheel roll 動畫）

**用家回饋**：漸變係咪只能這樣？亮度／時間有少許漸變；上下選取可否加小動畫。

**實作（wasm）**
- 模式中心帶加一層 `bg 0x3DDC97 → bg2 0x42C2FF`（hor、opa 16）的綠→藍薄漸變，
  疊在 48 條亮度 strip 上，令選取帶有顏色變化。
- 計時進度 fill 由純藍改 **綠→藍橫向漸變**（`bg/bg2/grad`）。
- 31 格亮度 active 顏色改成 **綠→青藍插值**（越右越藍），非單色。
- Wheel edit 時 rotary 觸發 **roll 動畫**：prev/cur/next 三個 label 由 ±6px
  translate_y ease-out 返 0，160ms（`lv_anim`）。
- 兩層操作（section → edit）上一輪已做；此輪只加視覺。
- wasm 版本 s；截圖 `docs/assets/lvgl-grad-anim-2026-12-06.png`。

**限制**
- LVGL 只有線性兩色漸變；radial／多 stop／blur 仍要做近似。
- 動畫只在 wasm；firmware 未搬（實機仍 flat nav／無 roll）。

**驗證**
- mode edit：rot+ 後中心 Ember、上行 Sweet Rain（dot 綠＝active）、3/4、琥珀框。
- ui_spec 11 頁 0 err；pytest 309 passed, 1 skipped；baseline 更新。

<a id="7-661"></a>

### 7.661 2026-12-06（中心選取帶改貼邊方形、漸變回到卡底色）

**用家回饋**：中心選取帶而家係膠囊半圓；想要**貼邊方形**、漸變最終回到
卡片底色（唔係只有半透 overlay）。

**修正**
- 移除 pill／圓角／半透 overlay；改成 **59 條 5px 垂直 obj**，由 x=0 到 x=295
  （卡片闊 296，貼邊）。
- 顏色由卡片底色 `0x121722` → 中心 `0x223A30` → 再回 `0x121722`，全部 `opa=204`
  （同卡片一致），做到「邊緣＝底色、中心最亮」。
- 方角會被 mode card 的 `radius 12 + clip_corner` 裁成卡片圓角（wasm 已設 clip_corner）。
- wasm 版本 t；截圖 `docs/assets/lvgl-band-square-2026-12-06.png`。

**限制**
- 59 條離散 strip，近看仍有輕微 banding；LVGL 冇 radial gradient。
- 實機 firmware 未設 clip_corner，方角 strip 可能突出圓角卡邊（下次一齊修）。

**驗證**
- 中心帶貼邊、無半圓端；邊緣顏色同卡底一致；ui_spec 11 頁 0 err；
  pytest 309 passed, 1 skipped；baseline 更新。

<a id="7-662"></a>

### 7.662 2026-12-06（圓點加入 roll＋pulse 動畫）

**用家回饋**：文字跳動 OK，但圓點仍然好硬，想加動畫。

**實作（wasm sim_main.c）**
- `roll_wheel()` 原本只 animate prev/cur/next 三個 label；現在同時 animate
  `dot_prev`／`dot_cur`／`dot_next`，同樣 ±6px translate_y、160ms ease-out。
- 中心點額外 **pulse**：`transform_scale_x/y` 由 256（1×）→300（約 1.17×），
  90ms 放大＋130ms reverse 返 256，令選中點有「彈一下」感覺。
- 文字同圓點現在同步滾入，不再一個動一個硬。
- wasm 版本 u；截圖 `docs/assets/lvgl-dot-anim-2026-12-06.png`。

**限制**
- 動畫仍只在 wasm；firmware 未搬。
- 螢幕截圖看不到動態，需要實際操作睇 roll／pulse。

**驗證**
- mode edit rot+ 後：中心 Ember、active dot（Sweet Rain）綠、3/4、琥珀框；
  dot 動畫完結後尺寸正常（256）。
- pytest 309 passed, 1 skipped（純 C/wasm 改動）。

<a id="7-663"></a>

### 7.663 2026-12-06（最外層綠色選擇框加動畫）

**用家回饋**：外層綠色選擇框想加動畫，外面範例有好看的動畫。

**實作（wasm sim_main.c）**
- `focus_sections()` 由即時改寬改為 **180ms ease-out 寬度動畫**（0↔2／edit 3）。
- 選中卡片加 **呼吸 pulse**：outline_opa 140↔255、700ms 一去一回、
  `LV_ANIM_REPEAT_INFINITE`。
- 切換區塊時先 `lv_anim_delete` 舊寬度／opacity 動畫，避免衝突；取消 focus 時 opa 復 255。
- 顏色：普通 focus 綠 `0x3DDC97`、edit 琥珀 `0xF5A83C`（同前）。
- wasm 版本 v；截圖 `docs/assets/lvgl-focus-anim-2026-12-06.png`。

**限制**
- 動畫只在 wasm；firmware flat nav 未搬。
- 靜態截圖見不到呼吸效果，要實際切換區塊觀察。

**驗證**
- 切 mode ↔ brightness：舊框寬度收、新框寬度展；focus 框 opacity 呼吸。
- pytest 309 passed, 1 skipped。

<a id="7-664"></a>

### 7.664 2026-12-06（選擇框改成「飛過去」的單一浮動框）

**用家回饋**：切換區塊時不要直接跳，要慢慢變形／飛過去。

**實作（wasm sim_main.c）**
- 新增單一 `s_focus_frame`：`lv_layer_top()` 上的一個透明 obj，border 2px、radius 12。
- 切換 mode／brightness 時，frame 對 **x／y／width／height** 四條 anim
  （240ms、ease-in-out）由舊卡飛到新卡並變形，唔再係兩張卡各自 outline。
- Edit 時 frame 變琥珀 3px；普通 focus 綠 2px。
- Frame 保留 **border_opa 140↔255 呼吸**（700ms 來回、無限）。
- Page load 時 frame 直接定位 mode 卡（不動畫），避免第一次飛入。
- wasm 版本 w；截圖 `docs/assets/lvgl-flying-frame-2026-12-06.png`。

**限制**
- 只在 wasm；firmware 仍 flat nav／per-card outline。
- 飛行動畫靜態截圖見不到，要切換區塊觀察。

**驗證**
- rot+ 由 mode 切 brightness：綠色框由 mode 卡飛到 brightness 卡並變形。
- pytest 309 passed, 1 skipped。

<a id="7-665"></a>

### 7.665 2026-12-06（飛框 easing 改 back，加入中間加速感）

**用家回饋**：飛框太平滑，中間應該有速度變化，感覺更順。

**修正**
- `place_focus_frame()` 四條 x/y/w/h anim 由 `lv_anim_path_ease_in_out`
  改 **`lv_anim_path_custom_bezier3`＋`LV_ANIM_SET_EASE_OUT_BACK`**
  （cubic-bezier 0.34,1.56,0.64,1）；時間 240→**260ms**。
- 效果：起步加速、中段衝過少少（overshoot）、末段回彈 settle，唔再等速咁平。
- wasm 版本 x；截圖 `docs/assets/lvgl-flying-ease-2026-12-06.png`。

**限制**
- 只在 wasm；firmware 未搬。
- Back overshoot 可能短暫超過目標 2–4px，屬預期彈性感；如果覺得太彈可改
  `EASE_OUT_CUBIC` 或降低 y1。

**驗證**
- rot+ 切 brightness：綠框飛到 brightness 卡並變形，settle 後位置正確。
- pytest 309 passed, 1 skipped。

<a id="7-666"></a>

### 7.666 2026-12-06（文字／圓點 roll 同 pulse 改用 back easing）

**用家回饋**：文字選擇跳動動畫也要像飛框一樣有速度變化，現在仍有太平滑的問題。

**修正**
- `roll_wheel()` 的 label／dot roll：±6→**±7px**、160→**190ms**、
  `ease_out` → **custom bezier3＋EASE_OUT_BACK**（0.34,1.56,0.64,1）。
- 中心 dot pulse：reverse 130→140ms，路徑亦改 custom bezier＋EASE_OUT_BACK。
- 文字、圓點、選取框三層而家都用同一套 back 曲線，速度感一致。
- wasm 版本 y；截圖 `docs/assets/lvgl-text-ease-2026-12-06.png`。

**限制**
- 只在 wasm；firmware 未搬。
- Back overshoot 會令文字短暫超過 7px 再回位（約 1–2px），屬預期彈性。

**驗證**
- mode edit rot+：中心 Ember、3/4、active dot 綠、琥珀框；settle 後位置正常。
- pytest 309 passed, 1 skipped。

<a id="7-667"></a>

### 7.667 2026-12-06（把兩層操作＋動畫搬入 firmware；實機已上）

**背景**：用家要求把 wasm 模擬器的操作／動畫變成固件。

**Firmware（nc_ui_spec.c）**
- 新增 `control_panel` 專用 state machine（`s_cp_*`）：
  - Level 0：section（mode／brightness），單一 floating frame 由 x/y/w/h 260ms
    back easing 飛過去＋呼吸。
  - Edit：mode cursor／active＋roll（±7px、190ms back）＋dot pulse；
    brightness 0–31＋31 格 segments＋label，並 `nc_display_brightness_apply()`。
  - confirm／back 同 wasm 一致；頁面載入時 hook `nc_cp_on_page_loaded()`，
    清 flat nav outline、建 frame。
- 新增 **`zh_s` 12px binfont**：FAT `/data/ui/fonts/zh_hant_12.bin`／內嵌
  `ui_font_zh_s_bin`；`resolve_font("zh_s")` fallback zh。
- CP 模組喺 page load 後用 id 搵 widget（mode_card、bright_card、mode_*、dot_*、
  mode_count、bright_val、bright_sl、seg_0..30）。

**Page 縮細（FAT 24KB 限制）**
- 移除 59 條 strip，改 **兩條 148px 線性漸變 obj**（0x121722→0x223A30→0x121722）；
  page 由 33KB → **17KB**，FAT 載入成功（之前 >24KB 被拒、fallback embed／1 error）。
- 上傳 `/ui/pages/control_panel.json`＋`/ui/fonts/zh_hant_12.bin`（建 `/ui/fonts`）。

**實機驗證**
- `display.ui = page control_panel, src=fat, font fat/embed, errors=0, widgets=42`。
- 用 WebMaster 真機操作：rot+ 切亮度區 → confirm 入 edit → rot+：
  `display.bright` 由 100 → **68**（0–31 映射），證明 state machine＋背光生效。
- 未用肉眼確認動畫／mode wheel；請用家實機試。

**仍注意**
- cp_bright 初始固定 20/31（設計值），同實際 backlight 100% 未同步；第一次調整才套用。
- 動畫 overshoot 未在實機肉眼驗證。

<a id="7-668"></a>

### 7.668 2026-12-06（實機：back 鍵修正＋亮度改走 action 指令層；對照舊項目）

**用家回饋**：實機「選取／退出」按鈕未成立；亮度調整應該是「發出指令」，
並指向舊項目 `mp_Net-Core/ports/S3/ESP32-S3-Control_Panel_F`。

**舊項目（MicroPython）語意**
- 頁面只寫 `bus.shared["_display_cmd"] = {"mode":..,"brightness":..}`；
  ControlPanelTask 轉 0x1501 WTT_CTL 廣播去執行裝置（面板**不**改自己背光）。
- select／exit 由 Nav 的 edit mode 處理（confirm 入 edit、exit 退出）。

**新 firmware 修正**
- 實體返回鍵係走 `nc_ui_exit()`（唔係 `nc_ui_page_back`）；之前只 hook 後者，
  所以 edit 內按返回冇反應。已喺 `nc_ui_exit()` 加 CP hook：edit → `cp_back()`
  退出、非 edit → false（唔跳頁）。
- 亮度由直接 `nc_display_brightness_apply()` 改 **`brightness.set` action**
  （`nc_ui_action_find/call`），即走指令層；實機 rot+ 後 `display.bright` 100→68。
- CP confirm／back 加 log（`CP confirm：section/edit`、`CP back：...`），方便實機查。
- 重燒、上傳 page（17KB）＋字型，`page=control_panel src=fat errors=0`。

**仍然缺（要對齊舊項目需要）**
- `esp_Net-Core` **冇 0x1501 WTT_CTL** 收發／遠端執行裝置；目前 `brightness.set`
  仍然係本地 action。若要真正「面板發指令、遠端執行」，要 port 0x1501＋0x1502。
- 實體 confirm／back GPIO 是否正確接到 `nc_enc_drv` 未確認（virtual HW_CTL 正常）。

**驗證**
- `display.bright` 100→68；log 見 `CP back：section=1 edit=1`（返回有入 hook）。
- 未用肉眼確認實體按鈕；需要再試。

<a id="7-669"></a>

### 7.669 2026-12-07（修正 flush tile 超出環上限——畫面唔更新的主因）

**現象**：serial/log 大量
`display: flush tile 296x21 超出環上限 320x20`
（改 lines=24 後變 `296x25 超出 320x24`）。

**根因**
- LVGL partial mode 的 flush 高度 = `buffer_bytes / (invalidated_area_width × 2)`。
- buffer 以全屏 320 寬配置（320×20×2），但實際 invalidated 寬度常係 296 →
  可放 21 行；pipeline ring `max_h` 只設 20 → 每幀被拒、`lv_display_flush_ready`
  照樣叫但畫面冇更新，所以睇落似「按鈕冇反應／畫面唔變」。

**修正**
- `nc_lvgl_task.c`：pipeline `max_h = lines + 8`（預設 28），
  `s_pipe_max_h` 同步；buffer 仍 20 行（省 RAM）。
- 重燒後 `pipe.fail=0`、`puts` 持續上升；UI `page=control_panel src=fat errors=0`。

**實機 log 證據**
- `CP confirm`、`CP back` 有入 hook。
- 連續轉亮度：`CP 亮度指令 ... 24/31 → 31/31`，
  `action brightness.set → 77%…100%`（經 action 指令層）。

**仍缺**
- 真正舊項目 0x1501 WTT_CTL 遠端指令未實作；目前 brightness.set 仍本地 action。
- 實體按鈕 GPIO 仍要用家實試。

<a id="7-670"></a>

### 7.670 2026-12-07（圓點跟文字動態對齊；性能數據判讀）

**用家回饋**：圓點位置對不上；選擇框動畫唔夠流暢；問要唔要用多啲 SRAM／分核，
係性能定緩衝問題。

**圓點對齊（已修）**
- 之前 dot 用 `align:center + dx` 固定位置，文字長度一變就對唔上。
- wasm `draw_wheel()` 同 firmware `cp_draw_wheel()` 改：
  `lv_obj_align_to(dot, label, LV_ALIGN_OUT_LEFT_MID, -8, 0)`
  → 圓點永遠貼住文字左邊、垂直居中，跟文字寬度動。

**性能／緩衝判讀（實機數據）**
- `fps=76`、`draws` 持續上升、`px` 正常。
- pipeline：`puts≈cons`、`drops=0`、`waits=0`、`fill=0`、`fail=0`。
- 即係 **冇掉幀、冇 ring 等位、冇 flush 被拒**；動畫唔順唔係性能／緩衝飢餓，
  更可能係 easing 曲線／overshoot 觀感，或者個別 area 太多細 tile。
- 之前 `flush tile 超出環上限` 已用 `max_h=lines+8` 修好（d2967d0），
  目前 buffer 20 行、payload 17,920 B／slot。
- 如要再減 flush 次數，可考慮 buffer 24 行／加 slots，但目前冇 drops，收益有限。

**驗證**
- firmware rebuild＋flash；`page=control_panel src=fat errors=0`、`pipe.fail=0`。
- wasm 版本 `20261207a`；sim_main 同步。

<a id="7-671"></a>

### 7.671 2026-12-07（文字每次改完重新置中；圓點貼文字）

**用家回饋**：位置準咗但未完全；之前調校的「小凸起」效果同居中設定未生效。

**根因**
- label 用 `align:center` 只喺建立時對一次；`lv_label_set_text()` 改文字後
  物件寬度變，但 x 唔會重新置中 → 字會偏左／右。
- dot 之前用固定 align+dx，文字長度一變就對唔上。

**修正**
- wasm `draw_wheel()`／firmware `cp_draw_wheel()`：每次 set text 之後重新
  `lv_obj_align(label, LV_ALIGN_CENTER, 0, dy)`（prev -28、cur +6、next +36）。
- dot 再 `lv_obj_align_to(dot, label, LV_ALIGN_OUT_LEFT_MID, -8, 0)`，
  永遠貼文字左邊、垂直居中。
- 中心列保留 numM 16、中心 dot 9px＋pulse（「凸起」效果）。
- wasm 版本 20261207b；firmware 已重燒（page=control_panel src=fat errors=0、fail=0）。

**待確認**
- 用家講的「小凸起」如果係指中心列整體（而唔係 dot/文字），需要再指明，
  目前中心列係全寬漸變帶＋大字＋大 dot，冇額外幾何凸起。

<a id="7-672"></a>

### 7.672 2026-12-07（中心列加「凸起」焦點卡；圓點固定不再跟字走）

**用家回饋**：文字仍然隨長度移動、像過山車；中心冇凸起、唔似焦點。

**修正**
- 圓點改回**固定位置**（唔再 align_to 文字）：
  prev/next `dx=-38`（卡內 x≈110）、cur `dx=-103`（x≈45）；
  文字每次 set text 後重新 `lv_obj_align(CENTER, dy)`，所以文字中心固定、
  左右長度只會由中心伸縮，圓點唔再跳。
- 中心列加 **焦點凸起卡**：mode_card 內 x=34 y=41 w=228 h=38 radius19，
  垂直漸變 `0x1E3A2F→0x2B5242`、opa 255、綠色 shadow 12px opa45；
  視覺上由全寬漸變帶中間浮起一塊，配合 numM 16 字＋9px dot pulse。
- wasm 版本 20261207c；page 17.6KB 已上實機：
  `page=control_panel src=fat errors=0 widgets=42 pipe.fail=0`。
- firmware 已重燒（移除 dot align_to）。

**注意**
- 凸起卡係中心焦點，不是之前被否決的全寬膠囊選取帶；全寬帶仍係貼邊方形漸變。

<a id="7-673"></a>

### 7.673 2026-12-07（修窄 tile flush（119x33）；移除膠囊凸起卡；圓點貼返文字）

**現象**
- 用家：圓點又飛走、邊框變回膠囊、似恢復舊版本。
- Log：`flush tile 119x33 超出環上限 320x28` → 窄 area 的 flush 高度可以超過
  ring max_h，畫面再次唔更新，所以似「舊版本」。

**修正**
- `flush_cb`：唔再因為 `h > max_h` 直接丟幀；同一 tile 按 `max_h` 行**分段
  copy 入 ring**（每段 y 偏移、bytes 對應），全部完成後只 `flush_ready` 一次。
  闊 > max_w 仍然明示 fail。→ 重燒後 `pipe.fail=0`，轉旋鈕冇再出 `超出環`。
- 移除上一輪的**中心膠囊凸起卡**（用家指變回膠囊）；中心焦點改由
  全寬漸變帶＋numM 16 大字＋9px dot pulse 表達。
- 圓點改回 `align_to(label, OUT_LEFT_MID, -8)`，貼住文字、唔再飛到固定 x。
- page 17,139 B、firmware 重燒、wasm 版本 20261207d；
  `page=control_panel src=fat errors=0 pipe.fail=0`。

**備註**
- 窄 tile 分段會多幾次 pipeline commit，但 `drops=0`、`fail=0`，動畫仍可接受。

<a id="7-674"></a>

### 7.674 2026-12-07（固定 cell 闊度令綠點唔跳；畫面更新前等上一幀完成）

**用家指示**
1. 綠點問題用「量度最長字、補空格令所有字同闊、左邊對齊、多餘放右」老辦法，
   咁綠點就可以固定。
2. 動畫撕裂估計係「畫面更新途中又更新繪畫緩衝」；應完整顯示完先再更新。

**實作**
- 綠點／文字：改成 **固定 cell 闊度**（效果等同量度最長字＋補空格）：
  - 中心 label `numM` 闊 120px、上下 label `zh_s` 闊 92px，
  - 全部 `LV_TEXT_ALIGN_CENTER`，label 物件左邊固定；
  - 綠點 `align_to(label, OUT_LEFT_MID, -8)` → 因為 label 同闊，綠點位置固定。
  - wasm `setup_wheel_cells()`／firmware `cp_setup_cells()`。
- 幀同步：`display_loop` 喺 `lv_timer_handler()` 之前檢查 pipeline
  `puts != cons`（上一幀未完整交去 renderer／panel）就 `vTaskDelay(1)`，
  等整幀完成先再畫，避免覆蓋繪畫緩衝造成撕裂。
- wasm 版本 20261207e；firmware 重燒：`page=control_panel src=fat errors=0`、
  `pipe.fail=0`、`fps≈73`。

**備註**
- 固定 92/120 係按現有 4 個模式名嘅最長字留位；日後加更長名要調闊度。
- 幀同步會令動畫最多等一個 pipeline 週期，但換嚟唔覆蓋緩衝。

<a id="7-675"></a>

### 7.675 2026-12-07（焦點框改 4 條幼邊：縮細 invalidated 面積，改善變大時卡頓）

**用家回饋**：向下（變細）順暢，但返上去（變大）有撕裂／卡頓。

**分析**
- 之前 focus frame 係一個有 border 的 obj；每幀 animate 尺寸時，
  LVGL 會 invalidate **整個矩形**（296×104），變大時每幀要重畫大面積＋多個 tile，
  所以縮細順、放大卡。
- 改為 **4 條 2px 幼邊**（top／bottom／left／right），只 invalidate 邊條，
  內部唔重畫；放大時成本大幅下降。
- 位置 x／y 保持 back easing；**w／h 改 EASE_OUT_CUBIC（冇 overshoot）**，
  避免尺寸衝過頭再縮返造成額外重畫。

**實作**
- firmware `nc_ui_spec.c`：`s_cp_frame_anchor`（hidden，只做動畫幾何）＋
  `s_cp_bars[4]`（top/bottom/left/right，2px、綠/琥珀）；
  `cp_layout_bars()` 每次幾何更新重排四條邊。
- 保留 `cp_place_frame(card, animate, edit)` API；動畫 callbacks 更新 anchor 後
  即時 layout bars。
- 重燒後：`fps≈133`、`pipe.fail=0`、`puts==cons`。
- wasm 仍用原本 outline frame（桌面順暢）；firmware 用幼邊版本。

**待用家確認**
- 實機「返回變大」動畫有冇改善；如仍撕裂，下一步考慮 ST7789 TE 同步或全屏 buffer。

<a id="7-676"></a>

### 7.676 2026-12-07（焦點框圓角回來；實體 encoder／按鈕改 polling）

**圓角**
- 4 條幼邊保留（省 invalidated 面積），另外加 **4 個 24×24 lv_arc 角落**：
  只畫 2px 四分之一圓，top-left 180–270、top-right 270–360、
  bottom-right 0–90、bottom-left 90–180；顏色跟綠／琥珀。
- 邊條縮短 12px 讓位，圓角半徑 12px；仍只重畫邊條＋小 arc。

**實體輸入**
- 之前 encoder／confirm／back 只靠 GPIO ISR；實機 `presses=0`、
  `edges` 全部係 virtual → ISR 冇反應（可能 ISR service 衝突）。
- 改為 **polling**：
  - `nc_enc_drv_poll_inputs()` 每個 display loop tick 讀 A/B，解碼／累加 edges。
  - `nc_enc_drv_poll()` 讀 confirm/back，down 邊緣即 set hit／presses；
    長按 700ms 照舊。
  - 唔再安裝 GPIO ISR handler，避免 double count／service 衝突。
- 重燒後 virtual confirm：`presses=1`、`virt=1` 正常；實體要再試。

**仍待確認**
- 如果實體仍然冇 edges／presses，就是 GPIO 41/42/2/1 接線或按鈕極性問題，
  唔再係 UI／driver 邏輯；要用家量度或確認板子接線。

<a id="7-677"></a>

### 7.677 2026-12-07（圓角藍點修正；input.raw 電平診斷）

- 圓角 arc 用 `lv_obj_remove_style_all()` 清走 theme 的 knob／indicator，
  再自設 2px MAIN arc；之前四個藍點係 arc 預設 knob。
- `nc_enc_drv_raw()` 回傳 A/B/confirm/back 電平 bitmask，加入 `display.input.raw`；
  polling 會 log `ENC raw A=..B=..`、`BTN confirm/back down`。
- 重燒後實機：`input.raw=3`（A=1、B=1）、`edges=10`（物理 encoder 有動過）、
  `presses=0`；confirm/back 電平讀到 0（可能 active-high 或未接）。
- 下一步：用家實按 IO1/IO2，睇 raw 由 3 變 7/11 定係維持 3，判定極性／接線。

<a id="7-678"></a>

### 7.678 2026-12-07（encoder 每格 4 edge 除數；按鈕極性自動判斷）

**用家回饋**：按鈕仍然冇反應；encoder 轉動有反應但亂跳，懷疑防抖。

**Encoder 亂跳**
- 之前 `steps` 係**乘**（raw × steps），但機械 encoder 每格有 4 個正交 edge；
  結果每格當 4 步 → 亂跳。
- 改 `take_delta()` 用累加器：`acc += raw delta; out = acc / steps; acc %= steps`；
  config `steps` 預設 **4**。即每 4 個 edge 才出 1 步，保留方向與餘數。

**按鈕**
- 實機 `input.raw=3`：A=1、B=1，C（IO2）／K（IO1）都讀到 **0**。
- 新增極性自動判斷：install 時 idle 高 → active-low；idle 低 → active-high。
  這塊板 idle 低，所以 confirm/back 會用 **上升沿** 判斷。
- polling 按落去會 set hit／presses；如果 IO2/IO1 真係接到，應該會郁。

**驗證**
- 重燒後 input.raw=3、edges=14、presses=0；要再用家實按 IO2/IO1 測試
  （按落去 raw 應由 3→7／11）。

**未解**
- 如果按落 raw 完全唔變，就係 IO1/IO2 冇接／唔係呢兩個 GPIO，唔再係軟件極性。

<a id="7-679"></a>

### 7.679 2026-12-07（輸入唔再被幀 gate 餓死；IO1/IO2 實測冇電平變化）

- 之前 frame gate 喺 `lv_timer_handler()` 前 `continue`，連 encoder polling 都跳過 →
  操作「時得時唔得」。改成只 skip LVGL render，input polling 每個 loop 照做。
- 即時監看 GPIO raw（60 秒，用家按 IO2／IO1）：
  - `raw` 一直 **3**（A=1、B=1；C/K 一直 0）→ IO1／IO2 冇電平變化。
  - `edges` 由 15 升到 57（未見用家轉動？）→ A/B 可能浮空／噪聲。
  - `presses` 一直 0。
- 結論：按鈕唔係接到 GPIO1／2，或者線未插好；軟件極性已自動判斷，
  但仍然收唔到任何變化。encoder A/B 亦可能浮空（edges 自己增加）。
- 下一步要確認實際 GPIO 或線束；軟件可再加 GPIO scan（0/3/38-40/43-48）。

<a id="7-680"></a>

### 7.680 2026-12-07（隱藏未配置圓角弧；mode 框下移 2px 校準）

- 左上角綠色 ¼ 圓：arc 建立後、未 `cp_layout_bars()` 前會短暫停在 (0,0)。
  現在 bars／corners 建立時加 `LV_OBJ_FLAG_HIDDEN`，第一次 place 完成後才顯示。
- mode 卡焦點框整體偏高：`cp_place_frame` 對 `s_cp_mode_card` 加 y+2 校準；
  brightness 卡不變（用家指亮度正常）。
- 重燒後 UI 正常、input.raw=3（按鈕仍未見電平變化）。

**上拉／下拉**
- A/B、confirm/back 都有開內部 pull-up；按鈕極性按 idle 自動判斷
  （idle 高→active-low、idle 低→active-high）。
- 但實測 C/K 從未變高、A/B 會在 0↔3 自己跳 → 似線浮空／未接，
  唔係單純 pull-up/down 設定可以修。

<a id="7-681"></a>

### 7.681 2026-12-07（初始框延後到 layout 後才放；焦點動畫改單一 progress）

**用家回饋**
- 左上角綠色 ¼ 圓仍然初始化就出現，任何操作後才歸位。
- 焦點框動畫偶爾跳咗出邊框、冇返到最後位置，似最後一幀冇 render。

**原因**
- `nc_cp_on_page_loaded()` 喺 LVGL layout 完成前 `lv_obj_get_coords()` 讀到 (0,0)，
  初始框放喺左上角；之後動畫才用正確座標。
- 焦點框用 4 條獨立 lv_anim（x/y/w/h）同時行；快速連續操作時互相競爭，
  偶爾最後一幀未完全 settle。

**修正**
- 初始放置延後到 `nc_ui_tick()`（layout 已完成）：`s_cp_pending_init`，
  用 `find_widget("mode_card")` 重新攞座標；bars/corners 仍然 hidden 到 place 完成。
- 焦點動畫改成 **單一 progress anim 0→1000**：
  `cp_anim_progress()` 一次過插值 x/y/w/h 並 layout bars；
  completed callback `cp_anim_done()` 強制 snap 到 target。
  不再有四條 anim 競爭／最後一步丟失。
- Easing 用 EASE_OUT_CUBIC（無 overshoot），260ms。
- 重燒後 page=control_panel src=fat errors=0、pipe.fail=0。

<a id="7-682"></a>

### 7.682 2026-12-07（取消 frame gate 停頓 LVGL 動畫 timer；encoder 只收合法正交轉換）

**用家觀察**：每次畫面出問題都係 encoder 卡頓時；動畫會跳過餘下渲染。
Log：`ENC raw A=1 B=1` → `A=0 B=0` → `A=1 B=1`（雙 bit 同時跳，唔係正常正交）。

**原因**
- 之前 frame gate 喺 pipeline 未 drain 時 skip `lv_timer_handler()`；
  LVGL 的動畫 timer 同 render 同一個 call，skip 會令動畫計時停頓，
  之後一次過跳幾步 → 「跳過餘下渲染」。
- encoder polling 見到雙 bit 跳變（11→00）都會更新 `last`，打亂解碼／
  產生多餘 delta，令動畫被頻繁重啟。

**修正**
- 移除 frame gate，`lv_timer_handler()` 每個 loop 都跑；幼邊框已把 invalidated
  面積縮小，撕裂交由 pipeline 背壓吸收。
- `nc_enc_drv_poll_inputs()` 只接受合法單 bit 正交轉換（`d != 0`）才更新 `last`；
  11→00 呢類 noise 直接忽略（仍然 log raw 方便診斷）。
- 重燒後 page=control_panel src=fat errors=0、pipe.fail=0。

<a id="7-683"></a>

### 7.683 2026-12-07（強制 layout 後才放初始框；取消 +2 offset；動畫 220ms）

- 左上角 ¼ 圓仍然初始出現：即使延後到 tick，`lv_obj_get_coords()` 仍可能讀到
  layout 未計好的 (0,0)；加 `lv_obj_update_layout(lv_screen_active())` 先強制 layout。
- mode 框上邊線偏低：取消之前 `mode_card y+2` offset，回到 card 真實 y。
- 動畫 260→220ms（用家覺得慢咗）。
- 重燒 page=control_panel src=fat errors=0。

**IO8/9**
- 用家會將 IO1/IO2 移到 GPIO8/9 測試；到時要改 hardware.json ENC confirm=8/9
  再 rebuild（GPIO8/9 目前係 SPI1 APA102，enable=0 空閒）。

<a id="7-684"></a>

### 7.684 2026-12-07（encoder resync；初始框強制 invalidate；按鈕改 GPIO8/9）

**Log 問題**
`ENC raw A=1 B=1` 每 5ms 重複 → invalid 跳變（11→00）時唔更新 `last`，
`st != prev` 永遠成立，狀態卡死＋log 洗版。
- 修正：**永遠更新 last**；只有合法 `d != 0` 才計 delta/edges（invalid 跳變只 resync）。

**左上角綠色 ¼ 圓**
- 初始 place 完成後 `lv_obj_invalidate(lv_layer_top())`＋
  `lv_obj_invalidate(lv_screen_active())`，強制清走殘影。

**IO8/9**
- 用家將按鈕移到 GPIO8/9；hardware.json/wiring.json ENC：
  `confirm: 8, back: 9`。
- 上傳 `/config/hardware.json`、reboot 後 `input.raw=15`（A/B/C/K 全部 idle high），
  即 GPIO8/9 已讀到、pull-up 正常；按下應該變 11／7。
- `edges=0`（開機冇 noise）。

<a id="7-685"></a>

### 7.685 2026-12-07（encoder 改 1kHz 專用 task；按鈕 confirm/back 對調；圓角改 place 時才建）

- Encoder 轉動仍然「每隔幾格跳一批」：display loop poll 約 5ms，會漏正交狀態
  （log 10→00→01→11，有時缺 01）。改成 **獨立 enc_poll task 1kHz** 讀 A/B，
  UI 唔再 poll A/B，避免漏格。
- 按鈕 confirm/back 對調：ENC `confirm=9`、`back=8`（用家指實機反轉）。
- 左上角 ¼ 圓：之前角落 arc 在 `cp_ensure_frame()` 已建立，未 place 前仍有
  極短時間喺 (0,0)。改成 **`cp_place_frame()` 內 `cp_make_corners()`**，
  建立同一 call 即 layout，唔會再有未配置位置顯示。
- 上傳 `/config/hardware.json`、reboot：`input.raw=15`（A/B/C/K idle high）、
  `edges=0`。

<a id="7-686"></a>

### 7.686 2026-12-07（動畫 170ms、初始全屏重畫；仍未解問題列明跟進）

**本輪**
- 焦點框動畫 220→**170ms**（用家覺得慢）。
- 初始 place 完成後 `lv_obj_invalidate(lv_screen_active())`＋`lv_refr_now(NULL)`，
  強制一次完整重畫，嘗試清走開機左上角綠色 ¼ 圓殘留。
- 按鈕確認方向已對調（confirm=9、back=8），`input.raw=15`。

**仍未解（下次跟進，重要）**
1. **左上角綠色 ¼ 圓**：即使 arc 延後到 `cp_place_frame()` 建立、隱藏到
   layout 完成、再加全屏 invalidate＋refr，用家仍然見到。高度懷疑係
   **panel／pipeline 開機殘留像素**或 LVGL 全屏首幀未覆蓋 top-left，
   唔一定係 arc。下次要：
   - 用 `lv_canvas` 或全屏黑色 obj 強制填一次 top-left；
   - 或者暫時移除 4 個 arc 圓角，確認 ¼ 是否消失（隔離來源）；
   - 量度開機第一幀 pipeline 是否由 (0,0) tile 開始。
2. **上下移動時橫向線條「時幼時闊」**：4 條 bar 固定 2px，理論上唔會變；
   懷疑 arc 圓角與 bar 重疊／LVGL 對齊取整造成視覺差。下次可：
   - 用單一 rounded border obj（唔用 bar+arc）只在動畫完成時顯示；
   - 或把 bar 厚度改 3px、arc 寬度一致，確認重疊；
   - 錄慢動作確認係頂線定底線變。
3. **Encoder 每幾格跳一批**：已改 1kHz task，仲要實測；如仍漏，
   下一步直接上 ESP32 **PCNT** 硬件正交計數。（2026-12-14 已落地，見 §7.769）
4. IO8/9 按鈕已通，但長按 back 700ms 未實測。

**驗證**
- firmware 已重燒：page=control_panel src=fat errors=0、input.raw=15、edges=0。
- 動畫 170ms。

<a id="7-687"></a>

### 7.687 2026-12-07（用家發現：最後一格冇推送；動畫完成後強制 final refresh）

**用家觀察**：問題似係「最後一格沒有推送」——動畫尾段／初始位置嘅最後一個 tile
未真正送去 panel，所以見到殘影、線條粗細／未歸位。

**修正**
- `cp_anim_done()` 唔再喺 anim callback 內直接 `lv_refr_now`（會 re-entrant）；
  改設 `s_cp_need_final_refr = true`。
- `nc_ui_tick()` 見到 flag：`lv_obj_invalidate(lv_layer_top())`＋`lv_refr_now(NULL)`，
  喺安全 context 強制完整 render，確保最後一格 push 出去。
- reset 時清 flag。
- 動畫 170ms；初始 place 亦有 full refr。
- firmware 已重燒：page=control_panel src=fat errors=0、input.raw=15。

**跟進**
- 如果 final refr 後仍然有左上 ¼ 圓，下一步直接移除 arc 圓角隔離來源；
- 橫向線條時幼時闊仍待慢動作確認。

<a id="7-688"></a>

### 7.688 2026-12-07（找到 ¼ 圓來源：初始 card coords 0×0；加 valid-size guard）

**用家觀察**：切換第一下會「先到正確位置，再跳去下面」；¼ 綠圓同樣。
**根因**
- 初始 pending placement 時 `mode_card` 仍然 0×0（layout 未完成）；
  `cp_place_frame()` 照樣建立 arc／bar，四條邊＋角全部放喺 (0,0)，
  所以左上角見到一個綠色 ¼ 圓。
- 第一次有輸入時，animation 由 (0,0) 重新計正確座標，所以見到
  「先到正確位置，再跳去下面（brightness 卡）」。
**修正**
- `nc_ui_tick` pending init：只有 `lv_obj_get_width/height(mode_card) > 0`
  才 `cp_place_frame()`；否則保留 pending，下一個 tick 再試。
- `cp_place_frame()` 自己再 check w/h >0，先至 `cp_make_corners()`；
  唔會喺 (0,0) 建 arc。
- 動畫 170ms；firmware 已重燒 page=control_panel src=fat errors=0。

<a id="7-689"></a>

### 7.689 2026-12-07（top-left 用背景色遮蓋；動畫完成後重新 place 真正邊框）

**用家指示**：¼ 圓仍在左上角；先用東西遮蓋／次序問題。動畫完仍未能停在正確邊。

**實作**
- 新增 `s_cp_cover`：top layer 上 (0,0) 28×28、顏色 **0x07080C**（page 底色）、
  無邊框；每次 place／final refresh 都 `lv_obj_move_foreground()`，
  蓋住左上角殘留 arc。card 由 x12 y30 開始，唔會遮到內容。
- `cp_anim_done()` 只設 `s_cp_need_snap`；下一個 `nc_ui_tick()` 用
  `s_cp_target_card` 再 `cp_place_frame(card, false, edit)`，**重新讀 card 真正座標**
  （唔用動畫期間快取 target），再 final refresh，確保最後停在正確邊。
- firmware 已重燒：page=control_panel src=fat errors=0、input.raw=15。

**風險**
- Cover 係硬編 page 底色；如果日後 theme 改色，左上角可能見到色差。
- 真正來源仍未 100% 確認；cover 係 workaround，按用家要求先遮蓋。

<a id="7-690"></a>

### 7.690 2026-12-07（移除黑色遮蓋／4 邊＋arc；改回單一 rounded outline frame）

**用家回饋**：左上角變成永久黑色方格；邊框仍然唔在正確位置。

**修正（簡化到底）**
- 移除 `s_cp_cover`（黑方格）、4 條 bar、4 個 corner arc。
- 焦點框改回 **單一 `lv_obj` rounded outline**：
  - bg 透明、border 2px（edit 3px）、radius 12、pad 0；
  - 位置／尺寸直接跟 card `lv_obj_get_coords()`；
  - 動畫用 **單一 progress anim 0→1000** 直接改 x/y/w/h；
  - 完成後 tick 用 target card 重新 place＋final refresh。
- 好處：位置一定同 card 一致，冇 bar/arc 各自定位偏差，亦冇 ¼ 圓。
- 代價：outline 會 invalidate 整個矩形，動畫可能比幼邊版本慢／易撕裂；
  但先換取正確位置，之後可再諗「static 用 outline、動畫用幼邊」混合。
- firmware 已重燒：page=control_panel src=fat errors=0、input.raw=15。

**跟進**
- 如果動畫又變卡／撕裂，下一步做混合：靜止用 rounded outline，
  動畫期間才換 4 幼邊（但兩者共用同一 final geometry）。

<a id="7-691"></a>

### 7.691 2026-12-07（回顧 §7.680–7.690；焦點框改混合：靜止 rounded outline、動畫幼邊）

**今日更新回顧**（§7.680–7.690）
- encoder：ISR→poll→1kHz task；`steps=4` 除數；invalid 跳變 resync；
  `input.raw` 診斷；按鈕移到 GPIO8/9、confirm/back 對調。
- 焦點框：bar/arc→cover→移除，最後改單一 rounded outline；
  初始 placement 延後到 layout 完成；動畫 260→170ms；
  完成後 fresh place＋final refresh（用家觀察「最後一格冇推送」）。
- 仍未實機確認：左上 ¼ 圓、線條粗細、動畫撕裂、長按 back。

**本輪（未上機）**
- 焦點框改 **混合模式**（§7.690 follow-up）：
  - 靜止：單一 rounded outline（radius12、2/3px）。
  - 動畫：隱藏 outline，改用 4 條 2px 幼邊（無 arc）；
    progress anim 同時更新隱藏 outline 幾何＋可見幼邊。
  - 完成：隱藏幼邊、顯示 rounded outline、fresh place＋final refresh。
  - 目的：保留圓角＋正確位置，同時避免 outline 每幀 invalidate 全矩形。
- 已 build 成功；**裝置未連線**（`/dev/cu.usbmodem11401` 不在），未 flash／未實測。
- web tests 309 passed, 1 skipped。

**下次上機先做**
1. flash 7.691，確認 ¼ 圓已消失、框貼邊。
2. 測動畫有冇撕裂／線條粗細；如仍撕裂，檢討 bar 2px 與 outline 3px edit 差異。
3. encoder 1kHz／按鈕 8/9／長按 back 700ms 實測。

<a id="7-692"></a>

### 7.692 2026-12-07（NCSTATE ver 2：兩個 CRC、FILE_FP 快路徑、缺檔保留快取）

**用家要求**：「一開始先掃描所有 .json 獲取佢哋一整個文件嘅 CRC，然後先對比，
判斷之後才正式用真正嘅緩衝區建立並且儲存快取檔案」＋「只有緩存檔案都應該讀得到」。

**格式（NCSTATE ver 2，header 26 B → 30 B）**
- 加 `file_fp u32`（config **檔案 bytes** CRC ＋ `NC_STATE_KEYS_VERSION`）；
  `flags` 低 8 bit = 造檔時讀到幾個 config 檔；`src_hash` 保持「值集 CRC」。
- 兩個 CRC 分工：`file_fp` 決定「使唔使重建」（寧緊勿鬆）；`src_hash` 決定「值有冇
  變、要唔要重寫」（改 `_comment` 唔會令回寫值失效）。舊 ver 1 cache 一律當唔夾，
  由 L1 重生一次（派生資料，冇損失）。

**開機（`nc_state_boot_sync`）改成三條路**
1. `file_fp` 同＋檔案數同 → **fast**：直接 decode 入 RAM store，
   唔 `build_records`、唔對拍、唔寫盤。
2. 檔案數變少（JSON 唔見咗）→ **keep**：保留快取，唔用出廠預設蓋掉回寫值。
3. 否則照舊：造 records → `src_hash` 同 → **hit**（cache 贏、只 prune）；唔同／壞檔 → 重建。

**配套**
- `nc_state_file_peek()` 只讀 30 B header（唔讀 payload、唔計 CRC）；
  開機其實**一次開檔**讀完成個檔，header 同 payload 共用同一 buffer（FAT 開檔 ~3 ms／次）。
- `nc_state_file_save()` 加 `fsync`（rename 之前落盤，避免斷電變「新檔名＋舊內容」）。
- `status cfg.state` 新增 `fast`／`fp`／`nfiles`。

**真機實測（CP-F，fw 5dd97fa0）**
- OTA 後第一次：舊 ver 1 cache 被拒 → 重建 93 B（`rebuilt:1`）。
- 連續開機：`state_us` **9.6 ms → 4.3 ms**（fast）；`file_fp` 唔中但值同 →
  `hit:1 fast:0`，7.3 ms，**冇重寫**。
- 刪 `tasks.json` 再開機：cache 保住（`hit:1 rebuilt:0`，值無變），之後已原檔還原。

**網頁工具（WebMaster）**
- 新增 `ncbin.py` ＋ `/api/ncbin`：`.ncst`／`.ncc` 由 magic 決定身份
  （NCSTATE／NCSTORE／NCNAMES／NCLAYOUT），顯示信封＋逐筆 record（key→schema 名／unit／值）。
- `40-files.js`：IDE 檔案樹點 `.ncst`／`.ncc` 由「下載」改成開 NC 檢視器；
  `86-ncbin.js` 負責顯示。ver 1／ver 2 header 都讀。
- 修好 `_records_crc`：原本 segment 式 `zlib.crc32` 語義錯，值集 CRC 永遠對唔上；
  現在真機 89 B `state.ncst` 的 `src_hash` 對得上（0x2caa84b5）。
- 測試：`tests/test_ncbin.py` 15 項（真機 hex golden ＋ ver1/ver2 ＋ NCNAMES／NCLAYOUT）。

<a id="7-693"></a>

### 7.693 2026-12-07（NCSTORE 收尾：`.bak` 復原、同值唔寫、clear 刪備份；文件補齊）

**背景**：§7.692 的 NCSTORE／`nc_cred` 已經上板用，但 review 發現三個「寫了但冇人用」
的缺口，而且幾份權威文件仍然講 NVS。

**修 1：`.bak` 只寫不讀**
- `flush` 一直保留 last-known-good，但 `load` 從來唔讀 → 主檔一壞，**權威憑證直接當空 DB**
  （`nc_cred_count()==0`，之後一 `add` 就覆寫，舊資料真正消失）。
- 現在 `nc_db_load()`：主檔唔得 → 讀 `<path>.bak`；成功就記住 `s_from_bak` 並 `W` log 明示。
- 由 `.bak` 救返之後第一次 `flush`：只刪壞主檔，**唔會** rename 它去蓋好 `.bak`
  （照舊流程做＝用壞檔覆蓋唯一好備份）。
- 主檔同 `.bak` 都唔得 → 明示錯誤、空 DB、**唔覆寫原檔**（同以前一樣）。

**修 2：同值寫入誤報 dirty（每次開機重寫 FAT）**
- `set_rec()` 以前無條件 `s_dirty = true`；`save_all()` 又全刪全寫 →
  每次開機 WiFi 連上都會 `nc_cred_mark_good()` → 整份 `store.ncst` 重寫一次。
- 現在：`set_rec()` 比對 type／len／bytes／u，同值回 `ESP_OK` 唔改 dirty；
  `save_all()` 先 `db_matches()`，清單一樣就完全唔寫（連 delete 都唔做）。
- `status cfg` 加 `db:{n,gen,dirty}`：**連續開機 `gen` 不變＝真係冇寫盤**。

**修 3：`clear` 之後 `.bak` 仍然有舊密碼**
- `nc_cred_clear()` 現在 flush 完會刪 `<path>.bak`。
- 否則「clear 完仲可以由備份救返舊 SSID＋密碼」，清機賣機都唔安全。

**文件（原本完全冇 NCSTORE）**
- `state-storage-format.md`：§1 改「一個信封、三個 magic」（NCSTATE／NCSTORE／NCLAYOUT）、
  §1.5 同 §6 magic 表加入 NCSTORE、新增 §13（key 空間／寫入規則／讀入次序／診斷）、
  §11 保護層加 L3。
- `commands.md`：`0x1103 STATUS_SET` 加 `wifi.cred`（add／del／good／clear／list），
  明講**永遠唔回密碼**，並記低 `network.json credentials[]` 只 seed 一次。
- `wifi-credentials.md`：整篇重寫（NVS `nccred`／`0xF038`／30 秒重試全部過期）。
- `docs/README.md`：補 `state-storage-format`／`state-schema` 索引（一直冇入），
  更新 `wifi-credentials` 描述。

**Repo 清潔**
- `a103ba5` 誤 commit `.devtmp/` 35 個檔（含 `.devtmp/pytest/*` 暫存與手動 dump）：
  已 `git rm --cached`（本機檔案保留）＋`.gitignore` 加 `.devtmp/`。
- 移除未用的 `NC_DB_KEY_META_GEN`／`NC_DB_KEY_META_LAST`／`nc_db_reason_t`：
  generation 實際存喺 header `flags`（16 bit 會 wrap），留低只會多一個「第二個真相」。
- 補回兩個手寫 stub（`pxLayer_test`／`pxProgram_test` 的 `sdkconfig.h`）：
  `.gitignore` 的 `!tools/hosttest/*/include/sdkconfig.h` 已放行，但一直冇 `git add`。

**驗證**
- host：**38/38 全綠**。`ncStore_test` 由 8 節加到 10 節：`.bak` 復原、冇 `.bak` 時報錯、
  復原後寫入保護備份、同值 `put`／`mark_good` 唔加 generation、`clear` 刪 `.bak`。
- build：`ESP32-S3-Control-Panel-F` OK，`0x16cfc0`（1,494,976 B），
  **+784 B** vs §7.692 合併後那顆。
- WebMaster：pytest **327 passed, 1 skipped**。
- **未上板**：`/dev/cu.usbmodem1401` 開唔到（`Operation not permitted`）。
  下次上板先做：① 連續開機兩次睇 `status cfg.db.gen` 不變；② 手動寫壞
  `store.ncst` 再開機，確認 log 有「由 .bak 復原」而且憑證仍連得上。

<a id="7-694"></a>

### 7.694 2026-12-07（上板驗證 §7.693；抓到兩個真 bug：USJ 64 B 回覆扣押、WebMaster identify 被去重）

**上板環境**：CP-F（`/dev/cu.usbmodem1401`，USJ 303A:1001），WebMaster `127.0.0.1:8011`。
OTA 由 `f7b486e-dirty` → 新 image **1,495,072 B**（+96 B vs §7.693 那顆）。

**§7.692／§7.693 逐項實測**
- 升級後第一次開機：舊 ver 1 cache 被拒 → 重建 93 B（`state_us` 269 ms，一次性）。
- 第二次開機：`state.fast=1`、`state_us` **4.16 ms**（§7.692 的 4.3 ms 重現）。
- `db` 新欄位：加第 1 組憑證 → `{n:2,gen:1}`；第 2 組 → `{n:4,gen:2}`。
- **同值唔寫**（§7.693 修 2）：重複 add 同一個 ssid+pw → `gen 2` **唔變**；
  `mark_good` 第一次 `gen 2→3`（LAST 由無變有）、第二次 **gen 3 唔變**。
  （舊碼兩個情況都會重寫。）
- **`.bak` 復原**（§7.693 修 1）：把 `store.ncst` 覆寫成 22 B 垃圾（`.bak` 留 gen3）
  → reboot → `db {n:5,gen:3}`、3 組憑證仍在、**主檔仍然係垃圾**（復原唔寫盤）；
  再加一組 → 主檔寫返好（gen4、109 B）、**`.bak` 仍是 gen3，冇被垃圾覆蓋**。
- **clear 刪 `.bak`**（§7.693 修 3）：clear 之後 `.bak` 消失，`db {n:1,gen:5}`。
- WebMaster 檢視器：`/api/ncbin?path=/config/store.ncst` → magic `NCSTORE`、
  「權威資料 DB」、7 筆 record、密碼顯示 `••••••（已遮蔽）`。

**NG 1：USJ 回覆幀剛好 64 的倍數 → 主機永遠收唔到**
- 症狀：`/api/file` 下載 `store.ncst`（109 B）一直 504；`FILE_QUERY` 反而正常。
- 量法：raw serial 逐個 `want` 掃（`/config/hardware.json` 做對照）：
  **frame 64／128／192／320 B 全部冇回覆**，127／129／198／262 B 0.2 s 內到；
  下一個請求一到，前一個「遲到」的幀先吐出（所以看起來像延遲）。
- 原因：USJ TX FIFO 64 B，最後一筆剛好填滿 → 硬體自動 flush → 主機視為
  「未完成的 USB transaction」。ESP-IDF 的 `usb_serial_jtag_ll.h`
  （`txfifo_flush` 註解）已寫明：FIFO 滿時要**等 FIFO 空再 flush 一次**＝補 ZLP。
- 修：`main.c` 的 `jtag_write()`，`len % 64 == 0` 時補一個 ZLP（流內容不變）。
- 上板驗證：64／128／192／320 B 全部即到；`/api/file` 109 B、`/api/ncbin` 都通。
- 教訓：**這不是 DB 邏輯問題**，只是 `store.ncst` 恰好 109 B（`FILE_READ` 回覆
  = `n+19` = 128 B）踩中。任何 108 B／173 B／… 的檔都會踩，遲早要修。

**NG 2：WebMaster 重連之後用廣播（firmware 其實冇錯）**
- 症狀：重連之後 `addr=0xffff`，STATUS／FILE／OTA 全部 timeout（廣播被 DROP）。
- **先講清楚：0x100D 唔回覆係設計正確**。firmware 對同一個問者的廣播點名有
  `disc_ff_recent()` 去重（回過就唔回），所以「唔回」＝「上次已經答過你」。
  （用家 2026-12-07 指出：唔回覆本身就代表設定好。）firmware 一行都冇改。
- 真正的問題在客戶端：WebMaster 重連時**把 cid 丟了**，然後用 0xFFFF 發車。
- 修（兩層）：
  ① 記住每個 port 學過的 cid（`state.cids`）；重連先用它發一個最便宜的
     `STATUS_GET sys` 驗證，成功就直接用（**唔會再行 0x100D**）。
  ② 只有完全未知／驗證失敗（換機、換 port）才 force 點名（`force=1`）＋重試 3 次。
- 實測：重連 **0.35 s**、每次都係 0x9830；server 重啟後第一次 0.20 s（要 force 一次）。

**逐條線路審查（用家問「需不需要檢查所有線路？」）**
- **USJ**：中招（已修，上面的 NG 1）。
- **CDC（TinyUSB）**：**唔會中** —— TinyUSB 自己在 transfer-complete 補 ZLP
  （`cdc_device.c` 的 `tu_edpt_stream_write_zlp_if_needed()`），所以 `cdc_send()` 不用改。
- **UART／TCP／WebSocket／UDP**：全部是 stream／datagram，冇「短包結束 transfer」
  這個概念，不受影響。
- **`nc4_bus` 轉寄**：落到目的 link 的 send，跟上面。
- 結論：只有「應用自己管 USB FIFO」的 USJ 需要補 ZLP；其餘線路**不需要**動。
  詳見 [frame.md §3.5.1](01_protocol/frame.md)。

**未做／要注意**
- 板上測試憑證已 clear（`cred=0`），board 留乾淨。

**驗證**：host **38/38**、WebMaster pytest **327 passed / 1 skipped**、
build `0x16d020`＝1,495,072 B、OTA 成功（sha256 `5c107701…`）。

<a id="7-695"></a>

### 7.695 2026-12-07（`store.ncst` 搬去 `/data/cache`：config 只放人改的 JSON）

**用家指示**：「`/config/store.ncst` — 所有緩衝累積都要放去 cache」。
**規則（定案）**：`/data/config` 只放**人改**的 `*.json`；由機器寫入／累積的
一律放 `/data/cache`（`state.ncst`、`store.ncst`、layout…）。

**改動**
- `NC_DB_PATH`：`/data/config/store.ncst` → **`/data/cache/store.ncst`**（`.bak` 跟住）。
- 一次性遷移 `migrate_legacy()`：開機見新位冇檔、舊位有 → `mkdir cache` →
  `rename`（連 `.bak` 一齊）→ 照讀。rename 失敗就**今次照讀舊檔**、下次再試
  （唔可以因為搬檔失敗而冇咗憑證）。
- `nc_db_flush()` 寫入前自己 `mkdir /data/cache`（空目錄唔會入 FAT 映像）。
- 文件：state-storage-format §13／新增 §13.1（遷移）、wifi-credentials、
  state-system、state-activation、commands.md、docs/README 全部改路徑。

**上板實測（CP-F，OTA 1,495,696 B／sha `e39e4dd5…`）**
- 升級後：`/config/store.ncst` **404**、`/cache/store.ncst` **200**，
  `db {n:1,gen:5}` 與升級前一樣（憑證／generation 冇變）。
- 遷移後寫入：`add` → `{n:3,gen:6}`；`.bak` 出現在 `/cache/`。
- 重開機：`{n:3,gen:6}`（由 cache 讀返）；`clear` → `{n:1,gen:7}`、`.bak` 消失。
- `state.fast=1`；第一次開機 `store_us` 61 ms（遷移＋讀檔，一次性）。

**注意**
- `cache/` 由「可以全刪」變成「**只有 store.ncst 唔可以刪**」；
  將來如果有「清 cache」功能／腳本，要跳過它（header 已寫明）。
- 舊路徑 `/data/config/store.ncst` 遷移後唔會留副本；之後只寫 cache。

**驗證**：host 38/38（`ncStore_test` 用 temp path，唔受遷移影響）。

<a id="7-696"></a>

### 7.696 2026-12-07（manifest → `NCMANIF`；上傳／刪除自動入索引）

**用家問**：「文件系統也適合做進 `.ncst`」＋「確認上傳係咪自動記錄」。
**先答後半**：舊版**唔會** —— manifest 只由 `0x200B FILE_SCAN` 寫；raw `FILE_*`
上傳之後清單唔變，刪檔之後仍然留住（UI 看起來自動，係因為 UI 每次操作後自己
叫一次 rescan＝全樹重掃 2.1 s／27 檔）。

**新格式 `NCMANIF`**（NCSTATE 家族、`/data/cache/manifest.ncst`）
- header 16 B：`"NCMANIF\0" | ver u16 | reserved`；
  record：`type u8 | path_len u16 | path | payload | crc32 u32`；
  `SET`＝size＋sha256[32]＋flags、`DEL`、`FLAG`（confirm 只改 flags）。
- **逐筆 CRC**＋append-only：上傳只寫檔尾一筆，唔使重算全檔；斷電寫壞一筆，
  reader 停在那裡，之前 entry 全部仍然有效。
- 每筆 ~60 B（舊 JSON ~110 B：sha 由 64 hex 變 32 B binary）。

**自動記錄（decode tick 套用，handler 唔做 FAT）**
- `FILE_END` → SET（`.bak` 在 → `p=1`）；`FILE_DELETE` → DEL；
  `FILE_CONFIRM` → FLAG(`p=0`)。
- `FILE_UNDO`（內容變返舊版、sha 要重算）／開機見到冇索引檔 → 全量重建。
- `FILE_SCAN` 保留做 compaction；舊 `/manifest.json` 建成後自動刪。

**上板實測（CP-F，OTA 1,495,696→1,497,440 B）**
- 開機自動建 `/cache/manifest.ncst`（776 B、12 筆），舊 `manifest.json` 404。
- raw `FILE_*` 上傳 → **0.5 s 內**多一筆（`s`／`h` 正確、`p=0`），冇叫 scan。
- 覆寫同一檔 → `p=1`；`FILE_CONFIRM` → `p=0`；`FILE_DELETE` → 條目 0.5 s 內消失。
- 重開機 → 照讀 NCMANIF（12 筆），唔會重新掃描。
- 檢視器：`/api/ncbin?path=/cache/manifest.ncst` → kind `ncmanifest`、18 條 record
  （12 SET＋測試留下的 DEL／FLAG，append-only 正常）。

**測試**
- host **39/39**：新增 `ncManif_test`（header／SET／DEL／FLAG **golden bytes**＋CRC／
  截斷／未知 type／超長 path）。
- WebMaster **333 passed / 1 skipped**：新增 `test_ncmanif.py` 6 項，
  其中 C 與 Python 用**同一組 golden bytes** 互相釘死，格式唔會兩邊漂移。

**未做／注意**
- 索引 append-only，長期大量改檔會長大；`FILE_SCAN` 會 compact（正常 200 檔 ~12 KB）。
- SD（`target=1`）仍然未支援。
- `pending` 的來源仍然係「`.bak` 存在」（同舊 JSON 一樣）。

<a id="7-697"></a>

### 7.697 2026-12-07（WebMaster：**刷新**同**重建**分開兩粒掣）

**用家問題**：有時只想「重新獲取索引」，但 UI 個掣係「重建」（全量 FILE_SCAN）。
**實情**：檔案頁本來有「重建索引」＋一粒無字 `⟳`（只 loadManifest），但 **IDE 樹個
`⟳` 係重建** —— 同一個 icon 兩種行為，難怪撞板。

**實情 2**：`switchView('files')` 會把 `files` 轉去 `ide`（舊「檔案」頁已併入 IDE），
所以用家日常見到的其實是 **IDE 檔案樹**左上角那個 `⟳` —— 它正是「重建」。
真正要改的是 IDE 那粒。

**改動**
- **IDE 檔案樹**（真正會用到的介面）：**`⟳`** = 刷新（只 GET `/api/manifest`，
  tooltip 寫明唔會掃描）、**`重建`** = FILE_SCAN 全量重掃（文字掣，tooltip 寫明重算 sha）。
  兩個字元加起來放得落，唔會再擠成直排。
- 檔案頁（已併入 IDE，仍然保留）：`⟳ 刷新` ＋ `重建索引`。
- 新 `refreshIndex()`：重讀索引＋toast「索引已更新（N 個檔）」；未建立索引就提示按重建。
- 存檔／上傳／刪除之後由 `rescan()` 改為只 `loadManifest()`（§7.696 已自動記錄）；
  `undo` 例外：等 1.2 s 讓 firmware 全量重建完再讀。
- 前端 JS 版本 `?v=` n2 → n3（cache-busting，唔會食舊 cache）。

**實測（真瀏覽器＋真板）**
- IDE 樹頭：`⟳`＋`重建`，tooltip 分別係「只重讀索引」同「FILE_SCAN 重算 sha」。
- 按 `⟳` → toast「索引已更新（12 個檔）」、foot「12 個檔」，冇 FILE_SCAN。
- 按「重建」→ manifest 由 **1044 B／18 條**（append 痕跡）compact 成 **776 B／12 條全 SET**。

**文件**：`esp-webmaster-test.md` §2.1 改寫（兩粒掣、`/cache/manifest.ncst`、唔需要手動重建）。

<a id="7-698"></a>

### 7.698 2026-12-07（模式目錄抽出來：`NCMODES`＋`0x3101/0x3107` 由它答）

**背景**：板上有三套互不相通的「模式」——`CP_MODES[4]`（UI 卡，寫死）、
`k_pixel_modes[5]`（UI items，寫死）、`/data/pixel/modes/*.json`（pixel 引擎）。
CP-F 冇 pixel → `0x3101` 連 handler 都冇（timeout），UI 只可以顯示假資料。

**定案（用家）**
1. **單一目錄**：控制多個節點用「廣播同一個 mode id」，唔會每個節點一份。
2. **最後寫入者勝**：local 掃描／remote 查詢都整份覆蓋；pixel 冇回寫機制，安全。
3. **先取 id 佔位、再取詳情**：同 mp 的 `set_remote_list()` → `set_remote_detail()`。

**做咗**
- 新 component `components/sys/mode`：`NCMODES`（`/data/cache/modes.ncst`）——
  header 20 B＋record（id u16、name），整份原子覆寫，`.bak` 復原，2 s 節流。
  API：`set_local()`／`set_remote_ids()`／`set_remote_name()`／`find()`。
- `0x3101/0x3102`、`0x3107/0x3108` **由 catalog 答**（唔再依賴 pixel 任務）；
  pixel 任務內重複的 `0x3101` handler 已刪。
- pixel：`nc_px_layer_load_all()` 成功 → `nc_mode_catalog_set_local()`（source=local）。
- B02 開機 `nc_mode_catalog_boot()`（缺檔＝空目錄；有 `.bak` 就復原）。
- `status cfg.modes = {src, n}`：source（0 無／1 local／2 remote）＋筆數。
- 文件：[mode-catalog.md](../03_notes/mode-catalog.md)；magic 表加 `NCMODES`。

**上板（CP-F，OTA 1,500,544 B）**
- `0x3101` 之前 timeout → 現在回 `0x3102`（`00 00`＝type 0、count 0）；
  `0x3101 type=1` → `01 00`；`0x3107 (1,2)` → `0x3108`（total_ms 0、空名）。
- 目錄檔未建立（CP-F 冇 local／remote 來源）→ 開機 log「未有目錄 → 空」；
  `status cfg.modes = {src:0, n:0}`。
- Matrix LED 板 build OK（pixel feed 編得過，未上板）。

**未做（下一步）**
- 面板 remote fetch client：`0x3101→0x3102`、逐筆 `0x3107→0x3108` 寫入目錄。
- UI 模式卡改讀目錄（`CP_MODES` 仍然寫死）。
- 選擇持久化（`last_mode_id` 入 NCSTORE）＋UI confirm 時送 `0x3105`。

<a id="7-699"></a>

### 7.699 2026-12-07（模式流程測試環境：乾淨底＋harness；CP-F mock 映像 panic）

**用家指示**：先建立「乾淨、乜模式都冇」嘅底，再按
① JSON 文件建立模式 → ② 倒數發送 → ③ 緩衝文件輸入 → ④ 指令取回 測試。

**做咗**
- `tools/mode_test.py`（新）：`status／clean／json／set／buffer／fetch／all` 七個 stage，
  每步印 PASS／SKIP／FAIL 同證據；SKIP = 目標板冇 pixel（唔當失敗）。
- **乾淨底實測（CP-F，display 映像）**：
  `status cfg.modes={src:0,n:0}`、`0x3101` 回 0 筆、`mode_test.py clean` PASS。
- 為跑 ②③，建了測試 project `ports/project/S3/ESP32-S3-Control-Panel-F-ModeTest`
  （CP-F 硬件＋pixel＋content、driver.json LED **mock**、唔開 display），build OK
  （840.8 KB），OTA 後 `act.run` 有 led；上傳樣本 content（effects／map／modes／registry）。

**結果：pixel 任務一起就 panic（已回復）**
- 開機 `tm: start [pixel_encode_task]` 之後即刻 `Guru Meditation (LoadProhibited)`，
  連續 3 次 → 自動入安全模式（跳過 pixel／render）。
- backtrace（addr2line）：`heap_caps_get_largest_free_block` ←
  `spi_flash` get_buffer_malloc ← FAT/WL 讀取（`ff_wl_read`）；即係**讀 FAT 時
  heap 已經爛咗**。
- 未定論：可能係該板 pixel／content 路徑本身、或者樣本只有 `*.json` 而冇
  `*.nce` 編譯效果（loader 用 `.nce` 認 effect）。唔係 catalog 寫入路徑
  （開機只讀目錄，`save_now` 未跑過）。
- **已復原**：刷返 display 映像（`ESP32-S3-Control-Panel-F.bin`）、還原
  tasks／driver、清走樣本 pixel 內容；board 回到 `act=sdio,spi,tft,usb`、
  `modes={0,0}`。

**隔離結果（同日第二輪）**
- `tasks=[render]` → **正常**（mock 輸出層 OK，環建立）。
- `tasks=[paint, effect]`（冇 render／環）→ 正常；paint 只 log「找不到 prd 環」，
  而且 `content_start_pipeline` 喺冇環時**提早 return**，所以 catalog 唔會被餵
  （解釋了為何 modes 一直 0）。
- `tasks=[render, paint]`＋**空內容** → **Interrupt WDT**。
- `tasks=[render, paint, effect]`＋有內容 → **LoadProhibited**（heap 損壞，FAT 讀取時）。
- 結論：**catalog 服務本身正常**（0x3101/0x3107 有答）；係 CP-F 這塊板的 pixel
  **paint 路徑（mock 後端）本身會死**，同 catalog 無關。已再度刷返 display 映像、
  還原 configs、清空 `/pixel`（`modes={0,0}`、`act=sdio,spi,tft,usb`）。

**下一步（等拍板）**
- 用有 pixel 的板（Matrix／Show）跑 `mode_test.py all`；或者
- 另開一條 bug 查「paint＋mock 環」的 IWDT／heap 損壞（呢個係獨立嘅 pixel bug）。

<a id="7-700"></a>

### 7.700 2026-12-07（CP-F 上跑通模式管線＋UI 模式卡改讀目錄）

**panic 真因（不是 pixel bug、也不是 catalog）**
- paint 的 `on_start`（`content_start_pipeline`）是在 **main task** 上下文跑的
  （`start_slot → on_start`），會 `opendir`／讀 JSON。
- 測試 project 冇繼承 CP-F 正式 project 的 `CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192`
  → **main task 爆棧**，表現成 FAT 讀取時的 heap 損壞（LoadProhibited）／IWDT。
- 修法：ModeTest project 加 `CONFIG_ESP_MAIN_TASK_STACK_SIZE=12288`（留餘裕）。

**修好之後：CP-F 上全套流程 PASS**（`tools/mode_test.py`）
- `reset`：清走模式檔 → `modes {src:1,n:0}`、`0x3101` 0 筆。
- ① JSON：上傳 `/pixel/modes/demo.json` → `0xF06F` reload → 清單 `0x103`、
  `0x3107` 名 `demo`。
- ② 倒數：`0x3105 type=1 id=3 delay=4000ms` → 倒數期間 `0x3103` 仍然 id=0／run=0，
  4 s 後 id=3、elapsed≈628ms、run=1。
- ③ 緩衝：FILE 三連上傳 `demo_buf.json` → 清單 `[0x103,0x104]`。
- ④ 指令取回：`0x3101` 2 筆；逐筆 `0x3107` → `demo`／`demo_buf`。
- （測試工具修正：MODE_SET 冇 ACK → 用 0.3 s timeout，否則等 3 s 會令倒數觀察失效；
  `0x3108` 的 name 長度在 offset 6，不是 8。）

**UI 模式卡改讀目錄（同一個真相）**
- `nc_ui_spec.c`：刪 `CP_MODES[4]`（Aurora／Sweet Rain／Ember／Tide 寫死），
  改 `cp_mode_count()/cp_mode_name()` 讀 `nc_mode_catalog_*`；目錄空顯示
  「（未有任何模式）」；計數 `x / n`；旋鈕邊界按目錄長度。
- `nc_ui_data.c`：`pixel.modes` items 改由目錄出（id/name），不再寫死 5 個。
- display_task `REQUIRES ... mode`。
- 板上實測（combined 映像 display+pixel+content）：`page control_panel`、
  42 widgets、errors 0；`modes {src:1,n:2}`；UI 模式卡顯示 `demo`／`demo_buf`。

**目前板子狀態**：跑 `ESP32-S3-Control-Panel-F-ModeTest`（display＋pixel mock＋
content），`act=sdio,spi,led,tft,usb`、`0x3101` 2 筆、目錄 `source=1`。

---

[← 上一頁](page-06.md) · [索引](../status.md) · [下一頁 →](page-08.md)
