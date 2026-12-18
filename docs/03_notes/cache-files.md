# 快取系統權威文件（`/data/cache/*.ncst`・`keys.ncst`・`cache_tbl`・失效與索引）

> **定位**：呢份係 **cache 系統唯一總入口／權威文件**（2026-12-15 統一 cache key 字典版）。
> 接手／改 cache 之前**只讀呢份就夠**：定義、不變量、manager、統一字典、真實檔案表、layout 流程、
> 失效、索引、reconcile、操作、failure semantics、已知債、測試。
> **階段狀態（2026-12-15）**：cache 階段**已正式收尾**（`status.md` §7.784）；冇 mandatory
> 下一步；未做嘅只係 non-blocking backlog（見 §7.784）同未 push。
>
> **權威次序**：程式碼＋最新實測 > 本檔 > [`cache-dictionary.md`](cache-dictionary.md)
> （NCDICT 格式／owner contract 細節）> [`px-cache-plan.md`](../00_pm/px-cache-plan.md)（舊 final v2
> 設計，**歷史**）> 更舊文件（[`04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md)、
> `status.md` §7.770–§7.779 過程記錄）。
>
> **本輪變化（2026-12-15，統一 cache key 字典／Option A）**：所有 cache 檔改為 `.ncst`；
> 新增 `/data/cache/keys.ncst`（NCDICT v1）共用 key 字典；layout 由 content-key `<8hex>.ncc`
> 改為 `layout_<mode_id:04x>.ncst`（NCLAYOUT ver 5）；舊 `.ncc`／`.ncr`／`.layout`／`names.ncd`
> 全部退役，boot 清走；payload 格式不變（layout 除外，ver 4→5）。
> 格式／API 細節見 [`cache-dictionary.md`](cache-dictionary.md)。
>
> **驗證**：本輪板＋Web live validation 摘要見 §10.3；最終 build／OTA 數字見 `status.md`
> §7.780–§7.783。**舊 final v2（`.ncc` 年代）數字唔可以當成本輪結果**；正文唔會把舊 plan／舊 status
> 數字當成現況。
>
> **相關**：[`cache-dictionary.md`](cache-dictionary.md)（NCDICT v1 設計）、
> [`pixel-storage-layout.md`](pixel-storage-layout.md)（pixel 路徑／NCLAYOUT）、
> [`state-storage-format.md`](state-storage-format.md)（NCSTATE／NCSTORE／NCMANIF 格式）、
> [`../../web_tools/README.md`](../../web_tools/README.md)（WebMaster 快取頁／API）、
> [`../02_guides/build_and_flash.md`](../02_guides/build_and_flash.md)（OTA＝factory reset）。

---

## 0. 一句話＋不變量

**一句**：`/data/cache` 係**派生快取**嘅家（唯一例外：`store.ncst` 係權威用家 DB）；
所有 payload 都係 **ID-addressed `.ncst`**；`/data/cache/keys.ncst`（NCDICT v1）係共用 key 字典
（`(kind, id)` → 屬性＋payload basename）；`sys/cache` 裡面嘅 `nc_cache_tbl` 只係**狀態登記＋查詢 dispatch registry＋
診斷**，唔係 cache owner；真正寫檔／重建／清理／生命週期由各 owner 負責；cache 檔寫完／刪除經
file hook 自動入 NCMANIF（SET／DEL；`keys.ncst` 自己除外），manifest 由 file_action 驗證／
reconcile／重建。

### 0.1 四種東西，唔好撈亂

| 類 | 位置／例子 | 地位 | 可以刪？ |
|---|---|---|---|
| **來源（source of truth）** | `/data/config/*.json`、`/data/pixel/**/*.json`、`/data/ui/**/*.json`、`/data/schedule.json`、`/data/tft/*.json` | 人改／來源；cache 一定由佢重建 | 由用家決定 |
| **派生 cache（payload）** | `/cache/cfg.ncst`、`state.ncst`、`modes.ncst`、`ui_registry.ncst`、`names.ncst`、`layout_<mode_id:04x>.ncst`、`schedule.ncst`、`manifest.ncst`、**`tft.ncst`** | 可重建；壞／缺只係 miss／慢一次 | ✅ 安全（會自動重建；`tft.ncst` 刪咗下次 boot 由 `/data/tft/*.json` 重打包） |
| **權威用家 DB** | `/cache/store.ncst`（＋`.bak`） | **唔可以重建**（WiFi 憑證、last mode 等，只可由 API 改） | ❌ **唔可以當 cache 刪** |
| **索引** | `/cache/keys.ncst`（NCDICT v1）、`/cache/manifest.ncst`（NCMANIF） | 索引／字典；自己唔入 NCMANIF；`keys.ncst` 可由 fixed descriptors＋owner 重建 | ✅ 刪咗會重建（dynamic entries 由 owner 重新 discover） |

> 舊 `.ncc`／`.ncr`／`.layout`／`names.ncd` **唔再係有效 cache**；boot 清走（見 §2.11、§5.3）。

### 0.2 不變量（改 cache 之前必須保持）

1. **單一 writer（邏輯角色）**：每個 `cache_tbl` slot 只有一個 owner（寫死喺 `nc_cache_tbl.c`）；
   其他 owner `publish` → 回 0、`denied++`。Owner 閘只係邏輯角色閘，唔係 task ownership——
   同一個 owner 可以有多個 task 寫（例如 mode catalog），caller 要自己同步。Manager 唔會代 owner build。
2. **Manager 唔保管 data**：`cache_tbl` 唔持有、唔解讀、唔釋放任何 owner data；
   `lookup` ops 回傳嘅 pointer 係 **owner 嘅 data**，生命週期由 owner 管；
   manager 唔讀寫檔、唔做 GC、唔提供跨任務鎖。
3. **Cache 係派生**：除 `store.ncst` 外，任何 cache payload 缺失／壞／版本唔夾 →
   當 miss 重建，**唔可以**阻止開機或用來源資料；重建完行為同冇 cache 一樣。
4. **ID-addressed，唔用 content-key 檔名**：所有 payload 用 ID／固定名（`cfg.ncst`、
   `state.ncst`、`store.ncst`、`ui_registry.ncst`、`schedule.ncst`、`modes.ncst`、`names.ncst`、
   `manifest.ncst`、`layout_<mode_id:04x>.ncst`、**`tft.ncst`**）。Layout 嘅**內容身份**仍然由 content key 決定，
   但 key 存喺 header（`NCLAYOUT.key`）＋字典 `LAYOUT.source_fp`，唔再係檔名；內容一變 →
   同一個 `layout_<mode_id:04x>.ncst` 被覆寫（唔會累積舊 content-key 檔）。MODE metadata 存喺字典
   `MODE` entry（`id=mode_id`；attrs 見 [`cache-dictionary.md`](cache-dictionary.md) §4.4）。
5. **字典係 key index，唔係 payload**：`keys.ncst`（NCDICT v1）只保管
   `(kind, id)` → flags／owner／state／source_fp／payload basename／size／ver／CRC／attrs；
   payload bytes、build、validate、atomic write 由 owner 做。Fixed entries 由 firmware predeclare，
   唔可以被 remove；dynamic entries（`MODE`／`LAYOUT`）由 owner upsert／remove。**字典唔入 NCMANIF**。
6. **每個持久檔自我驗證**：magic＋version＋長度＋CRC（或 NCSTATE／NCSTORE 信封＋CRC）；
   壞檔當 miss／刪檔重建，**唔可以**靜靜解讀成另一種表。`store.ncst` 額外用 `.bak` 復原。
7. **寫完／刪完要通知索引**：成功寫入 cache 檔後 `nc_cache_tbl_note_file(path)`；
   刪除（cleanup／LRU／migration／corrupt unlink）後 `nc_cache_tbl_forget_file(path)`；
   manifest 唔可以留 ghost entry。**`keys.ncst` 同 `manifest.ncst` 自己唔入索引**（note_normalize／
   scan filter）；`keys.ncst` 唔 note、`manifest.ncst` 自己亦唔 note。
8. **Layout 有 FAT 護欄**：`layout_<mode_id:04x>.ncst` 係「派生＋持久化＋自己 FAT 預算／LRU」嘅例外
   （見 §4）；清理／trim 只認 `layout_<mode_id:04x>.ncst`（＋migration 清舊 `.ncc`／`.layout`），
   **唔可以**碰 `keys.ncst`／`cfg.ncst`／`manifest.ncst`／其他 fixed `.ncst`。
9. **Manager 狀態係診斷**：`state/key/gen/hit/miss/bytes/denied` 係最佳努力；
   跨任務讀寫冇 lock／seqlock，`status cache` 可能短暫唔一致；唔可以用嚟做同步或正確性判斷。
10. **唔靜默降級**：cache 讀寫／驗證／索引／字典 save 失敗要 log／計數／標 pending；唔可以扮成功。
11. **OTA／換韌體＝factory reset**：`fw_hash` 一變，下次開機抹 `/data` 再 seed
    （config、pixel 資產、cache、`store.ncst`、WiFi 憑證全部清）。所以 OTA 後第一次開機
    cache 全 miss 係預期；**唔好**把 OTA 講成「保留 cache／store」。
12. **舊格式只作 migration**：`.ncc`／`.ncr`／`.layout`／`ncd` 唔會再被 load；boot sweep＋owner
    清理會刪走並 `forget_file`；`nc_px_layout_cache_file_key()` 只係 legacy 辨認。

---

## 1. Manager：`sys/cache` 的 `nc_cache_tbl`（狀態登記＋查詢 dispatch＋診斷）

實作：`firmware/components/sys/cache/nc_cache_tbl.{h,c}`。
**唔係 cache owner**：唔持有 data、唔讀寫檔、唔做 GC、唔代 owner 建表／重建、
唔提供跨任務鎖（見 §0.2 第 2、9 條）。**字典 `nc_cache_dict` 係另一個模組**（見 §2、§2.10）。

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

### 1.2 最終 API（2026-12-15 final v2；本輪不變）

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
  filter `.tmp`／`.bak`／`.part`／`/cache/manifest.ncst`／**`/cache/keys.ncst`**；`..` 拒絕。
- 未註冊 hook 前：note 入 ring（容量 16，真正 16，唔再 N-1）；註冊時按序補送；
  ring 滿丟最舊，**丟棄次數**由 `nc_cache_tbl_note_drops()` 報。
  `nc_file_action_init()` 見到有 drop 會要求一次 reconcile scan（避免 boot migration 留 ghost）。
- `on_path_changed(path)` 前綴映射（final）：
  - `/pixel`、`/pixel/...`、`/data/pixel...`（**包括 exact 根**）→ `px_assets`／`px_names`／
    `px_mode_catalog`／`px_layout` 4 個 px slot；
  - `/ui`、`/ui/...`、`/data/ui...` → `ui_pages`；
  - `/config`、`/config/...`、`/data/config...` → `cfg`；
  - `/tft`、`/tft/...`、`/data/tft...` → **字典 `TFT` entry `mark_stale`**（TFT 冇 cache_tbl slot；
    下次 boot `nc_tft_cache_boot()` 比 CRC 重打包）；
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
| `px_layout` | `pixel_paint` | **layout content key**（見 §4.1）；`bytes=cache bytes` | 當前套用中嘅 layout（套用／swap 時 publish；reload 時 clear） | paint 內部；key／bytes 供診斷 |
| `res_index` | `file_action` | manifest `mtime ^ size`；`bytes=manifest 大細`；壞／缺 → `DEFAULT` | NCMANIF 檔案索引 | `nc_file_index_find()` → `nc_manif_find()` |

> 兩個額外持久層**唔係** manager slot：`state.ncst`（L2 派生）與 `store.ncst`（L3 權威 DB）；
> 佢哋唔經 `cache_tbl` 管狀態，只經 file hook 入索引（見 §2.4）。
> **`tft.ncst`** 同 schedule 一樣**唔係** manager slot：只經字典（fixed `tft`）／manifest 管；
> 來源路徑變 → 字典 TFT entry `STALE`，下次 boot 重打包（見 §2.12）。
> **字典** `keys.ncst` 亦**唔係** manager slot；manager 唔讀寫字典（見 §2、§2.10）。

- `px_layout`：**唔再**追蹤所有 key 集合（KV 已移除）。paint 套用 layout 時
  `publish(VALID, key=content key, bytes=cache bytes)`；reload 時 `clear`（→ EMPTY）。
  prebuild 出嚟但未套用嘅 cache 檔**唔會**逐個反映喺 manager；要睇實際檔案／字典見
  WebMaster 快取頁、manifest／filesystem。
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
- 字典 `state` 同 manager `state` 係**兩個獨立嘅狀態**：字典 entry 嘅 VALID／EMPTY 係 payload
  存在性／owner 回報（見 cache-dictionary.md §4.3）；`status cache` 係 runtime slot state。

### 1.5 `status cache`（診斷）

每個 slot：`state`, `key`, `gen`, `us`, `hit`, `miss`, `bytes`, `denied`, `owner`。
**冇 `n`**（KV 已移除）；`hit`／`miss` 係 lookup ops 計數（見 §1.2）。
`status cache` **唔會**列出 dictionary entries（睇字典用 WebMaster `/api/cache` 或 `cache_admin.py`）。
係診斷用途；唔保證跨任務一致（見 §0.2 第 9 條）。

```json
"cache":{"slots":{
  "cfg":{"state":"valid","key":123,"gen":2,"us":15000,"hit":40,"miss":2,"bytes":0,"denied":0,"owner":"boot"},
  "ui_pages":{...},"px_assets":{...},"px_mode_catalog":{...},"px_names":{...},
  "px_layout":{...},"res_index":{...}
}}
```

> 實際 key／gen／hit／miss／bytes 每次開機同板上檔案而變；唔好抄死舊 status 數字。

---

## 2. 統一 key 字典：`/data/cache/keys.ncst`（NCDICT v1）

**完整 wire format、kinds／flags／attrs、fixed touch contract、API 語義、layout reconcile
演算法見 [`cache-dictionary.md`](cache-dictionary.md)。** 呢度只列 cache-files 需要嘅重點。

### 2.1 一句

`keys.ncst` 係 `(kind, id) → entry` 嘅持久 key index：

- **fixed（9 個，predeclare，id=0，唔可以 remove）**：`cfg` → `cfg.ncst`、`state` → `state.ncst`、
  `store` → `store.ncst`、`ui_registry` → `ui_registry.ncst`、`schedule` → `schedule.ncst`、
  `mode_catalog` → `modes.ncst`、`name_dict` → `names.ncst`、`file_index` → `manifest.ncst`、
  **`tft` → `tft.ncst`**；
- **dynamic**：`layout`（`id=mode_id` → `layout_<mode_id:04x>.ncst`，EVICTABLE）、
  `mode`（`id=mode_id` → 冇 payload；attrs `name_id`／`mapping_id`／`assets_hash`／`layout_key`）；
- 字典 init 早過 cfg boot（`main.c` `ph_storage()`：`storage_init()` 後 `nc_cache_dict_init("/data/cache")`）；
- `keys.ncst` 自己係索引：**唔入 NCMANIF**；WebMaster 快取頁直接下載佢；`cache_tbl` note filter 跳過；
- 字典損壞／缺失 → init 重建 fixed；dynamic 由 owner 重新 discover（唔會阻開機）。

### 2.2 檔案表（真實路徑、格式、owner、索引、GC／rebuild）

所有實際檔案在 `/data/cache/`，manifest key／邏輯路徑係 `/cache/...`。
「可重建」欄：✅ = 刪咗下次 miss 自動重建；❌ = 權威，唔可以當 cache 刪。

| 邏輯路徑 | 實際路徑 | 格式／magic／ver | owner | 可重建 | 自動入索引 | GC／LRU | 寫入時機／重建來源 |
|---|---|---|---|---|---|---|---|
| `/cache/keys.ncst` | `/data/cache/keys.ncst` | **NCDICT v1**；32 B header＋84 B records＋CRC | dictionary（`nc_cache_dict`） | ✅（fixed seed；dynamic owner 重建） | ❌ 自己唔入索引 | 無（整份覆寫） | dict init／每次 mutation；fixed descriptors＋owner entries |
| `/cache/cfg.ncst` | `/data/cache/cfg.ncst` | `NCCFGC\0\0` **ver 2**；76 B header＋payload＋CRC | boot（背景 tick） | ✅ | ✅ 成功寫入 `note_file` | 冇（覆寫） | boot miss 後 parse 完 snapshot → heartbeat 背景寫；來源＝5 層 config JSON |
| `/cache/state.ncst`（＋`.bak`） | `/data/cache/state.ncst` | `NCSTATE\0` **ver 2**；30 B header＋sparse TLV＋CRC | state | ✅ | ✅ `nc_state_file_save()` | 冇 | B02／state commit；來源＝config JSON；`.bak` last-known-good |
| `/cache/store.ncst`（＋`.bak`） | `/data/cache/store.ncst` | `NCSTORE\0` **ver 2**（同 NCSTATE 信封） | state（只經 API） | ❌ **權威** | ✅ 成功 flush／migration／`.bak` 復原後 note | 冇 | API 改動時 atomic flush；**永遠唔可以自動重建**；清 cache 要跳過 |
| `/cache/modes.ncst`（＋`.bak`） | `/data/cache/modes.ncst` | `NCMODES\0` **ver 3**；20 B header＋records_crc | mode catalog | ✅ | ✅ `save_now()` | 冇 | local scan／remote 查詢／clear；來源＝`/pixel/modes` 或 remote |
| `/cache/ui_registry.ncst` | `/data/cache/ui_registry.ncst` | **`NCRED\0\0\0` ver 2**（32 B header）＋payload（`UI_REG_CACHE_VER=2`） | lvgl | ✅ | ✅ `save_registry_cache()` | 冇 | registry init／tick 有變；來源＝embedded＋`/ui/pages/*.json` |
| `/cache/names.ncst` | `/data/cache/names.ncst` | `NCNAMES\0` **ver 1**；header＋records＋payload CRC | pixel_paint | ✅ | ✅ `names_save()` | cleanup／trim **跳過** | 四層 pixel JSON 掃描後字典有 dirty 才寫 |
| `/cache/layout_<mode_id:04x>.ncst` | `/data/cache/layout_<mode_id:04x>.ncst` | `NCLAYOUT` **ver 5**；44 B header＋aprog／job／run＋payload CRC | pixel_paint | ✅ | ✅ 成功寫入；刪除 → DEL | **LRU（mtime）＋cleanup（失效／刪 mode）**；只認 `layout_<mode_id:04x>.ncst` | 開機 prebuild／切 mode／reload；來源＝mode＋map＋px＋assets＋NCE；同一 mode id 覆寫同一個檔 |
| `/cache/schedule.ncst`（＋`.bak`） | `/data/cache/schedule.ncst` | `NCSCHED\0` **ver 1**；32 B header＋items＋完整 NC4 幀 | schedule | ✅ | ✅ 成功寫入後 note | cleanup／trim **跳過** | 開機 stat JSON 對 size／mtime；來源＝`/schedule.json` |
| `/cache/tft.ncst`（＋`.bak`） | `/data/cache/tft.ncst` | **`NCTFT\0\0\0` ver 1**；48 B header＋多個 profile entry（`profile[24]`／`source_crc`／`json_len`／`json_crc`／JSON）＋payload CRC | tft（`tft_cache.c`） | ✅（boot 由 `/data/tft/*.json` 重打包） | ✅ 寫入成功後 `note_file("/cache/tft.ncst")` | 冇（整份覆寫；atomic tmp→bak→rename）；count ≤32、payload ≤64 KB；只認 `/data/tft/*.json` 來源 | boot（`nc_tft_install` 開頭）掃 `/data/tft/*.json`＋merge 舊 cache；內容一樣唔重寫；來源已刪保留舊 entry；來源改→rebuild；來源壞→丟 entry；**loader 只讀 cache**（`src=cache`） |
| `/cache/manifest.ncst` | `/data/cache/manifest.ncst` | `NCMANIF\0` **ver 1**；16 B header＋逐筆 CRC records | file_action | ✅（scan 重建） | ❌ 自己唔入索引 | 只由 full scan 重寫 compact | 上傳／刪除／cache note hook／reconcile；見 §5.2 |
| `*.tmp`／`*.bak`／`*.part`／`*.esptmp` | 同目錄 | 暫存／備份 | 各 owner | — | ❌ 永遠唔入索引 | — | atomic 寫入過程；`.bak` 係 last-known-good（state／store／modes／schedule／UI 等） |

> 舊路徑（`/data/pixel/cache/*`、`/pixel/cache/*`、`*.layout`、`names.ncd`、`*.ncc`、
> `*.ncr`、`/data/config/store.ncst`）已唔再屬新框架；migration 會清走／搬走，
> **刪舊檔時要 `forget_file`**，避免 manifest ghost（見 §2.11、§5.3）。
> 所有 cache payload 都係 `.ncst`；`.ncst` 以外嘅舊名只作 legacy 清理。

### 2.3 `cfg.ncst`（Task F，final ver 2）

- 路徑：`/data/cache/cfg.ncst`；magic `NCCFGC\0\0`；**ver 2**；`CFG_CACHE_VER=2`。
- Header（76 B）：magic、ver、hdr_size、`key_all`、`key_hw_drv`、`n_files`、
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
- 字典：`CFG` fixed entry；load 驗證成功（cache HIT）→ `touch(source_fp=key_all, payload_ver=2, VALID, payload_crc=header.crc)`；
  背景寫入成功 → 用同一個 snapshot key＋payload CRC `touch`。
- 重建：刪 `/cache/cfg.ncst` → 下次開機 miss 重 parse，背景再寫；改 config 內容 → raw hash 變 → miss。
- 限制：只覆蓋 cfg；raw 讀仍要（NCSTATE FILE_FP 共用同一 hash）；miss 背景寫仍要 ~200 ms 級
  （off boot path）；factory reset／config 自動補值可能連續 miss 兩次才穩定 hit；
  codec 只在 `ESP_PLATFORM` 編譯，host 測試只覆蓋 parser／struct（見 §10）。
- WebMaster 機器檔檢視器（`/api/ncbin` → `ncbin.py`／`86-ncbin.js`）認得 `NCCFGC`：
  顯示 `key_all`／`key_hw_drv`／`n_files`／`payload_bytes`／`total_bytes`／payload CRC＋
  10 個 section（system／tasks／resources／hardware／devices＋5 個 stat）同各自 size／offset；
  身份標示「cfg 開機快照（config cache；可重建）」。**cfg 係派生 cache，唔係權威**
  （權威來源係 `/config/*.json`＋state override；只有 `store.ncst` 係 PINNED／AUTHORITATIVE）。

### 2.4 `state.ncst` 與 `store.ncst`

- **NCSTATE**（`/cache/state.ncst`，ver 2；30 B header、TLV＋varint、payload CRC）：
  派生快取，可由 config JSON 重建；有 `.bak` last-known-good；`nc_state_file_save()` 成功
  後 `note_file()`。詳細格式與開機語義見 [`state-storage-format.md`](state-storage-format.md)。
  字典：`STATE` fixed entry；header peek 成功（`read()` 快路徑）／decode 成功／save 成功
  → `touch(source_fp=src_hash, payload_ver=2, VALID, crc=0)`。
- **NCSTORE**（`/cache/store.ncst`，ver 2，同 NCSTATE 信封）：
  **權威用家 DB**（WiFi 憑證、last mode 等），**唔可以自動重建**、**唔可以當 cache 刪**；
  主檔壞／唔見 → 自動讀 `.bak` 復原；`.bak` 都壞 → 明示失敗、唔覆寫。
  成功 flush 後 `note_file(NC_DB_PATH)`；legacy `/data/config/store.ncst` migration 搬去
  `/data/cache/store.ncst` 時會 `forget_file` 舊 logical path＋`note_file` 新路徑；
  由 `.bak` 救返（`s_from_bak`）後亦會 note，令 manifest 同現實一致。
  字典：`STORE` fixed entry（PREDECLARED｜PINNED｜AUTHORITATIVE）；load 成功（主檔存在先）／
  由 `.bak` 救返而主檔存在／flush 成功 → `touch(source_fp=gen, payload_ver=2, VALID, crc=0)`；
  主檔唔存在就唔 touch，留 EMPTY 等下次成功 flush。
- 兩者都**唔係** `cache_tbl` 7 個 slot 之一（manager 唔管佢哋嘅 state）；只經 file hook 入索引。
- `state.ncst` 同 NCSTORE **都住 `/data/cache`** —— 任何「清 cache」操作必須跳過 `store.ncst`
  （同 `.bak`），亦要考慮 `state.ncst`（可重建但清咗會 miss 一次）。

### 2.5 `modes.ncst`

- `/data/cache/modes.ncst`；magic `NCMODES\0`；**ver 3**（record 有 `maxF`＋`steps`）；
  20 B header（magic／ver／source／reserved／count／records_crc）＋record（id／maxF／steps／name）。
  舊 ver 1／2 讀得；舊檔開機後由 local 掃描補返並重寫 ver 3。
- Owner＝mode catalog；local scan 或 remote（`0x3101`／`0x3107`）整份覆蓋（last-writer-wins）；
  寫入成功後 `note_file("/cache/modes.ncst")`；開機缺檔／壞檔＝空目錄（唔會死），由掃描重建。
- 字典：`MODE_CATALOG` fixed entry；boot load 成功／`save_now()` 成功 → `touch(source_fp=s_gen
  （未寫過用 source）, payload_ver=3, VALID, crc=0)`；主檔唔存在（只由 `.bak` 救返）就唔 touch。
- 可重建；唔係 user data（last mode 在 `store.ncst`）。

### 2.6 `ui_registry.ncst`（NCRED ver 2）

- `/data/cache/ui_registry.ncst`；**NCRED** 32 B header：magic `NCRED\0\0\0`、version u16、
  codec u8（0=none）、src_size、src_mtime、payload_len、payload CRC、header CRC。
- **version 語義（final 修正）**：`key != NULL` 時 **version 係 key 一部分**，
  `nc_cache_load()` 用 `key->version` 比對 header，**唔再硬 compare `NC_CACHE_VERSION=1`**；
  `key == NULL` 才用預設 `NC_CACHE_VERSION`。
  UI registry 用 **ver 2**（`UI_REG_CACHE_VER=2`，payload 開頭亦有 ver＋count 檢查）；
  key＝registry fingerprint（`src_size=s_src_hash`、`src_mtime=s_src_count`）。
- 舊 bug 影響：硬 compare 會令 ver 2 cache **永遠 miss**，而且每次開機把有效 cache 當
  「header 壞」刪掉。已修；版本唔夾（key 唔中）**只係 miss、保留檔案**，等 rebuild save 覆寫；
  header／payload CRC 壞 → 刪檔＋`INVALID_STATE`，caller 若見檔已冇 → `forget_file`。
- 寫入失敗若主檔消失 → `forget_file("/cache/ui_registry.ncst")`（避免 ghost）；成功 →
  `note_file("/cache/ui_registry.ncst")`。
- 字典：`UI_REGISTRY` fixed entry；load／save 成功 → `touch(source_fp=s_src_hash, payload_ver=2,
  VALID, crc=0)`。
- 舊 `ui_registry.ncr`（＋`.bak`／`.tmp`）：boot 一開機／新 `.ncst` 讀到或寫好後清走＋
  `forget_file("/cache/ui_registry.ncr")`；唔會再讀。
- 重建來源：embedded 預設＋`/ui/pages/*.json`＋`/ui/ui.json`。

### 2.7 `names.ncst`

- `/data/cache/names.ncst`；`NCNAMES\0` ver 1；header（magic／ver／flags／count／strings_bytes／
  payload_crc）＋records（id u32＋len u16＋pad u16＋UTF-8）。
- Owner＝pixel_paint；`names_save()` 有 dirty 才寫，成功後 `note_file("/cache/names.ncst")`。
- 重建：由四層 pixel JSON（effects／map／modes／registry）掃描重建；**只有壞格式
  （`INVALID_STATE`）才 reset 字典＋drop layout cache**（dictionary 嘅 `LAYOUT`／`MODE` entries
  連 payload 清走＋舊 layout 檔）；`NO_MEM`／I/O 失敗／**刪走 `names.ncst`（`NOT_FOUND`）都唔清
  layout**（舊「刪 names→清 cache」講法已作廢）。
- 字典：`NAME_DICT` fixed entry；load 成功（`source_fp=name count`）／save 成功 → `touch(... payload_ver=1, VALID, crc=0)`。
- 舊 `names.ncd`／`names.ncc` cleanup 時要 `forget_file`。
- **layout cleanup／trim 唔碰 `names.ncst`**（只認 `layout_<mode_id:04x>.ncst`＋legacy `.ncc`／`.layout`）。

### 2.8 `layout_<mode_id:04x>.ncst`（NCLAYOUT ver 5）

- 路徑：`/data/cache/layout_<mode_id:04x>.ncst`；magic `NCLAYOUT`；**ver 5**。
- Header（44 B）：magic、ver、**key（content key）**、px、naprog、njobs、nruns、nvals、
  payload_bytes、CRC。payload＝aprog（含 variable-length segments）＋job＋run；
  `nc_px_layout_load()` 驗 magic／ver／key／payload 長度／CRC／表長度，唔夾 →
  `INVALID_STATE`（由 caller 重建）。
- **Key（內容定址；仍然係內容 key）**：
  `nc_px_layout_cache_key(mode_hash, map_hash, px, assets_hash)` 內部再混入
  `NC_PX_LAYOUT_CACHE_VER`（5）同 NCE runtime 值數（`s_nce_values()`）。
  - **冇 `assets_gen`**（已移除；RAM gen 每次 boot 由 0 起，跨 reboot 唔穩定）。
  - `assets_hash`（`nc_px_layout_assets_hash()`）覆蓋所有影響 layout／值流嘅欄位：
    `kind`、`name_id`、`nseg`、`pixel_hint`、`step`、`spacing`、`offset`、`speed`、`reverse`、
    全部 segment 欄位（type／f／l_max／l_lim／phi／end_f／pulse）；唔 hash 顯示用指針同
    `seg_off`。改 `pixel_hint` 會令 key 變。
  - NCE runtime 值數唔在 `assets_hash` 內，所以另行入 key。
  - 任何內容輸入變 → content key 變 → 同一個 `layout_<mode_id:04x>.ncst` header key 唔夾 →
    rebuild 並覆寫同一個檔；字典 `LAYOUT.source_fp` 更新為新 key。
- 字典：`LAYOUT` dynamic entry（`id=mode_id`、`payload=layout_<mode_id:04x>.ncst`、`source_fp=content key`、
  `payload_ver=5`、flags `DYNAMIC|DERIVED|EVICTABLE`）；另外 `MODE` dynamic entry（attrs）。
- 寫入：`layout_cache_save()` 先 `layout_cache_trim()` 檢查預算，再 `nc_px_layout_save()`
  **atomic**（寫 `<path>.tmp` → remove 舊檔 → rename；失敗清 tmp）；**成功才** `note_file(path)`。
- 讀取／重建：切 mode／prebuild 時先試 load，唔啱（缺／壞／ver／key）就 build 再 save；
  pure cache，重建唔影響來源。`content_reload()` 會清 `next_*`（`next_layout`／`next_assets`／
  `next_mode_name_id` 等），避免 reload 後 swap 舊預建 layout；boot reset 共用。
- **GC／LRU、reconcile、MODE attrs、runtime vs boot prebuild、刪 mode 流程：見 §4。**
- 命名 vs key：**查詢按 mode id**；**cache 內容身份係 content key（存 header／字典）**；
  檔名唔係 mode 名，亦唔再係 content key。改內容 → 同一個 mode id 檔被覆寫；改 mode id →
  新檔；舊檔由 cleanup 清。

### 2.9 `schedule.ncst`（NCSCHED）

- `/data/cache/schedule.ncst`；`NCSCHED\0` ver 1；header 32 B（magic／ver／n／repeat／src_size／
  src_mtime／frames_len／CRC）＋8 B/item 索引＋完整 NC4 幀。
- Owner＝schedule task；開機 stat `/data/schedule.json` 對 `(size, mtime)` → 命中直接用（PSRAM）；
  唔夾／壞／ver 唔啱 → parse JSON 重新 encode → atomic（tmp→rename，舊檔 `.bak`）。
- 寫入成功後 `note_file("/cache/schedule.ncst")`；失敗（tmp／rename）→ `cache_state="error"`、
  照用 RAM 重建結果、log W；**唔成功唔 note**（manifest 唔會指住唔存在嘅檔）。
- 字典：`SCHEDULE` fixed entry；cache hit／寫入成功 → `touch(source_fp=FNV-1a(JSON size,mtime)
  非 0, payload_ver=1, VALID, crc=0)`。
- 舊 `schedule.ncc`（＋`.ncc.bak`／`schedule.tmp`）：開機清走＋`forget_file("/cache/schedule.ncc")`；
  新 `.ncst` 寫好／讀到後亦會清（defense in depth）。
- **layout cleanup／trim 唔碰 `schedule.ncst`**；唔計入 layout bytes。
- 可重建；來源＝`/schedule.json`。

### 2.10 `manifest.ncst`（NCMANIF）

- `/data/cache/manifest.ncst`；`NCMANIF\0` ver 1；16 B header＋record：
  `type u8 | path_len u16 | path | payload | crc32 u32`；type 1 SET（size＋sha256＋flags）、
  2 DEL、3 FLAG。
- **逐筆 CRC** 覆蓋 `type..payload`；`nc_manif_find()` 逐筆驗 CRC，壞 CRC 即停；
  `nc_manif_validate(path)` 驗 header＋全部 records（final 新增）。
- 自己唔入索引（scan filter 跳過 `manifest.ncst`、`manifest.json`、`keys.ncst`）；
  可由 FILE_SCAN 重建。**刪咗 manifest** 唔係「cache 檔刪除」：final 會令下次 tick 自動 scan
  重建 header＋records（唔會用 DEL stub 令系統重建），見 §5.2。
- 上傳／刪除／cache note hook 經 manq append；append 失敗／SHA 失敗等會觸發 reconcile。
- 字典：`FILE_INDEX` fixed entry（PREDECLARED｜DERIVED｜INDEX）；append 成功／scan 重建成功／
  開機驗證 OK → `touch(source_fp=mtime^size, payload_ver=1, VALID, crc=0)`。
- **`keys.ncst` 唔入 NCMANIF**：file_action `manif_name_filtered()` 跳過 `keys.ncst`；cache_tbl
  `note_normalize` 亦跳過 `/cache/keys.ncst`；WebMaster `/api/cache` 直接讀字典檔。

### 2.11 暫存、備份、舊路徑（唔入索引）

- `*.tmp`／`*.bak`／`*.part`／`*.esptmp`：暫存／備份；**永遠唔入索引**（note 同 scan 都 filter）。
- `.bak`：state／store／modes／schedule／UI registry／tft 等嘅 last-known-good（唔係所有格式都有；cfg
  用 `.tmp`、manifest 用 `.tmp`）。
- 舊路徑 migration：
  - `/data/pixel/cache/*`（舊 pixel cache）→ 清走；舊 `*.layout`／`names.ncd` 清走；
    unlink 要 `forget_file`；`/data/pixel/cache` dir 清空後 rmdir。
  - `/data/config/store.ncst` → 搬到 `/data/cache/store.ncst`（連 `.bak`）；對舊 logical path
    `forget_file`、新路徑 `note_file`。
  - `/manifest.json`（舊 JSON manifest）→ 由 NCMANIF 取代，scan 成功後 remove；
    `/data/cache/manifest.ncst` 係唯一索引檔。
  - 舊 `.ncc`／`.ncr`／`.layout`／`.ncd` → `nc_cache_dict_init()` sweep＋各 owner 清理（見 §5.3）。
  - 舊 layout 未補零名（`layout_1.ncst` 等）／任何非 canonical 4 位 hex 嘅 `layout_*.ncst` →
    dict boot sweep／paint cleanup 清走＋forget；新 canonical `layout_<mode_id:04x>.ncst` 保留。
- 舊 `.layout`／`names.ncd`／`names.ncc`／`schedule.ncc`／`ui_registry.ncr`／`<8hex>.ncc`
  唔再被 loader 接受；見到就當舊 cache 清／重建。

---

### 2.12 `tft.ncst`（NCTFT；TFT 面板 descriptor cache；2026-12-17）

- 路徑：`/data/cache/tft.ncst`；magic `NCTFT\0\0\0`；**ver 1**；little-endian。
- **Header（48 B）**：magic[8]／ver u16=1／hdr_size u16=48／count u16（≤32）／rsv u16=0／
  payload_len u32（48 之後 bytes）／payload_crc u32（CRC32(payload)）／bytes 24..47 reserved（0）。
- **Entry（36 B header＋JSON）**：`profile[24]`（NUL-padded stem）／`source_crc u32`（CRC32(source
  JSON，CRLF→LF normalize 後））／`json_len u32`／`json_crc u32`（CRC32(JSON)）／JSON（UTF-8，LF）。
  payload = N × entry；count ≤32、payload ≤64 KB。
- **Owner**＝`tft_cache.c`（`nc_tft_cache_boot()`，`nc_tft_install` 開頭呼叫）：
  1. 讀舊 cache（壞→當冇）；2. 掃 `/data/tft/*.json`（`nc_tft_profile_stem()` 只認合法 profile 檔名；
     parse 成功才收；CRLF→LF；計 CRC）；3. merge：來源改（CRC 唔同）→ rebuild；新來源→加入；
     **來源已刪→保留舊 entry**；來源壞／太大／讀唔到→**丟該 entry**（active 壞＝明示失敗，
     唔會用舊 cache 蓋）；4. 排序、build bytes；同舊 raw 一樣→**唔重寫**；5. 有變→atomic
     tmp→bak→rename（`.bak` last-known-good）；寫失敗→刪主檔＋字典 invalid、明示 `ESP_FAIL`；
     6. 寫成功→`note_file("/cache/tft.ncst")`＋字典 `touch(source_fp=active source CRC, payload_ver=1,
     VALID)`；hit（冇重寫）→ touch `VALID`；active 唔喺 set／來源壞→`STALE`／invalid＋失敗
     （active 冇＝`ESP_ERR_NOT_FOUND`）。
- **Loader 只讀 cache**：`tft.c` → `nc_tft_cache_load(profile, …)` 只讀 `/data/cache/tft.ncst`（驗
  header／CRC／entry `json_crc`）；`status display.src` 一律 `cache`。`TFT.profile`＝檔名
  （`<ID>`／`<ID>.json`，strip `.json`）。
- **刪來源**：有 cache 之後刪 `/data/tft/<ID>.json` 照 boot（可切換去已 cache 嘅另一型號）；cache
  記住全部見過嘅 profile。**來源壞**（存在但 parse 失敗／太大／讀唔到）→ 丟 entry；如果係 active →
  明示失敗（唔會靜靜用舊 cache）；兩樣都冇→`panel <ID> 唔存在`。
- **字典**：fixed `TFT`（kind `tft`=11、id 0、payload `tft.ncst`、owner `tft`=10、
  `PREDECLARED｜DERIVED`、payload_ver 1）；`source_fp`＝active 嘅 source CRC。
- **失效**：`/tft`（或 `/data/tft`）路徑變 → `nc_cache_tbl_on_path_changed()` 標字典 TFT entry
  `STALE`（TFT **冇** cache_tbl slot，同 schedule 一樣只經字典／manifest）；下次 boot 重打包後
  `VALID`。
- **manifest**：寫成功 `note_file("/cache/tft.ncst")`（NCMANIF SET）；刪 cache → forget（下次 boot
  重建）；`.tmp`／`.bak` 不入索引。
- **真機驗證（2026-12-17；ST7789 CP-F `0xEAB4`；status §7.789）**：OTA 後 `/data/cache/tft.ncst`
  3,452 B（count=1）；`panel_use --profile ST7789_c` 後 6,856 B（count=2）；**刪 `/data/tft/ST7789_c.json`
  reboot 仍 boot**（`panel=ST7789_c`、`src=cache`）＝cache-only；keys `tft/0` valid、size 跟 cache、
  manifest 含 `/cache/tft.ncst`。host `tft_test` 131／`cacheDict_test` fixed 9／reload 11；**ST7789 PASS**；
  其餘 8 個型號／QSPI／跨硬件切換未上真板。

---

## 3. 字典 key 一覽（fixed 9＋dynamic 2）



快速對照；wire format／flags 全文／API 見 [`cache-dictionary.md`](cache-dictionary.md) §3–§6。

| kind | id | 性質 | payload | flags | owner | ver | `source_fp`（owner 回報） |
|---:|---:|---|---|---|---|---:|---|
| `cfg` | 0 | fixed | `cfg.ncst` | PREDECLARED｜DERIVED | `boot` | 2 | `key_all`；`payload_crc` = header crc |
| `state` | 0 | fixed | `state.ncst` | PREDECLARED｜DERIVED | `state` | 2 | `src_hash` |
| `store` | 0 | fixed | `store.ncst` | PREDECLARED｜PINNED｜AUTHORITATIVE | `state` | 2 | store `gen` |
| `ui_registry` | 0 | fixed | `ui_registry.ncst` | PREDECLARED｜DERIVED | `lvgl` | 2 | `s_src_hash` |
| `schedule` | 0 | fixed | `schedule.ncst` | PREDECLARED｜DERIVED | `sched` | 1 | FNV-1a(JSON size, mtime) |
| `mode_catalog` | 0 | fixed | `modes.ncst` | PREDECLARED｜DERIVED | `mode` | 3 | `s_gen`（未寫過用 source） |
| `name_dict` | 0 | fixed | `names.ncst` | PREDECLARED｜DERIVED | `pixel_paint` | 1 | name count |
| `file_index` | 0 | fixed | `manifest.ncst` | PREDECLARED｜DERIVED｜INDEX | `file_action` | 1 | manifest `mtime ^ size` |
| `tft` | 0 | fixed | `tft.ncst` | PREDECLARED｜DERIVED | `tft` | 1 | active profile 嘅 source CRC |
| `layout` | `mode_id` | dynamic | `layout_<mode_id:04x>.ncst` | DYNAMIC｜DERIVED｜EVICTABLE | `pixel_paint` | 5 | content key |
| `mode` | `mode_id` | dynamic | `""`（冇 payload） | DYNAMIC｜DERIVED | `mode` | 0 | mode hash；attrs 見 §4.3 |

- `source_fp` 係**每個 domain 自己定義嘅不透明指紋**，唔可以跨 domain 比較；`payload_crc` 現時只有
  CFG 填（其他 = 0）；WebMaster verify 唔重算 CRC。
- fixed entries 由 `nc_cache_dict_init()` seed／merge；`refresh_stats()` 按 payload stat 設
  VALID／EMPTY；dynamic `MODE`／`LAYOUT` 由 paint cleanup／prebuild／apply／reload 更新。
- `keys.ncst` 自己唔係 entry、唔入 NCMANIF；`MODE` 冇 payload 係刻意設計（metadata index）。

---

## 4. Layout cache 流程（same-mode_id overwrite、cleanup／LRU、MODE attrs）

Owner：`pixel_paint`（layout）＋ `mode`（`MODE` metadata owner 欄位）；code 主要喺
`firmware/components/tasks/pixel_paint_task/nc_px_paint_task.c`；格式常數／helper 喺
`firmware/components/sw/pixel/{include,asset}/nc_px_layout.{h,c}`。

### 4.1 檔名、key、版本

- `NC_PX_LAYOUT_CACHE_VER` = **5**；payload 名 `layout_<mode_id:04x>.ncst`（4 位 hex；例：mode 1 →
  `layout_0001.ncst`、mode 10 → `layout_000a.ncst`；舊未補零名如 `layout_1.ncst` 只作 migration 清走）；
  helper `nc_px_layout_cache_payload_name()`／`nc_px_layout_cache_payload_mode()`；
- header 仍然存 content key（`NCLAYOUT.key`）；字典 `LAYOUT.source_fp = content key`；
  **content key 唔再係檔名**；
- `nc_px_layout_cache_file_key()` 仍然識別 strict 8-hex `<key>.ncc`，但**只作 migration 清理**；
  新 code 唔會用佢 load／save；
- 舊 `NC_PX_CACHE_OLD_EXT=".ncc"`、`NC_PX_CACHE_OLD_LAYOUT=".layout"`、
  `NC_PX_CACHE_OLD_NAMES="names.ncd"`、`NC_PX_CACHE_OLD_NAMES_NCC="names.ncc"` 只作清理；
  `NC_PX_CACHE_EXT=".ncst"`、`NC_PX_CACHE_NAMES="names.ncst"`。

### 4.2 Load／build／save

- **Load**：`nc_px_layout_load(&layout, path, computed_key, assets)`；path＝`layout_<mode_id:04x>.ncst`。
  驗 magic／ver 5／header key == computed_key／payload 長度／CRC／表長度；任何唔夾 →
  `INVALID_STATE` → caller rebuild。
- **Rebuild**：`nc_px_layout_build(mode, map, assets, inv, 1, &layout)`；成功 → 如 cache bytes
  ≤ 單檔上限 → `layout_cache_save()`（trim → atomic save → 成功先 `note_file()`）→
  `layout_dict_layout_upsert(mode_id, key)`。
  - `content_apply_mode_locked()`（runtime apply）：太大 → 唔存＋`remove(LAYOUT, id, true)`；
    save 失敗 → 唔存＋如 entry 存在就 `remove(LAYOUT, id, false)`。
  - `cache_prebuild_missing()`（開機 prebuild）：太大 → 唔存、唔 upsert；save 失敗 →
    `remove(LAYOUT, id, false)`（如果 entry 存在）。
- **覆寫同一個檔**：內容一改（key 變）→ load header key 唔夾 → rebuild → `nc_px_layout_save()`
  remove 舊檔再 rename 新檔（同一個 path）；**冇 content-key 舊檔累積**。即使 runtime
  `content_apply_mode_locked()` 冇先叫 cleanup，都只會覆寫同一個檔；reload／prebuild 會再
  reconcile dictionary。
- **Runtime prebuild**（`content_prepare_next()`）：只 load／build 落 RAM，**唔寫 cache**
  （paint loop 寫 FAT 363 ms 會掉幀）；load 成功會 upsert `LAYOUT`；build 成功唔會即刻有 payload。
- **開機 prebuild**（`cache_prebuild_missing()`）：load／build＋save 缺嘅 layout；save 成功才
  `note_file`＋upsert；`present`／`built`／`too_big`／`failed` 有 status log。
- **舊檔累積（歷史）**：final v2（`.ncc` 年代）曾因 cleanup 漏 call 而累積舊 key 檔；本輪
  per-mode-id 覆寫＋reconcile，唔會再有 content-key 累積。舊 `.ncc`／`.layout` 由 cleanup／
  legacy sweep 清走＋forget。

### 4.3 MODE／LAYOUT entries reconcile（`layout_cache_cleanup_current()`）

1. 計目前 mode 表：`any = modes && modes->n > 0 && s_content.px != 0`。
2. 若 `any`：逐 mode 揀 map、用臨時 asset 表計 `assets_fp`／layout `key`；
   - `layout_dict_mode_upsert(mode, assets_fp, key)`：mode hash／name_id／mapping_id／assets_hash／
     layout_key 全同 → 唔重寫；否則 upsert `MODE` entry（owner `mode`、DYNAMIC｜DERIVED、
     `source_fp=mode hash`、payload `""`）；attrs 依次係 `attr[0]=name_id`、
     `attr[1]=mapping_id`、`attr[2]=assets_hash`、`attr[3]=layout_key`
     （詳見 [`cache-dictionary.md`](cache-dictionary.md) §4.4）；
   - 計到 key → 記入有效 (mode_id, key) 清單；計唔到 → log warning，唔列入有效清單。
3. 移除 mode 表已經冇嘅 `MODE` entries（`delete_payload=false`）。
4. 逐 `LAYOUT` entry：只保留「mode 仍在 + `source_fp` == 目前 key + `payload` ==
   `layout_<mode_id:04x>.ncst` + payload 檔存在」；否則 `remove(LAYOUT, mode_id, true)`（unlink payload
   ＋forget；entry 清走）；失敗 log warning 並保留（下輪再試）。
5. 掃 `/data/cache`：
   - 舊 `<8hex>.ncc`／`*.layout` → `unlink`＋forget；
   - `layout_<mode_id:04x>.ncst`：只保留「dictionary 有 `LAYOUT` entry、payload 名對、mode 仍在」；
     否則 unlink＋forget。
6. 有刪檔／`!any` 時 log「cache 清理：layout 刪走 N 個檔（有效 mode=...、MODE=...、LAYOUT=...）」。

**呼叫時機（實際 code）**：
- `content_reload()`（`0xF06F`／1 s pixel 指紋變）：`nc_px_layer_load_all()` 之後、任何
  early-return 之前；
- `content_start_pipeline()`（開機）：四層 load 之後、`le != OK`／modes==0 early-return 之前
  （注意 prd 環 `px==0` 會喺更早 return）；
- `cache_prebuild_missing()` 開頭；
- 冇喺 runtime `content_apply_mode_locked()` 開頭叫（同 path 覆寫已經足夠；見 §4.2）。

**`modes==0`／`px==0`／load 失敗**：
- `modes==0`（mode 表空）：`MODE`／`LAYOUT` entries 全清、所有 layout 檔（新＋legacy）清走＋
  forget → manifest DEL；`PX_LAYOUT` slot 同步 clear（reload／start 路徑）。
- `px==0`（仍可能有 mode 表）：`any=false` → 所有 `LAYOUT` entries／payload 清走；仍存在嘅 mode
  嘅 `MODE` entries 保留（mode 表仍有 id）。
- 四層 load 失敗（`le != OK`）：`content_start_pipeline`／`content_reload` 會喺 early-return 前
  叫 cleanup；mode 表可能為空 → 清走 layout。
- Names 字典壞格式（`INVALID_STATE`）：`drop_layout_cache()` 清所有 `LAYOUT`（連 payload）＋
  `MODE` entries，再掃走 `layout_*.ncst`／舊 `<8hex>.ncc`／`*.layout`＋forget；name_id 可能重排，
  唔可以再用舊 layout。`NOT_FOUND`／NO_MEM／I/O 失敗**唔會**清 layout。

### 4.4 預算／LRU（只針對 `layout_<mode_id:04x>.ncst`）

- `layout_cache_scan()` 只計 `layout_<mode_id:04x>.ncst`；fixed `.ncst`／`keys.ncst`／`manifest.ncst`／
  `*.tmp`／`*.bak` 一律唔計、唔碰。
- 單檔上限：`NETCORE_PIXEL_LAYOUT_CACHE_FILE_KB`（>0 用該 KB；未設／0 → **8 MB** 實務上限；
  最大 layout 實測 ~460 KB；唔係 32 KB）。
- 總預算：`NETCORE_PIXEL_LAYOUT_CACHE_KB`（>0 固定）；未設／0 → 動態
  `FAT 剩餘 + 現有 layout bytes − 96 KB`（`PIXEL_CACHE_RESERVE`；保留 config／state／assets／
  OTA 暫存）。FAT 剩餘 − 96 KB ≤ 0 → 唔存（log）。
- `layout_cache_save()`：`need = payload_bytes + 128 B overhead`；`layout_cache_trim(need, skip=path)`：
  超預算就按 mtime 最舊逐個 unlink（skip 剛要寫嘅檔）；每次刪檔 →
  `nc_cache_tbl_forget_file()` → manifest DEL；如果檔名係 `layout_<mode_id:04x>.ncst` →
  `nc_cache_dict_remove(LAYOUT, mode_id, false)`（entry 清走；payload 已 unlink，唔再 forget）；
  刪到夠或冇檔可刪；刪唔到 → log error、回 false（唔存）。
- LRU 係大 mode 安全網；刪咗由 prebuild／apply 重建。`PREBUILD_MAX=0`＝全部預建（開機成本）。
- 新制下 LRU／trim 未見本輪上板自然觸發記錄（舊 final v2 曾以 1 KB 測試 build 驗 per-key trim）；
  見 §9、§10.3。

### 4.5 刪 mode／改內容／刪 layout（行為 summary）

| 操作 | 會發生咩 |
|---|---|
| 刪 `/pixel/modes/<mode>.json` → reload／boot | `load_all` 冇該 mode → cleanup 移除 `MODE`／`LAYOUT` entries、unlink `layout_<mode_id:04x>.ncst`＋forget → manifest DEL；Web `/api/cache` 少 entries；`/api/cache/verify` clean（本輪上板驗過：刪 demo mode → 8 fixed entries、`layout_0001.ncst` 404、manifest DEL；restore → entries 返嚟） |
| 改 effects／map／mode 內容 → reload | content key 變 → cleanup 清舊 `LAYOUT`／payload；apply／prebuild 用**同一個** `layout_<mode_id:04x>.ncst` 重建（header key／`source_fp` 更新）；冇多出 layout 檔（本輪上板驗過） |
| WebMaster 刪 `LAYOUT` entry | API 刪 payload → 送 `0xF06F`；owner reload 後重建（derived cache 可能返嚟） |
| 刪 `layout_<mode_id:04x>.ncst`（Web／手動） | 下次 load miss → rebuild重建同一 path；字典 entry 由 owner upsert（如舊 entry 仍在，cleanup 會先 reconcile） |
| 刪 `names.ncst` | 字典由四層 JSON 重建；**保留 layout**（只有壞格式 `INVALID_STATE` 才 drop layout） |
| 刪 `keys.ncst` | 開機 init 重建 fixed 9；dynamic `MODE`／`LAYOUT` 由 paint cleanup／prebuild／apply 重新 discover；fixed payload 仍在（立即 VALID），但 layout payload 會被 cleanup 當 orphan 清走再由 prebuild／apply 重建（大口 layout 會 rebuild；派生 cache 代價） |
| `modes==0` | cleanup 清走全部 `LAYOUT`／`MODE`（mode 表空）＋layout 檔；`PX_LAYOUT` EMPTY |

---

## 5. 失效、索引、reconcile

### 5.1 失效觸發（來源變 → STALE → owner reload）

| 來源 | 觸發 | 動作 |
|---|---|---|
| FAT 事件（上傳／刪除／rename；file_action `manq`） | `nc_cache_tbl_on_path_changed(path)` | 按前綴 mark 相關 slot STALE（§1.2）；非 `/cache` 亦 mark `res_index` |
| pixel 樹（effects／map／modes／registry） | paint loop 每 ~1 s 對名＋size＋mtime 指紋；或 `PX_ASSETS==STALE` | `content_reload()`（唯一 writer；清 `next_*`、重掃、重算 layout key、cleanup、重 publish）；**注意：仍然掃 JSON**（見 §9） |
| UI registry | tick 見 gen 變／STALE | republish `ui_pages`；fingerprint 變 → rebuild cache |
| config | 改 `/config/*.json` → STALE | 下次 boot／reload 由 raw hash 判斷 miss；cfg cache 亦會失效 |
| TFT 來源 | 改／刪 `/data/tft/<ID>.json`（NC4 `/tft/...`、FAT 事件）→ `on_path_changed()` 標字典 TFT entry **STALE** | TFT 冇 cache_tbl slot；下次 boot `nc_tft_cache_boot()` 掃來源、比 CRC 重打包；有 cache 後刪來源照 boot（entry 保留）；來源改→rebuild；來源壞→丟 entry（active 壞＝明示失敗） |
| manifest 變 | `res_sync()`：key（mtime^size）變或 STALE | 重新 publish `res_index` |
| cache 檔自己寫入 | `/cache/...` path 唔 mark 源 slot | 只入索引（note hook）；唔會令 owner 重建 |

> **唔靠 `0xF06F`**：自動失效係 FAT 事件＋指紋／STALE；`0xF06F` 只係測試／量測指令（WebMaster
> 快取頁 Scan／Delete 會送佢令 owner 背景 reconcile）。

### 5.2 索引管線（cache 檔自動入 NCMANIF）

```text
owner 寫完檔 ──► nc_cache_tbl_note_file("/cache/x")   （刪除 → forget_file）
                    │ normalize：/data/... → /...；filter .tmp/.bak/.part/manifest.ncst/keys.ncst
                    ▼
          hook 未註冊 → ring 16 暫存（滿丟最舊、note_drops++）
                    │ hook 註冊（file_action init）補送；drops>0 → reconcile scan
                    ▼
   file_note ring（file_action；FNOTE_MAX=32）──► decode tick 每次處理一筆
                    ├─ present=false → manq_push(DEL)
                    └─ present=true  → 同一 handle 取 size＋sha256 → manq_push(SET)
                    ▼
   manq（MANQ_MAX=64）──► decode tick append manifest（fsync）──► res_sync() publish res_index
                    ▼
   WebMaster GET /api/manifest、GET /api/file?path=/cache/... 即見（唔使手動 FILE_SCAN）
```

- **Filter**：
  - `cache_tbl` note：`.tmp`／`.bak`／`.part`／`manifest.ncst`／**`keys.ncst`**；
  - file_action `manif_name_filtered()`：`manifest.json`／`manifest.ncst`／**`keys.ncst`**／
    `.tmp`／`.bak`／`.part`／`.esptmp`；
  - **所有其他 `.ncst`（cfg／state／store／modes／ui_registry／names／schedule／layout／tft）入索引**；
  - `keys.ncst` 唔入索引：WebMaster 快取頁直接讀；`cache_admin.py` 直接讀檔。
- **Final 可靠性**（final v2 起；本輪只加 keys.ncst filter／dictionary touch）：
  - **並發**：兩個 decode task 會各自跑 loop；`nc4_bus.c` 加 tick mutex 令 file_action tick
    **同一時間只有一個 decoder 推進一步**（另一個今輪跳過）。呢個係 serialize，唔係「單一 owner」；
    command handler 嘅 static buffers 仍屬 dual-decoder 剩餘風險（見 §9）。
  - **Ring 真正容量**：`FNOTE_MAX=32`、`MANQ_MAX=64`（heap／PSRAM 優先）；滿：丟最舊／最新保留、
    log、`reconcile_request()`。
  - overflow／mutex 取唔到／append 失敗／SHA 失敗／stat 失敗：**唔靜默**；
    set reconcile pending＋log；DEL 保證送達；SET stat 失敗 → push DEL；
    `manq_apply_one()` 失敗仍 `on_path_changed`／`res_sync` 並 pending。
  - `file_note_process_one` 對 present=true 但檔案唔存在 → 排 DEL＋reconcile（唔留 ghost）；
    SHA 讀取／hash 失敗 → 只 reconcile（唔寫錯 entry；由 scan 補正）。
  - SET 嘅 size 同 SHA 由**同一個 open handle** 攞（`fstat`＋邊讀邊 hash），避免「stat 之後被
    atomic rename 換走 → 舊 size＋新 sha」嘅不一致 entry。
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
  - `schedule.ncst`：`nc_sched_task.c` 寫入成功後 `note_file("/cache/schedule.ncst")`。
- **TFT cache 自動索引**（2026-12-17）：`tft.ncst` 寫入成功後 `nc_tft_cache_boot()` 叫
  `nc_cache_tbl_note_file("/cache/tft.ncst")`（NCMANIF SET）；內容一樣冇重寫就唔再 note。
- **字典**：`keys.ncst` 自己唔 note、唔入 manifest；dictionary mutation 只寫 `keys.ncst`。
- **索引範圍**：所有 cache payload（cfg／state／store／modes／ui_registry／names／layout／schedule／tft）
  成功寫入後都應自動入 manifest；`manifest.ncst` 自己、`keys.ncst`、`.tmp`／`.bak`／`.part`
  除外。實際 manifest 項目數視板上檔案，唔係固定常數。

### 5.3 開機次序（同 cache 有關）

1. B02 `storage_init()`：換韌體／`fs_format` → 抹 `/data` 並 seed；否則 mount＋seed（缺檔才寫）。
2. **`nc_cache_dict_init("/data/cache")`**：mkdir → sweep legacy（`.ncc`／`.ncr`／`.layout`／
   `names.ncd` 等；清走＋forget）→ load／rebuild `keys.ncst` → seed／merge fixed → stat →
   save（如需要）。呢個時候 file hook 未註冊：forget notes 入 ring；drop 的話 `nc_file_action_init()`
   會要求 reconcile。
3. `nc_cfg_boot()`：raw prefetch → `cfg.ncst` hit？→ 還原 base structs 或 parse；
   miss 排隊背景寫 snapshot；hit 成功 → dictionary `CFG` touch。之後 `nc_state_boot_sync()`（NCSTATE；
   read／load 成功 touch `STATE`）、`nc_cred_boot()`（NCSTORE；load／`.bak` touch `STORE`）、
   `nc_state_apply_to_cfg()`（套 state）、`nc_cfg_merge_cores()` 等。
4. `ph_storage()` 尾：publish `cfg` slot（VALID／DEFAULT）。
5. pixel load：`/pixel` 掃描 → names（`names.ncst`；touch `NAME_DICT`）＋assets（`px_assets`／
   `px_names`）；`layout_cache_cleanup_current()` reconcile `MODE`／`LAYOUT`；prebuild／切 mode
   建 layout（`layout_<mode_id:04x>.ncst`）；`px_layout` publish 套用中嘅 key。
6. UI registry init：load `ui_registry.ncst`（miss／壞 → rebuild；legacy `.ncr` 清走；touch
   `UI_REGISTRY`）；publish `ui_pages`。
7. mode catalog boot：讀 `modes.ncst`（touch `MODE_CATALOG`）；publish `px_mode_catalog`。
8. schedule init：讀 `schedule.ncst`（miss → parse JSON）→ 寫回（touch `SCHEDULE`）。
9. file_action init：註冊 cache file hook；`nc_file_scan_tick()` 首次檢查 manifest：
   缺失／壞 → scan 重建；否則照讀（驗證 OK → touch `FILE_INDEX`）；之後每次 tick 處理 note／manq。
10. display backend boot（`nc_tft_install`）：`nc_tft_cache_boot()` 掃 `/data/tft/*.json`、merge 舊
    `/data/cache/tft.ncst` → 寫 cache（成功才 note＋touch `TFT`）；`tft.c` loader 之後只讀 cache。
    TFT 冇 cache_tbl slot；字典 fixed `TFT`／manifest 「`/cache/tft.ncst`」係唯一登記。
11. OTA／換版後：fw_hash 變 → 下次開機抹 data → 以上 cache 全部 miss 重建；係預期行為。

> 字典 init 早過 cfg boot，所以 fixed entries 一開始就有；dynamic entries 喺 pixel load／prebuild
> 之後出現。`keys.ncst` 唔存在時第一次 init 會即刻 seed fixed＋save，之後 boot 過程再逐步
> touch／upsert。

---

## 6. 操作（clear／rebuild／delete／verify／CLI）

### 6.1 WebMaster 快取頁／API（摘要）

| 想做 | 做法 | 真正會發生咩 |
|---|---|---|
| 睇字典／entries | WebMaster 左側「快取」`#cache`；或 `GET /api/cache` | 下載 `/cache/keys.ncst` → entries／summary／issues；missing／corrupt 回 200 + `ok:false`（UI 有提示）；**唔經 manifest** |
| 觸發 reconcile | 快取頁「Scan／Reconcile」；或 `POST /api/cache/scan` | 送 `0xF06F`（expect `0xF070`）＋`0x200B FILE_SCAN`；兩個獨立試；0xF06F 只排隊，等約 1 秒再 Refresh |
| 驗證字典＋payload | 快取頁「Verify」；或 `POST /api/cache/verify` | 存在／大小／頭 64 B magic+ver／manifest；missing 但 state=empty 允許；manifest／legacy／orphan 係 warning；**唔重算 payload_crc** |
| 刪 dynamic cache entry | 快取頁「刪除 entry」；或 `POST /api/cache/delete` `{kind,id}` | 只准 dynamic／非 pinned；刪字典指明的 payload → 送 `0xF06F`；derived cache 可能重建；fixed／pinned 回 409 |
| 睇 cache 狀態 | `status cache`（NC4／WebMaster `GET /api/status?keys=cache`） | 見 7 slot 狀態、key／gen／hit／miss／bytes／denied／owner；**唔包括 dictionary entries**；診斷用途 |
| 用 CLI 檢查下載檔 | `python3 tools/cache_admin.py ...`（見 §6.2） | 解析 `keys.ncst`／payload 檔／目錄；legacy／CRC／magic／size 檢查；預設 exit code 反映 valid 與否 |

### 6.2 Host CLI `tools/cache_admin.py`

新系統嘅離線檢查工具（純 Python stdlib，唔使板；只讀檔）：

```bash
# 只睇字典（header／entries／CRC／flags／kinds／owners）
python3 tools/cache_admin.py /cache/keys.ncst

# 建議：下載成個 cache 目錄，再 cross-check 字典＋payload＋legacy
# （manifest.ncst 會當 fixed payload 驗 format／CRC；唔做 manifest membership cross-check）
python3 tools/cache_admin.py /path/to/cache_dir
# 目錄模式會：
#   · 搵 keys.ncst；parse／validate NCDICT（header、CRC、records、fixed drift、flags）
#   · 逐 entry 檢查 payload 存在／大小／magic／ver／header CRC（known formats）／payload CRC
#   · 檢查 layout header key == 字典 source_fp
#   · 列出唔屬於字典嘅 orphan .ncst；warn legacy .ncc／.ncr／.layout／.ncd
#   · 有 error → 非 0 exit；legacy／warning → warn 但可以 exit 0

# 單一 payload（magic／ver／payload CRC／header CRC 等）
python3 tools/cache_admin.py /cache/cfg.ncst /cache/ui_registry.ncst
python3 tools/cache_admin.py /cache/layout_0001.ncst
python3 tools/cache_admin.py /cache/tft.ncst    # NCTFT：48 B header、entries、source_crc／json_crc、payload CRC

# 內建 fixture selftest（唔需要任何裝置檔）
python3 tools/cache_admin.py --selftest
```

- 由板下載（WebMaster API 可直接拿；或用 `tools/nc4_file.py`）：

```bash
python3 tools/nc4_file.py --port <PORT> get /cache/keys.ncst ./keys.ncst
python3 tools/cache_admin.py ./keys.ncst
```

- 支援 `--json` 輸出（machine-readable；UI／腳本用）。
- Legacy `.ncc`／`.ncr`／`.layout`／`.ncd` 檔案：目錄模式會 warn；單獨傳入會當 invalid input（非 0）。
- 規則：未知副檔名／magic、壞 header／CRC、truncated、payload 名唔安全、layout key 對唔上 →
  error；空 state 但缺 fixed payload → 唔當 error（同 verify 語義一致）；字典 `payload_crc=0`
  只顯示（唔會用字典欄位重算），各格式自己 header／record／payload CRC 照驗。

### 6.3 手動操作（clear／rebuild／delete manifest）

| 想做 | 做法 | 真正會發生咩 |
|---|---|---|
| 強制重建 cfg cache | 刪 `/cache/cfg.ncst` → reboot；或改 config 內容 | boot miss 重 parse；背景寫新 cache；成功後 note＋dictionary `touch`（舊 entry 被覆寫） |
| 強制重建 modes | 刪 `/cache/modes.ncst` → reboot | pixel 掃描／remote 會再寫；成功後 note＋touch |
| 強制重建 UI registry | 刪 `/cache/ui_registry.ncst` → reboot | embedded＋FAT 重建；成功後 note＋touch；若壞檔被 loader 刪 → forget＋重建 |
| 強制重建 names | 刪 `/cache/names.ncst` → reboot | 字典重建；**壞格式**才連 layout 一齊清（帶 forget）；`NO_MEM`／I/O／`NOT_FOUND` 唔清 layout |
| 清走 layout cache | Web 快取頁刪 `LAYOUT` entry；或刪 `/cache/layout_<mode_id:04x>.ncst`；或用 cleanup／LRU | 下次切 mode／prebuild／reload 重建；每刪一個 → `forget_file` → manifest DEL；WebMaster delete 後 owner reload 會重建（derived cache 返嚟）；不想重建就刪 mode 來源 |
| 清 stale layout | 改 effects／map／mode 內容 → reload／reboot | content key 變；cleanup 清舊 `LAYOUT` entry＋payload；同一個 `layout_<mode_id:04x>.ncst` 重建＋SET；冇多檔累積 |
| 刪 mode（真正移除） | 刪 `/pixel/modes/<mode>.json` → reload／reboot | cleanup 清 `MODE`／`LAYOUT` entries、`layout_<mode_id:04x>.ncst` 刪＋forget → manifest DEL；Web 快取頁少 entries；本輪上板驗過 |
| 重建 manifest | WebMaster `/api/scan`／`FILE_SCAN`；或刪 `/cache/manifest.ncst` | scan 重新全樹寫 compact manifest（skip `keys.ncst`）；刪 manifest 後下次 tick 自動 reconcile scan 重建（唔係 DEL stub） |
| 清 state cache | 刪 `/cache/state.ncst` → reboot | 由 config JSON 重建；舊檔變 `.bak`；成功後 note＋touch（唔影響 `store.ncst`） |
| **清／重建 TFT cache** | 刪 `/cache/tft.ncst` → reboot；或改／新增／刪 `/data/tft/*.json` → reboot | boot 由 `tft_cache.c` 掃 `/data/tft/*.json` 重打包（舊 cache 做 merge 基礎；cache 冇咗就只保留來源仍存在嘅 profile）；來源已刪嘅 entry 會隨 cache 消失；來源都冇 → `panel <ID> 唔存在`；成功寫入先 note＋touch `TFT` |
| **刪 TFT 來源（保留 cache）** | 刪 `/data/tft/<ID>.json` → reboot | **cache entry 保留、照 boot**（`src=cache`）；可切換去已 cache 嘅另一型號；想徹底移除該 profile → 同時刪 `/cache/tft.ncst` 再 boot（cache 只由來源重建） |
| 清全部 cache（**危險**） | 唔好直接 `rm /cache/*` | 會連 **`store.ncst`（WiFi 憑證／last mode）** 一齊清；只可以清派生檔，**必須保留 `store.ncst`（同 `.bak`）**。可清派生清單：`cfg.ncst`／`state.ncst`（可重建）／`ui_registry.ncst`／`modes.ncst`／`names.ncst`／`schedule.ncst`／`layout_*.ncst`／`tft.ncst`／`manifest.ncst`／`keys.ncst`（keys 可由 fixed＋owner 重建）。**唔好當 `keys.ncst` 係 user data**，但 delete 佢會令 dynamic metadata 短暫消失（owner 重建）。 |
| 回滾 store | 用 `store.ncst.bak` 覆蓋主檔 → reboot | 主檔壞／唔見時會自動讀 `.bak`；復原後成功寫入會 note＋touch；`store` 係權威，唔可以靠 rebuild |
| 睇 cache 檔內容 | WebMaster 快取頁（`keys.ncst` 結構化）；`tools/cache_admin.py`；`xxd`；WebMaster IDE NC 檔檢視器 | `.ncst` 係 binary；`cache_admin.py` 解 header／CRC；IDE 檢視器覆蓋部分格式（見 web_tools/README.md） |
| OTA／換 firmware | `tools/ota.py`／WebMaster `POST /api/firmware` | **fw_hash 變 → 下次開機抹 `/data` 再 seed**；cache／字典／store／WiFi 憑證全清（2026-12-10 定案）；唔係保留 cache |

> 「清 cache」**一定唔可以**包含 `store.ncst`；任何 script／migration 要明確排除佢。
> `keys.ncst` 唔入 NCMANIF，但係 cache 目錄嘅一部分；清全部 derived cache 時可一齊清（會被重建）。

---

## 7. 失敗語義（要明示，唔可以扮成功）

| 情境 | 行為 | 可觀察性 |
|---|---|---|
| 派生 cache 缺失 | 當 miss 重建；行為同冇 cache 一樣 | `status cache`（EMPTY／DEFAULT）＋log；字典 fixed `EMPTY`（init re-stat／caller `refresh_fixed`；冇自動 caller） |
| cache 壞 magic／版本／size／CRC | 當 miss／重建；corrupt 檔：NCRED 由 loader 刪、state 由 JSON 重建、store 用 `.bak`；刪檔要 forget | log W；manifest 唔留 ghost |
| `keys.ncst` 缺失／header 壞／CRC 壞／record 唔合法（含 kind→payload 錯）／duplicate | init 重建 fixed 9；dynamic（MODE／LAYOUT）由 owner 重新 discover；fixed payload 仍在（立即 VALID）；layout payload 會被 cleanup 清走再重建 | log W「keys.ncst ... → 重建」；Web `/api/cache` `ok:false` 或重建後正常 |
| 字典 save 失敗（空間／IO） | RAM 已更新；回 false＋log W；下次 mutation／init 再試；唔可以扮成功 | log W；`touch`／`upsert`／`remove` 回 false；Web 可能見舊字典 |
| 字典 record payload 名唔安全（`/`、`\`、`..`）／kind→payload 唔對（LAYOUT 指向 fixed 檔／另一 id／MODE 有 payload） | load 當壞檔重建（成個字典）；`upsert` 拒絕；`remove(..., true)` 亦拒絕 fixed payload 名（defense-in-depth，唔會刪 `store.ncst` 等） | log W；caller 回 false；Web 409／`bad_dictionary` |
| 字典 remove fixed／pinned／authoritative | 拒絕、log W、回 false；Web 409 | log；API detail |
| TFT 來源壞（active） | 丟該 cache entry、**明示失敗**（`ESP_ERR_INVALID_ARG`；唔會用舊 cache 蓋新來源）；log「來源 … 壞 → 丟 cache entry」／「panel … 來源壞 → 清該 entry、明示失敗」 | log E；`status display.en=0`／`last_err`；修好來源再 reboot 即可 rebuild |
| TFT 來源同 cache 都冇 | `ESP_ERR_NOT_FOUND`；`panel <ID> 唔存在`（明示；冇 fallback） | log E；`status display`；`panel_use.py` 上傳或 project seed |
| TFT cache 壞（magic／ver／CRC／NCTFT 錯） | 當冇舊 cache：boot 由 `/data/tft/*.json` 重打包；來源都冇 → 冇 cache、明示失敗 | log W；`cache_admin.py /cache/tft.ncst`；boot log `cache rebuilt` |
| TFT cache 寫入失敗 | 刪主檔＋字典 invalid、明示 `ESP_FAIL`（唔用舊 cache 蓋新來源） | log E「cache 寫入失敗 → 明示失敗」；`status display` |
| TFT 來源改（CRC 唔同）／新來源 | boot rebuild／加入該 entry（來源檔名＝profile）；成功→寫 cache＋note＋touch `TFT` | boot log `cache rebuilt`；`status display.src=cache` |
| TFT 來源已刪（cache 有） | **保留 cache entry**、照 boot（可切換已 cache 型號）；active 唔喺 set 且 cache 都冇 → `ESP_ERR_NOT_FOUND` | `status display.src=cache`；`cache_admin.py` 對照字典 `tft` entry |
| layout key／ver 唔夾 | 當 miss 重建（同 path 覆寫）；舊 entry 由 cleanup 清；唔影響播放 | log；manifest SET 新 size／SHA；字典 `source_fp` 更新 |
| NCRED key 唔夾（fingerprint／version） | miss／rebuild；**保留檔案**（唔算壞檔） | log；rebuild 成功後 SET |
| cfg raw hash 唔夾 | miss 重 parse；背景寫新 cache | `status cfg.cache`（hit/parse/load/write/pending） |
| cache 寫入失敗（空間／IO） | 派生 cache：log＋重試（cfg 有限次）／下次 miss；**唔影響來源**；主檔消失要 forget；layout save 失敗移除字典 entry | log W；`pending`／manifest／`cache 寫入失敗` |
| atomic rename 失敗 | 清 `.tmp`；舊檔盡量保留／還原（NCRED `.bak`）；主檔冇咗 → forget | log W；manifest DEL |
| manifest append 失敗 | 唔靜默；set reconcile pending；下次 scan／reconcile 重建 | log W；reconcile pending |
| note／manq ring 滿或 mutex 取唔到 | 丟棄／pending；**唔可以**靜默；DEL 優先保證；boot note drop → reconcile scan | log；`nc_cache_tbl_note_drops()`；pending |
| SHA 失敗（讀檔／算 hash） | 唔寫錯 entry；SET stat 失敗 → DEL；scan 中 SHA 失敗 → scan error（保留舊 manifest） | log W；reconcile |
| manifest header／record 壞／半截 | 由 header 驗證／逐筆 CRC 偵測；自動 scan 重建；舊 manifest 保留到新檔成功 | log；manifest rebuild |
| 寫入 manifest 失敗（scan） | 保留舊 manifest（唔寫殘缺檔）；下次重試 | log W；reconcile |
| `store.ncst` 主檔壞 | 自動讀 `.bak`；`.bak` 都壞 → 明示失敗、當空 DB、**唔覆寫**；寫入成功後 note＋touch | log W；`status cfg.db` |
| 來源 JSON 壞／缺 | 回出廠預設（config）或空表（pixel）；大聲 warn；唔會靜默 | log W；cfg DEFAULT／slot EMPTY |
| OOM | cache 建唔到＝miss／唔寫；唔可以當成功；字典 RAM 分配失敗退 internal 128 entries | log；pending／state |
| manager 跨任務讀寫 | 冇 lock；診斷值可能短暫唔一致；唔影響 owner data 正確性 | `status cache` 診斷 |
| 字典 lookup pointer | 只保證呼叫當刻；跨 mutation 持有會失效 | 文件／code review |
| 舊檔 cleanup 失敗（刪唔到） | log error（`errno`）；下次 boot 再試；manifest 可能短暫留 ghost，由 reconcile scan 修正 | log W／E |

---

## 8. 決策沿革：final v2 → 統一 dictionary（唔好再照舊 plan 做）

### 8.1 歷史（2026-12-15 final v2；`.ncc` 年代）

- manager 降級 registry／diagnostics；layout content-key `<8hex>.ncc`（NCLAYOUT ver 4）；
  UI `ui_registry.ncr`、names／schedule `.ncc`；cfg／state／store／modes／manifest `.ncst`；
  manifest 逐筆 CRC＋reconcile；GC 只認 strict 8-hex `<key>.ncc`；曾有 `.ncc` 累積修正。
- 呢啲細節保留喺 `status.md` §7.770–§7.779、`px-cache-plan.md`（已標歷史）、
  `04_evolution/cache-plan-history.md`；**唔係現況**。

### 8.2 本輪（統一 cache key 字典／Option A）

- **所有 cache 檔 `.ncst`**；`keys.ncst`（NCDICT v1）做共用 key index；fixed 8 個 predeclare（2026-12-17 加 `tft` → fixed 9）；
  dynamic `MODE`／`LAYOUT`；layout 改 `layout_<mode_id:04x>.ncst`（content key 入 header／`source_fp`）；
  舊 `.ncc`／`.ncr`／`.layout`／`names.ncd` 退役＋boot sweep；payload 格式不變（layout ver 5）。
- **原因**：舊制檔名／副檔名唔一致、WebMaster 要掃 manifest／檔名；content-key 檔名令 cleanup／
  GC 容易漏；用 dict 可以統一講 key 屬性、owner、state、layout attrs，並令 layout 用 ID 命名、
  重建＝覆寫同一個檔。
- **代價／邊界**：
  - `keys.ncst` 係多一個索引檔（雖然唔入 manifest）；字典每次 mutation 整份重寫；
  - layout 仍然每個 mode 一個檔（`layout_<mode_id:04x>.ncst`），唔係單一 container；受 FAT 預算／LRU
    保護；舊 key 唔會累積但每個 mode 仍有一個檔；
  - fixed `source_fp`／`payload_crc` 仍然係 domain-defined／多數 0；verify 深度有限；
  - pixel 來源仍然 boot 掃 JSON；字典只持久化 metadata，唔係 pixel catalog。
- **重訪條件**：如果 layout 需要單一 container／字典需要跨 reboot 真 incremental／需要通用
  persistent blob，或者 dictionary 整份重寫成本變成問題 → 重新評估；目前先保持簡單、可重建。
- **2026-12-15 後續檢視（用家確認維持現時方案）**：再討論過「所有 payload 合併成一個
  container、內部做 record 分區」；結論係**維持 per-ID payload**（當時 fixed 8 個 `.ncst`；2026-12-17 加 `tft` → 9 個＋
  `layout_<mode_id:04x>.ncst`）＋共用 `keys.ncst`。原因：layout 124 B–460 KB，重建／LRU／
  eviction 需要逐個檔 atomic 覆寫或 unlink；合併 container 要 append＋compaction 或 COW，
  會返到 GC／大檔重寫／寫入放大；`store`（pinned 權威）同 `cfg`／`state` 早期讀取亦唔應該
  同 evictable layout 綁在同一個可重寫檔；單一 mode 讀取用 offset table 可以做到相近速度，
  唔係改 container 嘅決定性理由。若日後目標係減少檔案數／單一 backup artifact，先考慮
  **hybrid B（只合併 layout container）**或 export bundle，唔係全合一 C。
- **`layout_0001.ncst` 命名**：`1` 係 mode ID（board 上 `demo_eyes`＝id 1），唔係 content hash；
  檔名固定 4 位 hex（`layout_<mode_id:04x>.ncst`；舊未補零 `layout_1.ncst` 已退役、boot 清走）；
  同一 mode 重建覆寫同一檔。要更易讀可以喺 Web／manifest 顯示 mode 名，唔需要改檔名
  （mode 改名亦唔會令 cache 路徑失效）。

### 8.3 舊 plan（歷史）

- [`px-cache-plan.md`](../00_pm/px-cache-plan.md) 係 final v2（`.ncc`）設計記錄，**已被本輪取代**；
  頂部有 superseded banner；唔好照做。
- [`../04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md) 更舊（2026-12-14）。

---

## 9. 已知 remaining debt／風險／限制（honest；本輪仍未做／未驗）

| 項目 | 現時狀態 | 影響／備註 |
|---|---|---|
| **TFT cache（2026-12-17）** | **ST7789 真機 PASS（§7.789；CP-F `0xEAB4`）**：OTA→`src=cache`；`tft.ncst` 3,452→6,856 B（count=1→2）；**刪 `ST7789_c.json` reboot 仍 boot**＝cache-only；keys `tft/0` valid、manifest 含 `/cache/tft.ncst`；其餘 8 個／QSPI 未上真板（host `tft_test` 131／`cacheDict_test`／`cache_admin`／WebMaster tests 覆蓋） | NCTFT count ≤32、payload ≤64 KB；**冇 LRU**（來源刪 entry 保留）；cache 記住全部見過嘅 profile（刪來源照 boot）；**boot parse 全部來源**；來源壞 active＝明示失敗；**WebMaster 機器檔檢視器未支援 NCTFT**（`cache_admin.py` 有 `_parse_tft`）；TFT 冇 cache_tbl slot；real generated `tft.ncst` `cache_admin.validate_payload` payload_ok（profiles 11）；見 §2.12／status §7.788／§7.789。 |
| **Pixel 來源仍然 boot 全掃 JSON** | 字典持久化 `MODE`／`LAYOUT`，owner incremental reconcile；但 pixel layer 開機仍然掃 `/data/pixel` JSON 去發現 effects／map／modes／registry；**未有持久化 pixel catalog／真 incremental source discovery** | boot 仍然要讀／驗 JSON；「唔使重掃 pixel JSON」係 future work。本輪唔可以宣稱已做到。 |
| 字典 save 成本／容量 | 每次 mutation 整份 `keys.ncst` 重寫（tmp→rename）；`generation++`；無 batching／journal；1024 entries（internal fallback 128） | 大 dictionary／頻繁 mode 切換會多 FAT 寫；滿咗 dynamic upsert 失敗。 |
| Fixed `source_fp`／`payload_crc` | `source_fp` per-domain opaque；`payload_crc` 只有 CFG 填，其餘 0；字典唔會驗 payload bytes | 唔可以跨 domain 比較；verify 唔重算 CRC（只讀頭 64 B magic／ver＋size）；各格式自身 CRC 仍由 firmware／Web parser 驗。 |
| Verify 深度 | Web `/api/cache/verify` 只讀 64 B 檔頭＋FILE_QUERY；唔 decode payload；`payload_crc` 只顯示；manifest／legacy／orphan 係 warning | 唔可以當完整 payload integrity check；Web verify 只驗 magic／ver，**唔比對** layout header key 同字典 `source_fp`（`cache_admin.py` 目錄模式會比對；`nc_px_layout_load()` 亦會驗 key）。 |
| LRU／trim 新制上板 | **未見本輪驗證記錄**；舊 final v2 曾以 1 KB 測試 build 驗 per-key trim；新 dictionary 下 trim 會 remove `LAYOUT` entry | 待補上板或測試 build；邏輯與舊制相同但 entry remove 係新 code。 |
| manifest fault injection | append fail／overflow／SHA fail 仍只有 host／code review；本輪未重跑 | 舊 final v2 已驗部分（record 壞 CRC、刪 manifest、壞 header）；新制只加 `keys.ncst` filter／`FILE_INDEX` touch。 |
| 大 layout SHA 時間 | 板上 layout ~300 B；~460 KB 未量 | decode tick I/O 最壞時間未量。 |
| 上傳 ack 偶發遺失 | 舊已知問題（`.part` 指紋修正後正常上傳唔即時 reload；重載／多 mode 預建仍偶見 timeout）；未根因 | 唔影響 cache 正確性，但上傳體驗待查。 |
| manager 限制 | 冇跨任務鎖／seqlock；dual-decoder command handler static buffers；owner data snapshot 問題；manifest append-only 膨脹 | 同 final v2；見 §0.2／§5.2；未在本輪處理。 |
| `keys.ncst` 唔入 manifest | 刻意設計；只讀 manifest 嘅工具見唔到字典 | Web 快取頁直接讀；`cache_admin.py` 直接讀；manifest 唔係 cache 清單唯一真相。 |
| WebMaster delete MODE | **拒絕**（API 409 `mode_entry_not_deletable`／UI 停用 Delete）；MODE 跟來源 JSON | 真正刪 mode 要刪來源 JSON；Web 只支援刪 LAYOUT payload（invalidation／重建）。 |
| 舊文件／舊圖 | `px-cache-plan.md`、`cache-plan-history.md`、`status.md` §7.770–§7.779、歷史 HTML 圖仍有 `.ncc` 舊制內容 | 已標歷史／superseded；現況睇本檔＋`cache-dictionary.md`。 |
| 板驗證範圍 | 見 §10.3；舊數字唔可以搬 | 最終驗證見 `status.md` §7.780–§7.783。 |

---

## 10. 測試

### 10.1 Host（唔需要板）

```bash
bash tools/hosttest/run_all.sh
```

- **權威清單＝`tools/hosttest/run_all.sh` 的 `TESTS`**；本輪加 `cacheDict_test` → **45 支**
  （`tools/hosttest/*/run.sh` 共 **49 支**，其中 4 支係量測 bench：`gamma_bench`、`program_bench`、
  `pxMap_bench`、`sin_bench`，唔入 run_all）。`tools/testenv/policy.json` 的
  `host_tests.expected` 已對齊 **45**。
- **2026-12-17（TFT cache 加入後，WSL）**：`bash tools/hosttest/run_all.sh` → **45/45 全綠**；
  `tft_test` **131/131**（cache flow：多 profile、刪來源仍 boot、切換已 cache 型號、rebuild、壞
  cache、全冇→NOT_FOUND）；`cacheDict_test` **fixed 9／reload 11**；`panel_test` 108；
  `cache_admin.py --selftest` **37 checks OK**；WebMaster cache tests **39 passed**；real generated `tft.ncst` `cache_admin.validate_payload` → payload_ok（profiles 11）；**T13 verifier PASS**（詳見 status §7.788）。
- **2026-12-17 真機 USB（ST7789；status §7.789）**：CP-F `0xEAB4`／COM11；OTA `6dcfd938` 後 `src=cache`；
  `/data/cache/tft.ncst` 3,452 B（count=1）→ `panel_use --profile ST7789_c` 6,856 B（count=2）；
  **刪 `/data/tft/ST7789_c.json` reboot 仍 boot**（`panel=ST7789_c`、`src=cache`、`fail=0`、來源 absent）→
  **cache-only 真機證明**；`keys.ncst` 788 B fixed 9＋`tft/0` valid（`source_fp=0xaa6ac9c5`）；manifest 1,277 B
  20 SET 含 `/cache/tft.ncst`；boot log `tft_cache: cache hit（2 profiles，6856 B；active=ST7789）`；
  restore ST7789 PASS；`panel_use` claim `mode=app` bug 修 `00c7f3bf`（host tool only）；工具鏈／bootloader
  `ESP-IDF v6.1.1`、app `status sys.idf=6dcfd938`（build env 污染）；`board_display_after`／`cache_only`
  係 partial capture（完整 final 見 `board_display_final.txt`）。
- 之前（2026-12-15，WSL Ubuntu）：`run_all` 45/45；`cache_admin.py --selftest` 33 checks（fixed 8）。
- 同 cache 直接相關：
  | 測試 | 覆蓋 |
  |---|---|
  | `cache_test` | manager registry／owner 閘／publish／gen／bytes／STALE／clear／lookup ops／`on_path_changed` 前綴矩陣（含 exact 根、`/cache` 唔 mark 源 slot）／status JSON 契約（無 `n`）／note ring（容量 16、filter 包括 `keys.ncst`、normalize、SET→DEL 次序、drops） |
  | `cacheDict_test` | NCDICT：legacy sweep（`.ncc`／`.ncr`／`.layout`／`.ncd`＋舊未補零 `layout_1.ncst` 清走；canonical `layout_0007.ncst`／`.ncst` 保留）；**9 fixed descriptors**（含 `tft`）／owner／flags；**reload 11**；payload path／default 命名（`layout_0007`／`layout_000a`；>0xFFFF 拒絕）；fixed touch 欄位／gen；unchanged touch；fixed upsert 保護；fixed／pinned remove 拒絕；LAYOUT dynamic（size／state／gen）；MODE attrs；stale；save→load 持久化；payload traversal 拒絕；dynamic remove（連 payload unlink）；壞 CRC → rebuild fixed 9＋清 dynamic；touch missing payload → `refresh_fixed` EMPTY |
  | `tft_test` | **131/131**：schema v2／caps／reset／variants；**cache flow**——boot 掃 `/data/tft/*.json` → `/data/cache/tft.ncst`（NCTFT：多 profile、CRLF normalize、CRC）；**刪來源仍 boot**；切換去已 cache 型號；來源改→rebuild；新來源→加入；來源壞→丟 entry（active 壞＝明示失敗）；cache 壞→由來源重打包；全冇→NOT_FOUND；`profile="ST7789.json"` 容忍；`src` 一律 `cache` |
  | `cacheFile_test` | NCRED：key version 2 save→load、fingerprint 唔夾（保留檔／stale）、key=NULL、header／payload CRC 壞刪檔、缺檔、atomic save／`.bak` |
| `pxLayout_test` | NCLAYOUT：key 敏感度（pixel_hint／kind／name_id／step／spacing／offset／speed／reverse／全部 seg 欄位／ver／NCE 值數）、content-only key；新 `layout_<mode_id:04x>.ncst` 命名（4 位 hex，`layout_0001`／`layout_000a`／`layout_ffff`；拒舊未補零）／逆向解析；legacy strict 8-hex `.ncc` 只作 migration；atomic save／load；[3b] range 子集 regression |
  | `ncManif_test` | NCMANIF：SET／DEL／FLAG、`nc_manif_find`、`nc_manif_validate`、壞 CRC、截斷／尾段垃圾、SET→DEL 次序 |
  | `modecat_test`／`stateFile_test` | 已 link `nc_cache_dict.c`：NCMODES／NCSTATE save／load 喺 dictionary 未 init 時 touch 係安全 no-op；dict init 後 touch 行為（經 dictionary lifecycle 覆蓋） |
  | `pxScan_test`／`nameDict_test`／`stateBlob_test`／`stateStore_test`／`ncStore_test`／`cfgstruct_test` | pixel 掃描／NCNAMES／NCSTATE／NCSTORE／cfg parser／struct（FAT cleanup／cfg cache codec 只喺板／部分未直接測） |
- 新增／修改 cache test 要同時更新 `run_all.sh` 同 `policy.json`（`expected`）。

### 10.2 WebMaster tests

```bash
cd web_tools/webmaster
python -m pytest -q
```

- `tests/test_cache_tool.py` 覆蓋 NCDICT parser／sniff／summary、GET `/api/cache`、
  scan／delete／verify 全部 API、delete 防護、verify 問題分類、AI list、frontend wired。
- `tests/test_ncbin.py` 覆蓋機器檔檢視器：NCCFGC（cfg 快照 header／sections／CRC）、NCRED
  （UI registry header／pages）、NCSCHED（items／frames／CRC）、NCDICT（字典）、
  NCMANIF／NCMODES／NCNAMES／NCLAYOUT／NCSTATE／NCSTORE；未知 magic 唔標「權威」。
- 本文件最後更新時跑 `python -m pytest web_tools/webmaster/tests/test_cache_tool.py -q` →
  **39 passed**；`test_ncbin.py` **32 passed**。全套數量（**404 passed + 2 skipped**，共 406）見
  [`web_tools/README.md`](../../web_tools/README.md)。
- 2026-12-17：TFT cache（`tft.ncst`／NCTFT／字典 `tft`）已入 WebMaster cache tests（**39 passed**，
  見 status §7.788）。

### 10.3 上板／Web live validation（本輪摘要）

> ⚠ **2026-12-17**：以下 1–8 係 **2026-12-15 舊驗證**（當時 fixed 8、10 entries）；之後字典加
> TFT cache（fixed 9／kind 11／owner 10）。TFT cache host／build／strings 驗證見 §7.788；
> **ST7789 真機 USB 驗證 PASS 見 status §7.789**（OTA→`src=cache`、`tft.ncst` 3,452→6,856 B、
> 刪來源 reboot 仍 boot、keys `tft/0` valid、manifest 含 `/cache/tft.ncst`）；其餘 8 個／QSPI 未上板。

Lead 已完成嘅 live validation（詳細 build／OTA／最終數字見 `status.md` §7.780–§7.783）：

1. **OTA** 後 dictionary 有 **10 entries**（8 fixed ＋ `MODE/1` ＋ `LAYOUT/1`）；
2. `POST /api/cache/verify` clean；
3. 經 Web 刪 `LAYOUT` → payload 刪 → reload 後由 owner 重建；
4. 刪 demo mode（來源）→ **8 fixed entries**、`layout_0001.ncst` 404、manifest 有 DEL；
   restore mode → `MODE`／`LAYOUT` entries 返嚟；
5. 改 effects step → 同一個 `layout_0001.ncst` 被覆寫、`source_fp` 變成新 content key；
   冇多出 layout 檔；
6. 舊 `.ncc`／`.ncr`／`.layout` 殘留已清走。
7. 舊 layout 未補零名／舊 dictionary（`LAYOUT/1` payload=`layout_1.ncst`）→ boot 後 `layout_1.ncst`
   **404**、`layout_0001.ncst` 300 B 重建、dictionary `LAYOUT/1` payload 更新為 canonical 4 位名、
   manifest 只列新檔、verify clean（2026-12-15 補驗）。
8. **字典 payload 加固上板驗**（2026-12-15 close-out，fw `3321fa24`）：上傳畸形
   `keys.ncst`（`LAYOUT/7` payload=`cfg.ncst`）＋`layout_0001.ncst.tmp`／`keys.ncst.tmp` →
   reboot：字典 load 拒絕並重建（fixed 8 → paint 再 discover → 10 entries）、`cfg.ncst`
   3,956 B **原封不動**、`layout_0001.ncst` 300 B 重建、兩個 `.tmp` 404、verify clean；
   之後再注入舊 dictionary／`layout_1.ncst` 重測 migration：`layout_1.ncst` 404、
   `layout_0001.ncst` 300 B、10 entries、verify clean。

**未見本輪記錄（唔好當已驗）**：LRU 新制自然觸發、append fail／overflow／SHA fail fault injection、
大 layout SHA 時間、上傳 ack 偶發遺失；舊 final v2 數字（`status.md` §7.778–§7.779）只係
`.ncc` 年代記錄，唔可以當成本輪結果。

---

## 11. 新增／修改 cache 檔 checklist

1. 路徑放 `/data/cache/`（邏輯 `/cache/...`）；**唔好**放 `/data/config`（config 只放人改 JSON）。
2. Payload 一律 **`.ncst`、ID-addressed**；唔可以用 content-key 做檔名。新格式要有
   magic（ASCII、唔加版本數字）＋header `ver`＋長度＋CRC；版本 bump 要令舊 cache 自動 miss。
3. 決定係 fixed（id=0；predeclare）定 dynamic（per-ID）；fixed 加入 `k_fixed[]`；dynamic 由 owner
   `upsert()`；`LAYOUT` 要考慮 EVICTABLE／LRU。
4. 填字典：fixed 喺 load／hit／寫入成功後 `touch()`；dynamic 用 `upsert()`；`source_fp`／
   `payload_ver`／`payload_crc` 語義寫清楚；唔好將 payload bytes 放入字典。
5. 寫檔：atomic（`.tmp`→fsync→rename；舊檔 `.bak` 如適用）；失敗清 `.tmp`；**成功才**
   `nc_cache_tbl_note_file(path)`；刪檔／cleanup／LRU／corruption unlink 後
   `nc_cache_tbl_forget_file(path)`；`keys.ncst`／`manifest.ncst` 唔 note。
6. 字典保護：fixed／PINNED／AUTHORITATIVE 唔可以 remove；`remove(..., true)` 會 unlink payload
   ＋forget；owner 清理範圍只認自己嘅檔（唔好掃到其他 `.ncst`／`store.ncst`／`keys.ncst`）。
7. 失效：來源改動時 mark STALE／republish；`on_path_changed` 前綴映射要覆蓋新路徑；
   layout cleanup 要覆蓋所有 lifecycle（boot／reload／prebuild／刪 mode／內容變）。
8. 工具：`cache_admin.py` 加新 magic／格式驗證；WebMaster `nccachedict.py` sniff／KIND 表／
   verify mapping；`cacheDict_test`／`test_cache_tool.py` coverage。
9. 文件：本檔檔案表／操作／failure／debt／tests、`cache-dictionary.md`、`pixel-storage-layout.md`／
   `state-storage-format.md`（如格式有變）、`AGENTS.md`、WebMaster README。
10. 唔好宣稱未做／未上板嘅事；未量就寫「未量」，未觸發就明示。

---

## 12. 文件導覽（避免再被舊 plan／舊 status 誤導）

| 文件 | 角色 | 幾時睇 |
|---|---|---|
| **本檔** `03_notes/cache-files.md` | **cache 系統總權威**（設計＋現況＋操作＋failure＋debt＋tests） | 接手 cache、改 cache、查行為 |
| [`cache-dictionary.md`](cache-dictionary.md) | **NCDICT v1 格式／kinds／API／owner contract／layout 流程／限制** | 改字典、加 kind、查 fixed touch／legacy／Web parser |
| [`px-cache-plan.md`](../00_pm/px-cache-plan.md) | **歷史** final v2（`.ncc` 年代）；已被統一 dictionary 取代 | 想知 2026-12-15 final v2 嘅設計背景；**唔好照做** |
| [`04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md) | 更舊 plan（2026-12-14；已過時） | 追溯舊計劃；**唔好照做** |
| [`status.md`](../00_pm/status.md) §7.770–§7.779 | **過程記錄**（2026-12-14～15；`.ncc` 年代／舊 API） | 查舊上板／舊發現；唔係現況 |
| [`status.md`](../00_pm/status.md) 最新段 | 本輪最終驗證數字（§7.780–§7.783） | 要最新 build／OTA／上板數字 |
| [`status.md`](../00_pm/status.md) §7.786–§7.789 | TFT descriptor 統一／FAT-only 來源版／cache 流程／**ST7789 真機 USB 驗證**（最新） | 查 TFT cache 驗證／真機證據／未上板聲明 |
| [`tft-display.md`](tft-display.md) §2.4／§7 | TFT cache 流程（`tft.ncst`）同 TFT 一般架構 | 改 TFT descriptor／cache |
| [`state-storage-format.md`](state-storage-format.md) | NCSTATE／NCSTORE／NCMANIF／NCMODES／NCNAMES／NCCFGC／NCRED／NCSCHED／NCDICT 格式 | 改格式／解 blob |
| [`pixel-storage-layout.md`](pixel-storage-layout.md) | pixel 路徑／副檔名／NCLAYOUT ver 5／NCNAMES | 改 pixel 儲存 |
| [`../../web_tools/README.md`](../../web_tools/README.md) | WebMaster 快取頁／API 操作 | 用 Web 睇／刪／verify cache |
| `state-mgr-map.html`／`boot-cache-map.html`／`px-cache-flow.html` | **歷史圖**（2026-12-14 舊 manager／`.ncc`） | 只作歷史參考；最新睇本檔 |

> 三邊矛盾時：**程式碼＋最新實測 ＞ 本檔 ＞ `cache-dictionary.md` ＞ `px-cache-plan` ＞ 歷史文件**。
