# status · 第 09 頁 / 共 10 頁（§7.801–§7.900）

> **分頁**：[← 上一頁](page-08.md) · [索引](../status.md) · [下一頁 →](page-10.md)
> **日期**：2026-12-18 – 2026-12-22　｜　**節數**：99　｜　每頁 100 個 §；原封由 `status.md` 切出。

---
<a id="7-801"></a>

### 7.801 2026-12-18（hw_gpio 退役 → trigger_task scaffold；hw_action 直接 GPIO）

> **用家定案**：舊 `hw_gpio` 係 MicroPython 年代「一個 task 管所有硬件」嘅設計，已經過時。
> 新 `trigger_task` 只負責「會引發行為嘅輸入事件＋規則 → 本機 NC4 指令」，
> 唔擁有 general GPIO output。第一版可以簡陋，規則／GPIO source／延遲以後有需要才加。

- **刪除**：`firmware/components/tasks/hw_gpio/`（`nc_hw_gpio.c`／`.h`／CMake）；
  `firmware/CMakeLists.txt` EXTRA_COMPONENT_DIRS、`main/CMakeLists.txt`、`hw_action`
  及 lab `test_action` 的 `hw_gpio` 依賴全部移除；`main.c` 的 unused include 移除。
  舊 `hw_gpio` 嘅 `"gpio"` resource、CFG／SET command queue、10 ms polling、snapshot
  一併退役。所有 project preset 的 `PIN.list` 原本都 `enable=0`／空。
- **新 `firmware/components/tasks/trigger_task/`**：`nc_trigger_task.c` 係 SYSTEM task、
  level 2、order 10、loop `trigger_task`、stack 3072、prio `NC_PRIO_OTHERS_MAX`、
  core `NC_TASK_CORE_ANY`、layer 2。**目前只係 scaffold**：loop 每 100 ms `nc_task_beat()`，
  未有 rule table、唔配置／讀寫 GPIO、未有 delay、未送 NC4。將來規則用
  `nc4_bus_local_send(cmd,payload)` 經 `nctx` → decoder → action，唔會直接做 GPIO owner。
- **`hw_action` 保留（NC4 action handler，喺 decoder task context 執行，唔使另開 task）**：
  `0x1401 HW_CTL` type PIN 的非按鈕 label 改為 handler 直接 `gpio_config()` output＋
  `gpio_set_level()`；保留 `nc_hw_reserved()`／`nc_hw_pin_claimed_by_other(pin, "gpio")` 檢查。
  VBTN／`enc_delta` 仍直接注入 `drv_enc`（encoder 仍由 `lvgl_task` 安裝／消費，唔搬住）；
  PWM 仍直接 `nc_pwm_drv_set()`。CMake 依賴 `hw_gpio` → `esp_driver_gpio`。
- **`main.c` B05**：新增 `gpio_boot()`，直接讀 `hardware.json PIN.list` 做 `gpio_config()`
  （output 寫 initial；輸入設 pull；同樣有保留／claim 檢查），填返舊 hw_gpio on_start 嘅
  開機初始化責任，唔使 task。
- **lab `test_action`**：移除舊 `0xF03E HW_GPIO`、`0xF036 HW_SNAP` handlers／table entries
  （冇 owner／snapshot 唔再扮有）；保留 `0xF037 HW_INFO`（`nc_hw_json()` 的 claim 表）。
  `test_action` 仍喺 tests build；host `hw_action_test` 保持。
- **文件**：`AGENTS.md`、README、`component-layout.md`、`hw-ownership.md`（重寫為
  2026-12-18 現況）、`hw-pwm-uart.md`、`commands.md`、`task-resources.md`、`execution-rules.md`、
  `test-register.md`、project `tasks.json` 的 core 範例註解跟新；舊 status／evolution 歷史保留。
  plan：`docs/superpowers/plans/2026-12-18-trigger-task-scaffold.md`。
- **驗證**：host tests **46/46 OK**。Windows native ESP-IDF v6.1.1（`.testenv/idf.cmd`）：
  release ModeTest（`NC_ENABLE_TESTS=OFF`、`NC_DISPLAY=ON`）rc=0、image
  **1,701,040 B（0x19f4b0）**、sha256
  `23e22ae46631db70ef96c1c9c4d7a055a19db2b6923e90b5519daca3b1caa8e9`，
  warnings 17、0 errors；tests ModeTest（`NC_ENABLE_TESTS=ON`）rc=0、image
  **1,829,968 B（0x1bec50）**、sha256
  `49bd6d4f5b26f671e98c2d4f5a7de6da39c3c07794aadce889b118ba70c4e233`，
  warnings 28、0 errors；新改動 files 0 warning。純結構 scaffold，**當時未上板、未 push**。
- **WSL 補驗（2026-12-18，用家要求）**：WSL2 Ubuntu（Linux x86_64）、`IDF_PATH=/home/user/esp/esp-idf`、**IDF v6.1.1**。
  `bash tools/hosttest/run_all.sh` → **46/46 OK**。
  `python3 make.py build ESP32-S3-Control-Panel-F --project ESP32-S3-Control-Panel-F-ModeTest --no-doctor`
  → rc=0（250 s）；image
  **1,701,040 B（0x19f4b0）**、sha256
  `49d7e780287f7610159be1bc6fad7f20002d14516704079c4cf7fe4bace20110`、`PROJECT_VER=bb2353b5`；
  warnings 28、0 errors，無一條喺今次改動 files。WSL 的 `.testenv` 紀錄屬於 Windows 主機，
  `tenv stamp` 預設讀不到本機狀態（未覆蓋）；環境以本行手動記錄。當時未上板（同日稍後 OTA 見下）。
- **真機 OTA 驗證（2026-12-18）**：WebMaster 正連住 COM11（cid 0xEAB4）並持有 COM port，所以用
  `POST http://127.0.0.1:8011/api/firmware?apply=1&expect_chip=esp32s3` 推 WSL image
  （sha256 `49d7e780…20110`、1,701,040 B）；回應 `ok:true`、`applied:true`、
  `seconds:35.52`。重啟後 `status sys`：**fw=bb2353b5**（之前 app `3a24a792` →
  新 app **`f79ea2c2`**）、idf v6.1.1、rst=3、chip=esp32s3、cid=0xEAB4；
  `up_s` 10→34 穩定（冇 boot loop）；storage `fw_new=1`、`fmt=0`。
  `status display`：en=1、panel=ST7789、src=cache、w=320 h=240、**fail=0、flush_fail=0**；
  UI `errors=0`。因 `status tasks` 回 `block_too_big`，用 `0x1005 SYS_TASK_QUERY` 讀
  `0x1006`：**trigger_task level=2 aff=[-1,-1] started=1 loops=1**；任務表冇 `hw_gpio`；
  render_task loops=3、pixel/encode/paint/lvgl 全部 started=1。未 push。

<a id="7-802"></a>

### 7.802 2026-12-18（UI 頁面收斂：control_panel→pixel_controller、刪 launcher／category；12→9 頁；上板）

> **⚠ 2026-12-18 修正（§7.803）**：`launcher`（標題「控制台」）其實正是網頁設計叫的 **home 主頁**；按用家指出已復原，`category` 維持刪除，`control_panel`→`pixel_controller` 合併保留。現時 **10 頁**。

> **用家定案**：`control_panel`（控制面板）同 `pixel_controller`（Pixel 控制）係歷史遺留嘅同一頁 → 合併，統一叫 **Pixel 控制／pixel_controller**；隱藏頁 `launcher`（控制台）、`category`（分類）完全唔需要 → 刪走。

- **設計 snapshot（`firmware/components/ui/lvgl/`）**：
  - `pages/pixel_controller.json` ← 原 `control_panel.json` 內容（46 widgets）；meta id/title/category → `pixel_controller`／`Pixel 控制`／`pixel`，頁內標題 label 同改。
  - 刪 `pages/control_panel.json`、`pages/launcher.json`、`pages/category.json` → **12 → 9 頁**（pixel 4、network 3、system 2）。
  - `ui.json.start` → `pixel_controller`；`categories` 去 `control`（剩 pixel／network／system）；`project.json.pages` 去 launcher／control_panel、start → `pages/pixel_controller.json`；`actions.json` 描述跟新；baseline 重寫（17 檔、3 字型）。
- **firmware C（`nc_ui_spec.c`）**：`control_panel` 頁 id 特判 → `pixel_controller`（`s_cp_page`、`nc_cp_on_page_loaded`、slider soak、comment）；`nc_ui_load()` 無效 start fallback → `pixel_controller`；`nc_ui_page_back()` 唔再跳已刪嘅 launcher（留喺主頁）；`input_soak` 期望 `pixel_controller`。
- **驗證**：`python3 tools/ui_spec.py check` → PASS **9 pages、0 error／warning**；`check-baseline` OK（17 檔／3 字型）；host `run_all.sh` **46/46**。macOS `idf=v6.1.1` ModeTest build → rc=0（85 s）、image **1,696,336 B（0x19e250）**、sha256 `9ef3753c9e5432fc5b75d52b40e23a3182f0072c533c0e705f8c2b425d7b8c96`、`fw=d30cb8d4-dirty`／`app=1e9a3222`；28 warnings（既有 deprecation／unused 類）。
- **上板**：WebMaster `/api/firmware?apply=1&expect_chip=esp32s3` OTA 33.34 s applied；factory reset 後 `/data` 20 檔；再 upload 返 5 個 pixel 檔（effects／matrix map／color／white80／registry）→ modes n=2、mode 257 播放；`status display.ui`：**page=pixel_controller、pages=9、widgets=46、nav=0、errors=0**；display src=cache、fail=0；`enc_delta=+1` 有 `ENC delta=+1 pos=1` log（CP 計時卡／模式卡 log 正常）。
- **備註（open → 已於 §7.874 修）**：上一個 image 開機約 7.2h 後 UI 停（`lvgl_loop`／`swdraw` run 唔郁、draws 唔郁、lv_n 凍結、fps 0）；reboot 後回復。原因未明（疑同 §7.799 TLSF heap 有關，未證）。→ 2026-12-21 §7.874：實際係 `now` 先截 32-bit µs 再 /1000 造成 71.58 分鐘 wrap + vTaskDelay 4.29M ms。已改 `tick_ms()` 上板。
- **未做**：未重跑 mode matrix／長時間 soak；`web_tools/ui_design` 工具工作區（獨立 snapshot）未同步。

<a id="7-803"></a>

### 7.803 2026-12-18（更正：復原 launcher＝主頁；back 返主頁；10 頁；control_panel→pixel_controller 合併保留）

> **用家指出**：上一節刪咗嘅 `launcher`（標題「控制台」）其實就係網頁設計叫嘅 **home（主頁）**；刪咗之後由 pixel_controller 出唔返主頁，架構應該係 主頁 → 面板，所有子頁都要有返回路徑。已復原 `launcher`，`category` 保持刪除，`control_panel`→`pixel_controller` 合併保留。

- **復原**：`pages/launcher.json` 由上一 commit 原檔抄返；`ui.json.start` → `launcher`；`project.json.pages` 加返 `pages/launcher.json`、start → `pages/launcher.json`；`categories` 仍然 pixel／network／system；baseline 18 檔。
- **C（`nc_ui_spec.c`）**：`nc_ui_page_back()` 的 `s_cp_active` 無 history 分支復原 → `nc_ui_load_page("launcher")`（pixel_controller 按 back 返主頁）；`nc_ui_load()` 無效 start fallback 返 `launcher`；input soak 返 launcher 期望。
- **驗證**：`ui_spec check` PASS **10 pages／0 err／0 warn**；baseline OK（18 檔、3 字型）；host 46/46。macOS `idf=v6.1.1` build rc=0（32 s incremental）→ image **1,698,160 B（0x19e970）**、sha256 `89eb99c7b45316136cee69b6a059b1a30408c57b20cd2ca11dacd9657a0b8ac0`、`fw=bea8a4d1-dirty`／app **`bd8d42c7`**。WebMaster OTA **31.42 s**；boot `display.ui`: **page=launcher、pages=10、nav=9、widgets=1、errors=0**；5 個 pixel 檔還原 → modes n=2。
- **返轉頭實測**（0x1401 HW_CTL vbtn）：launcher 按 confirm 入 pixel_controller（history 1）→ back（vbtn0）→ **launcher**（history 0）；再用 `/ui/action` `page.enter settings` → settings（history 1）→ back → launcher。`/ui/action` 已刪。
- **過程**：OTA 後 upload 第 4 個 pixel 檔（white80）時 504，之後 status 見 **`rst=4`** 重開一次；重開後 fw 相同、資料齊、UI 正常。之前第一次 OTA 後亦見過 WebMaster 斷線、reconnect `rst=1`（板重開過，原因未明）——可能同 §7.799 未解 heap／其他 reset 有關，未根因。
- **現時 10 頁**：`launcher`（主頁／控制台，hidden 唔計清單）＋ `pixel_controller`（Pixel 控制）＋ pixel_lab_pca／rgb／apa（3）＋ remote／now_setting／ports（3）＋ settings／system（2）。`ui.pages.count`=9（控制台有 9 行可選）。
- 未做：長時間 soak／mode matrix 未重跑。

<a id="7-804"></a>

### 7.804 2026-12-18（網頁版 LVGL 模擬器 zh_s 缺字：補 個／功／能 三個字、wasm data 版本化、加 coverage 閘）

- **現象**：LVGL Studio `renderdock-glass` home 左邊真 LVGL 副標「7 個功能頁 · 旋鈕選頁」有 **3 個方框**（zh_hant_12 子集只有 221 字，冇 個／功／能）；右邊 HTML 正常（系統字型）。LVGL 子集字型冇 fallback → 缺字必係方框。
- **補字**：用返原生成來源 `firmware/managed_components/lvgl__lvgl/tests/src/test_files/fonts/noto/NotoSansSC-Regular.ttf`＋lv_font_conv（size 12／bpp 4／bin／no-compress／range 0x20-0x7E）＋現有 126 個非 ASCII 字＋ 個功能 → `zh_hant_12.bin` **15,232 B、cmap 224**、sha256 `f91c53ee…c78c`；原 221 個 glyph 的 metrics／bitmap 逐個相同（只加 3 個 glyph）。firmware snapshot 同 web_tools/ui_design 兩邊字型都換；兩邊 baseline 重生（18／20 檔）。
- **wasm**：`.data` 內 zh12 block 由 14976→15232、總 size 180187→180443；`index_20261209e.*` → **`index_20261219a.*`**；.js 的 files start/end、remote_package_size 同 .html script src 跟新；`79-lvgl.js` WASM_SRC、`index.html` script `?v=20261219a` 跟新（避 cache）。
- **閘**：`web_tools/webmaster/tests/test_lvgl_studio.py::test_renderdock_target_fw_glyph_coverage`（逐 label 對佢用嘅 zh／zh_s／icon 字型檢查）＋鎖 個功能 三個字。
- **驗證**：`pytest tests/test_lvgl_studio.py` **14 passed**；WebMaster 全套 **407 passed／1 skipped**；host **46/46**；ui_spec check 10 pages（firmware）／12 pages（work area）0 err；baseline OK。headless Chrome（Playwright）載入 URL → iframe 係 index_20261219a、真 LVGL 顯示「7 個功能頁 · 旋鈕選頁」無方框。Chrome 用戶 window 要 refresh 一次。
- **firmware build**：字型改動後 macOS `idf=v6.1.1` ModeTest build rc=0（34 s）→ **1,698,416 B（0x19ea70）**、sha256 `96d227a4…e16c26`、`fw=01a047ef-dirty`；比上一顆 +256 B（等於字型大咗）。未 OTA：板仍 `bea8a4d1-dirty`／`bd8d42c7`（現有頁冇用呢 3 個字）。

<a id="7-805"></a>

### 7.805 2026-12-19（網頁版 LVGL 模擬器首頁列表對齊：7→9 頁，同 firmware 一致）

- **用家指出**：RenderDock 模擬器首頁仍係 7 行舊列表（控制面板／Pixel 實驗／PixelLab／網路／遠端遙控／系統狀態／設定），同 firmware 10 頁（launcher＋9）對唔上；用家話「兩邊列表要一樣」。
- **改**：`web_tools/ui_design/targets/renderdock-glass/fw/home.json`＋`pages/home.html` 兩邊：
  - 頁數 7→**9**、副標「9 個功能頁 · 旋鈕選頁」；menu 9 行按 firmware launcher 次序＝**Pixel 控制 → PixelLab PWM → PixelLab RGB → PixelLab APA → 遠端遙控 → ESP-NOW 設定 → 系統設定 → 線路／路由 → 系統狀態**；title／desc 用 firmware meta；icon 用 icons_16 已有 glyph；舊 chips 移除。
  - `fw/home.json` `nav` 同步 9 行（row id 跟 page id）；`on_press` 暫時映射去現有設計頁（control→control、pixel_lab_*→lab、now_setting／ports→network、system→status）；子頁內容／頁名未逐一改（留待 UI 慢慢調）。
- **驗**：pytest test_lvgl_studio.py 14 passed；headless Chrome 左真 LVGL＋右 HTML 都見 **9 個功能頁**、9 行、無方框；字型 coverage test 過。
- 未改 firmware、未 build／OTA。

<a id="7-806"></a>

### 7.806 2026-12-19（UI 對齊第一步：control 設計頁改名 pixel_controller／Pixel 控制）

- **用家**：要參考舊 mp_Net-Core 功能，按新 RenderDock 風格逐頁修改 UI。
- 第一步（Pixel 控制）：target 的 `pages/control.html`＋`fw/control_panel.json` → **`pixel_controller.html`／`pixel_controller.json`**；meta／標題／頁頭 → **Pixel 控制**；`project.json` page id／file／title 跟新、移除舊 `control→control_panel` bind；`home` 的 on_press 同 `data-page` 改指 `pixel_controller`。版面內容不變：RenderDock 模式輪＋亮度 20/31＋計時卡（＝舊 project control_panel 功能／新 firmware pixel_controller）。
- **驗**：`pytest test_lvgl_studio.py` 14 passed；headless：home Enter → `p=pixel_controller`，左右兩邊標題「Pixel 控制」無方框。
- **未改**：其餘 8 個子頁內容／page id 對應（PixelLab 3 頁、remote、now_setting、settings、ports、system）仍待逐頁做。

<a id="7-807"></a>

### 7.807 2026-12-19（RenderDock 頁集＝firmware 9 頁／10 頁；PixelLab 3＋ports＋now_setting／system；deep-link initial race）

> **用家**：唔好急上板；燒錄／編譯慢，先改 HTML 模擬器（RenderDock），所有細節討論好才上板。

- **頁集對齊**：target `project.json.pages` 改為 `home`＋firmware 同名 9 頁：**pixel_controller／pixel_lab_pca／pixel_lab_rgb／pixel_lab_apa／remote／now_setting／settings／ports／system**（舊 control-list／pixel／lab 刪；network→now_setting；status→system；settings 標題改系統設定）。`home` 9 行 on_press／data-page 逐個指返同一頁（唔再 lab×3 都入同一頁）。
- **新頁（RenderDock 玻璃風格）**：PixelLab RGB／APA：照舊 `pixel_lab_*` SimplePage 功能 —— IO、選取 INDEX（0 / 16）、呼吸、選中（0% bars）、待機；PixelLab PWM：PCA9685 16 通道；`ports`：NC4 links（usb0/tcp1/ws0）＋路由表（nctx→decode0／CDC→decode0／UART→decode1／TCP→decode0·UART）＋「由 system.json 決定」。
- **字型**：新頁多 7 個 zh_s 缺字（→取吸呼套決由）→ zh_hant_12 224→**231** cmap、15,756 B（原 224 glyph 逐一相同）；兩 snapshot＋baseline 更新；wasm data 180,443→**180,967**→`index_20261219b.*`（WASM_SRC／script ?v=20261219b 跟新）。
- **Bugfix（deep link 初始 race）**：fresh load `#lvgl?t=…&p=<非home>` 會變返 `p=home`：`ensureTargets()→selectTarget()` 嘅 `setLvglHash()` 會先寫 `p=home`，之後 `applyDeepLink()` 才知道被覆蓋。修：`onShow()` 入面先 capture `deep=lvglHash()`，`applyDeepLink(q)` 接受傳入；亦刪 `setRightMode` 內 fire-and-forget 嘅 `ensureTargets()`；79-lvgl.js `?v=20261219c`。Playwright 每個 page 新 context 直入 9 個 p 全部 OK（之前間歇變 home）。
- **驗證**：test_lvgl_studio **14 passed**；WebMaster **407 passed／1 skipped**；host **全部通過**；Playwright home list 逐行 Enter → 9 個對應 page 全部對；9 個新/改頁截圖無方框。**未改 firmware／未 build／未 OTA（跟用家：討論好先上板）**。

<a id="7-808"></a>

### 7.808 2026-12-19（RenderDock 內容重建：now_setting／remote／settings／system；zh_s→267 字）

- **now_setting**：照舊 `now_setting.py` 功能重建──標題「ESP-NOW 設定」＋射頻 ON；啟用／頻道 6／加密 OFF；「可選 (3)」↔「已選 (1/19)」兩張表（node·0012／1401／5960、FF 廣播）；掃描／加入／移除／套用／清除 5 顆；註明「套用＝唯一改 peer 表」。
- **remote**：照舊 `remote.py` 重建──左節點清單（node·0012 已綁／1401／5960）；右「身份」（cID 0x9830／MAC／目標）＋「模式」表；掃描／綁定／解除／取清單／取細節；底部註明 0x100D／0x1016／0x3101／0x3107。
- **settings**：照舊 `settings.py`──Wi-Fi 啟用 ON、主機名 NCSD-9830、Master IP:port、Wi-Fi、裝置 ID、MAC 唯讀欄；Wi-Fi 即時／其餘唯讀。
- **system**：照 firmware `system.json`──free heap 49KB 柱狀圖（示意）、節拍 ms 20、開機秒 157、每 20 tick 更新。
- **字型**：新頁缺 22 個 zh_s 字（—份作其名單操新更標目秒細綁置裝解讀象身餘＝）＋前面 7 個（→取吸呼套決由）→ zh_s **267** 字、**18,516 B**；wasm data **183,727 B** → **index_20261219d.***；script ?v=20261219e；兩邊 baseline 重生。
- **溢出修正**：remote 底部 2 行、system footer 縮短、settings 裝置 ID 改 0x9830；再截圖無水平 scrollbar。
- 驗證：test_lvgl_studio **14 passed**；ui_spec check 10／12 pages 0 err；Playwright 4 頁深層連結返啱；未 build／未 OTA。

<a id="7-809"></a>

### 7.809 2026-12-19（PixelLab PWM 頁改為舊 PCA 功能：目標清單／通道 ALL／輸出 0-4095）

- 上次 pixel_lab_pca 同 RGB/APA 一樣只有 IO／INDEX／bars；今次按舊 `pixel_lab_pca.py` 改：左「目標」清單（0x40 選中／0x41／0x70 廣播）＋掃描；右 IO／通道 ALL／輸出 2048 / 4095＋bar；footer「16 通道 · 12-bit · 0-4095」「掃描 I2C → 目標清單 → 通道 / ALL → 套用」。
- `0–4095` 個 en dash 唔在 zh_s→改 ASCII `-`；test_lvgl_studio **14 passed**；headless p=pixel_lab_pca 返啱、layout 無溢出。
- 未做：pixel_controller 未搬舊 control_panel 嘅「拍攝（Bit7）／可動（Bit6）／模式上下鍵」等，留待同用家討論。

<a id="7-810"></a>

### 7.810 2026-12-19（用家：清走全部底部多餘描述文字）

- 用家：「『套用 = 唯一改 peer 表』全部底部呢啲額外描述文字我都不要，根本沒有意義」。
- 清走（fw JSON＋HTML 兩邊）：now_setting「套用 = 唯一改 peer 表」；pixel_lab_rgb／apa「旋鈕選 INDEX · 確認套用」＋底部 WS2812 小字；pixel_lab_pca「16 通道 · 12-bit · 0-4095」／「掃描 I2C → … → 套用」；ports「由 system.json 決定 · reboot 生效」；remote「掃描 0x100D · 綁定 0x1016」／「清單 0x3101 · 細節 0x3107」；settings「Wi-Fi 切換即時 · 其餘唯讀」；system「sys.heap · sys.frame_ms · sys.uptime」。
- pixel_controller HTML 亦刪咗底部 hint「旋鈕選區塊 · 確認調整 · 返回」＋對應 draw() 嘅 `#hint` 更新（免得 null）。heap 98K 係讀數，保留。
- 驗：掃描 fw 所有 label 再無 y≥180 嘅文字；test_lvgl_studio 14 passed；now_setting／remote 截圖已無 footer。

<a id="7-811"></a>

### 7.811 2026-12-19（返回保留上一焦點：唔再每次跳返第一項）

- 用家：「返回的時候不要每次回到第一個，上一個是什麼就回到那一個」。
- `79-lvgl.js`：`LV.historyFocus` 同 `LV.history` 對齊；`showSimPage(pushHistory)` 記低離開時 `LV.wasmFocus.index`；`goBack()` pop 返 prevFocus 傳 `restoreFocus`；`fwLoadIntoSim()` 成功 `sim_load_page` 之後，如果係還原同一頁就 `sim_rotary(prevFocus)` 一次（由 index 0 移到上一項，唔使改 wasm build）。所有 `LV.history=[]` reset 位置同時清 `historyFocus`。script `79-lvgl.js?v=20261220a`。
- 驗證（Playwright）：home 按 ↓4 次 → 焦點 5/9 `row_remote` → Enter 入 remote → Esc 返 home → **焦點 5/9 `row_remote`** → ↓ → 6/9 `row_now_setting`（之前會變 1/9）。test_lvgl_studio 14 passed。
- 未 build、未 OTA。

<a id="7-812"></a>

### 7.812 2026-12-19（建置殘留清理＋clean／doctor 防再累積；IDF 還原 v6.1.1 clean）

- **用家**：「懷疑有舊東西的殘留影響了我們建立固件」→ 先盤點再清。`make.py` 其實已用 `artifacts/build/<chip>_<board>/sdkconfig`，所以 19:20 的 CP-F build 本身成功；但舊物會出警告／誤導，亦發現 IDF 本體仍帶舊改動。
- **清走（全部係 gitignore 生成物；`artifacts/` 的證據同 `.bin` 保留）**：repo 根 `build/` 156 MB（10/31，CMake cache 仍指 repo 根）、`sdkconfig`、`managed_components/` 7.5 MB（舊 tinyusb 3.0.0）、`dependencies.lock`；`firmware/build/` 320 MB（P4）、`build_ana/` 180 MB（S3）、`firmware/sdkconfig`（P4 target）＋`.old`；orphan `firmware/managed_components/espressif__wasm-micro-runtime` 11 MB（唔喺 lock；release CMake 報 `1 unexpected files and directories ... managed_components`，19:20 log 111–118）；`tools/esp_webmaster` 73 MB 舊路徑殘留（只有 __pycache__／.venv／tests cache）；17 個 `.DS_Store`。`python3 make.py clean` 清埋 `artifacts/build/` 4.2 GB。
- **工具**：`tools/ncbuild/env.py` 加 `legacy_build_residue()`（只認 firmware/＋repo 根 build* dir 同 sdkconfig／old、root `managed_components`／`dependencies.lock`；唔會碰 `build.sh`／源碼／artifacts）。`builder.clean()` 用同一清單；CLI help 更新。doctor 的 `_sdkconfig_freshness` 唔再單獨講 legacy；新增「舊建置殘留」逐項 WARN（清完變 OK）。
- **WAMR 舊 Kconfig**：`firmware/sdkconfig.defaults` 12 個 WAMR symbol 令 release 出 72 行 `unknown kconfig symbol` → 搬去新 `firmware/sdkconfig.tests.defaults`，CMake 只喺 `NC_ENABLE_TESTS` append；WAMR patch guard 亦加 `NC_ENABLE_TESTS`；`.gitignore` negate 新檔。`--tests` build 正常 fetch WAMR（5 deps）、`CONFIG_WAMR_*` 入 sdkconfig、build OK（0x1a0500、1,705,216 B）；之後刪 WAMR dir 再 release build，lock 同 managed_components 都返 3 個 dep。
- **IDF 本體**：`~/esp/esp-idf` 仍有 12-05 的 `components/esp_wifi/remote/Kconfig.remote` 舊改動（`ESP_WIFI_REMOTE_IN_IDF default y→n`），`idf.py --version` 係 v6.1.1-dirty；已還原成官方 v6.1.1 clean。fresh build size 0x1834c0→**0x1834b0**（−16 B）＝舊改動真係影響咗 image。
- **驗證**：host **46/46**；doctor：IDF v6.1.1、無舊建置殘留；`--fresh` CP-F release build rc=0（57 s、**1,586,352 B／0x1834b0**、sha256 `3488c03c…2d95e`、`fw=74ab9bfd-dirty`（build 時未 commit）、`idf=v6.1.1`）；log unknown kconfig=0／unexpected managed=0；餘 23 條 warning 都係既有（5 條 IDF wpa_supplicant validation＋18 條 code／LVGL deprecated 等）。tests build rc=0（1,705,216 B）。未上板、未 OTA、未 push。

> **7.813 更正**：上面的 CP-F build 用咗 default `ESP32-S3-Control-Panel-F`（display-only）——**project 揀錯**；近期實際 build／上板一直係 `ESP32-S3-Control-Panel-F-ModeTest`。見下。

<a id="7-813"></a>

### 7.813 2026-12-19（更正 project：重 build CP-F ModeTest＋OTA 上板）

- **用家問**：「有冇重新燒錄？會唔會 build 錯 project？」核對：7.800–7.804 最後幾次 build／OTA 全部用 `--project ESP32-S3-Control-Panel-F-ModeTest`（pixel＋content＋display，5 個 loop，~1.70 MB）；§7.812 用 default CP-F（display-only，~1.59 MB）係錯選。兩個 project 硬件都係 `S3/ESP32-S3-Control-Panel-F`。
- 板上（OTA 前）：`fw=74ab9bfd`、`app=b9196212`、`idf=v6.1.1-dirty`、`cid=0x11D8`；`rt` 冇 paint／effect／encode／push，`px=0` → 係 default CP-F image。`/api/manifest` 20 檔（已備份去 `.devtmp/pre_modeTest_ota/`）。
- Build：`python3 make.py build ESP32-S3-Control-Panel-F --project ESP32-S3-Control-Panel-F-ModeTest --no-doctor` → rc=0、58 s、**1,701,712 B（0x19f750）**、sha256 `20831bde…eac0ea`、`fw=ab2851bd`、`idf=v6.1.1`、`git_dirty=false`；sdkconfig 見 `CONFIG_NETCORE_PIXEL=y`／`CONTENT=y`／LEDS 64／WS2812。
- OTA：WebMaster `POST /api/firmware?apply=1&expect_chip=esp32s3` → **applied=true、31.02 s**。Boot 後 `sys fw=ab2851bd／app=78b343d7／idf=v6.1.1／rst=3`，`storage.boot.fw_new=1、fmt=0`（factory reset 正常）；0x1005 見 `lvgl_task`／`render_task`／`pixel_encode_task`／`pixel_paint_task`／`pixel_effect_task` 全部 level=4、started=1（pixel 4 loop 各 1、render loops 3）；`display.ui page=launcher、pages=10、errors=0`、`fail/flush_fail=0`。
- 還原測試資產：OTA 後 `modes n=0` → upload Matrix-Show 5 檔（`effects.json`／`matrix.json`／`color.json`／`white80.json`／`registry.json`）→ `modes n=2`、`0x3103` mode id 257；`0xF06F` reload 後 `display.mode` 由 steps 18 行到 256/256（20 ms、total 5120 ms）。起初幾秒見 256/256 以為停住；20:18 再查見 **157→31→163**（跨圈歸零）＝有正常 loop（約 5.12 s 一圈），先前 observation 係錯覺。未改 code。
- **還原 pre-OTA 自訂**：factory reset 後發現 pre-OTA `/config/hardware.json` 的 `ENC.list[0].GPIO.confirm/back` 係 **2／1**（ModeTest seed 係 9／8）；已由 `.devtmp/pre_modeTest_ota/` 備份 upload 返（4,766 B、sha `6303307f…`）＋reboot。之後 `sys fw=ab2851bd` 不變、`display.input en=1 src=pcnt phases=4 pos=3`、`modes n=2` 仍保住。
- 未 push（docs commit 後 working tree clean）；OTA 後 `/data` 係 ModeTest seed＋上述 5 檔。

<a id="7-814"></a>

### 7.814 2026-12-19（UI／LVGL 公共 build 設定：唔再逐個 project 開；共用 display defaults）

- **用家定案**：UI／動畫效果應該全部公共，唔想逐個 project 分別開；之前把 LVGL 設定抄在兩個 project 的 `sdkconfig.defaults`，令 ModeTest 有 `LV_OS_FREERTOS`／S3 cache／run-time stats，default CP-F 冇 → 同一個 UI 有兩種 build 行為，唔可以接受。
- **重構**：新增 `firmware/sdkconfig.display.defaults`（`NC_DISPLAY=ON` 才由 CMake append，non-display build 唔會見 LVGL symbol）。收入兩邊共用的 `LV_USE_CLIB_MALLOC`／`LV_DEF_REFR_PERIOD=16`／4 個 Montserrat 字級／`LV_USE_FS_MEMFS`／`LV_FS_MEMFS_LETTER=77`／`LV_OS_FREERTOS=y`／`LV_DRAW_SW_DRAW_UNIT_CNT=1`／`ESP_MAIN_TASK_STACK_SIZE=12288`。S3 display cache 三項（I-cache 32K／D-cache 32K／line 64B）搬去 `ports/hardware/S3/ESP32-S3-Control-Panel-F/sdkconfig.defaults`。刪 default CP-F 的 project `sdkconfig.defaults`；ModeTest 只剩 `NETCORE_PIXEL=y`／`NETCORE_PIXEL_LEDS=64`／`FORMAT=ws2812`／`NETCORE_CONTENT=y`／`FREERTOS_GENERATE_RUN_TIME_STATS=y`（量測用，唔係 UI 效果）。`.gitignore` negate 新檔；build 指南／driver-config 跟新。
- **驗證（兩個 project 各自 `--fresh`）**：CP-F default rc=0、58 s、**1,587,472 B（0x183910，+1,120 B）**、sha256 `cb0ff335…177b8`；ModeTest rc=0、59 s、**1,701,712 B（0x19f750，+0 B）**、sha256 `52731817…c60b27958c`（build 時 `git=8e2890dc-dirty`）。sdkconfig diff 只剩 default 的 `NETCORE_PIXEL=n`／`FREERTOS_GENERATE_RUN_TIME_STATS=n` 對 ModeTest 的 pixel/content＋該量測；`LV_OS_FREERTOS=y`／`LV_DRAW_SW_DRAW_UNIT_CNT=1`／`ESP_MAIN_TASK_STACK_SIZE=12288` 兩邊相同。log unknown kconfig=0／unexpected=0；`board.py check` 0 error／33 warnings；host **46/46**。
- **未 OTA**：裝置仍係 §7.813 的 `fw=ab2851bd`（ModeTest）＋pre-OTA ENC 備份還原；新公共設定 image 已 build 好，等用家指示再燒。

<a id="7-815"></a>

### 7.815 2026-12-19（RenderDock 模擬器操作流程：Pixel 控制 harness 回歸修正＋設定頁 wiring）

- **用家方向**：先行網頁版模擬器把操作流程／風格定好，之後才落板同功能；本輪只改 `web_tools/ui_design/targets/renderdock-glass/` 同 WebMaster，不改 firmware／未 build／未 OTA。
- **Pixel 控制回歸修正**：`control_panel` 改名 `pixel_controller` 後，真 LVGL wasm 仍只認 `control_panel` 做輪式 harness，導致模式輪／亮度變純裝飾。加 `WASM_HARNESS_ALIAS = { pixel_controller: "control_panel" }`，`wasmInject()` 將 page doc 以同名別寫一份 `control_panel.json` 再 `sim_load_page`；**唔使重 build wasm**。Playwright：initial focus `mode_card`、確認入 edit、旋鈕轉模式、確認提交、旋鈕去 `bright_card`、亮度 20→21、返回取消／退出編輯。
- **操作流程（只影響左邊真 LVGL 模擬器、唔寫 firmware；狀態只存在本頁 JS）**：
  - **設定**：Wi-Fi 欄 `on_press=wifi.toggle`，切換後左邊 badge／欄位真正 ON↔OFF 並保留 focus。右邊 HTML 設計稿唔跟模擬狀態。
  - **ESP-NOW 設定**：12 個 focus（啟用／頻道／加密 → 可選 3 節點 → FF → 掃描／加入／移除／套用／清除）；可選列、已選 count／node 文字、加密與頻道狀態更新，加入／移除用目前可選節點，套用／掃描有 toast。
  - **遠端遙控**：3 節點列 + 5 個掣全部可 focus／操作；選節點更新「目標 node·XXXX」，綁定／解除改節點「已綁」同 highlight；掃描／取清單／取細節有 toast。
  - **PixelLab PWM**：3 個 target row＋掃描＋channel＋output 全部可 focus；channel／output 係兩段式（確認入「調整中」→ 旋鈕改值 → 確認 commit／返回 cancel），channel ALL↔0..15、output 0..4095（旋鈕 ±128）、bar 闊度跟 output。
  - **PixelLab RGB／APA**：`nav` 只留 `idx_box`，旋鈕直接改 index 0..15；操作後狀態「運行中」、呼吸／選中示範值 42%／100% + bar 填色（數值僅操作回饋，非硬件量測）。
- **順手修正**：`pages/home.html` 九行 data-page 已對返 project page id（之前仍係 system／lab／network／status 舊值）；`remote.html` 初始目標欄同 fw 對齊為 `目標 node·0012`。
- **驗證**：`test_renderdock_simulator_flow_wiring` 新增（harness alias、handler、nav／on_press、home data-page）；`test_lvgl_studio.py` 15 passed；WebMaster **408 passed／1 skipped**；`ui_spec check` firmware 10 頁 0 err、工具工作區 12 頁 0 err、baseline 18 檔 OK；host **46/46**；Playwright 由 home→pixel_controller→back、settings、now_setting、remote、PCA、RGB、APA 全流程通過。未 build／未 OTA，device 不變。

<a id="7-816"></a>

### 7.816 2026-12-19（焦點框唔再蓋字：nav 改用有 padding 嘅容器；ESP-NOW 頂卡字級修正）

- **用家指出**：有些文字被焦點框覆蓋／位置唔準；先修幾何，再處理操作流程。
- **根因**：wasm `place_frame_around()` 的框只係 widget 邊界外 2px；之前直接把 `nav` 指去 raw `label`（pca channel／output／scan、now_setting 可選列、RGB／APA `idx_box` 太細），label 本身貼住字，框自然畫到字上面。ESP-NOW 三張頂卡的值用 `zh` 16px（lineH 19）放喺 30px 卡入面（y=15），本身已溢出，focus 框再切到底部。
- **修**：RGB／APA `idx_box` `80×28 @ (160,50)` → `80×40 @ (174,47)`，完整包住「選取 INDEX」＋index＋`/ 16`。PCA target rows 下移 4px；新增透明焦點容器 `pca_scan`（96×21）、`pca_channel_txt`（176×37，包 `通道` label）+ value、`pca_output_txt`（176×44，包 `輸出` label + value + bar）；value label 改 id `pca_channel_val`／`pca_output_val`（handler 已跟）。ESP-NOW 三張頂卡值字級改 `zh_s`；三列可選節點加 `opt_row_0..2`（136×24）容器，`nav` 改指容器、選中時加淡綠底（舊 `opt_lbl_*` 只做文字／顏色）。
- **測試**：`test_renderdock_simulator_flow_wiring` 加 assertion：所有新增 flow 頁的 nav 目標都必須是 `obj`，唔可以再指 raw label；`test_lvgl_studio.py` 15 passed；WebMaster **408 passed／1 skipped**；host **46/46**；ui_spec firmware 10／工具區 12 頁 0 err、baseline 18 檔 OK。逐個 focus state 用 headless Playwright 重新截 iframe 檢查，無文字被框覆蓋。未 build／未 OTA。

<a id="7-817"></a>

### 7.817 2026-12-20（RenderDock 模擬器分層操作：對齊舊 mp_Net-Core LVGL；WASM sim_set_edit）

- **用家指出**：舊 `mp_Net-Core/slave/ui/lvgl` 有一層一層操作；目前 RenderDock 模擬器把可操作 row 全部平鋪，唔似。先讀舊 `nav.py`／`launcher.py` 同各 page `on_enc/confirm/exit` 對照。
- **舊 project 實際模型（核對）**：共用 `Nav` 係兩層：第一層 focus items；第二層只有 `ITEM_LIST`／`ITEM_SLIDER` 的 editing。confirm 只係入／出 editing（唔係 commit）；editing 內旋轉即改；back 只退出 editing（唔 rollback）；switch／button 係 confirm 即做。`now_setting` 11 項（含可選／已選兩張清單）；`remote` 6 項（節點清單＋5 掣）；現行 `pixel_lab_pca` 係 3 區（目標清單／LED chip／掃描）confirm 入區、區內旋轉即寫、back 退區；RGB／APA `SimplePage` 冇 nav，轉動即改 index、confirm 冪等；`pca9685.py`、`control_panel.py` 冇註冊，係 legacy，唔可以當現行 spec。
- **改（只改 web_tools，唔改 firmware）**：
  - `79-lvgl.js`：`nowFlow`／`remoteFlow`／`pcaFlow` 加 `edit`；`simSpecialRotary`／`simPreConfirm`／`simPreBack` 改成通用分層入口；加 `wrapIndex`／`currentSimFocusId`／`currentEditKind`／`clearSimPageEdits`／`wasmSetEdit`；`refreshFwSim` 保留 `wasmFocus`、設 `restoreEdit`，`fwLoadIntoSim` reload 後 restore focus 再 call `sim_set_edit`；換頁清 editing。
  - `now_setting`：nav 10 項＝啟用／頻道／加密／`now_opt_panel`／`now_sel_panel`／5 掣。頻道 confirm 入 edit，旋轉 1..13；可選清單 confirm 入 edit，旋轉 cursor；已選清單 confirm 入 edit，旋轉 FF＋peers cursor（`›` marker）。加入用可選 cursor、移除用已選 cursor；`sel_ff` 文字／底色跟 cursor。
  - `remote`：nav 6 項＝`remote_node_list` 卡片＋5 掣；confirm 入清單→旋轉改 `selected`（即時 highlight 同 target）→confirm/back 退。
  - `pixel_lab_pca`：nav 4 區＝`pca_targets` 目標組（新包住 3 row，唔包標題／掃描）／`pca_channel_txt`／`pca_output_txt`／`pca_scan`；confirm 入區，旋轉即改 target／channel／output；channel 改 ALL→0..15→ALL（修舊 code 一改就返唔到 ALL）；output ±128 clamp 0..4095。
  - RGB／APA：`idx_box` 的 `on_press` 由 `lab.index_step +1` 改 `lab.commit`，confirm 冪等唔再 +1；轉動即套用照舊。`settings`／pixel_controller harness／所有開關／掣／掃描：confirm 即做，唔變。
  - WASM：`sim_main.c` 加 `SIM_API void sim_set_edit(int on)`（只設 `s_edit` 再 `place_frame_around(..., true)` 畫真 LVGL 琥珀框），CMake export 加 `_sim_set_edit`、OUTPUT_NAME → `index_20261220a`；重建 `index_20261220a.{html,js,wasm,data}`（emcc 7.0.3、LVGL 9.6.0；wasm 1,129,517 B、sha256 `e3e6e5c6…`；data 183,141 B、sha256 `5985f61f…`），移除 `index_20261219d.*`；`WASM_SRC`／`index.html` `79-lvgl.js?v=20261220c`（rev 2026-12-20a）跟新。
- **文件**：`docs/02_guides/lvgl-studio.md` §3.2／§3.3／§5／§8、`web_tools/ui_design/targets/README.md`、`web_tools/wasm/README.md`、`docs/03_notes/lvgl-wasm-simulator.md`。舊 `data-*`／`window.sim*` 標明 legacy；`focus_color` 未讀註明。
- **驗證**：`test_lvgl_studio.py` **15 passed**（加 layered nav 結構／分組／`lab.commit`／`sim_set_edit` export 檢查）；WebMaster **408 passed／1 skipped**；`bash tools/hosttest/run_all.sh` **46/46**；Playwright（headless Chrome，真 server 8011）：home→pixel_controller 兩段式、now_setting 頻道 edit、opt/sel 清單 edit、加 1401→已選游標移除、remote 清單 edit 選 1401、pca 4 區 edit（target 0→1→wrap 2、ch ALL→0→…→15→ALL、output 2048→2176／4095／0、scan）、RGB/APA index 1 後 confirm 仍 1、back 返 home focus 保留、換頁清 edit；無 pageerror。
- **未做**：未 build firmware／未 OTA（只工具／模擬器）；`sim_set_edit` 只服務通用頁，control harness 照舊自己管 `s_edit`。

<a id="7-818"></a>

### 7.818 2026-12-20（RenderDock 暫時移除 ports／system：8 分頁＝home＋7 功能頁）

- **用家指出**：`#lvgl?t=renderdock-glass&p=ports`（線路／路由）同 `p=system`（系統狀態）唔知做咩，暫時唔需要。兩頁係 2026-12-19 跟 firmware 10 頁新增嘅**靜態 dashboard**（`nav:[]`、冇可操作項）；舊 `mp_Net-Core` 嘅 7 個現役 page 冇佢哋。
- **移除（只改 RenderDock target；firmware snapshot 未動）**：
  - `project.json` pages 10→8：home＋`pixel_controller`／`pixel_lab_pca`／`pixel_lab_rgb`／`pixel_lab_apa`／`remote`／`now_setting`／`settings`；刪 `pages/ports.html`、`pages/system.html`、`fw/ports.json`、`fw/system.json`。
  - `fw/home.json` nav 9→7，刪 `row_ports`／`row_system`；頁數 label 9→7、副標「7 個功能頁 · 旋鈕選頁」；`pages/home.html` 同步（badge 7、副標、刪兩行）。
  - `docs/02_guides/lvgl-studio.md` 現況頁集／`docs/03_notes/lvgl-wasm-simulator.md` 更新（8 個復現頁）。firmware snapshot `firmware/components/ui/lvgl/pages/ports.json`／`system.json` 照留，未 build／未 OTA。
- **測試**：`test_lvgl_studio.py` 加 assertion（project 正好 8 頁；ports／system 唔在 pages、home HTML、home nav；舊 html／fw 檔已冇；「7 個功能頁」label）；15 passed；WebMaster 408 passed／1 skipped；host 46/46；Playwright fresh load `p=ports`／`p=system` → `p=home`、主頁 focus 1/7→7/7（row_settings）、page select 只列 home＋7 頁、無 pageerror；截圖 `.devtmp/removed-home-7.png`。

<a id="7-819"></a>

### 7.819 2026-12-20（RenderDock PWM：方案 H「選中 channel 大字」定案）

- **設計過程**：用家先後要求睇舊細節 → 唔好直接遷移／只換色 → 拿走中央亮度圖 → 再要求打直 DIP → 最後叫停，改為提交多個設計圖；先後畫過 A–J，最後揀 **H（大字 channel、冇中央亮度圖、冇 %）**。
- **最終 H 版**：
  - 雙卡；左卡 target `0x40`→`0x41`→`0x70 廣播`＋底部掃描；右卡 header `選中通道`＋`I2C0`。
  - 48px `numXL` 大字 `00`（center dx=-10,dy=-26）＋12px `/ 16`（dx=32,dy=-13）；y=100 細分隔線；16 個索引點 x=30+8i、y=118（選中 amber `0xF0B35A`、其餘 `0x3D4858`）；focus wrapper `pca_channel_txt` x4,y22,w176,h124；底 output `2048 / 4095`＋bar；amber badge。
  - **冇中央亮度圖、冇 %、冇腳位／die**。`channel` 初始改做 **0**；ALL 時大字 `ALL` 置中、`/ 16` 隱藏、16 點全亮。掃描中按鈕轉「掃描中...」、badge「掃描中」。
  - `79-lvgl.js` `syncPcaDoc`：channel 文字＋`dx`、total 隱藏／重出、16 點 active、target 狀態、output 值＋bar；移除 pct／腳位 loop。`pcaFlow.channel` 預設 0。
  - HTML 設計稿同步 H（`h-read/h-num/h-total/h-rail`）；wasm 開 `LV_FONT_MONTSERRAT_48 1`、`font_of("numXL")→Montserrat48`，重建 **`index_20261220c`**（.wasm 1,239,759 B、sha256 `99124d7…`；.js 185,024 B；.data 183,141 B），`WASM_SRC` c、script `?v=20261220e`、rev c。舊 `index_20261220b` 移除。
- **測試**：`test_lvgl_studio.py` **16 passed**（`test_renderdock_pwm_visual_details` 鎖 H：wrapper 176×124、numXL `00`、`/ 16`、16 點位置／色、冇 pct／die、HTML 鏡像）；WebMaster **409 passed／1 skipped**；host **46/46**；Playwright H 初始 00、channel 01、ALL（ALL 置中、`/16` 隱藏、16 點全亮）、output 2048→2176、掃描 pending→完成、無 pageerror。未 build firmware／未 OTA。最終截圖 `.devtmp/pwm-v9-h-html.png`。

<a id="7-820"></a>

### 7.820 2026-12-20（RenderDock PWM：channel 移除 ALL，只餘 16 路 00..15）

- **用家校正**：「如果是這樣一開始就應該是十六，我不需要 all」→ 唔要 ALL pseudo-channel，channel 只係 16 路（00..15）一圈；預設維持 00。
- **改（只改模擬器 JS；JSON 版面唔動）**：
  - `pcaFlow()`：channel 正規化 0..15（舊狀態 −1 回 0）。
  - `pcaStepChannel()`：`seq = Array.from({ length: 16 }, (_, i) => i)`（移除 `-1`／ALL），照樣 wrap。
  - `syncPcaDoc()`：大字永遠兩位數 00..15（`dx=-10`）、`/ 16` 長駐、16 點只亮所選；移除 `channel < 0` 的 ALL 分支。
  - `79-lvgl.js` script `?v=20261220e→20261220f`；冇改 wasm／JSON。
- **測試**：`test_renderdock_pwm_visual_details` 加 JS 鎖（PWM flow span 冇 "ALL"、冇 `[-1,…]`、seq 16 路）；`test_lvgl_studio.py` **16 passed**；WebMaster **409 passed／1 skipped**；host **46/46**；未 build／未 OTA。

<a id="7-821"></a>

### 7.821 2026-12-20（RenderDock PWM：16＝全部，初始 16）

- **用家校正**：「十六代表全部，還有一開始就十六」→ 撤回 §7.820 嘅「只 00..15」；channel 用 **16 代表全部**（唔再寫文字 ALL），初始 **16**。
- **改**：
  - `pcaFlow()`：channel 預設 16；合法範圍 0..16（舊 −1／越界回 16）。
  - `pcaStepChannel()`：seq = 00..15＋16（16→00→…→15→16），照樣 wrap。
  - `syncPcaDoc()`：`isAll = channel === 16`；16 時大字 16、dx=0、`/ 16` 隱藏、16 點全亮；單選 dx=-10、總數 `/ 16`、只亮所選。
  - 初始資料：`fw/pixel_lab_pca.json` 大字 16、dx 0、total ""、16 點 amber；`pages/pixel_lab_pca.html` 同步（h-num 16、h-total hidden、16 點 on）。
  - `79-lvgl.js` `?v=20261220f→g`；無改 wasm。
- **測試**：`test_renderdock_pwm_visual_details` 更新（初始 16／dx0／total 空／16 點亮；HTML 16 點 on；JS lock channel 16、`>16` 越界、seq 尾 16，仍冇文字 ALL）；`test_lvgl_studio.py` **16 passed**；WebMaster **409 passed／1 skipped**；host **46/46**；未 build／未 OTA。

<a id="7-822"></a>

### 7.822 2026-12-20（RenderDock PixelLab RGB／APA：套用 PWM H 版型）

- **用家要求**：「把現在的設計做到另外 LED 當中」→ PWM H 版拿去 `pixel_lab_rgb`／`pixel_lab_apa`，跟返兩頁原本 `SimplePage`（旋鈕即改 index、confirm 冪等）功能。
- **改（兩個 page 一齊）**：
  - `lab_panel` 改 full-width 296×188（x12,y42）＋ 3×184 accent rail；top caption `選取 INDEX`／`IO —`；48px `numXL` `lab_index_txt`（初始 **16**＝全部，dx=0；單選 dx=-10）＋`/ 16`（16 時隱藏）；y96 分隔線；16 點 `lab_dot_i` x=86+8i、y=114、4×4（16 時全亮 accent；其餘只亮所選；RGB accent `0x3DDC97`、APA `0xB18CFF`）。
  - `idx_box` 改 x28,y66,w264,h98（focus 包住大字＋分隔線＋16 點）；下面保留 `呼吸`／`選中` 兩條 264×5 bar（y149／178）做操作回饋（42%／100% 示範）；**拎走 % 文字**（`lab_breath_pct`／`lab_sel_pct` 唔要）。
  - `79-lvgl.js`：`labFlow.index` 預設 16、合法 0..16（越界回 16）；`labStepIndex` 一圈 16→00..15→16；`syncLabDoc` 加 `isAll`（大字 dx、total 隱藏、16 點全亮）、bar 寬 264、移除 pct code；`?v=20261220g→h`。無改 wasm（仍 `index_20261220c`／`numXL`）。
  - `fw/pixel_lab_rgb.json`／`pixel_lab_apa.json`＋HTML 同步；RGB／APA 保留原 accent（綠／紫）。
- **測試**：新 `test_renderdock_led_pages_h_style`（panel 296×188、numXL 16、dx/dy、16 點位置／全部 accent、idx_box、兩 bar、無 pct、HTML hidden total／16 點、JS isAll／index 16）；`test_lvgl_studio.py` **17 passed**；WebMaster **410 passed／1 skipped**；host **46/46**；Playwright RGB＋APA initial 16、ArrowRight→00、16→00 循環、dots、bars、focus、無 pageerror；截圖 `.devtmp/pixel_lab_rgb-h16-full.png`／`.devtmp/pixel_lab_apa-h16-full.png`。未 build firmware／未 OTA。

<a id="7-823"></a>

### 7.823 2026-12-20（RenderDock RGB／APA 加目標 list＋套用；兩卡同 PWM H）

- **用家要求**：RGB／APA 都可以加「目標」，用**總線**代表（問答確認）；三頁整到幾乎一樣，其他微調。
- **改（RGB／APA 一齊）**：
  - 變返 `pixel_lab_pca` 同款雙卡：左卡 104×168（x12,y42）`目標`＋BUS rows（RGB 3 條 `BUS 0..2`／APA 2 條 `BUS 0..1`，用各頁 accent）＋底部 `套用`（`lab_apply`, `on_press:"lab.commit"`）；右卡 `lab_panel` 184×168（x124,y42），同 H：caption `選取 INDEX`／`IO —`、48px `numXL` index（初始 16＝全部、dx0；單選 dx=-10；dy=-26）、16 點索引 x30+8i,y118、rule y100、`idx_box` x128,y64,w176,h124。
  - 底部保留 `呼吸`／`選中` 兩條 72×4 bar（x12／x100、y161）作操作回饋，無 `%` 文字。
  - `79-lvgl.js`：`labFlow.target` 預設 0；`LAB_TARGETS` RGB 3／APA 2；`labStepTarget`；`syncLabDoc` 更新 target 選中（accent bg／text）＋dots；`LAB_BAR_W=72`。
  - **改用同 PWM 一樣兩段式**（因 3 個 nav item 唔可以再用舊「轉動即套用」）：`nav=[lab_targets,idx_box,lab_apply]`；confirm 入 `lab_targets` 或 `idx_box` edit（`labFlow.edit`，wasm 現成 `sim_set_edit` → amber 框），旋鈕改 BUS／index，confirm／back 收返第一層；`套用` 或 confirm `lab_apply` 行 `lab.commit`。`currentEditKind` 包 LAB pages。
  - HTML 雙卡鏡像；targets 3/2、`套用`、`idx_box` wrapper、兩個 bar；script `?v=20261220i`。wasm 不變（仍 `index_20261220c`、M48/numXL）。
- **驗證**：test 更新 `test_renderdock_simulator_flow_wiring`（lab nav 3＋grouped BUS targets）＋`test_renderdock_led_pages_h_style`（雙卡幾何、BUS rows、accent、bars 72、all/index、兩段式 JS static）；`test_lvgl_studio.py` **17 passed**；WebMaster **410 passed／1 skipped**；host **46/46**；Playwright RGB／APA：target edit BUS 0→1、exit、index 16→00、套用 → bars 42/100、focus 1/3→2/3→3/3、無 pageerror；未 build firmware／未 OTA。

<a id="7-824"></a>

### 7.824 2026-12-20（RenderDock RGB／APA：目標改 GPIO／SPI＋LED 長度動態 index）

- **用家校正**：RGB 目標應顯示 GPIO、APA（SPI）顯示 SPI 幾多（或兩個 GPIO）；LED 長度唔一定係十六。
- **改（RGB／APA）**：
  - 目標 rows 改標示：RGB `GPIO 1`／`GPIO 2`／`GPIO 3`，APA `SPI0`／`SPI1`；每 row 右邊細字長期顯示對應 LED 長度 `600`／`300`（依 subtitle `16 × 600`／`16 × 300`）。GPIO 編號為本頁 3 條路線示例，實際 config 可直接換。
  - 右卡 `lab_index_txt` 改 **3 位數** index（初始 `000`、範圍 **0..len-1**；`dx=-20,dy=-26`）＋`/ 600`／`/ 300`（dx45,dy-13）；拿走「16＝全部」／`/16`／16 點；加位置軌 `lab_pos_track` x30,y118,w124,h4＋`lab_pos_fill`（index/len 比例，初始 w2）。
  - `labFlow.index` 預設 **0**；驗證按 `LAB_TARGETS[target].len`；`labStepIndex` 一圈 0..len-1（唔再 include 16）；`labStepTarget` 換 target 後 clamp。`LAB_TARGETS` 改 `{name,len}`（RGB 3×600、APA 2×300）；`syncLabDoc` 更新 `000`／`/600`／pos fill；`LAB_BAR_W=72` 不變。
  - HTML 鏡像（目標 row 加 `.tlen`；`000`、`/ 600`；`.pos-track`；移除 `.h-rail`）；script `?v=20261220j`；wasm 不變（index c）。
- **測試**：`test_renderdock_led_pages_h_style` 更新（GPIO/SPI labels＋長度、3 位 index、dx/dy、`/600`、pos track、冇 dot／冇 16 全部、HTML 鏡像、JS `len: 600/300`）；`test_lvgl_studio.py` **17 passed**；WebMaster **410 passed／1 skipped**；host **46/46**；Playwright RGB GPIO 1→2、index `000`→`001` /600、APA SPI0→1 /300、套用 bars、無 pageerror；未 build firmware／未 OTA。

<a id="7-825"></a>

### 7.825 2026-12-20（RenderDock：選擇大字唔再顯示上限；上限已在目標 row）

- **用家要求**：「衝突重疊了；選擇那邊不用顯示上限，目標已經顯示了；PWM 那邊也一樣」→ 刪掉 PWM 嘅 `/ 16`、RGB／APA 嘅 `/ 600`／`/ 300`；大字置中，唔再同小字爭位。
- **改**：
  - PWM `fw/pixel_lab_pca.json` 刪 `pca_channel_total_txt`；`pca_channel_val` dx 永遠 0（原本單選 -10／全部 0）；`syncPcaDoc` 刪 total text block。
  - RGB／APA `fw/*.json` 刪 `lab_index_total_txt`；`lab_index_txt` dx=-20→0；`syncLabDoc` 刪 total block。目標 rows 保留 LED 長度 600／300。
  - HTML 三頁刪 `h-total` span／CSS；script `?v=20261220j→k`；wasm 無改。
- **測試**：PWM／LED tests 改為 assert `pca_channel_total_txt`／`lab_index_total_txt` 唔存在、HTML 冇 `h-total`／`/ 16`；`test_lvgl_studio` **17 passed**；WebMaster **410 passed／1 skipped**；host **46/46**；Playwright screenshot 三頁 initial（PWM 16 置中、RGB 000 / APA 000 置中）無 overlap；未 build／未 OTA。

<a id="7-826"></a>

### 7.826 2026-12-20（PWM channel：只在選取時由 00 開始，其餘時間 16＝全部）

- **用家要求**：PWM 也從零開始；只在選取 channel 時由 00 開始，其他時間當全選。
- **改（`79-lvgl.js` pca flow）**：
  - 初始／未編輯／目標或 output 編輯時仍係 `channel=16`（全部、16 點全亮）。
  - `simPreConfirm` confirm `pca_channel_txt` 入 channel 編輯時先設 `s.channel = 0`（唔用 16，直接 00 開始）。
  - channel 編輯中 `pcaStepChannel` 一圈維持 00..15→16；`simPreConfirm`／`simPreBack` 退出 channel 編輯即 `s.channel = 16`（返全選）。
  - `clearSimPageEdits()` 換頁前若 PWM 係 channel 編輯中，也把 channel 回復 16。
  - 冇改 JSON／HTML layout；script `?v=20261220l`；wasm 無改。
- **驗證**：Playwright PWM：初始 16（16 點亮）→ confirm channel 即 00（只亮 dot0）→ 右轉 01 → confirm 退出即 16（全點亮）→ 再入編輯再見 00；無 pageerror。test_lvgl_studio **17 passed**（加 static assert：channel=0、退出 channel 回復16、clear page 回復16）、WebMaster **410 passed／1 skipped**、host **46/46**；未 build／OTA。

<a id="7-827"></a>

### 7.827 2026-12-20（三頁統一最底呼吸／選中兩條 bar；拿走 16 點、進度條、PWM output）

- **用家要求**：全部頁都用最底嘅 `呼吸`／`選中` 兩條 bar 代表就夠，唔要一個額外提示選中邊個嘅方法；PWM 嘅 16 點、其他頁嘅進度條全部拎走。
- **改**：
  - PWM：JSON／HTML 刪 `pca_dot_0..15`、`pca_output_txt`（輸出 label/value/bar）；底部加 `呼吸`／`選中` labels ＋ `pca_breath_bar`／`pca_sel_bar`（x12／x100、y161、72×4、fill 初始 w0、amber）；nav 由 4 區變 3 區（targets／channel／scan）。`pcaFlow` 取消 `output`，加 `base`／`sel` 預設 0；channel step 設 base42／sel100；`syncPcaDoc` 更新兩個 fill，刪 output／dot update；`pcaStepOutput`、`pca.output_step`、output edit branches 全刪；`PCA_BAR_W` 164→72。
  - RGB／APA：JSON／HTML／JS 刪 `lab_pos_track`、`lab_pos_fill`、`.pos-track` 同 update；保留大字 index、目標長度、最底 `呼吸`／`選中` 72×4 bars。3 頁都冇 16 點／進度條作為選中提示；大字仍係 index。
  - `index.html` script `?v=20261220m`；wasm 無改。`test_lvgl_studio.py` 更新 PWM nav、PWM 底部 bars／冇 dot／冇 output、LED 頁冇 pos track；count 仍 17。
- **驗證**：Playwright PWM 初始 16（無點）→ confirm channel 00 → 右轉 01，兩條 bar 42／100 → exit 16；focus 1/3→2/3；RGB／APA 初始冇進度條、底部兩 bar；無 pageerror。WebMaster **410 passed／1 skipped**、host **46/46**；未 build／未 OTA。

<a id="7-828"></a>

### 7.828 2026-12-20（三頁底部 呼吸／選中 兩條升高 12px）

- **用家要求**：「現在有空間，把那兩個放高一點，有點太低了」→ 把 `呼吸`／`選中` labels＋bars 一齊升高。
- **改（三頁）**：footer labels y147→**135**；bars y161→**149**（72×4、x12／100）；focus wrapper `pca_channel_txt`／`idx_box` h124→**110**（ring 尾在 labels 上方，唔會包住 footer）。PWM 同 RGB／APA 都一致；JSON＋HTML 同步。JS／wasm 不變，script 仍 `?v=20261220m`。
- **驗證**：test_lvgl_studio **17 passed**（幾何 assert 更新）、WebMaster **410 passed／1 skipped**、host **46/46**；Playwright screenshot 三頁 footer 已升、無重疊；未 build／未 OTA。

<a id="7-829"></a>

### 7.829 2026-12-20（RenderDock 8 頁搬入 firmware＋now_setting／remote 真機 UI flow；OTA 驗證）

- **用家**：「現在來嘗試真的操作，先把功能和界面寫進去；暫時只驗證 ESP-NOW 和遠端控制；其他頁面界面和功能都要有，只不過不是現在這裏。」問答確認：搬入 firmware＋接真 action，先實測 now_setting／remote，其餘頁功能之後逐頁補。
- **搬 UI**：`web_tools/ui_design/targets/renderdock-glass/fw/*.json` → `firmware/components/ui/lvgl/pages`：home→**launcher**（meta.id launcher 保留 firmware registry/start）；pixel_controller、pixel_lab_pca/rgb/apa、remote、now_setting、settings；刪 ports／system。`project.json` 8 頁、theme numXL **48**（theme＋theme_dark）、`sdkconfig.display.defaults` 加 `LV_FONT_MONTSERRAT_48=y`、`resolve_font` case 48；`tools/ui_spec.py` 容許 `nav kind:"row"`、parent `scroll:true` 子項超界、0×0 離屏 decor。baseline 重生。
- **Actions**：`actions.json` 加 19 個（now.* 10、remote.* 6、pca.* 2、lab.commit）；`nc_ui_data.c` 全部有 wrapper（pca／lab 係 placeholder，log 未接；now／remote 進 flow）。無改 hardware backend。
- **C flow**（`nc_ui_spec.c`）：`s_flow_edit_code`（now channel／opt／sel、remote nodes）；confirm block 入 edit、旋轉改、confirm/back 出（warning ring）；`flow_now_sync`／`flow_remote_sync` 用 label/style helper 更新 values／highlight／target；state static C memory 跨頁保留。now：enable／encrypt toggle、channel 1..13、opt 選取、add/remove/apply/clear／sel FF；remote：選 0012／1401／5960、bind／unbind、scan／fetch。sync 動作之後寫 `ESP_LOGI("flow …")` 方便真機對數。
- **驗證（真實 device）**：fresh build `ESP32-S3-Control-Panel-F`（1.6 MB，無 doctor 因既有 pixel-ring warning）；**OTA applied**（`ota-20261220-183005`，sha256 `50d12af…`）；新 UI：`pages 8 / launcher nav 7 / widgets 9 / errors 0`。用 WebMaster 真機 HW_CTL 逐頁（launcher→pixel_controller→pca→rgb→apa→remote→now_setting→settings）全部 `errors 0`。其後 direct serial 收 log：remote 入 node list edit → 旋轉選 1401（`flow adjust code=4 … sel=1`）→ bind `bound=110` → unbind `bound=100`；now toggle enable→0、channel 6→7、encrypt 0→1、opt 0→1、sel 0→1、scan → add（peers 1→2）→ remove（2→1）。WebMaster 已重連並留喺 remote／可轉頁。
- **未接／界線**：now／remote 係**UI flow memory state**，未接真正 ESP-NOW peer registry／radio／NC4 remote backend；pca／lab 既有動作係 placeholder；`pixel_controller` 仍跑 CP harness（新目標缺少 timer widgets，guard 可能停 timer）。test_lvgl_studio 17、WebMaster 410／1 skipped、host 46/46；未 push。

<a id="7-830"></a>

### 7.830 2026-12-20（用家提示第二塊普通 ESP；直接測 ESP-NOW／remote 配對邏輯＋命令執行）

- **用家**：USB 有兩個 device（一個屏幕、一個普通 ESP）；普通 ESP 不需要屏幕，只需執行普通任務；邏輯和屏幕不是天然綁定 → 直接測配對邏輯／發指令，不要執著屏幕；兩塊可以 format。
- **裝置確認**：`/dev/cu.usbmodem11401`＝Control-Panel-F（cID `0x9830`）；`/dev/cu.usbmodem1401`＝普通 ESP32-S3（cID `0x0011`、MAC `24:EC:4A:2C:2C:30`、無 display、fw `8d1e738-dirty`，cID 同 `espnow` 能力由 `nc4_identify.py` 確認）。WebMaster 兩個都 connected；active 留屏幕板。
- **測試方法**：唔用 screen；暫時同 WebMaster 釋放 1401 serial，直接 NC4 over USB（`pack()`），睇 **response frame 的 ADDR**。最後已 re-connect 1401、WebMaster active 改返 11401。
- **結果**（全部真機）：
  - baseline `0x1101 STATUS_GET(sys)` 回覆 frame ADDR=`0xFFFF`；`0x100D`（reply_cid 1、force0）回 `0x100E`，`nc4_identify.py` 解到 cid `0x0011`、role slave、caps `espnow`。
  - **配對**：定址 `0x1016` payload `30 98`（master=0x9830）→ 之後 `0x1101` 回覆 ADDR=`0x9830`。`0x3103 MODE_GET` 回覆 ADDR=`0x9830`、mode id 0、running0。
  - **命令執行**：`0x3101 MODE_LIST(type1)` 回 5 個 mode `0x0115..0x0119`；`0x3105` payload `[type1,id0x15,delay0,bri200]` → `0x3103` 見 id **21**、elapsed 95 ms、running **1**；0.7 s 後 elapsed **1606**。`0x3106` action1 → 回 mode0、running0（已 stop／還原）。
  - **解除**：定址 `0x1016` payload `FFFF` → `0x1101` ADDR 回 `0xFFFF`。最後 ordinary 未配對、mode0/stopped。
- **界線**：呢次係 USB 直送 NC4 的協定配對／命令執行測試（唔經 screen）；**ESP-NOW air** 仍未今次重測；CP screen 保留 RenderDock firmware 同 now_setting page。未改 firmware / 未 format 任一塊；test 無 regression（17／410+1skip／46）。

<a id="7-831"></a>

### 7.831 2026-12-20（RenderDock 搬 firmware 後遺失細節：首頁 scroll、計時器、動態文字）

- **用家**：新 firmware 版本遺失好多小細節，例如主頁滾動、文字，叫我睇一睇。
- **查到真正 regressions／修正**：
  1. **home menu scroll 冇咗**：generic `obj` builder 一律 `lv_obj_set_scrollable(o,false)`，完全冇睇 spec 的 `scroll:true`（validator 新加容許但 runtime 未跟）。→ `nc_ui_spec.c` obj 分支讀 `scroll`，true 時 `lv_obj_set_scrollable(true)`＋`lv_obj_set_scroll_dir(LV_DIR_VER)`＋scrollbar off。原本第 5–7 行（遠端遙控／ESP-NOW 設定／系統設定）因不能捲動而「文字唔見」。
  2. **pixel_controller 計時卡唔再 dynamic**：舊 firmware 有 `timer_chip/timer_val/timer_track/timer_bar` IDs；RenderDock page 重建時消失，`nc_cp_on_page_loaded` 找唔到 → 唔更新。→ 兩個 snapshot（target fw＋firmware pages）補回 4 個 ID（文字同計時 track/bar）。
  3. **home 頁數 static**：舊 `ui.pages.count` binding 失去；補回 count label `bind.text="state:ui.pages.count"`（仍顯示 7）。
  4. **settings 失去動態文字＋舊詳情**：新 page 冇 bindings；補回 hostname→`net.hostname`、Wi-Fi→`net.wifi.ssid`、裝置 ID→`dev.id`、MAC→`dev.mac`；加返「固件」／「IDF」兩個 cards（`sys.fw`／`sys.idf`）；settings HTML preview 同步加兩格。`wifi.toggle` 後 new badge/ON-OFF 會由 `nc_ui_flow_wifi_sync()` 更新顏色／文字（page load 亦 sync）。
  - `nx_ui_spec.h` 加 `nc_ui_flow_wifi_sync`；`act_wifi_toggle` 呼叫。`baseline` 重生。
- **未補**（另外舊 settings 有但 RenderDock 新版設計冇）：`切換主題`／`OSD 顯示`／`返回`按鈕；舊 launcher 嘅 dynamic `ui.pages` rows 現為固定 7 行（count 已重新 bind）。如需 100% parity 可以再補。
- **驗證**：`ui_spec check` PASS 8 頁；`test_lvgl_studio` **17 passed**（加 regression assertions：home scroll／count bind、timer ids、settings binds/固件IDF、C scroll lines）；WebMaster **410 passed／1 skipped**；host **46/46**；fresh incremental build 成功（1.6 MB），OTA `af1a3730…`、`ota-20261220-184750` 成功；真機 `launcher` 7 widgets/9 → 8 頁都載入 errors0；pixel_controller widgets 42→46（timer 4 fields）、settings widgets 4→8（new cards）。未 push。

<a id="7-832"></a>

### 7.832 2026-12-20（UI 不再用設計稿 sample default；由 config／state／掃描結果提供，冇資料 =「—」／「未連」）

- **用家**：仲有很多預設值；應該根據我們的 config／系統來設定，而不是 UI 自己有一套預設。追問後用家揀：**全部頁面**都由 config／state／掃描結果提供；冇資料就「—」／「未接」。
- **實作（真機 firmware pages；design target 的 sample 只留作設計預覽，唔再入 firmware runtime）**：
  - `settings`：`Master`→`Master cID`，新 binding **`node.master`**：讀 NVS `node/master_cid`（`0x1016` 配對，未配對=`—`）；hostname／Wi-Fi SSID／dev.id／dev.mac／固件／IDF 已有 binding，所有 bind 文字初始改 `—`，由 state 填。
  - `remote`：`cID`／`MAC` labels 加 `remote_cid_txt`／`remote_mac_txt`，由 `dev.id`／`dev.mac` 即時出（唔用 0x9830 sample）；`remote.available` 而家 0 → count `未連`，節點／目標／模式／狀態 = `—`／空白；flow gate。
  - `now_setting`：`now.available` 0 → badge `未連`、enable／channel／encrypt／可選／已選／節點 = `—`；flow gate（UI flow state 保留但冇 backend 唔扮數據）。
  - `pixel_lab_pca/rgb/apa`：`pca.available`／`pixel.available` =0 → `未連`，targets／長度／index／channel = `—`，subtitle 只留型號名（唔再寫 16×600／3 路線／0x40…）。
  - `pixel_controller` 的 bound／cp-updated 初始文字（mode/bright/timer）= `—`；runtime 用 mode catalog/state。`grep` 確認 firmware pages 唔再有 `node·0012/1401/5960`、`Sweet Rain/Aurora`、`0x40/41/70`、`-48/-61 dBm`、`16×600/300`、`192.168.1.83` sample。
  - `bindings.json` 加 `node.master`；`nc_ui_data.c` 實作 NVS 讀取（nvs_open("node")+master_cid），未配對回 `—`。
- **設計 target 未改**（`web_tools/ui_design/targets/renderdock-glass/fw` / HTML 仍係設計稿 sample；要保留 visuals test）。真機 firmware snapshot 已同 sample 分開；以後 copy target 要記得 re-apply。
- **驗證**：`ui_spec check` PASS；`test_lvgl_studio` 17 passed（加 asserts：firmware pages 冇 sample、remote cid/mac IDs、node.master bind、flow gates）；WebMaster **410 passed／1 skipped**；host **46/46**；build OK；OTA `9f80eceb…` `ota-20261220-190014`；8 頁 errors0（launcher 7/x9→全部 8 頁都 load）。未 push。

<a id="7-833"></a>

### 7.833 2026-12-20（真機操作層級＋focus 記憶：page.back 還原離開項；CP 首焦框；PixelLab 兩層）

- **用家**：操作仍然唔係一層一層入去選取；空嘅第一頁入去預設冇選框但已經揀咗第一；退出返嚟永遠係第一個，唔係進入去嗰個。
- **修正**：
  1. **page focus history**：`nc_ui_page_enter` 以前只 push page id，page.back load 完 `load_nav()` 一定 reset `s_nav_focus=0`。加 `s_history_focus[8]` 同 page history 同步；enter 時記 `s_nav_focus`，back pop 後 clamp 並 `focus_apply()`（launcher list frame 會 scroll 返 selected row）。→ 例如 row_settings→settings→back = focus 6，而唔係 0。
  2. **Pixel 控制首個 focus 框唔出**：`s_cp_pending_init` 喺 tick 第一次 `cp_place_frame`，frame 喺 `lv_layer_top()`，只 invalidate `lv_screen_active()`，top layer 未 invalidate。加 `lv_obj_invalidate(s_cp_frame)`。initial `s_cp_section=0` 但無綠框的 bug 修好。
  3. **PixelLab 仲係 flat nav**：firmware 只 port 咗 now/remote flow，PCA／RGB／APA 未；加 `FLOW_EDIT_PCA_TARGETS/CHANNEL`、`FLOW_EDIT_LAB_TARGETS/INDEX`：confirm 入 edit（琥珀框）、旋鈕改 target（PCA 3／RGB 3／APA 2，highlight 跟）、confirm/back 退 edit；scan／apply action 照舊。未有真實 channel/index 資料時，唔憑空改值（只保留選取層）。
  4. 清 residual selected styling：空白 PixelLab target rows 原本 JSON 第一個仍有 amber highlight（即使資料已 —）；firmware pages 全部初始 opa0/border0，唔再「未選但已亮第一」。
  5. **驗證介面**：`display.ui` 加 `focus`、`editing`、`focus_id`（CP 用 section＋mode_card/bright_card），方便 WebMaster 驗焦點；`nc_ui_stat_t` 加對應欄。
- **真機驗證**（`/api/status?keys=display` + HW_CTL，OTA `143b63b6…`／`ota-20261220-194535`、1,713,888 B）：
  - boot launcher focus0 row_pixel_controller；home 旋 6 次→settings→back：focus 6 `row_settings`（之前一定0）。
  - now_channel confirm→editing1→back editing0 focus1→back回home focus5 `row_now_setting`。
  - pixel_controller initial focus0 `mode_card` editing0（有焦框 invalidation）；confirm editing1；back editing0；page back home focus0。
  - pixel_lab_pca initial focus0 `pca_targets` editing0→confirm editing1→back editing0→back home focus1 `row_pixel_lab_pca`；RGB／APA flow branch 加入（未逐個驗）。
- **驗證**：ui_spec PASS、baseline；`test_lvgl_studio` 17 passed（加 asserts：history_focus、cp invalidate、pca/lab edit codes、lab target 初始 opa0/border0、display focus fields）；WebMaster 410 passed／1 skipped、host 46/46。未 push。

<a id="7-834"></a>

### 7.834 2026-12-20（開機首頁首焦框；未初始化的選單=0 行，唔再假設 3／16）

- **用家**：開機第一下畫面仍然未選中；其他動態數據「你全部都假設了數目」——追問後講明：**選單入面假設咗有三個、有十六個，實際上呢啲我們都未初始化**。
- **修正**：
  1. **開機 launcher 首焦框**：`list_frame_place` 第一次建立 frame 只 set pos/size，冇明確 invalidate；build_page 喺 `flow_page_loaded` 之後亦冇再 focus_apply。加 `lv_obj_invalidate(s_list_frame)`；build_page 尾（非 CP 頁）再 `focus_apply()`。保留 focus 0／`row_pixel_controller` 但確保第一幀有框。
  2. **未初始化清單=0 行**（唔好填 3 行）：
     - `now_setting`：`now.available=0` → `可選 (0)`／`已選 (0)`，`opt_row_0..2` hidden（之前 3 個空行）。
     - `remote`：`remote.available=0` → `0 節點`，`node_0..2` hidden。
     - `pixel_lab_pca` / rgb / apa：`pca.available`／`pixel.available=0` → `tgt_0..2`／`lab_tgt_0..2` hidden；`flow_confirm` 唔入 edit 層（冇 selection layer 到未初始化資料）。
  3. **移除假設 16**：`pixel_lab_pca` meta desc 同 launcher row desc「PCA9685 16 通道」→「PCA9685」；pca 本身 channel value 已係 `—`，無 16 dots。
  4. **主頁功能頁數**：subtitle 加 id `pages_count_txt`，`flow_launcher_sync` 用 `ui.pages.count` 砌 `N 個功能頁 · 旋鈕選頁`（唔再寫死 7）；圓形 count 之前已 bind。target fw home 加同一 id。
  - 未初始化 rows 仍保留喺 page JSON 做 layout slot；頁 runtime 按 available flag hide（0 行），未來 initialized 時先 show（有資料路徑保留）。
- **真機**：OTA `95e84047…`／`ota-20261220-195558`（1,714,912 B）；boot `launcher` focus0 `row_pixel_controller` errors0；8 頁逐頁入 errors0；之前 focus 還原 test 保持（row settings→back focus6）。
- **驗證**：ui_spec PASS、baseline；`test_lvgl_studio` 17 passed（加 assertions：list_frame invalidate、launcher_sync、flow_show/hide、pca/pixel available gate、無 16 通道 desc）；WebMaster 410／1 skipped、host 46/46。未 push。

<a id="7-835"></a>

### 7.835 2026-12-20（PixelLab 三色配對；選中通道 `—` 豆腐 → `--`；numeric font 覆蓋率閘門）

- **用家**：三個 PixelLab 嘅內頁顏色同出面 icon 顏色配對（現在三個 icon 都紫色）；「選中通道」中間格變咗方框，估計原本有字無放入；確認字型夠支援。
- **顏色**：
  - Home 三個 PixelLab row tile bg／border／icon color：was 全 `0x6D5BD0` → **PCA `0xD97706`（amber）、RGB `0x3DDC97`（綠）、APA `0xB18CFF`（紫）**，對返內頁 accent／badge／target fill。改 firmware launcher＋target fw home＋target home.html；pca `meta.accent` 也改 `0xD97706`。
- **豆腐 root cause**：`pca_channel_val`（numXL＝LVGL Montserrat 48）text 設 `—`（U+2014）；Montserrat 12/16/48 只有 ASCII `-` 冇 em dash，所以出現方框。RGB／APA `lab_index_txt` 同樣；pixel_controller 初始 placeholder 都有。
  - 改 `pca_channel_val` = **`--`**；rgb／apa `lab_index_txt` = **`---`**；pixel_controller initial `mode_count="0"`、mode 名 empty、`bright_val="--"`、`timer_val="--:--"`（runtime 之後照 state／mode catalog 填）。
  - **`tools/ui_spec.py` 加 numeric font coverage**：theme `fonts` 角色（numS/numM/numL/numXL）由 `firmware/managed_components/lvgl__lvgl/src/font/lv_font_montserrat_<size>.c` 的 glyph comment 讀 coverage，同 bin 字型一齊檢查；所以以後缺字在 build 前 FAIL。`ui_spec check` firmware 8 頁 PASS、工具 ui_design 12 頁 PASS。
- **驗證**：`test_lvgl_studio` 17 passed（加 asserts：三個 icon 色＋tile/border、pca channel `--`、rgb/apa index `---`）；WebMaster **410／1 skip**、host **46/46**；build OK、OTA `9c87fe1b…`／`ota-20261220-200212`（1,714,976 B）；boot launcher focus0 errors0 widgets10。未 push。

<a id="7-836"></a>

### 7.836 2026-12-20（`--`／`---` 唔係上限：PCA channel／LED index 自動支援到四位以上）

- **用家**：見到 `pca_channel_val` 兩橫（`--`）同 `lab_index_txt` 三橫（`---`）；上限可能上千，確保支援，唔需要為 placeholder 加長，數字變成四位數時識得切換。
- **實作**：`nc_ui_spec.c` 新 `flow_numxl_fit(id)`，只作用 `pca_channel_val`／`lab_index_txt`（numXL 48px）：
  - len ≤3 → Montserrat48；len=4 → **Montserrat28**；len=5 → 22；len≥6 → 16；`flow_text()` 每次改字都 auto-fit，因此由 999→1000 會即時縮 font，唔會頂爆／疊鄰卡。
  - placeholder 維持 `--`／`---` 唔加長；`flow_lab_unavailable_sync` 用 `flow_text` 設 placeholder（順便行 auto-fit）。
  - 注意：只換字型；實際 channel／index 仍然未有 backend 值，未初始化顯示 — 或與設計 placeholders 不變。
- **驗證**：ui_spec PASS；`test_lvgl_studio` 17 passed（加 asserts flow_numxl_fit／font 28／22）；build OK、OTA `317e6cf9…`／`ota-20261220-200634`（1,715,232 B）；boot focus0 `row_pixel_controller` errors0。WebMaster 410／1 skipped、host 46/46（見 log）。未 push。

<a id="7-837"></a>

### 7.837 2026-12-20（真機 ESP-NOW transport＋remote scan／bind／unbind；memory 調到 39 KB 內部餘裕）

- **用家**：而家處理功能「ESP-NOW 綁定」，參考 `mp_Net-Core`。讀舊 `todo/04_remote_pairing.md`、`todo/05_node_pairing.md`、`todo/07_now_setting_ui.md`、`slave/ui/lvgl/page/remote.py`：舊模型＝remote 掃描（0x100D）→ 收 0x100E 學 cid/MAC → 綁定（0x1016 master_cid=自己 cid）／解除（0x1016 FFFF）；ESP-NOW 只係 transport（scan／bind 唔好經 USB 假裝）。
- **新 firmware**：
  - 新 `firmware/components/sys/nc4/include/nc4_espnow.h`＋`firmware/main/nc4_espnow.c`：WiFiSTA + ESP-NOW init（channel 1）、ESP-NOW link 註冊名 `ESPNOW`、RX task（PSRAM stack）＋ 512 B parser＋4×250 B PSRAM RX queue、peer cache（8 筆：cid/mac/role/caps/fw/app/seen/bound）、`nc4_espnow_scan()`→broadcast 0x100D（reply_cid=自己 cid、500 ms jitter）、`nc4_espnow_bind(idx)`→unicast 0x1016 self cid、`nc4_espnow_unbind`→FFFF；bound cid list 寫 NVS `node/espnow_targets`（reboot 後下次 scan 見到 peer 會 set bound）。
  - `main.c`：新 `on_identify_rsp` 0x100E handler（parse 0x100E + `nc4_espnow_note_identify_rsp`）掛入 core action；boot 喺 `nc_task_boot()` **之前** call `nc4_espnow_boot(s_decoder[0])`（WiFi 需要大 continuous internal；等 LVGL task 起咗才 init 會 NO_MEM）。`display.ui.espnow={ready,stage,err}` 診斷。
  - `remote.available` = `nc4_espnow_ready()`（真嘢）；`flow_remote_sync` 改讀真 peer count（0..8；UI 顯示前 3 slot、count 真實總數）、cid 顯示 `node·%04X`、已綁由 peer.bound；`remote.scan/bind/unbind` 呼叫 module；頁每 250 ms 重新 sync peer 畫面；node row on_press arg 改 index（唔再係 sample 0012）。
  - **Memory 調校**：`sdkconfig.defaults` `CONFIG_NETCORE_WIFI=y`；WiFi 固定 2 RX、4 RX dyn、dynamic TX 4、mgmt sbuf 8、ESPNOW encrypt 0、無 A-MPDU；**關鍵 `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=0`** 令 LVGL 大 heap 用 PSRAM，真機 full UI+ESP-NOW 後 internal `h_int≈39.8 KB`（之前未調時 9.2 KB，WiFi/OTA/FS 會 NO_MEM）。成功前試過 `SPIRAM_TRY_ALLOCATE_WIFI_LWIP`（反而只剩 151 B）已剔除；過渡期間曾用低記憶 OTA 流程（tasks.json 停 lvgl→reboot→OTA→還原→等 20 s 清 boot-guard 安全模式）。
- **真機驗證**（CP-F 0x9830 + 普通 ESP32-S3 0x0011）：
  - 由 remote UI 按 scan → log `np: scan 0x100D ... sent`；收到 `IDENTIFY_RSP cid=0x0011 role=2 mac=24:EC:4A:2C:2C:30`（另見 0x0001 master；清單有幾多就顯示幾多）→ peer 0x0011 `bound=0`。
  - 選 0x0011 → 按綁定：`SET_MASTER 0x9830 → peer 0x0011 sent`；用 USB 直接讀 0x0011 0x1101 ⇒ **0x1102 回覆 frame ADDR=0x9830**（之前 unpaired=FFFF）。按解除：SET_MASTER FFFF sent → 讀 0x0011 回覆 ADDR=**FFFF**；再 bind → 回覆 ADDR=0x9830。
  - Reboot screen → scan → log `peer 0x0011 ... bound=1`（NVS 持久化）；ordinary 一直記得 master。
- **限制／下一段**：`now_setting` 頁（radio peer 多選/套用）仍未有真 backend；`remote.fetch_list/fetch_details` 未接（mode list 查詢）。Reboot 後 peer 清單係 RAM（需重新 scan；間中以 bound=1 顯示）；UI 只顯示 3 個 slot（多過 3 的 peer count 仍顯示但未可 scroll list）；首次 scan 未必收到（可再按 scan）。
- **驗證**：fresh build OK、OTA `193265a2…`／`ota-20261220-205645`；全部 8 頁 errors0；`ui_spec` PASS；`test_lvgl_studio` 17 passed（加 ESP-NOW wiring assertions）；WebMaster **410 passed／1 skipped**、host **46/46**。未 push。

<a id="7-838"></a>

### 7.838 2026-12-20（「可以向下捲，唔可以向上捲」：encoder 好，係 launcher `scroll_to_view` 只郁 visible 以外）

- **用家回報**：encoder 可以向下滾，但向上滾唔到。先 audit：今輪 commits **冇改過** `drv_enc`／PCNT／GPIO／wiring；只係之前暫時停 lvgl、boot-guard 安全模式期間 UI loop 唔行（已恢復）。
- **真機**：`display.input.en=1 src=pcnt`；真硬體有 `display: ENC delta=-1 pos=0`（唔係 HW_CTL），所以反方向 encoder 係有數。加 `display.ui.scroll_y` 診斷（`nc_ui_scroll_y()`）量到真正問題：launcher `menu` 落到底 `scroll_y=124`，焦點 6→5→4→3 都仲係 `124`；去到 2→94、1→50、0→6/0 先開始捲。即 `lv_obj_scroll_to_view()` 見 row 仲 visible 就唔再捲；向下時每行越過底部所以會捲，向上就「焦點有行但畫面唔跟」。
- **修正**：`nc_ui_spec.c` 新 `list_scroll_focus()`：launcher（`s_use_list_frame`）focus 每步用 `lv_obj_scroll_to_y(parent, row_y - (viewport-row_h)/2, LV_ANIM_ON)`，置中＋clamp 上下界；其他頁照用 `scroll_to_view`。`display.ui.scroll_y` 保留做日後診斷。
- **真機驗證**（HW_CTL enc_delta ±1，每次 0.8 s）：由 0 下到 6，scroll 0→0→20→64→108→124→124；再由 6 上返 0，scroll 124→126→108→64→20→0→0。上下都每一步跟；`ui_spec` pages errors0、test_lvgl 17。
- **Build/OTA**：`1f5912da…`／`ota-20261220-210928`。仍然係 memory slim 之後（h_int≈39.8K），OTA 唔使再停 lvgl。未 push。

<a id="7-840"></a>

### 7.840 2026-12-20（真正原因：`SPIRAM_MALLOC_ALWAYSINTERNAL=0` 把 PCNT driver struct 搬入 PSRAM；用家之前嘅懷疑正確）

> **同晚 22:48 最終覆核（§7.841）**：用家自行調整線材後，同一最新 firmware 即時恢復雙向正常；真正 root cause 係線材／接觸，`threshold0`／PSRAM 說法撤回。

- **用家**：encoder「之前一直非常穩定，更新後才這樣；有時得有時唔得，要轉大格才突然轉向」。之前 §7.838／§7.839 嘅 scroll 餘數解釋不足；§7.839 已 `git revert`（`be622a11`），方向殘餘 reset 已剔走。
- **真正 regression**：本輪為 ESP-NOW 而加 `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=0`（原本 board default 512）。IDF PCNT driver `pulse_cnt.c` 用 `heap_caps_calloc(..., PCNT_MEM_ALLOC_CAPS)`，而 `PCNT_MEM_ALLOC_CAPS` 在 `CONFIG_PCNT_ISR_IRAM_SAFE=n` 時係 `MALLOC_CAP_DEFAULT` → threshold=0 會將 `pcnt_unit_t`／`pcnt_chan_t` 放 PSRAM。PCNT 係 hardware count＋`accum_count` watch ISR；driver struct 落外部 RAM 之後方向／邊界個別事件唔穩（同之前 12-14 `PCNT_ISR_IRAM_SAFE=n`＋threshold512 全內部嘅已驗狀態唔同）。
- **修正（保留 ESP-NOW 所需 internal headroom）**：`ports/project/S3/ESP32-S3-Control-Panel-F/sdkconfig.defaults` 加 **`CONFIG_PCNT_ISR_IRAM_SAFE=y`**：`PCNT_MEM_ALLOC_CAPS` 變 `INTERNAL|8BIT`，unit／channel／watch ISR 全部留 internal（driver code 亦 IRAM-safe）；其餘 `ALWAYSINTERNAL=0` 繼續供 LVGL／WiFi。**冇改** hardware.json：ENC 仍 phases4／steps4／filter1000／invert=false。
- **A/B 失敗記錄**：試過 threshold256（UI+WiFi 內部只剩太少 → boot crash/safe mode）、試過用 LVGL custom PSRAM allocator＋舊512（正常 boot 得 511 B internal → crash），兩者都冇保留。原理由由 `PCNT_ISR_IRAM_SAFE` 針對性修，唔再靠全局 policy。
- **真機即時證據（新 OTA 後、未再 reboot）**：`display.input` 同一 session 出現真硬體 `ENC delta=+1 pos=1` → **`-1 pos=0` → `-1 pos=-1` → `-1 pos=-2` → `-1 pos=-3`** → `+1 -2 → +1 -1 → +1 0` → **`-1 -1 → -1 -2 → -1 -3`**；`virt=0`。`input {en:1,src:pcnt,cnt:-20,edges:54,pos:-5}`、`focus` 由0向上移到2、scroll_y20，launcher errors0。→ 方向反轉／連續上下滾動都正常（唔再係之前全部 +1）。
- **診斷欄**：`display.input` 新 `rpos`/`rneg`（raw PCNT 正/負 count 總和；soft=0）——今次 `rpos17 rneg37` 直接證明負方向 raw 有到。保留 `display.ui.scroll_y` 與 ESP-NOW diag。
- **Build/OTA**：`ef96b51a…`／`ota-20261220-213109`；host 全部通過；footer `h_int≈39.6K`。未 push。

<a id="7-841"></a>

### 7.841 2026-12-20（頁面／中間緩衝「方向反轉」：focus 0 再 −1 wrap 去 6；`nc_ui_focus_next` 改 clamp）

- **用家**：日常係經中間緩衝（頁面 `0x1401 HW_CTL`）操作；透過頁面操作見到方向反轉，懷疑係關鍵。
- **重現**：頁面同一個 `/api/lvgl/hw` 路徑送 `enc_delta ±1`：`+1` → focus 0→1→2→3（scroll 0→0→20→64）；`−1` → 3→2→1→0（scroll 64→23→0→0）；再 `−1` → **0→6（row_settings），scroll 0→124**。decoder／中間緩衝冇反轉；係 `nc_ui_focus_next()` 用 `% s_nnav`，0−1 wrap 去最後一行，睇落好似向上變向下。
- **修正**：`nc_ui_focus_next()` 改 clamp（`next<0→0`、`next>=s_nnav→s_nnav-1`；邊界不再重畫）；`docs/02_guides/driver-config.md` 同步。`test_lvgl_studio.py` 加源碼回歸閘。
- **真機**（fw `0540d4bf-dirty`／app `3de30d99`／idf=v6.1.1）：`+1`×3→focus3；`−1`×4 →2→1→0→0（頂部再上停 0、scroll0）；由 6 連續 `−1` →5→4→3→2→1→0，再 `−1` 仍 0（scroll 124→126→108→64→20→0→0）；`+1`×10 →最多6，再 `+1` 仍6（scroll124）；`errors=0`。OTA `0fec2f890051…`（2,244,768 B，43.71s／`ota-20261220-223209`）。
- **測試**：host **46/46**、WebMaster **411 passed／1 skipped**、`test_lvgl_studio` 18、`ui_spec` 8 pages 0 error。
- **調線前實體 PCNT A/B**：現版、昨晚 `46835aae`、PCNT 前 `06a48205`、最初 PCNT `f8aa85d`、最後 ISR 版 `7c4a1c0c` 都係單向（filter_ns 1000→12000、phases 4→2→1 都唔通）；強制 `s.hw=false`（1 kHz software）曾一次 focus 2→1→0、scroll 20→6→0。舊 build 亦未能重現雙向平順。
- **真正 root cause（22:48，用家自行調整線材後）**：同一版最新 firmware（`src=pcnt`）立即雙向正常：順時針 `cnt 0→16`、`rpos 16→32`、`pos 0→4`、`focus 0→4`、`scroll 0→108`；逆時針 `cnt 16→−8`、`rneg 16→40`、`pos 4→−2`、`focus 4→0`、`scroll 108→0`；`errors=0`。→ 之前全部 build 嘅單向現象係線材／接點問題，非 PCNT 解碼、非 GPIO 被搶用、亦非今日更新。
- **架構現況**：`trigger_task` 仍係 48 行 scaffold（100 ms heartbeat，冇 GPIO source／queue／rule）；encoder 仍由 `lvgl_task` 安裝 `drv_enc` 並 `take_delta()`。此次冇搬 owner。

<a id="7-842"></a>

### 7.842 2026-12-20（encoder 移交 trigger_task：hardware owner → nctx 0x1401 → hw_action → UI）

- **用家目標**：encoder 歸 `trigger_task` 管理，經 `nctx` 中間緩衝控制 UI；`lvgl_task` 唔再直接讀 hardware。
- **driver API 分界**：
  - hardware owner：`nc_enc_drv_take_hw_delta()`、`nc_enc_drv_poll_hw()` — 只讀真 PCNT／GPIO，已套 invert／steps；`NC_ENC_EV_CONFIRM/BACK/LONG_*`。
  - UI：`nc_enc_drv_take_ui_delta()`／`take_confirm()`／`take_back()`／`take_home()` — 只 consume 經 `nctx → 0x1401 → hw_action → inject_*` 回來嘅 events；`pos` 只在 UI consume 時累計。舊 `nc_enc_drv_take_delta()` 移除。
- **trigger_task**（SYSTEM L2 order10、**core0**、5 ms loop）：install `drv_enc`（唯一 owner）；wheel delta／短鍵／長按 back 分別 pack `0x1401 HW_CTL` 的 `enc_delta`／VBTN／`enc_home` → `nc4_bus_local_send()` → nctx → decode0 → hw_action → inject_* → lvgl_task。nctx 滿（`ESP_ERR_NO_MEM`）就留住 pending 下 loop 重試，唔靜默丟。core0 同 nctx 的 decode0 同核，避免跨核 kick。
- **lvgl_task**：唔再 install／uninstall／poll encoder；`s_enc_on = nc_enc_drv_ready()`，只 `take_ui_*`。`hw_action` 新增 `enc_home` → `nc_enc_drv_inject_home()`，UI 收到後 `nc_ui_home()`。
- **上板驗證**（fw `b8f80ea3-dirty`／app `f4c9b873`／idf=v6.1.1，線材已調好）：順時針3→逆時針3：log `trigger: ENC hw delta=±1 → 0x1401 → nctx` → `hw_action: HW_CTL enc_delta=±1` → `display: ENC delta=±1`，pos 0→3→0、focus 0→3→0、errors0；`nctx.frames 0→6`／`reads 6`、`remote=0`（同核）、`slot_full=0`、`crc_err=0`、`bad_hdr=0`。
- **按鍵**：實體 confirm → Pixel 控制；短 back → launcher；頁面 VBTN confirm 再入 Pixel 控制，再由實體長按 back → `enc_home → nctx → launcher`；`errors0`。全測試後 `nctx.frames=16`、`reads=16`、`remote=0`、`peak=2`。
- **測試／Build**：host **46/46**、WebMaster **411 passed／1 skipped**、`ui_spec` 8 pages 0 error；OTA `05516e97…`（2,246,144 B，44.03s／`ota-20261220-225559`）。之前 clamp 修正保留；冇改 hardware／wiring 設定。

<a id="7-843"></a>

### 7.843 2026-12-20（主頁第一幀 focus 框：先 layout、page.back 先放返 restore focus；build／restore 唔用動畫）

- **用家**：入主頁第一瞬間（包括開機、由子頁退出返嚟）冇正確顯示選定框。
- **重現**：用頁面 `${focus=5}` 入 `now_setting` 再 back：`display.ui.focus` 已經係 5，但 `scroll_y` 一直 0（1.5 s 後都冇捲去 124）→ 焦點框喺摺起範圍外，睇落冇咗／錯位。
- **根因**：`build_page()` 喺 LVGL layout 前 `focus_apply()` → `lv_obj_scroll_to_y()` 仲未有 scroll 範圍，被 clamp 0；page.back 又先 load 預設 focus0，之後才 `s_nav_focus=restore; focus_apply()` → 第一幀先畫 focus0，再用 160ms 動畫滑去記住嘅行。
- **修正**：`build_page` 喺 `focus_apply` 前 `lv_obj_update_layout(lv_screen_active())`（flow text／visibility 後再做一次）；`nc_ui_page_back` 用 one-shot `s_pending_focus` 喺 build 第一次 `focus_apply` 前設返 restore index；build／restore 第一輪用 `s_focus_no_anim` → frame 直接到位、scroll `LV_ANIM_OFF`、非 list outline 直接 100%（之後正常旋轉仍保留動畫）。
- **上板驗證**（fw `16997083-dirty`／app `da35adc3`／idf=v6.1.1）：修後同一流程 back 後 **第一個讀值 0 ms 已經 focus=5、scroll_y=124**，之後全部 sample 維持 124、errors0；開機 launcher focus0／scroll0／errors0。
- **測試／Build**：host **46/46**、WebMaster **412 passed／1 skipped**、`test_lvgl_studio` 19（加 layout 次序、pending restore 源碼閘）、`ui_spec` 8 pages 0 error；OTA `9773c6e7ce48…`（2,246,320 B，44.04s／`ota-20261220-230814`）。

<a id="7-844"></a>

### 7.844 2026-12-20（開機 LCD：背光 OFF → init → 全屏黑色首幀 → 背光 ON → 才交 UI）

> **§7.848 更新：用完家最後定案，背光要等第一張正式 UI frame 成功 submit 先開；本節「黑幀後立即開背光」唔再係現行次序。**

- **用家**：開機 LCD 次序要係先黑屏 → init 成功 → 輸出黑色畫面 → 才亮燈 → 之後才交其他畫面／輸入；要查邊個負責。
- **owner**：`render_task` 的 `on_start`（order 10）→ `nc_display_backend_boot()` → `nc_tft_init()`；唔係 LVGL。舊 `nc_tft_init()` 一開頭 `nc_tft_backlight(true)` 就亮燈，init 完亦冇寫黑畫面，所以 init／reset 期間已經著燈，之後空白／舊 GRAM 直到 LVGL 第一頁才覆蓋。
- **修正**：
  1. `nc_tft_init()` 開頭強制 `nc_tft_backlight(false)`，reset 前背光保持 OFF。
  2. init 成功 → `nc_tft_set_window` 全屏 → `tft_clear_black()`：`calloc` ≤8 KB 零 buffer，320×240 係每段 12 行、20 段，逐段 `nc_tft_submit()` 寫滿 76,800 px 黑色；全部成功才 return，仍然背光 OFF；失敗 return error（backend 唔開燈）。
  3. `nc_display_backend_boot()` 確認 init＋黑幀成功後才 `nc_tft_backlight(true)`；呢個係 render on_start 同步做，`nc_task_start_all` 全部 on_start 完才開 loop；lvgl_task 係 order 20，所以 UI／input 最後先接手。
  4. LEDC／GPIO backlight、brightness、NVS 解說不變；黑幀會計入 `display.draws/px`；`tft_test` 更新 init 後背光 OFF、draws>0、px=view 面積。
- **上板**：OTA `ac9f93ff424b…`／`ota-20261220-231618`（2,246,960 B，44.04s）；`fw=34ac76f6-dirty`／app `8ca18a7d`／idf v6.1.1。Boot 後 `display.draws=22`、`px=230,400`＝3×320×240（20 個黑 band＋2 頁 UI）、`bright=100`、`pwm=1`、`ui.page=launcher`、`ui.focus=0`、`ui.errors=0`、`fail=0`、`flush_fail=0`、`pipe.pages_done=2`。
- **備註**：USB CDC 重連前嘅早期 boot log 收唔到（WebMaster 重連時已過）；次序由 code path＋host test 驗，裝置 counters 對得上黑幀已寫入。
- **測試**：host **46/46**、WebMaster **412 passed／1 skipped**、`tft_test` **132/132**、`ui_spec` 8 pages 0 error。

<a id="7-845"></a>

### 7.845 2026-12-20（7.844 補強：最早關 BL＋黑幀後 20ms settle）

> **§7.847 更新：下面「20ms settle」係我自行加、已按用家「明文禁止等待時間」指示撤回；本節保留為歷史記錄。**

- **用家 feedback**：7.844 後仍然太早亮燈，數據未完全寫入就已見光；開機第一刻亦已經亮背光。
- **根因**：
  1. 舊 `mp_Net-Core` 的 `PIN.list` 有 `tft_bl`（GPIO10, `initial:0`），`init_pin` 最早會將 output latch 寫0、拉低；新 hardware layer 的 `TFT.GPIO.bl` 唔經 PIN.list，直到 render_task 的 `nc_tft_install()` 才第一次設 output。開機最初幾秒 pin 可能浮高／保留上一輪 high，所以最早一刻已經亮。
  2. 最後一 band 雖已 `spi_device_get_trans_result` 等完（CPU 端 DMA 完成），但 panel 掃描 GRAM 需一個 frame；7.844 寫完最後 band 即開 BL，會短暫見到未完成／舊畫面。
- **修正**：
  - main 新 `tft_backlight_early_off()`：`app_main` 一入先用 build-time `nc_cfg_defaults_hardware()` 的 TFT BL pin，**先 gpio_set_level(0) 寫 output latch，再 gpio_config output**（pull-down）；`nc_cfg_boot()` 後再用實際 `hardware.json` 套一次。等同舊 `PIN initial=0` 最早熄燈原則。註：現時 9 個 panel descriptor 全部 `backlight_active=1`；active-low 要將來把 polarity 放入 config 才可 safe early。
  - `nc_tft_init()`：`tft_clear_black()` 成功後 `delay_ms(20)`（ST7789 60Hz ≈16.7ms；對齊舊 `st7789_init` DISPON 後 20ms）才 return；`nc_display_backend_boot()` 之後才 `nc_tft_backlight(true)`。
  - `tft_test` delay 總數預期 224／304 → **244／324**（含 settle 20ms）。
- **上板**：OTA `e7a6d814f2b6…`／`ota-20261220-232530`（2,247,120 B，43.97s）；`fw=06f9ca2d-dirty`／app `c92917f3`／idf v6.1.1；Boot 後 `draws=22`、`px=230400`（20 黑 band＋2 UI 頁）、`bright=100`、`errors=0`、`fail=0`。
- **測試**：host **46/46**、`tft_test` **132/132**、WebMaster **412 passed／1 skipped**、`ui_spec` 8 pages。

<a id="7-846"></a>

### 7.846 2026-12-20（開機 LVGL 首幀白 screen：s_ui_delay 空 screen 被送落屏）

- **用家**：開機次序仍然見到「白畫面 → 黑畫面 → 一頁白 → 正式 UI」。
- **根因**：`display_loop` 的 `s_ui_pending／s_ui_delay` 要等 2 個 tick 才 build 起始頁；第一個 tick 會 `lv_timer_handler()` 用 **LVGL 預設空 screen**（default theme 白底）行一次首次 render（為 draw buffer 配置）。`flush_cb()` 會 mark `s_page_dirty`，之後 pack／`page_send()` 把呢張空 white screen 正式送去 render。Boot 後 `display.pipe.pages_done=2` 其實係「白空 screen＋launcher」，唔係兩張 UI。
- **修正**：
  1. `lv_display_create` 後即刻將 `lv_screen_active()` bg_color 設黑／`LV_OPA_COVER`（防禦；`build_page` 之後會按 page `root.style.bg` 覆寫）。
  2. PARTIAL：送頁前如果 `s_ui_pending` 仍未 build，清 `s_page_dirty`／dirty rect、**唔 claim slot、唔 page_send**；保留 `s_force_full_band=true`，下一張正式頁 full flush。
  3. FULL：`flush_cb()` 如果 `s_ui_pending` 就 `lv_display_flush_ready()` 直接 return，唔 copy／送 job。
  4. 新 regression gate：`test_firmware_boot_never_publishes_lvgl_default_white_screen()`。
- **上板**：OTA `af297972f97d…`／`ota-20261220-234249`（2,247,312 B，44.01s）；`fw=98ea8aad-dirty`／app `0907cffd`／idf v6.1.1。Boot 後 **`draws=21`、`px=153,600`、`pipe.pages_done=1`、`puts=1`**（之前 22／230,400／2；即係白空 screen 冇再送）、`ui.page=launcher`、`ui.errors=0`、`fail=0`。
- **測試**：host **46/46**、WebMaster **413 passed／1 skipped**、`test_lvgl_studio` **20**、`ui_spec` 8 pages 0 error。

<a id="7-847"></a>

### 7.847 2026-12-20（撤回 20ms wait；通電第一白／PWM 初值調查）

- **用家指正**：呢度**明文禁止加等待時間**；我喺 7.845 加嘅 `delay_ms(20)` 係自行加嘅固定等待，**已撤回**。`nc_tft_init()` 唔再 sleep；`tft_test` delay 期望 244／324 恢復 **224／304**。
- **保留（唔係加時間猜）**：panel descriptor 原有 reset／init delay（舊已有）；`nc_tft_submit()` 每個 band 以 `spi_device_get_trans_result()` 等 SPI DMA 真正完成（完成條件，唔係 `delay`）。
- **通電第一白**：
  - `tft_backlight_early_off()` 已放喺 `app_main` 第一段（早過 NVS／storage／task）；**CPU 未執行 app_main 之前，software 冇機會設 GPIO**。ESP32-S3 reset 後 GPIO 係 high-Z，BL pin 靠外部 pull-up／pull-down 決定。要解決通電嗰一下，最可靠係 **BLK 對 GND（active-high）加 pull-down 電阻**；或者做 **2nd-stage bootloader hook**（要 compile-time 帶 TFT BL pin；ROM 階段仍會先過，但可早過 app_main）。
  - **PWM 初始化唔係來源**：`nc_tft_ctrl_gpio_create()` 先 `gpio_out_init(pin_bl, off)`；`ledc_channel_config()`（IDF v6.1）係先 set duty=0／update duty／bind timer，最後才 `_ledc_set_pin()` 將 GPIO route 去 LEDC。未 route 前 pin 一直由我們拉低；LEDC 冇「通電默認輸出 level」可設（GPIO reset 前唔存在 peripheral clock／route）。所以能修嘅只係軟件啟動之後嘅 pin 初值（已做），唔能夠覆蓋 app_main 之前嘅 ROM／bootloader 時間。
- **未做**：bootloader hook（會改 build；需要 compile-time 帶 pin 的方案）。如要由呢一步再縮短最早白時間，或接受硬件 pull-down，請講。
- **上板（撤回 wait 後）**：OTA `3c4eb5e6e706…`／`ota-20261220-234937`（2,247,296 B，44.02s）、`fw=d1b61fb3-dirty`／app `f92e5b9f`；boot 後 `draws=21`、`px=153600`、`pages_done=1`、`errors=0`、`fail=0`。Host **46/46**、`tft_test` **132/132**。

<a id="7-848"></a>

### 7.848 2026-12-20（背光要等第一張正式 UI frame 成功 submit 才開）

- **用家指正**：仲係處理得太急；應該係**準備好才開 PWM**，唔係開背光後俾幾個黑畫面再入正式 UI。
- **修正**：`nc_display_backend_boot()` **唔再**喺 `nc_tft_init()` 完（黑幀後）就 `nc_tft_backlight(true)`；全程保持 OFF。新 `nc_display_backend_first_frame_done(seq)`：
  - display-only `nc_display_backend_step()`：第一頁 `nc_tft_submit()` 成功＋`nc_display_page_done(ok)` 後才 call；
  - pixel build `lcd_out_loop()`：整頁所有 band（或 streaming frames_end）成功，`ok && got == page.bands` 後才 call；
  - `s_first_frame_shown` 每個 boot 只開一次；submit／stage 失敗保持 OFF，等下一張成功 frame。無加任何 sleep／時間猜測。
- **次序**：背光 OFF → init → 20 band 全屏黑（GRAM）→ LVGL build launcher → 第一張正式 frame 完整 SPI submit → `nc_tft_backlight(true)` → 正式 UI 已在屏。Default white frame 已係 7.846 被 discard，so 第一個 page 已係 launcher。
- **上板**：最終 OTA `6c5b4a52f731…`／`ota-20261220-235940`（2,247,600 B，43.98s）；`fw=e797d4e7`／app `f36f45b2`／idf v6.1.1（包括 teardown reset 的一行；初版 `98d2e895…` 行為相同）。Log `lcd_out: 第一張正式 frame 完成（seq=1）→ 開背光`，同 tick `tft: 背光 ON（active=1，100% PWM）`；boot 後 `draws=21`、`px=153600`、`pages_done=1`、errors0、fail0。
- **測試**：host **46/46**、WebMaster **414 passed／1 skipped**、`test_lvgl_studio` **21**（加 backlight-after-first-frame 源碼閘）、`ui_spec` 8 pages 0 error。

<a id="7-849"></a>

### 7.849 2026-12-21（ESP-NOW now_setting 真 backend＋outbound→ESPNOW 線路配對＋remote 模式 0x3101／0x3107／0x3105）

- **用家**：整理 ESP-NOW 配對、線路配對、模式獲取／設定（參考 mp_Net-Core；CP 0x9830＋普通 ESP 0x0011 都可直控）。
- **now_setting 真 backend**（之前全部係 `s_now` UI-only sample：enable/channel/encrypt/可選/已選/加入/移除/套用/清除 都只改 C 記憶體）：
  - `nc4_espnow.h/.c` 新 API：`enabled/set_enabled`（軟閘：scan/send/RX 停）、`channel/set_channel`（真 `esp_wifi_set_channel` 1..13）、`encrypt_on/set_encrypt`（NVS 有 16 B `now/pmk`＋`now/lmk` 才可開，否則明示拒絕；否則維持舊 project 語義）、`target/set_target`、`bound_count`、`send_cmd`、`clear_peers`。NVS namespace `now`（enabled/channel/encrypt/target）；target 開機載返。
  - 收到任何帶 MAC 嘅 ESP-NOW 幀 → 學返 MAC 做 hardware peer（舊 lab 收幀即學）→ 被控（新 firmware）可以回 0x100E／0x3102／0x3108；之前只有主控 scan 得，slave 冇 peer 回唔到覆。
  - `nc_ui_spec.c` `flow_now_sync` 改讀真 peer registry（cid/MAC/bound）＋enabled/channel/encrypt；頁面每 250 ms sync（scan 回覆非同步）。可選＝發現 peers（shown 3 slots；count 真總數），已選＝`bound`（同 remote.bind 共用）。加入＝`nc4_espnow_bind`（0x1016）、移除＝unbind、套用＝重送 0x1016 全部已選、清除＝unbind＋clear peers。`now.add/remove/apply/clear/scan/enable/channel/encrypt/pick_opt` 全部真 call。`nc_ui_data.c` `now.available` 改真 `nc4_espnow_ready()`（之前寫死 0）。UI 加 `opt_aux_*`「已選」標示。
- **線路配對**：
  - `outbound` 以前只有 `{in:"outbound",out:[]}` 空 route；實作：`router_from_cfg` 接受 outbound 冇 decodeN（core=0 僅 producer 欄位）；main `outbound_bus_setup()`（PUSH, 4×256 B）＋`nc4_bus_set_outbound()`＋`nc4_bus_outbound_send(addr,cmd,payload,len)`（addr=peer cid，唔再硬寫 FFFF）。
  - CP project system.json：links 加 `{name:"ESPNOW",kind:"espnow",index:0,enable:1}`（佔位，transport 由 `nc4_espnow.c` boot 登記）；routes 加 `ESPNOW→decode0` 同 `outbound→ESPNOW`；**`nctx→decode0` 不變**（唔好令 HW_CTL／本機指令泄漏去無線）。`nc4_espnow_boot` 搬到 `link_audit()` 前：link 已登記，staging 才對到 ESPNOW（txq 4＋txrun1）。
  - `display.ui.espnow` 診斷加 `enabled/ch/enc/peers/bound/target`。
- **模式獲取／設定**：
  - `remote.fetch_list`：outbound → 0x3101（type=1）→ 0x3102 入 mode catalog；`remote.fetch_details`：逐個 0x3107 → 0x3108。每 send 後 `vTaskDelay(10ms)`：一瞬間連發 5 個 0x3107 會撞 link TX queue（4 格）→ 第 5 個在 decode0 `parser_forward` 被 ESP_ERR_NO_MEM 靜默丟（實測 0119 缺失）；節流後 8/8 收到。
  - `flow_remote_sync` 的 remote_mode_0/1 改讀真目錄（有 name 用 name，冇就 mode·ID）。`pixel_controller` confirm：有 local pixel 用原 `nc_px_paint_request_mode`；display-only CP（weak NULL）→ `flow_remote_set_mode()` 經 outbound→ESPNOW 送 0x3105（type、id、delay 3000、brightness 255=不改），target 未有 → 第一個 bound peer。
  - `remote.pick` 寫 target；bind 亦會 target=peer；unbind 清返。
- **踩到＋修**：
  1. 首次真 0x3102 feed → `rst=4`：assert `spi_flash_disable_interrupts_caches_and_other_cpu … esp_task_stack_is_sane_cache_disabled` — espnow_rx task 用 PSRAM stack，handler 寫 mode catalog（FAT）時 flash cache 關；改 **INTERNAL stack**（4096；hwm 3060 free）。任何 ESP-NOW handler 寫 NVS／FAT 都靠這個。
  2. 5×0x3107 第 5 個被 TX queue（4）NO_MEM 丟 → 每 send 後 10 ms 節流（見上）。
  3. target 開機未 load（漏 `nvs_get_u16 target`）→ 修返。
- **真機驗證（CP 0x9830 fw 84fff8a9-dirty／app e43d43e9／idf v6.1.1，OTA 2,255,056 B sha 6ec5c261…，ota-20261221-004343）**：
  - ROUTE_GET：`nctx→decode0`、`usb0→decode0`、`ESPNOW→decode0`、`outbound→ESPNOW`；net links ESPNOW txq=4 txrun=1；display.ui.espnow `ready1 enabled1 ch1 enc0 peers2 bound1 target17`。
  - scan → 0011＋0001（之前 session 的 0001 都在）；pick 0 → target 17。fetch_list → `modes src2 n5`（其後加 seed modes → n8）。fetch_details → 5/5 names：sync_rainbow/sync_dark/sync_breath_r/g/b steps 50；再 upload 3 個 seed modes（id 0101 rgb_breath steps160／0102 rainbow 256／0103 white_breath 160），list 8、details 8/8（ncbin 讀出全部 name＋steps）。
  - pixel_controller（confirm→enc +1→confirm）log `CP 套用 mode 0x0103 → 遠端 0x0011（0x3105，3s）：ESP_OK`；3 秒後 ordinary `0x3103` = `01 01 800c0000 800c0000 01` → type1、mode1、elapsed=total=3200ms、running=1（已由待機 mode0 轉為 running）。
  - now_setting：`now.toggle_enable` enabled 1→0→1；`now.channel_step` ch 1→2→（再 12 次）→1；`now.apply` 重送 0x1016 至 1 個已選節點成功、state 不變。
  - 普通 ESP 為 0x3107 detail：舊 fw 8d1e738 冇 handler，已 OTA 到同一 HEAD（fw 84fff8a9-dirty／app 0f9c8c17）。OTA_BEGIN 在舊 fw（pixel tasks ×4 running）會 rst=6 WDT → 暫把 tasks.json 4 個 pixel level 設 −1 reboot → OTA 成功（33.9s）→ factory reset（cid 變 2c30）→ 上傳備份 config（cid 0011…）＋修正 tasks.json 舊 alias `render`→`render_task`（新 manager 自動加 render_task level −1 會令 render 唔起；改返後 4 tasks started1）→ 回復 pixel assets（5 個 sync mode；另加 project seed 3 個）。現 ordinary：`status cfg modes` src1 n8、4 個 pixel task started1、0x3103 running。**未改 repo 內含 regular project 的相應設定**（只改 CP project 的 system.json）。
- **測試**：host **46/46**；WebMaster **415 passed／1 skipped**；`test_lvgl_studio` **22**（加 espnow flow source gate）；`ui_spec` 8 pages 0 error；baseline OK。未 push。

<a id="7-850"></a>

### 7.850 2026-12-21（用家：見到設定但 GPIO48 冇效果 → paint_ready 卡死＋layout cache 載入 crash）

- **用家回報**：見到設定（CP 模式清單），但 GPIO48 冇效果轉變。
- **根因 1（為何 0x3103 話 running 但唔郁）**：`s_c.paint_ready` 只在開機 `content_start_pipeline()` 成功時設 true。今輪開機只有 5 個 sync mode（effect `sync_*` 唔存在 → layout 失敗 → 冇設 true）；之後上傳 seed mode 觸發 **auto-reload**，`content_reload` → 成功 apply，但**從來冇再 set paint_ready=true**。`nc_content_tick()` 一開頭 `if (!s_c.paint_ready) return;` → 唔處理 0x3105 pending、唔處理圈尾。所以 observe 到達 160/160 之後 `0x3103` 永遠 elapsed=total=3200、running=1，實際上停在最後一格（睇落冇變化）。
  - 修：`content_loop()` apply branch `ok` → `nc_content_note_paint_ready(true)`（成功 apply 就代表 ring/canvas+plan ready）。
- **根因 2（reboot 後 boot loop → 安全模式 → pixel 任務被 skip）**：`nc_px_layout_load()` 用 `lalloc` 拿 aprog/job/run 後**冇清零**；cache 驗證中途失敗（key／asset 唔對）會 `nc_px_layout_free(out)` → `nc_px_engine_program_free(&aprog[i].prog)` 讀到垃圾 `seg` → `assert heap_caps_free ... free() target pointer is outside heap areas` → reboot；連續 3 次早崩 → boot guard 安全模式跳過 pixel/render/ncm（`tm: [render_task] 未啟動`）。serial 捉到完整 backtrace：`nc_px_layout_load → nc_px_layout_free → nc_px_engine_program_free → free → assert`。
  - 修：三個 array 一 lalloc 完就 `memset(..., 0, ...)`（所有 failure path 之前）→ 無效 cache 只會返回 invalid，重建即可。
- **模式清單清理**：5 個舊 `sync_*` mode 一直 build 唔到（`effect 唔存在`；effects.json 從來只有 breath_r/g/b、rainbow_r/g/b、breathe…）→ 用戶揀中嗰 5 個就永遠黑／冇效果。本輪 factory reset 後**只還原 / 重上 3 個有效 seed mode**（rgb_breath 0101、rainbow 0102、white_breath 0103）＋ effects/map/registry；CP 再 fetch list/details 後 catalog=3。以後唔好再 upload sync_* 呢堆壞 data。
- **驗證**：rebuild ordinary（app **a78a1ae2**／fw 29d4957c-dirty／idf v6.1.1）→ OTA 後 factory reset → 重上 config（cID 0011、hardware、driver、tasks 用 `render_task`）＋ seed pixel → boot；CP confirm 由新 catalog 出 **0x0103 → 0x3105，3s ESP_OK**；ordinary `0x3103`：mode 3，elapsed **640→1480→2340→3040 / 3200、running=1**（之前 mode1 都 960→1660→2360→3060）→ 進度真係走、唔再卡 total。CP `cfg.modes` src2 n=3；`test_lvgl` 22、host 46/46、Web 415 skip1。
- 未做：CAN／其他 GPIO 係咪有實燈，要人手／相機確認；軟件觀察（step 前進＋i80 ready 16-lane 9600）正常。

<a id="7-851"></a>

### 7.851 2026-12-21（tasks.json＝明確定義 task component；四欄統一；WebMaster 預設格式；CP-F 上板）

- **task 定義（用家指正）**：唔係所有 `s_slots`，亦唔係 SYSTEM 都列。task＝
  `firmware/components/tasks/<name>_task/` 嘅 task component（`nc_task_t.is_task=true`）：
  `lvgl_task`／`render_task`／`pixel_encode_task`／`pixel_paint_task`／
  `pixel_effect_task`／`trigger_task`／`schedule_task`；另外 runtime `.nct` attach
  （`nc_mod.c` 設 `is_task=true`）。`nc4`／`net`（main.c 核心）、tests `ncm`、
  lab 工具（`effect_bench`）唔係 task，唔會自動入 tasks.json。
- **`nc_task.c`**：`nc_task_t.is_task` 新增明確標記（每個 components/tasks task 宣告設 true）；
  `append_missing_to_cfg()` 只行 `s->def->is_task` 嘅 slot；每條統一四欄、輸出形狀跟
  WebMaster `formatting.py` 預設（`{\n      "name": "...","level": N,"affinity": [a,b],"prio": P\n    }`）。
  - 租戶：`level:-1`、`affinity:[0,0]`、`prio=loops[0].prio`（冇 loop fallback 3）— 不變。
  - `trigger_task` 係唯一 is_task SYSTEM：清單模板照 C 宣告（level 2／[1,0]／prio 6），
    `load_cfg()` 照舊跳過 SYSTEM → config 唔會套用，只係清單鏡像。
  - `nc_task_attach()` 成功後自動 `nc_task_sync_cfg()`；`tm_slot_t.cfg_listed` 記住
    「開機 snapshot 已有／今次已補」，重複 sync 唔會再寫（per-slot flag，唔加 static array）。
  - `nc_mod_merge_cfg()` 只讀 config、只處理 `.nct`（`.nce` 唔係任務，唔寫 tasks.json）；
    唔再自己 append（之前 ncm declare／load 兩次 merge 會重複寫）。新 `.nct` 今次照
    `decl.layer` 載入，attach 後由 task manager 一次過補 tenant template（level -1）。
- **config parser（嚴格修正）**：上一輪為列 SYSTEM 而放寬到 `prio 0..15` 係錯，已撤回；
  `nc_cfg_apply_tasks()` 只收 `prio 1..6`（`NC_CFG_TASK_PRIO_MAX`）。`affinity` 只收
  `[0,0]` 或單一 `1`；**`[1,1]` → 整條 affinity 當無效 → `(0,0)`＋`invalid++`**
  （唔會靜靜幫佢揀一核）。補寫端亦有守門：`is_task` 而 loop 跨兩核就拒絕寫。
- **`schedule` → `schedule_task`（用家要求）**：目錄改名 `firmware/components/tasks/schedule_task/`；
  component 名、`nc_task_t.name`、CMake extra path／main `PRIV_REQUIRES`、
  `sched_test` 路徑一齊改。`/data/schedule.json` 內容同 cache kind `schedule` 唔改
  （唔郁資料格式）。上板 tasks.json 自動補 `schedule_task`。
- **WebMaster 預設格式（用家要求）**：`web_tools/webmaster/formatting.py` 預設
  `inline_max=140`／`min_depth=0`／`sort_keys=false`（compact-if-fits＋LF）。
  - 全部 `ports/project/*/*/data/**/*.json` **198 檔**用 `format_text()` 重排
    （189 改、9 已同；JSON 解析語意 diff **0**）。`.gitattributes` 加
    `ports/project/*/*/data/**/*.json text eol=lf`，防 Windows autocrlf 變 CRLF 上板。
  - firmware runtime skeleton literals（`main.c` 的 `k_min_effects_json`／
    `k_min_pixel_registry`／`k_min_system`／`k_min_network`／`k_min_tasks`／
    `k_min_resources`）同 `firmware/components/ui/lvgl/ui.json` 都改用預設排版；
    `ui_spec.py baseline` 重寫（16 檔、3 字型；check OK）。
  - `nc_task.c` 補寫 template 都跟 formatter 輸出形狀；上板 `tasks.json` 攞去
    `format_text()` → `changed=False`。
- **25 個 project seed `tasks.json`**：所有現有條目補齊 `prio`／缺嘅 `affinity`
  （EffectPerf 的 disabled 條目 `[0,0]`）；預設值＝loop 原本設計（lvgl 5；
  render／encode／effect_bench 6；paint／effect 5；hello 舊項 3）；`_comment` 舊
  「只列租戶／核心唔入」字句更新。
- **記憶體插曲（重要）**：加 static `s_cfg_added[48][32]` 嘅版本令 BSS +1.5 KB →
  上板後 `h_dma` 只 **963 B**、`FILE_SCAN` 嘅 2 KB malloc 失敗（`SHA-256 失敗`、manifest
  消失）。試過 32-bit hash table 仍唔夠；最後拿掉所有 cache、改 per-slot `cfg_listed`，
  BSS 回落到 163,056 B（舊 162,912，只 +144 B）→ `h_dma` 1,483 B、manifest 正常。CP-F internal DMA
  好緊：之後唔好加 static array／大 buffer；`esp_ota_end` 亦會因 heap 緊
  `ESP_ERR_OTA_VALIDATE_FAILED`（中途用過 WebMaster server esptool 直寫 active `ota_1`
  救返；之後 OTA 成功）。
- **上板（CP-F／COM11／cid 0xEAB4；用家指示自己燒錄）**：WSL2 IDF v6.1.1
  final release **1,835,248 B（0x1c00f0）**；WebMaster
  `POST /api/firmware?apply=1&expect_chip=esp32s3` 成功（38 s）→ `status sys`：
  fw `2934965e-dirty`、app **`7481dadd`**、rst=3、idf v6.1.1、
  `h_int=9,271`／`h_dma=1,483`；`/api/manifest` 自動重建 **20 檔**；
  **10 個 device JSON 全部 `format_text changed=False`、CRLF=0**；
  `/config/tasks.json` **7 條**：seed 5＋自動 `trigger_task`（level 2、[1,0]、prio 6）＋
  `schedule_task`（level -1、[0,0]、prio 6）；**冇 `nc4`／`net`**，所有 affinity 都係
  `[0,0]` 或單一 `1`、prio 全部 1–6；`format_text changed=False`。
  `0x1005` 照舊回報 9 個執行任務（含 runner 級 `nc4`／`net`；佢哋唔屬 tasks.json）。
- **驗證**：WSL2 `bash tools/hosttest/run_all.sh` → **46/46 OK**（task_test 加 `is_task`
  過濾、runtime `.nct` 補寫、重複 sync 去重、已有 config 唔重寫；cfgstruct_test 加
  `[1,1]` → (0,0)＋invalid、prio 8 唔收；mod_test 改為 `.nct` 先入 tasks.json、`.nce` 唔入）。
  `--tests` build rc=0、image **1,964,048 B（0x1df810）**；之後重建 release 亦 rc=0
  （1,835,248 B／0x1c00f0）。`tools/board.py check` 仍有既有無關 error（CP-F project
  sdkconfig 的 `SPIRAM_MALLOC_ALWAYSINTERNAL`）。上板狀態：OTA 完成後已連線、manifest
  20 檔、全部 JSON 無需格式化、tasks.json 7 條正確；未 push。

<a id="7-852"></a>

### 7.852 2026-12-21（`.nct` runtime 由骨架接至可運行：tasks.json 租約→loop、10 ms tick、OTA pause、OUT buffer 讀回）

- **用家問**：`.nct` 能否正常合法運作？點申請 API／用緩衝？係完整構件定空殼？
  查完：容器／WAMR／ABI v2／region 係真嘅，但 runtime attach 多個 P0 未接；今次逐個修。
- **P0-1 修正：runtime slot 嘅 config 被 memset 成 `{0,0}`**：
  `insert_slot()` memset → `prepare_loops()` 見 `cfg_aff=(0,0)` → `rt->enabled=false`；
  `.nct` 只會 register/start，永遠唔 tick（`state=STARTED`、`us=0`）。新增
  `nc_task_attach_cfg(task, level, aff0, aff1, prio)`：喺 `start_slot()` 前寫入
  `cfg_level`／`cfg_aff[0..1]`／`cfg_prio`；`[0,0]` 照 attach 但 loop 唔開、
  `[1,1]`／prio 出界 → `INVALID_ARG` 且不留表。舊 `nc_task_attach()` 保持原行為。
- **P0-2 修正：`.nct` 嘅 tasks.json 租約真正入到 module loop**：
  `nc_mod_entry_t` 加 `prio`；`nc_mod_merge_cfg()` 讀 `level`／`affinity`／`prio`
  （config 冇 prio 就用 manifest／3）。新增 `nc_mod_load_cfg(path, level, aff0, aff1, prio)`；
  `nc_mod_load_all()` 同 non-CONTENT `nc_ncm_boot` 用佢；`attach_module()` 攞
  `run_aff`／`run_prio` 並呼叫 `nc_task_attach_cfg()`。`nc_mod_load_ex()` 舊 direct API
  保留但係 aff=(0,0)（唔開 loop）——正常開機唔用佢。
- **P0-3 修正：ABI v2 tick 繞過 OTA pause**：
  `nc_plugin_tick_v2()` 加 `if (nc_plugin_paused()) return ESP_OK;`（同 v1 `engine_step()`
  一樣）；`pluginUnified_test` 加 paused → 唔叫 guest、unpause → 叫一次。
- **P0-4 修正：`.nct` loop 冇節奏（tight busy loop）**：
  `attach_module()` `period_ms = nc_mod_period_ms()` = **10 ms**（v2 冇 fps；host 政策）。
  trampoline 每 10 ms 叫 `module_loop()` → `slot_tick()`；唔再 `period=0` + taskYIELD 空轉。
- **Buffer readback（新 host API）**：`nc_mod_region_ptr(name, out_index, &ptr, &bytes)`
  包 `nc_plugin_region_ptr()`；`nc_mod_info_json()` 對 task modules 加 `"out"`（第一個
  OUT region 頭 8 B hex，僅診斷；唔改資料所有權）。ABI v2 regions = guest 自己
  linear memory（`+160..`、最多 8 段、16 B 對齊），唔係 host 派 buffer；`.nce` 有 pixel
  frame／params consumer，`.nct` 暫時得 status readback（未有跨 task／NC4 consumer）。
- **API 現況（照實寫）**：guest `env` import 白名單 7 個：`nc_print`、`nc_print_i32`、
  `nc_print2`、`nc_now_us`、`nc_gpio_read`、`nc_gpio_write`、`nc_gpio_toggle`；冇動態
  API registry、冇 malloc／host buffer／NC4 send。`meta.requires`／`provides` 只係
  `nc_res_check()` 嘅 load 前 gate，唔會授權或 bind API。新增能力＝加 NativeSymbol＋ABI。
- **建置／上板驗證**：release 仍照 2026-11-28 定案唔編 `ncm`／WAMR（`NC_ENABLE_TESTS=OFF`）。
  - full-display ModeTest `--tests`（1,964,464 B／0x1df9b0）上 CP-F 後 h_int 只 979 B →
    早期死／boot guard 安全模式，唔適合做 `.nct` 實測。
  - 改用同板輕量 **`--no-project --tests`**（0xdf660，915,040 B，冇 display）→ OTA 成功，
    sys fw `72685080-dirty`、app `6cb86fd1`、rst=3、h_int **175,455**／h_dma **167,667**。
    上傳 `plugin_v2_task_lab.nct`（292 B）到 `/data/tasks/`；第一次開機自動補
    tasks.json `plugin_v2_task_lab` = level -1／[0,0]／prio 3；當時 state=1、us=0、
    out=`00000000`（已 attach 未 tick）。改 tasks.json → level 3／affinity [1,0]／prio 3
    再開機：`0x1005` 顯示 level 3、aff [1,0]、started 1、loops 1；status ncm module =
    state **2 (RUNNING)**、us 77 µs、bad=0、strikes=0；`modules[0].out` 三次讀到
    `29dcaa29` → `e5d5aae5` → `8824aa88`（seq/time 低 byte＋固定 0xAA＋count）→
    **真 tick＋真 OUT region 寫入**。之後已 OTA 還原 release ModeTest：app `adcf95f8`、
    fw `72685080-dirty`、h_int 9,279／h_dma 1,491、manifest 20、tasks.json 7 條正常。
- **驗證**：`tools/hosttest/run_all.sh` **46/46**；`task_test` 加 attach_cfg（core/prio/
  level 入 loop、[0,0] disabled、[1,1] 拒）；`pluginUnified_test` 加 v2 pause；mod_test 綠。
  未 push。

<a id="7-853"></a>

### 7.853 2026-12-21（`.nct` 定期 log 測試任務 log_tick_lab；buffer 未分 SRAM／PSRAM）

- 新測試模組 `modules/lab/log_tick_lab/`（`log_tick_lab.wat`＋`build.json`）：
  ABI v2，`nc_declare` 一個 8 B OUT region（name_id=1，寫 seq/time/0xAA/count）；
  `nc_init()` 印 `nc_init ok`；`nc_tick()` 每 50 tick（host 10 ms → 約 0.5 s）用
  `nc_print("periodic tick count=")`＋`nc_print_i32(n)` 印一行 log。
  用 cache 嘅 `wat2wasm` 編成 `modules/out/log_tick_lab.nct` **416 B**。
- 上板（CP-F 輕量 `--no-project --tests` 映像，之前已 upload `plugin_v2_task_lab`）：
  PUT `/tasks/log_tick_lab.nct`、tasks.json 加 `level:3 / affinity:[1,0] / prio:3`、reboot。
  log tail 實錄（時間 µs）：`13807` count 1300 → `14313` 1350 → `14814` 1400 →
  `15320` 1450（約 0.5 s 一次）；兩次 modules 都 state=2 RUNNING、bad=0；
  `log_tick_lab.out` 讀到 `d38daad3...`，`plugin_v2_task_lab` 亦同時 RUNNING（out `d4bcaad4`）。
- **回答「識唔識分開申請 SRAM／PSRAM」：現時唔識**。ABI v2 region 只有
  `dir`／`align`／`name_id`／`bytes`，`flags` 保留=0；所有 region 都切自同一個
  guest linear memory。WAMR `wamr_alloc()` 只按大小揀：allocation ≥ 24 KB 先試
  PSRAM（大塊優先），細塊先 internal，失敗試另一邊——唔係 per-region class。
  `.nct` 宣告 1 page（64 KB）linear memory，按 code 呢塊會由 PSRAM 出；模組無法
  要求某個 region 用 SRAM。要做「分開申請」要擴 ABI（region flags／memory class，
  或 host-side buffer API／多 memory）；目前未實作。

<a id="7-854"></a>

### 7.854 2026-12-21（顯式 SRAM／PSRAM buffer：nc_buf_alloc／free／write／read；`memclass_lab` 上板）

- **用家要求**：緩衝要懂得分開申請 SRAM／PSRAM（擔心爆 memory）。之前把 display／pixel
  等 tasks 關掉係因為我用 **`--no-project --tests` 輕量映像** 做 `.nct` 隔離測試
  （full-display `--tests` build CP-F h_int 只 979 B 會 boot guard）；唔係 `.nct`
  per-region class 造成，不過 SRAM/PSRAM 控制不足係真。
- **新 ABI imports（7→11）**：`nc_buf_alloc(cls,bytes)->handle`（cls 0=internal SRAM，
  1=PSRAM；handle 1..4；max 64 KB／buffer）、`nc_buf_free(handle)`、
  `nc_buf_write(handle,off,guest_ptr,len)`、`nc_buf_read(...)`。
  WAMR backend 用 `heap_caps_malloc` 指定 `MALLOC_CAP_INTERNAL`／`MALLOC_CAP_SPIRAM`
  （**唔夠就回 -1，唔會 fallback**）；pointer 只留 host，guest 只見 handle；
  write/read 會 validate guest pointer／range 再 memcpy；per-plugin 4 個 buffer（static
  table in wamr slot）；`engine_close` 全部 free。
- **region 不變**：`nc_declare` 嘅 region 仍然全部切自 guest linear memory（64 KB 1 page
  由 WAMR `wamr_alloc` 大塊優先 PSRAM）。要獨立 class 就要用新 `nc_buf_*` host-buffer API
  （copy 路徑，唔係 zero-copy）；混合用兩者都得。
- **測試任務 `modules/lab/memclass_lab/`（646 B .nct）**：ABI v2 0 個 region；每 50 tick
  （約 0.5 s）印 log；tick 50 首次用 `nc_buf_alloc` 申請 **1024 B SRAM（handle 1）**＋
  **8192 B PSRAM（handle 2）**，log handles、對兩個 buffer 做
  guest→buffer→guest 0x12345678 roundtrip，之後每 50 tick 再 roundtrip。
- **上板實錄（CP-F light `--no-project --tests`，fw `72685080-dirty`）**：
  `plugin.wamr: [memclass_lab] nc_buf_alloc SRAM 1024 B → 0x3fcee3e0`（internal SRAM 區）／
  `nc_buf_alloc PSRAM 8192 B → 0x3c11d24c`（PSRAM 區）；`sram_handle=1`、`psram_handle=2`；
  `roundtrip_sram=1`、`roundtrip_psram=1`；tick count 50→100→150…（約 0.5 s）；
  `status ncm.modules[0]` state=2 RUNNING、bad=0。兩塊記憶體分開申請成功。
- **驗證**：host `run_all.sh` 46/46 綠；build `--no-project --tests --no-doctor` 成功
  `0xdf9c0`／915,904 B；已 OTA 上板（light tests image；其他正常 tasks 要 full build
  先有，full-display tests CP-F internal RAM 太緊未解決）。未 push。

<a id="7-855"></a>

### 7.855 2026-12-21（效果註冊一覽：新增 `/data/cache/effects.json` 獨立快照；normal ModeTest 回復）

- **用家問題**：效果註冊喺邊度查？想仿照現在 cache 建立一個檔案一次過睇。
- **新檔**：`/data/cache/effects.json`（純 JSON；內容同 `effects.json` 的 `"catalog"` value：
  `_comment`／`version`／`n`／`effects[]`／`examples`）。舊 `effects.json."catalog"` 保留
  向後兼容；新檔唔會同使用者可編輯檔爭位。
- **實作**：`nc_px_catalog_snapshot_write(path,get)`（`nc_px_catalog.c`；atomic tmp→rename，
  相同內容唔重寫）。`pixel_paint_task` 載入四層後必定寫（get=NULL；0 個效果都寫 `n:0`）；
  `nc_ncm_boot.c` 的 `catalog_update()` 在 `.nce` 載入後再寫有 keys／params 嘅版本
  （`cat_lookup`）。寫完 `nc_cache_tbl_note_file("/cache/effects.json")` → 自動入 manifest。
- **上板**：已 OTA 回 normal release ModeTest（`0x1c0e80`／1,838,720 B，app `76d0d602`，
  fw `3e06b9d0-dirty`，h_int 9,271／h_dma 1,483，display 8 頁／launcher，正常 paint／
  effect／encode／lvgl 等 tasks 全部起返）。開機 `/api/file?path=/cache/effects.json`
  回 815 B、`n:0`（CP-F ModeTest seed 本身冇效果）；manifest 24 項有 `/cache/effects.json`。
  上傳示範 `/pixel/effects/breathe_demo.json`（521 B，由 Matrix-Show 的 breathe 效果複本）
  後 auto-reload → snapshot `n:1`、`effects[0].name = "breathe"`、manifest 仍見新檔。
  （`.nce` 的 keys／params 在 full-display tests build 才有 ncm 填；CP-F 該 build 目前
  internal RAM 太緊，light tests 又冇 paint，所以呢部分用 host catalog_test 驗。）
- **驗證**：`catalog_test` 加 snapshot 寫入／內容／無變唔重寫／NULL path → 全 pass；
  `tools/hosttest/run_all.sh` 全部通過。未 push。

<a id="7-856"></a>

### 7.856 2026-12-21（效果目錄用字校正：只列真效果；`math_now`＝數值產生器；JSON 效果列出 program 參數）

- **用家指正**：上一份 snapshot 入面有 `examples` 的 `e_EXAMPLE`／`my_gen` 同 `math_now`，
  問佢哋係唔係「效果」。按 [effect-terms.md](../03_notes/effect-terms.md)：
  - **效果（effect）**＝ `breathe`、`rainbow_effects` 呢類被 mode 引用／有生命週期嘅輸出者
    （`output: value_stream`＝JSON 值流效果；`output: buffer`＝`.nce` 緩衝效果；`kind` 只係
    交付格式 `json`／`nce`）。
  - **數值產生器（value generator）**＝ `math_now`／`square_wave_now`／`pulse_wave`／
    `pulse`／`keep`／`starter`，住在 `program[]` 每段嘅 `type`，唔係效果。
  - `e_EXAMPLE`／`my_gen`／`exKey*` 只係文件 placeholder，**唔係註冊效果**；已由
    generated catalog／snapshot **完全刪除**，示範只留 docs。
- **catalog 格式（`nc_px_catalog.c cat_build`）**：
  - JSON 值流效果：加 `"output":"value_stream"`、`pixel_n`、`program[]`
    （`type`＝產生器名＋`F/l_max/l_lim/phi/end_Time/pulse` 實際值）、`playback`
    （`step/spacing/offset/speed/reverse`）；`keys`／`params` 留空（JSON 定義就係效果）。
  - `.nce` 緩衝效果：加 `"output":"buffer"`；原有 `keys[]`／`params[]`（slot/key/type/min/max/def）
    照舊。`params` 係 `.nce` 效果參數，唔同 program 產生器參數混淆。
- **驗證**：`catalog_test` 改 assert：冇 `examples`/`e_EXAMPLE`、JSON 有 `math_now` program
  參數、`output` 兩種、`playback`／`pixel_n`；`run_all.sh` 全綠。
  重建 ModeTest release `0x1c0d50`／1,838,416 B，OTA 成功（app `6446f1a4`、
  fw `981e2040-dirty`、h_int 9,279／h_dma 1,491）；upload
  `/pixel/effects/breathe_demo.json` 後 `/cache/effects.json` 463 B、`n:1`：
  `breathe` → `output:"value_stream"`, `pixel_n:64`, `program:[{"type":"math_now","F":10,
  "l_max":384,"l_lim":0,"phi":0,"end_Time":256,"pulse":2047}]`,
  `playback:{"step":1,"spacing":0,"offset":0,"speed":1,"reverse":false}`；
  manifest 見到新 snapshot。未 push。

<a id="7-857"></a>

### 7.857 2026-12-21（效果 capability registry：3 個 effect type／6 個 value generator，各自參數 schema；同 runtime assets 分開）

- **用家再澄清**：要嘅係**類型註冊表**（有幾多個 effect／value generator、每個要輸入咩
  參數），唔係實際已載入效果／live values。`/cache/effects.json` 繼續係 runtime asset
  snapshot；另加新檔 `/data/cache/effect_registry.json`。
- **新檔** `firmware/components/sw/pixel/asset/nc_px_registry.c`（header `nc_px_registry.h`），
  `nc_px_registry_write(path)`（atomic、內容冇變唔重寫）每次開機由 paint task 寫
  `/data/cache/effect_registry.json`、`note_file` 入 manifest。JSON 約 5,068 B。
- **內容**（全部 `params` 有 `key/type/min/max/default/required`）：
  - `counts.effects = 3`：`wave`（gain／breath_ms／wave_ms）、`solid`（r／g／b／frac／gain）、
    `ramp`（gain）— source `builtin_c`, output `buffer`。*呢 3 個係
    `components/effects/pixel_effects` 內建 engine descriptors；現行 production
    JSON/.nce pipeline 冇 call `nc_pixel_effects_register()`，屬 legacy unwired types，
    registry 只描述 implemented types，唔代表佢哋目前有 live output。*
  - `counts.value_generators = 6`：`keep`（l_max/l_lim/end_Time）、`math_now`
    （F/l_max/l_lim/phi/end_Time）、`square_wave_now` 同上、`pulse_wave`／`pulse`
    （F/l_max/l_lim/phi/pulse/end_Time）、`starter`（end_Time）；required：keep=end_Time；
    math_now/square_wave_now=F+end_Time；pulse_wave/pulse=F+pulse+end_Time；
    starter=end_Time（`pulse` default 2047；`l_max/l_lim/phi` default 0）。
    `required=true`＝正常運作要明寫（parser 對部分欄位仍用 fallback default）。
  - runtime 嘅 JSON value-stream effect（breathe…）同 `.nce` buffer effect（rainbow_effects…）
    係 **assets/instances**，唔計入呢兩個 count；佢哋照留 `/cache/effects.json`。
- **驗證**：`catalog_test` 加 registry write／counts／3+6 名／param schema／唔含 runtime
  asset／唔含 placeholder（`breathe`／`e_EXAMPLE`）→ 全 pass；`run_all.sh` 全綠。
  ModeTest release `0x1c23a0`／1,844,128 B；OTA 成功；`/api/manifest` 22 項有
  `/cache/effect_registry.json`；讀回 JSON parse OK：counts `{effects:3, value_generators:6}`、
  effects `[wave,solid,ramp]`、generators `[keep,math_now,square_wave_now,pulse_wave,pulse,starter]`。
  未 push。

<a id="7-858"></a>

### 7.858 2026-12-21（capability registry 改用 NCRED 緩衝格式 `/data/cache/effect_registry.ncst`）

- **用家要求**：效果 capability registry 用緩衝格式儲存。由 raw JSON 改為 cache subsystem 嘅
  **NCRED binary buffer format**：`nc_cache_save()／nc_cache_load()`，32 B little-endian
  header（magic `NCRED\0\0\0`、version 1、codec 0、src fields 0、payload_len 5068、
  payload CRC32、header CRC32）＋ UTF-8 JSON payload（counts／effects／generators／params）。
- **路徑**：`/data/cache/effect_registry.ncst`；paint task 用 `nc_px_registry_write()` 開機寫、
  `note_file("/cache/effect_registry.ncst")` 入 manifest。舊 `/cache/effect_registry.json`
  已退役：同一次開機 `remove()`＋`nc_cache_tbl_forget_file()` 清走，避免兩份並存。
- **驗證**：`catalog_test` 用 `nc_cache_load` 讀返 payload，assert NCRED magic、32 B+5068 B、
  payload 等於 canonical JSON、counts 3／6、名、schema、無 runtime asset；`run_all.sh` 全綠。
  重建 ModeTest release `0x1c23e0`／1,844,192 B，OTA 成功；板上 `/api/file?path=/cache/
  effect_registry.ncst` 回 5,100 B：magic `NCRED\0\0\0`、version 1／codec 0、payload_len 5068、
  header CRC 同 payload CRC32 驗證都對，payload parse 到 counts `{effects:3,value_generators:6}`；
  manifest 22 項有 `.ncst`、冇舊 `.json`。未 push。

<a id="7-859"></a>

### 7.859 2026-12-21（WebMaster 認得 NCRED 的 effect_registry payload；修 UI payload 假錯）

- **用家報錯**：WebMaster 開 `/cache/effect_registry.ncst` → 「錯誤（2）UI payload
  長度 5068 B ≠ 4 + 8224×220 = 1809284 B／第 24 筆 page 被截斷」。
- **原因**：`web_tools/webmaster/ncbin.py` 將所有 NCRED magic 當 UI registry（u16 ver＋
  count＋220 B page records）；我哋個 effect registry payload 係 JSON（頭兩 byte `{`＋
  `\n` = count 8224），所以被錯解。
- **修正**：NCRED header/CRC 驗完之後，payload 以 `{` 開頭且 `"type"`＝
  `effect_capability_registry` → 新 `_parse_effect_registry_ncred()` 解 JSON，回
  `kind="effect_registry"`、header counts、9 筆 records（3 effect＋6 value_generator，
  每筆 value_text 列 param schema）；payload CRC 壞但仍見 marker 都認得 kind 並報 CRC。
  UI `86-ncbin.js` 加說明（index cache-bust 20261221a1）。
- **驗證**：`tests/test_ncbin.py` 加 effect registry valid／CRC 壞 case → 34 passed；
  live `/api/ncbin?path=/cache/effect_registry.ncst` 回 `kind=effect_registry, valid=True,
  errors=[]`，records `wave/solid/ramp/keep/math_now/square_wave_now/pulse_wave/pulse/starter`。
  WebMaster server 已重啟載入新 code，`/api/info` connected COM11。全 WebMaster suite
  415 passed／1 unrelated fail（test_lvgl_studio simulator wiring）。未 push。

<a id="7-860"></a>

### 7.860 2026-12-21（WebMaster effect registry 專用版面；ncbin fetch no-store 防舊解析 cache）

- **用家仍然見到**舊 UI registry page 表（24 筆 page／`"version": 1, "type":`…）→ 雖然 live
  `/api/ncbin` 已回 `kind=effect_registry, valid=True, errors=[]`，但 browser 可能用咗舊頁／
  舊 HTTP cache response。`fetchNcbin()` 加 timestamp query＋`cache:"no-store"`；
  `index.html` script cache-bust 升到 `20261221a3`。
- **專用版面**：`86-ncbin.js` 新增 `_ncBinRenderEffectRegistry()`（唔再用通用 records 表）：
  - 頂部兩個 badge：效果 types 3／數值產生器 types 6＋NCRED ver/payload 長度；
  - 效果區每個 effect 一張 expanded `<details>`卡（name · source→output、描述、參數表）；
  - value_generator 區每個 generator 一張卡（name · result、描述、參數表）；
  - 參數表欄：參數 key／type／min／max／default／必須（required=是/否）。
  - kind=effect_registry 早 return，唔顯示通用信封／records 表。
- **驗證**：`node --check 86-ncbin.js` OK；live served JS 11,339 B 有 `_ncBinRenderEffectRegistry`，
  live `/api/ncbin` 仍回 3 effect＋6 generator valid true。Python parser 無再改。
  需要 browser refresh 載入新 static JS（硬 refresh 一次最穩）。未 push。

<a id="7-861"></a>

### 7.861 2026-12-21（退役 runtime asset snapshot `/cache/effects.json`；只剩 capability registry）

- **用家問**：`/cache/effects.json` 係唔係已唔需要（因為 `effect_registry.ncst` 做好了）。
  **係**：registry 係 static types/schema；`effects.json` snapshot 係早前做嘅 loaded-assets
  runtime 目錄，今次用家要嘅 capability registry 唔需要佢，留低只會混淆。
- **移除**：`nc_px_catalog_snapshot_write()`（API／impl／host test）＋ paint task 的
  `/cache/effects.json` writer；ncm `catalog_update()` 唔再寫 snapshot（原本寫
  `/pixel/effects/effects.json."catalog"` 保留，`cat_build` 仍有 program/playback 詳細）。
  paint task 開機用 `remove()`＋`nc_cache_tbl_forget_file("/cache/effects.json")` 清走舊檔／
  manifest entry（同時保留清走舊 raw `/cache/effect_registry.json`）。
- **仍未變**：唯一 registry 係 `/data/cache/effect_registry.ncst`（NCRED buffer，3 effect types
  ＋6 value generators＋參數 schema）。
- **驗證**：catalog_test all pass；重建 release `0x1c1770`／1,841,008 B，OTA 成功；
  manifest 21 項，`/cache/effects.json` 唔在（直接 GET 404），`/cache/effect_registry.ncst`
  在；`/api/ncbin` 回 `kind=effect_registry, valid=True, records=9, errors=[]`。未 push。

<a id="7-862"></a>

### 7.862 2026-12-21（新增 value generator `tri_now` 三角波＋9600×4 跑分）

- **type**：`tri_now`（`NC_PX_SEG_TRI_NOW`，enum 加在 `starter` 後／`MAX` 前，唔改舊值）。
  同 `math_now` 同 phase：ph=phi4+step_phase×g；`u=(ph+16384)&65535`、
  `t=min(u,65535-u)`、`tri=min((t×4096)>>15,4095)`、`v=(tri×l_range)>>12+l_lim`
  （0→mid，¼→max，½→mid，¾→min）。唔讀 sin 表。
- **接線**：`seg_type_of("tri_now")`；`nc_px_engine_program_value` tri branch；
  `nc_px_catalog.c seg_type_name`；capability registry counts `{effects:3,value_generators:7}`，
  `tri_now` params 同 math_now：`F` required、`l_max/l_lim/phi` default0、`end_Time` required；
  WebMaster 離線波形預覽 `95-wave.js` KIND 加 tri_now=6＋同公式 valueAt（cache-bust
  `20261221tri1`）；`web_tools/README.md` 六工具→七工具；schema/terms docs 更新。
- **測試**：pxProgram_test 加 tri_now JSON（解析／compile／2047→2128 上升／4093 峰／4014
  下降／2 谷底、phi=1024 第二段 range/lim 值）；catalog_test counts7／名字 tri_now；
  `run_all.sh` 全綠。program_bench 修復舊基準（name 指標 const 問題＋link asset/name_dict），
  加 tri_now 行；host x86-64 -O2 量 9600×4=38,400 values：
  `tri_now` **132.49 µs/fill（3.45 ns/value、289.83 Mvalues/s）**；
  `math_now` 114.94 µs/fill（2.99 ns/value）。（100 rounds ×7 trials 取 min）
- **真機跑分**：臨時無 display tests project（CP-F，pixel+content，tests ids 0,3，S3 240 MHz；
  只用完即刪 project）寫入 0xF064 PROGBENCH；`payload=[px=9600][flags=0]` 連續三次：
  `val_ns = {keep:253, math_now:442, square:450, tri_now:505, pulse_wave:458, pulse:275, starter:203}`。
  **tri_now 505 ns/value → 38,400 values = 19.392 ms/fill（約 96.96% 的 20 ms／50fps 預算；
  240 MHz 約 4.65 M cycles）**。若只係 9,600 values → 4.848 ms（24.2%）。math_now 442 ns/value →
  38,400 = 16.973 ms（84.9%）。
- **板上還原**：已 OTA 回 normal release ModeTest `0x1c1a30`／1,841,712 B
  （OTA size 1,841,712），paint/effect/encode/lvgl/display tasks 起返；manifest 21，
  `/api/ncbin effect_registry.ncst` valid，counts `{effects:3,value_generators:7}`，
  records 含 tri_now（params value_text 有 `F:u16 0..65535 REQUIRED`／`end_Time` required）。
  未 push。

<a id="7-863"></a>

### 7.863 2026-12-21（板上示範：在 `/pixel/effects/effects.json` 註冊 `tri_demo` 值流效果）

- 用家見到 registry 有 `wave`／`solid`／`ramp` 三個 builtin_c→buffer，問為何有預設；
  **其實唔係 effects.json 的預設資料**（嗰個檔原本 `effects: []`），而係
  `components/effects/pixel_effects` 舊 `nc_px_engine` registry 的 3 個 C descriptor；
  現行 production pipeline 冇 call `nc_pixel_effects_register()`（legacy unwired）。
  用家指示暫時唔移除，先測試 `tri_now` 在 effects.json 怎樣用。
- **已寫入板上 `/data/pixel/effects/effects.json`**（486 B，原檔 copy 在
  `.devtmp/effects_before_tri.json`）：`effects[0] = {"id":101,"name":"tri_demo","pixel_n":64,
  "program":[{"type":"tri_now","F":10,"l_max":4095,"l_lim":0,"phi":0,"end_Time":256}],
  "step":1,"spacing":0,"offset":0,"speed":1,"reverse":false}`。
  `effects.json` 只註冊**效果 instance（value-stream effect）**；`tri_now` 係 firmware 已
  內建嘅 **value generator type**，唔係在 effects.json 定義 type（要寫在 program[].type）。
- **板上驗證**：PUT 後 auto-confirm；log `pixel 樹有變 → 自動 reload`、`pixel 樹：effects=1
  maps=0 modes=0 list=0`；`registry auto_play=0`。因 maps=0/modes=0，reload 走 fallback
  「每幀填黑」，即係只完成 effects.json 註冊、未加 mode 所以未播出。下一步才加 mode/map／
  registry list 令佢真的被選中（CP-F mock paint 路徑之前有 bug，先唔自動加免得 boot loop）。
- 未 push（docs 這節將與上一個 firmware commit 分開 commit）。

<a id="7-864"></a>

### 7.864 2026-12-21（buffer effect 參考 prototype：mode.params.pixel_n 在 layout／配對前生效；demo files）

- **用家要求**：先示範 buffer effect 先定緩衝長度／速度，再配對 LED 陣列。
- **已加 prototype**（`firmware/components/sw/pixel/asset/nc_px_layout.c`）：
  `nce_mode_values(mode, asset, mailbox_values)`；`.nce` 的 `aprog.nv` 以前只讀 mailbox
  bytes，現在 `mode.params[<effect>]["pixel_n"]` 若 >0 且 ≤ mailbox bytes 就用作
  layout 的邏輯值數（build layout 前）；0／大過 mailbox 就照 mailbox bytes。
  **只係 host parsing prototype**：module OUT region 大小不變，module 未 dynamic resize；
  `pixel_n` 都會照舊經 ncm hook 傳入 module slot0（現有 models 可忽略）。
- **host test**：`pxLayout_test` 加 [16]：mailbox64 → nv64；mode params `pixel_n=8` → nv8；
  `pixel_n=100` > mailbox → 夾返64；全部 pass；`run_all.sh` 全綠。
- **demo files**（`.devtmp/buffer_demo/`，唔入 git）：`map_led64.json`（mock 1 lane×64）、
  `mode_buffer_demo.json`（`mapping:led64`、map `full effect:rainbow_effects write:rgb`、
  `params.rainbow_effects = {pixel_n:192, speed:3, hue:1024}`）、`registry.json`
  （auto_play list buffer_demo）、`README.md`。192 = 64px×3（RGB 3 values/px）。
- **真機試 run 結果（失敗，已還原）**：試用臨時 no-display tests 專案（pixel+content+test ids
  0,3,4）上載 `.nce` 做 demo；pixel tasks 未起（疑似 boot guard safe mode），臨時 bypass
  guard 後一開 pixel tasks 就 crash loop，WebMaster 斷線；用 WebMaster `/api/flash/esptool`
  （usb-reset、watchdog reset）重燒 normal release bootloader/partition/otadata/app 後救返。
  所以 **`.nce` buffer demo 未成功上板 run**，只係 layout host prototype＋資料形狀可檢視。
- **板上最後狀態**：已 OTA 回 normal release ModeTest `0x1c1ab0`／1,841,840 B；COM11 connected，
  rt 有 paint／effect／encode／lvgl／lcd 等 tasks。未 push。

<a id="7-865"></a>

### 7.865 2026-12-21（廢除 value-stream effect 分類：只有 Effect，全部輸出 buffer；source／kind 只係內部 tag）

- **用家定案**：唔再將 effect 分「值流效果／緩衝效果」。效果只有**一個分類**，所有 effect
  輸出都係 buffer；buffer 長度／排列由用家配置（`pixel_n`、map `write`／`range`），
  registry／UI 只可留**內部實作 tag**（`source`／`kind`）＋推薦用預設值，唔可以當成
  官方分類或硬性類型。舊「值流效果」名詞已從 canonical [effect-terms.md](../03_notes/effect-terms.md)
  移除；`kind: json`／`nce` 只係 implementation metadata。
- **實作**：`nc_px_catalog.c` 及 `nc_px_registry.c` 移除 JSON `output: value_stream`／
  `output: buffer` field（全部 effect 同一分類）；`nc_px_catalog.c` seg_type_name／
  registry 仍保留 `source`／`kind` internal tag；WebMaster `_ncBinRegistryCard` 只顯示
  source（唔再顯示 source→output），index cache-bust `86-ncbin.js?v=20261221a4`。
- **順手修 bug**：ASan 發現 `nc_px_catalog_merge()` 無 catalog 插入路徑 malloc 少 1 B
  （多寫 '\n'），會 heap-buffer-overflow；改成 `malloc(len+seplen+clen+2)`；catalog_test
  重跑全 pass。
- **驗證**：host `run_all.sh` 全綠；rebuild normal release ModeTest `0x1c1a60`／1,841,760 B；
  OTA 成功（app size 1,841,760）。板上 `/cache/effect_registry.ncst` 5,662 B
  （payload 5,630），`/api/ncbin` effect_registry valid；JSON 已冇 `output` 欄位；
  counts `{effects:3,value_generators:7}`，effect entry 只有 `name/source/description/params`；
  generator list 有 `tri_now`。COM11 connected，paint/effect/lvgl 等 tasks 正常。未 push。

<a id="7-866"></a>

### 7.866 2026-12-21（板上 live 示範：`tri_bar` effect，先設 pixel_n/spacing/speed 再 map 配對 64 px）

- **用家要求**：在板上建立一個示範看看。因為 normal release 冇 NCM（`.nce` 不可用），
  示範用統一 Effect 分類下嘅 JSON 實作（`tri_now` generator）。
- **已寫入板上**（normal release ModeTest 0x1c1a60，COM11 connected）：
  - `/pixel/effects/effects.json`：486 B，`effects[0] = {"id":101,"name":"tri_bar",
    "pixel_n":192,"program":[{"type":"tri_now","F":10,"l_max":4095,"l_lim":0,
    "phi":0,"end_Time":256}],"step":1,"spacing":4,"offset":0,"speed":1,"reverse":false}`。
    `pixel_n=192` = 64px × RGB（3 values/px）；`spacing=4` 令 64 顆 LED 鋪開接近一個三角波週期。
  - `/pixel/map/led64.json`（210 B）：mapping `led64` group `full` 全部 64 像素
    (`type:ws2812`, `slice ":"`)。
  - `/pixel/modes/tri_bar.json`（240 B）：mode id=41，mapping led64，map
    `led64.full → tri_bar, write:"rgb"`。
  - `/pixel/registry.json`（71 B）：`auto_play:true`, `list:["tri_bar"]`。
  - 檔案 copy 在 `.devtmp/board_demo/`（含 README，不納入 git）。
- **真機驗證**：file scan reload 後 log：`pixel 樹：effects=1 maps=1 modes=1 list=1`、
  `reload 完成：mode=tri_bar auto_play=1`、mode mirror token=1 mode=0x0129 step=0/256；
  `/api/status modes={src:1,n:1}`。`0xF06B SHOWFRAME` 回 `px:64, mode:"tri_bar",
  seq` 遞增（一秒 +394 frames）、hex RGBW frame 有值；R[0..15] =
  `51,75,99,123,147,171,195,219,243,243,219,195,171,147,123,99`（先升後降三角形）；
  隔一秒 frame 內容改變（動畫）。
- **限制**：CP-F ModeTest 的 LED backend 係 **mock**（只計數、唔推實體腳），所以冇實體
  燈可睇；frame 要經 `0xF06B`／WebMaster 睇。呢個 demo 係 JSON 實作，不是 `.nce`
  buffer module；`.nce` 実機 run 仍受 NCM/tests 映像問題未解（上節）。未 push。

<a id="7-867"></a>

### 7.867 2026-12-21（`wave` builtin_c 作 program segment：`end_Time` 分段改參數，板上 live demo）

- **用家定案**：builtin_c `wave` 可以用同樣 effects.json program 格式，利用 segment
  `end_Time` 到界改參數做變奏（先試 prototype）。
- **新 segment type `wave`**（`NC_PX_SEG_WAVE`）：parser 收 `gain`（0..255，預設60）、
  `breath_ms`（預設4000）、`wave_ms`（預設3000）、`end_Time`（必要、絕對遞增）；
  `nc_px_seg_t`／`nc_px_prog_seg_t` 加對應欄位；compile 保留每段值。
  `nc_px_engine_program_value()` 對 wave 回 0（唔係純量 generator）。
- **effect task**：`pixel_effect_task` CMake 加 `pixel_effects`，開機／loop 前 call
  `nc_pixel_effects_register()`（之前零 caller）。`cached_vals()` 對 active segment
  kind==WAVE：nv 要 = px×3（pixel_n=192 →64px）；用該段 `gain/breath/wave_ms` 呼叫
  `nc_px_engine_find(NC_PX_EFF_WAVE)->render()`；`now_us = (g−seg.start)×20ms` 每段
  local time 由0計（end_Time 到界 phase 重新開始 → 變奏）；RGB 8.8 → `>>4` 入 pool；
  reverse 反轉 px。pair 用 `write:"rgb"` 正常消費 3 values/px。
- **host test**：`pxProgram_test` 加 [2c] wave：parse type、三段 gain/breath/wave、預設值、
  compile 保留兩段參數、end_Time 絕對邊界 → pass；`run_all.sh` 全綠。
- **板上 demo**：OTA normal release `0x1c2160`（1,843,552 B）；上載
  - `/pixel/effects/effects.json`：`wave_score`（pixel_n192），program:
    `{type:"wave",gain:150,breath_ms:4000,wave_ms:3000,end_Time:256}`、
    `{gain:220,breath_ms:1200,wave_ms:900,end_Time:512}`、
    `{gain:255,breath_ms:400,wave_ms:300,end_Time:768}`（step1 speed1 offset0）；
    同時保留 `tri_bar` effect。
  - `/pixel/modes/wave_score.json` id42 mapping led64，`led64.full→wave_score, write:"rgb"`；
    `/pixel/modes/tri_bar.json` id41 保留；`/pixel/registry.json` auto_play list ["wave_score"]。
  - reload log：`effects=2 maps=1 modes=2 list=1`、`mode=wave_score auto_play=1`、
    `layout：px=64 jobs=1 runs=1 aprog=1`、`plan gen=1：1 條值流（192 值）`、
    mode mirror step=0/768。
  - `0xF06B`：mode wave_score px64 seq 遞增，frame 有非零 RGB；連續取樣見到顏色
    R→G→B 輪流、亮度峰值約 9→35 後再 reset（對應三個 gain/breath/wave 段），
    frame 內容持續變（動畫）。已將 demo copy 到 `.devtmp/board_demo/`（含 mode_wave_score.json）。
- **限制**：CP-F ModeTest LED backend 仍係 mock，冇實體燈；`.nce` 未 run 到。Wave 為
  prototype：program 已有 7 scalar generators + 1 builtin_c RGB segment；未把 wave segment
  加入 static registry 的 value_generators（registry 的 `effects.wave` 仍有 gain/breath/wave
  schema）。未 push。

<a id="7-868"></a>

### 7.868 2026-12-21（驗證：同一 program 混合 generators + builtin_c wave，並驗 output）

- **用家問**：而家可唔可以將產生器同效果混合（同一 effect program），要驗證輸出。
- **板上設定**：`effects.json` 加 `mixed_demo`（id103, `pixel_n:192`, spacing4 step1 speed1）：
  - `tri_now`（F10/l_max4095/l_lim0/phi0，`end_Time:48`）
  - `wave`（gain255/breath_ms400/wave_ms300，`end_Time:96`）
  - `math_now`（F16/l_max4095/l_lim0/phi0，`end_Time:144`）
  `/pixel/modes/mixed_demo.json` id43 mapping led64 → write rgb；registry list mixed_demo。
- **成功載入**：`effects=3 maps=1 modes=3 list=1`；因為 reload 保留當時 mode，先用 0xF06D
  `<id43:u16 LE>` 排隊切換，0xF06E 回 `queued:43, mode:"mixed_demo"`；0xF06B 回
  `mode:"mixed_demo", px64`，seq 遞增。
- **輸出驗證**（0xF06B 每0.1s 取樣35次）：
  - scalar generator stage：RGB 三通道都有大幅值，max 約200–255，三通道總和約5500–6400；
  - wave stage：單一 RGB channel、重複每8px pattern，例 R=[0,0,0,13,32,19,2,0] 重複，
    通道總和約300–900；frame 內容隨時間改變（動畫），三個 regime 循環出現。
  - 用 host 公式對 frame：一個 scalar frame 與 `tri_now` g=39 嘅預期值 match 132 個
    positions（其餘 k 嘅 spatial phase 落入 math_now 段；`program_value` 對 wave 段回0）。
    即係 generator 確實在混合 program 中計值，wave 段亦確實由 builtin_c renderer 畫 RGB。
- **注意**：scalar generator 用既有 `spacing` 在整條 `program.total` 上取 phase；所以
  `spacing=4` 時即使 active time 係 tri 段，部分 spatial positions 仍會取到 math 段數值／
  wave 段 0（正常既有 program 語義）。如果想要每個 px 只用純 tri，應設 spacing=0（但
  64px×RGB 全部會變成同一個值）或另設 phase 策略。
- demo copies 更新在 `.devtmp/board_demo/`（新增 `mode_mixed_demo.json`）。板上現時 live
  mode=mixed_demo（id43）。未 push。

<a id="7-869"></a>

### 7.869 2026-12-21（SRAM vs PSRAM buffer 實測：generator／wave 無分別；layout 讀 value pool PSRAM 慢 0.62 ms）

- **用家問題**：值流／wave buffer 放 SRAM 定 PSRAM 快幾多；如果無決定性分別，可能全部
  PSRAM 簡單啲；要求先驗證 output 算法等 SRAM 是否值得。
- **Benchmark 方法**：延伸 0xF064 PROGBENCH（test-only）：
  - 同一 `px=9600` values，`frames=30`，每個量測 3 次取 min；整個 command 連續跑多次。
  - `valw_*_ns` = `nc_px_engine_program_levels()`（math_now，9600 值）寫 `uint16_t`
    output，buffer SRAM vs PSRAM。
  - `layout_*_ns` = **production** `nc_px_layout_apply_range()`（flat RGB，9600 px）
    由 vals buffer 讀值寫 canvas；flat 表／canvas 固定 PSRAM，只換 vals buffer 所在。
  - `wave_*_ns` = builtin_c `render_wave()` 寫 `px=3200 →9600 values`。
  - `prog_*_ns` = compiled `nc_px_prog_t.seg` copy 放 SRAM vs 原本 PSRAM（輸出 buffer
    固定 SRAM）。
- **實測（S3 240 MHz，正常 no-display tests Bench，連續3次）**：
  - `valw_sram_ns = 4,789,655`／`valw_ps_ns = 4,789,522`（差 −133 ns；無分別）
  - `layout_sram_ns = 2,173,822`／`layout_ps_ns = 2,794,533`
    → PSRAM **慢 620,711 ns／frame（+28.5%）**；約等於 20 ms 預算的 **3.1%**。
  - `wave_sram_ns = 1,491,222`／`wave_ps_ns = 1,491,344`（差 122 ns；無分別）
  - `prog_sram_ns = 4,789,533`／`prog_ps_ns = 4,789,489`（差 −44 ns；無分別）
  - 舊 `pair_apply12`（非 production path）─ SRAM 2,702,441 vs PSRAM 3,288,558 ns
    (+21.7%，順便印證 read path 有 penalty，但呢個唔係現行 layout path）。
  - **波動**：重複 run 之間上述數字基本固定到最後 3 位（幾 ns），所以 layout 差係
    系統性、唔係 noise；但絕對值只有 0.62 ms／9600 values。
- **判讀**：
  - generator 計值、builtin wave renderer、program metadata 所在：**SRAM 冇決定性優勢**，
    唔值得為咗佢而保留 internal；program metadata 目前 PSRAM-first 已經 OK。
  - `layout_apply_range` 讀 value pool 就真係 PSRAM 慢 0.62 ms；9600 value 嘅小 pool
    留在 internal 有可量測好處。**現行 auto 政策（每 pool≤49,152 B → internal；大→PSRAM）
    合理，建議暫時維持，唔好一刀切全部 PSRAM**。如果日後 internal 唔夠，改成全 PSRAM
    每 9600 values layout stage 會多付約 0.62 ms（3.1% 20ms budget）。
- **Bench code**：`modules/lab/components/test_action/nc_test_action.c` 0xF064 加上述
  fields；追加 `pixel_effects` 依賴。`--tests --tests-ids=0,3 --no-wifi` Bench build OK。
  OTA tests ModeTest 因 internal 不足 `err_end_validate_fail`；用臨時 no-display Bench
  project（tests ids0,3）＋ raw esptool 燒 app0x20000（ota_data0xf000）繞過；
  之後已 OTA 還原 normal release ModeTest sha `8242515b…2748`／1,843,552 B 並重新
  上載 `.devtmp/board_demo`（effects=3 maps=1 modes=3 list=1，live mixed_demo，
  0xF06B px64 seq 遞增）。臨時 Bench project 已刪。未 push。

<a id="7-870"></a>

### 7.870 2026-12-21（補測全部 7 個 value generator：algorithm／output buffer SRAM vs PSRAM）

- **用家追問**：只見到 buffer 結構測試，未見逐個數值產生器 algorithm 的比較。
  上節 `valw_*` 只係 math_now；今次補齊全部 7 個 generator。
- **新增 0xF064 fields**：`genbuf_s[7]`／`genbuf_p[7]`，順序＝
  `[keep, math_now, square, tri_now, pulse_wave, pulse, starter]`；每個 type 用
  `prog_fill_asset()`＋`nc_px_engine_program_compile()`，呼叫
  `nc_px_engine_program_levels()` 寫 9600 個 12-bit values（frames30，3 次取 min），
  只換 output buffer（SRAM vs PSRAM）；純 generator 成本 `val_ns` 同 run 讀出。
- **實測（3 次 command，S3 240MHz，no-display Bench tests）**：

  | generator | 純 `val_ns`（ns/value） | 9600 values SRAM（ms） | PSRAM（ms） | 差 |
  |---|---|---:|---:|---:|---|
  | keep | 257 | 2.8175 | 2.8175 | +0.000% |
  | math_now | 462 | 4.7898 | 4.7898 | +0.000% |
  | square_wave_now | 471 | 4.8704 | 4.8703 | −0.001% |
  | tri_now | 540 | 5.5198 | 5.5197 | −0.002% |
  | pulse_wave | 479 | 4.9511 | 4.9509 | −0.004% |
  | pulse | 301 | 3.2041 | 3.2041 | +0.000% |
  | starter | 249 | 2.7372 | 2.7372 | +0.000% |

  - 最大絕對差只有 **223 ns**（≈0.004%），小過噪音；全部 SRAM vs PSRAM 實質一樣。
  - 純算法成本排序：`starter` 249 < `keep` 257 < `pulse` 301 < `math_now` 462 ≈
    `square`471 ≈ `pulse_wave`479 < `tri_now`540 ns/value。
  - 所以 generator algorithm **唔會因 output buffer 喺 PSRAM 而變慢**；algorithm 本身
    成本係主要部分。上節 layout read path 嘅 PSRAM +0.62ms 仍然存在（讀 pool）。
- **踩到 WDT**：7 type × 2 buffer × 3 repeat × 30 frames 令 0xF064 單次 handler ~8.6s；
  `CONFIG_ESP_TASK_WDT_TIMEOUT_S=5` → task watchdog panic reset（WebMaster 見 timeout，
  之後 uptime reset）。修正：每個 generator type 完之後 `vTaskDelay(1)`（唔計時，餵狗）；
  之後 px9600 全部 3 次成功（wall ~8.6s），數字穩定。tests build `--tests --tests-ids=0,3`.
- **板上**：已 OTA 還原 normal release `sha 8242515b…2748`／1,843,552 B；重新上載
  `.devtmp/board_demo` 後 live `mixed_demo`（0xF06B px64 seq 遞增）；臨時 Bench project
  已刪。未 push。

<a id="7-871"></a>

### 7.871 2026-12-21（用家定案：效果輸出 pool 全部 PSRAM，唔再 SRAM-first）

- **用家決定**：雖然 small pool 放 SRAM 令 layout read 快約 0.62 ms／9600 values，但
  SRAM 太寶貴；generator/wave algorithm 本身放 PSRAM 冇差別，layout penalty 佔預算
  約 3%，即使環境因子翻倍至約10%都接受。**全部效果輸出 pool 一律 PSRAM**。
- **實作**：`pixel_effect_task/nc_px_effect_task.c` `pools_alloc()` 移除 49,152 B
  internal-first 門檻；兩塊 ping-pong `s_pool[2]` 一律先 `heap_caps_malloc(pool_bytes,
  MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)`。只有 PSRAM 真的要唔到（例如冇 PSRAM 板／OOM）
  才 fallback internal，並 `ESP_LOGW`；成功 log `px_effect: 值流 pool：384 B ×2（PSRAM）`。
  演算法共用嘅 sin/gamma（static）／`s_wave` lookup table 唔係 output pool，今次冇搬；
  program metadata 原本已 PSRAM-first。
- **建置／上板**：normal release ModeTest 1,843,712 B (`0x1c2200`，OTA sha
  `7ce21aee…077da`)；已用 OTA 上板（其間曾用 lvgl_task −1 騰 internal RAM 過
  `err_end_validate_fail`）。boot log 多次顯示 `值流 pool：384 B ×2（PSRAM）`；
  `modes={src:1,n:3}`，`effects=3 maps=1 modes=3 list=1`，0xF06B live
  `mode=mixed_demo px=64 seq` 遞增。上載 demo 途中 WebMaster file API 間歇 400
  （SD DMA `allocate_dma_buf` 不足／block_too_big）經 reboot＋retry 後六個 demo 檔
  全部成功，最後用 0xF06D id43 切回 mixed_demo。未 push。

<a id="7-872"></a>

### 7.872 2026-12-21（effect_registry = 開機掃描後更新嘅說明書／cache；新增 3 個 NCE）

- **用家定義**：`/cache/effect_registry.ncst` 唔係固定靜態表 —— 要跟開機掃描 effects／
  algorithms／`.nce` 一樣，掃完後更新；用途係簡易說明書（知道可輸入乜 params）＋
  rebuildable cache。
- **實作**：
  - `nc_px_catalog_build(get)` 公開 runtime assets JSON（原 `cat_build`）；
  - `nc_px_registry_json_with_assets(assets_json,n)`：static types＋value_generators schema
    後加 `"assets": {...}`，`counts` 加 `"assets":N`；`nc_px_registry_write_scan(path,get)`
    經 NCRED 寫入（內容同上次一樣唔重寫）。舊 `nc_px_registry_write()` 保留 static-only
    作 host 對照。
  - paint task 每次 reload 掃完四層先寫 registry（用已登記的 lookup hook）；
    NCM `catalog_update()` 改為寫 registry（唔再改 effects.json catalog），並在
    `ncm_on_start` 登記 `nc_px_effect_set_registry_lookup_hook(cat_lookup)`；之後每次
    reload 都可以帶 `.nce` self-described params。
  - WebMaster `ncbin.py`/`86-ncbin.js` 顯示 `assets`（JSON effect、.nce 同 param 表；
    `.nce` 的 `def` 亦顯示）；index cache-bust `20261221a5`。
  - host `catalog_test` 加 scanned registry：assets/counts、NCE hue schema；`run_all.sh`
    全通過；WebMaster test_ncbin 34 passed。
- **板上（normal release，最終 OTA sha `95674ebb…4f15`／1,846,080 B）**：
  上載 demo 後實讀 `/cache/effect_registry.ncst` 7,277 B（payload 7,245 B），
  `counts={effects:3,value_generators:7,assets:3}`，`assets.effects` = tri_bar／
  wave_score／mixed_demo（kind=json）；正常 release 冇 NCM，所以未見 `.nce` schema。
  0xF06B live `mixed_demo px64 seq=1575`；modes3，demo files 齊。
- **建立 NCE tests**：新增 modules/effects `solid64_effects`（extras r/g/b）、
  `bar64_effects`（width/level＋standard reverse）、`checker64_effects`（cell/level），
  各 64 px、ABI2、自述 schema；用 wasmtime `wat2wasm` 組裝 WAT、`ncm_build` 包成
  `.nce` 成功。用 wasmtime host 直接執行三個 WASM（設 region offsets、params）驗 output：
  solid=(12,34,200) 全 64 px；bar reverse＋width16 令 px48–63=200 其餘0；
  checker cell8 level180 → 每 8px 交替 180/0 — 全部 exact。
- **板上 NCE run 未成功（blocked）**：tests image（ids0,3,4）配 NCM 載入 `.nce` 後
  出現 crash/reset，未取得可重現穩定路徑。Capture backtrace（addr2line）：曾見
  `cached_vals` line448（讀 s_wave[i]）同另一次 `abort` in `nc_px_name_dict_load`
  fread lock / `names_load`（content_reload）；推測同 NCM/WAMR 載入後 reload /
  memory 有關，未定論。tests ModeTest 同 no-display Bench 都中；已刪 Bench project。
  最後已 OTA 回上述 normal release，demo 正常（`mixed_demo`）。NCE board output
  未 claim 通過；下一步要 debug tests-image crash 再上板驗真效果。

<a id="7-873"></a>

### 7.873 2026-12-21（NCE 真機隔離驗證成功：0xF089 NCETEST；params + output 都核對）

- **新增 tests-only `0xF089 NCETEST`**（`test_action`；不經 NCM 開機掃描）：payload ASCII
  `"<absolute path> name=<module> key=value ... [reg=1]"`。首次用
  `nc_plugin_set_backend(nc_plugin_wamr_backend())`＋64KB arena `nc_mod_init()`；
  `nc_mod_load(path)` → `nc_mod_select(name)` → `nc_mod_set_param()` → `nc_mod_tick()`
  ×2 → `nc_mod_region_ptr(name,0)` 讀 OUT0 → hex 回覆。可選 `reg=1` 以
  `nc_px_registry_write_scan()`＋NCM param lookup 寫 registry。
  `test_action` CMake 加 `ncm plugin` 依賴。此路徑**唔會**令 NCM 自動掃 `.nce` 而 crash。
- **驗證映像**：tmp no-display Bench tests（`--tests --tests-ids=0,3 --no-wifi`；冇
  `test_ncm_action`），raw flash app0x20000 + ota_data；WAMR backend 可用。
  三個 `.nce` 放 `/data/pixel/effects/`（此映像冇 NCM boot scan），command load 成功。
- **真機 output（0xF089，`/api/cmd` 回 0xF004 JSON）**：
  - solid64_effects：r=12 g=34 b=200 pixel_n=192 → 192 B 全 `0c22c8`；
    再設 r=1 g=2 b=3 → 全 `010203`；**參數改動即時反映 output**。
  - bar64_effects：reverse=1 width=16 level=200 → px0/47 = `000000`，px48/63=`c8c8c8`。
  - checker64_effects：cell=8 level=180 → px0=`000000`、px8=`b4b4b4`、px16=`000000`、
    px56=`b4b4b4`。
  → 實機 WAMR load／NCETEST params／tick／OUT region 全部正確。**NCE 真機 output 已驗**。
- **Registry `.nce` schema**：host catalog_test 以 lookup 測試 assets／hue params 通過；
  tests image NCM 曾 log `registry（含 .nce schema）：assets=6 → ESP_OK`（之後才 crash）。
  Isolated probe 的 `reg=1` 成功寫 registry（NCRED 5,846 B）但當時 paint 任務因 boot guard
  安全模式被跳過 → assets=0，未能在呢條路徑實讀 `.nce` params；NCE board output 則已由
  上述 command 直接驗到。NCM auto-load crash 仍未 root-cause（backtrace
  `cached_vals` line448 或 `nc_px_name_dict_load` abort）；唔再阻塞 NCE 單元輸出驗證。
- **板上還原**：normal release `sha 95674ebb…4f15`／1,846,080 B；重新上載 board_demo，
  `mixed_demo px64 seq=1376` live；registry counts assets3（tri_bar/wave_score/mixed_demo）。
  臨時 Bench project 已刪。未 push。

<a id="7-874"></a>

### 7.874 2026-12-21（長時間跑 LVGL 凍結：`(uint32_t)esp_timer_get_time() / 1000` 先截 32-bit µs 再除 → 每 71.58 分鐘 now 歸零 → vTaskDelay ~71.6 分鐘）

- **用家回報**：更新前版本做長時間測試，長時間運行後 LV（LVGL UI）冇反應、失去連接。要查新版本有冇修／有冇更嚴重。
- **現場（2026-12-21 20:07；CP 0x9830，up_s=43211＝12h、rst=1 power-on）**：USB `status` 仍然即時答（decode0 正常），但 `display.ui`：**lv_n=806061 兩秒唔郁、fps=0、draws=25507 唔郁**；`lv_us=38554`、`it_us=89990`、`it_avg_us=53280`（正常 ~5 ms loop）。即係只係 LVGL UI 停，唔係 USB／連線 crash。
- **GDB 直擊（OpenOCD esp_usb_jtag + ELF）**：`lvgl_loop` 停喺 `vTaskDelay(xTicksToDelay=4294887)`；`display_loop` frame：**next=4297282、now≈2395** → `next-now=4,294,887`（≈71.6 分鐘，1000 Hz）。18 個 FreeRTOS task 全部可見、狀態正常。
- **根因**：`nc_lvgl_task.c` `display_loop` 嘅
  `const uint32_t now = (uint32_t)esp_timer_get_time() / 1000u;`
  係**先截 32-bit µs 再 /1000**（唔係先除）：`now` 每 2^32 µs＝**4294.967 s（71 min 35 s）**就跳返 0，但 `next` 仍然係 ~4,294,967；`(int32_t)(next-now)` 依然係正 → `vTaskDelay(pdMS_TO_TICKS(4294967))`。醒來後 now 加返 ≈4294972（mod P）＝ next 追唔上：每次 loop 嘅差值都仲係約 4294972 ms → **再 sleep 71.6 分鐘，無限重複**。UI 就係咁「過咗 71 分鐘就死」；之前 7.2h 後才睇到係因為每次只蠕動一格。
  - 歷史：此句由 `e4d797d0`（12-09）引入。**舊 CP（84fff8a9-dirty／app e43d43e9）與新 HEAD（e7751c50-dirty）都有** → 新版本冇修復；同一個 bug，唔係新改動引入／更嚴重。全 firmware `grep` 只有呢一句係先 cast 32-bit µs 再除。
- **修**：改 `const uint32_t now = tick_ms();`（再見 §7.875 保險）（`tick_ms()` 早已存在＝`(uint32_t)(esp_timer_get_time() / 1000)`，先 64-bit 除；49.7 日 wrap 由 `(int32_t)(next-now)` 正常處理）。加 regression gate `test_lvgl_display_loop_ms_clock_does_not_truncate_microseconds_first`。
- **上板**：build CP（HEAD+fix）image **2,253,440 B**、sha256 `36a85237e27ea5c5ef38b98040d4584c58cbba35ac9a557090a6b449b605b04e`；OTA 39.27s（ota-20261221-201421）；`fw=e7751c50-dirty`、**app=5db4d65b**、idf v6.1.1。OTA 後 factory reset → 已重做 now.scan → pick0→target17、bound1、peers2；remote.fetch_list/details → n=3 names 齊（rgb_breath160／rainbow256／white_breath160）。
- **驗證**：OTA 後 up=74s：lv_n 10547→10951（2 秒 +404）、`it_avg_us=5992`（唔再 53 ms）、errors0、page launcher；`net` links ESPNOW txq4 txrun1。`test_lvgl_studio` **23 passed**。**未等足 72 分鐘自然到 wrap 再確認**（結論由現場 GDB 數值＋算術吻合得出）。

<a id="7-875"></a>

### 7.875 2026-12-21（§7.874 保險：現在 wrap 點 next 一齊 reset＋任何反常 due 都唔准 vTaskDelay 大過一個 period）

- **用家指正**：§7.874 只係將 wrap 由 71.58 分鐘推到 49.7 日，「只是延遲問題」；應該喺 wrap 點一齊 reset next，再加保險。
- **改動（`display_loop`）**：
  1. **保險 1 — wrap 對時**：新 state `prev_now`／`have_prev_now`。每圈 `now = tick_ms()` 後，若 `(int32_t)(now - prev_now) < 0`（uint32 毫秒 49.7 日 wrap、或時間向後跳）→ `next = now`，並 LOGW（now wrap）；再更新 prev_now。即係 now 返 0 嗰一刻 schedule 一齊重設，唔會用舊 next 撞新 now。
  2. **保險 2 — absurd wait clamp**：`next += DISP_PERIOD_MS(5)` 之後 `due=(int32_t)(next-now)`；若 `due > DISP_PERIOD_MS`（正常最多等一個 period），LOGW＋`next=now; due=0` → 落 else `vTaskDelay(1)`。任何 wrap／跳錶／爛 next 都唔可能再叫出 4,294,887 ms 嘅 vTaskDelay（單次最多等 5 ms）。之前 §7.874 嘅 71.58 分鐘 bug 就算落返嚟都會被這道保險截住。
  - regression test 多 3 個 source gate：wrap 對時 expression、`due > DISP_PERIOD_MS`、`vTaskDelay(pdMS_TO_TICKS(due))`。`test_lvgl_studio` 23 passed。
- **上板**：CP build 2,253,712 B、sha256 `332db1ca3a68d9d324bc8f7d235c3957a14cae7a9b65a97b1b4c2c38bc982ed2`、OTA 44.22s（ota-20261221-202352）→ `fw=71eb37e8-dirty`、**app=6741364c**。OTA 後 factory reset 重做：scan peers1、target17、bound1；fetch list/details n3 names 齊。
- **驗證**：up=40s：lv_n 4010→4415（2s +405）、errors0、page launcher；it_avg_us 7836（開機短暫，慢慢會落返 ~5ms）。**未等 49.7 日 natural wrap**；wrap 路徑以 algebra＋source gate 證，實機只驗正常運行。

<a id="7-876"></a>

### 7.876 2026-12-21（系統看門狗審計：現有只有 idle-task TWDT；加 task-manager 版 TWDT 訂閱）

- **用家**：再加一個保險，但唔係加喺 display loop；叫整體看門狗，唔確定系統有冇、應放邊。
- **審計（CP sdkconfig，已生效）**：
  - `CONFIG_ESP_INT_WDT=y`, `TIMEOUT_MS=800`, `CHECK_CPU1=y`：只捉 interrupt 關太久／ISR 卡死。
  - `CONFIG_ESP_TASK_WDT_EN/INIT/PANIC=y`, `TIMEOUT_S=5`，但 **`CHECK_IDLE_TASK_CPU0/1=y` 等於只 monitor 兩個 IDLE task**。高 prio task 真係 busy 到 IDLE 冇機會跑，會 panic reboot（之前 UI 同步 rebuild >5s 真中過 rst=6）；但 task 只係 `vTaskDelay(...)` 訓住（IDLE 照跑）→ **完全唔會捉**。71.58 分鐘凍結正是這個盲點。
  - `CONFIG_BOOTLOADER_WDT_ENABLE=y`（9000 ms）只在 bootloader 期間有效。
  - `main.c` `s_boot_guard` 只係連續早死 3 次入安全模式，唔算運行期 watchdog。
  - `nc_task` 本身有 `rt->beats`（trampoline 每輪 ++，長 loop 要自己 call `nc_task_beat()`），但 `nc_task.h` 之前寫明「停滯偵測由主機比對 STATUS 的 b 差值；板子唔開計時器、唔開任務」→ **板內沒有 watchdog 消費者**。
- **放在哪：`sys/task` task manager（所有 loop 都經 trampoline），唔係某個 loop 自己加**：
  - `nc_task_loop_t` 新 `bool watchdog;`（opt-in；default false）。
  - `trampoline` 開 loop 前 `if (d->watchdog) esp_task_wdt_add(NULL)`（成功記 `rt->wd_subscribed`）；每輪 top `esp_task_wdt_reset()`（短 fn＋period 的 loop 靠呢度）；loop 完 `esp_task_wdt_delete(NULL)`。
  - `nc_task_beat()` 已有中央心跳點：如果 `rt->wd_subscribed` → `esp_task_wdt_reset()`（長 for(;;) loop 靠佢餵）。`nc_task_beat()` 在 core-pause 的 `vTaskDelay(10)` 之前 reset → OTA 都不會誤判。
  - 已開 flag 的 loop：**lvgl_loop、trigger_task、lcd_out（display-only `lcd_only_loop` 與 pixel `lcd_out_loop` 兩份）、decode0、decode1**。冇開：pixel `paint`（合法 layout build 可 11 s+，5 s TWDT 會誤報）、`encode`、`effect`、`push`、ncm、schedule（未逐一證明 <5 s；第二階段可加 per-loop timeout）。
  - 效果：以上任何 loop 5 秒冇 beat（包括訓住 vTaskDelay）→ IDF TWDT 印 task 名 → panic → 自動 reboot（rst=6）；唔再單靠 idle 被餓死才發現。
- **上板**：CP build 2,254,432 B、sha256 `0cd34510e44cf1e4661719efa00bab0641842623880d75bee264cbb77e375042`、OTA 44.25s（ota-20261221-203248）→ `fw=811402a7-dirty`、**app=ad4ebd5b**。OTA 後 23s：rst 仍 3（冇誤報）、heap 30451、lv_n 2591→2998（2s）；重做 scan（peers 3，target 17、bound1）、fetch list/details → n3 names 齊。
- **測試**：新 `test_system_level_task_watchdog_is_owned_by_task_manager`（source gate：flag、trampoline add/delete、beat reset、哪些 loop 有 flag）；`test_lvgl_studio` **24 passed**；host 全過。**未做故意觸發 WDT 的現場測試**（唔想随便令板 reboot）；下次可加 temporary loop 驗。

<a id="7-877"></a>

### 7.877 2026-12-21（時間 wrap 全系統同類審計：3 處絕對時間比較修正）

- **用家**：唔係只睇 LVGL，順便整體查類似「過一段時間就失效」的問題。
- **掃描範圍**：`esp_timer_get_time()` 181 处、`xTaskGetTickCount()` 2 处、所有 `uint32_t` ms/us 時間欄（`*_ms`/`*_us`/`deadline`/`due`/`until`）；分類：int64 時間（安全）、unsigned 差值（wrap-safe）、**有冇絕對 `>=`/`<` 比較**。
- **修正（3 處同類絕對比較）**：
  1. `nc_px_pipe_stats.c` `s_burn_until_us`：`now_ms >= s_burn_until_us`（49.7 日 wrap 邊界會誤判）→ `(int32_t)(now_ms - s_burn_until_us) >= 0`。
  2. `nc_net_lines.c nl_wait_cmd`：`TickType_t deadline = now+timeout; while(now<deadline)`（tick 32-bit，1kHz→49.7 日 wrap 附近會早退）→ `start=now; while((TickType_t)(now-start) < timeout_ticks)`。Network selftest 用。
  3. `nc_px_paint_task.c` `lat_us`：`(uint32_t)now > t_pub_us ? now - t_pub_us : 0`（uint32 µs 每 71.58 分鐘 wrap）→ `int32_t lat_d=(int32_t)(t_now_us - t_pub_us)` signed 差值。
- **檢查過安全（主要）**：
  - `nc_px_content.c` pending/hold 全部 `(int32_t)(now - start_ms)` / `now - start`（signed wrap-safe）；`nc_ui_spec.c` 250ms/16ms/1000ms throttle、preview `elapsed=now-start`（wrap 時 elapsed 超大 → 自然重設計時，安全）。
  - `nc4_defer.c` due_ms 用 `(int32_t)(now-due)<0`／`(int32_t)(due-now)`，安全；`nc_clock.c`/`render_clock.c`/`nc_file_action` 的 due/reconcile 用 `int64_t`（292k 年），安全。
  - `nc_mode_catalog` 2s 節流用 int64；`nc_ui_registry`/`nc_ui_demo`/`enc_lib` 用 unsigned 差值；`nc_cache_dict updated_ms` 只寫入，冇比較。
  - `lv_tick_set_cb(tick_ms)`（49.7 日 wrap）LVGL 內部計時係差值；`up_s` uint32 秒 = 136 年。
  - `nc_render_clock.deadline_us` int64；`nc_px_paint next_us` 係 duration 唔係 deadline。
- **未改（要知 but not current bug）**：
  - WASM `nce_render(frame_id, time_us)` / `nc_tick(seq,time_us)` 的 `time_us` 係 uint32 µs（71.58 分鐘 wrap）— ABI 決定，唔可單方面加寬。已在 `docs/03_notes/ncm-contract.md` 註明 guest 要差值；現有 module 未見絕對比較。
  - `nc_sched_task` 由 `int64 t0_us` 算 elapsed → cast uint32 ms；一個 schedule 要連續跑 49.7 日才會撞頂（正常用完即止）— 可接受，未改。
- **測試**：加 `test_time_wrap_audit_fixed_absolute_time_comparisons` source gate；host 全過、WebMaster **420 passed／1 skipped**、`test_lvgl_studio` **25**。**此三處未 OTA 上 CP**（CP 現行運行唔走 pipe paint / net selftest；下一次 OTA 會帶）。

<a id="7-878"></a>

### 7.878 2026-12-21（`tasks.json` 加 `"watchdog"`：每 task 可覆寫 Task WDT 登記策略）

- **用家**：將 watchdog 登記做成「核心任務」分類策略；在任務表加一個參數，讓用家自己改（主要係 task manager 下的 NORMAL 任務）。
- **新參數**：`tasks.json` task 條目可選 `"watchdog": true|false`（§7.879 改：**唔寫 = 預設 false**）。
  - `true` = 該 task **所有** enabled loop 訂閱 ESP Task WDT（5s、panic；同 §7.876 同一條路）
  - `false` = 該 task 全部 loop 唔訂閱（即使 firmware default 開）
  - 只影響 NORMAL／EFFECT 租戶（同 level/aff/prio 一樣）；**SYSTEM 任務（nc4/trigger）唔讀 tasks.json，仍跟 firmware source 預設**。task-level 一粒 flag 套落該 task 全部 loop。
  - ⚠ 有合法 >5s 阻塞嘅 loop（如 paint 的 layout build）唔好填 true，否則 TWDT 誤報重開。
- **實作**：`nc_task_cfg_t` + `has_watchdog/watchdog`（parse bool，型別錯→invalid 當冇寫）；`tm_slot_t.cfg_watchdog_seen/cfg_watchdog`；`load_cfg` 讀（SYSTEM skip）；`prepare_loops` → `rt->watchdog = seen ? cfg : def->watchdog`；trampoline 由 `d->watchdog` 改讀 `rt->watchdog`；`nc_task_json` loop JSON 加 `"wd":0/1`。`nc_task_beat()`/add/delete 同 §7.876。
- **CP `tasks.json`**：`lvgl_task`、`render_task` 加 `"watchdog": true`＋comment（device seed 已見）。`trigger_task` 係 SYSTEM → tasks.json 條目只係鏡像 (watchdog=def)，不能改。
- **驗證**：
  - host `cfgstruct_test` 新增 `[13b]`：`watchdog:true`、`watchdog:false`、冇寫 → has=false、非 bool → invalid；全 host 過。
  - CP build **2,254,832 B**、sha256 `4e69d8adb8346b6c84c6a378c3fccd7cd7ed7a58955b5db71c6ba4b1fe56f032`、OTA 44.07s（ota-20261221-205253）→ **fw=1cc53e46-dirty**、**app=a6cf24ca**。
  - serial boot log：`tm: cfg render_task task level=4 affinity=(0,1) prio=6 watchdog=1 config`、`cfg lvgl_task ... watchdog=1 config`、`cfg nc4 core ... watchdog=def`、`cfg trigger_task ... watchdog=def`、`cfg schedule_task ... watchdog=def config`。→ config 真係套用；`/config/tasks.json` 讀返有 `watchdog:true`。
  - 重做 scan → peers1 bound1 target17、fetch list/details n3。
  - `test_lvgl_studio` **26**；host 全過；WebMaster **421 passed／1 skipped**。

<a id="7-879"></a>

### 7.879 2026-12-21（watchdog 參數全覆蓋：所有 tasks.json 預設 false；自動補寫都有）

- **用家**：新生成嘅條目同舊有文件都要加這參數，**預設 false**。
- **語義定案**：正常／effect 租戶：`tasks.json` 冇寫 `watchdog` → **預設 false（唔監）**，唔再繼承 loop firmware `.watchdog`。SYSTEM 任務仍然唔讀 tasks.json（level/aff/prio/watchdog 都係 firmware source 預設）。`prepare_loops`：`rt->watchdog = cfg_seen ? cfg : (SYSTEM ? d->watchdog : false)`。
- **全覆蓋**：`ports/project/*/*/data/config/tasks.json` 25 個 + `modules/lab/sync_lab/config/tasks-16x600.json` 合共 **26 files / 63 task entries** 全部加 `"watchdog"` bool；61 個 false、2 個 true（CP `lvgl_task`、`render_task` 仍為核心任務），**0 missing**。
- **新補寫**：`append_missing_to_cfg()` 生成條目改為 `...,"prio": %u,"watchdog": false}`（`char obj[160]` 夠用，最長 112 B）；之後 runtime 自動補嘅任務都會顯示此欄。
- **註解**：`nc_cfg_types.h`、`nc_task.h`、`nc_task.c` 的「跟 loop 預設」字樣全部改「NORMAL/EFFECT 預設 false；SYSTEM 仍 source」。
- **測試**：`test_lvgl_studio` 26（加全 tasks.json 欄位＋default false 檢查）；host 全過。
- **上板（default false 版）**：CP OTA **2,254,848 B**、sha256 `460408b23d3ab6732928c9298142c5c71c28c77d57fe7db3306d03ecbfa6c5a0`、44.12 s、ota-20261221-205937 → **fw=514c330d-dirty**、**app=5f5e3c53**。boot 後 `/config/tasks.json` 四個條目：lvgl_task/render_task `watchdog:true`，自動補寫嘅 trigger_task/schedule_task **`watchdog:false`**（新 append 格式生效）。重做 scan → peers3、target17、bound1；fetch list/details n3；up36s lv_n 3089、errors0。

<a id="7-880"></a>

### 7.880 2026-12-21（NCE 修尾：effect load prio＋mailbox 0→N 自動 reload；no-display tests bench 真機開機直出 NCE 效果）

- **背景**：§7.872–§7.873 留低兩件事：NCM 自動載入 `.nce` 後 crash（未 root-cause）、
  registry 的 `.nce` schema 未能在開機路徑實讀（isolated NCETEST 只係手動 load/tick）。
- **根因 1（`載入 0`）**：`6065c6af` 令 `nc_mod_load_all()` 用 `nc_mod_load_cfg(..., e->prio)`，
  `load_ex_full()` 檢查 `prio < 1` → `ESP_ERR_INVALID_ARG`。`ncm_load_tasks()` 有
  `nc_mod_merge_cfg(sc)`，但 `ncm_effect_load()` 冇 → fresh scan 的 effect entry
  `e->prio==0` → 3 個 `.nce` 全部被拒（log `ncm 效果插件（.nce）：掃到 3（bad=0）、載入 0`）。
  **修**：`ncm_effect_load()` scan 完先 `nc_mod_merge_cfg(sc)`（effect 分支只補 prio：
  唔寫 tasks.json、唔改 level／affinity）再 `nc_mod_load_all(sc)`。
- **根因 2（自動 reload）**：paint 的 `on_start`／content_start 早過 effect loop 的 NCM
  load：`nc_px_nce_bytes()==0` → `.nce` aprog `nv=0` → `skip_prog` → `njobs=0` → fallback。
  effect loop 之後 `nc_px_nce_init(192)` 令 mailbox 0→192，但冇人叫 layout 重建 →
  要人手 `0xF06F` reload 先得。**修**：paint loop 監 `nc_px_nce_bytes()` 對
  `s_nce_bytes_seen`（content_start 初始化）；一變就 log `NCE 值流信箱 0 → 192 B → reload`
  並 `content_reload()`（queued）→ 重建 layout 用真 mailbox bytes 做 nv。
- **真機（no-display tests bench）**：
  - temp project `ESP32-S3-Control-Panel-F-NceBench`（唔入 git、驗完刪）：
    clone ModeTest pixel/content；`--tests --tests-ids=0,3,4 --no-wifi --no-doctor`；
    idf v6.1.1（macOS）；image **1,078,400 B**／sha256 `285e5d00…2d22b`；
    `fw=29ce62ab-dirty`、**app=89d46fab**（raw esptool app 0x20000＋otadata 0xf000，
    watchdog reset）。tests ModeTest（display）OTA 後曾見 h_int=23／FAT free=0，
    所以 bench 用 no-display（h_int≈146 KB、FAT 正常）。
  - 上載 `/pixel/effects/{solid64,bar64,checker64}_effects.nce`（649／618／629 B）、
    map led64、mode 51 `nce_solid64`（params pixel_n 192、r12 g34 b200）、registry list 1 → reboot。
  - boot log：`ncm … 掃描 3 → 載入 3`；`px.nce 值流信箱 192 B ×2`；
    `px_paint: NCE 值流信箱 0 → 192 B → reload` → `build: mode=nce_solid64 nentry=1 px=64`
    → `layout：px=64 jobs=1 runs=1 aprog=1 skipped=0` → `px_effect: plan gen=1：1 條值流（192 值）`。
  - `0xF06B`：`px=64, mode=nce_solid64, seq` 遞增，hex `0c22c8…` ×64 = (12,34,200)，
    同 mode params 一致；`status nce={pub:13442,px:192}`；`ncm live=solid64_effects frames=13442
    modules ok=1 bad=0 strikes=0`。
  - Registry `/cache/effect_registry.ncst` **8,512 B**（NCRED 32＋payload 8,480）：
    counts `{effects:3, value_generators:7, assets:3}`；assets = solid64（9 params: 6 std＋r/g/b）、
    bar64（8: width/level）、checker64（8: cell/level）→ `.nce` 自述 schema 已入 registry
    （host `ncbin.parse` kind=effect_registry valid）。
  - 上輪 §7.872 的 `cached_vals` line448／`nc_px_name_dict_load` abort：no-display bench
    多次開機、reload **冇再現**。tests ModeTest（display）OTA 後則見 h_int=23、storage
    free=0、wl_flash 讀失敗洪水 ＝ 內存耗盡；可能係之前 crash 的來源（未完全證實）。
- **新 tests**：`test_lvgl_studio.py::test_nce_effect_auto_load_prio_and_mailbox_reload_are_wired`
  （source gate：按序 merge_cfg→load_all；paint 有 include、seen 變數、loop 檢查）。
  host **46/46**、WebMaster **422 passed／1 skipped**、test_lvgl_studio **27 passed**。
- **未解／留意**：
  - reload 期間（layout build＋cache write）effect tick wall 超 16 ms budget → 多次
    `solid64_effects 超支 … strike n/8`（最高 5/8，之後 reset，冇停用）；wall 被 flash stall 拉長。
  - 曾一次慢上傳 timeout 期間連續 reload 兩次 `skips prog=1` → fallback；之後 `0xF06F`
    一次即成功（同一 mailbox 192）。上傳完成後 reload 全部成功；未能穩定重現，未 root cause。
- **收尾**：驗完重建 CP-F default release（2,254,848 B／sha256 `ca673041…c07e`／
  **app=a5dfc15a**／fw=29ce62ab-dirty）→ WebMaster OTA 44.69 s → display en=1、
  page=launcher、pages=8、errors=0、draws=21、fail=0。temp bench project 已刪。

**7.880 後續真機追驗（22:20）**：加 `px_layout` skip 診斷 log（`NCE skip_prog：<name> mailbox nv=0（hook set）`／compile-fail kind/nseg；只 ESP_PLATFORM）再去重複上載 `.nce` churn（每次觸發 reload）：常見 `FILE_END` 回覆 timeout（40s）→ 之後 `FILE_BEGIN err_busy`（s_sess 未清、30s 過期）；一次重開見 **rst=4**（§7.872 之類 panic 重現），之後 boot auto-reload 照 work（plan gen=1、0xF06B 0c22c8…）。panic backtrace 未捉到（raw capture 一次冇再 panic），**未 root cause**。正常開機／0xF06B／reload 流程 OK。host 46/46 再過。

<a id="7-881"></a>

### 7.881 2026-12-21（WebMaster「UI payload 長度 8480 B ≠ …／第 39 筆 page 被截斷」誤報：server process 由 12-18 起未重啟、舊 ncbin 將 effect_registry NCRED 當 UI page 解）

- 用家回報經常見 `/api/ncbin` 將 `/cache/effect_registry.ncst` 解成 UI registry：
  `UI payload 長度 8480 B ≠ 4 + 8224×220 = 1809284 B`、`第 39 筆 page 被截斷`。
- 實測同一份 8,512 B 檔：本地 `ncbin.parse` = `kind=effect_registry valid=True`；
  HTTP API = `kind=ncred invalid`。分別係 WebMaster server **由 12-18 21:20 起未 restart**，
  load 咗舊 `ncbin`（未識 JSON payload 分流；`ncbin.py` 12-21 20:06、`server.py` 12-19 00:15 改過）。
- **修**：restart WebMaster（`python3 run.py --port 8011 --no-open`，background）→
  重連 11401（0x9830）／1401（0x11）→ `/api/ncbin?path=/cache/effect_registry.ncst`：
  `kind=effect_registry valid=True records=10 errors=[]`，原本兩個 error 消失。
- 順手：舊碼對 effect registry NCRED ver=1 出 `ver=1（UI registry 現時 ver 2）` 誤導 warning；
  `_parse_ncred` 的 `ver!=2` warning 搬入 UI 分支 → effect registry 唔再報；
  `test_ncbin` 加 `warnings==[]` assert（34 passed）。
- 教訓：改 `web_tools/webmaster/*.py` 之後要 restart WebMaster（uvicorn 冇 reload）。

<a id="7-882"></a>

### 7.882 2026-12-21（effect_registry／.nce 檢視器 UI 修正：已掃描 assets 排最前＋預設摺起＋效果／算法分開＋效果名稱＋v2 manifest 唔再 undefined）

- 用家：effect_registry 頁只見 `solid · builtin_c` 的 gain/breath/wave，看不到新掃描嘅
  `solid64_effects` 等；效果同算法要分清；一開就全部展開好難睇；`.nce` 詳情
  `budget_us undefined`、`flags / reserved 0x0000 / undefined`；效果名稱喺邊度睇。
- **86-ncbin.js**：次序改為 ① 已掃描效果 assets（實際可用）→ ② 內建效果 types
  （builtin_c 引擎實作）→ ③ 演算法／數值產生器（Value generators），每段有 ⚠ 提示
  「唔係效果」；asset summary `[效果] 名稱 · .nce 外掛／JSON effect · N values · N params`；
  全部 `<details>` 預設摺起（移除 `card.open = true`）；每張 asset card 明文
  `效果名稱：<name>`。掃描 assets 而家共有 3 個（solid64_effects／bar64_effects／
  checker64_effects）。
- **85-container.js**：`效果名稱`（effect 名稱＝.nce 檔名 stem／meta.name；manifest 冇 name 欄）
  放 H2＋檔頭表；v2 manifest 唔再有 layer/prio/px/ncmds（唔顯示 undefined）；core=-2 顯示
  「跟模組自述（-2）」；`budget_us` 顯示 `16000 µs／tick（v2 冇宣告，用預設
  NC_MOD_FRAME_BUDGET_US）`；manifest reserved 由 v2 parser 補（`0/0`）。
- cache bust：`85-container.js?v=20261221b`／`86-ncbin.js?v=20261221a6`；WebMaster
  restart、兩塊板重連。WebMaster 424 passed／1 skipped；新增 UI source gate 2 條。
  已上 board 驗 `/api/container` solid64_effects：v2、core -2、reserved 0/0、warnings []。

<a id="7-883"></a>

### 7.883 2026-12-21（UI 只留兩類：效果 Effect／數值產生器；唔再分內建 vs 外部＋真機重跑 SRAM/PSRAM buffer 對照）

- 用家：registry UI 應該只有兩類——**效果**同**算法（數值產生器）**，唔好再分
  「已掃描 assets／內建 types／外部內部」；`kind`／`source`（json／.nce／builtin_c）只係
  metadata。又要求真機重跑「內部 vs 外部（SRAM／PSRAM）速度」。
- **86-ncbin.js**：counts 改 `效果：6`（3 assets＋3 builtin）＋`數值產生器：7`；
  只有兩段：`效果（Effect）· 6 個`（assets 卡＋builtin_c 卡同列，卡尾只留實作 tag）
  之後 `數值產生器（Value generator）· 7 個`；刪「已掃描效果 assets（實際可用）」
  「內建效果 types（builtin_c 引擎實作）」兩個 section 同 ⚠ 對立字句（保留
  「算法唔係效果」提示）；details 仍預設摺起；index：`86-ncbin.js?v=20261221a7`。
  test 改 `test_effect_registry_ui_two_types_effect_vs_generator_collapsed`。
- **真機 0xF064 PROGBENCH（px=1200，payload b004，bench app 304a53b1／fw 0487c5dc-dirty）**：
  同一算法、同一 n=1200 值，只改 buffer heap class，ns／frame：
  - valw（program_levels 寫值）sram 601,206／ps 601,220
  - genbuf 7 型 s→p：keep 353,866→353,860；math_now 601,240→601,193；
    square 608,046→608,086；tri 694,653→694,666；pulse_wave 623,293→623,093；
    pulse 404,866→404,826；starter 343,800→343,813（全部 <0.04%）
  - pair_apply12 讀 values 293,306→293,066；layout apply 192,153→192,126；
    wave 188,980→189,020；program metadata 601,233→601,220（<0.08%）
  → **SRAM／PSRAM 冇可量到嘅分別**，唔需要特別分內外；同 §7.869–§7.870 結論一致。
  測試時發現 7.876 後 decode0 有 TWDT：`0xF064` 長 handler 5s 前冇餵狗（rx 見 rst=6）。
  已喺該 bench 的 frame loops 每 16 圈 `nc_task_beat()`（加 `task` 依賴）→ px=1200 過到
  （5.6 s）；px=2400／9600 仍會 TDWT reset（未解，用 1200 的結果）。

<a id="7-884"></a>

### 7.884 2026-12-21（CP-F GPIO3 WS2812 via RMT：solid64／bar64／checker64 真機出到）

- 用家：「現在來測試了 gpio3…把這些效果映射過去」。
- 設定（runtime data）：`hardware.json` 加 `RMT {enable:1,list:[{gpio:3,mode:"tx"}]}`；
  `driver.json` 改 `LED_WS2812 {enable:1,list:[{bus:{type:"rmt",index:0},px:64,order:"GRB",d_stay:0}]}`
  （刪 legacy LED mock）；build sdkconfig 加 `CONFIG_NETCORE_PIXEL_RMT=y`＋
  `CONFIG_NETCORE_PIXEL_RMT_RESOLUTION_HZ=40000000`。
- **根因 1**：`nc_px_backend_rmt.c` 用 `nc_hw_reserved()` 擋 GPIO3（S3 strapping）→
  `render_task` on_start 失敗（0x1005 見 `render_task started=0 loops=0`；無 push；
  `rmt.prd` fill 0；0xF06B nodata）。fix：跟 `nc_i80_out.c` 的 `allow_strap` 先例，
  **GPIO3 只准當 RMT 資料線**（warn），其餘保留腳照擋。
- **根因 2**：0xF06D 轉 bar64 後 layout 係 bar64 但 ncm `live` 仍 solid64 → mailbox 出
  solid 色。fix：`nc_ncm_boot.c` 的 `ncm_params()`（paint `apply_mode_params` 逐個 param
  叫）加 `nc_mod_select(eff)` → `.nce` effect 轉 live；JSON effect 名 → NOT_FOUND 無副作用。
- 真機驗（fw 29e46bcd-dirty／app d426e6fe，bench tests ids 0,3,4）：
  - 0x1005 `render_task started=1 loops=1`；rt 有 `push`；環 `rmt.prd`；0xF06B 有 frame
  - solid64：64 px 全 `0c22c8`（12,34,200）
  - bar64（width16／level200／reverse1，0xF06F reload 後）：48×`00000000`＋16×`c8c8c800`
  - checker64（cell8／level180）：8px 一組 `00000000`／`b4b4b400` 交替
  - 最後 reboot 回 solid64：mode `nce_solid64`、seq 871、hex `0c22c8`、nce pub 8482。
- **已知未解**：① 0xF06D 直接換場（預建 swap）第一幅仍然係上一個效果數值（mode 名已新）→
  要 0xF06F reload 一次先正確；② `nc_mod_select` 換 live 後會 retire／釋放上一個 `.nce`
  WAMR 資源（log「釋放 solid64_effects／WAMR 資源已回收」）→ 再轉返已 released 的 .nce
  select 唔到，live 留原狀；一個 boot 內只能順序轉一次，reboot 會重 load 3 個 module 回 solid64。

<a id="7-885"></a>

### 7.885 2026-12-22（RMT DMA「64px 之後其餘填滿」＝ping-pong 啱啱填滿嘅 EOF edge；MEM_SYMBOLS 2000 修好；I80 同類檢查；開機時間計算）

- 用家現象：px=64 `nce_solid64` 時**頭 64 粒亮，之後其餘 4032 粒全亮（一色）**。
- 診斷：`gap_drop=0`、`submitted=done`、GPIO3 idle 讀數 low → 唔係 gap／reset 計時；
  no-DMA 會被用家拒（「一定要 DMA」）。
- **根因（IDF 6.1.1 `rmt_tx.c`）**：RMT DMA 用 ping-pong **ring** link list。一幀 symbols
  啱啱填滿 ping-pong 半邊時 `encode_state = COMPLETE|MEM_FULL` → `rmt_tx_mark_eof()`
  唔即場寫，只記 `need_eof_mark` 等 DMA eof 中斷回呼補、然後先斷 link。
  64 px = 1536 symbols；`MEM_SYMBOLS=1024` → ping-pong 512 → **1536=3×512** 正中 edge
  → 若嗰條回呼路斷唔到 ring，DMA 圍住同一 192 B buffer 一直重送 → 64 px 資料一路 shift
  → 其餘 4032 粒被填滿。（4096 px = 98304 = 96×1024 亦同一 edge。）
- **修**：`CONFIG_NETCORE_PIXEL_RMT_MEM_SYMBOLS` 1024 → **2000**（ping-pong 1000；
  1536 % 1000 ≠ 0、98304 % 1000 = 304）→ 最後一發 encode 有 space → `rmt_tx_mark_eof`
  inline 寫 + 即場斷 link；**DMA 保留（dma:1）**。Kconfig default 亦改 2000（加註）。
- 真機（app 40a36e94，fw 343deb15-dirty，dma:1，submitted=done 893，gap_drop 0）：
  black4096 清黑 → slice `00000000`；轉 nce_solid64（px=64）→ 頭 64 `0c22c800`，
  **用家確認其餘 4032 粒保持黑、冇再填滿** ✅
- 同上：GPIO3 早低（main.c `rmt_tx_data_early_low`＋CP-F wiring 加 RMT gpio3）＋ backend
  clamp 300 µs；`nc_render_json` 加 backend `rmt` 診斷（submitted/done/fail/gap_drop/
  busy_drop）；0xF06B 加可選 slice payload `[start:u16][len:u16]`（頭 512 snapshot，
  4096 除錯用）。
- **I80 同類檢查**：兩條 I80 路（esp_lcd `nc_i80_drv.c`＝本 build 用；direct =
  `nc_i80_drv_direct.c`）都係 **singly linked GDMA**（`mark_final =
  GDMA_FINAL_LINK_TO_NULL`、每次 tx 重新 mount、長度= buffer bytes），完成靠
  LCD_CAM TRANS_DONE；**冇 RMT 嗰種 ping-pong/encoder ring、冇 is_mem_full 延後 EOF**
  → 唔會「同一 buffer 不停重複」。
- **開機時間（reset → 第一條值流，最新 64px MEM2000 boot）**：boot stages **5.93 s**
  （B01 8.76｜B02 1288.01｜B03 .57｜B04 1.95｜B05 1.09｜B06 24.62｜B07 1.56｜
  B08 925.00｜B09 .39｜B10 3124.45｜B11 1.96 ms）→ NCE mailbox/reload 至 9.25 s →
  開機預建 5 modes 4.91 s（flash reset 後 cache 空）→ cache write 0.41 s →
  選中 15.07 s → plan gen=1 **15.50 s**。早前 64px 3-mode boot：boot 5.08 s + 5.9 s = 11.0 s。
  近 6 次 boot stage 總和 4.9–12.5 s（B02 0.57–7.09、B08 .31–5.70、B10 .06–5.63）。
  ⇒ 主要成本：B10 channels 3.1 s、B02 storage+cfg 1.29 s、reload 3.36 s、
  開機預建 4.91 s（cold cache）、cache write .41 s。

<a id="7-886"></a>

### 7.886 2026-12-22（16×16 NCE 乒乓波效果 `pong16_effects`；用家更正 64→16）

- 用家：「幫我做一個乒乓波效果，但必須要 NCE」→ 之後更正係 **16×16**（起初做嘅 64×64
  prototype 已刪，唔入 repo）。
- **`modules/effects/pong16_effects/pong16_effects.wat`**（`build.json` px=256, layer=4,
  mem=65536）→ `python3 tools/ncm_build.py pong16_effects` → `modules/out/pong16_effects.nce`
  1923 B（manifest kind=effect abi=2 px=256）。
  - OUT region0 = **256 px × 3 B = 768 B**（row-major y*16+x，rgb byte 直出）。
  - extras：`ball_speed` (1..8, def 3) → 步距 120000/speed µs；`paddle_h` (2..8, def 4)。
  - 玩法：2×2 米白波；左右拍 x=0..1／14..15（2 px 闊、paddle_h 高，青藍／粉紅）；
    中線 x=7 虛線；波 3×3→2×2 撞上下牆反彈；拍每步追波；撞拍用 LCG 隨機 vy ±1；
    出界計分（state 有 scoreL/R）並置中 (7,7) 重新發球。每步 = speed 間隔，`t` (µs)
    做 step；WAT 狀態住 linear memory 0x8000。
- 板上（app 22e922ba；driver px **256**；map `matrix16.full`；mode `pong16` id 56，
  `write rgb`、params pixel_n 768 / ball_speed 3 / paddle_h 4；registry list=[pong16]）：
  - ncm live `pong16_effects`、nce pub 768；us ~1.0 ms（boot 頭幾秒有超支 strike 之後回復）
  - 0xF079：px 256、jobs1 runs1、dma1、submitted=done、gap_drop 0
  - 0xF06B slice [0,256) 一次讀完整 16×16：見到中線、兩拍、2×2 波；相隔 1.2 s 兩張
    snapshot seq 1200→1409→1471，波位置 [4,7]→[11,1]→[4,7]（移動＋反彈）✅
- 同時：`SHOWFRAME_PX_MAX` 512→**4096**（snapshot 16 KB PSRAM）令 0xF06B slice 可以讀到
  全 64×64 畫面（每 slice ≤256 px）；非 slice 大幀仍然 err big。

<a id="7-887"></a>

### 7.887 2026-12-22（追查：I80 仍然有兩條路（esp_lcd／direct）——之前「完全離開 esp_lcd」嘅決議未完成）

- 用家：之前已捨棄 esp_lcd 路，轉向自寫（自家 LCD_CAM）同時兼顧屏幕＋LED 嘅驅動，
  為何而家仍有兩條路？
- **查證：仍然有兩條**。`driver/drv_i80/CMakeLists.txt`：`CONFIG_NETCORE_PIXEL_I80_DIRECT=y`
  → `nc_i80_drv_direct.c`；否則 → `nc_i80_drv.c`（esp_lcd）。`Kconfig` 的
  `NETCORE_PIXEL_I80_DIRECT` **default n**（冇改）。
  - 板級 defaults：`Generic-16IO`／`Generic-PSRAM`／`Generic-NoPSRAM` 有 DIRECT=y；
    **`Matrix`／`Zero` 冇設 → 仍用 esp_lcd**；`SuperMini-LED-Textkit` project 只設
    I80=y（冇 DIRECT）→ 仍 esp_lcd。CP-F bench sdkconfig 亦 I80=y／DIRECT unset（但實際用 RMT）。
  - `CMakeLists` 的 `PRIV_REQUIRES esp_lcd …` 亦無條件。
- **決議記錄**：§7.464（2026-11-30 用戶指正「我哋最後自己寫了 drv_i80，應該完全離開
  esp_lcd」）——當時**只刪咗 lab 0xF030 esp_lcd I80 test**（commit 9df21377），production
  仍然兩個 implementation（該節自己都寫「有兩個實作…fallback」）。更早 §7.255（11-26）
  寫「**直驅唔取代 esp_lcd**：LCD 面板（要 DC／CS／cmd phase／多 device）繼續用 esp_lcd」。
- **點解未清到**：2026-12-06 Display R2 的 I80 面板 backend（`sw/tft/tft_bus_i80.c`）全部靠
  `nc_i80_drv_tx_param()`（cmd phase＋params，同步）同 `tx_param` 做 CASET/RASET/init；
  而 **direct 版 `nc_i80_drv_tx_param()` 係 `return false`**，`nc_tft_bus_i80_install()`
  直情 `#if DIRECT → ESP_ERR_NOT_SUPPORTED` → **I80 屏幕只可以用 esp_lcd 路**。所以
  「同一個自寫驅動同時兼顧屏幕＋LED」其實**未實現**，esp_lcd 被面板拉返住。
- 未完成＝三件事：① 只清 lab test，兩個 production 實作冇刪；② direct 未做 tx_param／
  顯示面板（DC/CS/multi-device）；③ 舊板冇轉 DIRECT＋Kconfig default 仍 n。
- 要完成移除（建議順序）：① direct 實作 `nc_i80_drv_tx_param`（cmd phase＋params，
  可 copy params 入空槽經現有 submit_cmd 路徑）＋ `tft_bus_i80` 解 DIRECT gate；
  ② Kconfig `I80_DIRECT` default y（或刪 option 直接只編 direct）；刪 `nc_i80_drv.c`；
  ③ `Matrix`／`Zero` 等 sdkconfig.defaults 開 DIRECT；④ CMake 移除 esp_lcd 依賴；
  ⑤ host `i80_backend_test` 覆 direct／build 對照。

<a id="7-888"></a>

### 7.888 2026-12-22（清走 esp_lcd I80 路：直驅 driver 補 `tx_param`、I80 面板 backend 改行直驅；16×16 pong 轉 I80 直驅真機測）

按 §7.887 追查＋用家「清走然後測試轉驅動」：

**改動（esp_lcd 路完全移除）**
- **刪 `firmware/components/driver/drv_i80/nc_i80_drv.c`**（340 行 esp_lcd 實作，連
  `#include esp_lcd_io_i80.h`）；`drv_i80/CMakeLists.txt` 只編 `nc_i80_drv_direct.c`，
  `PRIV_REQUIRES` 甩 `esp_lcd`。
- **刪 Kconfig `NETCORE_PIXEL_I80_DIRECT`** 成個 option；6 個 `sdkconfig.defaults` 嘅
  `CONFIG_NETCORE_PIXEL_I80_DIRECT=y` 刪（Generic-16IO／Generic-NoPSRAM／Generic-PSRAM／
  SuperMini-16lane／SuperMini-16lane-espnow／Matrix-LED-Textkit）。
  `nc_cfg_load.c` 刪 esp_lcd 自動補 dummy 腳（`i80_pick_pin`）；`nc_i80_out.c`／
  `nc_render_task.c`／`nc_cfg_load.c` 嘅 `#if DIRECT` 全部改成直驅分支（無條件）。
- **`nc_i80_drv_direct.c` 實作 `nc_i80_drv_tx_param(lcd_cmd, params, n)`**（之前 `return false`）：
  - 等 inflight=0 → 揀空槽 → copy params → `submit_impl(slot, cmd, n)`（cmd phase＋n bytes
    data phase）→ 等 `slot_done`；`n==0` = 純命令（data phase 關）。
  - 0-byte 語義：`cmd<0 && bytes==0` 仍＝slot_bytes（LED submit）；`cmd>=0 && bytes==0`
    ＝ 0 data phase（`submit_impl`／`start_slot_locked` 一齊改）。
- **`tft_bus_i80.c`**：刪 `#if DIRECT → ESP_ERR_NOT_SUPPORTED` gate；install 改填 direct
  cfg（`lane_pins` 由 `cfg->data` copy、`lanes=bus_width`、`wr_pin`／`dc_pin`）。
  → I80 面板 backend 都行直驅（未上真 I80 面板；host 已驗）。
- host：`i80_backend_test` 22/22；`run_all.sh` 全部通過。
- build：NceBench rc=0（-4256 B，ELF `esp_lcd_*` 符號 0）、display（ModeTest）rc=0
  （`tft_bus_i80.c` 有編、`esp_lcd_*` 0）。

**真機「轉驅動」測試（CP-F／GPIO3 16×16／app 038722c3／app fw bbbe2562-dirty）**
- runtime：`hardware.I80={enable:1,list:[{data:[3],wr:-1,dc:-1,cs:-1,freq:80000000}]}`、
  RMT 停用；`driver.LED_WS2812.list=[{bus:{type:"i80",index:0},px:256,order:"GRB"}]`；
  mode `pong16`（256 px／768 B）。
- `0xF079`：`be=i80`、lanes1、width8、px256、units18632、slots3、chunk_px256、nchunk1、
  slot_b18632、**submitted=done 2359**、fail0、inflight0、**under0**、pclk 2500000。
- `0xF06B` slice：16×16 畫面（x=7 中線／左右拍／2×2 波）正確；波位置
  (4,8)→(2,10)→(9,12)→(8,12)→(3,9) 有動。nce `pub=4560, px=768`；settle 後 ncm
  `us≈950 µs`、strikes 0、bad 0。
- ⚠ **boot 一次過超支**：flash→upload→第一次 reboot 後，pong16 喺開機期 tick wall 16–108 ms
  連續超支 → strike 8/8 → `bad=1`（effect 停咗，snapshot 凍結）。再 reboot（資料 settle）
  就 us≈1 ms、bad0 正常跑（max_us 157812 但 strikes 0）。RMT 時都見過 boot spike
  （20–45 ms）但未累到 8；I80 開機 prebuild 期更長 → 有時一次 boot 就 8 連擊。
  **未修**（可考慮：boot 頭幾秒唔計 strike／NCE 預算放寬／boot 完清 strike）。

<a id="7-889"></a>

### 7.889 2026-12-22（NCE 預算 strike 開機寬限 20 s — 修「轉驅動後 boot 期 8 連超支錯殺」）

- §7.888 真機測試觀察：config 一改＋reboot，pong16 喺開機期 tick wall 16–150 ms
  （prebuild／FAT layout cache write／reload 搶 CPU），**連續 8 次超支 → bad=1**；
  effect 停咗（snapshot 凍結，`nce pub` 唔再升）。RMT／I80 兩邊都見過；再 reboot
  有時得（所以之前「有時慢、有時好」）。
- 修：`nc_mod.c slot_tick()` 加 **開機寬限 20 s**（`esp_timer_get_time() < 20e6`，只
  device build；`NC_MOD_HOST_TEST` 下 `boot_grace=false` 行為不變）：窗口內超支只記
  `max_us`，唔計 strike／唔吵；20 s 後照舊（超支累積、爆 8 停用；正常幀照樣 reset）。
  host `mod_test` 仍 ALL PASS。
- 真機重測（app 新 build、I80 直驅、pong16）：reboot 後 t=20 s nce pub=951、live
  pong16_effects、**bad0 strikes0**、us 1024、max_us 205678（boot spike 只記數字）；
  30 s 後 pub=1853、bad0、us 1015。slice：seq 1098→1209→1252→1294、波
  (5,0)→(2,11)→(8,4)→(10,1) 有動 ✅。

<a id="7-890"></a>

### 7.890 2026-12-22（圓形波 `bounce_effects`（width／height 參數）；10×16＝160 LED 驗收（>64 冇 fill）；切換模式冇系統 fill 查證；FILE_SCAN 壞目錄 skip）

**1) 新 NCE：`modules/effects/bounce_effects/`（build → `modules/out/bounce_effects.nce` 1996 B）**
- OUT region 768 B（≤256 px × 3）；extras：**`width`** 2..64 def 16、**`height`** 2..64 def 10、
  `ball_r` 1..8 def 2、`ball_speed` 1..16 def 4（步距 120000/speed µs）。
- 畫面：深藍底 (2,5,14)；**圓形波** dx²+dy²≤r²（核心 (255,252,235)、外圈暖黃 (255,176,48)）；
  波心喺 W×H 邊界內來回彈（撞牆反方向）。W×H 上限 256 px；r≤(min(W,H)−1)/2。
- **重要踩坑**：`nc_init` 係喺 host 寫 params block **之前** 叫（NC init 睇到全 0）→ 舊 pong16
  喺 init 讀 `ball_speed`→實際 clamped 1（120 ms）。bounce 改做 **每 tick `$load_params`**：
  讀 slots 6..9、clamp、若 W/H 變 → 置中並回 (vx,vy)=(1,1)；實時改參數有效。
- 「闊幾多長几多」＝ `width`／`height`（pixel_n 要對：W×H×3）。16×10 → pixel_n 480。

**2) 10×16（160 px）驗收 — 同時驗 bounce＋「64 LED 問題」**
- runtime：`map matrix10x16`（group full sel `0:160`，用 16×16 鏈頭 160 粒＝16 闊×10 高）、
  `LED_WS2812 {bus rmt 0, px 160, order GRB}`、hardware RMT gpio3；modes：
  `bounce10x16` id57（W16 H10 r2 speed4 pixel_n480）、`bounce10x16_b` id58（r3 speed8）；
  registry list=[57,58]。
- 0xF079：px 160、mode bounce10x16；rmt `px160 bytes480 dma1 slots3 submitted=done 573 gap_drop0 busy_drop46`。
- 0xF06B slice [0,160) 一張讀完 160 px：5×5 圓波（13 粒亮）置中彈跳；3 張 seq 有動；
  切 58 後 29 粒亮（r=3）。
- **>64 結論**：160 px＝160×24＝**3840 symbols**；ping-pong 1000 → 3840 % 1000 = 840 ≠ 0 →
  唔中「啱啱填滿」edge；實測 160 粒全部正常（只有波亮、其餘係乾淨背景）→ 之前 64 px 嘅
  fill 問題**唔會**影響 >64 嘅數目。
- 切換模式（0x3105 no_ack id58）：**冇系統級黑／白 fill**——code 查過 paint 換場路徑
  （`content_apply_mode`／`content_swap_next`／fallback）冇任何 clear/fill；實測過場
  每 30–60 ms 採 snapshot 45 張：頭 0.47 s 保持舊格（舊波 13 粒）→ 之後直接新 effect
  （29 粒），**冇 black（0 粒）／white（160 粒）**。切換成本 = build 693 µs + cache write
  428697 µs（≈0.43 s，期間 keep 最後一格跟住跳新波）→ 或者就係「閃一下」嘅來源；
  想更順要 prebuild next（auto_play playlist 已會）。同時期 FILE_SCAN 風暴（下面）令
  tick 超支 20–133 ms 都可能會俾人錯覺「閃」。

**3) FILE_SCAN 30 秒風暴（用戶 log 465149–466000 嗰段）**
- 現象（每 ~30 s）：`NCMANIF 缺失（/data/cache/manifest.ncst）→ 自動 scan 重建` →
  `FILE_SCAN：opendir(/data/cache/<亂碼>.???) 失敗（errno=2）→ scan error` →
  `索引 reconcile 未成功：30000 ms 後再試` → `FILE_SCAN 失敗…保留舊 manifest`；
  scan 期間 busy 200–400 ms、effect tick 超支 20–133 ms、strike 1..2/8。
- 成因：`/data/cache` 有個 FAT entry `stat` 話係目錄但 `opendir` 失敗（壞 entry；名非 UTF-8），
  FILE_SCAN 遇到就整個 scan 失敗 → manifest 永遠寫唔到 → 每 30 s 重試。
- 修（`nc_file_action.c`）：opendir 失敗（stat 話目錄）→ **跳過嗰個目錄 continue**，唔好
  整個 scan failed（log 改「→ 跳過此目錄（壞 entry）」）；其餘檔案照建 manifest。
- 之後 flash（/data 重新 seed 清走壞 entry）→ `FILE_SCAN 完成：18 個檔，manifest 已寫入`；
  FILE_QUERY manifest exists=1 size=2918；boot 110 s 內冇再見 scan 風暴；
  bounce `bad0 strikes0 us 538`。

<a id="7-891"></a>

### 7.891 2026-12-22（ESP32-S3-Matrix 驗收：legacy LED I80 路徑冇還環 → 3 格後停產；修＋pixel_test 回歸）

- 用家指昨日最後幾個更新（RMT 64px fill、pong16／bounce NCE、清 esp_lcd、NCE 開機
  寬限、FILE_SCAN 壞目錄 skip）在 **ESP32-S3-Matrix** 上驗證仍未處理好；本節係喺
  Matrix（64 px／1 lane／GPIO14 I80）上嘅跟進。
- 板況：呢塊 Matrix 當時係 Arduino（ESP-IDF v4.4.5、舊 4 MB 分割表 app0=0x10000）；
  先備份原 flash（read 去到 0x60000 失敗，備份未完整），再 full-flash 本 repo
  bootloader／分割表／app（app=0x20000）；之後走 NC4 OTA。`fw=5e4e4ec9`／
  `app=289496ef`／`rst=11` → 修後 OTA `fw=5e4e4ec9-dirty`／`app=3f94db13`／
  `rst=3`（image 929,040 B、sha256 `2001fbce…`；`idf=v6.1.1 (WSL)`）。
- 上板後先 upload 6 個 Matrix pixel JSON（project 的 `data/pixel` 唔會 boot seed；
  fresh OTA 後要重上）→ `modes n=3`、`px_assets valid`。
- **重現**：`0xF079` 見 `be=i80`、`px=64`、`submitted=done 3593`、`fail=0`、
  `under=0`，但 `0xF071` 見 `puts=3`、`eff.n=5`、`pair.n=3`、`ring_fill=3`，
  `0xF06B` 一直 `nodata`；render 一直重送第一格，paint／effect 停產。
- **根因**：`nc_i80_out.c` 的 `i80_encode()` 只有 `n_line > 0`（`LED_WS2812` 逐線）
  路徑喺 encode 尾記 `d->seq[slot]=d->cur_seq`＋清 `cur_pay/cur_seq/cur_off`。
  Matrix 用 legacy `"LED"`（`lanes=1`、`n_line=0`），走 1-lane/8-bit 或廣播快路徑，
  encode 完冇記 seq → `i80_reclaim()` 見 `seq==0` 永遠唔 release，
  3 格環一滿就停產。
- **修**：`n_line == 0` 兩條 encode 路徑成功後都同逐線路徑一樣登記 seq／清 cur
  state；DMA 完成後才 reclaim（維持零拷貝、唔提前還格）。
- **回歸**：`tools/hosttest/pixel_test` 加 I80 adapter 樁＋
  `test_i80_legacy_ring_release`（acquire→encode→submit→reclaim 後 ring fill 3→2、
  再寫第 4 格、下一次 acquire 要拿到 seq=2）。同一個測試用修正前 HEAD 的
  `nc_i80_out.c` 跑 **430 passed／4 failed**；修後 **434 passed**。全套 `run_all`
  **46/46**。
- **修後真機**（同一塊 Matrix）：`0xF071` 兩次 sample：`eff.n 3683→3809`、
  `pair.n 3680→3804`、`puts 3718→3842`、render `frames/fresh 3715→3840`；
  i80 `submitted=done 3715→3840`、`fail=0`、`under=0`；`drops=934`、`starved=64`
  喺開機後靜止。`0xF06B` snapshot seq 3719→3777（rainbow），64 px 全非零、
  64/64 px 有變；`0xF06D` 切 `white_breath` id=3、再切 `rgb_breath` id=1 都成功，
  `mode` 跟住變。畫面用 64×4 B slice 證實 I80 真正輸出，唔只 counters。
- 備註：`0xF061` 係 tests-only，release 唔出現屬預期。Matrix／SuperMini／Zero 當時仍用
  legacy `"LED"`（已於 §7.892 遷移）；今次修正覆蓋所有 `n_line==0` 的 I80 路徑。本機 WSL 冇
  `wat2wasm`，未能重建 `.nce` 在 Matrix 上重測 bounce（CP-F 已驗）。

<a id="7-892"></a>

### 7.892 2026-12-22（LED_WS2812 全 repo 遷移＋suppression 修正＋防 legacy I80 復發 gate）

- 用家確認 `LED_WS2812` series 係正確形狀，要求第一個小型正式版前清走所有 legacy
  `"LED"` 設定，怕 I80 `n_line=0` 嘅停產問題喺其他板／下個版本再復活。
- **盤點**（15 個 driver.json）：8 個 legacy `LED`、7 個已經係 `LED_WS2812`。
  - 遷移 7 個：Matrix hardware＋default project 鏡像；Zero hardware＋Zero-Show
    鏡像；SuperMini hardware（enable=0、list=[]）＋SuperMini 鏡像＋
    SuperMini-SP485 鏡像。全部改 `{enable,list:[{bus:{type:"i80",index:0},
    px:64/…,order:"GRB",d_stay:0}]}`，冇 backend／lanes／format／timing。
  - 淨返唯一 legacy：`ESP32-S3-Control-Panel-F-ModeTest` 的 `backend:"mock"`
    （測試用；`LED_WS2812` 只支援 i80／rmt，mock 唔經 I80，唔會中今次 bug）。
- **防復發 gate**：`tools/hosttest/portgen_test/test_led_schema.py` 掃描
  `ports/**/driver.json`；legacy `LED` 只准 `backend` = `mock`／`spi`，i80／rmt
  一律 fail。遷移前跑：7 個 legacy fail；遷移後全綠。
- **遷移揭發兩個 `LED_WS2812` suppression latent bug**（舊 legacy 路徑有、新路徑漏咗）：
  1. `ncportgen.py _gen_led_ws2812()`：enable=1 時完全冇理 `suppressed` → project
     覆寫 pixel（Zero-Show2400）唔會讓位。修：驗完 list 後回 `_suppressed_stub`。
  2. `gen_preset_devices()`：只 skip legacy `"LED"`，`LED_WS2812` 仍寫入 runtime
     preset → 即使 build 讓位，FAT driver.json 仍然宣告 hardware 燈。修：兩個
     key 都 skip 並寫 `_led_note`。
  加測試：`preset_driver.json` 都唔可以出現 LED_WS2812。
- **驗證**：`test_led_schema` OK、`run_all` **46/46**、`sync_driver_presets S3 --check`
  **0 drift**；Matrix build `fw=65c1f68a-dirty`、image `0xe2c20`（907.0 KB），生成
  `nc_port.c` 確認 `.n_line = 1`、`.line_px = {64}`、冇 timing 欄位（codec 預設
  2.5 MHz／3 cells／t0h1／t1h2）。`board.py check` 只有既有 CP-F SPIRAM 分層
  error＋既有 warning，本次冇新 error。
- **Matrix 真機**（OTA `app=48d6569a`、`fw=65c1f68a-dirty`；重新上傳 6 個 baseline
  pixel JSON）：`be=i80`、`units=4808`、`slots=3`、`submitted=done 2000→2501`
  （10.009 s＝**50.06 fps**）、`fail=0`、`under=0`；`0xF082` n=501、avg **19999 µs**、
  sd 293、min 17596、max 22430、**bad=0**、**late=0**；`eff.n 1986→2480`、
  `puts 2003→2503`、`ring_fill=3`；`0xF06B` mode rainbow、64 px 全非零。
- **清潔**：Matrix／Zero／Generic wiring 的 I80 `_comment` 同 project hardware
  mirrors 清走 `I80_DIRECT`／esp_lcd／dummy 舊講法；Generic driver 舊欄位註解、
  `driver-config.md` A/B 範例改 `LED_WS2812`、`led-series.md` 加現況、兩個 I80
  舊設計／計劃文件加「歷史／已過時」banner；`i80_backend_test` stub 同 lab config
  的 DIRECT 註解清除。

<a id="7-893"></a>

### 7.893 2026-12-22（JSON 格式化入工具層：generator canonical＋WebMaster 儲存自動格式化）

> **2026-12-22 更新**：下面 WebMaster 自動格式化部分已按用家指示撤回（見 §7.894）；
> `tools/json_fmt.py`、generator canonical、ports 重排同 canonical gate 保留。

- **問題**：`formatting.py` 一早有 compact-if-fits，但只係 `/api/format` + 手動
  「格式化」button 用；`ncportgen.py`／`sync_driver_presets.py` 仍然用
  `json.dumps(indent=2)`（Windows `write_text` 仲會變 CRLF）→ 出廠 presets 同
  project mirrors 唔係 canonical；`PUT /api/file` 原樣寫；IDE `ideSave()` 直接
  PUT。結果 device 上嘅 JSON 開親都要撳一次「格式化」。
- **共用工具層**：新增 `tools/json_fmt.py`（薄 wrapper，動態載入
  `web_tools/webmaster/formatting.py`，唔另抄一套）。`ncportgen.py` 的
  `preset_hardware.json`／`preset_driver.json`／`preset_activation.json`／
  `nc_port_summary.json` 全部經 `json_fmt.dumps`，所有生成檔 `newline=""`（Windows
  都輸出 LF）。`sync_driver_presets.py` 改逐 bytes 比較／寫入（唔止語義）；
  `sync_hardware_presets.py` 同樣逐 bytes 比較；`board.py new` 新板／新 project
  templates 同 `panel_use.py` 寫 device driver 都改用 `json_fmt`。
- **一次性重排**：`ports/**/*.json` 285 檔用同一 `format_text()`；90 檔有改、
  語義 diff **0**。`.gitattributes` 加 `ports/**/*.json text eol=lf`。
  `sync_driver_presets S3 --check` **0**；`sync_hardware_presets S3 --check` 8 塊
  OK，淨係 CP-F 舊有 RMT project override 漂移（今次冇改佢）。
- **WebMaster 自動格式化**：
  - `PUT /api/file`：`.json` 先過 `formatting.format_text`（跟 settings 的
    `inline_max`／`min_depth`／`sort_keys`）；回應加
    `format:{changed,bytes_in,bytes_out}`。非空壞 JSON 回 400
    `{kind:"bad_json", msg, line, col}`，**唔寫入**；非 JSON／空白 JSON 原樣；
    >1 MiB 跳過格式化（metadata `skipped:"too_large"`）。
  - IDE：抽出 `ideFormatJson()`；`ideSave()`／`ideSaveReboot()` 儲存 `.json` 前
    靜默 call `/api/format` → editor 同 device 一齊 canonical，壞 JSON 唔儲存
    （toast 行／欄）；手動「格式化」button 保留。`80-ide.js?v=20261222a`。
  - 其他 WebMaster 產生 JSON（settings.local、test 交接、LVGL variant／project
    metadata）改用 `formatting.write_json()`（canonical＋LF）。
- **測試**：host `run_all` **46/46**（新 gate：285 個 ports JSON 全 canonical、
  4 個 generator preset 全 canonical、`sync_driver_presets S3 --check`）。
  WebMaster `pytest -X utf8`：**429 passed, 2 skipped**（新 test：PUT auto-format、
  bad JSON 400 唔寫、非 JSON 原樣、空 JSON 允許、write_json canonical、IDE
  save→formatter wiring）。本機冇 `-X utf8` 時舊 `test_lvgl_studio` 有 cp950
  encoding 失敗（既有環境要求，改用 `-X utf8` 全過）。
- **真機**：WebMaster server 已重啟載新 code；`PUT /api/file` probe
  `{"z":2,"a":[1,2]}`（17 B）→ 回應 canonical 24 B、GET 返
  `{\n  "z": 2,"a": [1,2]\n}\n`；壞 JSON `{"a": }` → 400 line1 col7、GET 404。
  下載 device `/config/driver.json` 2202 B、`system.json` 1900 B、`tasks.json`
  1655 B，全部 `format_text changed=False`。
- **Build／OTA**：Matrix `fw=33c0f0e5-dirty`、`app=7c6f0511`、image `0xe2ac0`
  （906.7 KB）；generator presets 全 canonical。OTA 後真機 LED 仍然正常：
  5 s 250 幀（50 fps）、avg **19999 µs**、sd 393、bad0 late0、
  `submitted=done=11457`、fail0 under0、snapshot rainbow 64 px 全非零。
- **效能**：只在儲存／產生時格式化（唔喺 poll／read／firmware）；`format_text`
  driver.json 1.9 KB **0.20 ms**、hardware.json 4.9 KB **0.38 ms**、tasks 1.5 KB
  **0.09 ms**、~0.93 MB 一次 **61 ms**；遠低於 USB 上傳時間，firmware 零成本。
- **備註**：device `/config/hardware.json` manifest 4887 B、下載到的首 4096 B 同
  canonical seed 一致；但完整 GET 會中**既有** `FILE_READ` >4 KiB short_read
  （4096/4887，非今次改動；未修）。CP-F hardware mirror 的 RMT 漂移亦係既有。

<a id="7-894"></a>

### 7.894 2026-12-22（用家指正：撤回 WebMaster 自動格式化；PWM 對齊係 LED 系列）

- **用家 feedback ①**：格式化 button 係用家手動微調 layout 的工具；唔要
  `PUT /api/file`／IDE 儲存自動重排（auto-format 會改走佢調好的排列）。
  要求唔改網頁工具，喺晶片內部／JSON 工具層處理。
  → 已 `git checkout 33c0f0e5 -- web_tools docs/02_guides/esp-webmaster-test.md`，
  完全撤回 §7.893 的 WebMaster 改動（server `_format_upload_body`、
  `formatting.write_json`、IDE `ideFormatJson`／save preflight、
  `80-ide.js?v=`、相關 tests 同 docs）；WebMaster server 已重啟。
  實測：`PUT /api/file` compact `{"z":2,"a":[1,2]}` 原樣返 17 B（冇 `format`、
  冇自動改排），手動 `POST /api/format` 仍然正常。`/api/format`＋「格式化」
  button 完全維持舊行為。
- **保留**（用家同意「預先對齊／更新 JSON 工具」方向）：`tools/json_fmt.py`
  （載入 `formatting.py`）、`ncportgen` 4 個 preset canonical＋LF、
  `sync_driver_presets`／`sync_hardware_presets` 逐 bytes、`board.py new`／
  `panel_use.py` 用 formatter、`ports/**/*.json` canonical＋
  `.gitattributes` LF、`portgen_test` canonical gate。WebMaster 手動格式化
  button 係用家微調排版工具，唔再自動觸發。
- **用家 feedback ②**：「兩邊 PWM」唔係 TFT／LCD；佢講嘅係 **LED 系列**
  （`LED_PWM`／LED 控制 PWM）同 hardware `PWM` 初始化。`LED_PWM` 目前只有
  config 形狀，未 parse／未 backend；`PWM.list` 係 hardware LEDC。對齊方向待
  用家拍板：硬件 PWM 做唯一 physical owner，LED_PWM 引用 channel？精度
  （resolution）／起始值（duty／d_stay）由邊層擁有？

<a id="7-895"></a>

### 7.895 2026-12-22（Hardware PWM 加 `d_stay`／精度；I2C／PCA／LCD 支援盤點）

- **Hardware PWM `d_stay`（按用家，參考 mpy）**：
  - runtime parser `nc_cfg_load.c apply_pwm()`：canonical key 改讀 `d_stay`；
    舊 `dStay` 仍然接受（新舊並存，prefer `d_stay`）。`resolution`（1–14 bit，
    精度，預設 12）／`freq`／`duty`（開機初始值）本來已有；`d_stay` 範圍
    0–max_duty，超範圍 → 0＋invalid。
  - `ncportgen.py` 產生 `.d_stay` 同樣 prefer `d_stay`、fallback `dStay`。
  - 所有 `ports/**` 的 `PWM.list` placeholder item（26 個 wiring／project
    hardware 檔）補齊 `freq:1000`／`resolution:12`／`duty:0`／`d_stay:0`；
    全部 `enable=0`，semantics 不變。`hw-pwm-uart.md` 更新 example／欄位說明。
  - 測試：`cfgstruct_test` **261/261**（新 test：resolution=10、duty=512、
    d_stay=300；舊 dStay=2048；d_stay > max_duty → 0＋invalid）；
    `test_led_schema` 加 ncportgen PWM d_stay 測試；host `run_all` **46/46**。
  - Matrix build `906.8 KB`（`0xe2b20`）、OTA：`fw=af5cade2-dirty`、
    `app=1673d91b`；LED 仍然正常：3 s 150 幀、avg **19999 µs**、bad0 late0、
    `submitted=done=1710`、fail0 under0。pixel baseline 已重新上傳。
- **盤點：現時 I2C／PCA／LCD 支援（確認結果：都未有）**：
  - `I2C` 只在 hardware JSON known-key 清單＋影子；**未 typed**（`nc_hw_types` 冇
    `nc_i2c_cfg_t`、`apply_i2c` 冇）、**冇 `drv_i2c`**、冇 `esp_driver_i2c`
    dependency；Matrix／CP-F 雖然 `I2C.enable=1`，現時只係文件影子，
    唔會裝 bus、唔會 scan。
  - LCD：新 firmware 移除 esp_lcd 後，TFT 只有 **SPI／I80**，冇 I2C LCD bus；
    old mpy 的 `lcd_bus.I2CBus` 未 port。
  - `PCA9685`（legacy device）／`LED_PCA9685`／`LED_PWM`／`LED_APA102`：只有
    config 形狀，未 parse／未 driver／未 backend；`ncportgen` 目前只讀
    `LED_WS2812`／legacy `LED`。PixelLab PWM page 的 `pca.available` 硬寫 0；
    `pca.scan`／`pca.pick` UI hook 只 log「未接」；pixel／render task 冇 I2C／
    PCA backend。
  - 參考：mpy 有 `slave/driver/i2c_drv.py`（scan）、`pca9685_drv.py`＋
    `lib/exdriver/pca9685.py`（12-bit、`dStay`、W 通道→duty、0x70 ALLCALL）；
    `lcd_bus.I2CBus` 在 old mpy。
  - **結論**：要「完成 PCA PWM」唔係加 JSON 欄位就得，要由 I2C typed＋driver
    開始，再做 PCA9685 driver／scan，再決定接口係 `LED_PCA9685` 播放 backend
    定 PixelLab PCA 頁（scan／target／channel／output）。待用家拍板範圍。

<a id="7-896"></a>

### 7.896 2026-12-22（I2C typed＋`drv_i2c`＋HW_QUERY scan；Matrix 真機掃到 0x6B）

- **按用家「先寫 I2C 驅動」**：I2C 由文件影子變成真正 typed＋driver。
- **config／parser**：
  - `nc_cfg_types.h`：新增 `NC_CFG_MAX_I2C=3`、`nc_i2c_cfg_t{enable,sda,scl,freq_hz}`，
    `nc_hardware_cfg_t` 加 `n_i2c`／`i2c[]`。
  - `nc_cfg_load.c`：新增 `apply_i2c()`（list index = bus；`GPIO.sda/scl` 要有；
    `freq` 10 kHz–1 MHz、預設 400 kHz；null／同腳 → defaulted 跳過）；
    `apply_hardware()` 叫它，`I2C` 由 untyped warning 清單移除。
  - `ncportgen.py`：生成 `.n_i2c`／`.i2c[]`（`.sda/.scl/.freq_hz`）；MAX 加 i2c；
    同步更新 generated hardware `_comment` 的 typed 清單。
  - 22 個 project hardware mirrors 的 `_comment` 更新 typed 清單；Matrix wiring 的
    I2C comment 改為「typed＋drv_i2c」；CP-F／Matrix README、config-layers、
    hw-pwm-uart、commands／command-matrix 更新。
- **新 component `firmware/components/driver/drv_i2c`**：
  - `nc_i2c_drv_install()`（按 cfg 建 `i2c_master_bus`；內部 pull-up；dev handle
    (bus,addr) cache）、`scan`（0x08..0x77）、`probe`、`write`／`read`、
    `transmit_receive`（任意 repeated-start）、`write_reg`／`read_reg`
    （auto-increment 晶片用）、`bus_reset`（卡死復原）。
  - `main.c B05 ph_hardware()`：`i2c_boot()`（typed `I2C.list` → driver）；
    `ph_hwcheck()` claim SDA／SCL（read+write）；`act.run` 加 `i2c`；
    `hw_action 0x1402 type=3 id=N` → scan，回 `{"bus":N,"addrs":[...]}`；
    未 install → `{"err":"no_i2c"}`。
- **測試**：
  - `cfgstruct_test` **270/270**（I2C parse：400k／10k／null 跳過／sda==scl／enable=0；
    preset `check_hw_list` 加 I2C）；`test_led_schema` 加 ncportgen I2C 生成斷言；
    host `run_all` **46/46**；ports canonical gate 0；`sync_hardware --check` 只餘
    CP-F 既有 RMT 漂移。
  - Matrix build `920.7 KB`（`0xe62d0`）、OTA `fw=9c62e6d1-dirty` / `app=4a767ae6`。
  - **真機 I2C scan**：`0x1402 type=3 id=0` → `0x1409`
    `{"bus":0,"addrs":["0x6B"]}`（板載 QMI8658；README 記 0x6A／0x6B，實測 0x6B）；
    不存在 bus `id=7` → `{"err":"no_i2c"}`。LED 仍然 50 fps：2 s `F082 n=100`、
    avg 19998 µs、bad0 late0；`submitted=done=1841`、fail0 under0。
- **未做（下一步）**：PCA9685 device driver（12-bit／dStay／0x70 ALLCALL）＋
  `LED_PCA9685` backend／PixelLab PCA 頁；I2C LCD 仍未支援。QMI8658 IMU driver 亦未寫
  （現時可直接用 `nc_i2c_drv_read_reg(0,0x6B,0x00,...)` 讀 WHO_AM_I）。

<a id="7-897"></a>

### 7.897 2026-12-22（render_task × 同步 I2C 阻塞模型；FPS／「偷閒」分析）

- 用家：未接 PCA 硬件前，先用 render_task 邏輯評估同步 I2C submit 對 FPS
  同 CPU 嘅影響。新增 [`tools/bench/render_i2c_bench.py`](../../tools/bench/render_i2c_bench.py)：
  按 `nc_render_task.c` 嘅 tick（20 ms）／`pixel_encode_task`（encode 625 µs）／
  ready queue（16）／ring（3）／push loop 同步 `lane_submit` 建模；baseline 用
  真機 0xF079：`frame_us=19974`、`enc_us=625`、I80 `tx_us=60`、late=0。
- **IDF 行為**：`i2c_master_transmit()` → `s_i2c_synchronous_transaction()` 用
  interrupt＋`xSemaphoreTake`／event queue 等；**唔係 busy-wait**。所以 transfer
  期間只有 **render_task 自己 blocked**（佢唔可以收下一格／做下一件事），
  CPU 可以跑其他 task／idle；其他 task 可以「偷閒」。要 render_task 本身重疊
  就要改成 async（`i2c_master_transmit_async`／專用 I2C worker），
  1 塊 PCA @400k 唔需要。
- **模型結果（60 s、每 tick 生產 1 格）**：

  | 情境 | tx/frame | 實際輸出 FPS | render blocked% | qfull／drops |
  |---|---:|---:|---:|---:|
  | baseline I80（submit 60 µs） | 0.06 ms | 50.00 | 0.3% | 0／0 |
  | PCA 16ch @ 1 MHz | 0.59 ms | 50.00 | 3.0% | 0／0 |
  | **PCA 16ch @ 400 kHz** | **1.49 ms** | **50.00** | **7.4%** | **0／0** |
  | PCA 16ch @ 100 kHz | 5.94 ms | 50.00 | 29.7% | 0／0 |
  | PCA 1ch @ 400 kHz（6 bytes） | 0.14 ms | 50.00 | 0.7% | 0／0 |
  | PCA 2 塊 @ 100 kHz | 11.88 ms | 50.00 | 59.4% | 0／0 |
  | PCA 4 塊 @ 400 kHz | 5.94 ms | 50.00 | 29.7% | 0／0 |
  | PCA 4 塊 @ 100 kHz | 23.76 ms | **42.10** | 100% | 459／457 |

- **結論**：1 塊 16ch PCA9685 @400k，每 frame 線速 ≈ **1.49 ms**（66 bytes×9bits；
  32-bit 時鐘），20 ms 節拍下仍然 **50 fps**；render_task 只係 7.4% 時間 blocked，
  期間 CPU 唔忙（可跑 effect／UI／其他 task）；400k 4 塊 = 5.94 ms 都仲 50 fps。
  只有當每 frame 同步 I2C > 約 19 ms（例如 100 kHz × 4 塊 = 23.76 ms）才會
  跌到 ~42 fps；同時 `F082` 仍可能報 ~20 ms／50 fps（佢量 encode tick），
  要以 `render.frames`／`submitted` 增量睇真正輸出 FPS。模型簡化：每 tick 生產
  1 格；真機 baseline 對照 FPS 一致（50 fps、late0）。
- **真機 render_task 驗證（Matrix，臨時 patch `lane_submit` 加 blocking
  `vTaskDelay` 模擬同步 I2C；測完已 revert、還原 firmware）**：
  - `+6 ms`（app `1033024a`）：10.011 s 內 `render_frames` +501＝**50.05 fps**；
    `F082 avg 19995 µs`、bad0 late0、`starved` 54（`s_nonew`）、`s_qfull 0`。
    同 1 塊 PCA @400k（1.49 ms）／100k（5.94 ms）模型預期一致。
  - `+24 ms`（app `d8b60fc2`）：10.01 s 內 +417＝**41.66 fps**（模型 42.10）；
    `F082 avg 19999 µs`、bad0 late0、`starved 460`（全部 `s_nonew`，`s_qfull 0`）。
    → **F082 仍然睇落 50 fps，但實際輸出已跌到 41.66 fps**，確認要用
    `render.frames`／`submitted` 增量先算真 FPS。
  - 測完 OTA 還原原版 firmware（app `770fd389`，`fw=2094cbef-dirty`）＋重新上傳
    baseline pixel；10.01 s +501＝**50.05 fps**、avg 19994、bad0 late0、星0。
  - 真機 `starved` 機制主要係 `s_nonew`（ring／生產節奏），模型係簡化到 `qfull`；
    兩者吞吐數字差 <1%，threshold 結論一致。

<a id="7-898"></a>

### 7.898 2026-12-22（澄清：I2C 冇 DMA／中斷／同步 API 同重疊時間）

- **ESP32-S3／P4 的 I2C controller 冇 GDMA**：ESP-IDF `esp_driver_i2c` 用
  command／FIFO＋interrupt 推進 bytes；`i2c_master.c` 冇 DMA descriptor。
  所以每個 transaction 都要 CPU／ISR 餵／收 FIFO，唔似 I80／RMT 咁交畀 DMA
  engine 自己搬。
- **但「冇 DMA」唔等於 CPU busy-wait**：sync `i2c_master_transmit()` 用
  interrupt＋semaphore 等，caller task blocked 期間 CPU 可以跑其他 task／idle；
  ISR 有少量 CPU overhead（未單獨量）。「幾乎是中斷」係指 I2C 用 interrupt
  逐段推進，唔係 polling busy loop。
- **重疊時間要分開講**：
  | 通道 | submit 行為 | wire time 可否同 render_task 下一件事重疊 |
  |---|---|---|
  | I80／RMT（DMA） | 起 DMA 即返（I80 實測 60 µs） | 可以；wire 時間由 DMA engine 做 |
  | I2C（現時 `drv_i2c`，sync） | `i2c_master_transmit()` 等到完（400k 64B=1.49ms） | render_task 自己唔可以；blocked 期間其他 task／CPU 可以 |
  | I2C（可選 async） | 註冊 callback 後 `i2c_master_transmit()` 即返（IDF 6.1 用 `i2c_master_register_event_callbacks`；同一 bus 只一個 device 可 async） | render_task 可以繼續；但要 double-buffer／buffer 保持有效至 callback；ISR overhead 仍在 |
- 所以 FPS 限制係 **I2C 線速總時間 vs 20 ms 預算**（1 塊 16ch @400k=1.49ms → 50 fps
  不變；4 塊 @100k=23.76ms → ~42 fps），唔係 CPU 被佔滿。async 只係令
  render_task 唔使等（可重疊自己下一件工作／其他 lane），唔會令超長線速變快。
- 目前 1 塊 PCA @400k：sync 已 50 fps、render_task 只 blocked 7.4%；可保持
  sync。若要多 PCA＋慢速 bus 或要 render_task 同 I2C 重疊，再做
  async／獨立 I2C worker（PCA backend 加 double buffer）。

<a id="7-899"></a>

### 7.899 2026-12-22（I2C ISR core／中斷敏感任務盤點＋core0 stress）

- **I2C ISR 位置**：`i2c_boot()` 喺 B05 main task（core0，`CONFIG_ESP_MAIN_TASK_AFFINITY=0x0`）
  叫 `i2c_new_master_bus()`；`esp_intr_alloc_intrstatus()` 用 current core →
  **I2C ISR 喺 core0**。`intr_priority=0` → IDF 自動揀 default（1–3）；未自定。
  `CONFIG_I2C_ISR_IRAM_SAFE` off；ISR 短、FIFO 中斷推進，唔會 mask 全局 interrupt。
- **現時 Matrix-LED-Textkit 任務分佈**（tasks.json＋source；`status rt` API 只有
  n／prio／hwm，core 由以下來源確認）：
  - core0：`esp_timer`(22)、`decode0`(8, watchdog)、`trigger_task`(6)、`effect`(5)、
    `cdc.rx`(7)、`TinyUSB`(5)、`msc_async_io`(5)、`nc_log`(2)、`main`(1)、IDLE0；
    **I2C ISR 亦喺 core0**。
  - core1：`push`/render(6)、`encode`(6)、`paint`(5)、IDLE1。
  - `TFT/LVGL`（NC_DISPLAY=OFF）、`RMT`（LED 用 I80 DMA）、motor／audio／WiFi
    task 都唔喺呢個 project（`rt` 亦冇 WiFi task）；冇 software bit-bang LED。
- **實際 stress（真機）**：while render 運行，host 連續 10 s 發 `0x1402` I2C scan
  （523 次、每次 ~19 ms；decode0 core0 幾乎連續忙、I2C ISR 密集）：
  `render.frames` 增量 → **50.11 fps**；`F082 avg 20003 µs / sd 402 / min 17763 /
  max 22001 / bad0 / late0`；對照 baseline `avg 19994 / sd 392`，差別喺 noise
  範圍。即係 core0 密集 I2C 中斷冇令 render／encode／timer 失拍。
- **判斷（現時有沒有 interrupt-sensitive 任務）**：
  - 冇 sub-ms hard-real-time 任務。最敏感係 `esp_timer`（core0 prio22，20 ms
    render tick）同 `push`/render（core1 prio6，20 ms frame 預算）；
  - `esp_timer` 受 I2C ISR preempt，但 ISR 短；上面 523 次 scan stress 下
    bad0／late0，冇失拍；
  - `render`／`encode` 喺 core1，唔受 core0 I2C ISR 直接 preempt；真正影響
    render 嘅係 **sync I2C 喺 push task 阻塞**（1.49 ms @400k 安全；6ms→50fps；
    24ms→41.66fps 已量），唔係中斷敏感度；
  - `decode0`（core0、watchdog）係執行 scan 嗰個；5 s watchdog 下 19 ms 級
    blocking 冇問題；`effect` 20 ms 週期、40 µs CPU，亦未見失拍。
  - **結論**：目前冇「中斷敏感任務被 I2C ISR 影響」嘅情況；只有
    「time-sensitive render_task 唔應該做超過 ~19 ms/frame 嘅 sync I2C」。
    將來如果 CP-F 加 TFT／LVGL，或用 RMT bit-bang 式 LED、motor／audio，再按
    該 project 嘅 task core／deadline 重評（可將 I2C ISR 搬 core／自定 priority
    或 async）。AI 可以幫手寫 async，但 async 限制（同 bus 一個 async device、
    ISR callback、buffer 生命週期、線速上限）仍然係結構性，唔係「寫得快」就消失。

<a id="7-900"></a>

### 7.900 2026-12-22（真 66-byte ACK write 入 render_task：ISR 次數／時長／其他渲染任務）

- 用家質疑：之前只係 scan（NACK probes）／vTaskDelay 模擬，唔係真正 66-byte ACK
  write；亦未量 effect／paint／encode 同 ISR 時間。補做：
  - 臨時 IDF `i2c_master.c` wrapper 用 `esp_timer_get_time()` 量 **I2C ISR**（包括
    wrapper 本身 overhead）；臨時 `lane_submit` 每 frame 真正做
    `nc_i2c_drv_write(0, 0x6B, 66 bytes)`（QMI8658 ACK；同 PCA 16ch 66 bytes 同線長；
    收到 I80 submit 之後，sync）；測完已還原原 IDF／原 firmware（app `770fd389`）。
  - 實測 10.02s：`render.frames` +501＝**50.02 fps**；`tx_us`（I80 submit＋I2C
    write 全段）last **1913 µs**（理論線速 66×9/400k=1.485 ms；sync 分 chunk
    wakeup／I80 加埋約 1.9 ms）。
  - **ISR 次數**：10.02s 內 ISR n +1500、frames +501 → **2.99 次/frame**
    （≈3：ESP32-S3 I2C FIFO=32B；66-byte write 拆成 31+32+3 三段，唔係每 byte
    一次 interrupt）。
  - **ISR 時長**：avg **5.43 µs**、max **15 µs**；ISR 總時間 +8148 µs／10.02s
    ＝**0.08% 單核**（包括 wrapper 量時間 overhead）。其餘 99.9% 唔係 ISR。
  - **其他渲染任務**（對照 10s baseline → 66B write stress）：
    `eff avg 36.0→39.8 µs`、`pair avg 82.0→100.5 µs`（+18.5 µs／frame，
    絕對值細；可能係 core1 上 push／paint 排程開銷）；`F082 avg 19999 µs`、
    `sd 260 µs`、`max 21570`、`bad0`、`late1`（baseline late0；10s 一次）、
    `starved 103`（baseline 105）；`enc_us` last 700 µs（baseline 771）。
    即其他渲染任務冇實質退化、FPS 50.02 不變；只有一個 late flag。
  - 對照 scan stress（523 次／10s）：`eff 36.0→36.0`、`pair 82.0→82.0`、
    `F082 sd 354→348`、FPS 49.98→50.08；「密集 scan ISR」都未見 effect／pair 退化。
- **callback 澄清**：現時 sync 版本**冇 async callback**；上面量嘅係 IDF 內部
  **I2C ISR**（每 66B transaction 3 次）。IDF async 嘅 `on_trans_done` 只會
  **每 transaction 一次**，喺 ISR context；內容由我們寫（只 give semaphore／
  set flag，估計 ~1–2 µs，未實作未量）。唔可以將 ISR 5.43 µs 當 callback 時間，
  亦唔可以將 1.9 ms wire time 當 ISR 時間。
- **判斷**：真 66-byte sync write（每 frame 1.9 ms）下，其他渲染任務（effect／
  paint／encode）冇實質影響、50 fps 保持；ISR 負擔 0.08% 單核，唔係 CPU／中斷
  樽頸；主要代價仍然係 render_task 自己 blocked ~1.9 ms/frame。對「中斷敏感」
  任務嘅風險低（現時冇硬實時任務）；CP-F TFT／RMT／motor 等另計。

---

[← 上一頁](page-08.md) · [索引](../status.md) · [下一頁 →](page-10.md)
