# 快取計劃歷史（2026-12-14 v4 plan）— 已過時，只作紀錄

> **⚠ 歷史文件，唔好照做**（2026-12-15 搬入 `04_evolution/`）。
>
> 呢份係 **2026-12-14 版嘅快取計劃全文**（Task A–F 流動計劃＋當時嘅接手狀態）。
> 佢保留咗好多**已放棄／已改寫**嘅假設，例如：
> - layout cache key 用 `assets_gen`（final v2 已移除，改為純內容 hash＋ver 4）；
> - manager 有 `data`／`get`／`peek`／`needs_rebuild`／`keyed-set KV`（final v2 已全部移除）；
> - `px_layout` KV 追蹤所有 key（final v2 只 publish 當前套用 key）；
> - `/cache/<key>.ncc` 只有 cleanup／trim、舊 `names.ncd`／`*.layout` 仍在；
> - `px_assets` 失敗記 `EMPTY`／`DEFAULT` 未拍板、文件路徑／Task 進度係當時狀態；
> - `schedule.ncc` 未接 hook、manifest DEL 未做、cfg cache ver 1 等。
>
> **現行文件**：
> - 最終權威（設計＋現況＋操作＋failure＋debt＋tests）→
>   [`../03_notes/cache-files.md`](../03_notes/cache-files.md)
> - final 設計／收尾（status、architecture、decisions、remaining、verification）→
>   [`../00_pm/px-cache-plan.md`](../00_pm/px-cache-plan.md)
> - 最終驗證數字 → [`../00_pm/status.md`](../00_pm/status.md) final 段（lead 填）
>
> 圖 [`px-cache-flow.html`](../00_pm/px-cache-flow.html)（PNG：`px-cache-flow.png`）係當時
> 2026-12-14 嘅流程圖，亦已屬歷史。
>
> 下面係原文（只改咗兩條圖 link 路徑；其餘保留歷史原貌）。

---
# 像素資產快取（RAM 表）統一計劃 — v4

> **2026-12-14**：本文件經多輪討論後重寫。規則以本文件為準；
> 圖見 [`px-cache-flow.html`](../00_pm/px-cache-flow.html)（PNG：`../00_pm/px-cache-flow.png`）。
>
> **For agentic workers:** 照 Task 順序做；每步勾 `- [ ]`。
> 每個 Task 做完要 `bash tools/hosttest/run_all.sh` 全綠（**本機環境 bash 被封，需在可跑 bash 的環境補跑**）。
>
> **硬約束**：`0xF0xx` 係測試／量測指令區（AGENTS §6）——**快取正確性唔准依賴 `0xF06F`**。

**Goal:** 把 RAM 解析表（`s_maps`／`s_modes`／`s_show`）變成有版本、有自動失效、有單一寫入者的快取；所有組件改為「搵狀態管理員攞參數」，唔再各自讀 JSON／各自揸一份。

**Architecture:** 開機掃 FAT 下所有 `*.json`，用 sha256 對 cache hash 和 default hash 決定：用 cache／重建／用預設。有效值寫入 cache（值＋輸入 hash），由狀態管理員作為唯一參數入口。

---

## 1. 開機判斷規則（最終版，4 條）

| # | 條件 | 結果 |
|---|---|---|
| ① | `file_hash == cache.hash` | 直接用 cache（唔讀 JSON、唔 parse） |
| ② | `file_hash == default_hash`（同出廠一樣＝從未配置過） | **有 cache → 用 cache；冇 cache → 建立 cache**（由預設值寫入，hash=default_hash） |
| ③ | hash 同 cache、同預設都唔同（真係改過） | **重建**：parse JSON → 成功就寫 cache（記新 hash）→ 用新結果 |
| ④ | JSON 損毀（parse 失敗） | 用預設 |
| ⑤ | 檔案唔存在 + cache 有 | 直接用 cache（內容係空都算有效） |
| ⑥ | 檔案唔存在 + 冇 cache | 用預設 |

**已確認嘅語義：**
- 缺檔有 cache → 保留 cache（**唔等於**還原預設）。
- 損毀 → 預設（安全：系統唔改 `.json`；設定變更經系統／恢復備份）。
- 同預設一樣 → 有 cache 就用 cache，冇才建立。

---

## 2. 生命週期（統一狀態機）

```
EMPTY ──①建立──▶ VALID ◀──③重建成功── STALE ◀──②hash變── VALID
                    │                    │
                    └──⑦讀取(0成本)      └──④損毀──▶ DEFAULT
                                   EMPTY ──⑥冇檔冇cache──▶ DEFAULT
```

- **讀取** = ⑦：必須 VALID 且 key 相同（或「缺檔但有 cache」）。
- **建立** = ①：只喺 EMPTY（開機第一次）。
- **重建** = ②→③：key 變才做，**只喺 owner 任務、只做有變部分**。
- **預設** = ④／⑥：損毀，或完全冇檔又冇 cache。

三條硬規則：
- **R1** 熱路徑只准 hit（paint 每幀、effect 每 tick 唔准 parse／opendir）。
- **R2** 只有 owner 可以 build；`get()` 唔會代你建。
- **R3** 失敗要明示（log／status），唔准靜默變空表。

---

## 3. 七個 slot（集中表）

| slot | owner（實際唯一寫入者） | key | 備註 |
|---|---|---|---|
| `cfg` | boot | 全部 config raw hash（`nc_cfg_raw_hash()`） | B02 尾 publish；state 包 driver 層 |
| `ui_pages` | lvgl | UI registry fingerprint（`s_src_hash`） | NCRED→RAM registry；tick 更新即 publish |
| `px_assets` | pixel_paint（`nc_px_layer_load_all()`） | RAM 表指紋（counts＋hash） | 失敗→DEFAULT；gen 由 manager 提供 |
| `px_mode_catalog` | mode（`nc_mode_catalog`） | `s_gen` | boot／set_local／set_remote／clear 即 publish |
| `px_names` | pixel_paint | 跟 `px_assets` 同 key | data=名字字典指標；`global_str` 經 manager find |
| `px_layout` | pixel_paint | mode+map+px+assets hash+**assets_gen** | keyed-set（KV_CACHE_MAX 16） |
| `res_index` | file_action | manifest mtime^size | `nc_manif_find` → manager ops（public `nc_file_index_find`） |

**失效觸發**：FAT 事件（`manq` SET/DEL）→ `nc_cache_tbl_on_path_changed()` 按前綴 mark_stale；paint 每 ~1s 掃 pixel 樹指紋（保險線）＋ manager STALE 即 reload；UI registry tick republish；file_action `res_sync`。【2026-12-14 晚已落地】

---

## 4. Task 進度

- [x] **Task A（Phase A）：狀態表＋診斷。已完成並上板驗證。**
      - 新 module：`firmware/components/sys/cache_tbl/`（`nc_cache_tbl.{h,c}`）；
        component 名 `cache_tbl`，header `nc_cache_tbl.h`，API `nc_cache_tbl_*`，
        enum `NC_CACHE_TBL_*`。
      - 7 個 slot 表（名字＋owner 寫死）＋狀態機（EMPTY／VALID／STALE／DEFAULT）＋
        `nc_cache_tbl_status_json()` → `status cache`。
      - 已接線 **2／7**：`cfg`（`main.c` `ph_storage()`，`nc_cfg_layer_bad()` 判 VALID／DEFAULT）、
        `px_assets`（`pixel_paint_task` boot＋`content_reload()`）。
      - host 測試 `tools/hosttest/cache_test/`（已入 `run_all.sh`）。
      - **零讀取路徑改動**：所有既有 cache／parse／reload 行為完全冇變。
      - 驗證：host 43 支全綠（含 `cache_test OK`）；WSL2 IDF v6.1.1 build OK；
        OTA（WebMaster `/api/firmware`）34.03 s applied；
        上板 `status sys` `fw=3baa7a46`、`app=061db6a5`、`rst=3`；
        `status cache` 7 slot 齊、`cfg=valid`（key=4159442465、us≈25.9 ms）。
- [x] **Task B**：RAM 表版本號＝`nc_cache_tbl_gen(PX_ASSETS)`；`nc_px_layout_cache_key(..., assets_gen)`（5 個 paint 呼叫點＋pxLayout_test 已改）。
- [x] **Task C**：自動失效：FAT 事件→mark_stale；paint 1 s 指紋＋STALE→`content_reload()`；UI tick／res_sync republish；唔靠 `0xF06F`。
- [x] **Task D**：單一 writer＝owner 閘（publish 錯 owner → denied）；firmware 只剩 `nc_px_layer_load_all()` 內部 clear（host 測試仍可 call）；paint apply 用當前 gen 砌 layout key＋KV。
- [x] **Task E**：狀態管理器＝`sys/cache_tbl` 擴充：owner 寫入權、publish／get／peek、state／key／gen／bytes、mark_stale／needs_rebuild、keyed-set KV、lookup ops（find／at／count）、路徑事件失效；**7／7 slot 已接線**，各 domain public 查詢入口全部經 manager ops。
- [x] **Task F**：cfg 開機 cache 原型（`/data/cache/cfg.ncst`）：raw prefetch+hash（key=all/hw_drv/n_files）→ 對得上就還原 typed struct＋stats（跳過 5 份 JSON 的 cJSON parse）；唔夾／CRC／version／size 錯 → parse snapshot 再重建。cache 寫入排隊由主任務每秒 heartbeat 做（miss boot 唔受阻；冇 fsync，cache 可重建）。hit：raw 11.7 ms＋load 2.8 ms＝**cfg_us 14.9 ms**；miss：raw 11.8＋parse 12.7＋load 0.6＝**25.5 ms**（parse 省 12.7 ms；總共省 ~10.1 ms／~40%）；背景寫 184–278 ms。詳見 status §7.774。

---

## 5. 驗收（每 Task）

| 項目 | 命令 | 通過標準 |
|---|---|---|
| Host 測試 | `bash tools/hosttest/run_all.sh` | 全綠，含 `cache_test` |
| 建置 | `python3 make.py build ESP32-S3-Control-Panel-F --project ESP32-S3-Control-Panel-F-ModeTest` | rc=0 |
| 上板 | `python3 tools/ota.py ...` | `status cache` 見 7 個 slot、cfg＝valid |

---

## 6. 唔做（本計劃之外）

- ❌ 搬 studio 分支嘅 `nc_state_files` listing cache（＋10 KB static、cache 錯層）。
- ❌ 把 FS 操作由 `sw/pixel` 搬走。
- ❌ paint 10 個 `0xF0xx` bench handler 搬去 `components/bench/`。
- ❌ 引入 NCSTATE key（下一輪：狀態管理員）。

---

## 7. 程式碼覆核發現（2026-12-14）

| # | 發現 | 嚴重度 | 處理 |
|---|---|---|---|
| 1 | 新模組原本叫 `sys/cache`／`nc_cache.h`，同 repo **既有** `sys/nc_cache`（representation artifact cache：`nc_cache_load/save/drop`、NCRED 格式，§7.751）**header 撞名**。兩個 component 都在 include path，同名 header 會按次序揀錯檔。 | 🔴 高 | **已修**：改名 `cache_tbl`／`nc_cache_tbl.*`／`nc_cache_tbl_*`／`NC_CACHE_TBL_*` |
| 2 | `cfg` slot 無條件報 `VALID`（config 缺檔／壞檔時其實用緊出廠預設） | 🟡 中 | **已修**：`nc_cfg_layer_bad("system"/"tasks"/"resources"/"hardware")` → 報 `DEFAULT` |
| 3 | `cfg.key` 其實只是 `s_cfg_fat_hash`（hardware＋driver 兩份），唔係「全部 config 輸入」的 hash | 🟡 中 | **已修**：改用 `nc_cfg_raw_hash()`（全部 layer）；狀態機 key 見 §7.773 |
| 4 | `hit`／`miss` 永遠 0（Phase A 只 `note`，冇讀取路徑呼叫） | 🟢 低 | **已修**：所有 public 查詢經 manager ops／get，hit／miss 真計數 |
| 5 | 跨任務寫入（boot／paint）＋ decode 讀 status，無鎖；整筆 u32 對齊但唔保證一致 | 🟢 低 | 診斷用途可接受；將來要 seqlock |
| 6 | `ui_pages`／`res_index` 明明有資料（LVGL 12 頁／NCMANIF）卻報 `empty` | 🟡 中 | **已修**：7 slot 全接線；上板全部 valid（見 status §7.773） |
| 7 | status 每 block 一頁、上限 2600 B；`cache` block ≈640 B | — | 安全，冇需處理 |
| 8 | `cfg` slot 漏查 `driver` 層：`main.c` 只查 system／tasks／resources／hardware；`driver.json` 壞檔時仍報 `valid`（2026-12-14 晚 `0x9830` 重現：`cfg=valid`、key 變、display 消失、`act.run` 只剩 `sdio,spi,usb`） | 🔴 高 | **已修**（§7.772）：加 `nc_cfg_layer_bad("driver")`；壞 driver → `cfg=default`，還原 → `valid` |
| 9 | `status keys="?"` 目錄手抄，漏 `cache`（連 display／pages／clock／nce 都漏；同 `commands.md`「回可用 KEY 清單」唔一致） | 🟡 中 | **已修**（§7.772）：改由 `k_status_blocks` 即時生成（17 key） |

---

## 8. 接手須知（回家後由這裡開始）

### 8.1 環境（今次實測可行）

| 用途 | 做法 |
|---|---|
| **Build（WSL2 原生 IDF；下午實測）** | 在 **WSL2** 用原生 IDF（`~/esp/esp-idf` v6.1.1）：<br>`wsl -e bash -lc 'source ~/esp/esp-idf/export.sh && cd /mnt/c/<repo>/firmware && NC_PORT=S3/ESP32-S3-Control-Panel-F NC_PROJECT=S3/ESP32-S3-Control-Panel-F-ModeTest idf.py -B ../artifacts/build/S3_ESP32-S3-Control-Panel-F__ESP32-S3-Control-Panel-F-ModeTest -DPORT=S3/ESP32-S3-Control-Panel-F -DPROJECT=S3/ESP32-S3-Control-Panel-F-ModeTest -DIDF_TARGET=esp32s3 -DPROJECT_VER=<hash> -DSDKCONFIG=../artifacts/build/S3_ESP32-S3-Control-Panel-F__ESP32-S3-Control-Panel-F-ModeTest/sdkconfig -DNC_ENABLE_TESTS=OFF -DNC_DISPLAY=ON build'` |
| **Build（macOS；晚實測）** | `IDF_PATH=~/esp/esp-idf python3 make.py build ESP32-S3-Control-Panel-F --project ESP32-S3-Control-Panel-F-ModeTest --no-doctor` → HEAD `4fc04d17`／`0x193fa0`（1,654,688 B）、分區剩 61%。`--no-doctor` 係因為 doctor 被無關嘅 SuperMini-16lane build dir 擋住 |
| Build（Windows `make.py`） | ❌ 不通：`bash export.sh`（CRLF）＋ `idf.py`／`esptool` 檢查失敗；WebMaster `/api/build` 同樣卡 doctor |
| OTA | ✅ `tools/ota.py --port COM11 --addr 0xEAB4 <bin>`；或 WebMaster `POST /api/firmware`（raw body、`expect_chip=esp32s3`） |
| 讀 status | ✅ `tools/nc4.py --port COM11 --addr 0xEAB4 status cache`（**必須單播**；廣播被 FF 政策 DROP） |
| WebMaster | `web_tools/webmaster/.venv\Scripts\python.exe run.py --port 8011`；**注意佢會佔住 COM11**，用 `nc4.py` 前要關掉或先 `/api/port/release` |

### 8.2 現時板上狀態（2026-12-14 晚更新）

- **`0xEAB4`**（第二塊 CP-F、冇旋鈕；Windows/WSL）：`fw=3baa7a46`、`app=061db6a5`、`rst=3`；
  `status cache`：`cfg=valid`（key=4159442465、us≈25.9 ms）、其餘 6 slot `empty`；`/data` 係
  12-10 seed。`px_assets` 一直 `empty` 嘅原因未確認（要睇嗰塊板 `/config/tasks.json`；見 §8.4）。
- **`0x9830`**（第一塊 CP-F、有旋鈕；macOS）：2026-12-14 晚已 OTA HEAD `4fc04d17`，之後再上
  修正版 `2a94f5b8-dirty`（`app=e666af0a`、`rst=3`；§7.772，cfg driver 修正＋status ? 目錄）；
  `status cache` baseline `cfg=valid`（key=`926717265`）、其餘 `empty`；`px_assets` 缺 `/pixel`
  時 `empty`、上傳 effects 後 `valid`；已還原 `phases=4`。詳見 status §7.771／§7.772。

### 8.3 下一步（照順序）

1. **Task B**：`sw/pixel` 加 `nc_px_assets_gen()`（`load_all()` 成功才 ++）；
   `nc_px_layout_cache_key()` 加 gen（5 個呼叫點：paint 1118／1272／1740／1772、
   `pxLayout_test.c:497`）。
2. **Task F**：開機 hash 比對原型（先 `cfg`）——用 `s_cfg_parse_us` 量 hit 省幾多。
3. **Task C／D**：自動失效＋收走 `nc_px_layer_clear()`。
4. **Task E**：狀態管理員（key／值域／寫入權）。

### 8.4 未驗／風險（2026-12-14 晚覆驗後更新）

- **已 push／已上板**：Phase A 已推到 `origin/redo/1210-1755`（HEAD `4fc04d17`）；兩塊 CP-F 都
  上過板：`0xEAB4`（WSL2 build、下午）＋`0x9830`（macOS build、晚，見 status §7.771）。
- **`px_assets` 已在 CP-F ModeTest 驗到**：ModeTest 有 4 條 pixel 任務（pixel mock＋content），
  唔係 display-only；`/data/pixel` 缺／冇有效 effects → `px_assets=empty`；上傳一個合法
  `effects.json` → `valid`；刪走 → `empty`。`px_layout`／`px_mode_catalog`／`px_names`／
  `ui_pages`／`res_index` 仍未接線（未有任何 note 呼叫），任何板都未會有值。
- **`driver.json` 漏洞（§7 #8，已修）**：`cfg` slot 漏查 `driver` 層，壞 `driver.json` 仍報
  `valid`；§7.772 加 `nc_cfg_layer_bad("driver")` 後 `0x9830` 實測壞檔 → `cfg=default`、
  還原 → `valid`。`status ?` 目錄亦已改由 block 表生成（§7 #9）。
- `px_assets` 失敗記 `EMPTY`（唔係 `DEFAULT`）同 §2 R3 有語意出入，要拍板。
- `px_assets` 的 note 放在 paint 任務：如果將來 paint 唔啟動（例如純顯示 project），
  呢個 slot 會永遠 `empty` —— 屬預期，但唔好當 bug。
- 真正快取行為（Task B–F）全部未做；Phase A 只係「狀態表＋診斷」，`hit`／`miss` 永遠 0。

---

## 9. 2026-12-14 晚：統一狀態管理器落地（B／C／D／E）

- `sys/cache_tbl` 由 Phase A 狀態表擴充成**狀態管理器核心**（owner 寫入權／gen／publish／get／stale／KV／lookup ops／路徑事件）；7 個 slot 全部接線，owner＝實際唯一寫入者（見 §3）。
- 各 domain 公開查詢入口經 manager：config getters、pixel map/mode/show/find、name dict `global_str`、mode catalog count/at/find、UI registry count/at/find、`nc_file_index_find`（NCMANIF）；layout 用 keyed-set＋gen key。
- 自動失效：FAT 事件（`manq`）→ mark_stale；paint 1 s 指紋＋STALE 自動 `content_reload()`（單一 writer）；UI tick／res_sync republish；唔靠 `0xF06F`。
- 未做（Task F 前）：cfg 開機 hash 跳過 parse；**2026-12-14 深夜已補 Task F，見下面 §10**。layout KV hit 統計只有首次 miss（cache_test 有 hit 測試）；`nc_px_layer_clear()` 保留俾 host 測試。
- 驗證數據（host 43/43、build `0x195b80`／1,661,824 B、OTA 56.7 s、上板全 7 slot valid、自動 reload）見 status §7.773；最新圖 `state-mgr-map.html`／`state-mgr-map.png`。
- **2026-12-14 深夜補**：Task F、統一檔案索引、cache 檔文件地圖見 §10／§11。

---

## 10. 2026-12-14 深夜：Task F（cfg 開機 cache）落地

- **做法**：`nc_cfg_boot()` 先 `nc_cfg_raw_prefetch()` 一次過讀 5 個 layer（system／hardware／tasks／resources／driver→devices fallback）＋feed raw hash（NCSTATE FILE_FP 照用）；`/data/cache/cfg.ncst` header 有 magic／ver／`key_all`／`key_hw_drv`／`n_files`／struct sizes／CRC。key 對得上 → memcpy 還原 struct＋stats；唔夾／CRC 錯 → miss，由 snapshot parse（唔重開檔）再建 cache。
- **寫入唔阻開機**：實測 FAT 寫 4 KB cache 要 184–278 ms；所以 miss 只排隊，主任務每秒 heartbeat 叫 `nc_cfg_cache_tick()` 背景寫（冇 fsync；斷電只會令下次 miss）。`status cfg.cache` 見 `hit/raw_us/parse_us/load_us/write_us/pending/wstep[]`。
- **量度（CP-F 0x9830，WebMaster API；fw 22ff68cf-dirty／app 088250de）**：
  - miss boot（OTA 後第一次）：raw 11,809 us、parse 12,718 us、load 607 us → **cfg_us 25,486 us**；背景寫 183,920 us（`pending` 1 秒內清）。
  - 第 2 次 boot（config 被 cid／tasks 自動補值，key 變）：raw 11,684、parse 12,766、load 1,898 → **cfg_us 26,702 us**；背景寫 277,873 us；key 1182155721→1021879242。
  - 第 3 次 boot（key 穩定）：raw 11,684、parse **0**、load 2,803 → **cfg_us 14,890 us**（hit=1）。
  - 相比 Task F 前 24,996–25,187 us：hit 省 **~10.1 ms（~40%）**；parse 12.7 ms 直接跳過；raw 讀 ~11.7 ms 仍要（NCSTATE fast path 都用同一 hash）。
- **失效**：config 檔內容改動 → raw hash 變 → miss；手動改 whitespace 已驗 miss→重建；改完 key 穩定後下一個 boot hit。
- **未做／限制**：cache 只覆蓋 cfg；raw 讀仍佔 ~11.7 ms；miss 背景寫 ~250 ms 喺 boot 後；factory reset／第一次 boot 可能因 config 自動補值而 miss 兩次；cache codec 由板上實測（ESP_PLATFORM 分支），host 測試只覆蓋原 config parser。

---

## 11. 2026-12-14 深夜：統一檔案索引（auto-index）＋cache 檔文件地圖

- **問題**：Task F 的 `/data/cache/cfg.ncst`（以及 modes.ncst／names.ncc／layout `.ncc`）係開機 scan 之後先由 firmware 寫；WebMaster Files／manifest 見唔到，要手動 FILE_SCAN／重建或重開機。
- **框架**：cache owner 寫完檔 → `nc_cache_tbl_note_file(path)`；`cache_tbl` file hook → file_action 排隊 → decode tick 讀檔算 SHA-256 → NCMANIF SET → `res_sync()` publish。未註冊 hook 前暫存 4 條；filter `.tmp/.bak/.part/manifest.ncst`。已接：cfg.ncst、modes.ncst、ui_registry.ncr、names.ncc、`<key>.ncc`、state.ncst、store.ncst。
- **驗證**：OTA 後第一次 boot，**冇手動 FILE_SCAN**：manifest 已見 `/cache/cfg.ncst`；上傳 assets 後自動新增 modes.ncst／names.ncc／2 個 `.ncc`（25 項）；reboot 後 27 項、cfg hit 15.0 ms、state_us 3.5 ms、7/7 valid。詳見 status §7.775。
- **文件**：新增 `docs/03_notes/cache-files.md`（全部 `/data/cache/*` 檔案、格式、owner、可重建性、slot、自動入索引、新增 cache checklist）；README／pixel-storage-layout／AGENTS／visual 已連。
- **限制（2026-12-15 已修刪除）**：manifest SET＋DEL 同步；只餘 `schedule.ncc` 未接 hook。詳見 §12。

---

## 12. 2026-12-15：cache 刪除自動 manifest DEL＋命名／預算澄清

- **命名 vs key**：查詢按名（mode 名／id）；layout cache 身份係內容 hash（mode+map+px+assets hash+assets gen），檔名 `<8hex>.ncc`。內容一改 hash 變、舊 key 由 cleanup 清；同名不同內容唔撞。詳見 `docs/03_notes/cache-files.md` §2.3。
- **預算／LRU**：大 mode 可 460 KB／張，歷史 9 mode 715 KB 食爆 896 KB data 分區；故動態總預算＝FAT 剩餘＋現有 cache−96 KB，超就按 mtime 刪最舊（純 cache，可重建）。ModeTest 2 mode×124 B 從未觸發；屬安全網。
- **重建**：cleanup／LRU 刪咗 → 下次切 mode／prebuild 重建；但 rebuild 唔釋放磁碟，所以仍需 cleanup（hash 失效）＋LRU（容量）＋rebuild（缺檔）。
- **修正**：`cache_tbl` file hook 加 present（SET／DEL）＋`nc_cache_tbl_forget_file`；file_action DEL → manifest DEL → res_sync；paint trim／cleanup、pixel drop_layout_cache 補 forget；Kconfig `FILE_KB` help 對齊（0=8 MB 實務上限，唔係 32 KB）。
- **驗證**：改 map 後舊 `.ncc`（1182dc8c／16b6ba6e）HTTP 404 且 manifest 已 DEL；新 key（b65f7c7d／ce24db2b）200＋SET；最終 manifest 24 項、2 個 `.ncc`（0ed5d76f／75ae8039）均 200；7/7 valid、cfg hit 14,934 us、state 3,490 us。詳見 status §7.776。
- **未做**：`schedule.ncc` hook；LRU eviction 本身未在板上觸發（與 cleanup 同一 forget 路徑）。

---

## 13. 2026-12-15：架構決策——Option A（保留 `.ncc`、統一框架）

- 核實 NCSTATE 只收數值（96 records × 12 B、拒收 bytes、動態 key 只 s32）；NCSTORE 限 96 B/value、4 KB 且權威；layout 124 B–460 KB compiled plan，塞唔入；全部 cache 用同一格式亦唔合理。
- 用家拍板 **Option A**：保留 `.ncc`＋FAT 預算／近似 LRU／cleanup／prebuild；統一 manager 框架（owner／state／gen／查詢／STALE／file index SET＋DEL／status／文件）。
- `.ncc` 係唯一 derived＋持久化＋FAT LRU 例外；維持 rebuildable、內容 hash 名、刪檔通知 manager。
- 唔做 B（RAM-only 實驗）／C（全面 RAM 重構）／D（通用 blob）；重訪條件見 `docs/03_notes/cache-files.md` §5。

