# 統一快取 Key 字典（NCDICT v1）：設計與現況

> **定位**：呢份係「統一 cache key 字典（Option A）」嘅**設計＋現況**文件：`keys.ncst` 格式、
> kinds／flags／attrs、fixed vs dynamic、lifecycle／API、owner／payload 對照、layout 流程、
> legacy migration、WebMaster API／UI、host tests、限制與 future work。
>
> **相關文件**：
> - [`cache-files.md`](cache-files.md) — **cache 系統總入口／權威**（檔案表、manager、失效／索引／
>   reconcile、操作、failure semantics、known debt、tests）
> - [`pixel-storage-layout.md`](pixel-storage-layout.md) — pixel 路徑／副檔名／NCLAYOUT
> - [`state-storage-format.md`](state-storage-format.md) — NCSTATE／NCSTORE／NCMANIF 等格式
> - [`../../web_tools/README.md`](../../web_tools/README.md) — WebMaster API／UI（`#cache`）
>
> **最後更新**：2026-12-15（統一 cache key 字典落地：所有 cache 檔 `.ncst`；`keys.ncst` NCDICT v1；
> `layout_<mode_id:04x>.ncst`；舊 `.ncc`／`.ncr`／`.layout`／`names.ncd` 退役）。
>
> **驗證狀態**：host tests 見 §11；板＋Web live validation 摘要見 §12。最終 build／OTA 數字由 lead
> 補入 [`../00_pm/status.md`](../00_pm/status.md)；本文件唔重複未提供嘅數字，亦唔把舊 `.ncc` 年代
> 嘅 final v2 數字當成本輪結果。

---

## 0. 一句話

所有 cache **payload** 都係 `/data/cache/` 入面、**ID-addressed `.ncst`** 檔；另外有一個
**共用 key 字典** `/data/cache/keys.ncst`（NCDICT v1），用 `(kind, id)` 講「呢個 key 係咩類型、
邊個 owner、payload 係邊個檔、有咩屬性」。字典只保管 **key metadata／locator**，唔保管 payload
bytes；payload 格式、build、validate、atomic write 仍然由各 owner 負責。
`sys/cache` 裡面嘅 `nc_cache_tbl` 繼續係 runtime 狀態／查詢表，唔係字典，亦唔係 cache owner。

```text
來源（config／pixel JSON／UI JSON／schedule JSON）
        │  owner build／validate／atomic write
        ▼
/data/cache/<id-addressed>.ncst  ◄──── keys.ncst（NCDICT v1）
        │                               (kind, id) → flags／owner／state／source_fp／
        │                                            payload basename／size／ver／attrs
        ▼
cache_tbl（7-slot 狀態／查詢 dispatch）＋ NCMANIF（檔案索引，keys.ncst 除外）
```

- **唔再用 content-key 檔名**：舊 `<8hex>.ncc`、`<8hex>.layout`、`names.ncc`、`schedule.ncc`、
  `ui_registry.ncr`、`names.ncd` 已退役；boot 會清走（見 §9）。
- `keys.ncst` 自己係**索引**，同 `manifest.ncst` 一樣**唔入 NCMANIF**；WebMaster 直接下載佢。

---

## 1. 決策（Option A：統一 dictionary + 全 `.ncst`）

2026-12-15 final v2 之後，用家再拍板**統一 cache key 字典**：

| 舊（final v2） | 新（本輪） |
|---|---|
| 副檔名混用 `.ncc`／`.ncr`／`.ncst` | **全部 cache 檔 `.ncst`** |
| layout 檔名＝內容 key（`<8hex>.ncc`） | layout 檔名＝mode id（`layout_<mode_id:04x>.ncst`）；內容 key 入 header／字典 `source_fp` |
| 冇統一 key index；WebMaster 要掃 manifest／檔名 | `/data/cache/keys.ncst`（NCDICT v1）統一講 `(kind, id)` |
| 舊檔由 owner／paint 各自 migration | dictionary init 一次過 sweep 舊檔（owner 亦保留自己嘅清理） |

**保留嘅原則**：
- cache 仍然係派生（唯一例外：`store.ncst` 係權威 DB，PINNED／AUTHORITATIVE，唔可以自動重建／刪）；
- layout 仍然係「派生＋持久化＋FAT 預算／近似 LRU」；同一個 mode id 覆寫同一個 payload 檔，
  唔會再有多個 content-key 檔累積；
- payload **內部格式不變**（NCCFGC／NCSTATE／NCSTORE／NCRED／NCSCHED／NCMODES／NCNAMES／
  NCMANIF／NCLAYOUT），只係檔名／索引方式改變；layout 版本由 4 → 5。
- `cache_tbl` 7 個 slot／owner／state 語義不變；字典唔取代 manager，亦唔代 owner build。

**唔做（本輪範圍外）**：
- 唔做通用 persistent KV／任意 blob cache（字典唔保管 payload bytes，亦冇 TTL／refcount）；
- 唔改 payload 格式（除 layout version 5／檔名）；唔把 NCSTATE／NCSTORE 塞入字典；
- 唔做 pixel 來源嘅「真 incremental catalog」——boot 仍然掃 `/data/pixel` JSON（見 §13）。

---

## 2. 三層分工（dictionary vs payload vs cache_tbl）

| 層 | 位置／例子 | 保管咩 | 邊個寫 |
|---|---|---|---|
| **來源** | `/data/config/*.json`、`/data/pixel/**/*.json`、`/data/ui/**/*.json`、`/data/schedule.json` | 真相 | 用家／上傳 |
| **payload 檔** | `/data/cache/cfg.ncst`、`layout_<mode_id:04x>.ncst`… | 實際資料／編譯結果 | 各 owner（atomic；成功後 note_file） |
| **字典** | `/data/cache/keys.ncst`（NCDICT v1） | `(kind, id)` → flags／owner／state／source_fp／payload basename／size／ver／CRC／attrs | `sys/cache/nc_cache_dict.c`；owner 經 touch／upsert／remove 更新 |
| **狀態表** | `sys/cache` 的 `nc_cache_tbl`（7 slots） | runtime 狀態（EMPTY／VALID／STALE／DEFAULT）、key／gen／hit／miss／bytes／denied、lookup ops | 各 slot owner；**唔係 dictionary** |
| **檔案索引** | `/data/cache/manifest.ncst`（NCMANIF） | 檔案 path → size／SHA-256／flags | file_action；**keys.ncst 唔入索引** |

**不變量**：
1. 字典唔係 cache owner：唔 build payload、唔解讀 payload bytes、唔保管 payload pointer。
2. `keys.ncst` 缺失／壞 → 開機重建 fixed entries；dynamic entries 由 owner 重新 discover
   （paint 嘅 cleanup／prebuild／apply／reload；見 §7）。唔可以因此令開機失敗。
3. Fixed entries（9 個）由 firmware **predeclare**，唔掃描、唔可以 remove；dictionary init 會
   merge fixed descriptors（owner／flags／payload／payload_ver 以 firmware 為準），再 stat payload
   設定 VALID／EMPTY。
4. 動態 entries（`MODE`、`LAYOUT`）由 owner 新增／更新／移除；`LAYOUT` 係 EVICTABLE（LRU 可清）。
5. `store.ncst` = PINNED + AUTHORITATIVE；任何 remove／清理／WebMaster delete 都要拒絕佢。
6. 寫入／刪除 payload 之後仍然要 `nc_cache_tbl_note_file()`／`forget_file()` → NCMANIF SET／DEL；
   `keys.ncst` 自己唔 note（`note_normalize` 會 filter）。
7. 字典 mutation 會自動 save（atomic）；save 失敗要 log／回 false，唔可以扮成功。

---

## 3. NCDICT v1 wire format

檔案：`<cache_dir>/keys.ncst`（firmware `/data/cache/keys.ncst`）；全部 little-endian。
實作：`firmware/components/sys/cache/nc_cache_dict.c`；WebMaster parser：
`web_tools/webmaster/nccachedict.py`。

### 3.1 Header（32 B）

| offset | size | field | 說明 |
|---:|---:|---|---|
| 0 | 8 | `magic` | `"NCDICT\0\0"` |
| 8 | 2 | `ver` | `1` |
| 10 | 2 | `hdr_size` | `32` |
| 12 | 2 | `rec_size` | `84` |
| 14 | 2 | `reserved` | `0` |
| 16 | 4 | `count` | entry 數（≤ `NC_CACHE_DICT_MAX_ENTRIES` = 1024） |
| 20 | 4 | `generation` | 字典 generation；每次成功 save +1 |
| 24 | 4 | `crc` | CRC32 over `count * rec_size` record bytes |
| 28 | 4 | `updated_ms` | 寫入時 uptime（ms，診斷用） |

### 3.2 Record（84 B）

| offset | size | field | 說明 |
|---:|---:|---|---|
| 0 | 2 | `kind` | `nc_cache_kind_t`（見 §4.1） |
| 2 | 2 | `flags` | bitmask（見 §4.2） |
| 4 | 2 | `owner` | `nc_cache_tbl_owner_t`（見 §4.3） |
| 6 | 1 | `state` | `nc_cache_tbl_state_t`（EMPTY／VALID／STALE／DEFAULT） |
| 7 | 1 | `payload_ver` | payload 格式版本（0 = 未知；MODE = 0） |
| 8 | 4 | `id` | 該 kind 內 ID（fixed = 0；LAYOUT／MODE = mode_id） |
| 12 | 4 | `source_fp` | 來源指紋（每 domain 語義唔同；layout = content key；見 §7） |
| 16 | 4 | `payload_size` | payload 檔 bytes（0 = 冇／未知；由字典 stat 更新） |
| 20 | 4 | `payload_crc` | payload CRC32（0 = 未計；現時只有 CFG 填 header payload CRC） |
| 24 | 4 | `gen` | 每次 update +1（save 唔會改 entry gen） |
| 28 | 4 | `built_us` | 建表時間（µs，owner 提供；多數 0） |
| 32 | 4 | `updated_ms` | 最後 update 時 uptime（ms，診斷用） |
| 36 | 4×4 | `attr[4]` | kind-specific attributes；MODE 見 §4.4，其他暫時 0 |
| 52 | 32 | `payload[32]` | `/data/cache` 內 basename；`""` 代表冇 payload（MODE）；最多 31 chars＋NUL |

**payload 名規則**（firmware `payload_name_ok()`）：
- `""` 允許（MODE metadata entry）；
- 長度 < 32（即最多 31 B）；唔可以係 absolute path（`/` 開頭）；
- 唔可以有 `/`、`\`、`..`；
- 其他字元 firmware 唔逐一限制；WebMaster `nccachedict.py` 較嚴：只准
  `[A-Za-z0-9][A-Za-z0-9._-]{0,30}`，避免砌路徑時有奇怪字元。

**CRC**：標準 zlib CRC32（poly `0xEDB88320`、init `0xFFFFFFFF`、final xor），同 firmware
`crc32_bytes()`／Python `zlib.crc32()` 一致。CRC 只覆蓋 record 區；header 冇自己嘅 CRC，
但 header 欄位（magic／ver／hdr_size／rec_size／count）逐項驗。

### 3.3 儲存（save）／載入（load）

**save**（`nc_cache_dict_save()`；mutation 會自動叫）：
1. 喺 PSRAM（冇就 malloc）砌 `count * 84` record buffer；
2. 寫 `<cache_dir>/keys.ncst.tmp` → `fclose` → `remove(keys.ncst)` → `rename(tmp → keys.ncst)`；
3. 成功先 update RAM 入面 `s_generation`；失敗會清 `.tmp`、log warning、回 `false`（RAM 已更新嘅
   entry 唔會 rollback——caller 要當「RAM 有、盤可能未寫到」）。
4. `keys.ncst` 唔會 `note_file()`／入 NCMANIF；`.tmp` 亦唔會入索引。
5. `generation` 每次 save +1；`updated_ms` 用寫入當刻 uptime（host 用遞增假時鐘）。

**load**（`nc_cache_dict_init()` 內）：
- 檢查 header：magic、`ver==1`、`hdr_size==32`、`rec_size==84`；
- `count > s_cap` → 重建（PSRAM 正常 cap=1024；internal fallback cap=128）；
- record 區長度不足或 CRC 唔對 → 重建；
- 逐筆 decode：`kind` 要合法（`NONE < kind < MAX`）；payload 名要安全；`(kind, id)` 唔可以重複；
  **kind→payload 規則**：LAYOUT 一定要 `layout_<id:04x>.ncst`（load 時接受舊未補零
  `layout_<id>.ncst` 做 migration，但 id 一定要對應自己）；MODE 一定冇 payload；LAYOUT
  唔可以指向 fixed payload（例如 `store.ncst`）；其他 kind 只可以係 fixed descriptor＋
  對應固定 payload。任何一筆唔合法 → 成個字典重建（唔會半讀）；
- 缺失／壞 → `reset_ram()`＋`seed_fixed()`，再由 owner 重新 discover dynamic entries。

**重建後狀態**：
- 8 個 fixed descriptors 一定有；`refresh_stats()` stat payload → 有檔 `VALID`、冇檔 `EMPTY`；
- dynamic entries 會消失；paint cleanup 會清走唔再屬於有效 dictionary entry 嘅
  `layout_*.ncst`（即係所有 layout payload 都會被掃走再由 prebuild／apply 重建；
  大口 layout 會 rebuild，係派生 cache 代價，唔影響來源）；
- fixed payload 檔本身仍然喺度（會即刻 VALID）；dynamic `MODE`／`LAYOUT` 由 owner 重新 discover。

---

## 4. Kinds／flags／owner／state／attrs

### 4.1 `nc_cache_kind_t`

| 值 | 名 | id | 性質 | payload | owner | flags | payload_ver |
|---:|---|---|---|---|---|---|---:|
| 1 | `cfg` | 0 | fixed | `cfg.ncst` | `boot` | PREDECLARED｜DERIVED | 2 |
| 2 | `state` | 0 | fixed | `state.ncst` | `state` | PREDECLARED｜DERIVED | 2 |
| 3 | `store` | 0 | fixed | `store.ncst` | `state` | PREDECLARED｜PINNED｜AUTHORITATIVE | 2 |
| 4 | `ui_registry` | 0 | fixed | `ui_registry.ncst` | `lvgl` | PREDECLARED｜DERIVED | 2 |
| 5 | `schedule` | 0 | fixed | `schedule.ncst` | `sched` | PREDECLARED｜DERIVED | 1 |
| 6 | `mode_catalog` | 0 | fixed | `modes.ncst` | `mode` | PREDECLARED｜DERIVED | 3 |
| 7 | `name_dict` | 0 | fixed | `names.ncst` | `pixel_paint` | PREDECLARED｜DERIVED | 1 |
| 8 | `file_index` | 0 | fixed | `manifest.ncst` | `file_action` | PREDECLARED｜DERIVED｜INDEX | 1 |
| 9 | `layout` | `mode_id` | dynamic | `layout_<mode_id:04x>.ncst` | `pixel_paint` | DYNAMIC｜DERIVED｜EVICTABLE | 5 |
| 10 | `mode` | `mode_id` | dynamic | `""`（冇 payload） | `mode` | DYNAMIC｜DERIVED | 0 |
| 11 | `tft` | 0 | fixed | `tft.ncst` | `tft` | PREDECLARED｜DERIVED | 1 |

`kind_name[]`：`none`／`cfg`／`state`／`store`／`ui_registry`／`schedule`／`mode_catalog`／
`name_dict`／`file_index`／`layout`／`mode`／**`tft`**。WebMaster parser 用同一組名；`MODE` 用 `mode`。

**Fixed descriptors 係寫死喺 `nc_cache_dict.c` 嘅 `k_fixed[]`**：
- `seed_fixed()` 喺第一次 init／重建時加入全部 fixed（state=EMPTY、gen=1）；
- `merge_fixed()` 每次 init／`refresh_fixed()` 都會校正 fixed 嘅 `flags`／`owner`／`payload`／
  `payload_ver`（跟 firmware 為準）；保留 `state`／`source_fp`／`payload_size`／`payload_crc`／`gen`；
- `upsert()` 對 fixed entry 亦只會更新 metadata（state／source_fp／size／crc／attrs／built_us），
  **唔可以**用 caller 嘅 flags／owner／payload 改 descriptor；
- `remove()` 對 fixed／PREDECLARED／PINNED／AUTHORITATIVE 一律拒絕。

### 4.2 `flags`

| bit | 名 | 意思 |
|---:|---|---|
| 0 | `PREDECLARED` | firmware 預先設定、唔使 scan；唔可以 remove |
| 1 | `PINNED` | 唔可以 evict／delete（例：`store`；亦係 remove 保護） |
| 2 | `DYNAMIC` | per-ID dynamic（`layout`／`mode`）；WebMaster `removable` 要求有呢個 flag |
| 3 | `EVICTABLE` | LRU 可以清（`layout`） |
| 4 | `AUTHORITATIVE` | 權威用家資料（非 derived；`store`）；remove 保護 |
| 5 | `INDEX` | 索引檔（`manifest`） |
| 6 | `DERIVED` | 派生 cache（可由來源重建） |

`NC_CACHE_F_PREDECLARED`／`PINNED`／`AUTHORITATIVE` 任何一個都會令 `nc_cache_dict_remove()` 拒絕。
WebMaster delete 額外要求 `dynamic == true` 同非 pinned／predeclared。

### 4.3 owner／state

owner（`nc_cache_tbl_owner_t`，`nc_cache_tbl.h`）：`none`=0、`boot`=1、`lvgl`=2、
`pixel_paint`=3、`pixel_effect`=4、`mode`=5、`file_action`=6、**`state`=7**、**`sched`=8**、`test`=9、
**`tft`=10**。
（2026-12-15 新增 `state`／`sched`；2026-12-17 新增 `tft`，因為 `tft.ncst` 需要字典 owner。）

state（`nc_cache_tbl_state_t`）：`empty`=0、`valid`=1、`stale`=2、`default`=3。
- fixed：`refresh_stats()` 依 stat 結果：有 payload → `VALID`（除非係 `STALE`／`DEFAULT`，唔會覆蓋）；
  冇 payload → `EMPTY`；`refresh_fixed()` 實際會 stat **全部** entries（dynamic 冇檔 → EMPTY，
  dynamic 有檔而 EMPTY → VALID）。
- dynamic：owner `upsert` 時設定（多數 `VALID`）；`touch` 只改 `VALID`→其他 caller 指定 state；
  `mark_stale` 只 `VALID → STALE`。
- `touch` 唔會自動糾正 caller 傳入嘅 state；若 payload 唔存在，`payload_size=0`、如 state=VALID
  會 log warning；下次 reboot `nc_cache_dict_init()` 會 re-stat（或 caller 主動叫
  `nc_cache_dict_refresh_fixed()`）改成 `EMPTY`。**注意：`refresh_fixed()` firmware 冇自動
  caller；正常 owner 應該喺刪／壞檔時自己 touch `EMPTY`（見 §13）。**

### 4.4 `MODE` entry attrs

`kind = mode`、`id = mode_id`、`payload = ""`、`source_fp = mode hash`、`owner = mode`、
`flags = DYNAMIC｜DERIVED`、`payload_ver = 0`、`state = VALID`。

| attr index | 名（WebMaster 顯示） | 值 |
|---:|---|---|
| 0 | `name_id` | 該 mode 嘅名稱 id |
| 1 | `mapping_id` | map name id；冇 map 時可能係 `NC_PX_NAME_DICT_BAD_ID`（`0xFFFFFFFF`）或 0 |
| 2 | `assets_hash` | 該 mode 引用 assets 嘅 `nc_px_layout_assets_hash()`；計唔到 = 0 |
| 3 | `layout_key` | layout content key；未知／未建 = 0 |

`MODE` 係「mode metadata index」：唔係 payload 檔，亦唔係 source；佢令 WebMaster／工具可以唔使
掃 `/data/pixel` 就知道有邊啲 mode、對應 layout key／assets hash。真正 layout payload 係獨立
`LAYOUT` entry。

---

## 5. 字典 lifecycle／API

實作：`firmware/components/sys/cache/nc_cache_dict.{h,c}`。字典獨立於 `cache_tbl`（唔佔 7 個
slot）；`status cache` 唔會顯示字典，WebMaster 快取頁直接讀 `keys.ncst`。

### 5.1 Init（開機次序）

`firmware/main/main.c` `ph_storage()`：`storage_init()` 成功之後、cfg boot 之前：

```c
nc_cache_dict_init("/data/cache");
```

`nc_cache_dict_init()`：
1. 建立 recursive mutex（ESP_PLATFORM）；收尾 `s_dir`（去除尾 `/`）；`mkdir(dir)`；
2. 分配 RAM entries（PSRAM 優先；失敗退 internal 128 entries，log warning）；
3. **sweep 舊 cache 檔**（見 §9；清走 + `forget_file`）；
4. 嘗試 load `keys.ncst`；缺失／壞 → reset + 之後 seed fixed；
5. `seed_fixed()`＋`merge_fixed()`＋`refresh_stats()`；
6. 若 `!loaded || changed` → `nc_cache_dict_save()`（失敗回 `ESP_FAIL`／log）；
7. log「載入／重建：N entries（fixed 9）」同清走幾多 legacy 檔。

因為 init 早過 file_action 註冊 file hook，migration 嘅 `forget_file()` 會暫存喺 `cache_tbl`
note ring（容量 16）；如果 drop 過，`nc_file_action_init()` 會要求一次 reconcile scan，避免
manifest 留低已刪舊檔嘅 ghost（`nc_cache_tbl_note_drops() > 0`）。

### 5.2 查詢（唯讀）

| API | 行為 |
|---|---|
| `nc_cache_dict_ready()` | init 完成先 true |
| `nc_cache_dict_dir()`／`nc_cache_dict_path()` | 字典目錄／完整 `keys.ncst` path |
| `nc_cache_dict_total()` | entry 總數 |
| `nc_cache_dict_find(kind, id)` | 搵 entry；冇回 NULL |
| `nc_cache_dict_at(index)` | 按 index 攞 entry |
| `nc_cache_dict_count_kind(kind)`／`at_kind(kind, i)` | 按 kind 數／攞第 i 個 |
| `nc_cache_dict_kind_name()`／`owner_name()`／`state_name()`／`flag_name()` | 人讀名（`?` = 未知） |
| `nc_cache_dict_default_payload(kind, id, buf, cap)` | 預設 basename：fixed table／`layout_<id:04x>.ncst`；MODE = `""`；未知 = false |
| `nc_cache_dict_payload_path(kind, id, buf, cap)` | payload full path；優先用 entry 嘅 `payload`，冇就試 default；唔會建檔 |

**pointer 生命週期**：lookup 回傳嘅 pointer 指向字典 RAM；只保證「呼叫當刻」有效。下一次
mutation／init 可能 realloc／memmove／覆寫，owner 唔應該跨 mutation 持有 pointer。

### 5.3 Mutation（自動 save）

| API | 行為 |
|---|---|
| `nc_cache_dict_touch(kind, id, source_fp, payload_ver, state, payload_crc)` | 只更新已存在 entry；stat payload 得 size；**如果所有欄位＋size 冇變 → 唔 save、唔 gen++（「unchanged touch」）**；有變 → 更新、`gen++`、save。entry 唔存在回 false。 |
| `nc_cache_dict_upsert(e)` | 新增／更新 entry。fixed entry 只更新 metadata（flags／owner／payload／ver 跟 firmware）；dynamic 用 caller 嘅 flags／owner／payload／ver。payload 非空時 stat 得 size（stat 唔到 = 0）；`gen++`；save。payload 名唔安全回 false。 |
| `nc_cache_dict_remove(kind, id, delete_payload)` | 只准非 fixed／非 pinned／非 authoritative；`delete_payload=true` 會 unlink payload（如果存在）＋`forget_file("/cache/<payload>")`；unlink 失敗且檔仍在 → 回 false、entry 保留；成功 → 移除 entry、save。 |
| `nc_cache_dict_mark_stale(kind, id)` | 只 `VALID → STALE`；`updated_ms` 更新；save。 |
| `nc_cache_dict_refresh_fixed()` | `merge_fixed()`＋stat 全部 entries（fixed／dynamic）；有變 save。 |
| `nc_cache_dict_save()` | 手動 save（一般唔使；mutation 自動做）。 |
| `nc_cache_dict_reset_for_test()` | host test only：清 RAM、`s_ready=false`；唔刪檔。 |

**並發**：`DICT_LOCK()` recursive mutex；所有 lookup 同 mutation 都鎖住；save 入面再被
touch／upsert 呼叫唔會 deadlock（recursive）。Host（冇 FreeRTOS）lock 係 no-op。
mutation 失敗（例如 save 失敗）回 `false`；caller 要 log，唔可以當成功。`remove`/`upsert`
嘅 RAM 更新同 save 係同一個 lock 內。

**容量**：`NC_CACHE_DICT_MAX_ENTRIES = 1024`；RAM 優先 `heap_caps_malloc(..., MALLOC_CAP_SPIRAM)`，
失敗退 internal 128 entries（log）。滿咗 `upsert` 回 false、log；fixed 仍會保留。

### 5.4 API／生命週期快速表

```text
boot:  nc_cache_dict_init() ──► sweep legacy → load/rebuild → seed/merge fixed → stat → save
owner: nc_cache_dict_touch()（fixed：cache hit／寫入成功）
       nc_cache_dict_upsert()／remove()（dynamic：MODE／LAYOUT）
       nc_cache_dict_mark_stale()（如 owner 需要）
Web:   GET /api/cache 直接下載 keys.ncst（唔經 manifest）
       POST /api/cache/scan|delete|verify（見 §10）
host:  tools/cache_admin.py 檢查下載檔／目錄；cacheDict_test 覆蓋 lifecycle
```

---

## 6. Fixed touch contract／owner／payload 對照

Fixed 項由 owner 喺「真係有 cache（load／hit／成功寫入）」時 `touch()`：

| kind／payload | 格式／ver | owner | `source_fp` | `payload_crc` | 幾時 touch（code） |
|---|---|---|---|---|---|
| `cfg`／`cfg.ncst` | NCCFGC ver 2 | boot | `h.key_all`（全部 config layer raw hash） | header `h.crc`（payload CRC32） | `cfg_cache_load()` 驗證成功；背景 `nc_cfg_cache_tick()` 寫入成功 |
| `state`／`state.ncst` | NCSTATE ver 2 | state | `src_hash`（值集 CRC） | 0 | `nc_state_file_read()` header peek OK；`nc_state_file_load()` decode OK；`nc_state_file_save()` 成功 |
| `store`／`store.ncst` | NCSTORE ver 2 | state | store `gen` | 0 | `nc_db_load()` 讀主檔／`.bak` 成功（主檔存在先）；`nc_db_flush()` 成功 |
| `ui_registry`／`ui_registry.ncst` | NCRED ver 2 | lvgl | `s_src_hash`（registry fingerprint） | 0 | `load_registry_cache()` 成功；`save_registry_cache()` 成功 |
| `schedule`／`schedule.ncst` | NCSCHED ver 1 | sched | FNV-1a(JSON size, mtime)（非 0） | 0 | cache hit（`schedule_load()`）；`write_cache()` 成功 |
| `mode_catalog`／`modes.ncst` | NCMODES ver 3 | mode | `s_gen`（未寫過用 source enum） | 0 | `nc_mode_catalog_boot()` load 成功；`save_now()` 成功 |
| `name_dict`／`names.ncst` | NCNAMES ver 1 | pixel_paint | name count | 0 | `names_load()` load 成功；`names_save()` 成功 |
| `file_index`／`manifest.ncst` | NCMANIF ver 1 | file_action | manifest `mtime ^ size` | 0 | `res_sync`/append 成功；scan 重建成功；開機驗證 OK |
| `tft`／`tft.ncst` | NCTFT ver 1 | tft | active profile 嘅 source CRC | 0 | `nc_tft_cache_boot()` 寫 cache 成功（`note_file("/cache/tft.ncst")`）；cache hit（冇重寫）→ `VALID` |
| `layout`／`layout_<mode_id:04x>.ncst` | NCLAYOUT ver 5 | pixel_paint | layout content key | 0 | `layout_dict_layout_upsert()`（load／prebuild／apply 成功） |
| `mode`／`""` | — | mode | mode hash | 0 | `layout_dict_mode_upsert()`（pixel cleanup／reconcile） |

**注意**：
- `source_fp` 係**每個 domain 自己定義嘅不透明指紋**，唔係全局統一 hash；WebMaster／工具只可以
  展示，唔應該跨 domain 比較。Fixed entry 嘅 `source_fp` 由 owner 報，唔代表 payload bytes 一定
  對得上（例如 UI registry 指紋、cache `src_hash`）。
- `payload_crc` 現時**只有 CFG** 填（header 本身已有 payload CRC）；其他 fixed／dynamic 都係 0。
  WebMaster verify 只顯示字典值，**唔會重算** payload CRC（只讀 64 B 檔頭驗 magic／ver＋FILE_QUERY
  驗存在／大小）。
- 冇 payload（state=EMPTY）嘅 fixed 項係正常（例如未用過 schedule／未存過 store）；verify 允許
  `state=empty` 但檔唔存在。但如果字典話 VALID／STALE 而檔唔見，verify 報 error。
- `touch()` 嘅「unchanged 唔重寫」避免每次開機都寫 FAT（boot 時 load 成功 touch 通常係 no-op）；
  真正內容／版本／state／size 有變才 `gen++`＋save。

---

## 7. Dynamic keys（MODE／LAYOUT）與 layout 流程

Owner：`pixel_paint`（layout）＋ `mode`（MODE metadata；owner 欄位）；實作主要喺
`firmware/components/tasks/pixel_paint_task/nc_px_paint_task.c`。

### 7.1 檔名、key 與版本

- `NC_PX_LAYOUT_CACHE_VER` = **5**；`NC_PX_CACHE_EXT` = `.ncst`；
  `NC_PX_CACHE_NAMES` = `names.ncst`；
- payload：`/data/cache/layout_<mode_id:04x>.ncst`（4 位 hex；例：mode 1 → `layout_0001.ncst`、
  mode 10 → `layout_000a.ncst`）；helper：
  `nc_px_layout_cache_payload_name()`／`nc_px_layout_cache_payload_mode()`；
- header 仍然存 **content key**（`NCLAYOUT` 第 12 B `key`）：由
  `nc_px_layout_cache_key(mode_hash, map_hash, px, assets_hash)` 計，內含
  `NC_PX_LAYOUT_CACHE_VER`（5）＋ NCE runtime 值數；**冇 `assets_gen`**；
- 字典 `LAYOUT` entry：`id=mode_id`、`source_fp=content key`、`payload=layout_<mode_id:04x>.ncst`、
  `payload_ver=5`、`state=VALID`、`owner=pixel_paint`、flags=`DYNAMIC|DERIVED|EVICTABLE`；
- 內容一改（mode／map／assets／px／NCE 值數）→ computed key 變 → 同一個 path 嘅 header key
  唔夾 → rebuild 並**覆寫同一個檔**；唔會再有多個 content-key 檔累積。
- load：`nc_px_layout_load(&layout, path, key, assets)` 驗 magic／ver／key／payload 長度／CRC／
  表長度；唔夾 → `INVALID_STATE` → caller rebuild。成功 → `layout_dict_layout_upsert(mode_id, key)`。
- save：`nc_px_layout_save()` atomic（`.tmp` → remove → rename；失敗清 tmp）；成功才
  `note_file(path)`；`layout_cache_save()` 會先做預算檢查／trim（見 §7.4）。
- 失敗處理：如果 save 失敗，caller 會移除／保留字典 entry（見 §7.3）；唔可以字典話 VALID 但
  檔案唔存在而冇 log。

### 7.2 MODE entry reconcile

`layout_cache_cleanup_current()` 會對**目前 mode 表全部 mode**：
1. `select_map(mode)` 揀 map；
2. 用臨時 asset 表計 `assets_fp = nc_px_layout_assets_hash(tmp)` 同 layout `key`；
3. `layout_dict_mode_upsert(mode, assets_fp, key)`：若現有 `MODE` entry 嘅
   `source_fp`（mode hash）／state／owner／attrs 全部一樣 → 唔重寫（incremental）；否則 upsert；
4. 計唔到（冇 map／asset 表建唔起）→ log warning，仍 upsert `MODE`（attrs 可能 0）但唔列入有效
   layout key 清單；
5. 之後移除已經唔存在嘅 mode id 嘅 `MODE` entries（`delete_payload=false`，MODE 冇 payload）。

### 7.3 LAYOUT entry reconcile／生命週期

- 有效條件：mode 仍存在、dictionary `source_fp` == 目前計算 key、`payload == layout_<mode_id:04x>.ncst`、
  而且 payload 檔實際存在。否則 `nc_cache_dict_remove(LAYOUT, id, true)`（連 payload 刪＋forget）。
- 呼叫 `layout_cache_cleanup_current()` 嘅時機（實際 code）：
  1. `content_reload()`（`0xF06F`／pixel 指紋變）：`nc_px_layer_load_all()` 之後、任何 early-return
     之前；
  2. `content_start_pipeline()` 開機：四層 load 之後、`le != OK`／modes==0 early-return 之前
     （注意：若 prd 環 `px==0` 會喺更早 return，唔會行到呢度）；
  3. `cache_prebuild_missing()` 開頭。
- Runtime apply（`content_apply_mode_locked()`）：
  - load 成功 → upsert `LAYOUT`；
  - build 成功且 cache size ≤ 單檔上限 → save → note → upsert；save 失敗 → 如 entry 存在就 remove
    （`delete_payload=false`）；
  - build 成功但超過單檔上限 → 唔存；如 entry 存在就 remove（`delete_payload=true`）；
  - 注意 runtime 直接 apply 唔會先叫 cleanup_current；但因為同一個 mode id 用同一個 path，
    舊檔會被覆寫，唔會累積。
- 開機 prebuild（`cache_prebuild_missing()`）：load 成功 → upsert；build 成功 → save → note → upsert；
  save 失敗 → remove（`delete_payload=false`）；太大 → 唔存（唔 upsert）。
- Runtime 預建下一張（`content_prepare_next()`）：只 load／build 落 RAM，**唔寫 cache**（避免
  paint loop 363 ms 寫入掉幀）；load 成功會 upsert `LAYOUT`；build 成功唔會即刻有 payload。
- Names 字典壞檔（`nc_px_name_dict_load()` `ESP_ERR_INVALID_STATE`）：`drop_layout_cache()` 清
  dictionary 入面所有 `LAYOUT`（連 payload）＋ `MODE` entries，再掃走 `layout_*.ncst` 同舊
  `<8hex>.ncc`／`*.layout`，逐個 `forget_file`；因為 name_id 可能重排，舊 layout 唔可以再用。
  `NOT_FOUND`／NO_MEM／I/O 失敗**唔會**清 layout（舊講法「刪 names→清 cache」已作廢）。
- `modes==0`：mode 表空 → 所有 `MODE`／`LAYOUT` entries 清走、所有 `layout_*.ncst` 同 legacy
  layout 檔清走（`forget_file` → manifest DEL）。`px==0`：計唔到有效 key → `LAYOUT` 全清；
  仍存在嘅 mode 嘅 `MODE` entries 會保留（因為 mode 表仍有該 id）。
- 刪 mode（刪 `/data/pixel/modes/*.json`）→ reload → cleanup：`MODE`／`LAYOUT` entries 清走、
  `layout_<mode_id:04x>.ncst` 刪＋forget → manifest DEL；WebMaster `/api/cache` 會見到少咗 entries。

### 7.4 預算／LRU（只針對 `layout_<mode_id:04x>.ncst`）

- `layout_cache_scan()` 只計 `layout_<mode_id:04x>.ncst`；其他 `.ncst`（cfg／state／store／modes／
  names／schedule／manifest／keys）同 `*.tmp`／`*.bak` 一律唔計、唔碰。
- 單檔上限：`NETCORE_PIXEL_LAYOUT_CACHE_FILE_KB`；未設／0 → `8 MB` 實務上限（真正護欄係總預算）。
- 總預算：`NETCORE_PIXEL_LAYOUT_CACHE_KB` > 0 → 固定值；未設／0 → 動態
  `FAT 剩餘 + 現有 layout bytes − 96 KB`（保留 config／state／assets／OTA 暫存）。
- `layout_cache_save()` 會先 `layout_cache_trim(need = payload + 128 B overhead, skip=path)`：
  超預算就按 **mtime 最舊** 逐個 `unlink`（skip 剛要寫嘅檔）；每次刪檔：
  `nc_cache_tbl_forget_file()` → manifest DEL；如果檔名係 `layout_<mode_id:04x>.ncst`，
  再 `nc_cache_dict_remove(LAYOUT, mode_id, false)`（entry 清走，payload 已 unlink，唔再叫 forget）。
  刪到夠或者冇檔可刪；FAT 剩餘 − 96 KB ≤ 0 → 唔存（log「cache 唔存」）。
- LRU 只刪 `layout_*.ncst`，唔會碰命名相似嘅 fixed `.ncst`／`keys.ncst`／`manifest.ncst`；
  下次 prebuild／apply 會重建缺少嘅 layout。
- 舊 `layout_cache_legacy_sweep()`（dict 未 ready fallback）只清 `<8hex>.ncc`／`*.layout`／
  舊未補零／非 canonical `layout_*.ncst`；canonical `layout_<mode_id:04x>.ncst` 保留俾
  apply 重用（正常開機 dict 已 ready，會行 `cleanup_current` 嘅完整 reconcile）。

### 7.5 一個 mode 嘅 payload 生命週期（summary）

```text
load / build（key = content key）
  ├─ load 成功 → upsert LAYOUT(source_fp=key, payload_ver=5) → 有 payload，state=VALID
  ├─ build 成功 + save 成功 → atomic 寫 layout_<mode_id:04x>.ncst → note_file → upsert LAYOUT
  ├─ build 成功但太大 → 唔存；apply 會 remove(LAYOUT, true)；prebuild 唔 upsert
  └─ save 失敗 → log；apply／prebuild 會 remove(LAYOUT, false)（舊檔如存在保留）
reload／cleanup：
  - mode 仍在 + key 對 + payload 存在 → 保留
  - mode 不在／key 唔對／payload 唔見 → remove(LAYOUT, id, true)（unlink + forget）
  - 掃目錄：唔屬於有效 dictionary entry 嘅 layout_*.ncst／舊 .ncc／.layout → unlink + forget
```

---

## 8. Fixed payload 流程（layout 以外）

Fixed payload 流程（cfg／state／store／UI／schedule／modes／names／manifest／tft）保持 final v2 行為，
只係檔名轉 `.ncst`、成功後多咗 `nc_cache_dict_touch()`、成功寫入仍然 `note_file()`；詳細格式、
重建來源、`.bak`、manifest reconcile 走 [`cache-files.md`](cache-files.md) §2–§5。

| Domain | 新檔名 | Payload／流程有咩變 | 舊檔清理 |
|---|---|---|---|
| cfg | `cfg.ncst` | payload／ver 2／background snapshot 不變；load 成功＋背景寫成功 `touch`（`source_fp=key_all`、`payload_crc=header crc`） | 無舊名 |
| state／store | `state.ncst`／`store.ncst` | 格式不變；state 讀／load／save `touch`；store load／flush／`.bak` 救回（主檔存在時）`touch`；store 仍然 PINNED／AUTHORITATIVE | 無舊名（舊 `/data/config/store.ncst` migration 屬之前版本） |
| UI registry | `ui_registry.ncst` | NCRED ver 2 payload 不變；load／save 成功 `touch` | `ui_registry.ncr`＋`.bak`／`.tmp` → `forget_file("/cache/ui_registry.ncr")` |
| schedule | `schedule.ncst` | NCSCHED payload 不變；cache hit／寫入成功 `touch` | `schedule.ncc`＋`.ncc.bak`／`schedule.tmp` → forget |
| mode catalog | `modes.ncst` | NCMODES ver 3 不變；boot load／`save_now()` `touch` | 無舊名 |
| names | `names.ncst` | NCNAMES ver 1 payload 不變；load／save 成功 `touch`；壞格式先清 layout（見 §7.3） | `names.ncd`／`names.ncc` → forget |
| manifest | `manifest.ncst` | NCMANIF ver 1 不變；append／scan／開機驗證 OK `touch`；`keys.ncst` 唔入索引 | 舊 `manifest.json` 清理維持 |
| tft | `tft.ncst` | **NCTFT ver 1**：boot（`nc_tft_install` 開頭）`tft_cache.c` 掃 `/data/tft/*.json`、同舊 cache merge → 多 profile cache；寫成功 `note_file("/cache/tft.ncst")`＋`touch(source_fp=active source CRC, payload_ver=1)`；cache hit 唔重寫→`VALID`；`/tft` 路徑變→`STALE`；**loader 只讀 cache**（`src=cache`）；見 [`cache-files.md`](cache-files.md) §2.12 | 無舊名（舊 `_panels`／`_panel_lib`／`panel_pack` 已刪） |
| layout | `layout_<mode_id:04x>.ncst` | NCLAYOUT ver 5（見 §7） | `<8hex>.ncc`／`*.layout` → forget |

共同規矩：atomic 寫入（`.tmp`→rename／`.bak` 如適用）→ 成功才 `note_file()`；刪檔／corrupt unlink／
legacy 清理 → `forget_file()`；fixed touch 只喺真正 load／hit／寫入成功之後做，唔好喺 payload 唔存在
時扮 VALID（`refresh_fixed()` 會按 stat 修正）。

---

## 9. Legacy migration（`.ncc`／`.ncr`／`.layout`／`.ncd`）

舊格式唔會再被任何 loader 讀；boot 會清走並 `forget_file`，避免 manifest ghost：

1. **`nc_cache_dict_init()` 一次過 sweep**（`is_legacy_cache_name()`）：
   - 舊固定名：`names.ncc`（＋`.bak`／`.tmp`）、`names.ncd`、`schedule.ncc`（＋`.bak`／`.tmp`）、
     `schedule.tmp`、`ui_registry.ncr`（＋`.bak`／`.tmp`）；
   - 任何 `*.layout`；
   - strict 8-hex content-key layout：`<8hex>.ncc`（＋`.ncc.bak`／`.ncc.tmp`）。
   - 舊 layout 未補零名（例如 `layout_1.ncst`）／任何非 canonical 4 位 hex 嘅 `layout_*.ncst`；
     canonical `layout_<mode_id:04x>.ncst` 保留；4 位舊十進位撞 canonical（例如舊 `layout_1000.ncst`）
     嘅極端情況由 dictionary `LAYOUT` entry（payload 名對唔上）／mode reconcile 分辨。
   - 每清一個檔 → `nc_cache_tbl_forget_file("/cache/<name>")`。
   - 唔會誤刪 `.ncst`（`keep.ncst`／`cfg.ncst` 等喺 host test 驗過）。
2. **Owner 自己清理**（defense in depth；boot 正常已清，失敗時仲會再試）：
   - `nc_ui_registry.c`：`ui_registry.ncr`＋`.bak`／`.tmp`；`forget_file("/cache/ui_registry.ncr")`；
   - `nc_sched_task.c`：`schedule.ncc`＋`.ncc.bak`／`schedule.tmp`；`forget_file("/cache/schedule.ncc")`；
   - `nc_px_layer_scan.c`：`names.ncd`／`names.ncc`；`forget_file`；
   - `nc_px_paint_task.c`：strict 8-hex `<key>.ncc`、任何 `.layout`、舊未補零／非 canonical
     `layout_*.ncst`；`forget_file`。
   - 所有 owner 清理都係「新 `.ncst` 已寫入／讀到」或「一開機就決定唔再讀舊檔」之後做；
     清唔到會 log error（`errno`），唔會靜默。
3. **Manifest**：`file_action` scan filter 會 skip `keys.ncst`、`manifest.ncst`、`manifest.json`、
   `.tmp`／`.bak`／`.part`／`.esptmp`；舊檔被 sweep 時 forget → DEL。若 boot 早期 note ring
   drop（容量 16），`nc_file_action_init()` 見 `nc_cache_tbl_note_drops() > 0` 會要求 reconcile
   scan，確保舊檔唔留 ghost。
4. **舊 layout content-key**：`nc_px_layout_cache_file_key()` 仍然識別 strict 8-hex `<key>.ncc`
   （只作 migration 清理辨認）；新 code 唔會再用嚟命名／load。`NC_PX_CACHE_OLD_EXT = ".ncc"`、
   `NC_PX_CACHE_OLD_LAYOUT = ".layout"`、`NC_PX_CACHE_OLD_NAMES = "names.ncd"`。
5. **舊 UI／schedule payload 格式**：`NCRED`／`NCSCHED` payload 不變，只係檔名 `.ncr`／`.ncc` →
   `.ncst`；所以 owner 讀新檔，舊檔直接清。

> 舊 plan 嘅「`.ncc` content-key + cleanup 只認 strict 8-hex」規則已退役；現時 cleanup 只認
> `layout_<mode_id:04x>.ncst`（新）同 legacy `.ncc`／`.layout`（清走用）。見 [`cache-files.md`](cache-files.md) §8。

---

## 10. WebMaster：parser／API／UI

實作：`web_tools/webmaster/`。WebMaster README 有完整表格（[`web_tools/README.md`](../../web_tools/README.md)）。

### 10.1 Host parser `nccachedict.py`

- 純 Python stdlib（`struct`／`zlib`／`re`）；同 firmware `nc_cache_dict.c` 一對一（只讀）；
- `parse()` 唔會因壞資料拋例外：回 `{ok, valid, size, dictionary, entries, summary, issues}`；
- 驗證：magic／ver／hdr_size／rec_size／count 上限／長度（truncated／trailing bytes）／CRC32／
  record kind／payload 名（較 firmware 嚴）／重複 `(kind, id)`／fixed kind 非 0 id warning／未知
  flags／owner／state warning；
- `sniff_payload()`：認得 NCCFGC／NCSTATE／NCSTORE／NCRED／NCSCHED／NCMODES／NCNAMES／NCMANIF／
  NCLAYOUT／NCDICT 十大 magic，回 magic／format／ver／expected kind；
- `encode()` 只為測試／fixture 用（同 parser 對稱，會照 firmware 截 payload 做 31 B＋NUL）；
- `KIND_NAMES`／`FIXED_KINDS`／`FIXED_PAYLOADS`／`FLAG_*`／`OWNER_NAMES`／`STATE_NAMES`／
  `MODE_ATTR_LABELS` 同 firmware 對齊；`summary` 有 total／fixed／dynamic／removable／payload
  count／bytes／by_kind／by_state／by_owner。

### 10.2 API

| API | 行為 |
|---|---|
| `GET /api/cache` | 下載 `/cache/keys.ncst` → `{ok, valid, path, size, dictionary, entries, summary, issues}`；`entries` 有 kind／id／flags／flag_names／owner／state／payload_ver／source_fp(+hex)／payload_size／payload_crc(+hex)／gen／built_us／updated_ms／attr[4]／attrs_named（MODE）／payload／payload_safe／path／fixed／dynamic／pinned／predeclared／evictable／authoritative／index_flag／derived／removable。字典唔存在／壞 → **200 + `ok:false`**＋`detail`＋`issues`（UI 分得出唔係連線錯）；連線層錯誤才 4xx／504。 |
| `POST /api/cache/scan` | 送 `0xF06F` pixel reload（expect `0xF070`；FILE_ERROR 當失敗）＋ `0x200B FILE_SCAN`（冇 ack）；兩個獨立試；回 `{ok, partial, sent:{reload,scan}, reload, scan, issues}`；`0xF06F` 只排隊，owner 背景 reconcile。 |
| `POST /api/cache/delete` | body `{kind, id}`（kind 可係 id／`"layout"` 等名）；拒絕 fixed／predeclared／pinned／非 dynamic（409）；下載字典，entry 嘅 payload basename 一定嚟自字典（唔接受 caller 路徑；再驗 basename 防 traversal）；有 payload 就 FILE_QUERY→FILE_DELETE 並確認消失；之後送 `0xF06F`；回 `{ok, partial, kind, id, entry, payload, reload}`；payload 刪咗但 reload 失敗 → `partial:true`；成功刪 payload 會 broadcast `file_changed`。 |
| `POST /api/cache/verify` | 下載字典＋manifest（manifest 讀唔到只 warning）；逐 entry：FILE_QUERY 存在／大小、讀頭 64 B sniff magic／ver（預期格式由 kind 對應）；missing 但 `state=empty` 允許；size 0 未記錄 warning；missing／size mismatch／magic mismatch（認得但錯 kind）／version mismatch = error；unknown magic／檔頭太短／manifest 冇 entry／size 唔夾 = warning；manifest 有但字典冇登記嘅 `/cache/*`：`.ncc/.ncr/.layout/.ncd` → `legacy_cache_file` warning，其他 `.ncst` → `orphan_cache_file` warning。**唔重算 payload_crc**。回 `{ok, checks[], issues[], summary, manifest}`；`ok = dictionary ok 且 errors == 0`。 |

**刪 entry 嘅實際語義（重要）**：
- 刪 `LAYOUT` entry：API 刪 `layout_<mode_id:04x>.ncst` → 送 reload → owner 下次 apply／prebuild 重建；
  derived cache **可能會返嚟**（lead 上板驗過：刪 layout → reload 後重建）。
- 刪 `MODE` entry：**唔支援**（WebMaster API 回 409 `mode_entry_not_deletable`；UI 停用
  Delete）。MODE 係來源 mode 嘅 metadata；想真正移除 mode，要刪 `/data/pixel/modes/*.json`
  再 reload（cleanup 會清 `MODE`／`LAYOUT`＋payload＋manifest DEL）。WebMaster delete 只支援
  刪 `LAYOUT` payload（invalidation，owner 會按需要重建），唔會改來源。
- Fixed（8 個）／pinned（store）／非 dynamic：一律 409；`store.ncst` 任何情況都唔會經呢個 API 刪。

### 10.3 UI `#cache`

- 左側 rail「快取」→ `data-view="cache"`；`static/index.html` 有 `#cache` section＋script include
  `45-cache.js`（`?v=...` 版本戳）；`75-shell.js`／`99-app.js`／`10-connection.js` 有 wiring；
- 頁面：summary（entries／payload 數／bytes／generation／updated_ms／uptime）、by kind／state
  摘要；filter（kind／state／owner／search）；entry 表；entry 詳情（flags／owner／state／ver／
  source_fp／size／CRC／gen／age／attrs；MODE attrs 顯示名；payload 下載 link）；Verify 卡片
  （summary＋issues）；Refresh／Scan／Verify／Delete 按鈕；
- Age 用 `/api/status?keys=sys` 嘅 device uptime 計（`updated_ms` 係 uptime）；未連線／字典缺失／
  損壞都有清楚提示；
- 全部靜態、冇 build step；改 JS 之後要更新 `?v=` 版本戳。

### 10.4 Tests

`web_tools/webmaster/tests/test_cache_tool.py`：NCDICT golden bytes／空字典 roundtrip／header 壞／
reserved warning／truncated＋trailing／壞 CRC／record 驗證／payload 名安全／sniff／summary；
API：requires connection、GET missing／corrupt／fixture、scan 兩 command／reload fail、delete
dynamic layout／numeric string／MODE 冇 payload／已缺 payload／fixed pinned non-dynamic 拒絕／
bad request／unsafe payload／partial reload fail、verify clean／all issue types／fixed empty
missing OK／manifest unavailable warning／NCMANIF manifest／manifest 少 entry warning、AI list、
frontend wired。完整 WebMaster pytest 數量見 [`web_tools/README.md`](../../web_tools/README.md)。

---

## 11. Host tests

- 權威清單＝`tools/hosttest/run_all.sh` 嘅 `TESTS`；本輪加咗 `cacheDict_test`，現時 **45 支**
  （`run_all.sh` 跑 45；`tools/hosttest/*/run.sh` 共 49 支，其中 4 支係 bench：`gamma_bench`、
  `program_bench`、`pxMap_bench`、`sin_bench`；`tools/testenv/policy.json` `expected=45`）。
- 同 dictionary／新制直接相關：

| 測試 | 覆蓋 |
|---|---|
| `cacheDict_test` | legacy sweep（`.ncc`／`.ncr`／`.layout`／`.ncd`／舊未補零 layout 清走；canonical `.ncst` 保留）；**9 fixed descriptors**（含 `tft`）＋owner／flags；**reload 11 entries**；payload path／default 命名（4 位 hex）；fixed `touch` 欄位／gen；**unchanged touch 唔 incremen gen**；fixed upsert 保護；fixed／pinned remove 拒絕；LAYOUT dynamic（size／state／gen）；MODE attrs；stale；save→load 持久化；payload traversal／fixed payload／id 對唔上／MODE 有 payload 拒絕；**畸形字典（LAYOUT→store.ncst）→ rebuild fixed 9＋store 保留**；dynamic remove（連 payload unlink）；壞 CRC → rebuild fixed 9＋清 dynamic；touch missing payload → refresh_fixed EMPTY。 |
| `pxLayout_test` | NCLAYOUT ver 5 key 敏感度／content-only key；新 `layout_<mode_id:04x>.ncst` 命名與逆向解析；legacy strict 8-hex `.ncc` 只作 migration 辨認；atomic save／load；[3b] range 子集 regression。 |
| `cacheFile_test` | NCRED：key version 2 save→load、fingerprint 唔夾保留檔／stale、key=NULL、header／payload CRC 壞刪檔、缺檔、atomic save／`.bak`。 |
| `cache_test` | `cache_tbl` registry／owner 閘／publish／gen／bytes／STALE／clear／lookup ops／`on_path_changed` 前綴矩陣／status JSON／note ring（filter 包括 `keys.ncst`）。 |
| `modecat_test`／`stateFile_test`（run.sh 已 link `nc_cache_dict.c`） | NCMODES／NCSTATE + dictionary touch（host 上 dict 未 init 時 touch 係安全 no-op）。 |
| `ncManif_test` | NCMANIF SET／DEL／FLAG、逐筆 CRC、validate／truncate／bad CRC。 |
| `nameDict_test`／`pxScan_test`／`stateBlob_test`／`ncStore_test`／`cfgstruct_test` | NCNAMES／scan／NCSTATE／NCSTORE／cfg parser（未直接覆蓋板上 encode/decode 全路徑）。 |

- 改 cache 測試要同時更新 `run_all.sh` 同 `policy.json` `expected`；唔好只跑自己嗰支。
- **2026-12-17（TFT cache 加入後，WSL）**：`run_all` **45/45**；`cacheDict_test` **fixed 9／reload 11
  entries**；`tft_test` **131/131**；`cache_admin.py --selftest` **37 checks OK**；WebMaster cache tests **39 passed**；**T13 verifier PASS**
  （詳見 status §7.788）。
- **2026-12-17 真機 USB（ST7789；status §7.789）**：`/data/cache/keys.ncst` 788 B → count=9、fixed=9、
  dynamic=0；`tft/0` state=valid、owner=tft、flags=predeclared|derived、ver=1、payload=tft.ncst、
  size=3452→6856、source_fp=0xaa6ac9c5、gen=2→3；manifest 1,277 B／20 SET 含 `/cache/tft.ncst`。
  （工具鏈／bootloader `ESP-IDF v6.1.1`；app `status sys.idf=6dcfd938` 係 build env 污染；見 status §7.789。）
- 之前（2026-12-15，WSL Ubuntu）：`run_all` **45/45**；`test_cache_tool.py` **39 passed**；
  `cache_admin.py --selftest` **33 checks OK**（當時 fixed 8／10 entries）。

---

## 12. 上板／Web live validation（本輪）

> ⚠ **2026-12-17**：字典已加 **TFT cache**（kind `tft`=11／owner `tft`=10／fixed **9**／payload
> `tft.ncst`／ver 1；見 §4.1、§6、§8）。以下 §12 係 **2026-12-15 舊驗證**（當時 fixed 8、10 entries），
> 保留作歷史；TFT cache host／build／strings 驗證見 status §7.788；**ST7789 真機 USB 驗證 PASS 見
> §7.789**（`tft/0` valid、`tft.ncst` 3,452→6,856 B、manifest 含 `/cache/tft.ncst`）；其餘 8 個／QSPI 未上板。

Lead 已完成嘅 live validation 摘要（詳細 build／OTA／最終數字見
[`../00_pm/status.md`](../00_pm/status.md) §7.780–§7.783）：

- OTA 後 dictionary 有 **10 entries**：8 fixed + `MODE/1` + `LAYOUT/1`；
- `POST /api/cache/verify` clean（empty fixed `store.ncst`／`schedule.ncst` 唔當 missing）；
- 經 Web 刪 `LAYOUT` → payload 刪 → reload 後由 owner 重建（同一 mode_id 檔）；
- 刪 demo mode（來源）→ **8 fixed entries**、`layout_0001.ncst` 404、manifest 有 DEL；restore mode
  → `MODE`／`LAYOUT` entries 返嚟；
- 改 effects step → 同一個 `layout_0001.ncst` 被覆寫、`source_fp` 變成新 content key，冇多出
  layout 檔；
- **legacy migration**：開機前放 `names.ncc`／`names.ncd`／`schedule.ncc`／`ui_registry.ncr`／
  `deadbeef.ncc`／`old.layout`／`DEADBEEF.ncc.bak` → reboot 後全部 404、manifest 唔再列；
  新 cache 照常重建；
- **舊 layout 命名 migration**：注入舊 dictionary（`LAYOUT/1` payload=`layout_1.ncst`）＋舊
  `layout_1.ncst` → reboot 後 `layout_1.ncst` 404、`layout_0001.ncst`（4 位 hex）300 B 重建、
  dictionary `LAYOUT/1` payload 更新、manifest 只列新檔、verify clean；
- **dictionary 壞檔 fallback**：把 `keys.ncst` 寫成垃圾 → reboot 自動重建 fixed 8、
  `MODE/1`／`LAYOUT/1` 由 paint re-discover、`layout_0001.ncst` 重建、verify clean；
- **reboot persistence**：normal reboot 後 dictionary 只寫一次（generation +1，manifest
  source_fp 更新），MODE／LAYOUT 冇重建、冇新 layout 檔；
- **字典 payload 加固**：畸形 `keys.ncst`（`LAYOUT/7` payload=`cfg.ncst`）→ reboot 被
  load 拒絕、fixed 8 重建、`cfg.ncst` 3,956 B 保留、paint re-discover 10 entries、verify
  clean；`layout_0001.ncst.tmp`／`keys.ncst.tmp` boot sweep 清走；
- **MODE delete 語義**：WebMaster API 回 409 `mode_entry_not_deletable`、UI 停用 Delete；
  只支援刪 `LAYOUT` payload；
- Web Cache 頁 live 驗：summary／filter／table／`Verify` 卡（冇 error）／`MODE/1` detail
  attrs（name_id／mapping_id／assets_hash／layout_key）／相關 layout 連結。

**未見本輪驗證記錄（唔好當已驗）**：
- LRU 喺新制下嘅自然觸發（舊 final v2 曾以 1 KB 測試 build 驗 per-key trim；新 dictionary
  下嘅 trim／entry remove 待補上板或測試 build 記錄）；
- manifest append fail／overflow／SHA fail（仍然係 fault injection 範圍；host／code review 為主）；
- 大 layout（~460 KB）SHA 時間；預設動態預算下 LRU；
- 上傳 ack 偶發遺失（舊已知問題，未根因）。

本文件唔會引用舊 `.ncc` 年代嘅 build／OTA 數字（`status.md` §7.778–§7.779）當成本輪結果；
歷史數字只作舊制記錄。

---

## 13. 限制／future work（honest）

| 項目 | 現況／影響 |
|---|---|
| **Pixel 來源仍然 boot 全掃 JSON** | 字典持久化 `MODE`／`LAYOUT`，owner 亦 incremental reconcile；但 pixel layer 開機仍然掃 `/data/pixel` 四層 JSON 去發現 effects／map／modes／registry（source discovery 未變成持久化 pixel catalog）。真正「唔使 boot 重掃 pixel JSON」嘅 catalog 係 future work；本輪唔好宣稱已經做到。 |
| Fixed `source_fp` 語義 per-domain／opaque | 每個 owner 自己決定指紋（hash／gen／size+mtime／count…）；唔可以跨 domain 比較，亦唔代表 payload bytes 一定一致。`payload_crc` 現時只有 CFG 填；其他係 0。 |
| Verify 深度 | WebMaster `/api/cache/verify` 只讀 payload 頭 64 B 驗 magic／ver＋存在／大小＋manifest；唔重算 payload CRC（只顯示字典值），亦唔 decode 完整 payload。`payload_crc` 0 唔等於 payload 一定有 CRC 保護（各格式自己有 header／record／payload CRC 就照 firmware validate）。 |
| 字典 save 成本 | 每次 mutation 都重寫整份 `keys.ncst`（tmp→rename）；boot 時 unchanged touch 唔會寫，但新增／更新 mode／layout 會寫 FAT。未有 batching／journal；字典變大（上限 1024）時要留意寫入延遲。 |
| 字典容量 | 1024 entries（PSRAM）；冇 PSRAM 嘅 build 退 internal 128 entries（log warning）；滿咗 dynamic upsert 失敗，fixed 保留。`payload` basename 最多 31 chars。 |
| Lookup pointer／並發 | lookup pointer 只保證呼叫當刻；dictionary 有 recursive mutex，但 owner 唔應該跨 mutation 持 pointer。`cache_tbl` 診斷本身仍然冇 lock／seqlock（見 cache-files.md）。 |
| Dynamic entries 只由 owner reconcile | `MODE`／`LAYOUT` 只會由 pixel_paint cleanup／prebuild／apply／reload 或 names 壞檔清走；如果日後有新 owner 寫 `LAYOUT`／新增 kind，要自己叫 cleanup／保護 fixed；字典本身唔會掃描／自動發現。 |
| 舊 content-key layout 只作 legacy | `nc_px_layout_cache_file_key()` 仍識別 strict 8-hex `.ncc`，但只用嚟清理；唔會再被 load。舊 `<8hex>.ncc` 唔再係有效 cache 名。 |
| WebMaster delete 唔改來源 | 只支援刪 `LAYOUT` payload（會重建）；`MODE` entry 唔可以喺 Web 刪（API 409／UI 停用）；要真正移除 mode 要改來源 JSON。 |
| TFT cache（2026-12-17） | **NCTFT ver 1**：48 B header＋N 個 entry；count **≤32 profiles**、payload **≤64 KB**；cache 記住全部見過嘅 profile（有 cache 後刪 `/data/tft/<ID>.json` 照 boot）；來源改→rebuild；來源壞→丟 entry（active 壞＝明示失敗）；來源同 cache 都冇→`panel <ID> 唔存在`；TFT **冇 cache_tbl slot**（同 schedule 一樣只經字典／manifest）；`/tft` 路徑變→字典 TFT entry STALE；**冇 LRU**（來源刪 entry 保留）；**boot parse 全部來源**；**WebMaster 機器檔檢視器未支援 NCTFT**；real generated `tft.ncst` `cache_admin.validate_payload` payload_ok（profiles 11）；**ST7789 真機 PASS（§7.789）**；其餘 8 個／QSPI 未上板（host `tft_test` 131／`cacheDict_test`／`cache_admin`／WebMaster tests）。 |
| 上板驗證範圍 | 見 §12；LRU 新制、fault injection、大 layout SHA、上傳 ack 未在本輪重驗；舊 final v2 數字唔可以直接搬。 |
| `keys.ncst` 唔入 manifest | 係刻意設計（索引唔索引自己）；WebMaster 快取頁直接讀；如果工具只讀 manifest 會見唔到字典／`keys.ncst`，要另外下載。 |
| 舊文件／舊圖 | `docs/00_pm/px-cache-plan.md`、`docs/04_evolution/cache-plan-history.md`、`status.md` §7.770–§7.779 係舊制／過程記錄；現況以本文件＋`cache-files.md` 為準。 |

---

## 14. 改動 checklist（新增／修改 cache key）

1. 決定係 fixed（predeclare；id=0；payload 名固定）定 dynamic（per-ID；payload 名由 owner 定）。
2. Payload 一律 `.ncst`、ID-addressed；唔可以用 content-key 做檔名；新格式要有 magic＋ver＋
   長度／CRC；payload 內容格式唔變就唔好 bump `payload_ver`。
3. 新 kind：改 `nc_cache_kind_t`／`k_kind_name`／WebMaster `KIND_NAMES`／`KIND_ORDER`／
   `KIND_FORMATS`／`nccachedict.py` sniff table／文件（`cache-files.md`＋本文件）。
4. Fixed：加 `k_fixed[]`；owner 喺 load／success write 後 `touch()`；唔好喺字典保管 payload。
5. Dynamic：owner 用 `upsert()` 建 entry；刪除用 `remove(..., true)` 清 payload＋forget；
   清理 orphan 檔；考慮 LRU／容量。
6. 寫入成功／刪除之後記得 `nc_cache_tbl_note_file()`／`forget_file()`；`keys.ncst`／
   `manifest.ncst` 唔入 NCMANIF。
7. 更新 `cache_admin.py` payload 驗證（如新 magic／新格式）＋WebMaster verify 預期格式 mapping；
   加 `cacheDict_test`／`test_cache_tool.py` coverage。
8. 更新文件：`cache-dictionary.md`（格式／API／限制）、`cache-files.md`（檔案表／操作／
   failure／tests）、`pixel-storage-layout.md`／`state-storage-format.md`（如格式有變）、
   `AGENTS.md`。

---

## 15. 相關文件

- [`cache-files.md`](cache-files.md) — **cache 系統總權威**（manager、檔案表、操作、failure、debt、tests）
- [`pixel-storage-layout.md`](pixel-storage-layout.md) — pixel 路徑／NCLAYOUT ver 5／names
- [`state-storage-format.md`](state-storage-format.md) — NCSTATE／NCSTORE／NCMANIF／其他 magic
- [`../../web_tools/README.md`](../../web_tools/README.md) — WebMaster 快取頁／API 操作
- [`../00_pm/px-cache-plan.md`](../00_pm/px-cache-plan.md) — 舊 final v2 設計（歷史；已被本輪取代）
- [`../04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md) — 更舊 plan（歷史）
