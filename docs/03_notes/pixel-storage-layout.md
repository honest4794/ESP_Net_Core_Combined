# Pixel／Firmware 檔案分類與副檔名

> 原則：**同一個 lifecycle（來源／編譯產物／cache／暫存）放同一組**；
> 唔用副檔名去分類 lifecycle，因為同一個 lifecycle 會有唔同格式。
>
> **2026-12-15 更新（統一 cache key 字典／Option A）**：所有 cache 檔都係 `.ncst`；
> `/data/cache/keys.ncst`（NCDICT v1）係共用 key 字典；layout 改
> `layout_<mode_id:04x>.ncst`（NCLAYOUT ver 5）；舊 `.ncc`／`.ncr`／`.layout`／`names.ncd` 已退役，
> boot 會清走。完整 cache 檔案表（`keys.ncst`／cfg／state／store／modes／manifest／ui_registry／
> names／layout／schedule）、格式、owner、可重建性、自動入 NCMANIF、GC／LRU、失效／reconcile、
> failure semantics 見 **[cache-files.md](cache-files.md)**；NCDICT 格式／API／owner contract 見
> **[cache-dictionary.md](cache-dictionary.md)**。下面只保留 pixel 部分＋副檔名規則；同 cache-files
> 有出入時以 cache-files 為準。

## 1. 目錄

```text
/data/
  cache/          keys.ncst（NCDICT v1 共用 key 字典；唔入 manifest）
                  cfg.ncst（NCCFGC ver 2）
                  state.ncst（NCSTATE ver 2 派生）／store.ncst（NCSTORE ver 2 **權威 DB，唔可以刪**）
                  modes.ncst（NCMODES ver 3）／manifest.ncst（NCMANIF ver 1）
                  ui_registry.ncst（NCRED ver 2）
                  names.ncst（NCNAMES ver 1 名稱字典 cache）
                  layout_<mode_id:04x>.ncst（NCLAYOUT ver 5 layout cache）
                  schedule.ncst（NCSCHED ver 1；有 schedule 才出現）
  pixel/
    effects/      *.json（來源）＋ *.nce（編譯效果）
    map/          *.json（來源）
    modes/        *.json（來源）
    registry.json 來源
```

> 舊 `.ncc`（`names.ncc`／`schedule.ncc`／strict 8-hex `<key>.ncc`）、`ui_registry.ncr`、
> `*.layout`、`names.ncd`、`/data/pixel/cache/*`、`/pixel/cache/*` 已唔屬新框架；
> `nc_cache_dict_init()` sweep＋各 owner 清理會刪走（unlink 要 `forget_file` → manifest DEL）。
> **冇任何 active `.ncc`／`.ncr`／`.layout` cache**。

## 2. 副檔名

| 副檔名 | 類別 | 位置 | 可否刪除／重建 | 說明 |
|---|---|---|---|---|
| `.json` | 來源／設定 | `pixel/effects`、`pixel/map`、`pixel/modes`、`registry`、`config`、`ui`、`schedule.json` | 唔好隨手刪 | 使用者可讀可改；cache 嘅 source of truth |
| `.nce` | 編譯效果模組 | `pixel/effects` | 可重新編譯 | `ncm` 產物；loader 用 `.nce` 認 effect |
| `.nct` | 編譯 task 模組 | `tasks` | 可重新編譯 | `ncm` 產物；loader 用 `.nct` 認 task |
| `.ncst` | **全部 cache**（state／index／cfg／layout／字典） | `/data/cache` | 除 `store.ncst` 外可重建 | 用 header magic 分辨：`NCDICT`／`NCCFGC`／`NCSTATE`／`NCSTORE`（**權威**）／`NCRED`／`NCSCHED`／`NCMODES`／`NCNAMES`／`NCMANIF`／`NCLAYOUT`；layout 檔名 `layout_<mode_id:04x>.ncst` |
| `.ncc`／`.ncr` | 舊 cache（已退役） | 舊 `/data/cache` | 可刪 | 舊 `names.ncc`／`schedule.ncc`／`<8hex>.ncc`／`ui_registry.ncr`；boot sweep 清走＋`forget_file`；loader 唔再接受 |
| `.layout`／`.ncd` | 更舊 cache（已退役） | 舊 `/pixel/cache`、`/data/pixel/cache` | 可刪 | 由 migration 清走；見到要 `forget_file`，唔再被 loader 接受 |
| `.part` | atomic 寫入暫存 | 目標檔旁邊 | 可刪 | crash 後殘留可清；唔入索引 |
| `.tmp` | 設定／狀態／cache 暫存 | 目標檔旁邊 | 可刪 | atomic rename 前；唔入索引 |
| `.bak` | 上一版備份 | 目標檔旁邊 | 可刪（`store.ncst.bak` 係 last-known-good） | 狀態／store／modes／schedule／UI 等復原用；唔入索引 |
| `.esptmp` | OTA／上傳暫存 | 目標旁 | 可刪 | scan filter；唔入索引 |
| `.bin` | firmware image | `artifacts`／OTA | 可重新 build | 唔係 DATA |
| `.md` | 文件 | `docs`／`ports` | 可刪 | 唔會被 runtime scan |

## 3. 為什麼 cache 用同一組副檔名＋magic 分辨

以前：

```text
cache/names.ncd       # 名稱字典
cache/<key>.layout    # layout
```

之後曾經統一 `.ncc`（final v2 年代），但 `.ncc`／`.ncr`／`.ncst` 混用、layout 用 content-key
檔名，cleanup／GC 容易漏；**2026-12-15 統一 cache key 字典（Option A）** 之後：

```text
cache/keys.ncst              # NCDICT v1：共用 key 字典（(kind,id) → payload／attrs）
cache/cfg.ncst               # NCCFGC ver 2
cache/state.ncst             # NCSTATE ver 2（派生）
cache/store.ncst             # NCSTORE ver 2（權威 DB；PINNED／AUTHORITATIVE）
cache/modes.ncst             # NCMODES ver 3
cache/ui_registry.ncst       # NCRED ver 2
cache/names.ncst             # NCNAMES ver 1
cache/layout_<mode_id:04x>.ncst  # NCLAYOUT ver 5（content key 入 header／字典 source_fp）
cache/schedule.ncst          # NCSCHED ver 1
cache/manifest.ncst          # NCMANIF ver 1
```

- 同一個 cache 根 `/data/cache`；**身份由 header magic 決定**，唔靠檔名或目錄猜；`keys.ncst`
  再將 `(kind, id)` 對應到 payload 檔名。
- layout 檔名係 **mode id**（`layout_<mode_id:04x>.ncst`），唔再係 content key；內容身份由 header
  `key`＋字典 `LAYOUT.source_fp` 決定；內容一變 → 同一個檔覆寫，唔會累積多個 content-key 檔。
  cleanup／trim 只認 `layout_<mode_id:04x>.ncst`；fixed `.ncst`（`keys.ncst`／`cfg.ncst`／
  `manifest.ncst`／…）同 legacy `.ncc`／`.layout` 分開處理（legacy 只清走）。
- 刪 `names.ncst`（`NOT_FOUND`）／`NO_MEM`／I/O 失敗 = 重建字典、**保留 layout cache**；
  **只有字典壞格式（`INVALID_STATE`）**才連 dictionary `LAYOUT`／`MODE` entries＋layout 檔一齊清
  （避免舊 name_id 對錯；清理要 `forget_file`）。舊「刪 names→清 cache」講法已作廢。
- 舊 `.layout`／`names.ncd`／`names.ncc`／`schedule.ncc`／`ui_registry.ncr`／`<8hex>.ncc`
  由 `nc_cache_dict_init()` sweep＋owner 清理清走並 `forget_file`。

## 3.1 每個 cache 檔會自我描述

邊個格式用邊種 magic／header，見 [cache-files.md](cache-files.md) §2 同
[state-storage-format.md](state-storage-format.md) §6。pixel 相關：

### `NCNAMES`（名稱字典，`names.ncst`）

```text
offset  size  field
0       8     magic = "NCNAMES\0"
8       2     version = 1
10      2     flags
12      4     count
16      4     strings_bytes（payload bytes）
20      4     payload_crc
24      ...   records: id u32 + len u16 + pad u16 + UTF-8 bytes
```

### `NCLAYOUT`（layout，`layout_<mode_id:04x>.ncst`，**ver 5**）

```text
offset  size  field
0       8     magic = "NCLAYOUT"
8       4     version = 5
12      4     key（content key：mode/map/px/assets hash＋ver＋NCE 值數）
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
  `NC_PX_LAYOUT_CACHE_VER`（5）＋ NCE runtime 值數；**冇 `assets_gen`**。
- `assets_hash`（`nc_px_layout_assets_hash()`）覆蓋：kind、name_id、nseg、pixel_hint、step、
  spacing、offset、speed、reverse、全部 segment 欄位。
- 檔名 `layout_<mode_id:04x>.ncst`（4 位 hex；例：`layout_0001.ncst`、`layout_000a.ncst`；
  舊未補零名如 `layout_1.ncst` 由 boot／cleanup 清走）；字典 `LAYOUT` entry：`id=mode_id`、
  `source_fp=key`、`payload=layout_<mode_id:04x>.ncst`、`payload_ver=5`。同一個 mode id 覆寫同一個
  檔；`nc_px_layout_cache_file_key()` 只係 legacy strict 8-hex `<key>.ncc` 辨認（migration 清走用）。
- `version` 唔夾 → 當舊格式重建；layout 的 `key` 唔夾目前組合 → rebuild 並覆寫同一個檔；
  payload 長度／CRC 唔對 → 當壞檔重建；所以改錯名／放錯 type 都唔會靜靜解讀成另一種表。
- save 係 atomic（`.tmp` → remove → rename；失敗清 tmp）；成功才 `note_file`；刪除 → manifest
  DEL；LRU／cleanup 刪檔會 `forget_file` 並移除 dictionary `LAYOUT` entry。
- 舊 `.ncc` 同以 content-key 命名嘅 `<8hex>.ncc` 已退役；`nc_px_layout_cache_file_key()` 仍識別
  strict 8-hex `.ncc`，但只作清理。

### `NCDICT`（共用 key 字典，`keys.ncst`，v1）

```text
header 32 B： "NCDICT\0\0" | ver u16 (=1) | hdr_size u16 (=32) | rec_size u16 (=84) |
              reserved u16 | count u32 | generation u32 | crc u32 | updated_ms u32
record 84 B： kind u16 | flags u16 | owner u16 | state u8 | payload_ver u8 |
              id u32 | source_fp u32 | payload_size u32 | payload_crc u32 |
              gen u32 | built_us u32 | updated_ms u32 | attr[4] u32 | payload[32]
```

- 詳細 fields／kinds／flags／attrs／lifecycle 見 [cache-dictionary.md](cache-dictionary.md) §3–§6。
- `keys.ncst` 自己係索引，唔入 NCMANIF；WebMaster 快取頁直接讀；`cache_admin.py` 可離線解析。

快速檢查：

```bash
xxd -l 16 /cache/keys.ncst        # NCDICT
xxd -l 16 /cache/names.ncst       # NCNAMES
xxd -l 16 /cache/layout_0001.ncst    # NCLAYOUT（實際檔名跟 mode id）
xxd -l 16 /cache/schedule.ncst    # NCSCHED
xxd -l 16 /cache/ui_registry.ncst # NCRED
xxd -l 16 /cache/cfg.ncst         # NCCFGC
xxd -l 16 /cache/manifest.ncst    # NCMANIF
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
- cache 檔（`.ncst`）唔會當 source；manifest scan 會收（除 filter 外）；
- FILE_SCAN／note filter：`.tmp`／`.bak`／`.part`／`.esptmp`／`manifest.ncst`／`manifest.json`／
  **`keys.ncst`** 唔入索引；
- 目錄 scan 唔會遞歸到 cache 當 source；
- 舊 `.ncc`／`.ncr`／`.layout`／`.ncd` 唔會當 source／cache 用；boot 清走（legacy warning 見
  WebMaster verify／`cache_admin.py`）；
- `.md`／`.part`／`.tmp`／`.bak` 一律唔會入表。
