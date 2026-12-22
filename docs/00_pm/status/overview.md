# status · overview（原 status.md 頭部「1–9 總覽」）

> 2026-12-22：原封由 `docs/00_pm/status.md` 頭部搬出（原本 1–9 節）。
> 最新狀態睇 [分頁索引](../status.md) 嘅「最新一節」／最後一頁。

---

> **用途**：所有「已經驗證的事實、已定案的設計、還沒做的事」集中在這一頁；
> 細節都連到對應文件。**最後更新**：2026-12-18（TFT 驅動統一＋**FAT 來源＋cache 流程**：來源 `/data/tft/<ID>.json` → boot `tft_cache.c` 打包 `/data/cache/tft.ncst`（NCTFT ver 1；多 profile）→ **loader 只讀 cache**（`src` 一律 `cache`）；repo 型號庫 `ports/TFT/`、project `data/tft/` seed、`TFT.profile`＝檔名（JSON 冇 `id`）、`tools/panel_use.py`；§7.788 cache 流程 final 驗證已填（code commit `6dcfd938`、clean build `0x183430`／`fw=6dcfd938`）；**§7.789 真機 USB 驗證**（CP-F `0xEAB4`：OTA→`src=cache`、cache-only 開機、`panel_use` PASS；claim bug 修 `00c7f3bf`；工具鏈 v6.1.1／app `sys.idf=6dcfd938` build-env 污染）；**§7.790 移除 `ports/presets/`**（code commit `cd60b131`）；**§7.791 UI 設計分家**（`firmware/components/ui/lvgl/` 正式＋`web_tools/ui_design/` 工具工作區；舊 root `ui_design/` 冇咗）；**§7.792 UI 設計搬入 `firmware/components/ui/lvgl/`**（唔開 `components/sw/lvgl`；`tasks/lvgl_task` 照舊處理 runtime）；§7.787 FAT-only 來源版、§7.786 首版 embedded 設計已標歷史；上一輪 §7.785 mode manager／§7.780–§7.784 cache）。

> **2026-12-16 追加**：mode manager（`nc_px_content`＋模式指令）搬入 `render_task`；
> pixel ring header 加 `mode`／`step`（兩個 u16）；paint 仍係步數權威；render push loop
> 用 observed step 發布下一 mode。Host 45/45、pixel_test 415、三種 build OK；上板 mode／
> pause／off／set mode 通過；CPU 量測見 **§7.785**（push +36.9 ms／30 s＝+0.123% core；
> render loops 合計 −21.1 ms／30 s）。最新驗證數字／限制全部在 §7.785。
>
> **2026-12-16 本機覆驗**：macOS `idf=v6.1.1` 重建 `0ab0f723`（image 1,688,832 B）→
> WebMaster OTA（61.61 s）→ factory reset 後還原 17 個 config／pixel／ui 檔 →
> mode 1↔2／pause／off／set mode／0xF087／0xF06F 通過；display fps 48、
> fail／drops／errors 0。詳見 **§7.794**。
>
> **2026-12-16 本機 A/B CPU 覆驗（§7.795）**：`c514c87f` vs `0ab0f723`（同一板／同一還原
> 資料／3×30 s）：render `push` 159.0→209.0 ms／30 s（**+50.0 ms＝+0.167% 一個 core**），
> render loops 合計 1,649.1→1,691.9 ms／30 s（+42.8 ms＝+0.143%）；`paint` +243.6 ms／30 s。
> 第二輪（old2／new2）`lcd_out` 仍重複下降，但主要集中 `<1 KB` 細頁 `out_us`（每頁
> 511.6→477.5 µs）；屬 shared-core1 時序效應，唔係 display 做少咗工作。
>
> **2026-12-17 mode schedule × subscriber mirror（§7.796；LVGL 更正 §7.797）**：
> `nc_px_content` 每 tick 發佈唯讀 current／next＋token＋steps＋play_state；
> effect 自己數步、LVGL 只 cache 跟 manager observed step（唔用 fps／elapsed），
> 冇 completion callback。Host **46/46**（modeState 78）、ModeTest board **91/91**；
> 最終 build `fw=c058e313-dirty`／app `4d413c60`、image 1,691,392 B；
> LVGL token 更新實測 12–16 ms（→§7.797）。

> **2026-12-17 merge（§7.798）**：origin 22 個 TFT／UI 重構 commit 同本地 6 個 mode schedule commit 已合併（`0c1ba48f`）；衝突只有 `AGENTS.md`／`docs/00_pm/status.md`，本地 §7.786–7.789 重編號為 §7.794–7.797。Host 46/46、TFT／UI checks PASS；合併 build 上板 TFT `src=cache`／UI `control_panel`／mode matrix 91/91（詳見 §7.798）。
>
> **2026-12-18 追查（§7.799）**：WebMaster `/api/status` 補收 firmware 逐 key 推嘅 0x1102 分頁（之前只收第一張 → device 頁 storage／log 全部 `—`）；`/api/cmd 0x1101` 同樣收齊。merge 後 `rst=4` 已重現，coredump 解出係 **TLSF heap free-list metadata 爛**：crash task `lvgl_loop` 喺 `lv_malloc_zeroed(176)`（`lv_draw_add_task`）assert `insert_free_block … free list cannot have a null entry`；真正寫壞 heap 嘅來源未明（OPEN）。`fs_format` 可重建 manifest，但再跑 matrix 約 42 秒又 panic。已 OTA 返 stable `011ee00d`、`/data` 還原 5 個 pixel 檔。

> **2026-12-17 追加（TFT 驅動統一；首版 embedded 設計——已被下面 FAT-only（歷史）／cache 流程取代）**：型號 class 層移除；descriptor 升 schema v2
> （cumulative variants／`init_delay_ms`／`init_repeat`／`reset`／caps）；9 個舊專案 controller
> 全部文件化——`ports/_panels` 內嵌 2 個（ST7789、ST7796）＋`ports/_panel_lib` 型號庫 7 個
> （唔入 firmware）；切換＝`tools/panel_use.py`；FAT 優先＋`id` 核對＋16 KB。Host 45/45
> （`panel_test` 109／`tft_test` 111）、`panel_check` PASS、CP-F display build OK（TFT 0 new
> warning／全 build 18 條既有）；舊碼對照 9/9＋T6 218 checks／0 FAIL。**只有 ST7789 已上板**；
> ST7796（I80）＋7 個型號庫＋QSPI＋`panel_use` 真機路徑未上板。最新驗證數字／限制全部在 §7.786。
>
> **2026-12-17 追加（TFT FAT-only 定案）— 歷史（已被下面 cache 流程取代；現況見 §7.788）**：用家定案 **FAT-only**——firmware 唔打包任何 TFT
> 驅動、runtime **只讀** FAT `/data/tft/<ID>.json`（冇檔＝明示 `panel <ID> 唔存在`；`src` 一律
> `fat`；冇 fallback）；repo 型號庫＝`ports/TFT/`（9 個 controller，唔入 firmware；去 `id`）；
> 出廠預置＝project `data/tft/<ID>.json`（build 入 seed；**每次開機缺檔補回** FAT（同其他 preset）；
> 已有檔唔覆蓋；刪咗檔 reboot 會 seed 返）；`TFT.profile`＝檔名（JSON 冇 `id`；可寫 `<ID>` 或 `<ID>.json`，會 strip `.json`）；切換／
> 微調＝`tools/panel_use.py` 或複製改檔名；`ports/_panels`／`ports/_panel_lib`／`tools/panel_pack.py`／
> `modules/lab/panel_*` 已刪。Host 45/45（`panel_test` 108／`tft_test` 114）、`panel_check` PASS 11
> （library 9＋seed 2）、CP-F display build OK（`6235ec10`／`0x1817d0`＝1,578,960 B／TFT 0 new
> warning）；只有 ST7789 已上板；ST7796（I80）＋其餘 7 個＋QSPI＋seed／`panel_use` 真機路徑未上板。
> （歷史；現況見 §7.788）最新驗證數字／限制全部在 §7.787（歷史）；§7.786 係首版 embedded 設計（歷史）。
>
> **2026-12-17 追加（TFT cache 流程補正；用家定案）**：TFT 同其他組件一樣走 cache 流程——**來源**
> `/data/tft/*.json`（`ports/TFT/` 型號庫；project `data/tft/` seed 每次開機缺檔補回）→ boot
> `tft_cache.c` 掃描／merge 舊 cache → **`/data/cache/tft.ncst`（NCTFT ver 1；48 B header＋多個
> profile entry；count ≤32、payload ≤64 KB；atomic tmp→bak→rename）**；**loader 只讀 cache**
> （`src` 一律 `cache`）。cache 記住全部見過嘅 profile：**有 cache 後刪咗 `<ID>.json` 都照 boot**
> （可切換已 cache 型號）；來源改（CRC 唔同）→ rebuild；新來源→加入；來源壞→丟 entry（active 壞＝
> 明示失敗）；cache 壞→由來源重打包；來源同 cache 都冇→`panel <ID> 唔存在`。字典 fixed **9**（加
> kind `tft`=11／owner `tft`=10／payload `tft.ncst`／`PREDECLARED｜DERIVED`／ver 1；`source_fp`＝
> active source CRC）；寫 cache 成功 `note_file("/cache/tft.ncst")`（NCMANIF SET）；`/tft` 路徑變→
> 字典 TFT entry STALE；`status cache` 7 slots 不變（TFT 同 schedule 一樣冇 slot）；`cache_admin`／
> WebMaster 可見；`panel_use` 上傳來源→reboot→核 `src=cache`。Host 45/45（`panel_test` 108、
> `tft_test` **131**）；`cacheDict_test` fixed 9／reload 11；`cache_admin --selftest`（37 checks OK）；WebMaster
> cache tests 39 passed；CP-F display build OK（`fw=6dcfd938`、`0x183430`＝1,586,224 B、sha256
> `17faa0bf…2fe58f97`、245 s、18 條既有 warning／TFT 0；`git_dirty=false`）；**verifier 重驗 PASS（T13）**。
> **只有 ST7789 之前已上板**；cache 流程／seed／`panel_use` 真機路徑未上真板；今輪冇 OTA；code commit
> `6dcfd938`＋下一個 docs commit、未 push。最新驗證數字／限制全部在 **§7.788**；§7.787（FAT-only
> 來源版）／§7.786（首版 embedded）係歷史。
>
> **2026-12-17 追加（TFT cache 真機 USB 驗證；CP-F `0xEAB4`／COM11；工具鏈 v6.1.1／app `sys.idf=6dcfd938` build-env 污染）**：**ST7789 cache 流程／project
> seed／`panel_use` 真機路徑 PASS**。舊 `c514c87f-dirty`（app `93886330`、`src=embed`）→ OTA 去
> `6dcfd938`（app `d6b78d05`、**`src=cache`**）；boot 建 `/data/cache/tft.ncst` **3,452 B**（count=1）、
> keys fixed 9＋`tft/0` valid（`source_fp=0xaa6ac9c5`）、manifest 20 SET 含 `/cache/tft.ncst`；
> `panel_use --profile ST7789_c` 真機 PASS、cache **6,856 B**（count=2）；**刪 `/data/tft/ST7789_c.json`
> 再 reboot 照 boot**（`panel=ST7789_c`、`src=cache`、`fail=0`）＝cache-only 證明；再切返 ST7789 PASS。
> 真機發現 `panel_use` claim 喺 `mode=app` 回 `switch failed` → 已修（**`00c7f3bf`**；host tool only、
> firmware artifact 不變）。只有 ST7789 已上板；其餘 8 個／QSPI／跨硬件切換未上真板；`--no-reboot`／
> `--no-upload` 未單獨跑。最新驗證數字／限制全部在 **§7.789**；§7.788（cache 流程）／§7.787／§7.786 係歷史。

> **最新狀態（2026-12-17）**
> - **2026-12-17 UI 路徑搬遷真機燒錄驗證（§7.793）**：經 WebMaster API NC4 OTA（COM11／cid 0xEAB4）由 `6dcfd938`（app `d6b78d05`）→ 新 image `0x183460`／1,586,272 B／sha256 `9e694fb7…`（**33.3 s**，`applied:true`）；after `app=3a24a792`、`fw=unknown`（WSL worktree `.git` Windows 路徑 → git rev-parse 128；artifact `git=unknown`、`idf=v6.1.1` 正常）、`rst=3`；`display en=1, panel=ST7789, src=cache, w=320,h=240,rot=90,madctl=96,fmt=1,fail=0`；ui `spec=1, src=embed, page=control_panel, pages=12, widgets=46, errors=0`；證據 `artifacts/ui_flash_*`。
> - **2026-12-17 UI 設計搬入 `firmware/components/ui/lvgl/`（§7.792）**：用家跟參考專案擺法定案——firmware 同 UI
>   設計分開；UI 設計正式 snapshot 由 `firmware/ui_design/` 搬到 **`firmware/components/ui/lvgl/`**（data only；**唔係
>   IDF component**：冇 CMakeLists）；**`components/sw/lvgl` 唔需要**——`components/tasks/lvgl_task/` 照舊一手處理
>   LVGL runtime＋task＋display wrapper（LVGL 9.6 仍 managed fetch）；`web_tools/ui_design/` 工具工作區不變；
>   `tools/ui_*` 預設讀 `firmware/components/ui/lvgl/`。`ui_spec` 兩邊 PASS＋baseline OK、`ui_page_pack` 12 pages OK；
>   host run_all **45/45**、WebMaster pytest **404 passed／2 skipped**；CP-F build **OK**（249 s；image `0x183460`／1,586,272 B，+32 B；18 warnings／0 errors）；commit **`dff8cec1`**（未 push）。
> - **2026-12-17 UI 設計分家（§7.791；路徑之後搬入 `firmware/components/ui/lvgl/`，見 §7.792）**：用家定案 WebMaster 工具同 firmware **完全獨立、唔共享 UI 設計**；
>   舊 root `ui_design/` → **`firmware/components/ui/lvgl/`**（正式版本 snapshot；build 唯一來源；冇 targets／variants）＋
>   **`web_tools/ui_design/`**（工具工作區：targets／variants／工具 pages；獨立、唔自動入 build）。流程：工具揀
>   `targets/<name>/fw/*.json` → 抄去 `firmware/components/ui/lvgl/pages/`（＋project pages）→ `ui_spec.py check` → build。
>   `tools/ui_*` 預設讀 `firmware/components/ui/lvgl/`（工具工作區 `--ui-dir web_tools/ui_design`）；server／CMake／tests／
>   run_all 兩個 design 閘門已跟新。Host 45/45、WebMaster pytest 404 passed／2 skipped、`ui_spec` 兩邊 PASS＋
>   baseline OK；CP-F build **OK**（250 s，image `0x183440`／1,586,240 B，18 warnings／0 errors）；commit **`2c123280`**（未 push）。
> - **2026-12-17 移除 `ports/presets/`（§7.790）**：用家定案唔需要中央示範設定（project config 已完整）；
>   刪 `ports/presets/`（README／STATUS／`_schema-template`／s3-generic-psram／nopsram）＋`tools/preset_check.py`／
>   `tools/sync_preset_pairs.py`；`run_all` 移除 3 個 presets 閘門、仍 **45/45**；`schema_coverage` 唔掃 presets、
>   報告已重生；保留 `ports/hardware|project/S3/ESP32-S3-Generic-{PSRAM,NoPSRAM}`（standalone S3 demo）。
>   Code commit **`cd60b131`**＋下一個 docs commit；未 push。
> - **2026-12-17 TFT cache 真機 USB 驗證（§7.789）**：CP-F `0xEAB4`／COM11（工具鏈 v6.1.1；app `sys.idf=6dcfd938` build-env 污染）；OTA `6dcfd938`
>   → `src=cache`；`/data/cache/tft.ncst` 3,452 B（count=1）→ 6,856 B（count=2）；keys fixed 9、
>   `tft/0` valid；manifest 含 `/cache/tft.ncst`；`panel_use` 真機 PASS（ST7789_c）；**刪來源 reboot
>   仍 boot（cache-only）**；claim `mode=app` bug 修 **`00c7f3bf`**（host tool only）。只有 ST7789 已上板；
>   其餘 8 個／QSPI／跨硬件切換未上真板；`--no-reboot`／`--no-upload` 未單獨跑。
> - **2026-12-17 TFT cache 流程（§7.788）**：來源 `/data/tft/*.json` → boot `tft_cache.c` 掃描／merge
>   → `/data/cache/tft.ncst`（NCTFT ver 1；多 profile）；**loader 只讀 cache**（`src=cache`）；有 cache
>   後刪來源照 boot；來源改→rebuild；來源壞→丟 entry（active 壞＝明示失敗）；cache 壞→由來源重打包；
>   兩樣都冇→`panel <ID> 唔存在`；字典 fixed 9（kind `tft` 11／owner `tft` 10）；`panel_use` 核
>   `src=cache`。Host 45/45（`panel_test` 108、`tft_test` 131）、`cacheDict_test` fixed 9／reload 11、
>   `cache_admin --selftest`（37 checks OK）、WebMaster cache tests 39 passed；CP-F display build OK
>   （`fw=6dcfd938`、`0x183430`＝1,586,224 B、sha256 `17faa0bf…2fe58f97`、245 s、18 條既有 warning／TFT 0）；
>   只有 ST7789 已上板；**ST7789 cache 流程真機驗證見 §7.789；其餘 8 個／QSPI 未上板**。Code commit
>   **`6dcfd938`**＋下一個 docs commit；未 push。**verifier 重驗 PASS（T13）**。
> - **2026-12-17 TFT 驅動統一（§7.786；首版 embedded 設計，已被 §7.787／§7.788 取代）**：型號＝descriptor
>   （schema v2）；型號 class 層退場；9 個 controller 文件化（2 內嵌＋7 型號庫）；`panel_use.py`
>   切換；FAT 優先＋id 核對＋16 KB。Host 45/45（`panel_test` 109、`tft_test` 111）、
>   `panel_check` PASS、CP-F display build OK；舊碼對照 9/9＋T6 218 checks／0 FAIL。只有 ST7789
>   已上板；ST7796（I80）／7 型號庫／QSPI 未上板。Code commit **`446a8659`**＋docs commit
>   `c7ed1422`；未 push。
> - **2026-12-16 mode manager 搬入 render_task（§7.785）**：`nc_px_content`＋
>   `nc_px_content_action.c` 由 `pixel_effect_task` 搬 `render_task`；`nc_px_hdr_t`
>   加 `mode`（0xFFFF 中性）／`step`（u16；4 子幀共用）／`gen` epoch；paint 寫 tag
>   同計步（到 total 停），render push loop tick／observe／到頂發布下一 mode；effect
>   只 evaluate aprog。**未 push**。
> - **快取系統（Option A，統一 cache key 字典）**：所有 cache 一律 `.ncst`；`/data/cache/keys.ncst`
>   （NCDICT v1）做 `(kind, id)` 共用字典（fixed 8 predeclare＋dynamic `MODE`／`LAYOUT`）；
>   layout 改 `layout_<mode_id:04x>.ncst`（4 位 hex，例：`layout_0001.ncst`；NCLAYOUT ver 5；
>   same-mode_id 覆寫、唔再累積）；舊 `.ncc`／`.ncr`／`.layout`／`names.ncd`／未補零
>   `layout_1.ncst` 退役、boot sweep；manifest 排除 `keys.ncst`；
>   WebMaster 快取頁 `#cache`＋`/api/cache*`、`tools/cache_admin.py` 對應工具；host **45 支**。
>   **現行權威文件 → [`../03_notes/cache-files.md`](../03_notes/cache-files.md)＋
>   [`../03_notes/cache-dictionary.md`](../03_notes/cache-dictionary.md)**；
>   舊 final v2（`.ncc` 年代）設計 → [`px-cache-plan.md`](px-cache-plan.md)（已標歷史）；
>   更舊 plan → [`../04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md)。
> - **最終驗證數字**（clean build／OTA／上板／Web live／host 全綠）→ 本頁文末 **§7.783**
>   （2026-12-15 cache close-out，`b156900b`／build `3321fa24`）；§7.781 係當日較早
>   `b06b981c`（4 位 hex 檔名）；§7.780 係首版 `751973b3` Option A 驗證（當時檔名
>   `layout_1.ncst`）；未觸發項目有明示。
> - **WebMaster 機器檔檢視器修正（§7.782，`1242ebdb`）**：`NCCFGC`（cfg 快照）／`NCRED`／
>   `NCSCHED`／`NCDICT` 已登記；未知 magic 唔再扮「權威（唔可重建）」；`cfg.ncst` 顯示
>   可重建 cache、key_all／key_hw_drv／5 個 config 檔／3880 B payload／10 個 section／CRC。
> - **Cache 最終審計 close-out（§7.783，`b156900b`）**：P0 零；P1 加固＋文件／測試保真度
>   已修（畸形字典唔可以指向／刪 fixed payload、canonical／legacy layout id 對應、
>   `.ncst.tmp` boot sweep、WebMaster 只可刪 LAYOUT payload、sim manifest filter 對齊）。
>   **快取階段可收尾**；剩餘 known limits 見 §7.783（pixel boot 掃 JSON、LRU 新制上板未觸發、
>   store／schedule empty、fault injection、上傳偶發）。
> - **Cache 正式收尾（§7.784）**：**已完成，冇 mandatory 下一步**（code 已上板／docs 已寫）；
>   剩餘只係 non-blocking backlog＋未 push。下一階段由 state ownership Phase 1 開始（§7.784）。
> - **下一階段方向（草案，未實作）→ [`state-ownership-plan.md`](state-ownership-plan.md)**：
>   per-leaf 一個 producer＋task 控制範圍＋所有人可讀 status；先 read／manifest／claim／shadow，
>   再 pilot。**現況「所有成員可經 state manager 讀 status」未成立**（詳見草案 §1）。
> - **追加修正（2026-12-15 晚）**：用家指出 layout `.ncc` 喺刪 mode／重建時會累積；
>   已重現並修正（`f39b622e`：集中 layout cache GC，覆蓋 modes=0／px=0／load 失敗／
>   runtime 新 key）。詳見 **§7.779**；之後用家拍板 Option A 統一 dictionary＋全 `.ncst`
>   （§7.780；layout 唔再靠 content-key 檔名）。
> - ⚠ **§7.770–§7.777 係 2026-12-14～15 嘅過程記錄**（中間狀態；舊 manager 有 KV／data／get、
>   layout 用 `assets_gen`、cfg ver 1、UI cache 永遠 miss、`schedule.ncc` 未入索引等）。
>   §7.778–§7.779 係 final v2／`.ncc` 年代記錄。**唔係現況**；睇現況讀 cache-files.md＋
>   cache-dictionary.md＋本頁 §1–§6＋§7.780–§7.784。

---

## 1. 這是什麼

ESP32-P4（另有 S3 port）上的 **NC4 通訊核心**：多條傳輸通道 → 解碼 → 指令執行，
外加分核（RX core1 / decode core0）、零複製、可調的緩衝管理。

| 面向 | 狀態 |
|---|---|
| 晶片 | ESP32-P4 rev1.3（ECO2）、360 MHz、32 MB PSRAM；另有 **ESP32-S3**（CP-F／ModeTest 係現時 cache／UI 主要驗證平台） |
| IDF | **v6.1.1**（macOS／Windows `.idf`／WSL 三環境統一；2026-11-25 起。舊 2026-11 初段數字用 6.0.3，見該節日期） |
| 網路 | 100 Mbps full duplex（RMII + IP101），**DHCP**（2026-11-17 起唔再寫死靜態 IP；`network.json` 的 `lan.ip.mode=static` 未實作） |
| 通道 | TCP :6000、UDP :6001、WS :8080/nc4、HTTP **:80**（static GET/HEAD；冇設定端點） |
| 解碼 | 分核、零複製（一格一整幀）、task notification |
| 架構 | 系統任務（硬體→driver→通道）＋ 一般任務（生命週期）已分層，兩者同一套任務管理器 |
| 任務模型 | **核心（房東）／任務（租戶）**：`tasks.json` 自動鏡像任務管理器全部 `s_slots`（含 SYSTEM 唯讀、runtime `.nct`），條目固定 `name/level/affinity/prio` 四欄；租戶 `level` / `affinity` 由 config 定，**未設定 = `[0,0]` = 唔跑**；缺的條目自動補寫（租戶 `[0,0]`、level -1 預設關閉）；SYSTEM 只列照 C 宣告、config 改唔到（[task-model.md](../03_notes/task-model.md)） |
| .nct / .nce | 掃 `/data/pixel/effects/` 與 `/data/tasks/`，attach 成 runtime 任務；**WAMR 執行引擎未接** |
| 通道存在性 | `system.json` 的 `links[].enable`（缺省 1）：未啟用 → **不宣告緩衝、不建 bus、路由跳過**；要開就改 config ＋ 重啟（2026-11-04） |
| Wi-Fi | **兩道閘**：編譯期 `CONFIG_NETCORE_WIFI`（預設 n）＋ 執行期 `network.json` `wifi.enable`（不啟用 = 0 heap）。⚠️ 2026-11-08 更正：IDF 6 的 `CONFIG_ESP_WIFI_ENABLED` 是**無 prompt** 符號（S3 強制 y），blobs 用 linker fragment whole-archive 拉入 → **即使 `NETCORE_WIFI=n`，S3 映像仍含 WiFi**（實測 +75 KB flash、−18 KB 內部 RAM，見 §7.26） |

---

## 2. 已驗證的數字（2026-11-02，同一台板子）

### 通道吞吐（16 MB/筆，MB/s）

| 通道 | 下載 1K / 4K / 8K | 上傳 1K / 4K / 8K | RTT |
|---|---|---|---|
| **TCP**（分核＋零複製） | 5.65 / 7.13 / **7.40** | 6.05 / 7.43 / **7.42** | **3.56 ms** |
| **WS**（多幀 batch） | 4.30 / 5.72 / 5.26 | 4.99 / — / 6.98 | 6.87 ms |
| **UDP**（≤ MTU） | 1.93（掉 16%）/ ✗ / ✗ | **8.51**（掉 0%）/ ✗ / ✗ | **3.73 ms** |

### 上限與參考

| 項目 | 數值 | 卡在 |
|---|---|---|
| **NC4 單向上限** | **7.5–8.5 MB/s** | TCP 視窗 65,535 ÷ RTT；UDP 卡 MTU |
| TCP 全雙工 | 11.9–12.4 MB/s | 100 Mbps PHY（97–99%） |
| TCP 雙 stream | 9.4–9.9 MB/s | 同上 |
| 純解析（CPU） | 30.7 MB/s（267 µs/8 KB） | CRC32 |
| 純打包（CPU） | 28.8 MB/s（285 µs/8 KB） | CRC32 |
| hub 交換 | 326k–517k /s、torn=0 | 系統負載 |

### 零複製

| 模式 | `copied` | 每幀解析 | 吞吐 |
|---|---|---|---|
| PUSH-slot（兩次複製） | 33.5 MB / 16 MB | 495 µs | 7.18–7.87 |
| **PUSH-frame（零複製）** | **0 B** | **406–418 µs（−18%）** | 7.41–7.53 |

- soak：10 輪 × 16.4 MB → 20,020 幀全到、`resync=0`。
- 真正讓吞吐提升的是「**不要 10 ms 輪詢**」（task notification）：1 KB 幀 0.78 → 5.65 MB/s，
  RTT 10.1 → 3.6 ms。

### 建置驗證（2026-11-03，S3）

| 項目 | 結果 |
|---|---|
| 工具鏈 | ESP-IDF **v6.1**（WSL 內；`v6.1.0` tag 不存在，見 §7.103），target `esp32s3` |
| 結果 | **0 error、0 warning**，`esp_net_core.bin` = 408,256 B（398.7 KB） |
| 靜態 RAM | **108,463 B（105.9 KB）**＝ DRAM 段 31.7%（清 handler static 之前是 127,583 B） |
| 開機 heap | **233,296 B（227.8 KB）**（之前 214,176 B） |
| 涵蓋 | `nc4.c` / `nc4_bus.c` / **`nc4_router.c`（新檔）** / `main.c` / `nc_task.c` / `nc_cfg.c` / `nc_mod.c` / `nc_file_action.c` |

> 這次 build 順手修好一個**會令 CMake configure 直接失敗**的問題：
> `components/sys/task_manager/CMakeLists.txt` 宣告了 `INCLUDE_DIRS "include"`，
> 但該元件根本沒有 `include/` 目錄（`nc_task.h` 屬於 `../task`）。
> 因為 `build/` 是舊的、ninja 沒有重新 configure，所以一直沒人發現 ——
> **任何人 clone 之後第一次 build 都會撞**。已移除該行並在檔案內註明原因。
> 記憶體細節見 [memory-budget.md](../03_notes/memory-budget.md)。

### 建置驗證（2026-11-04，S3 ＋ P4；**最新數字以此為準**）

| 項目 | S3 | P4 |
|---|---:|---:|
| DIRAM 已用（靜態） | **98,761 B** | **129,863 B** |
| DIRAM 剩餘（heap 上限） | **242,999 B（237 KB）** | **442,505 B（432 KB）** |
| `.bss` / `.data` | 33,328 / 23,246 | 39,880 / 21,837 |
| flash `.bin` | 406,736（Wi-Fi 未編入） | 685,680 |
| 開機後實際剩（估） | ~184–194 KB | ~330 KB |

> 這是 **Phase 1 之後**的數字（epoch／bench／monitor／測試 task 開關）。
> 上一個 commit（只有 epoch／bench）是 97,929 / 129,023；差值主要是 monitor 與 0x1005 的程式碼。

- 與 11-03 相比：S3 靜態 **−9,792 B**；P4 把 WS/UDP/測試殘留搬出 SRAM **≈ −54.8 KB**（逐符號計算）。
- Wi-Fi 編入但 `enable=0`：S3 **+48,992 B 靜態 ＋ 548,768 B flash**；所以預設 `CONFIG_NETCORE_WIFI=n`。
- 完整量測與「怎麼讀」見 [handoff-2026-11-04.md](handoff-2026-11-04.md) §2、[memory-budget.md](../03_notes/memory-budget.md) §9。

---

## 3. 已定案的架構

| 主題 | 一句話 | 文件 |
|---|---|---|
| **系統任務 vs 一般任務** | 硬體/driver/NC4 通道是 `kind=system`（固定順序、不可卸載）；效果/UI 是 `kind=normal`（有生命週期）。**service 與 task 是同一件事** | [config-layers.md](../03_notes/config-layers.md) |
| **開機順序** | 硬體 → driver → **宣告（看實際硬體）** → carve → 通道 → 模組 → 任務 | 同上 |
| **任務模型** | 一份宣告寫完身份/接線/執行/生命：`kind`（system·normal·effect）、`level`、`mem[]`、`claims[]`、`provides[]`、`loops[]`、`on_start/on_stop`；管理器負責排序、開 loop、量測。**指令是 action，不在任務上** | [writing-a-task.md](../03_notes/writing-a-task.md) |
| **帳本** | 開機檢查重名 / 指令重複 / 接線獨占衝突 → 印一張表；衝突逐項擋，其他人照跑 | 同上 |
| **資源管理器** | `nc_plan`：declare → commit → get（沒有 release；runtime 模組改用父層 arena） | [buffer-manager.md](../03_notes/buffer-manager.md) |
| **收/解路徑** | 傳輸總線（ID 註冊表）→ 解碼引擎（可換核/可多實例）→ 執行 | [rx-architecture.md](../03_notes/rx-architecture.md) |
| **配置分層** | System / Hardware / Driver / Network / Tasks / Effects / UI | [config-layers.md](../03_notes/config-layers.md) |

**現況**：`main.c` 只剩一張任務表（核心 `nc4` / `net` / `core` / `ncm` ＋ 測試用 `probe` / `hello` / `bench_a/b/c`；
後者在 `NC_ENABLE_TESTS=OFF` 時完全不存在）＋ 一個指令表清單 ＋ 六行生命週期呼叫（register → declare → start → boot）。
service 與 task 已合併成同一個 `nc_task_t`。
`tasks.json` 已接（含補寫）；`system.json` 已接 `cID` / `links[]` / `routes[]` / `log_debug_mode`；
`hardware.json` 已接 **ETH 與 SDIO** 兩段（其餘段只計 unknown，**改它無效**，見 §7.24）；
`network.json` 只讀 `bt.pin`；`driver.json` **未 embed、未讀**。slots 還沒走 plan。

---

## 4. 失敗處理（已實作 / 待做）

| 類別 | 政策 | 狀態 |
|---|---|---|
| config 壞掉 | 用預設、驗證後才寫、壞的不覆蓋 | 🟡 讀寫已通（HTTP），載入未做 |
| PHY 協商失敗 | 讀寫 BMCR 重啟 autoneg，仍失敗就不啟用通道 | ✅ 實測救回 |
| 拔線 / link down | 關連線、停 accept，link up 重建 | 🟡 只有 log |
| 傳輸錯誤 | 錯誤一律收線、reset parser、閒著 ≠ 壞線 | ✅ |
| 服務失敗 | 逐項失敗，該服務不啟動、其他照跑 | ✅ |
| USB 不支援 | 走 HTTP / USB-JTAG 替代 | 🟡 HTTP 已做 |

詳細：[failure-policy.md](../03_notes/failure-policy.md)。

---

## 5. 硬體事實（踩過才知道）

| 事實 | 影響 |
|---|---|
| P4 這塊板的 USB-C **只接 USB-Serial-JTAG**，沒有接 USB-OTG | TinyUSB（CDC/MSC）永遠列舉不到；但**燒錄/reset 完全正常** |
| 啟用 TinyUSB 後 `tinyusb_console_init()` 會把 console 搬走 | 連 log 都看不到 → 已關閉 |
| **DTR/RTS → GPIO0/EN**（USB 橋或 USB-JTAG 都一樣） | 開埠時動到控制線 → reset + 下載模式（實測：`dtr=False,rts=False` 直接進下載） |
| 下載模式只看「reset 時 GPIO0 的電平」 | **送資料本身永遠不會觸發下載模式** |
| PHY 沒有 reset GPIO | MCU reset 不會重置 PHY → 需要軟體重啟 autoneg |
| UART 數量 | **P4 = 6 條、S3 = 3 條**；console 佔 UART0，其餘可給應用 |
| P4 console 腳位 | GPIO37/38（不是 S3 的 43/44） |
| ESP↔ESP 不能用 USB 對接 | 兩個都是 device，沒有 host；VBUS 還會互灌 → 請走 UART1/2 |
| S3 上 TinyUSB 一跑，`/dev/cu.usbmodem*` 就係**應用 CDC**，唔再係 ROM 的 USB-Serial-JTAG | `make.py flash` 會 `No serial data received`；日常更新走 OTA（`tools/ota.py`），實體燒錄要按住 BOOT 再 reset |

USB 的完整分析：[failure-policy.md §4](../03_notes/failure-policy.md)。

---

## 6. 工具

| 工具 | 用途 |
|---|---|
| `tools/board.sh` / `tools/board.py` | 建置/燒錄（會自動切 target）。`board.py --help` 在 Windows cp950 主控台會因 `↔` 編碼失敗，設 `PYTHONIOENCODING=utf-8` 可繞過 |
| `tools/bench/bench_all.py` | TCP 全表：純 TCP / NC4 上下傳 / CPU / hub |
| `tools/bench/nc4_tcp.py` / `nc4_tx_bench.py` | TCP 下載 / 上傳 |
| `tools/bench/nc4_ws_test.py` | WS：RTT / 吞吐 / 碎片 / 重連 / 並存（10 項） |
| `tools/bench/nc4_udp_test.py` | UDP：RTT / 吞吐 / 掉包 |
| `tools/bench/nc4_stats.py` | 零複製驗證（`copied` 應為 0）+ 邊界測試 |
| `tools/bench/hub_bench.py` | `0xF003` 雙核 hub 交換 |
| `tools/ncm.py pack / dump` | 打包 / 檢視 `.nct` / `.nce`（header + manifest + payload + 指令表） |
| `tools/nc4_demux.py` | **NC4 協議唯一實作**：`\x1e`…`\n` = log 行；`"NC"`+VER/LEN/CRC32 才算幀，失敗只前進 1 byte |
| `tools/nc4_log.py` | 看 log 管道（log 與幀共用 CDC） |
| `tools/tenv.py` | **每台機的測試環境**：探測 IDF／板／image 能力，對照 `tools/testenv/policy.json` 講邊條 lane 跑得（`brief`／`plan`／`stamp`／`verify`）；紀錄在 `.testenv/`（不進 git）。協議見 [test-environment.md](../02_guides/test-environment.md) |
| `tools/bench/cdc_tx.py` | CDC TX 壓測（log／回覆爭出口時的行為） |
| `bash tools/hosttest/run_all.sh` | 一次跑完 **44 支** host test（見 AGENTS §12.1／`run_all.sh` 的 `TESTS=`；2026-12-15），全綠 = 冇 error 亦冇 warning |
| `tools/hosttest/*/run.sh` | 單支 host 測試，不用板子也不用 IDF：hub / plan / mod / **ncd** / **task** / **cfg** / **router**。Windows 上只有 `cfg` / `ncd` / `task` / `router` 有 `run.bat` |
| **ESP-IDF 環境** | **v6.1.1 三環境統一**（macOS `~/esp/esp-idf`／Windows `.idf`／WSL；2026-11-25 起；記錄要寫 `idf=` 同環境）；2026-11-24 當時 macOS 係 v6.0.3（舊數字見該節日期）。`v6.1.0` tag 不存在 |
| `curl http://10.10.1.50:8080/config.json` | 讀寫設定（GET/PUT） |

---

## 7. 還沒做（依優先序）

> **（2026-11-05 當時清單）** 之後 §7.x 已陸續完成好多項；現況睇頂部「最新狀態」、§1–§6、§7.778。
> 本表保留作歷史對照，唔係現時 backlog。

| # | 項目 | 為什麼 |
|---|---|---|
| 1 | **link down/up state machine** | 拔線/插線後能自己恢復（目前只有 log） |
| 2 | **config loader**（含 clamp/預設） | 現在寫入只影響下次開機 |
| 3 | **指令搬進 `action/`**（`sys_action` / `status_action` / `bench_action` / `test_action`） | `main.c` 有 14 條 handler（10 條是測試）；搬完「看到 `action/` 就知道有指令」，`main.c` 只剩裝配。規則見 [commands.md](../01_protocol/commands.md) §1 |
| 4 | **內建最小預設**（每層一個骨架字串） | 某塊板冇 `ports/<board>/data/config/tasks.json` 時，那個檔**永遠不會被建立**（`NETCORE_HAS_PRESET_TASKS=0`）；見 [config-layers.md](../03_notes/config-layers.md) §0.5 |
| 5 | **慢工作佇列接真實工作**：`esp_ota_end`（整片 SHA-256）搬出解碼路徑 | 現在佇列只有假工作（`0xF005`/`0xF006`）；`esp_ota_end` 是真的會卡住兩核解碼的那種慢 |
| 6 | **loop ready barrier**（`nc_task_ready()`） | layer N 的 loop 未就緒就開 layer N+1；見 [task-lifecycle.md](../03_notes/task-lifecycle.md) §7 |
| 7 | **`nc4.routes[]`（路由器）** | ✅ 表已在固件（`nc4_router.c`，2026-11-03），`decode0/1` 由它決定開唔開；**未接 config**（`system.json` 的 `routes[]` 仍是下一步） |
| 8 | **目錄拆分**（tcp_nc4 / eth 抽成 component） | `main.c` 還是很大 |
| 9 | **USB-Serial-JTAG 指令通道** | P4 就能用 USB 送指令（不用 TinyUSB） |
| 10 | UART0 救援視窗（開機 1.5 s） | 所有路徑都壞時的最後一條 |
| 11 | HTTP `/fs/`（列表/上傳）+ NC4 file service | 沒有 MSC 時換 assets |
| 12 | slots 走 plan | 讓通道緩衝也由宣告決定（`nc_task_stop` 已完成） |
| 13 | 硬體管理器（**等真的有共享才做**） | 現在一裝置一 owner、人工分配就夠；觸發條件見 [hardware-bus.md](../03_notes/hardware-bus.md) |
| 14 | S3 實機重燒 + 長時 soak | 迴歸 |
