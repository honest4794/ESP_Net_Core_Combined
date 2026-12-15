# 快取系統 final v2 設計與收尾（**歷史**；已被統一 cache key 字典取代）

> ## ⚠ 已被取代（2026-12-15 後續：統一 cache key 字典／Option A）
>
> **現況唔再係呢份**：所有 cache 檔已改為 **ID-addressed `.ncst`**；新增共用字典
> `/data/cache/keys.ncst`（NCDICT v1）；layout 改 `layout_<mode_id:04x>.ncst`（NCLAYOUT ver 5）；
> 舊 `.ncc`／`.ncr`／`.layout`／`names.ncd` 已退役（boot 清走）。
>
> - **現況權威** → [`../03_notes/cache-files.md`](../03_notes/cache-files.md)
> - **NCDICT 格式／API／layout 流程** → [`../03_notes/cache-dictionary.md`](../03_notes/cache-dictionary.md)
> - 下面內容係 **2026-12-15 final v2（`.ncc` 年代）** 嘅設計／決策記錄，保留作歷史；
>   **唔好照做**，尤其係「保留 `.ncc` content-key 檔名」。
>
> **定位（歷史）**：final v2 當時嘅 status、architecture、decisions、remaining、verification 連結。
>
> **舊 plan（2026-12-14 v4）已搬去**
> [`../04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md)；
> 入面嘅 Task 步驟／`assets_gen`／KV／`data`／32 KB 等假設**已過時**，唔好再照做。
>
> **本輪驗證**（統一 dictionary）→ [`../03_notes/cache-files.md`](../03_notes/cache-files.md) §10.3；
> 最終 build／OTA 數字由 lead 補入 [`status.md`](status.md)。
>
> **最後更新**：2026-12-15（final v2 落地；本輪標記為歷史）。

---

## 1. Status（歷史：2026-12-15 final v2；已被取代）

> 以下係 final v2（`.ncc` 年代）嘅 status；本輪（統一 dictionary）已取代。現況見
> [`cache-files.md`](../03_notes/cache-files.md)。

**Done／final v2（當時）**（設計已落地；當時 build／OTA／上板數字見 `status.md` §7.778）：

- `sys/cache_tbl` 由「狀態管理器」**降級為 registry／diagnostics**：只做狀態登記＋查詢
  dispatch＋診斷；**唔係 cache owner**（唔保管 data、唔讀寫檔、唔做 GC、冇跨任務鎖）；
  `data`／`get`／`peek`／`needs_rebuild`／`hit`／`miss`／`note`／全部 KV API 已移除；
  `publish` 新簽名（冇 `data` 參數）；`status cache` 冇 `n`；`note_drops()` 新增。
- **7 個 slot／owner／state 語義不變**：`cfg`／`ui_pages`／`px_assets`／`px_mode_catalog`／
  `px_names`／`px_layout`／`res_index`；查詢仍全部經 manager lookup ops。
- **Layout cache（NCLAYOUT ver 4）**：key 改**純內容輸入**（mode hash＋map hash＋px＋
  assets hash＋`NC_PX_LAYOUT_CACHE_VER=4`＋NCE runtime 值數）；**移除 `assets_gen`**；
  `assets_hash` 補齊 kind／pixel_hint／name_id／nseg／step／spacing／offset／speed／reverse／
  全部 segment 欄位；`content_reload()` 清 `next_*`；save atomic（tmp→rename）；GC 只認
  strict 8-hex `<key>.ncc`（唔碰 `schedule.ncc`／`names.ncc`）；legacy unlink 補 `forget_file`；
  `names_load` 只喺 `INVALID_STATE` 才 drop layout。
- **Manifest／file_action**：逐筆 CRC 驗證＋`nc_manif_validate()`；boot／`res_sync` 驗 header／records，
  壞／缺／半截自動 scan 重建；append／overflow／SHA／stat 失敗唔靜默 → reconcile pending；
  DEL 保證送達；刪 manifest 改為下次 tick reconcile scan（唔用 DEL stub）；note／manq ring 加大
  （final 容量以 code 為準）；`store.ncst`／`schedule.ncc` 寫入後自動入索引。
- **Cfg／UI cache**：cfg payload 改為 parse 完、套 state／merge／CID **之前**嘅 base snapshot；
  `CFG_CACHE_VER` 1→2；背景寫失敗有限次重試、成功才 note；失敗且主檔消失 → forget。
  UI registry：`nc_cache_load` 用 `key->version`（唔再硬 compare `NC_CACHE_VERSION`），
  NCRED **ver 2** 真正 hit；corrupt 檔刪除後 forget；key 唔夾保留檔等 rebuild。
- **Host tests（當時）**：`run_all` **44 支**（新增 `cacheFile_test`）；`policy.json` expected=44。
  當時全綠：**44/44**。本輪加 `cacheDict_test` → 現時 **45 支**（`policy.json` expected=45）；
  本輪驗證見 [`cache-files.md`](../03_notes/cache-files.md) §10.3。

**未做／remaining**：見 [`cache-files.md`](../03_notes/cache-files.md) §7（pixel 並發 snapshot、
decode tick I/O、manager lock、dual-decoder command handler static buffers、manifest 膨脹、
LRU 上板、schedule／store auto-index 上板、cfg 只覆蓋 cfg domain 等）。

---

## 2. 一句話＋架構（歷史 final v2；已被取代）

> 下面嘅 `.ncc` layout／`ui_registry.ncr`／`names.ncc`／`schedule.ncc` 係 final v2 當時；
> 本輪已改為 `.ncst`＋`keys.ncst`。現況見 [`cache-files.md`](../03_notes/cache-files.md) §2。

**一句**：`/data/cache` 放派生快取（唯一例外：`store.ncst` 係權威 DB）；來源永遠係
config／pixel／UI／schedule JSON；`cache_tbl` 係 **registry／dispatch／診斷**；
owner 自己管 data 同檔案生命週期；cache 檔寫完／刪除自動更新 NCMANIF；manifest 由
file_action 驗證／reconcile／重建；layout `.ncc` 保留（Option A）但受 FAT 總預算＋LRU 保護。

```text
來源（JSON／NCSTATE／NCSTORE）── owner 自己 build／寫檔（atomic）──► /data/cache/*
                                                         │
                          nc_cache_tbl_note_file/forget_file
                                                         ▼
   cache_tbl（registry／diagnostics）             file_action hook ──► NCMANIF SET／DEL
   · 7 slot 狀態（owner gate／state／key／gen）           ▲                    │
   · lookup ops（查詢 dispatch）                          │              res_sync()
   · on_path_changed（STALE）                     file note ring／manq ◄──────┘
   · status cache（診斷）                                  ▲
                                                           └── decode tick（stat＋SHA-256／append）
```

- **查詢**：UI／mode／config／file index 等經 `nc_cache_tbl_find/at/count`；owner 登記 ops；
  回傳 pointer 係 owner data；manager 唔保管、唔鎖。
- **失效**：FAT 事件 `on_path_changed` → STALE；pixel 1 s 指紋＋STALE → `content_reload`；
  UI tick／res_sync republish；唔靠 `0xF06F`。
- **索引**：cache 檔寫完 `note_file` → file_action ring → decode tick 讀檔算 SHA → NCMANIF
  append → `res_sync`；刪除 → `forget_file` → DEL；失敗 → reconcile pending／scan 重建。
- **檔案**：`cfg.ncst`（NCCFGC ver2）／`state.ncst`（NCSTATE ver2）／`store.ncst`（NCSTORE ver2，
  權威）／`modes.ncst`（NCMODES ver3）／`ui_registry.ncr`（NCRED ver2）／`names.ncc`（NCNAMES）／
  `<8hex>.ncc`（NCLAYOUT ver4）／`schedule.ncc`（NCSCHED）／`manifest.ncst`（NCMANIF）。
  完整表／格式／GC／rebuild 見 [`cache-files.md`](../03_notes/cache-files.md) §2。

---

## 3. 拍板決定（final）

> D1「保留 `.ncc` content-key layout」已被本輪（統一 cache key 字典／全 `.ncst`）取代；
> 其他 D2–D9 大部分仍然有效（manager registry／manifest 可靠性／cfg snapshot／UI NCRED ver 2／
> atomic 寫入等）。現況決策沿革見 [`cache-files.md`](../03_notes/cache-files.md) §8。

| # | 決定 | 原因／代價 |
|---|---|---|
| D1 | **Option A**：保留 `.ncc` 持久 layout cache＋FAT 預算／LRU／cleanup／prebuild；NCSTATE／NCSTORE／JSON 各守本份 | NCSTATE 只收數值（96×12 B、拒 bytes、動態 key 只 s32）；NCSTORE 限 96 B／32 rec／4 KB 且權威；layout 124 B–460 KB compiled plan 塞唔入；全部 cache 同一格式唔合理。代價：`.ncc` 係唯一 derived＋持久＋FAT LRU 例外。重訪條件見 `cache-files.md` §6。 |
| D2 | **Manager 降級為 registry／diagnostics**：唔係 cache owner、唔保管 data、唔做 IO／GC／鎖；移除 data／KV／get／peek／needs_rebuild／note／hit／miss | 之前 manager 持有 `data` 同 keyed-set KV，變成「半個 cache owner」；真正 owner 仍然要自己管生命週期，manager 只做狀態登記＋查詢 dispatch＋診斷。代價：`px_layout` 唔再追蹤所有 key（只 publish 當前套用 key）。 |
| D3 | **Layout key 只由內容計**：mode／map／px／assets hash／ver 4／NCE 值數；唔用 `assets_gen` | `assets_gen` 每次 boot 由 0 起、跨 reboot 唔穩定，內容一樣都應該讀返同一個 key；而且 `assets_hash` 之前漏 pixel_hint／kind，改 effects 可能食舊 layout。代價：ver 3→4 舊 cache 全部自動失效重建一次。 |
| D4 | **Manifest 可靠性**：逐筆 CRC＋validate、boot 驗證、壞檔自動 scan 重建、reconcile pending、DEL 保證、append／overflow 唔靜默、刪 manifest 改 reconcile、filter 對齊 scan | Ghost entry／半截 manifest／append 失敗靜默會令 WebMaster 同板上檔案唔一致。 |
| D5 | **Cfg cache snapshot 時機**：parse 完、套 state／merge／CID **之前** serialize；`CFG_CACHE_VER` 2；有限重試；成功才 note | 舊做法背景讀會被 mutate 嘅 `s_*`，把已套 state／已合併結果寫入，下次再套一次 → 污染；ver bump 令舊 cache 自動 miss。 |
| D6 | **UI cache version 語義**：`nc_cache_load` 用 `key->version`（唔硬 compare `NC_CACHE_VERSION`）；key 唔夾保留檔、corrupt 才刪；刪檔要 forget | 舊 bug 令 NCRED ver 2 永遠 miss，而且每次開機刪有效 cache。 |
| D7 | **Store／schedule auto-index**：成功寫入／migration／`.bak` 復原後 note；legacy path forget | 之前 `store.ncst`／`schedule.ncc` 冇自動入索引，WebMaster 要手動重建。 |
| D8 | **失效清理只認 strict 8-hex `<key>.ncc`；legacy unlink 要 forget** | 避免 cleanup／drop 誤刪 `schedule.ncc`／`names.ncc`／manifest；避免 migration 留 ghost。 |
| D9 | **Atomic 寫入**：layout `.tmp`→rename；NCRED／cfg 失敗清 tmp、保留／還原舊檔；成功才 note | FAT rename 唔覆蓋；半截檔／ghost 比 miss 更差。 |

---

## 4. Task／範圍完成狀態

| 範圍 | 狀態 | 備註 |
|---|---|---|
| Phase A：7-slot 狀態表＋`status cache` | ✅ 2026-12-14 | 當時只接 2/7；現時 7 個 slot 全部有 owner／接線；實際 valid／default／empty 視來源（clean build 空 `/data/pixel` → px_assets／px_names default、px_layout empty）；由 manager 演進到 final |
| Task B：`assets_gen` 入 layout key | ✅→**已撤回**（final v2） | D3：改內容 hash；`assets_gen` 移除 |
| Task C：FAT 事件＋指紋＋STALE 自動 reload | ✅ | 自動失效唔靠 `0xF06F` |
| Task D：單一 writer＝owner 閘 | ✅ | owner gate；publish 錯誤 owner → denied |
| Task E：manager core（owner／gen／publish／stale／lookup ops） | ✅→**final 收斂** | KV／data／get／peek／needs_rebuild 已移除；保留 registry／dispatch／診斷 |
| Task F：cfg 開機 cache | ✅ | final ver 2、snapshot、重試、atomic |
| 統一檔案索引（auto-index） | ✅ | cache 檔寫完／刪除自動 SET／DEL；final 加 CRC／validate／reconcile |
| Option A 架構決策 | ✅ 2026-12-15 | 見 §3 D1／`cache-files.md` §6 |
| final v2 收尾（manager cleanup／layout key／manifest／cfg/UI／store-schedule index） | ✅ 2026-12-15（設計＋實作＋host／build／OTA／上板＋追加驗證） | clean `2349bd67`／OTA 33.04 s／7/7 valid／cfg hit 14.95 ms／state fast 3.46 ms／manifest 24 項／layout `.ncc` 300 B；key 失效→舊 404＋新 200；store／schedule auto-index、record 壞 CRC、LRU（1 KB 測試 build）已驗；append fail／overflow／SHA fail 仍未上板（見 `status.md` §7.778） |

---

## 5. 驗證（連結）

- **現況權威文件**（行為／操作／failure／debt／tests）：[`../03_notes/cache-files.md`](../03_notes/cache-files.md)；
  **NCDICT 格式／API**：[`../03_notes/cache-dictionary.md`](../03_notes/cache-dictionary.md)。
- **本輪驗證**：[`cache-files.md`](../03_notes/cache-files.md) §10.3（統一 dictionary：10 entries／
  verify clean／刪 layout 重建／刪 mode／restore／effects step 覆寫同一個 layout 檔／legacy 清理）；
  最終 build／OTA 數字由 lead 補入 [`status.md`](status.md)。
- **以下係 final v2（`.ncc` 年代）當時嘅驗證，只作歷史**：
  - **當時上板記錄**：[`status.md`](status.md) §7.778（2026-12-15 clean build `2349bd67`／OTA／上板＋追加驗證；未驗項目有明示）。
- **過程記錄**：[`status.md`](status.md) §7.770–§7.777（2026-12-14～15；中間狀態，唔係現況）。
- **歷史 plan**：[`../04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md)。
- **Host tests（當時）**：`bash tools/hosttest/run_all.sh`（final v2 **44 支**；`policy.json` expected=44；
  本輪加 `cacheDict_test` → 現時 **45 支**）。
- **上板結果（歷史）**（詳細見 `cache-files.md` 舊版／`status.md` §7.778）：已驗 7/7 valid、layout `.ncc` 300 B、
  cfg hit／parse 0、state fast、UI ver 2 穩定、manifest 自動入索引（cfg／state／ui_registry／
  names／modes／layout）、刪 manifest／壞 header／record 壞 CRC → reconcile scan 重建；
  pixel key 失效→舊 `.ncc` 404＋清理；store／schedule auto-index；LRU（1 KB 測試 build）。
  **未驗** append fail／overflow／SHA fail（fault injection）、大 layout SHA 時間、預設動態
  預算下 LRU；另有上傳 ack 偶發遺失（重試成功，未根因）。
- **2026-12-15 晚追加（用家指出；歷史）**：layout `.ncc` 喺刪 mode／modes=0／load 失敗／runtime
  新 key 時會累積舊檔；已重現並修（`f39b622e`，集中 GC helper；上板驗：刪 mode → 0 個 `.ncc`、
  orphan boot 清除、key 變只剩新檔）。**`.ncst` 單一 container 未做**：per-key `.ncc`
  要 GC，單一 `.ncst` 係「重建=覆寫」但整檔重寫／LRU／遷移成本高；當時等用家拍板。其後用家
  拍板**統一 cache key 字典（全 `.ncst`、`layout_<mode_id:04x>.ncst`）**，見
  [`../03_notes/cache-dictionary.md`](../03_notes/cache-dictionary.md) 同
  [`../03_notes/cache-files.md`](../03_notes/cache-files.md) §8。本段只作過程記錄。
- **環境**：IDF v6.1.1（三環境統一）；記錄要寫 `fw`／`app`／`idf`／板 cid／image sha256
  （見 `AGENTS.md` §0.5／鐵律 12）。

---

## 6. 唔做（明確 out of scope）

> 以下係 final v2 當時嘅 out-of-scope；本輪（統一 dictionary）已改 cache 檔名／新增字典，
> 現況見 [`cache-files.md`](../03_notes/cache-files.md) §8。

- ❌ 重寫 layout 做 RAM-only；❌ 通用 persistent blob cache（Option D）；❌ 改 NCSTATE 型別／容量
  （NCSTATE 只收數值）；❌ 搬 cache 格式／把 layout 塞入 NCSTATE。
- ❌ Manager 保管 owner data／做 GC／做跨任務鎖（final 定位係 registry／diagnostics）。
- ❌ `px_layout` 追蹤所有 key 集合（只 publish 當前套用 key）。
- ❌ 自動 manifest compaction（目前只 full scan 重寫 compact；append-only 膨脹列 remaining debt）。
- ❌ 清 cache 時刪 `store.ncst`（權威 DB；任何「清 cache」必須排除）。
- 舊 plan §6 嘅「唔做」項目（studio listing cache、FS 操作搬離 sw/pixel、bench handler 搬
  `components/bench/`、引入 NCSTATE key）仍然有效，屬其他範圍。

---

## 7. 相關文件

- [`../03_notes/cache-files.md`](../03_notes/cache-files.md) — **現況權威**（統一 dictionary）
- [`../03_notes/cache-dictionary.md`](../03_notes/cache-dictionary.md) — **NCDICT v1 格式／API／layout 流程**
- [`../03_notes/state-storage-format.md`](../03_notes/state-storage-format.md) — NCSTATE／NCSTORE／NCMANIF 格式
- [`../03_notes/pixel-storage-layout.md`](../03_notes/pixel-storage-layout.md) — pixel 路徑／副檔名
- [`../03_notes/schedule.md`](../03_notes/schedule.md) — NCSCHED
- [`../02_guides/build_and_flash.md`](../02_guides/build_and_flash.md) — OTA／factory reset
- [`../04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md) — 舊 plan（歷史）
- [`../04_evolution/README.md`](../04_evolution/README.md) — 進化日誌層入口
