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
| `/cache/<8hex>.ncc` | `/data/cache/<key>.ncc` | `NCLAYOUT\0`；key＝mode+map+px+assets hash+assets gen | pixel_paint | ✅ 由四層 JSON 重建 | `px_layout`（keyed-set） | `layout_cache_save()` | ✅ `layout_cache_save()` |
| `/cache/schedule.ncc` | `/data/cache/schedule.ncc` | `NCSCHED\0` | schedule | ✅ 由 `/schedule.json` 重建 | — | schedule cache save | ⚠ 未接 hook（有 build schedule 先出現） |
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
- 實測（fw `1cc42dc7-dirty`／app `b2e173c3`）：OTA 後第一次 boot **冇手動 FILE_SCAN**，`/api/manifest` 已見 `/cache/cfg.ncst`（3,956 B）；上傳 2 個 mode 後再見 `/cache/modes.ncst`、`/cache/names.ncc`、`/cache/<key>.ncc`（2 個），總數 25 項；重開機後 27 項，cfg.ncst 仍在索引。
- 限制：cache 檔被 firmware 修剪／刪除時，manifest 舊 entry 仍要等下次 FILE_SCAN／boot 清理（同舊行為）；上傳／刪除走 file_action 就即時 DEL。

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
| 清走 pixel layout cache | 刪 `/cache/*.ncc`（保留 `names.ncc` 亦可）；下次 build 重建 |
| 重建 manifest | WebMaster `/api/scan`／`FILE_SCAN`（或刪 `/cache/manifest.ncst` → reboot） |
| 睇 cache 檔內容 | WebMaster IDE 點 `.ncst`／`.ncc` 有檢視器；cfg.ncst 暫時顯示 raw（header 見上表） |

> 對應實作／量測：`px-cache-plan.md` §9／§10／§11、`status.md` §7.773–§7.775。
