# 快取系統最終權威文件（`/data/cache/*`・`cache_tbl`・失效與索引）

> **定位**：呢份係 **cache 系統唯一權威文件**（final v2，2026-12-15）。
> 接手／改 cache 之前**只讀呢份就夠**：定義、不變量、manager 角色、7 個 slot、真實檔案、
> 失效、索引、reconcile、操作、失敗語義、已知債、測試全部喺度。
>
> **權威次序**：程式碼＋最新實測 > 本檔 > [`px-cache-plan.md`](../00_pm/px-cache-plan.md)
> （final 設計／收尾）> 歷史文件
> （[`04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md)、
> `status.md` §7.770–§7.777 過程記錄）。
>
> **驗證**：final 驗證（2026-12-15 clean build `2349bd67`／OTA／上板）已填；
> 未上板／未觸發項目有明示（見 §7、§8.2、`status.md` §7.778）；正文唔會把舊 plan／
> 舊 status 數字當成現況。
>
> **相關**：[`px-cache-plan.md`](../00_pm/px-cache-plan.md)（final 設計＋決策）、
> [`cache-plan-history.md`](../04_evolution/cache-plan-history.md)（2026-12-14 舊 plan 全文）、
> [`state-storage-format.md`](state-storage-format.md)（NCSTATE／NCSTORE／NCMANIF 格式）、
> [`pixel-storage-layout.md`](pixel-storage-layout.md)（pixel 路徑／副檔名）、
> [`../02_guides/build_and_flash.md`](../02_guides/build_and_flash.md)（OTA＝factory reset）。

---

## 0. 一句話＋不變量

**一句**：`/data/cache` 係**派生快取**嘅家（唯一例外：`store.ncst` 係權威用家 DB）；
`sys/cache_tbl` 只係**狀態登記＋查詢 dispatch registry＋診斷**，唔係 cache owner；
真正寫檔／重建／清理／生命週期全部由各 owner 負責；cache 檔寫完／刪除經
file hook 自動入 NCMANIF（SET／DEL），manifest 由 file_action 驗證／reconcile／重建。

### 0.1 三種東西，唔好撈亂

| 類 | 位置／例子 | 地位 | 可以刪？ |
|---|---|---|---|
| **來源（source of truth）** | `/data/config/*.json`、`/data/pixel/**/*.json`、`/data/ui/**/*.json`、`/data/schedule.json` | 人改／來源；cache 一定由佢重建 | 由用家決定 |
| **派生 cache** | `/cache/cfg.ncst`、`state.ncst`、`modes.ncst`、`manifest.ncst`、`ui_registry.ncr`、`names.ncc`、`<8hex>.ncc`、`schedule.ncc` | 可重建；壞／缺只係 miss／慢一次 | ✅ 安全（會自動重建） |
| **權威用家 DB** | `/cache/store.ncst`（＋`.bak`） | **唔可以重建**（WiFi 憑證、last mode 等，只可由 API 改） | ❌ **唔可以當 cache 刪** |
| **索引** | `/cache/manifest.ncst`（NCMANIF） | 自己唔入索引；可由 scan 重建 | ✅ 刪咗會 reconcile 重建 |

### 0.2 不變量（改 cache 之前必須保持）

1. **單一 writer（邏輯角色）**：每個 `cache_tbl` slot 只有一個 owner（寫死喺 `nc_cache_tbl.c`）；
   其他 owner `publish` → 回 0、`denied++`。Owner 閘只係邏輯角色閘，唔係 task ownership——
   同一個 owner 可以有多個 task 寫（例如 mode catalog），caller 要自己同步。Manager 唔會代 owner build。
2. **Manager 唔保管 data**：`cache_tbl` 唔持有、唔解讀、唔釋放任何 owner data；
   `lookup` ops 回傳嘅 pointer 係 **owner 嘅 data**，生命週期由 owner 管；
   manager 唔讀寫檔、唔做 GC、唔提供跨任務鎖。
3. **Cache 係派生**：除 `store.ncst` 外，任何 cache 檔缺失／壞／版本唔夾 →
   當 miss 重建，**唔可以**阻止開機或用來源資料；重建完行為同冇 cache 一樣。
4. **內容定址**：layout cache 檔名 `<8hex>.ncc` 由**完整內容輸入**計
   （mode hash＋map hash＋px＋assets hash＋`NC_PX_LAYOUT_CACHE_VER`＝4＋NCE runtime 值數）；
   **唔用** mode 名，**唔用** `assets_gen`（RAM gen 每次 boot 由 0 起，跨 reboot 唔穩定）。
   任何影響 layout／值流嘅欄位改咗 → key 變 → 舊 cache 自動唔啱用。
5. **每個持久檔自我驗證**：magic＋version＋長度＋CRC（或 NCSTATE／NCSTORE 信封＋CRC）；
   壞檔當 miss／刪檔重建，**唔可以**靜靜解讀成另一種表。`store.ncst` 額外用 `.bak` 復原。
6. **寫完／刪完要通知索引**：成功寫入 cache 檔後 `nc_cache_tbl_note_file(path)`；
   刪除（cleanup／LRU／migration／corrupt unlink）後 `nc_cache_tbl_forget_file(path)`；
   manifest 唔可以留 ghost entry（檔案冇咗但 manifest 仍 SET）。
7. **Layout 有 FAT 護欄**：`<8hex>.ncc` 係唯一「派生＋持久化＋自己 FAT 預算／LRU」嘅例外
   （見 §6 Option A）；清理只認 strict 8-hex `<key>.ncc`，**唔可以**碰 `names.ncc`／
   `schedule.ncc`／其他 cache 檔。
8. **Manager 狀態係診斷**：`state/key/gen/hit/miss/bytes/denied` 係最佳努力；
   跨任務讀寫冇 lock／seqlock，`status cache` 可能短暫唔一致；唔可以用嚟做同步或正確性判斷。
9. **唔靜默降級**：cache 讀寫／驗證／索引失敗要 log／計數／標 pending；唔可以扮成功。
10. **OTA／換韌體＝factory reset**：`fw_hash` 一變，下次開機抹 `/data` 再 seed
    （config、pixel 資產、cache、`store.ncst`、WiFi 憑證全部清）。所以 OTA 後第一次開機
    cache 全 miss 係預期；**唔好**把 OTA 講成「保留 cache／store」。

---

## 1. Manager：`sys/cache_tbl`（狀態登記＋查詢 dispatch＋診斷）

實作：`firmware/components/sys/cache_tbl/nc_cache_tbl.{h,c}`。
**唔係 cache owner**：唔持有 data、唔讀寫檔、唔做 GC、唔代 owner 建表／重建、
唔提供跨任務鎖（見 §0.2 第 2、8 條）。

### 1.1 Manager 做咩／唔做咩

| 做 | 唔做（由 owner／file_action 做） |
|---|---|
| 7-slot 固定表：slot→owner 寫死、狀態機、key／gen／bytes／us／hit／miss／denied | 建表、parse JSON、讀寫 FAT、分配／釋放 owner data |
| owner 閘：`publish`／`clear`／`set_lookup` 只接受指定 owner | 代 owner 決定要唔要重建（只提供 `STALE` 訊號） |
| `mark_stale`（任何知來源變嘅人）＋ `on_path_changed(path)` 前綴映射 | 自動 reload／build |
| `set_lookup`／`find`／`at`／`count`：owner 登記 ops；所有人經 manager 查 | 保管回傳嘅 pointer（生命周期在 owner） |
| `note_file`／`forget_file`／`set_file_hook`：cache 檔寫入／刪除 → 索引 hook；未註冊前 ring 暫存 | 寫 manifest／算 SHA（file_action 做） |
| `status cache` JSON（診斷） | 跨任務鎖、seqlock、原子快照 |
| `reset_all`（只 for host test） | 永久狀態／持久化 |

### 1.2 最終 API（2026-12-15 final）

```c
// 狀態／寫入（owner only）
uint32_t nc_cache_tbl_publish(slot, owner, state, key, gen, build_us, bytes);
bool     nc_cache_tbl_mark_stale(slot, const char *why);
bool     nc_cache_tbl_clear(slot, owner);         // → EMPTY；保留 gen／統計／lookup ops
nc_cache_tbl_state_t nc_cache_tbl_state(slot);    // 另有 key/gen/bytes getter

// 查詢 dispatch
bool nc_cache_tbl_set_lookup(slot, owner, const nc_cache_tbl_lookup_t *ops);
const void *nc_cache_tbl_find(slot, kind, query);
const void *nc_cache_tbl_at(slot, kind, index);
uint32_t    nc_cache_tbl_count(slot, kind);

// 路徑事件／檔案索引
void nc_cache_tbl_on_path_changed(const char *path);
void nc_cache_tbl_set_file_hook(nc_cache_tbl_file_hook_t hook);   // (path, present)
void nc_cache_tbl_note_file(const char *path);                    // SET
void nc_cache_tbl_forget_file(const char *path);                  // DEL
uint32_t nc_cache_tbl_note_drops(void);                           // 未註冊 hook 前 ring 丟棄數

// 診斷（自己寫 `"cache":{...}`）
size_t nc_cache_tbl_status_json(char *buf, size_t cap);
void   nc_cache_tbl_reset_all(void);   // test only：清 slots＋pending note ring（保留已註冊 hook）
```

**已移除（final v2；舊 plan／舊 status 提過，唔再存在）**：
`data` 參數、`nc_cache_tbl_get`、`peek`、`needs_rebuild`、`hit`、`miss`、`note`、
全部 `nc_cache_tbl_kv_*`／`NC_CACHE_TBL_KV_MAX`、`data`／`kv`／`kv_n` 欄位。
**唔好**再喺新 code／文件引用呢啲 API。

- `publish`：`state` 只收 `VALID`／`DEFAULT`；`gen=0` → 自動 +1（wrap 時跳 0）；回新 gen，失敗回 0。
- `mark_stale`：只 `VALID → STALE`；`EMPTY`／`DEFAULT` 唔變；回傳有冇轉到。
- `clear`：→ `EMPTY`；`gen`、`hit`、`miss`、`denied`、`stale_events`、lookup ops 保留。
- `find`／`at`／`count`：`state==VALID` → `hit++`，其他 → `miss++`；`query==NULL` 唔計；
  未登記 ops → `miss++` 回 `NULL`／0；**回傳 pointer 係 owner data**。
- `note_file`／`forget_file`：傳 `/cache/...` 或 `/data/cache/...` 都自動正規化；
  filter `.tmp`／`.bak`／`.part`／`/cache/manifest.ncst`（唔入索引）；`..` 拒絕。
- 未註冊 hook 前：note 入 ring（**容量 16，真正 16，唔再 N-1**）；註冊時按序補送；
  ring 滿丟最舊，**丟棄次數**由 `nc_cache_tbl_note_drops()` 報。
- `on_path_changed(path)` 前綴映射（final）：
  - `/pixel`、`/pixel/...`、`/data/pixel...`（**包括 exact 根**）→ `px_assets`／`px_names`／
    `px_mode_catalog`／`px_layout` 4 個 px slot；
  - `/ui`、`/ui/...`、`/data/ui...` → `ui_pages`；
  - `/config`、`/config/...`、`/data/config...` → `cfg`；
  - **非** `/cache`／`/data/cache` 嘅路徑 → 另外 mark `res_index` STALE；
  - `/cache/...` 唔 mark 源 slot（cache 自己寫入唔算來源變）。

### 1.3 7 個 slot 與 owner

| slot | owner（唯一寫入者） | key（診斷／失效用） | 覆蓋嘅資料 | 公開查詢入口（經 manager ops） |
|---|---|---|---|---|
| `cfg` | `boot` | `nc_cfg_raw_hash()`（全部 layer；0 時 fallback hw+drv hash）；`bytes=0` | 5 層 config struct＋stats；壞層 → `DEFAULT` | `nc_cfg_*` getters（system／tasks／hardware／devices／resources／link／route） |
| `ui_pages` | `lvgl` | registry fingerprint（`s_src_hash`，0→1）；`bytes=頁數` | UI page registry（embedded＋FAT `/ui/pages`） | `nc_ui_registry_*`（count／at／find） |
| `px_assets` | `pixel_paint` | RAM 表指紋 `px_tables_key()`（maps／modes／show＋asset count）；`bytes=asset 數`；失敗 → `DEFAULT` | 當前 mode 用嘅 asset 表 | `nc_px_*_find/table` |
| `px_mode_catalog` | `mode` | 目錄 gen（`s_gen`，0→1）；`bytes=筆數` | 模式目錄（local／remote） | `nc_mode_catalog_*` |
| `px_names` | `pixel_paint` | 跟 `px_assets` 同 key；`bytes=名字數`；失敗 → `DEFAULT` | 名字字典（name_id→UTF-8） | `nc_px_name_dict_global_str()` 經 `find` |
| `px_layout` | `pixel_paint` | **layout 內容 key**（見 §2.6）；`bytes=cache bytes` | 當前套用中嘅 layout（套用／swap 時 publish；reload 時 clear） | paint 內部；key／bytes 供診斷 |
| `res_index` | `file_action` | manifest `mtime ^ size`；`bytes=manifest 大細`；壞／缺 → `DEFAULT` | NCMANIF 檔案索引 | `nc_file_index_find()` → `nc_manif_find()` |

> 兩個額外持久層**唔係** manager slot：`state.ncst`（L2 派生）與 `store.ncst`（L3 權威 DB）；
> 佢哋唔經 `cache_tbl` 管狀態，只經 file hook 入索引（見 §2.2）。

- `px_layout` 在 final v2：**唔再**追蹤所有 key 集合（KV 已移除）。paint 套用 layout 時
  `publish(VALID, key=content key, bytes=cache bytes)`；reload 時 `clear`（→ EMPTY）。
  prebuild 出嚟但未套用嘅 cache 檔**唔會**逐個反映喺 manager；要睇實際檔案見 manifest／filesystem。
- `px_assets`／`px_names`／`ui_pages`／`px_mode_catalog`／`cfg`／`res_index` 語義同之前一樣，
  只係 `publish` 冇咗 `data` 參數；data 由 owner 自己保存，lookup ops 回傳 owner data。

### 1.4 狀態機

```text
EMPTY ──publish(VALID/DEFAULT)──▶ VALID / DEFAULT
VALID ──mark_stale（來源變）────▶ STALE ──owner publish(VALID)──▶ VALID
VALID/DEFAULT ──owner clear────▶ EMPTY
STALE ──owner clear────────────▶ EMPTY
```

- `publish` 只收 `VALID`／`DEFAULT`（要報 STALE 用 `mark_stale`）；`clear` 只 owner。
- `DEFAULT` = owner 用緊出廠預設（例如 cfg 有層壞檔）；`EMPTY` = 未有資料／未建立。
- `STALE` = 來源變咗、owner 未重建；owner 見到 STALE／指紋變化要 reload；manager 唔會自動 build。

### 1.5 `status cache`（診斷）

每個 slot：`state`, `key`, `gen`, `us`, `hit`, `miss`, `bytes`, `denied`, `owner`。
**冇 `n`**（KV 已移除）；`hit`／`miss` 係 lookup ops 計數（見 §1.2）。
`status cache` 係診斷用途；唔保證跨任務一致（見 §0.2 第 8 條）。

```json
"cache":{"slots":{
  "cfg":{"state":"valid","key":123,"gen":2,"us":15000,"hit":40,"miss":2,"bytes":0,"denied":0,"owner":"boot"},
  "ui_pages":{...},"px_assets":{...},"px_mode_catalog":{...},"px_names":{...},
  "px_layout":{...},"res_index":{...}
}}
```

> 實際 key／gen／hit／miss／bytes 每次開機同板上檔案而變；唔好抄死舊 status 數字。

---

## 2. 持久化檔案（真實路徑、格式、owner、索引、GC／rebuild）

所有實際檔案在 `/data/cache/`，manifest key／邏輯路徑係 `/cache/...`。
「可重建」欄：✅ = 刪咗下次 miss 自動重建；❌ = 權威，唔可以當 cache 刪。

| 邏輯路徑 | 實際路徑 | 格式／magic／ver | owner | 可重建 | 自動入索引 | GC／LRU | 寫入時機／重建來源 |
|---|---|---|---|---|---|---|---|
| `/cache/cfg.ncst` | `/data/cache/cfg.ncst` | `NCCFGC\0\0` **ver 2**；76 B header＋payload＋CRC | boot（背景 tick） | ✅ | ✅ 成功寫入 `note_file` | 冇（覆寫） | boot miss 後 parse 完 snapshot → heartbeat 背景寫；來源＝5 層 config JSON |
| `/cache/state.ncst`（＋`.bak`） | `/data/cache/state.ncst` | `NCSTATE\0` **ver 2**；30 B header＋sparse TLV＋CRC | state | ✅ | ✅ `nc_state_file_save()` | 冇 | B02／state commit；來源＝config JSON；`.bak` last-known-good |
| `/cache/store.ncst`（＋`.bak`） | `/data/cache/store.ncst` | `NCSTORE\0` **ver 2**（同 NCSTATE 信封） | state（只經 API） | ❌ **權威** | ✅ 成功 flush／migration／`.bak` 復原後 note | 冇 | API 改動時 atomic flush；**永遠唔可以自動重建**；清 cache 要跳過 |
| `/cache/modes.ncst`（＋`.bak`） | `/data/cache/modes.ncst` | `NCMODES\0` **ver 3**；20 B header＋records_crc | mode catalog | ✅ | ✅ `save_now()` | 冇 | local scan／remote 查詢／clear；來源＝`/pixel/modes` 或 remote |
| `/cache/ui_registry.ncr` | `/data/cache/ui_registry.ncr` | **`NCRED\0\0\0` ver 2**（32 B header）＋payload（`UI_REG_CACHE_VER=2`） | lvgl | ✅ | ✅ `save_registry_cache()` | 冇 | registry init／tick 有變；來源＝embedded＋`/ui/pages/*.json` |
| `/cache/names.ncc` | `/data/cache/names.ncc` | `NCNAMES\0` **ver 1**；header＋records＋payload CRC | pixel_paint | ✅ | ✅ `names_save()` | cleanup／trim **跳過** | 四層 pixel JSON 掃描後字典有 dirty 才寫 |
| `/cache/<8hex>.ncc` | `/data/cache/<key>.ncc` | `NCLAYOUT` **ver 4**；header 44 B＋aprog／job／run＋payload CRC | pixel_paint | ✅ | ✅ 成功寫入；刪除 → DEL | **LRU（mtime）＋cleanup（失效 key）**；只認 strict 8-hex | 切 mode／prebuild；來源＝mode＋map＋px＋assets＋NCE |
| `/cache/schedule.ncc`（＋`.bak`） | `/data/cache/schedule.ncc` | `NCSCHED\0`；32 B header＋items＋完整 NC4 幀 | schedule | ✅ | ✅ 成功寫入後 note | cleanup／trim **跳過** | 開機 stat JSON 對 size／mtime；來源＝`/schedule.json` |
| `/cache/manifest.ncst` | `/data/cache/manifest.ncst` | `NCMANIF\0` **ver 1**；16 B header＋逐筆 CRC records | file_action | ✅（scan 重建） | ❌ 自己唔入索引 | 只由 full scan 重寫 compact | 上傳／刪除／cache note hook／reconcile；見 §3 |
| `*.tmp`／`*.bak`／`*.part`／`*.esptmp` | 同目錄 | 暫存／備份 | 各 owner | — | ❌ 永遠唔入索引 | — | atomic 寫入過程；`.bak` 係 last-known-good（state／store／modes／schedule 等） |

> 舊路徑（`/data/pixel/cache/*`、`/pixel/cache/*`、`*.layout`、`names.ncd`、
> `/data/config/store.ncst`）已唔再屬新框架；migration 會清走／搬走，
> **刪舊檔時要 `forget_file`**，避免 manifest ghost（見 §2.9）。

### 2.1 `cfg.ncst`（Task F，final ver 2）

- 路徑：`/data/cache/cfg.ncst`；magic `NCCFGC\0\0`；**ver 2**。
- Header：magic、ver、hdr_size、`key_all`、`key_hw_drv`、`n_files`、
  `payload_bytes`、`total_bytes`、CRC、`sizes[10]`（5 個 cfg struct＋5 個 stat）。
- **Payload 係「parse 完、套 state／merge_cores／CID 之前」嘅 base structs**：
  `s_sys`／`s_tasks`／`s_resources`／`s_hw`／`s_dev`＋5 個 `nc_cfg_stat_t`。
  原因：`nc_state_apply_to_cfg()`、`nc_cfg_merge_cores()`（單核／affinity）、CID 等會
  mutate 呢啲 struct；背景 tick 如果讀 `s_*` 會把「已套 state／已合併」嘅結果寫入 cache，
  下次再套一次 → 污染。所以 miss parse 成功後即刻 `cfg_cache_snapshot_capture()` 一份
  snapshot；`nc_cfg_cache_tick()` 只寫 snapshot，唔再摸 `s_*`。
- 驗證：magic、ver、hdr_size、total_bytes、payload_bytes、sum(sizes)==payload、
  三個 key 對得上（`nc_cfg_raw_hash()`／`nc_cfg_raw_hash_hw_drv()`／`nc_cfg_raw_hash_files()`）、
  逐個 struct size 對得上、payload CRC。任何一項唔夾 → miss（照舊由 raw snapshot parse）。
- 寫入：**唔阻開機**。miss 只排隊；主任務每秒 heartbeat 叫 `nc_cfg_cache_tick()` 背景寫。
  失敗會保留 pending **有限次重試**（`CFG_CACHE_WRITE_TRIES=3`）；成功才 `note_file("/cache/cfg.ncst")`。
  `remove`→`rename` 失敗會清 `.tmp`；若主檔已消失 → `forget_file`（唔留 ghost）。
- 重建：刪 `/cache/cfg.ncst` → 下次開機 miss 重 parse，背景再寫；改 config 內容 → raw hash 變 → miss。
- 限制：只覆蓋 cfg；raw 讀仍要（NCSTATE FILE_FP 共用同一 hash）；miss 背景寫仍要 ~200 ms 級
  （off boot path）；factory reset／config 自動補值可能連續 miss 兩次才穩定 hit；
  codec 只在 `ESP_PLATFORM` 編譯，host 測試只覆蓋 parser／struct（見 §8）。

### 2.2 `state.ncst` 與 `store.ncst`

- **NCSTATE**（`/cache/state.ncst`，ver 2；30 B header、TLV＋varint、payload CRC）：
  派生快取，可由 config JSON 重建；有 `.bak` last-known-good；`nc_state_file_save()` 成功
  後 `note_file()`。詳細格式與開機語義見 [`state-storage-format.md`](state-storage-format.md)。
- **NCSTORE**（`/cache/store.ncst`，ver 2，同 NCSTATE 信封）：
  **權威用家 DB**（WiFi 憑證、last mode 等），**唔可以自動重建**、**唔可以當 cache 刪**；
  主檔壞／唔見 → 自動讀 `.bak` 復原；`.bak` 都壞 → 明示失敗、唔覆寫。
  final v2 起：成功 flush 後 `note_file(NC_DB_PATH)`；legacy `/data/config/store.ncst`
  migration 搬去 `/data/cache/store.ncst` 時會 `forget_file` 舊 logical path＋`note_file` 新路徑；
  由 `.bak` 救返（`s_from_bak`）後亦會 note，令 manifest 同現實一致。
- 兩者都**唔係** `cache_tbl` 7 個 slot 之一（manager 唔管佢哋嘅 state）；只經 file hook 入索引。
- `state.ncst` 同 NCSTORE **都住 `/data/cache`** —— 任何「清 cache」操作必須跳過 `store.ncst`
  （同 `.bak`），亦要考慮 `state.ncst`（可重建但清咗會 miss 一次）。

### 2.3 `modes.ncst`

- `/data/cache/modes.ncst`；magic `NCMODES\0`；**ver 3**（record 有 `maxF`＋`steps`）；
  20 B header（magic／ver／source／reserved／count／records_crc）＋record（id／maxF／steps／name）。
- Owner＝mode catalog；local scan 或 remote（`0x3101`／`0x3107`）整份覆蓋（last-writer-wins）；
  寫入成功後 `note_file("/cache/modes.ncst")`；開機缺檔／壞檔＝空目錄（唔會死），由掃描重建。
- 舊 ver 1／2 讀得：舊檔開機後由 local 掃描補返並重寫 ver 3。
- 可重建；唔係 user data（last mode 在 `store.ncst`）。

### 2.4 `ui_registry.ncr`（NCRED ver 2）

- `/data/cache/ui_registry.ncr`；**NCRED** 32 B header：magic `NCRED\0\0\0`、version u16、
  codec u8（0=none）、src_size、src_mtime、payload_len、payload CRC、header CRC。
- **version 語義（final 修正）**：`key != NULL` 時 **version 係 key 一部分**，
  `nc_cache_load()` 用 `key->version` 比對 header，**唔再硬 compare `NC_CACHE_VERSION=1`**；
  `key == NULL` 才用預設 `NC_CACHE_VERSION`。
  UI registry 用 **ver 2**（`UI_REG_CACHE_VER=2`，payload 開頭亦有 ver＋count 檢查）；
  key＝registry fingerprint（`src_size=s_src_hash`、`src_mtime=s_src_count`）。
- 舊 bug 影響：硬 compare 會令 ver 2 cache **永遠 miss**，而且每次開機把有效 cache 當
  「header 壞」刪掉。已修；版本唔夾（key 唔中）**只係 miss、保留檔案**，等 rebuild save 覆寫；
  header／payload CRC 壞 → 刪檔＋`INVALID_STATE`，caller 若見檔已冇 → `forget_file`。
- 寫入失敗若主檔消失 → `forget_file`（避免 ghost）；成功 → `note_file("/cache/ui_registry.ncr")`。
- 重建來源：embedded 預設＋`/ui/pages/*.json`＋`/ui/ui.json`。

### 2.5 `names.ncc`

- `/data/cache/names.ncc`；`NCNAMES\0` ver 1；header（magic／ver／flags／count／payload_bytes／
  payload_crc）＋records（id u32＋len u16＋pad u16＋UTF-8）。
- Owner＝pixel_paint；`names_save()` 有 dirty 才寫，成功後 `note_file("/cache/names.ncc")`。
- 重建：由四層 pixel JSON（effects／map／modes／registry）掃描重建；**只有壞格式
  （`INVALID_STATE`）才 reset 字典＋drop layout cache**；`NO_MEM`／I/O 失敗／**刪走
  `names.ncc`（`NOT_FOUND`）都唔清 layout**（final 修正；舊「刪 names→清 cache」講法已作廢）。
  舊 `names.ncd` cleanup 時要 `forget_file`。
- **layout cleanup／trim 一定跳過 `names.ncc`**（只認 strict 8-hex `<key>.ncc`）。

### 2.6 `<8hex>.ncc`（NCLAYOUT ver 4）

- 路徑：`/data/cache/<8hex>.ncc`；magic `NCLAYOUT`；**ver 4**。
- Header（44 B）：magic、ver、key、px、naprog、njobs、nruns、nvals、payload_bytes、CRC。
  payload＝aprog（含 variable-length segments）＋job＋run；`nc_px_layout_load()` 驗
  magic／ver／key／payload 長度／CRC／表長度，唔夾 → `INVALID_STATE`（由 caller 重建）。
- **Key（final v2，內容定址）**：
  `nc_px_layout_cache_key(mode_hash, map_hash, px, assets_hash)` 內部再混入
  `NC_PX_LAYOUT_CACHE_VER`（4）同 NCE runtime 值數（`s_nce_values()`）。
  - **冇 `assets_gen`**（已移除；RAM gen 每次 boot 由 0 起，跨 reboot 唔穩定）。
  - `assets_hash`（`nc_px_layout_assets_hash()`）覆蓋所有影響 layout／值流嘅欄位：
    `kind`、`name_id`、`nseg`、`pixel_hint`、`step`、`spacing`、`offset`、`speed`、`reverse`、
    全部 segment 欄位（type／f／l_max／l_lim／phi／end_f／pulse）；唔 hash 顯示用指針同
    `seg_off`（同一內容可放 pool 不同位置）。改 `pixel_hint` 會令 key 變。
  - NCE runtime 值數（信箱決定的值流長度）唔在 `assets_hash` 內，所以另行入 key。
  - 任何內容輸入變 → key 變 → 舊 `.ncc` 自動唔啱用，由 cleanup 清走。
- 寫入：`layout_cache_save()` 先 `layout_cache_trim()` 檢查預算，再 `nc_px_layout_save()`
  **atomic**（寫 `<path>.tmp` → remove 舊檔 → rename；失敗清 tmp）；**成功才** `note_file(path)`。
- 讀取／重建：切 mode／prebuild 時先試 load，唔啱（缺／壞／ver／key）就 build 再 save；
  pure cache，重建唔影響來源。`content_reload()` 會清 `next_*`（`next_layout`／`next_assets`／
  `next_mode_name_id` 等），避免 reload 後 swap 舊預建 layout；boot reset 共用。
- **GC／LRU（只針對 layout cache）**：
  - `layout_cache_scan`／`cache_cleanup_stale`／`layout_cache_trim`／`drop_layout_cache`
    共用 `nc_px_layout_cache_file_key()`：**只認 strict 8-hex `<key>.ncc`**；
    `schedule.ncc`／`names.ncc`／`manifest.ncst`／`*.tmp`／`*.bak`／`*.layout` 一律唔當 layout。
  - `cache_cleanup_stale()` 按**全部 mode** 計有效 key（唔再綁死 `n == modes->n`；
    `PREBUILD_MAX>0` 都清 stale）；單一 mode 計唔到 key 就保守跳過該 mode，唔會全 skip；
    一個 key 都計唔到就唔清（保留現有 cache）。
  - `layout_cache_trim()`：動態總預算＝`FAT 剩餘 ＋ 現有 layout cache − 96 KB 保留量`
    （`NETCORE_PIXEL_LAYOUT_CACHE_KB=0`）；超就按 mtime 刪最舊（`skip` 剛要寫嘅檔）。
  - 每次 unlink（cleanup／trim／drop／legacy migration）都要 `forget_file(path)` → manifest DEL。
  - Kconfig：`NETCORE_PIXEL_LAYOUT_CACHE_FILE_KB`（0＝8 MB 實務上限；真正護欄係總預算）；
    `NETCORE_PIXEL_LAYOUT_CACHE_KB`（0＝動態預算）；`NETCORE_PIXEL_LAYOUT_PREBUILD_MAX`
    （0＝全部預建）。
- 命名 vs key：**查詢按名**（mode 名／id）；**cache 身份係內容 hash**，檔名唔係 mode 名。
  同名但內容唔同唔會撞；改完名／內容 → key 變 → 重建新檔，舊 key 由 cleanup 清。

### 2.7 `schedule.ncc`（NCSCHED）

- `/data/cache/schedule.ncc`；`NCSCHED\0`；header 32 B（magic／ver／n／repeat／src_size／
  src_mtime／frames_len／CRC）＋8 B/item 索引＋完整 NC4 幀。
- Owner＝schedule task；開機 stat `/data/schedule.json` 對 `(size, mtime)` → 命中直接用（PSRAM）；
  唔夾／壞／ver 唔啱 → parse JSON 重新 encode → atomic（tmp→rename，舊檔 `.bak`）。
- final v2：寫入成功後 `note_file("/cache/schedule.ncc")`（之前未接 hook）。
- 寫入失敗（tmp／rename）→ `cache_state="error"`、照用 RAM 重建結果、log W；下次開機再重建；
  **唔成功唔 note**（manifest 唔會指住唔存在嘅檔）。
- **layout cleanup／trim 一定跳過 `schedule.ncc`**（strict 8-hex 規則）；唔計入 layout bytes。
- 可重建；來源＝`/schedule.json`。

### 2.8 `manifest.ncst`（NCMANIF）

- `/data/cache/manifest.ncst`；`NCMANIF\0` ver 1；16 B header＋record：
  `type u8 | path_len u16 | path | payload | crc32 u32`；type 1 SET（size＋sha256＋flags）、
  2 DEL、3 FLAG。
- **逐筆 CRC** 覆蓋 `type..payload`；`nc_manif_find()` 逐筆驗 CRC，壞 CRC 即停；
  `nc_manif_validate(path)` 驗 header＋全部 records（final 新增）。
- 自己唔入索引；可由 FILE_SCAN 重建。**刪咗 manifest** 唔係「cache 檔刪除」：
  final 會令下次 tick 自動 scan 重建 header＋records（唔會用 DEL stub 令系統重建），
  見 §3.2。
- 上傳／刪除／cache note hook 經 manq append；append 失敗／SHA 失敗等會觸發 reconcile。

### 2.9 暫存、備份、舊路徑（唔入索引）

- `*.tmp`／`*.bak`／`*.part`／`*.esptmp`：暫存／備份；**永遠唔入索引**（note 同 scan 都 filter）。
- `.bak`：state／store／modes／schedule／NCRED 等嘅 last-known-good（唔係所有格式都有）。
- 舊路徑 migration：
  - `/data/pixel/cache/*`（舊 pixel cache）→ 清走；舊 `*.layout`／`names.ncd` 清走；
    unlink 要 `forget_file`；`/data/pixel/cache` dir 清空後 rmdir。
  - `/data/config/store.ncst` → 搬到 `/data/cache/store.ncst`（連 `.bak`）；對舊 logical path
    `forget_file`、新路徑 `note_file`。
  - `/manifest.json`（舊 JSON manifest）→ 由 NCMANIF 取代，scan 成功後 remove；
    `/data/cache/manifest.ncst` 係唯一索引檔。
- 舊 `.layout`／`names.ncd` 唔再被 loader 接受；見到就當舊 cache 清／重建。

---

## 3. 失效、索引、reconcile

### 3.1 失效觸發（來源變 → STALE → owner reload）

| 來源 | 觸發 | 動作 |
|---|---|---|
| FAT 事件（上傳／刪除／rename；file_action `manq`） | `nc_cache_tbl_on_path_changed(path)` | 按前綴 mark 相關 slot STALE（§1.2）；非 `/cache` 亦 mark `res_index` |
| pixel 樹（effects／map／modes／registry） | paint loop 每 ~1 s 對名＋size＋mtime 指紋；或 `PX_ASSETS==STALE` | `content_reload()`（唯一 writer；清 `next_*`、重掃、重 publish） |
| UI registry | tick 見 gen 變／STALE | republish `ui_pages`；fingerprint 變 → rebuild cache |
| config | 改 `/config/*.json` → STALE | 下次 boot／reload 由 raw hash 判斷 miss；cfg cache 亦會失效 |
| manifest 變 | `res_sync()`：key（mtime^size）變或 STALE | 重新 publish `res_index` |
| cache 檔自己寫入 | `/cache/...` path 唔 mark 源 slot | 只入索引（note hook）；唔會令 owner 重建 |

> **唔靠 `0xF06F`**：自動失效係 FAT 事件＋指紋／STALE；`0xF06F` 只係測試／量測指令。

### 3.2 索引管線（cache 檔自動入 NCMANIF）

```text
owner 寫完檔 ──► nc_cache_tbl_note_file("/cache/x")   （刪除 → forget_file）
                    │ normalize：/data/... → /...；filter .tmp/.bak/.part/manifest.ncst
                    ▼
          hook 未註冊 → ring 16 暫存（滿丟最舊、note_drops++）
                    │ hook 註冊（file_action init）補送
                    ▼
   file_note ring（file_action；FNOTE_MAX=32）──► decode tick 每次處理一筆
                    ├─ present=false → manq_push(DEL)
                    └─ present=true  → 同一 handle 取 size＋sha256 → manq_push(SET)
                    ▼
   manq（MANQ_MAX=64）──► decode tick append manifest（fsync）──► res_sync() publish res_index
                    ▼
   WebMaster GET /api/manifest、GET /api/file?path=/cache/... 即見（唔使手動 FILE_SCAN）
```

- **Final 可靠性**（2026-12-15 落地）：
  - **並發**：兩個 decode task 會各自跑 loop；`nc4_bus.c` 加 tick mutex 令 file_action tick
    **同一時間只有一個 decoder 推進一步**（另一個今輪跳過）。呢個係 serialize，唔係「單一 owner」；
    command handler 嘅 static buffers 仍屬 dual-decoder 剩餘風險（見 §7）。
  - **Ring 真正容量**：`FNOTE_MAX=32`、`MANQ_MAX=64`（heap／PSRAM 優先；以前 head/tail 用
    N-1 浪費一格已修）。滿：丟最舊／最新保留、log、`reconcile_request()`。
  - overflow／mutex 取唔到／append 失敗／SHA 失敗／stat 失敗：**唔靜默**；
    set reconcile pending＋log；DEL 保證送達；SET stat 失敗 → push DEL；
    `manq_apply_one()` 失敗仍 `on_path_changed`／`res_sync` 並 pending。
  - `file_note_process_one` 對 present=true 但檔案唔存在（resolve／open 失敗）→ 排 DEL＋reconcile
    （唔留 ghost）；SHA 讀取／hash 失敗 → 只 reconcile（唔寫錯 entry；由 scan 補正）。
  - SET 嘅 size 同 SHA 由**同一個 open handle** 攞（`fstat`＋邊讀邊 hash；長度／讀取錯誤 → 失敗），
    避免「stat 之後被 atomic rename 換走 → 舊 size＋新 sha」嘅不一致 entry。
  - filter 同 scan 對齊（共用 `manif_name_filtered()`）：`.tmp`／`.bak`／`.part`／`.esptmp`／
    `manifest.json`／`manifest.ncst` 唔入索引；路徑 canonicalize（補 leading `/`、收連續 `/`、
    拒 `..`／`.`）。
- **Manifest 驗證／開機／reconcile**（final）：
  - `nc_manif_find()` 逐筆驗 CRC（壞 CRC 即停，之前 entry 仍有效）；
    `nc_manif_validate(path)` 驗 header＋全部 records。
  - `res_sync()` 最多每 **0.5 s** probe 一次（`RES_SYNC_PROBE_US=500000`；有變／STALE 即時）；
    probe 做 header 驗證＋逐筆 validate；壞 → publish `DEFAULT`＋要求 reconcile。
  - 開機第一次：驗現有 manifest（header＋逐筆 CRC）；**只有 header（0 筆）／缺失／壞／半截**
    → 自動 scan 重建；`s_manif_boot_done` 只在「現有 manifest 驗證 OK」或「scan 真正成功」後 set。
  - 有 `reconcile_pending`：先全量 `scan_begin()`；scan 期間新 notes 照排隊（overflow → pending）；
    scan 開始時清走舊 queue（scan snapshot 一定包到 scan 前已寫完嘅檔，避免舊 entry replay 蓋新狀態）；
    scan 成功後若期間有新 request 就再 reconcile；失敗保留 pending＋backoff（**1 s → 2 s → … → 30 s**）。
  - **刪 `/cache/manifest.ncst`**：唔會 manq DEL（避免冇 manifest 時寫返 header＋DEL stub）；
    改為 `s_manif_boot_done=false`＋`reconcile_request_now()`，下次 tick 自動 scan 重建 header＋records。
  - `scan_finish`：readdir／stat／opendir／SHA 失敗 → **scan error**（保留舊 manifest、清 `.tmp`、
    backoff 再試；唔寫殘缺 manifest）；成功先 rename＋`reconcile_ack()`。
  - 上傳／FILE_END／DELETE 用同一 canonicalize＋filter（`/cache/manifest.ncst` 刪除有特判）。
- **Store／schedule 自動索引**（final）：
  - `store.ncst`：`nc_state_db.c` 成功 rename 後 `note_file(NC_DB_PATH)`；legacy migration
    `forget` 舊 logical path＋note 新；`s_from_bak` 修復後亦 note。
  - `schedule.ncc`：`nc_sched_task.c` 寫入成功後 `note_file("/cache/schedule.ncc")`。
- **索引範圍**：所有 cache 檔（cfg／state／store／modes／ui_registry／names／layout／schedule）
  成功寫入後都應自動入 manifest；`manifest.ncst` 自己、`.tmp`／`.bak`／`.part` 除外。
  實際 manifest 項目數視板上檔案，唔係固定常數。

### 3.3 開機次序（同 cache 有關）

1. B02 `storage_init()`：換韌體／`fs_format` → 抹 `/data` 並 seed；否則 mount＋seed（缺檔才寫）。
2. `nc_cfg_boot()`：raw prefetch → `cfg.ncst` hit？→ 還原 base structs 或 parse；
   miss 排隊背景寫 snapshot。之後 `nc_state_boot_sync()`（NCSTATE）、`nc_cred_boot()`
   （NCSTORE）、`nc_state_apply_to_cfg()`（套 state）、`nc_cfg_merge_cores()` 等。
3. `ph_storage()` 尾：publish `cfg` slot（VALID／DEFAULT）。
4. pixel load：`/pixel` 掃描 → names（`names.ncc`）＋assets（`px_assets`／`px_names`）；
   prebuild／切 mode 建 layout（`<8hex>.ncc`）；`px_layout` publish 套用中嘅 key。
5. UI registry init：load `ui_registry.ncr`（miss／壞 → rebuild）；publish `ui_pages`。
6. mode catalog boot：讀 `modes.ncst`；publish `px_mode_catalog`。
7. schedule init：讀 `schedule.ncc`（miss → parse JSON）→ 寫回。
8. file_action init：註冊 cache file hook；`nc_file_scan_tick()` 首次檢查 manifest：
   缺失／壞 → scan 重建；否則照讀；之後每次 tick 處理 note／manq。
9. OTA／換版後：fw_hash 變 → 下次開機抹 data → 以上 cache 全部 miss 重建；係預期行為。

---

## 4. 操作（clear／rebuild／delete manifest 真正行為）

| 想做 | 做法 | 真正會發生咩 |
|---|---|---|
| 睇 cache 狀態 | `status cache`（NC4／WebMaster `GET /api/status?keys=cache`） | 見 7 slot 狀態、key／gen／hit／miss／bytes／denied／owner；診斷用途 |
| 強制重建 cfg cache | 刪 `/cache/cfg.ncst` → reboot；或改 config 內容 | boot miss 重 parse；背景寫新 cache；成功後 manifest SET（舊 entry 被覆寫） |
| 強制重建 modes | 刪 `/cache/modes.ncst` → reboot | pixel 掃描／remote 會再寫；成功後 SET |
| 強制重建 UI registry | 刪 `/cache/ui_registry.ncr` → reboot | embedded＋FAT 重建；成功後 SET；若壞檔被 loader 刪 → forget＋重建 |
| 強制重建 names | 刪 `/cache/names.ncc` → reboot | 字典重建；**壞格式**才連 layout cache 一齊清（帶 forget）；`NO_MEM`／I/O 唔清 layout |
| 清走 layout cache | 刪 `/cache/<8hex>.ncc`（或用 cleanup／LRU） | 下次切 mode／prebuild 重建；每刪一個 → `forget_file` → manifest DEL |
| 清 stale layout | 改 effects／map／mode 內容 → reboot／reload | key 變；`cache_cleanup_stale()` 清舊 key 並 forget；新 key 重建＋SET |
| 重建 manifest | WebMaster `/api/scan`／`FILE_SCAN`；或刪 `/cache/manifest.ncst` | scan 重新全樹寫 compact manifest；刪 manifest 後下次 tick 自動 reconcile scan 重建（唔係 DEL stub） |
| 清 state cache | 刪 `/cache/state.ncst` → reboot | 由 config JSON 重建；舊檔變 `.bak`；成功後 SET（唔影響 `store.ncst`） |
| 清全部 cache（**危險**） | 唔好直接 `rm /cache/*` | 會連 **`store.ncst`（WiFi 憑證／last mode）** 一齊清；只可以清派生檔，**必須保留 `store.ncst`（同 `.bak`）** |
| 回滾 store | 用 `store.ncst.bak` 覆蓋主檔 → reboot | 主檔壞／唔見時會自動讀 `.bak`；復原後成功寫入會 note；`store` 係權威，唔可以靠 rebuild |
| 睇 cache 檔內容 | WebMaster IDE 點 `.ncst`／`.ncc`／`.ncr`（NC 檢視器）／`GET /api/file?path=/cache/...` | `.ncst`／`.ncc`／`.ncr` 有檢視器；cfg 目前顯示 raw（header 見 §2.1） |
| OTA／換 firmware | `tools/ota.py`／WebMaster `POST /api/firmware` | **fw_hash 變 → 下次開機抹 `/data` 再 seed**；cache／store／WiFi 憑證全清（2026-12-10 定案）；唔係保留 cache |

> 「清 cache」**一定唔可以**包含 `store.ncst`；任何 script／migration 要明確排除佢。

---

## 5. 失敗語義（要明示，唔可以扮成功）

| 情境 | 行為 | 可觀察性 |
|---|---|---|
| 派生 cache 缺失 | 當 miss 重建；行為同冇 cache 一樣 | `status cache`（EMPTY／DEFAULT）＋log |
| cache 壞 magic／版本／size／CRC | 當 miss／重建；corrupt 檔：NCRED 由 loader 刪、state 由 JSON 重建、store 用 `.bak`；刪檔要 forget | log W；manifest 唔留 ghost |
| layout key／ver 唔夾 | 當 miss 重建（舊檔由 cleanup 清）；唔影響播放 | log；manifest DEL |
| NCRED key 唔夾（fingerprint／version） | miss／rebuild；**保留檔案**（唔算壞檔） | log；rebuild 成功後 SET |
| cfg raw hash 唔夾 | miss 重 parse；背景寫新 cache | `status cfg.cache`（hit/parse/load/write/pending） |
| cache 寫入失敗（空間／IO） | 派生 cache：log＋重試（cfg 有限次）／下次 miss；**唔影響來源**；主檔消失要 forget | log W；`pending`／manifest |
| atomic rename 失敗 | 清 `.tmp`；舊檔盡量保留／還原（NCRED `.bak`）；主檔冇咗 → forget | log W；manifest DEL |
| manifest append 失敗 | 唔靜默；set reconcile pending；下次 scan／reconcile 重建 | log W；reconcile pending |
| note／manq ring 滿或 mutex 取唔到 | 丟棄／pending；**唔可以**靜默；DEL 優先保證 | log；`nc_cache_tbl_note_drops()`；pending |
| SHA 失敗（讀檔／算 hash） | 唔寫錯 entry；SET stat 失敗 → DEL；scan 中 SHA 失敗 → scan error（保留舊 manifest） | log W；reconcile |
| manifest header／record 壞／半截 | 由 header 驗證／逐筆 CRC 偵測；自動 scan 重建；舊 manifest 保留到新檔成功 | log；manifest rebuild |
| 寫入 manifest 失敗（scan） | 保留舊 manifest（唔寫殘缺檔）；下次重試 | log W；reconcile |
| `store.ncst` 主檔壞 | 自動讀 `.bak`；`.bak` 都壞 → 明示失敗、當空 DB、**唔覆寫**；寫入成功後 note | log W；`status cfg.db` |
| 來源 JSON 壞／缺 | 回出廠預設（config）或空表（pixel）；大聲 warn；唔會靜默 | log W；cfg DEFAULT／slot EMPTY |
| OOM | cache 建唔到＝miss／唔寫；唔可以當成功 | log；pending／state |
| manager 跨任務讀寫 | 冇 lock；診斷值可能短暫唔一致；唔影響 owner data 正確性 | `status cache` 診斷 |

---

## 6. 架構決策：Option A（保留 `.ncc`，統一框架、唔強求格式）

**2026-12-15 用家拍板 Option A**（全文見
[`px-cache-plan.md`](../00_pm/px-cache-plan.md) §3 拍板決定 與
[`status.md`](../00_pm/status.md) §7.777）。

- **保留** `.ncc` 持久 layout cache、FAT 預算／近似 LRU、cleanup、prebuild；
  NCSTATE／NCSTORE／JSON 各守本份。
- **統一嘅係框架**：`cache_tbl` 7-slot（owner／state／key／gen／hit／miss）、查詢 ops、
  FAT 事件 STALE、file hook → NCMANIF SET／DEL、auto-index、`status cache`、文件。
- **已知邊界（刻意接受）**：`.ncc` 係全套 cache 入面唯一「derived 但持久化＋有自己 FAT LRU」
  嘅例外；必須維持 rebuildable、內容 hash 命名、刪檔通知 manager（已做），
  唔會變成真相（source 永遠係 JSON／NCSTATE／NCSTORE）。
- **唔做**：唔重寫 layout 做 RAM-only、唔做通用 blob cache、唔改 NCSTATE 型別／容量、
  唔搬 cache 格式。
- **何時再考慮 B／C／D**：`.ncc` 維護再出現 ghost／FAT 風險／budget 事故，或 layout 格式／
  RAM 政策大改；若量到 boot／切 mode 時間變得唔重要或 RAM 足夠到完全 RAM-only；
  若真係需要跨 reboot 通用 persistent blob → 先考慮 Option D，唔會塞入 NCSTATE。

> 舊 plan（2026-12-14 版，含 assets_gen／KV／data／32 KB 上限等已放棄設計）已搬去
> [`04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md)；
> 唔好再照舊 plan 做。

### 6.1 `.ncc` 同單一 `.ncst` 嘅取捨（2026-12-15 用家再提出）

- **`.ncc` 現行方式**：content-addressed、每個組合一個檔；好處係 load 一個檔、獨立
  atomic save、可以按 key／mode 做 cleanup／LRU、唔使重寫大量資料。
  代價係**天生要 GC**：key 一變、mode 刪除、modes=0、load 失敗、runtime NCE key 變，
  都要清舊檔；2026-12-15 發現有幾條路徑漏咗，已由 `f39b622e` 補齊（見 §8.3）。
- **單一 layout `.ncst` container**（用家原本偏好）：重建時覆寫同一個檔，冇 per-key
  舊檔累積；NCMANIF 只一條 entry。代價：每次 save 要重寫整份 container
  （大 mode ~460 KB、多 mode 可到 MB 級）、LRU 要按 record 計、要新格式／遷移／測試；
  亦要小心斷電時整份 cache 消失（可重建，但下次要重建全部）。
- **現況**：未改統一 `.ncst`；`.ncc` GC 已補齊並上板驗。要唔要轉 container 等用家拍板。

---

## 7. 已知 remaining debt／風險（honest；final v2 仍未做／未驗；已驗項目列邊界）

| 項目 | 現時狀態 | 影響／備註 |
|---|---|---|
| pixel owner data 並發 snapshot | manager 唔保管 data、冇跨任務鎖；owner data 生命週期由 owner 管（例如 paint 內 reload／換 layout；lookup 回傳 pointer） | 非 owner 任務長時間持有 pointer／同時讀寫有風險；現時靠 owner 自己同步（如 paint plan mutex／render swap）；未做通用 snapshot／lock |
| decode tick I/O | cache note 嘅 stat＋SHA-256 喺 decode tick 做 | 細檔已驗（layout 300 B；manifest 1–3 KB validate 正常）；大檔（例如 ~460 KB layout `.ncc`）最壞 SHA 時間**未量**；仍待量大檔 |
| manager lock／seqlock | `cache_tbl` 欄位 32-bit 對齊但唔保證整筆一致；冇 seqlock | `status cache` 診斷可能短暫唔一致；唔應該用嚟做決策／同步 |
| dual-decoder 並發 | file_action tick（scan／note／manifest）已用 `nc4_bus.c` tick mutex serialize；**command handler 用 static buffers** 仍係兩個 decode task 共用 | handler 由 `s_lock` 序列化大部分；但 dual-decoder 下 static buffer 仍屬剩餘風險，未做 per-decoder buffer；tick 已唔會並行 |
| manifest append-only 膨脹 | DEL 係 stub；只有 full scan 會 compact | 長期大量改動後 manifest 變大；掃描／讀取成本上升；未做自動 compaction |
| LRU eviction 上板驗證 | **已用測試 build 驗**（`2349bd67` + 臨時 `CONFIG_NETCORE_PIXEL_LAYOUT_CACHE_KB=1`）：5 mode 預建 → `快取超預算（768 + 272 > 1024）→ 刪最舊 …`；最終 4 `.ncc`（768 B），manifest 同 FS 一致、全部 200 | 只喺 1 KB 固定預算測試 build 觸發；final image 用預設 0（動態≈FAT free−96 KB），未喺預設預算下自然觸發 |
| schedule.ncc／store.ncst auto-index | **已上板驗**：`STATUS_SET` 加 cred → `/cache/store.ncst` 56 B 入 manifest；臨時 `tasks.json` schedule L4/core0 + `/schedule.json` → `/cache/schedule.ncc` 110 B 入 manifest，`rt` 見 schedule、`排程完成（3 筆）`；測試後 final OTA reset 清走 | 正常 CP-F ModeTest `tasks.json` schedule 係 level -1；要開 task 先會寫 schedule cache（設計如此） |
| cfg 只覆蓋 cfg domain | raw 讀 ~11.7 ms 仍要（NCSTATE 共用 hash）；miss 背景寫 ~200 ms 級；factory reset 後可能 miss 兩次 | 未做其他 domain 開機 cache；cache codec 只在板測（ESP_PLATFORM），host 未直接測 encode/decode |
| names／layout 並發 | `px_layout` 只追蹤當前套用 key；prebuild 出嚟嘅 cache 檔唔逐個反映喺 status；reload 期間由 paint 自己 serialize | 要睇全部 cache 檔用 manifest／filesystem |
| 舊 plan／舊 status 歷史 | §7.770–§7.777 保留作過程記錄（好多中間狀態／舊 API 已過時） | 以本檔＋status final 段為準；見 §10 |
| 大 layout 單檔上限 | `FILE_KB=0` 實務 8 MB；真正護欄係動態總預算；最大實測 ~460 KB | 唔係格式上限；`PREBUILD_MAX=0` 會預建全部 mode（開機成本） |
| manifest reconcile 板上 | clean build 已驗：刪 manifest → reconcile scan 重建；寫壞 header → scan 重建；**record-level 壞 CRC（flip 最後 byte）→ log `記錄壞／截斷` → scan 重建 27 項** | append fail／SHA fail／overflow 需要 fault injection，只有 host／code review；未逐一上板 |
| layout `.ncc` 累積／GC 覆蓋 | **2026-12-15 用家指出並重現**：刪 mode／modes=0／load 失敗／runtime 新 key 時舊 `.ncc` 唔清；已修（`f39b622e`，集中 GC helper；見 §8.3） | 而家所有 lifecycle 路徑都有 GC；但 per-key `.ncc` 仍係多檔＋GC 設計，將來加新路徑要記得叫 cleanup；若要求「重建=覆寫」需改單一 layout `.ncst`（未做） |
| pixel asset 上傳 ack 遺失 | `.part` 指紋修正後，正常上傳唔再即時 reload；但重載／多 mode 預建期間仍偶爾見 `FILE_BEGIN`／`FILE_CHUNK` 等 ack timeout（board session 30 s 自動 abort；重試後成功；5 mode LRU 測試 2/5 PUT client 25 s timeout 但 board 完成） | 未根因；懷疑 NC4／USB reply 或 WebMaster request timeout 同 reload／log 重疊；唔影響 cache 正確性，但上傳體驗要再查 |

> 以上列「未做／未驗」同「已驗但邊界」；唔係「做咗但文件冇寫」；任何新 claim 要附實測或標明未量。

---

## 8. 測試

### 8.1 Host（唔需要板）

```bash
bash tools/hosttest/run_all.sh
```

- **權威清單＝`tools/hosttest/run_all.sh` 的 `TESTS`**；final v2 為 **44 支**
  （新增 `cacheFile_test`）；repo 內 `tools/hosttest/*/run.sh` 共 48 支，其中 4 支唔入 run_all。
  `tools/testenv/policy.json` 的 `host_tests.expected` 已對齊 44。
  最終全綠結果：**44/44 全數通過**（2026-12-15；clean commit `2349bd67` 前後同一 code；含新增
  `pxLayout_test` [3b] range 子集 regression）。
- 同 cache 直接相關：
  | 測試 | 覆蓋 |
  |---|---|
  | `cache_test` | manager registry／owner 閘／publish／gen／bytes／STALE／clear／lookup ops／`on_path_changed` 前綴矩陣（含 exact 根、`/cache` 唔 mark 源 slot）／status JSON 契約（無 `n`）／note ring（容量 16、filter、normalize、SET→DEL 次序、drops） |
  | `cacheFile_test`（新） | NCRED：key version 2 save→load、fingerprint 唔夾（保留檔／stale）、key=NULL、header／payload CRC 壞刪檔、缺檔、atomic save／`.bak` |
  | `ncManif_test` | NCMANIF：SET／DEL／FLAG、`nc_manif_find`、`nc_manif_validate`、壞 CRC（第一筆／payload／path）、截斷／尾段垃圾、SET→DEL 次序 |
  | `pxLayout_test` | NCLAYOUT：key 敏感度（pixel_hint／kind／name_id／step／spacing／offset／speed／reverse／全部 seg 欄位／ver／NCE 值數）、content-only key（同內容唔同 seg_off 同 hash）、atomic save（tmp／覆寫／失敗清 tmp）、load／save、strict 8-hex 檔名規則（schedule.ncc／names.ncc／.layout／.bak／.tmp 唔收） |
  | `pxScan_test` | pixel map／modes 目錄掃描＋registry（host）；FAT cleanup／names migration 唔屬 host 覆蓋 |
  | `modecat_test`／`nameDict_test`／`catalog_test` | modes.ncst／NCNAMES／目錄行為 |
  | `stateBlob_test`／`stateFile_test`／`ncStore_test` | NCSTATE／NCSTORE／`.bak`／atomic 寫入（store 的 note 用 weak 引用；host test 唔 link `cache_tbl`，note 未直接測） |
  | `cfgstruct_test` | cfg parser／struct（cfg cache codec 本身只在 `ESP_PLATFORM` 編譯，host 未直接測） |
- 新增／修改 cache test 要同時更新 `run_all.sh` 同 `policy.json`（`expected`）。

### 8.2 上板驗證（final v2；2026-12-15 clean build `2349bd67`）

- **Build**：ModeTest 1,677,488 B（0x1998b0）、fw `2349bd67`、app `87e3b009`、idf v6.1.1、
  `git_dirty=false`、image sha256 `b76c50e0…`（全文見 `status.md` §7.778）。
- **OTA**：33.04 s；target 0xEAB4；`applied=true`；首 boot `fw_new=1`（factory reset `/data`）。
  CID `0xEAB4`／fw `2349bd67`／app `87e3b009`／rst 3。
- **已驗**：
  1. OTA 後第一次 boot：自動 scan 16 檔 → manifest 17 項；上傳 sample pixel assets 後
     **7/7 slot valid**、manifest 24 項；`/cache/e0d52c27.ncc` 300 B HTTP 200；
     px_layout key 3772066855、bytes 256；開機由快取讀取。
  2. cfg：boot1 miss（背景寫 420612 µs）→ boot2 **HIT**（hit=1、parse_us=0、load_us=2789、
     cfg_us=14954）；state **fast=1**（state_us=3464、hit=1）。
  3. UI registry ver 2：key 1788982811 跨 boot 不變、`ui_registry.ncr` 2676 B、冇 `.bak` → hit。
  4. key 失效：改 used effect（`eyes.step` 1→2）→ key 變 0x2c8c7f56、新 `.ncc` 300 B；
     舊 `e0d52c27.ncc` **HTTP 404**；manifest 只列新 key；log `cache 清理：刪走 1 個舊 key`。
  5. manifest：刪檔 → reconcile scan 重建；寫壞 header → scan 重建；record-level 壞 CRC
     （flip 最後 byte）→ `索引要 reconcile：記錄壞／截斷` → `FILE_SCAN 完成：27 個檔`。
  6. store auto-index：`STATUS_SET` 加 cred → `/cache/store.ncst` 56 B 入 manifest。
  7. schedule auto-index：臨時 `tasks.json` schedule L4/core0 + `/schedule.json` → schedule
     task 啟動、`排程完成（1 cycle、共 3 筆、sent=3、drops=0）`、`/cache/schedule.ncc` 110 B
     入 manifest。
  8. LRU：測試 build（`2349bd67` + 臨時 `CONFIG_NETCORE_PIXEL_LAYOUT_CACHE_KB=1`；dirty
     1,677,280 B／sha `07ea60fd…`／app `1216c09f`／OTA 32.42 s）5 mode 預建 → log
     `快取超預算（768 + 272 > 1024）→ 刪最舊 …`；最終 4 `.ncc`（768 B），manifest 4 項、
     全部 HTTP 200。
- **由板上驗證發現並修正**：
  - `nc_px_layout_build`：`group_fill` 以前用 range 後 `total_need` 做 tmp 上限；group 大過
    range（group 64、range 0:16）會 fill 唔落 → `skip_empty`。改用 `total_full`；
    `pxLayout_test` 加 [3b]。
  - `px_tree_fp`：忽略 `.part/.tmp/.bak`，上傳期間唔再觸發無謂 reload（原本令 FILE_CHUNK
    ACK timeout）。
- **未上板／未觸發（唔好當已驗）**：
  - **append fail／overflow／SHA fail**：需要 fault injection；host `ncManif_test`／`cache_test`
    覆蓋 record CRC、note ring overflow；file_action MANQ／SHA／append 失敗路徑只有 code review。
  - **大 layout SHA 時間**：板上 layout 300 B；~460 KB 大 layout 未量。
  - **LRU 預設動態預算**：只喺 1 KB 測試 build 觸發；final image 預設 0（動態≈FAT free−96 KB）
    未自然觸發。
  - **上傳 ack 偶發遺失**：重載／多 mode 預建時曾見 FILE_BEGIN／CHUNK ack timeout；
    board session 30 s abort、重試成功；未根因。
- **build 身分**：key 失效／store／schedule／record 壞 CRC 喺同一 commit `2349bd67` 的首次
  clean build（sha `a93eebf6…`／app `a81cb0c4`）驗；final 重 build（sha `b76c50e0…`／
  app `87e3b009`）再驗 7/7 valid／layout 300 B／cfg hit／state fast；LRU 用 1 KB 測試 build
  （dirty sha `07ea60fd…`／app `1216c09f`）。code 相同。
- 上板數字只可信「同一板、同一映像、同一 IDF」；跨版本／跨機唔可以比。記錄要寫
  `fw`／`app`／`idf`／板 cid／image sha256。

### 8.3 追加：layout `.ncc` 累積修正（`f39b622e`；2026-12-15 晚）

- **用家指出**：重建／刪 mode 時舊 `/cache/<key>.ncc` 唔移除，會累積。
- **重現**：刪 `/pixel/modes/demo_eyes.json` 後 `/cache/e0d52c27.ncc` 仍 200、manifest 仍在。
- **根因**：`cache_cleanup_stale` 只喺 `cache_prebuild_missing`；而 prebuild 喺
  `modes==0`／`px==0`／alloc 失敗 early-return；`content_reload`／`content_start`
  喺 load 失敗／冇 mode 時喺 prebuild 前 return；runtime `content_apply_mode_locked`
  rebuild 新 key 後冇 GC。
- **修正**：`cache_cleanup_stale(..., keep_key)` 支援 `nkeys==0`（全清）＋keep；
  `layout_cache_cleanup_current(keep_key)` 按目前所有 mode 計有效 key；`modes==0`／
  `px==0`／load 失敗全清；呼叫於 `content_start`、`content_reload`（early-return 前）、
  `cache_prebuild_missing` 開頭、`content_apply_mode_locked` rebuild 後；`PX_LAYOUT`
  slot 同步 clear。
- **上板驗**（clean `f39b622e`：1,677,840 B／app `5a07f4c6`／sha `d4a85e9b…`／
  OTA 33.14 s）：
  - 有 mode → 1 個 `.ncc`；改 `eyes.step` → 只剩新 `2c8c7f56.ncc`，舊 404；
  - 刪 mode → **0 個 `.ncc`**、layout empty、manifest 冇、log
    `cache 清理：刪走 1 個無效 key（有效 key=0、keep=00000000）`；
  - 冇 mode 時放 orphan `deadbeef.ncc` 再 reboot → 404、manifest 冇；
  - re-add mode → 1 個 `.ncc`、**7/7 valid**；reboot cfg HIT（parse 0、load 2780）、manifest 24。
- **`.ncst`**：未改單一 container；取捨見 §6.1。

---

## 9. 新增／修改 cache 檔 checklist

1. 路徑放 `/data/cache/`（邏輯 `/cache/...`）；**唔好**放 `/data/config`（config 只放人改 JSON）。
2. 決定係「派生 cache」（可重建；可安全刪）定「權威 DB」（如 `store.ncst`；唔可以當 cache 刪）；
   如果係權威 DB，唔好放入 layout／cache 清理範圍。
3. 若需要狀態／搜尋：揀一個 `cache_tbl` slot／owner；owner 登記 lookup ops；查詢經 manager ops；
   **唔好**加返 `data`／KV／`get`／`peek` 舊 API。
4. 格式：magic（ASCII、唔加版本數字）＋header `ver`＋長度＋CRC；版本 bump 要令舊 cache 自動 miss，
   唔可以讀錯。格式登記入 `state-storage-format.md` §6 magic 表。
5. 寫檔：atomic（`.tmp`→fsync→rename；舊檔 `.bak` 如適用）；失敗清 `.tmp`；**成功才**
   `nc_cache_tbl_note_file(path)`。
6. 刪檔：cleanup／LRU／migration／corrupt unlink 之後 `nc_cache_tbl_forget_file(path)`；
   清理範圍要只認自己嘅檔（唔好掃到其他 cache／store／manifest）。
7. 失效：來源改動時要 mark STALE／重 publish；`on_path_changed` 前綴映射要覆蓋新路徑。
8. 更新文件：本檔 §2 表、`px-cache-plan.md`、`status.md` final 段、必要時
   `state-storage-format.md`／`pixel-storage-layout.md`／`AGENTS.md`。
9. Host test：加／改 `tools/hosttest/<name>_test`，入 `run_all.sh`，更新 `policy.json` expected。
10. 唔好宣稱未做／未上板嘅事；未量就寫「未量」，未觸發就明示；
    final 驗證結果見 `status.md` §7.778（2026-12-15 clean build／OTA／上板已填）。

---

## 10. 文件導覽（避免再被舊 plan／舊 status 誤導）

| 文件 | 角色 | 幾時睇 |
|---|---|---|
| **本檔** `03_notes/cache-files.md` | **最終權威**（設計＋現況＋操作＋failure＋debt＋tests） | 接手 cache、改 cache、查行為 |
| [`px-cache-plan.md`](../00_pm/px-cache-plan.md) | **final 設計／收尾**：status、架構、決策、remaining、verification 連結 | 想知「點解係咁」、final 範圍 |
| [`04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md) | **歷史 plan 全文**（2026-12-14 版；已過時） | 追溯舊計劃／舊 Task 想法；**唔好照做** |
| [`status.md`](../00_pm/status.md) §7.770–§7.777 | **過程記錄**（2026-12-14～15；中間狀態） | 查某次上板／某個發現嘅歷史；唔係現況 |
| [`status.md`](../00_pm/status.md) §7.778 | **最終驗證數字**（2026-12-15 已填） | 要最新上板／測試數字 |
| [`state-storage-format.md`](state-storage-format.md) | NCSTATE／NCSTORE／NCMANIF／NCMODES／NCNAMES／NCCFGC／NCRED 格式細節 | 改格式／解 blob |
| [`pixel-storage-layout.md`](pixel-storage-layout.md) | pixel 路徑／副檔名／NCLAYOUT／NCNAMES | 改 pixel 儲存 |
| `state-mgr-map.html`／`boot-cache-map.html` | **歷史圖**（2026-12-14；舊 manager 有 KV／data／get） | 只作歷史參考；最新睇本檔 |
| `px-cache-flow.html` | 歷史流程圖（2026-12-14） | 同上 |

> 三邊矛盾時：**程式碼＋最新實測 ＞ 本檔 ＞ `px-cache-plan` ＞ 歷史文件**。
