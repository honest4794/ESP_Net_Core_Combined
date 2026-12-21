# LVGL Studio（左：項目自己的 LVGL 復現；右：HTML 設計）

> **一句話**：一個**設計項目**＝**一套 HTML 設計**（右邊，人睇／人改）＋**一套 LVGL
> 模擬器真實復現**（左邊，真 LVGL 畫的 widget 樹，`fw/<分頁>.json`）。
> 兩邊跟住**同一個項目／同一頁**：切項目＝左右一齊切；切分頁＝左邊換去該頁復現。
> 左邊**只有真 LVGL（WebAssembly）**；JS 版對照就係右邊份 HTML 設計，所以左邊
> 冇「真 LVGL ⇄ JS canvas」切換掣（2026-12-09 移除）。
> 底下「模擬 UI」同「真機硬件」兩組操作完全分開（真機經 `0x1401 HW_CTL`）。

> **2026-12-17 用家定案（工具／firmware 分家）**：WebMaster 網頁工具同 firmware **完全獨立、唔共享 UI
> 設計**。LVGL Studio 讀寫嘅係**工具工作區 `web_tools/ui_design/`**（`targets/` HTML 設計項目、
> `variants/` 快照、工具 `pages/` 工作副本）；firmware 正式版本喺 **`firmware/components/ui/lvgl/`**（build
> 唯一來源；冇 targets／variants）。兩邊唔會互相讀寫；工具改動唔會自動入 firmware。出貨流程：喺工具
> 揀 `targets/<name>/fw/*.json` → 抄去 `firmware/components/ui/lvgl/pages/`（＋更新 `project.json` pages）→
> `tools/ui_spec.py check` → build。下面舊「`ui_design/`」字眼如指工具側＝`web_tools/ui_design/`。
>
> **2026-12-07 重整**：舊版只有**一套**復現（全 studio 共用 `web_tools/ui_design/pages/*.json`），
> 所以任何項目㨂邊個都係見到同一個模擬畫面。現在復現係**每個項目自己一套**
> （`targets/<項目>/fw/`），冇 `fw/` 就明示「未復現」，唔會再偷畫其他項目。

## 1. 開啟

```bash
./web_tools/web.sh                  # 跟 settings.json（預設 8010／8011）
# 或者：cd web_tools/webmaster && python3 launch.py --sim   （冇板都可以試）
```

- WebMaster 左邊 rail 按「LVGL」，或者直接開 `http://127.0.0.1:8010/#lvgl`。
- 舊網址 `/lvgl` 仍然可用：server 會 **307 轉去 `/#lvgl`**（唔會再有第二份 HTML）。

### 網址就係「我們現在做邊個項目」

`#lvgl?t=<項目>&p=<分頁>` —— 換項目／分頁會即時寫返上網址（`replaceState`，唔會整多條歷史），
**貼條 link 去地址欄就會轉過去**（`hashchange`，唔需要 reload）：

| 寫法 | 意思 |
|---|---|
| `#lvgl?t=ashare-amoled` | 用 **slug（id）** |
| `#lvgl?t=A股 AMOLED 看板` | 用 **項目名**（中文名都可以，會自動 URL-encode） |
| `#lvgl?t=renderdock` | 用**部分名**（唯一命中就揀它） |
| `#lvgl?t=renderdock-glass&p=pixel_controller` | `p`＝**HTML 分頁 id**（唔同名綁定的復現頁會自動跟） |
| `#lvgl?t=nonsense` | 認唔到 → 留在目前項目，網址寫返正確值（唔會亂跳） |

- 寫返上網址的一律是 **slug**（穩定、改中文名都唔會斷 link）。
- 上次開過的項目會記在 `localStorage["espwm_lvgl_target"]`：冇 `?t=` 時用它，
  再冇才落預設（`renderdock-glass`）。所以 reload 之後仍然係你上次那個項目。
- **右邊任何模式（預覽／編輯／JSON）都會跟網址**：貼 `#lvgl?t=…&p=…` 入去，就算
  上次停喺 JSON 模式，都會開返同一項目／同一頁（2026-12-09 修）。
- 換頁時如果**呢一頁未有復現**，左邊唔會偷偷畫第喲頁：會出
  「「某某」呢一頁未有 LVGL 復現」＋ 下拉顯示「（此頁未復現）」。

![LVGL Studio 已併入 WebMaster view](../assets/lvgl-studio-integrated-2026-12-06.png)

## 2. 介面（左右都顯示設計）

| 區 | 做什麼 |
|---|---|
| 頂：設計項目 | **下拉選單**：每個風格／完整設計一個項目；揀一個＝**左右兩邊同時切**。右邊有 `復現 n 頁 · 覆蓋 x/y` chip、`＋ 復現`、`匯入`、`刪復現` |
| 左：LVGL 模擬器 | **該項目自己的復現**（`fw/<頁>.json`），**永遠係真 LVGL（WebAssembly）**——通用 interpreter，各復現頁有 focus／scroll／四操作；**冇 JS canvas 切換**（JS 版對照＝右邊 HTML 設計）。header 有復現頁 select（只列本項目的頁，`◦`＝未掛 HTML 分頁）；footer 顯示頁名／焦點／history（焦點由 wasm 上報） |
| 右：HTML 設計 | HTML 設計稿：**預覽固定在這個位置**（唔浮動）；header 有項目／分頁下拉；`編輯` 切去寫 HTML、`JSON` 睇／改**該項目的復現 JSON**／元件樹／設計版本；footer `★ 設為主控` |
| 下左：模擬 UI 操作 | 旋鈕 ◀／旋鈕 ▶／確認／返回 → **只影響左邊模擬器**；鍵盤 ← →／Enter／Esc 一樣；**四個操作，畫面唔接受滑鼠點擊**（同舊項目 encoder 理念） |
| 下右：真機硬件操作 | 同一組操作，但會送 `0x1401 HW_CTL` 去已連接實板；**唔會**影響左邊模擬 |
| 外殼（共用） | rail／頂部連線 strip／底部終端＋活動／status bar 都係 WebMaster 本身；真機送出會入終端同「活動」 |

- 版面：頂部項目下拉 ＋ 左右**各半**（1fr／1fr，右邊最少 340px）；兩邊**畫面一樣大、上下對齊**。
- **同一個設計、兩份嘢**：右邊係設計稿（HTML），左邊係它嘅 LVGL 復現（JSON）；切項目／
  分頁兩邊一齊同步。
- **未復現唔會造假**：項目冇 `fw/` 就出「呢個設計項目未有 LVGL 復現」＋三個動作
  （`＋ 開一頁復現`／`由工具工作區匯入`／`去 JSON 睇`），唔會借用工具工作區 pages 或者上一個項目嘅頁。
- **HTML 先行**：改風格／排版／文案用右邊 HTML（快、彈性大）；改好之後才由 agent 逐步
  抄去 `firmware/components/ui/lvgl/pages/*.json`，再 build／上板（LV 版本到時同呢份設計對齊）。
- **主控頁＝滾動選單**：320×240 一屏大約 3–4 行，其他分頁向下捲；唔好逼一頁顯示晒所有嘢。
- **操作只有四個**：旋鈕 ◀／旋鈕 ▶／確認／返回；設計稿只考慮 encoder 導覽，唔靠 touch／滑鼠。
- **UI 上冇「返回」**：返回係實體操作（旋鈕按鍵），唔係畫面元素——分頁標題置中，
  設計稿唔好畫返回掣；模擬器／真機嘅「返回」操作會直接返主控。
- 窄窗（≤1000px）會自動改成上下排、可捲。
- 右邊內容切換：`編輯`（HTML 預覽 ⇄ 編輯器）、`JSON`（工具工作區 JSON／元件樹／設計版本）。
- 真機操作只有外殼連到**實板**才啟用；連「模擬裝置」時 disable 並講明原因。
- Studio 是 SPA view：切去其他 view 再回來會保留頁面／焦點／工作副本。

## 3. HTML 設計（右邊）

**概念**：一個**設計項目**＝一整個設計（一個完整 UI）；項目入面自己一組**分頁**（tabs）。
**唔同風格／唔同完整設計各自一個項目**（例如 `renderdock-glass`、`ashare-amoled`），
唔好塞同一個項目嘅不同分頁——咁樣最易理解、亦最容易分別演進。
可以同時有多個項目，頂部「設計項目」下拉直接揀；`＋ 項目` 開新（頂部 bar 或編輯 toolbar）。

### 3.0 分頁有兩種角色：主控畫面／分頁

每個分頁都有一個 `role`：

| role | 意思 | 顯示 |
|---|---|---|
| `home` | **主控畫面**——項目一打開（真機＝開機）直接入呢一頁 | ★ 標記（分頁 dropdown／tabs 前面） |
| `page` | **分頁**——由主控畫面分支入去嘅頁 | 冇標記 |

- 一個項目**永遠只有一個** `home`（server 會 normalize：冇就第一頁，多過一個只留第一個）。
- **主控畫面唔一定係 control panel**：可以係播放器。用家要「開機直接做播放器」時，
  把播放器頁設為主控就得（例：`renderdock-glass` 的 `player`）。
- 設定方法：預覽 footer 的 `★ 設為主控`（或編輯模式分頁列 `★ 主控`）——
  把**目前分頁**升為主控，原本主控自動變返普通分頁；即時自動儲存。
- 工具入項目會自動入 `home`；喺項目內切換睇其他分頁**唔會**改主控。

![左右都顯示設計：左邊可操作模擬器／右邊 HTML 設計目標（RenderDock）](../assets/ui-simulator-2026-12-06.png)

| 操作 | 位置／做法 |
|---|---|
| 揀項目／開新項目／刪除項目 | 頂部「設計項目」下拉；`＋ 項目`；刪除喺編輯 toolbar `刪除` |
| 切分頁／加分頁／刪分頁 | 左右分頁 select（同步）；編輯 mode tabs、`＋ 分頁`、`✕ 分頁` |
| 設主控畫面（開機進入） | 預覽 footer `★ 設為主控` 或編輯分頁列 `★ 主控`；★ 表示而家係主控 |
| 寫 HTML | 按 header `編輯` → 同一個位置變編輯器（CodeMirror，HTML tag 高亮）；`Ctrl/Cmd+S` 即刻存 |
| 預覽 | 按 `預覽` 返回：設計稿固定坐喺「設計目標」位置，**同左邊模擬器一樣按可用空間等比放大、上下置中** |
| 模擬 | 左邊設計模擬器＋下面四個操作：旋鈕 ◀／旋鈕 ▶／確認／返回 |
| 儲存 | 改完 **1.2 秒自動儲存**；`儲存`／`Ctrl/Cmd+S` 立即寫檔；dirty chip 顯示「未儲存／已同步」 |
| 重新載入 | `重新載入` 由 `web_tools/ui_design/targets/` 重讀（有未存改動會先問） |

**檔案格式**（喺 repo，可以入 git）：

```text
web_tools/ui_design/targets/<項目>/
  project.json      version=2／id／name／home／pages[{id,title,role,file}]／fw{start,bind}／updated_at
  pages/<id>.html   每個分頁一份 HTML（320×240 設計稿）
  fw/<id>.json      該分頁的 LVGL 復現（同 firmware/components/ui/lvgl/pages/ 同一種 spec）
```

```jsonc
// project.json（v2）
{ "version": 2, "id": "renderdock-glass", "name": "RenderDock 玻璃膠囊",
  "home": "home",                       // 主控畫面（開機預設進入）
  "fw": { "start": "control_panel",     // 模擬器先畫邊頁（預設＝第一個 fw 頁）
          "bind": { "control": "control_panel" } },   // HTML 分頁 id → 復現頁 id（同名可省）
  "pages": [
    { "id": "home",   "title": "主頁",     "role": "home", "file": "pages/home.html" },
    { "id": "player", "title": "播放器",   "role": "page", "file": "pages/player.html" }
  ] }
```

- 舊格式（只有 `start`、冇 `role`）會自動 migrate：`start` 嗰頁當 `home`。
- `fw` 區塊由復現 API 維護；`PUT /api/lvgl/targets/{slug}`（存 HTML）**唔會**清走它。

- 呢啲係**工具工作區**嘅設計目標＋模擬器復現（`web_tools/ui_design/targets/`），**唔會**入 firmware
  build（`ui_page_pack.py` 只讀 `firmware/components/ui/lvgl/`；`ui_spec.py` 預設只掃 `firmware/components/ui/lvgl/pages/`）。
- 傾好之後，agent 照 HTML 稿抄去 `firmware/components/ui/lvgl/pages/*.json`（＋project.json pages），再跑
  `python3 tools/ui_spec.py check`（預設讀 `firmware/components/ui/lvgl/`）＋baseline，最後 build／上板。
- 工具工作區檢查：`python3 tools/ui_spec.py check --ui-dir web_tools/ui_design`。
- 詳見 [`web_tools/ui_design/targets/README.md`](../../web_tools/ui_design/targets/README.md)。

### 3.1 復現頁（`fw/`）—— 每個項目自己一套

**點綁定**：預設**同名**（`pages/control.html` ⇄ `fw/control.json`）；唔同名就喺
`project.json` 的 `fw.bind` 寫死（例 `control` → `control_panel`）。`fw.start`＝打開
項目時模擬器先畫邊頁。

**點入 wasm**：真 LVGL wasm 內建只有韌體那一套頁（build 時 `--preload-file`）。項目復現
係喺**執行期**寫入 wasm 的 MEMFS：`FS_createDataFile('/data/pages', '<id>.json', …)` 全部
本項目頁面 → `ccall('sim_load_page','<id>')` 重畫。所以**換項目／換頁／改 JSON 都唔需要
重新編譯 wasm**。

**點編輯**：左邊揀好頁 → 右邊 `JSON` → 改 → `套用到模擬`＝寫入 `fw/<id>.json` ＋ 真 LVGL
即刻重畫（同一個動作，唔會改動 firmware 正式設計 `firmware/components/ui/lvgl/` 或工具工作區 `pages/`）。

寫復現 JSON 的四個硬限制（顏色只認 `0xRRGGBB`／中文字型只有 `zh`(16) 同 `zh_s`(12，224 字)
／真 LVGL 只建 `obj`/`label`/`slider`/`bar`／`list`/`switch`/`chart`/`icon` 唔會出現喺
真 LVGL 模擬器）
詳見 [`web_tools/ui_design/targets/README.md`](../../web_tools/ui_design/targets/README.md)。

### 3.2 復現頁 renderer：只有真 LVGL（wasm）（2026-12-09 重寫＋移除 JS 切換）

- **左 pane 只有真 LVGL（WebAssembly）**，**所有復現頁**都有真 LVGL 的焦點／捲動／四操作：
  - `sim_main.c` 係一個通用 interpreter：讀 `fw/<id>.json` 的 `obj`／`label`／`slider`／
    `bar`＋`scroll` 容器，按 `doc.nav` 次序建 focus；旋鈕＝移焦點（scroll 容器自動捲）、
    確認＝把 widget 的 `on_press` action `postMessage` 上報 WebMaster、返回＝離開調整／
    由 WebMaster 返回上一頁。
  - `pixel_controller`（wasm 舊名 `control_panel`）仍然係專用 harness：輪式模式
    （上下行／綠點／1/4／roll）＋亮度 31 格，兩段式操作同 firmware 一致；
    `79-lvgl.js` 以 `WASM_HARNESS_ALIAS` 寫同名別名載入。
- **分層操作（2026-12-20，對齊舊 mp_Net-Core LVGL `nav.py`）**：第一層 `doc.nav`
  只放「區塊」（可以係一張清單／一個數值區／一粒掣）。旋鈕喺第一層＝移 focus；
  confirm 喺可編輯區塊＝入第二層（focus 框由綠轉**琥珀**），嗰陣旋鈕只調值或
  搬清單游標，唔會移 focus；再 confirm 或 back ＝收返第一層（唔 rollback，
  同舊 `nav.exit()` 一樣）。第一層 back 才返 history 上一頁。
  - `now_setting` 第一層 10 項：啟用、頻道、加密、**可選清單**、**已選清單**、
    掃描／加入／移除／套用／清除。頻道、可選清單（3 行）、已選清單（FF＋peers）
    要 confirm 入去先用旋鈕揀；加入用可選游標，移除用已選游標（FF 不可移除），
    套用仍然係唯一 commit（只係模擬器入面嘅 toast）。
  - `remote` 第一層 6 項：**節點清單**＋掃描／綁定／解除／取清單／取細節；
    confirm 入節點清單先用旋鈕改 `selected`（即場更新目標）。
  - `pixel_lab_pca` 第一層 3 個區：**目標組**、通道、掃描（output 區已拎走）；
    confirm 入區之後旋鈕即改（目標 0..2、channel 00..15＋16＝全部一圈，初始 16）。
    版面係簡潔雙卡：左卡 target（`0x40`→`0x41`→`0x70 廣播`）＋底部掃描；
    右卡係 **方案 H：選中 channel 大字**：header `選中通道`＋`I2C0`；48px
    `numXL` `00`..`16`（16＝全部，初始 16；dx=0、dy=-26；**上限唔顯示**）；y=100
    細分隔線；focus wrapper `pca_channel_txt` x4,y22,w176,h110。
    **已拿走 16 點索引同 output 2048/4095**；底部只用 `呼吸`／`選中` 兩條
    72×4 bar（x12／x100、labels y135、bars y149；`pca_breath_fill`／`pca_sel_fill`），無 %；
    amber badge。**冇中央亮度圖、冇 %、冇腳位／die**；`channel` 初始 **16＝全部**（大字置中）。
    **只在 confirm 入 channel 編輯時先設 00 開始**，編輯中一圈 00..15→16；
    confirm／back 退出編輯或換頁即返 16＝全部，其他時間都當全選。
    掃描中按鈕轉「掃描中...」、badge「掃描中」。
    **已丟低**舊頁 online `●○`、同步、IO/pins 全行、白晶片、DIP／die 全部。
  - `pixel_lab_rgb`／`apa` 也套 PWM H **雙卡**版型：左卡 104×168（x12,y42）＝`目標`
    ＋總線 rows（RGB `GPIO 1..3` 三條、APA `SPI0`／`SPI1` 兩條；每 row 右邊細字
    顯示 LED 長度 600／300）＋底部 `套用`（`lab_apply`, `on_press:"lab.commit"`）。
    右卡 184×168（x124,y42）＝accent rail、`選取 INDEX`／`IO —`、48px `numXL`
    3 位數 index（初始 `000`，範圍 0..len-1；dx=0、dy=-26；**上限唔顯示**）；
    y100 分隔線；**已拿走 16 點／進度條 `lab_pos_track`**。focus `idx_box` x128,y64,
    w176,h110。底部 `呼吸`／`選中` 兩條 72×4 bar（x12／x100、labels y135、bars y149），無 %；
    RGB accent `0x3DDC97`、APA `0xB18CFF`。`nav`＝`lab_targets`／`idx_box`／`lab_apply`；
    三頁同樣兩段式：confirm 入 `目標`／index 先旋鈕改，confirm／back 收返第一層；
    confirm `套用` 才 `lab.commit`。index 一圈 0..len-1（冇 16＝全部、冇固定 16 點）。
    `settings` 嘅 Wi-Fi、`now_setting` 開關、各頁掣／掃描都係 confirm 即做（冇 editing）。
  - 實作：`79-lvgl.js` 的 `simSpecialRotary`／`simPreConfirm`／`simPreBack` 管 page
    flow；wasm 新增 `sim_set_edit(1/0)` export 令非 slider 都有真琥珀框；換頁
    會清頁面 editing 狀態，返回會還原上一頁 focus index。
- **冇 JS canvas 切換掣**：JS 版對照就係右邊份 HTML 設計，左邊再畫一次只會混淆。
  JS canvas 仍留喺 DOM 做內部 layout／元件樹計算（`.lvgl-stage .lvgl-device` 一律
  `display:none`），唔會顯示、亦冇 localStorage 選擇。
- **畫面尺寸**：wasm iframe 內 SDL canvas 係 320×240，WebMaster 注入 CSS 將 `#canvas`
  放大到左 pane 可用大小（`image-rendering:pixelated`），唔會細細塊。
- **四操作同鍵盤同一個入口**（`simOp`）：全部直接入 wasm；「返回」喺唔係調整中會當
  **換頁返回**（history 上一頁），唔會俾 `sim_back` 食咗；鍵盤 ←→／Enter／Esc 同
  畫面上四粒掣行為一致。焦點 footer 由 wasm `postMessage` 上報（`（真 LVGL）`）。
- **左右一齊切**：wasm 的 `page.enter` action 交 WebMaster `enterPage()`——會同步右邊
  HTML 分頁、寫返網址 `p=`、push history；右邊分頁 dropdown 亦會叫返左邊去對應 `fw` 頁。
- **選定框顏色**：wasm 目前固定用品牌綠（`0x3DDC97`），第二層 editing 用琥珀
  （`0xF5A83C`）。（舊稿講 `doc.focus_color` 會用，但 `sim_main.c` 未讀呢個欄位；
  以實作為準。）真 LVGL 用 `lv_layer_top()` 上嘅圓角框。
- **滾動容器**：`obj` 加 `"scroll": true` 就係 scroll viewport（子座標＝內容座標）：
  wasm viewport clip、內建 content obj 捲動；focus 走出範圍自動捲。主頁 9 行選單
  就係用呢個機制（一屏 4 行＋第 5 行露少少）。
- **動畫（2026-12-09 補回）**：焦點框呼吸光環（border opacity 140↔255、700 ms
  來回）＋換焦點 260 ms ease-out-back 滑動（所有頁）；控制面板模式輪 190 ms
  roll（label＋綠點 translate_y ±7→0）＋中間綠點 scale 256→300 脈衝。
- **renderdock-glass 現況（2026-12-20：8 分頁＝home＋7 個功能頁）**：`home`／
  `pixel_controller`／`pixel_lab_pca`／`pixel_lab_rgb`／`pixel_lab_apa`／`remote`／
  `now_setting`／`settings`。`ports`（NC4 links／路由表）同 `system`（heap／節拍／
  開機秒）兩個靜態 dashboard 冇 nav、亦唔在舊 project 七頁，已由 RenderDock 移除；
  firmware UI snapshot 仍保留佢哋（未 build／未 OTA）。每頁 `fw/<id>.json` 照
  `pages/<id>.html` 重畫（hex 顏色＋真機字型）。`fw.start = home`。
- **wasm build**：`static/wasm/lvgl/index_20261220c.*`（emsdk 7.0.3 今回＋LVGL 9.6；
  `LV_USE_FS_MEMFS` 必須開，否則 binfont 載入失敗→中文變方格）。
  重建步驟見 [`web_tools/wasm/README.md`](../../web_tools/wasm/README.md)；改
  `WASM_SRC`／script version 才可避免 cache 舊 js 配新 wasm。
- 回歸測試：`tests/test_lvgl_studio.py::test_renderdock_target_fw_covers_every_html_page`
  會擋「某分頁冇復現／nav 指去唔存在 id／非 hex 顏色」；
  `test_wasm_sim_build_present` 驗 build 產物同 export 齊。

### 3.3 舊 HTML 設計稿 `data-*` 約定（歷史；現時真 LVGL 路徑唔讀）

> 2026-12-09 之後左 pane 係真 LVGL wasm，操作由 **`fw/<id>.json` 的 `nav`＋
> `79-lvgl.js` flow**決定，下面 `data-*`／`window.sim*` 係更早 JS canvas 原型
> 約定，右邊 HTML 設計稿保留做設計參考，**唔會**再驅動左邊模擬器。

| 屬性 | 模擬器行為 |
|---|---|
| `data-page="<pageId>"` | 確認 = 跳去該分頁（左右一起切） |
| `data-action="home"` | 確認 = 返主控畫面（**但 UI 唔好畫返回掣**：返回係機身操作） |
| `data-nav` | 可聚焦，但確認唔跳頁（交俾稿內 JS） |
| `data-edit="mode"`／`"brightness"` | 選取 = 整個外框；確認 = **進入調整**（頁面可亮內框）；調整中旋鈕 = `window.simAdjust(kind, ±1)` 改待選值；確認 = `window.simCommit(kind)` 才真正套用，再退出調整 |
| `button`／`a`／`[role=button]` | 自動加入聚焦清單 |
| （冇上述屬性） | 純顯示，唔會入焦點 |

- **兩段式操作**（同舊 project）：旋鈕選區塊 → 確認進入調整（focus 環變琥珀）→
  旋鈕改數值 → 確認完成；返回鍵喺調整中先離開調整，再按才返主控。
- 調整區塊要有 `data-edit`；頁面自己實作 `window.simEnter/simAdjust/simCommit(kind, …)`
  更新畫面（例：控制面板的模式輪：選擇中只移動游標，確認才切換；亮度 0–31），
  模擬器只負責焦點同按鍵，唔會寫入你份稿。
- 旋鈕 ◀／▶（或鍵盤 ←→）＝移 focus（清單會自動捲）／調整中改值；
  確認（Enter）＝入去／完成；返回（Esc／機身鍵）＝離開調整／返主控。
- **UI 上冇「返回」**：分頁唔畫「‹ 返回」，標題置中；返上一層純粹係實體操作。
- focus 環係模擬器注入的 **inset box-shadow**（畫喺元素內部），**唔會**寫入你份稿；
  咁樣滾動時環唔會被 `overflow` 容器剪走。
- 滾動清單要有 `padding`＋`scroll-padding`（同 `scroll-margin`）：最頂／最底嗰項嘅
  淺色邊框同 focus 環都要完整顯示，唔好貼住 scrollport 邊。

## 4. JSON 設計（復現編輯器）

右邊按 `JSON` 切去頁面 JSON／元件樹／設計版本。**現在改的是「目前項目的復現頁」**：
`套用到模擬`＝寫入 `targets/<項目>/fw/<頁>.json` ＋真 LVGL 即時重畫。

- 項目**未有**這頁的復現時，JSON 分頁仍然會顯示工具工作區設計（`web_tools/ui_design/pages/`；唯讀參考）；按
  `＋ 復現` 開一頁之後再改。
- 冇項目復現的情況（工具工作區 pages）依然只改記憶體，要 `設計版本／匯出` 才會落地。

## 5. 操作

| 意圖 | 模擬（左邊） | 真機 |
|---|---|---|
| 選區塊／改值 | 旋鈕 ◀／旋鈕 ▶（←→） | 同左，經 `0x1401 HW_CTL` |
| 確認／入去／完成 | 確認（Enter） | 同左 |
| 返回／離開調整 | 返回（Esc） | 同左 |

- **分層**：先選區塊（模式輪／亮度／ESP-NOW 兩張表／remote 節點清單／PCA 四區），
  確認進入調整（琥珀框），再旋鈕改值或搬游標；確認／返回收返第一層，第一層
  返回才走上一頁。RGB／APA 例外：跟舊 `SimplePage`，轉動即套用、confirm 冪等。
- **只有四個操作**；模擬畫面 **唔接受滑鼠點擊**（唔會因為誤觸而改頁面）。
- 真機操作要外殼連到實板才啟用；模擬裝置時 disable 並講原因。

## 6. Server API（Studio 用）

| Endpoint | 用途 |
|---|---|
| `GET /api/lvgl/design` | 讀工具工作區 `web_tools/ui_design` 全部頁面 JSON（工具 `pages/` 工作副本；唔係 firmware；toolbar「⟳」一齊重讀） |
| `GET /api/lvgl/font?role=zh\|zh_s\|icon` | 真機 `.bin` 字型（`zh`＝zh_hant_16／`zh_s`＝zh_hant_12／`icon`＝icons_16） |
| `GET /api/lvgl/designs` | 已存的設計版本（`web_tools/ui_design/variants/*.json`） |
| `GET /api/lvgl/targets` | 列設計項目（HTML 設計稿；含 `home`＝主控畫面、`fw`＝復現摘要） |
| `POST /api/lvgl/targets` | `{name}` → 建立項目＋預設分頁（starter HTML） |
| `GET /api/lvgl/targets/{slug}` | 讀整個項目（meta＋`home`＋每個分頁 HTML＋`role`＋`fw` 摘要） |
| `PUT /api/lvgl/targets/{slug}` | `{name?,home?,pages:[{id,title,role,html}]}` → 儲存（刪走嘅分頁檔一齊清；**`fw` 區塊會保留**） |
| `DELETE /api/lvgl/targets/{slug}` | 刪除整個項目 |
| `GET /api/lvgl/targets/{slug}/fw` | 讀該項目**全部復現頁全文**（`{start,bind,pages:[{id,meta,doc}],summary}`） |
| `PUT /api/lvgl/targets/{slug}/fw` | `{start?,bind?}` → 改起始頁／HTML↔復現綁定 |
| `PUT /api/lvgl/targets/{slug}/fw/{page}` | `{doc}` → 寫一頁復現（`root.type` 必填；沒有 `start` 時自動設為起點） |
| `DELETE /api/lvgl/targets/{slug}/fw/{page}` | 刪一頁復現（`start`／`bind` 自動修正） |
| `POST /api/lvgl/targets/{slug}/fw/import` | `{from:"ui_design"｜"<slug>", ids?, force?}` → 匯入復現頁（已存在唔覆蓋；`"ui_design"` 係 API 值＝工具工作區 `web_tools/ui_design/pages`，保持不變） |
| `POST /api/lvgl/hw` | `{type,id,label,value}` → 送 0x1401（單向，不等回覆） |
| `GET /lvgl` | 相容轉向：307 → `/#lvgl` |

## 7. 檔案／載入次序（同外殼一致，零 build step）

| 檔案 | 作用 |
|---|---|
| `static/index.html` 的 `<style>` | view CSS：`.lvgl-shell`／`.lvgl-stage`／`.lvgl-target-*`／`.lvgl-preview`…（全部用 `--bench-*` token） |
| `static/index.html` 的 `<section data-view="lvgl">` | view markup（項目下拉／設計模擬器／HTML 設計目標／兩組操作） |
| `static/js/79-lvgl.js` | view 模組：設計模擬器（左 pane 只有真 LVGL wasm；focus／四操作／跨頁導覽）／HTML 設計目標（預覽／編輯／項目／設計版本）／JSON 模式／API；用外殼的 `$`／`state`／`toast`／`api`／`logLine`。`window.__lvglStudioRev` 係載入版本印記（debug cache 用） |
| `static/js/75-shell.js` | `switchView("lvgl")` 叫 `LvglStudio.onShow()` |
| `static/js/10-connection.js` | `setConnected()` 之後叫 `LvglStudio.syncConnection()`（真機按鈕開關） |

## 8. 限制

- **真 LVGL 只支援 4 種 widget**：`sim_main.c` 只建 `obj`／`label`／`slider`／`bar`
  （＋`scroll` 容器）。`list`／`switch`／`chart`／`icon` 唔會出現喺真 LVGL 模擬器——
  左 pane 只反映真 LVGL 畫到嘅嘢；右邊 HTML 設計仍可見到呢啲元素，復現稿想一致
  就要遷就（例如用 obj＋label 砌行）。
- **wasm 的互動是通用 interpreter ＋ JS flow**：第一層 focus 跟 `doc.nav`；
  confirm／旋鈕喺非 slider 區塊的 editing 由 `79-lvgl.js` 的 page flow 處理，
  wasm 只係用 `sim_set_edit` 畫琥珀框；`on_press` action 交 WebMaster JS 處理／toast。
  不是真 firmware runtime（`0x310x` 等 action 只係模擬器 JS 狀態）。
  控制面板頁例外，保留輪式模式＋亮度 harness。
- 復現頁要落地去韌體，仍然係 agent 抄去 `firmware/components/ui/lvgl/pages/*.json`＋跑 `ui_spec`（預設讀 `firmware/components/ui/lvgl/`）＋build。
- 真 LVGL 唔 resolve theme token、中文字型只有 `zh`(16)／`zh_s`(12，224 字)。
- 左 pane 的 JS canvas 只係**內部 layout／元件樹計算**（DOM 留著但 `display:none`），
  唔會顯示；所以唔存在「兩邊 layout 差異」嘅用家可見問題。
- 真機 HW_CTL 需要 firmware 已包含 `action/hw_action`（fw `0ed125c` 之後）。
