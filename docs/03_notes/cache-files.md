# 統一快取檔案地圖（`/data/cache/*`）＋自動入索引

> **一句**：所有 firmware 建立／更新的 cache 檔都係同一個框架：
> `cache_tbl`（狀態管理器）統籌 owner／state／gen／查詢；寫完檔經
> `nc_cache_tbl_note_file()` → file_action hook → NCMANIF 自動入索引，
> 唔使等開機 FILE_SCAN／手動「重建」才喺 WebMaster Files 見到新路徑。
>
> 最後整理：2026-12-14 深夜（Task F 之後）。

## 1. 檔案一覽（`/data/cache` = 邏輯路徑 `/cache`）

| 邏輯路徑（manifest key） | 實際路徑 | 格式／magic | owner | 可重建？ | cache_tbl slot | 寫入時機 | 自動入索引 |
|---|---|---|---|---|---|---|---|
| `/cache/cfg.ncst` | `/data/cache/cfg.ncst` | `NCCFGC\0\0` ver 1；raw-hash key＋struct sizes＋CRC | boot／config | ✅ 可刪，下次 boot miss 再寫 | `cfg` | miss boot 後背景（~1 s heartbeat） | ✅ `cfg_cache_tick()` |
| `/cache/state.ncst`（＋`.bak`） | `/data/cache/state.ncst` | `NCSTATE\0` ver 2；sparse records＋CRC | state | ✅ 派生快取 | —（額外 L2） | B02／state commit／reconcile | ✅ `nc_state_file_save()` |
| `/cache/store.ncst`（＋`.bak`） | `/data/cache/store.ncst` | `NCSTORE\0` | state | ❌ **權威 DB，唔可以刪** | — | 憑證／last mode 改動 | ✅ 同 `nc_state_file_save()` |
| `/cache/modes.ncst`（＋`.bak`） | `/data/cache/modes.ncst` | `NCMODES\0` ver 3 | mode | ✅ 由 `/pixel/modes` 重建 | `px_mode_catalog` | local scan／remote 查詢／clear | ✅ `save_now()` |
| `/cache/manifest.ncst` | `/data/cache/manifest.ncst` | `NCMANIF\0`；SET／DEL／FLAG＋CRC | file_action | ✅ `FILE_SCAN` 重建 | `res_index` | 上傳／刪除 queue；cache note hook | —（索引檔自己唔入索引） |
| `/cache/ui_registry.ncr` | `/data/cache/ui_registry.ncr` | `NCACH` header＋records | lvgl | ✅ 由 embedded＋`/ui/pages` 重建 | `ui_pages` | registry init／tick 有變 | ✅ `save_registry_cache()` |
| `/cache/names.ncc` | `/data/cache/names.ncc` | `NCNAMES\0` | pixel_paint | ✅ 由四層 JSON 重建 | `px_names` | `names_save()` dirty | ✅ `names_save()` |
| `/cache/<8hex>.ncc` | `/data/cache/<key>.ncc` | `NCLAYOUT\0`；key＝mode hash＋map hash＋px＋assets hash＋assets gen（**內容 hash，唔係 mode 名**） | pixel_paint | ✅ 由四層 JSON 重建；LRU／cleanup 刪走後下次切 mode／prebuild 重建 | `px_layout`（keyed-set） | `layout_cache_save()`；清理由 `cache_cleanup_stale()`／`layout_cache_trim()` | ✅ 新增／更新；刪除→manifest DEL |
| `/cache/schedule.ncc` | `/data/cache/schedule.ncc` | `NCSCHED\0` | schedule | ✅ 由 `/schedule.json` 重建 | — | schedule cache save | ⚠ 未接 hook（有 build schedule 先出現） |
| `/cache/*.ncc.bak` | 同目錄 | 舊 layout 備份（如有） | pixel_paint | — | — | — | ❌ `.bak` 唔入索引 |
| `/cache/*.tmp`／`*.bak`／`*.part` | 同目錄 | 暫存／備份 | 各 owner | — | — | atomic 寫入過程 | ❌ 永遠唔入索引 |

> 舊 `names.ncd`／`*.layout`／`/data/pixel/cache` 由 firmware migration 清走；唔再屬新框架。

## 2. 統一框架（三層）

```text
┌─ 寫入者（owner）─────────────────────────────────────────────┐
│ config／state／mode／pixel_paint／lvgl／file_action           │
│   ① build／save 自己的檔案（可重建 cache 或權威 store）        │
│   ② publish 狀態（cfg／ui_pages／px_assets／…）＋ mark STALE  │
│   ③ 寫完 cache 檔 → nc_cache_tbl_note_file(path)              │
└──────────────────────────────┬─────────────────────────────┘
                               ▼
┌─ 狀態管理器 cache_tbl ───────────────────────────────────────┐
│ 7-slot 狀態表（owner 寫入權／state／key／gen／hit／miss／bytes）│
│ keyed-set（px_layout）／lookup ops（find／at／count）         │
│ on_path_changed()（FAT 事件 → mark_stale）                    │
│ file hook（note → file_action；hook 未註冊前暫存 4 條）        │
└──────────────────────────────┬─────────────────────────────┘
                               ▼
┌─ 檔案索引 res_index／NCMANIF ────────────────────────────────┐
│ file_action hook：排隊 → decode tick 讀檔算 SHA-256 →          │
│ manq_push(SET) → append manifest → res_sync() publish          │
│ → WebMaster `/api/manifest`／Files 即見（唔使 FILE_SCAN）      │
└─────────────────────────────────────────────────────────────┘
```

### 2.1 查詢入口（全部都經 manager）

- 狀態／統計：`status cache`（7 slot：`state`／`gen`／`key`／`hit`／`miss`／`bytes`／`denied`／`n`）。
- 組件搜尋：`nc_px_*_find/table`、`nc_mode_catalog_*`、`nc_ui_registry_*`、`nc_px_name_dict_global_str`、`nc_cfg_*`、`nc_file_index_find` → 全部落 `nc_cache_tbl_find/at/count` 或 `get`。
- 檔案索引：`nc_file_index_find("/cache/cfg.ncst", &e)` → manager `res_index` ops → `nc_manif_find()`。
- WebMaster：`GET /api/manifest`（即 manifest）、`GET /api/file?path=/cache/cfg.ncst`、`GET /api/status?keys=cache|cfg`。

### 2.2 寫入後自動入索引（2026-12-14 新增）

- 以前：開機 FILE_SCAN 只掃一次；`cfg.ncst`／`modes.ncst`／`names.ncc`／layout `.ncc` 喺 scan 之後才由 firmware 建立 → manifest 冇，WebMaster Files 要手動「重建／FILE_SCAN」或重開機才見到。
- 而家：cache owner 寫完檔叫 `nc_cache_tbl_note_file(path)`（傳 `/cache/...` 或 `/data/cache/...` 都自動正規化）；file_action 喺 `nc_file_action_init()` 註冊 hook，排隊後由 decode tick 讀檔、計 SHA-256、push NCMANIF SET；下一 tick append manifest，`res_sync()` 更新 `res_index`。
- 實測（fw `11825cfc-dirty`／app `2779b294`）：OTA 後第一次 boot **冇手動 FILE_SCAN**，`/api/manifest` 已見 `/cache/cfg.ncst`（3,956 B）；上傳 2 個 mode 後再見 `/cache/modes.ncst`、`/cache/names.ncc`、`/cache/<key>.ncc`；改 map 令 layout key 變 → 舊 `.ncc` 被 cleanup 刪走，**manifest 同時 DEL**，新 key 自動 SET（舊 `1182dc8c`／`16b6ba6e` HTTP 404 且唔再喺 manifest；新 `b65f7c7d`／`ce24db2b` HTTP 200）。最終 manifest 24 項：`/cache/cfg.ncst`、`modes.ncst`、`names.ncc`、`state.ncst`、`ui_registry.ncr`、2 個 `.ncc`（`0ed5d76f`／`75ae8039`，兩者 HTTP 200）。
- 限制：`schedule.ncc` 未接 hook；`*.tmp`／`*.bak`／`*.part` 永遠唔入索引。

### 2.3 命名 vs key vs 預算／LRU（常見疑問）

- **查詢係按名，cache 身份係內容 hash**：UI／registry／mode 目錄用 mode 名（或 id）搵 mode；搵到之後用
  `nc_px_layout_cache_key(mode->hash, map->hash, px, assets_hash, assets_gen)` 計 8-hex key。
  檔名 = `<key>.ncc`（例：`0ed5d76f.ncc`），**唔係 `rgb_breath.ncc`**。
  - 原因：layout 係由 mode＋map＋px＋effect assets 編譯出嚟；任何一份內容改咗，hash 就變 → 舊 cache 自動唔啱用，唔會食錯舊表；同名但內容唔同亦唔會撞。
  - 名只係「入口」；改完名／內容 → hash 變 → 重建新檔，舊 key 由 `cache_cleanup_stale()` 清。
- **為什麼會有「超預算」？** 每個 mode×map×px×assets 組合一份編譯表；大 mode 可以一張 460 KB（例：9,600 px × 3 entry），9 個 mode 就 715 KB，而 data 分區得 ~896 KB → 曾經食到 free=0，連 config／state／upload 都寫唔入。
  - 所以有**動態總預算**：`FAT 剩餘 ＋ 現有 cache − 96 KB 保留量`（`NETCORE_PIXEL_LAYOUT_CACHE_KB=0`）；加到新 `.ncc` 會超就按 mtime 刪最舊（`layout_cache_trim`）。
  - 呢個係**保護 `/data` 分區**嘅安全網，唔係按名稱 quota；ModeTest 2 個 mode × 124 B，實際從未接近預算。
  - `cache_cleanup_stale()` 負責清「唔再屬於任何目前 mode」嘅 hash（內容／assets 改動後）；LRU 只處理「有效 key 太多／太大」。
- **不是用重建解決嗎？** 係：`.ncc` 純派生，刪咗／evict 咗下次切 mode／prebuild 會重建；rebuild 保證正確性，但**唔會釋放磁碟**——如果唔設總預算，cache 食滿 FAT 就係歷史事故。兩者分工：cleanup（hash 失效）＋LRU（容量）＋rebuild（缺檔回復）。
- **Kconfig 對齊**：`NETCORE_PIXEL_LAYOUT_CACHE_FILE_KB=0` 程式實際係 8 MB 實務上限（等於不限；真正護欄係總預算），舊 help 寫「0=32 KB」唔一致，2026-12-15 已修正 help。

## 3. 新增一個 cache 檔的 checklist

1. 路徑放 `/data/cache/`，唔好用 `/data/config`（config 係來源／設定）。
2. 決定係「派生 cache」（可重建；可安全刪）定「權威 DB」（如 store.ncst；唔可以當 cache 刪）。
3. 若需要狀態／搜尋：揀一個 cache_tbl slot／owner，publish state（key／gen／bytes），查詢經 manager ops。
4. 寫檔成功之後（atomic rename 後）叫 `nc_cache_tbl_note_file(path)`；失敗／`.tmp`／`.bak` 唔好 note。
5. 更新本文件 §1 表、`px-cache-plan.md`、`status.md`、`state-mgr-map` 圖。
6. 版本／CRC／magic 要可以擋壞檔；cache 壞 → 當 miss 重建，唔可以影響來源。

## 4. 重建／清除

| 想做 | 做法 |
|---|---|
| 強制重建 cfg cache | 刪 `/cache/cfg.ncst` → reboot（miss 重 parse，背景再寫）；或改 config 內容 |
| 強制重建 modes 目錄 | 刪 `/cache/modes.ncst` → reboot；pixel 掃描會再寫 |
| 強制重建 UI registry | 刪 `/cache/ui_registry.ncr` → reboot |
| 清走 pixel layout cache | 刪 `/cache/*.ncc`（保留 `names.ncc` 亦可）；下次 build 重建；刪檔經 hook → manifest DEL |
| 重建 manifest | WebMaster `/api/scan`／`FILE_SCAN`（或刪 `/cache/manifest.ncst` → reboot） |
| 睇 cache 檔內容 | WebMaster IDE 點 `.ncst`／`.ncc` 有檢視器；cfg.ncst 暫時顯示 raw（header 見上表） |

> 對應實作／量測：`px-cache-plan.md` §9–§12、`status.md` §7.773–§7.776。

---

## 5. 架構決策（2026-12-15）：保留 `.ncc`——統一「框架」，唔強求「格式」

**背景**：曾討論把 layout 搬入 NCSTATE／改成 RAM-only／做通用 persistent blob。核實後：
- NCSTATE RAM store 只收數值（96 records × 12 B；`nc_state_store_put` 明文拒收 bytes），動態 key 只有 s32；NCSTORE 雖然收 bytes，但限 96 B/value、32 records、4 KB，且係權威 DB 不可自動重建。layout（124 B–460 KB、compiled runs／jobs／aprog）塞唔入。
- 若「每次整張重建」，正確性完全可行；但 layout 搬去 RAM 會失去跨 reboot／切 mode 快取，大 mode 要重新 build（40–267 ms 級），而且大 layout 唔可能全部 prebuild 入 RAM。
- 全部 cache 用同一 byte 格式亦唔合理：NCSTATE（scalar state）、NCSTORE（權威 bytes）、JSON（來源）、NCLAYOUT（compiled plan）生命週期／大細／熱路徑都唔同。

**決定（用家拍板 2026-12-15）：Option A**
- **保留** `.ncc` 持久 layout cache、FAT 預算／近似 LRU、cleanup、prebuild；NCSTATE／NCSTORE／JSON 各守本份。
- **統一嘅係框架**：`cache_tbl` 7-slot 狀態表（owner／state／key／gen／hit／miss）、查詢 ops、FAT 事件 STALE、file hook → NCMANIF SET／DEL、`status cache`、文件。
- **已知邊界（刻意接受）**：`.ncc` 係全套 cache 入面唯一「derived 但持久化＋有自己 FAT LRU」嘅例外；佢必須維持 rebuildable、內容 hash 命名、刪檔通知 manager（已做），唔會變成真相（source 永遠係 JSON／NCSTATE／NCSTORE）。
- **唔做**：唔重寫 layout 為 RAM-only、唔做通用 blob cache、唔改 NCSTATE 型別／容量、唔搬 cache 格式。

**何時再考慮 B／C／D**：
- `.ncc` 維護再出現 ghost／FAT 風險／budget 事故，或 layout 格式／RAM 政策大改；
- 若量到 boot／切 mode 時間變得唔重要，或 RAM 足夠到可以完全 RAM-only；
- 若真係需要跨 reboot 快取＋一個 persistent 格式 → 先考慮 Option D（manager generic blob），唔會塞入 NCSTATE。

> 現時狀態（2026-12-15）：fw `11825cfc-dirty`／app `2779b294`；7／7 slot valid；cfg cache hit 14.9 ms、state fast 3.5 ms；manifest 24 項（cache 7 項，所有 `.ncc` 均 HTTP 200）；host 43/43；本地 commit `75b8f8c3`（此決策文件另 commit）。
