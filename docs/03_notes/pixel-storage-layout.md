# Pixel／Firmware 檔案分類與副檔名

> 原則：**同一個 lifecycle（來源／編譯產物／cache／暫存）放同一組**；
> 唔用副檔名去分類 lifecycle，因為同一個 lifecycle 會有唔同格式。
>
> **2026-12-15 更新（快取 final v2）**：`/data/cache` 已經唔止 pixel 兩個 `.ncc`；完整 cache 檔
> 地圖（cfg.ncst／state.ncst／store.ncst／modes.ncst／manifest.ncst／ui_registry.ncr／names.ncc／
> `<8hex>.ncc`／schedule.ncc）、格式、owner、可重建性、自動入 NCMANIF、GC／LRU、失效／reconcile、
> failure semantics 見 **[cache-files.md](cache-files.md)**（最終權威）。下面只保留 pixel 部分＋
> 副檔名規則；同 cache-files 有出入時以 cache-files 為準。

## 1. 目錄

```text
/data/
  cache/          cfg.ncst（cfg 開機 cache，NCCFGC ver 2；見 cache-files.md §2.1）
                  state.ncst（NCSTATE ver 2 派生）／store.ncst（NCSTORE ver 2 **權威 DB，唔可以刪**）
                  modes.ncst（NCMODES ver 3）／manifest.ncst（NCMANIF）
                  ui_registry.ncr（NCRED ver 2）
                  names.ncc（NCNAMES 名稱字典 cache）
                  <8hex>.ncc（NCLAYOUT ver 4 layout cache）
                  schedule.ncc（NCSCHED；有 schedule 才出現）
                  bench_layout.ncc（只喺跑 layout bench 時出現；唔屬 production cache）
  pixel/
    effects/      *.json（來源）＋ *.nce（編譯效果）
    map/          *.json（來源）
    modes/        *.json（來源）
    registry.json 來源
```

> 舊 `/data/pixel/cache/*`、`/pixel/cache/*`、`*.layout`、`names.ncd` 已唔屬新框架；
> migration 會清走（unlink 要 `forget_file` → manifest DEL）。

## 2. 副檔名

| 副檔名 | 類別 | 位置 | 可否刪除／重建 | 說明 |
|---|---|---|---|---|
| `.json` | 來源／設定 | `pixel/effects`、`pixel/map`、`pixel/modes`、`registry`、`config`、`ui`、`schedule.json` | 唔好隨手刪 | 使用者可讀可改；cache 嘅 source of truth |
| `.nce` | 編譯效果模組 | `pixel/effects` | 可重新編譯 | `ncm` 產物；loader 用 `.nce` 認 effect |
| `.nct` | 編譯 task 模組 | `tasks` | 可重新編譯 | `ncm` 產物；loader 用 `.nct` 認 task |
| `.ncc` | **derived cache** | `/data/cache` | 可安全刪除，會自動重建 | `NCNAMES`／`NCLAYOUT`／`NCSCHED` 用 header magic 分辨；layout 只認 strict 8-hex `<key>.ncc` |
| `.ncst` | **state／index／cfg cache** | `/data/cache` | 除 `store.ncst` 外可重建 | `NCSTATE`／`NCSTORE`（**權威**）／`NCMODES`／`NCMANIF`／`NCCFGC` 用 magic 分辨 |
| `.ncr` | **representation cache** | `/data/cache` | 可重建 | `NCRED\0\0\0`（32 B header＋payload；UI registry `ui_registry.ncr`，ver 2） |
| `.layout`／`.ncd` | 舊 cache（已退役） | 舊 `/pixel/cache`、`/data/pixel/cache` | 可刪 | 由 migration 清走；見到要 `forget_file`，唔再被 loader 接受 |
| `.part` | atomic 寫入暫存 | 目標檔旁邊 | 可刪 | crash 後殘留可清；唔入索引 |
| `.tmp` | 設定／狀態／cache 暫存 | 目標檔旁邊 | 可刪 | atomic rename 前；唔入索引 |
| `.bak` | 上一版備份 | 目標檔旁邊 | 可刪（`store.ncst.bak` 係 last-known-good） | 狀態／store／modes／schedule 等復原用；唔入索引 |
| `.esptmp` | OTA／上傳暫存 | 目標旁 | 可刪 | scan filter；唔入索引 |
| `.bin` | firmware image | `artifacts`／OTA | 可重新 build | 唔係 DATA |
| `.md` | 文件 | `docs`／`ports` | 可刪 | 唔會被 runtime scan |

## 3. 為什麼 cache 用同一組副檔名＋magic 分辨

以前：

```text
cache/names.ncd       # 名稱字典
cache/<key>.layout    # layout
```

兩個都係 derived cache、都可以重建，但唔同副檔名／唔同 cleanup 規則；後來 cache 根搬去
`/data/cache`、副檔名統一 `.ncc`。**final v2** 再容納其他 lifecycle 相近但格式唔同嘅 cache：

```text
cache/names.ncc       # NCNAMES
cache/<8hex>.ncc      # NCLAYOUT ver 4（layout）
cache/schedule.ncc    # NCSCHED
cache/cfg.ncst        # NCCFGC ver 2
cache/state.ncst      # NCSTATE ver 2
cache/store.ncst      # NCSTORE ver 2（權威 DB）
cache/modes.ncst      # NCMODES ver 3
cache/manifest.ncst   # NCMANIF
cache/ui_registry.ncr # NCRED ver 2
```

- 同一個 cache 根 `/data/cache`；**身份由 header magic 決定**，唔靠檔名或目錄猜。
- pixel layout cleanup／trim **只認 strict 8-hex `<key>.ncc`**，一定跳過 `names.ncc`、`schedule.ncc`、
  `manifest.ncst` 同其他 cache 檔。
- 刪 `names.ncc`（`NOT_FOUND`）／`NO_MEM`／I/O 失敗 = 重建字典、**保留 layout cache**；
  **只有字典壞格式（`INVALID_STATE`）**才連 layout cache 一齊清（避免舊 name_id 對錯；
  清理要 `forget_file`）。舊「刪 names→清 cache」講法已作廢。
- 舊 `.layout`／`names.ncd`／`/data/pixel/cache` 由 firmware migration 清走並 `forget_file`。

## 3.1 每個 cache 檔會自我描述

邊個格式用邊種 magic／header，見 [cache-files.md](cache-files.md) §2 同
[state-storage-format.md](state-storage-format.md) §6。pixel 相關兩個：

### `NCNAMES`（名稱字典，`names.ncc`）

```text
offset  size  field
0       8     magic = "NCNAMES\0"
8       2     version = 1
10      2     flags
12      4     count
16      4     payload_bytes
20      4     payload_crc
24      ...   records: id u32 + len u16 + pad u16 + UTF-8 bytes
```

### `NCLAYOUT`（layout，`<8hex>.ncc`，**ver 4**）

```text
offset  size  field
0       8     magic = "NCLAYOUT"
8       4     version = 4
12      4     key（內容 key：mode/map/px/assets hash＋ver＋NCE 值數）
16      4     px
20      4     naprog
24      4     njobs
28      4     nruns
32      4     nvals
36      4     payload_bytes
40      4     crc32(payload)
44      ...   aprog*（含 variable-length segments）＋ job* ＋ run*
```

- **key 由完整內容計**：`nc_px_layout_cache_key(mode_hash, map_hash, px, assets_hash)` 內部再混入
  `NC_PX_LAYOUT_CACHE_VER`（4）＋ NCE runtime 值數；**冇 `assets_gen`**。
- `assets_hash`（`nc_px_layout_assets_hash()`）覆蓋：kind、name_id、nseg、pixel_hint、step、
  spacing、offset、speed、reverse、全部 segment 欄位。
- 同一個 `.ncc` 副檔名，loader 用 `magic` 分辨（`NCNAMES`／`NCLAYOUT`／`NCSCHED`）。
- `version` 唔夾 → 當舊格式重建；layout 的 `key` 唔夾目前組合 → 重建；
  payload 長度／CRC 唔對 → 當壞檔重建；所以改錯名／放錯 type 都唔會靜靜解讀成另一種表。
- save 係 atomic（`.tmp` → remove → rename；失敗清 tmp）；成功才 `note_file`；刪除→manifest DEL。

快速檢查：

```bash
xxd -l 16 /cache/names.ncc      # NCNAMES
xxd -l 16 /cache/<8hex>.ncc     # NCLAYOUT
xxd -l 16 /cache/schedule.ncc   # NCSCHED
xxd -l 16 /cache/ui_registry.ncr # NCRED
xxd -l 16 /cache/cfg.ncst       # NCCFGC
```

## 4. 為什麼 `.nce`／`.nct` 唔合併

兩者都係 ncm 編譯產物，但 loader 用副檔名決定：
- `.nce` → pixel effect 模組；
- `.nct` → task 模組。

合併成 `.ncm` 要改 ncm loader／工具／部署流程，收益只係少一個副檔名，
但會失去「看檔名就知道係邊種模組」的明確性，所以保留。

## 5. 掃描器規則

- pixel 來源掃描只收 `.json`（effects／map／modes）；
- effect 模組只收 `.nce`；
- cache 檔（`.ncc`／`.ncst`／`.ncr`）唔會當 source；manifest scan 會收（除 filter 外）；
- FILE_SCAN／note filter：`.tmp`／`.bak`／`.part`／`.esptmp`／`manifest.ncst` 唔入索引；
- 目錄 scan 唔會遞歸到 cache 當 source；
- `.md`／`.part`／`.tmp`／`.bak` 一律唔會入表。
