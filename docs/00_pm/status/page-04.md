# status · 第 04 頁 / 共 10 頁（§7.301–§7.400）

> **分頁**：[← 上一頁](page-03.md) · [索引](../status.md) · [下一頁 →](page-05.md)
> **日期**：2026-11-27 – 2026-11-29　｜　**節數**：96　｜　每頁 100 個 §；原封由 `status.md` 切出。

---
<a id="7-301"></a>

### 7.301 2026-11-27（追查 usb.rx／usb0.rx：同一塊記憶體重複登記，已修）

**用家要求**：確認 `usb.rx` 同 `usb0.rx` 係唔係真係兩份（佢懷疑只係「兩條模組用同一條線」的登記問題，
亦可能係為 P4 多介面做準備）。

**追蹤結果（源碼＋上板）**：

```
task_nc4_declare()：plan "usb.rx"（slot = region, n=1, STREAM）
   → task manager: nc_buf_at("usb.rx", plan 指標)        ← 第 1 個 wrapper
   → USJ bus: nc4_parser_create_in(s_nc4_rx_region, ...)
        → nc_buf_at("<link>.rx" = "usb0.rx", 同一個 region) ← 第 2 個 wrapper（同一指標）
```

- **唔係兩份記憶體**：兩個 wrapper 指向同一個 `region`；`nc_buf` 帳目因此重複計 4,128 B。
- OTG（CDC）路徑傳 `rx_buf`（既有 wrapper）→ `create_buf` 沿用 "usb.rx"，所以 **OTG 冇** 重複登記；
  只有 USJ（`create_in`）會出現。
- 亦唔係「P4 多介面預留」：`rx_region` 係每條 link 一個，P4 多介面會有多條 link（各自獨立），
  唔會共用一個 region；今次純粹係同一 region 兩個名。

**修正**：新增 `nc_buf_find_region(region, bytes)`；`nc4_parser_create_in()` 先找既有 wrapper，
找到就重用，搵唔到才 `nc_buf_at()`。

**上板實測（SuperMini、release）**：

| 項目 | 之前 | 之後 |
|---|---:|---:|
| `nc_buf` 條數 | 5 | **4** |
| `nc_buf` 合計 | 12,023 B | **7,895 B**（＝ plan bytes 完全對上） |
| plan | int 5,280＋psram 2,615 | 不變 |
| state | hit=1／n=4／apply=4 | 不變 |

所以「動態」真實總量係 **7,895 B**（5.2%），唔係 12,023 B。圖 [`buffer-map.svg`](buffer-map.svg) 已更新。

---

<a id="7-302"></a>

### 7.302 2026-11-27（arena 再收：冇模組 = 完全唔宣告，0 B）

**用家疑問**：32,768 B 好似有點多，係 PSRAM 邊度？——答：係 **PSRAM**（`ncm.arena` 宣告
`NC_PLAN_CLS_BULK` → `NC_PLAN_PSRAM`，`status mem` 標 `psram`），唔關內部 SRAM 事。

**再收一步**：arena 係「載入模組的地方」，一個模組都冇就冇必要存在。

- `nc_mod_arena_bytes()`：`scan->count == 0` → **0**（唔再 MIN 32 KB）。
- `task_ncm_declare()`：arena 0 → 唔宣告（log：`ncm arena：0 個模組 → 唔宣告（省 32 KB PSRAM）`）。
- `task_ncm_start()`：冇資源 → log 明示「冇模組 → 唔啟動」＋回 `ESP_ERR_NOT_FOUND`
  （唔會行 loop；加 `.nce`／`.nct` 重開機就有）。

**上板（tests 映像、SuperMini）**：plan 由 5 項變 **4 項**（`nc4.reply0`／`usb.rx`／
`i80.prd`／`mock.prd`）、psram 由 35,383 → **2,615 B**；`rst=3`。release 映像本來就冇編 ncm。

---

<a id="7-303"></a>

### 7.303 2026-11-27（緩衝位置＋干擾調查：為統計量測定規矩）

**用家要求**：調查緩衝位置，並找出「統計量測時會互相影響」的路徑。

**圖**：[`buffer-locations.svg`](buffer-locations.svg)（`tools/buffer_locations.py`）。
**文件**：[`buffer-interference.md`](03_notes/buffer-interference.md)。

**位置（實測）**：

| 記憶體 | 內容 |
|---|---|
| Internal SRAM | `static` 143,559 B、`usb.rx` 4,128、環（`i80.prd` 576／`mock.prd` 576）、stack |
| DMA internal | I80／SPI 後端槽（S3 唔可以 DMA 讀 PSRAM） |
| PSRAM | `nc4.reply0` 2,615／decoder、`ncm.arena`（有模組 32 KB 起）、`s_recs` 768 |
| Flash XIP | schema 12,404 B、程式、資產 |

**六條干擾路徑**：PSRAM 帶寬（reply ↔ 大環）、internal 爭用（parser／stack ↔ Wi-Fi）、
DMA 池、flash cache（只影響開機）、鎖（FILE／MSC 拖 RTT）、量測自身（0xF061／0xF081）。

**規矩**：每次量測記 where（S／D／P）＋同場模組；同一時間只量一個子系統；
PSRAM 類要標明有冇同時跑 pixel producer；RTT 要扣量測自身；用 min／median。

**未量**（下一步）：RTT 開／關 pixel producer、FPS 開／關 Wi-Fi、`reply0` 搬 internal 的 A/B。

---

<a id="7-304"></a>

### 7.304 2026-11-27（真機驗證：6.1.1 OTA、NCSTATE 預算、所有支援硬件開齊 26 筆）

**用家要求**：做真機測試，並且要用 **IDF 6.1.1**。

**環境**（`idf=v6.1.1 (macOS)`；板 = Waveshare ESP32-S3-Zero、
port `/dev/cu.usbmodem50787D188F501`、cid 36688）：

- build：`IDF_PATH=$HOME/esp/esp-idf python3 make.py build ESP32-S3-Zero --project ESP32-S3-Zero-Show --fresh`
  → **759.7 KB**（`0xbdeb0`，分區剩 51%），`PROJECT_VER=1d75fea-dirty`。
- OTA：`tools/ota.py` 推 777,904 B → BEGIN 3.2 s、WRITE **5.2 s＝145.9 KB/s**（macOS；
  同 §7.290 的 6.4 KB/s 唔一致，今次 USB 埠／hub／主機狀態未查——先記錄事實）。
- 上板後 `status sys`：`fw=1d75fea-dirty`、`app=263862e7`、**`idf=v6.1.1`**、`rst=3`。
- `fs_format=1` + reboot 重新 seed 新預置（舊 FAT 的 hardware.json 仍是舊 firmware 種的
  `I80.enable=0`，會令 I80 unit 唔啟動）。

**實測（`status cfg`）**：

| 情境 | state.n | state.bytes | store／apply | inactive | 備註 |
|---|---:|---:|---:|---:|---|
| 預設 project（I80＋LED＋cID） | **19** | **140 B** | 19／19 | 7（SPI） | 第 2 次開機 `hit=1`、`cmp_ok=1` |
| 所有支援硬件開齊（硬體 SPI enable 1） | **26** | **184 B** | 26／26 | **0** | 第 2 次開機 `hit=1`、bytes 不變 |
| 還原預設 | 19 | 140 B | 19／19 | 7 | `hit=1` |

- 兩者同 [`state-storage-budget.md`](../03_notes/state-storage-budget.md) 的公式計算**完全一致**
  （該文已加「實機量測」段；`tools/state_budget.py` 有同一組數字）。
- 開機時間：`cfg_us≈30 ms`；`state_us` hit **9.5 ms**；miss／重建 **0.40–0.47 s**
  （140–184 B 寫 FAT＋commit；比 Matrix 舊 124 B／762 ms 快，同板／WL 狀態有關）。
- `status mem`（release、Zero）：static `.bss 104,208＋.data 39,223＝143,431 B`；
  plan 3 項 7,703 B（int 5,088＋psram 2,615）；四條 pixel 任務 `level=4 running=1`。
- `schema.bad=0`；`act.match=1`、`act.en={usb,i80,led}`。

**工具新增**：`tools/nc4_file.py put <local> <remote>`／`delete <remote>`（NC4 FILE 0x2001–0x2003／0x2009）
——真機測試時用嚟上傳「SPI 開」的 hardware.json，唔使 rebuild 或 MSC。

**未量**：`reply0` 搬 internal 的 RTT A/B、多 bus／多 lane 的 value key 擴充（現時 schema 每個
unit 只有 index 0 的 value key；未來多 bus 要加 key）。

**狀態**：板已回到預設 project 配置（19 筆／140 B、hit=1）；`/config/hardware.json.bak`
留住測試用的 SPI 版（無害，可用 FILE_CONFIRM／重新上傳清掉）。

---

<a id="7-305"></a>

### 7.305 2026-11-28（A/B 實測：舊 JSON 模式 vs 現在 NCSTATE 模式，差幾多 RAM／flash）

**用家要求**：對比原本舊 JSON 模式同現在模式的緩衝區（記憶體）使用差幾多。

**方法**（同板、同 IDF、同 project、各建一次）：
- 舊 = `bd70185`（NCSTATE 之前，config JSON → cfg structs）；新 = HEAD `1d75fea-dirty`。
- Zero（S3）、`ESP32-S3-Zero-Show`、IDF **v6.1.1**；`git worktree` 建舊樹、同一個 `make.py`。
- 量 ELF section（`.dram0.bss`／`.data`／`.flash.text`／`.flash.rodata`）＋ app `.bin`。

| 項目 | 舊（JSON → cfg） | 現在（＋NCSTATE） | 差 |
|---|---:|---:|---:|
| app image（flash） | 735,264 B | 777,904 B | **+42,640 B** |
| `.dram0.bss`（SRAM） | 101,568 B | 104,208 B | **+2,640 B** |
| `.dram0.data`（SRAM） | 39,223 B | 39,223 B | +0 B |
| 靜態 SRAM 合計 | 140,791 B | 143,431 B | **+2,640 B** |
| flash `.text` | 475,480 B | 485,708 B | +10,228 B |
| flash `.rodata` | 161,052 B | 193,468 B | **+32,416 B** |

**+2,640 B SRAM 逐符號**（`nm -S` diff）：`s_store` 1,156、`s_dirty_keys` 384、
`s_crc_tbl` 1,024（config hash 表驅動 CRC）、`s_result` 40＋pointer／counter ≈80。
**+42,640 B flash**：state 層 code ≈+10 KB、schema 字典／字串 ≈+32 KB。

**其他層**：
- FAT：config JSON **11,872 B 仍然存在**（最高權威），另加 `state.ncst` **140 B**
  （全開 26 筆 184 B）＋`.bak` 同 size → **+約 320 B**；冇取代 JSON。
- 開機 cJSON 暫態：兩邊一樣（**hit 仍然要 parse JSON**，~20–35 KB heap）；
- PSRAM：新加 `s_recs` 768 B（開機一次；SRAM 只剩 4 B pointer）；
- 開機時間：新加 `state_us` **8.5–9.5 ms（hit）**；重建 miss **0.40–0.47 s**（Zero 實測）；
- 好處（不是省位）：runtime set／persist、override 語義、schema 驗證、self-heal。

**結論**：現階段 NCSTATE **未省 RAM／flash**，而係「cfg 之上多一層 cache＋API」：
+2,640 B SRAM、+42,640 B flash、+~320 B FAT、+768 B PSRAM、+~9 ms 開機，
換嚟 runtime 設定與一致性。要真正省位就要做未完成的兩步：
① hit 時跳過 JSON parse（省 20–35 KB 暫態＋~24–30 ms）；
② cfg structs 由 store 取代（省 3,552 B 常駐 SRAM）。flash 字典（29,735 B）唔會消失。

**更正一個舊數字**：§7.300／§7.303 寫「flash 字典 12,404 B」係**漏咗 key 名／path 字串**；
`nc_state_schema_data.c.obj` 實際 **29,735 B**（keys 陣列 10,296＋units 192＋enum pointer 1,916＋
字串 18,071）。`tools/buffer_diagram.py`／`buffer_locations.py` 及相關 note 已更正；
完整表：[`state-storage-budget.md`](../03_notes/state-storage-budget.md) §3.5。

---

<a id="7-306"></a>

### 7.306 2026-11-28（狀態管理器「前後對比」真機實測：JSON 值 vs state 值、persist 前後）

**用家要求**：對比狀態管理器儲存下來的設定「前後」——即 JSON config（來源）vs NCSTATE blob（存下來的值），
以及 runtime 改值 persist 前後。

**新工具**：
- `tools/state_dump.py`：下載／解碼 `state.ncst`，逐 record 對 schema 印出 key／unit／type／state 值
  vs JSON config 值，標 `同 JSON／OVERRIDE／衍生`，並列出未入 blob 的 value key。
- `tools/nc4_file.py get <remote> <local>`：用 FILE_READ（0x2007）由裝置下載檔案（之前只有 query／put）。

**情境 A：原狀（第二次開機，hit）**

`python3 tools/state_dump.py --port <PORT>` →

```text
NCSTATE  state.ncst 140 B
ver=1 count=19 src_hash=0x27e73e6b payload=114 blob_crc=0x27e73e6b crc=OK

 key     name                    unit   state          JSON          狀態
     2  SYS_FRAME_MS            sys       20            20          同 JSON
     3  SYS_NUM_PIXELS          sys       64            64          同 JSON
     4  SYS_LOG_DEBUG           sys        0             0          同 JSON
     1  SYS_CID                 sys    36688       36688（"8F50"）  同 JSON
458753  I80_COUNT               i80        8             8（data[]）  衍生
458754  I80_WR                  i80        2             2          同 JSON
…（I80 DC／CS／FREQ、LED 10 個 key 全部同 JSON）
有入 blob：19 筆；冇入：7 筆（SPI_ENABLE／BAUD／PHASE／POL／SCK／MOSI／MISO）
大小：state.ncst 140 B（header 26＋records 114） vs config JSON 11,875 B（6 檔）
```

**情境 B：`STATUS_SET {"state":{"key":2,"value":25,"persist":1}}` → reboot**

| 項目 | 前 | 後 |
|---|---|---|
| state 的 `frame_ms` | 20（同 JSON） | **25（OVERRIDE）** |
| JSON `system.json` sha256 | `abedab65…716` | **一樣**（冇改 JSON） |
| blob size／count | 140 B／19 | **140 B／19**（25 同 20 都係 1 byte varint） |
| blob `src_hash` | `0x27e73e6b` | **一樣**（cfg 值集冇變） |
| blob `blob_crc` | `0x27e73e6b` | `0xe8e13648`（payload 有變） |
| `status cfg` | `fm=20`、`cmp_ok=1` | **`fm=25`、`hit=1`、`cmp_ok=0`、`mism=1`、`first=2`** |
| 大小 | 140 B | 140 B |

- 語義：`src_hash` 同（JSON 冇改）→ state 贏，override 生效；`cmp_ok=0`／`mism=1` 係預期。
- reboot 時 log 見 `state commit：ESP_OK（dirty=1）`（reboot 前落盤）。

**情境 C：還原 `value=20,persist=1` → reboot**

- state `frame_ms` 返 20（同 JSON）、`cmp_ok=1`、`mism=0`、`hit=1`；
- blob **140 B、crc `0x27e73e6b` 同情境 A 完全一樣**（round-trip 證實數值一致）。

**結論**：NCSTATE 存嘅就係「26 個 value key 之中，實際 active 嘅 19 筆」；`struct` 260 個 key
（links／routes／wifi／未實作硬件）**0 B**。JSON 係來源（最高權威）；state 只係 override／快取，
所以「前後對比」會見到：JSON 不變、state 值變、size 通常唔變（varint），src_hash 唔變、blob_crc 變。

---

<a id="7-307"></a>

### 7.307 2026-11-28（遮罩機制前後：究竟省咗幾多 SRAM？逐件拆開）

**用家問法**：「我應該係節省了大量 SRAM，係講加咗遮罩機制同加之前。」

先定義：呢個設計嘅「遮罩」其實係三件嘢，各自貢獻唔同：

| 機制 | 加之前 | 加之後 | SRAM 影響 |
|---|---|---|---|
| **class 遮罩**（value 26／struct 260） | 如果全部 286 key 都入 store：**3,432 B**（286 格，遠超 96 格上限） | 只留 26 個 value key；store 固定 **1,156 B**（96 格）；實際用 **228 B**（19 筆） | 容量 **−2,276 B**；實際載入 **−3,204 B** |
| **activation mask**（S4） | 未啟動 unit 都會造 record | 未啟動 unit 唔造 record（Zero：SPI 7 個 key 唔入 blob） | **固定 array 唔變**；只省 record／blob（約 −42 B） |
| **entry 瘦身 32→12 B**（S5） | `s_store` 64×32＝**2,052 B** | 64×12＝**772 B** | **−1,280 B** |
| **s_recs 搬 PSRAM** | 768 B 喺 SRAM | 4 B pointer；768 B 喺 PSRAM | SRAM **−764 B** |

**實測歷史（status §7.293／§7.294）**：
state 佔 SRAM **2,820 B → 1,160 B（−1,660 B）**＝ entry 瘦身 −1,280 ＋ s_recs 搬走 −764 ＋
store 64→96 格 +384。之後 S3 回寫再加 `s_dirty_keys` 384＋`s_crc_tbl` 1,024，所以同「完全冇 state」比
最終係 **+2,640 B**（§7.305）。

**「遮罩前後」對照（同一個 schema）**：

| 設計 | store 需要 | 實際用 | blob |
|---|---:|---:|---:|
| 舊計劃：565 key×32 B 全入 | 18,080 B | — | — |
| 冇 class 遮罩：286 key 全當 value（12 B） | 3,432 B | — | ~1,981 B |
| **現在**：class 遮罩＋activation；96 格固定 | **1,156 B** | 228 B（19 筆）／312 B（全開 26 筆） | **140 B／184 B** |

**結論**：
- 同「全 key 儲存」比，**確實省好多**：store 容量 −2,276 B（相對舊 32 B 計劃 −16,924 B）、
  實際載入 −3.2 KB、blob −1.8 KB。
- 但 **activation mask 本身唔會縮細 `s_store`**（固定 96 格，寫幾多筆都佔 1,156 B）；
  真正令 SRAM 數字下降嘅係 **entry 瘦身＋s_recs 搬 PSRAM**。
- 對比「完全冇 state 嘅舊 JSON 模式」，現時仍然 **+2,640 B SRAM／+42,640 B flash**；
  大規模節省要等「hit 跳過 JSON parse＋cfg structs 由 store 取代」。
- 而且 260 個 `struct` key（links／routes／wifi／未實作硬件）完全 0 B store／0 B blob——
  呢個就係「class 遮罩」最直接嘅節省。

完整表格：[`state-storage-budget.md`](../03_notes/state-storage-budget.md) §1.5／§3.5；真機數 §7.306。

---

<a id="7-308"></a>

### 7.308 2026-11-28（用家要求落地：開機掃描筆數 → 動態配置 state store，減少靜態 standby）

**用家要求**（呼應 §7.298）：開機時先掃描有幾多數值，然後再動態申請，減少靜態使用／唔好留一堆 buffer standby。

**改動**（`nc_state_store`）：
- `nc_state_store_t` 由「固定 `e[96]`」改成 **pointer＋n＋cap**（靜態部分 **8 B**）。
- `nc_state_boot_sync()` 在 B02 掃完 records 後：
  - `need = max(cfg records, 舊 blob n_records) + NC_STATE_DYN_RESERVE（8）`
  - `cap = clamp(need, 4, NC_STATE_STORE_MAX=96)`；`heap_caps_malloc(MALLOC_CAP_INTERNAL)` 一次
  - `nc_state_store_bind()`；**開機一次配置、永不釋放、runtime 唔租**（鐵律不變）
  - 配置失敗 → 明示 log＋跳過 state sync（cfg／JSON 仍然權威）
- `status cfg.state` 新增 **`cap`** 欄位（睇實際配置幾多格）。
- Host tests 改為自己 `bind` buffer；**25/25 全綠**。

**Zero 上板實測（`idf=v6.1.1`；OTA 兩次）**：

| 項目 | 改動前（app 263862e7） | 改動後（app 5d5991c8） | 差 |
|---|---:|---:|---:|
| static `.bss` | 104,208 B | **103,056 B** | **−1,152 B** |
| static 合計 | 143,431 B | **142,279 B** | **−1,152 B** |
| store 靜態 | 1,156 B（固定 96 格） | **8 B**（pointer＋n＋cap） | −1,148 B |
| store 開機配置 | — | **cap=27 × 12＝324 B**（19 筆＋8 reserve） | heap +324 B |
| 淨內部 RAM | — | — | **約 +808 B 可用**（−1,152 static＋324 heap） |
| `status cfg.state` | n=19／bytes=140／store=19 | n=19／bytes=140／store=19／**cap=27** | 一樣；`hit=1`、`cmp_ok=1` |
| image | 777,904 B | 778,544 B | +640 B（code） |

- 例：全部支援硬件開齊 26 筆 → cap 34（26＋8）＝408 B，仍然遠低於固定 1,156 B。
- 開機 log（code 內）：`state store：掃到 27 筆 → 開機配置 27 格（324 B internal）`。

**未做（下一步可再壓）**：`s_dirty_keys` 384 B → bitmap 12 B（−372 B）；`s_crc_tbl` 1,024 B →
16-entry nibble 表 64 B（−960 B）或 const flash。兩項做完 state 常駐可再降 ~1.3 KB。

**注意**：未來任務／效果管理器接動態 key 之後，store cap 要由「掃描 .nct／.nce 的 key 數」
計（現時留 8 格 reserve）；唔可以 runtime 再 realloc（鐵律：一次配置、永不釋放）。

---

<a id="7-309"></a>

### 7.309 2026-11-28（兩個「監察用」硬件＋project pair：S3 Generic PSRAM／NoPSRAM）

**用家要求**：根據「中央示範 preset 要係最新、project 唔好只更新一部分」的要求，做兩份
**硬件＋項目** pair 用嚟監察最新情況。

**新增**（每 pair 都有完整 6 個 config 檔，可直接 build／OTA／status）：

| preset（runtime 真相） | hardware（build 事實） | project | pixel 幾何 |
|---|---|---|---|
| `ports/presets/s3-generic-psram/` | `S3/ESP32-S3-Generic-PSRAM` | `S3/ESP32-S3-Generic-PSRAM` | 2 lane × 256 px；環／packed 在 PSRAM |
| `ports/presets/s3-generic-nopsram/` | `S3/ESP32-S3-Generic-NoPSRAM` | `S3/ESP32-S3-Generic-NoPSRAM` | 1 lane × 64 px；環／packed 在 internal |

每個 hardware 有 `board.json／wiring.json／driver.json／sdkconfig.defaults／partitions.csv／README.md`；
project 有 `project.json／sdkconfig.defaults／data/config/*.json`。呢兩個係**通用示範板**，唔綁實體板；
腳位係 demo（GPIO14/15／GPIO14），真板要改 wiring。

**建置驗證（IDF v6.1.1）**：
- `ESP32-S3-Generic-PSRAM` → **752.4 KB**（0xbc180，分區剩 51%）
- `ESP32-S3-Generic-NoPSRAM` → **746.6 KB**（0xbaa40，分區剩 51%）
- `tools/board.py check`：**0 error**（新 pair 的 warn 只係 direct I80 冇 wr/dc＋project sdkconfig 覆寫提示，屬預期）

**防「project 更新唔全面」**：新增 `tools/sync_preset_pairs.py`
- `--check`：project 的 `system／network／tasks／resources` 要同 preset 一致；board／project 的 LED 幾何
  要同 preset `driver.json` 一致；project `hardware.json` 的 I80／USB 要對得上 preset。
- `--write`：由 preset 重寫 project 的 runtime 4 檔（hardware／driver 仍由 `sync_*_presets.py` 生成）。
- **`run_all.sh` 已加閘門**；現時 `preset_pair OK：2 對`、`sync_hardware／driver --check` 全部 OK、host 25/25。

**監察用法**：
```bash
IDF_PATH=$HOME/esp/esp-idf python3 make.py build ESP32-S3-Generic-PSRAM --project ESP32-S3-Generic-PSRAM --fresh
python3 tools/nc4.py --port <PORT> status cfg     # state.hit／schema.bad／act.match
python3 tools/nc4.py --port <PORT> status mem     # static／plan／PSRAM
python3 tools/nc4.py --port <PORT> status tasks
python3 tools/state_dump.py --port <PORT>         # 逐 key 對 JSON
```

**未做**：呢兩個 pair 未有實體板，所以只驗 build／靜態檢查，未上板；上板時要按實際模組改
`wiring.json` 的資料腳同 PSRAM 類型（octal 等）。

---

<a id="7-310"></a>

### 7.310 2026-11-28（LED_WS2812 系列正式落地：只重新定義設定，driver 不變）

**用家定案**：I80 16 線／WS2812 driver 一早支援；今次只係把「點定義」由舊 `LED` block
改成 `LED_WS2812` 系列（每 item = 一條線），**唔重寫 driver**。

**實作**：
1. `driver.json` 新段：
   ```json
   "LED_WS2812": { "enable": 1, "list": [
       { "bus": {"type":"i80","index":0}, "px":256, "order":"GRB", "d_stay":0 } ] }
   ```
   每 item 一條線；`bus.index` = 第幾條 data line；**冇 timing／format／backend／lanes**。
2. `tools/ncportgen.py`：`LED_WS2812` → 生成 legacy `nc_led_cfg_t`（backend=I80、bus=0、
   lanes=list 數、px=每線 px、fmt 由 order 決定、timing 0 = driver 預設）；舊 `LED` 段仍接受。
3. `nc_cfg_load.c` runtime parser：同一套規則（`apply_led_ws2812()`），填 legacy cfg 給 render；
   `LED_*` 系列加入 known device，唔再被當 unknown。
4. schema：`LED_CLK`／`LED_BIT_CELLS` 的 min 改 **0 = 由 driver 預設**（新設定唔再寫 timing；
   0 不會被 schema 當 bad）。schema crc 更新為 `0x8e9bdc45`。
5. 兩個中央示範 pair（PSRAM 2 線×256、NoPSRAM 1 線×64）＋ presets 已遷移到 `LED_WS2812`；
   `sync_*_presets`／`sync_preset_pairs --check` 全 OK。

**驗證**：
- Build：PSRAM pair **754.0 KB**、NoPSRAM **748.1 KB**（IDF 6.1.1）。
- Zero 真機：上傳新格式 `/config/driver.json`（1 線 × 64 px）→ reboot：
  `state.hit=1`、`n=19`、`bytes=137`、`schema.bad=0`、`act.units=usb,i80,led`；
  render／encode 任務照跑（四層四任務不變）。
- 之後已還原 Zero 原本 `driver.json`（舊 `LED` block），board 回 baseline。

**限制（下一輪）**：
- 同一 `LED_WS2812` 內所有線 px 必須相同（現時 I80 driver 一次 transaction 廣播同一幀）；
  要 per-line 不同 px／不同內容 → 先做 frame segment。
  → **2026-11-28 已由 §7.311 取代**：已支援每線不同 px／獨立內容（frame=Σ、DMA=max）。
- `LED_PWM`／`LED_PCA9685`／`LED_APA102` 只有 config 形狀，未讀、未接 backend。
- WS2812 真正協議仍在畫波層 `sw/pixel/nc_pixel_encode.c`；i80 driver 保持純驅動。

---

<a id="7-311"></a>

### 7.311 2026-11-28（LED_WS2812 每線獨立內容＋16×600 極限 benchmark）

**用家要求**：每條線內容要唔同；唔可以推翻之前的畫波測試。跑 16×600（16 條線各自
600 px 獨立內容）極限測試，把 encode 時間盡量壓低。

**實作**（保留舊 API／舊測試）：
- `LED_WS2812.list[]` 每 item 一條線；parser／`ncportgen` 記 `line_px[]`（可以不同）。
- canonical frame 長度 = **Σ px**（每線一段；offset 累加）；I80 DMA 時間 = **max px**。
- `nc_px_codec_pack_bus_seg()`：每條 lane 由 `frame + off[k]` 讀自己的 `px[k]`；
  短線完成後該 lane 出 0（reset，`active mask` 處理 T0H 高位）；完全冇 list 的線＝0。
- `nc_px_codec_pack_bus_seg_mask()`＋i80 DMA 槽**開機預填** `[active][mask][0]` pattern：
  每幀只寫中間 mask word（少 2/3 輸出寫入）。
- render 的 ring px = Σ；i80 backend 的 codec px／DMA units = max。
- 舊 `pack_bus()`（廣播）同舊 host 測試**完全冇改**；新增 segment 對拍測試。

**Host 驗證**：`pixel_test` 新增分段測試（3 線不同 px／內容，逐 tick 對拍獨立
`wave_frame` 參考；mask-only 再對拍 full 路徑）；**402 checks 全過**，run_all 仍全綠。

**真機快速驗證**：Zero 上傳 2 條線（px 64／32）新格式 config → reboot：
render／encode task running、無 crash、state 重建正常；之後已還原 baseline。

**16×600 benchmark（tests 映像、Zero、`0xF062`；payload `[lanes][px][frames][mode]`）**：

| 路徑 | 時間／幀 | 備註 |
|---|---:|---|
| 同內容 broadcast `pack_bus`（舊） | **6.45 ms** | 無 lane transpose；同 §7.220 的 6.36 ms 一致 |
| 每線獨立 segment（初版） | 19.44 ms | 逐 lane lane_px／full write |
| 每線獨立 segment（mask-only＋fast16） | **10.37 ms** | `us_seg`；fast16 一次砌 3 組 64-bit lane word |
| 16×300 獨立 | 4.36 ms | 8×600 4.97 ms → 約 **1.08 µs／px**，linear |
| 失敗實驗 | — | 32-bit payload load 冇幫助；O3／pragma unroll 反而 10.97 ms |

- 獨立內容 10.37 ms 仍在 50 FPS（20 ms）預算內；16 線並行線路時間約 18 ms（600 px），
  encode 同 DMA 可以重疊。
- 廣播 6.45 ms 同獨立 10.37 ms 的差＝16 lane transpose（廣播用 `all` mask，唔使逐 lane 排）；
  **舊測試結果仍然有效**，只係新增「每線不同內容」多付 transpose 成本。
- 量測用 `python3 tools/nc4.py --port <PORT> raw 0xF062 1058020a01`
  （16 lane、600 px、10 frames、mode=1）。

---

<a id="7-312"></a>

### 7.312 2026-11-28（16 IO × 16×16 功能測試 project；每線不同燈效）

**用家要求**：建立一個 16 IO 測試，每條 16×16，各自不同燈效；有幾個長時間運行；
簡單為主，只測「每線獨立內容」呢個功能。

**新增 pair**：
- `ports/hardware/S3/ESP32-S3-Generic-16IO`＋`ports/project/S3/ESP32-S3-Generic-16IO`
- 16 條 I80 直驅 lane（16-bit bus）：GPIO 1,2,4..17；每條 256 px（16×16）。
- `driver.json`：`LED_WS2812.list` 16 條、px 256、GRB；`system.num_pixels=4096`。
- pixel 四層：16 個 group（`0:256`…`3840:4096`）＋16 個 **不同 effect**（math_now／square_wave_now／keep，
  F／l_max／phi 各不相同）；4 個 `end_Time` = 8,192／16,384／32,768 幀（長時間），
  mode `led16test` `play_loop=-1`、`auto_play=true`。低亮度 l_max 64–384（避免 4096 顆全亮電流）。

**驗證**：
- `tools/show_upload.py --check --src ports/project/S3/ESP32-S3-Generic-16IO/data/pixel`
  → **4 個檔全部 OK**（effects 16、map 16 groups、mode 16 項、registry auto_play）。
- Build（IDF 6.1.1、`--fresh`）：**772.2 KB**（0xc10a0，分區剩 50%）。
- `board.py check`：**0 error**（新增 LED_WS2812 專用驗證：每 item 一條線、index=線號、
  px／order、wiring data 腳數夠）。
- `sync_hardware/driver_presets --check` 對新板 OK；host tests 未受影響。

**Zero OTA 實測（2026-11-28 追加）**：
- 查證 [Waveshare wiki](https://www.waveshare.com/wiki/ESP32-S3-Zero)：Zero 有 **24 × GPIO** 引出，
  GPIO33–37 唔引出（Octal PSRAM）；GPIO21 板載 WS2812。可用 16 支非保留腳做 16-bit I80：
  `1,2,4,5,6,7,8,9,10,11,12,13,14,15,21,38`（避開 3／19-20／26-37／43-46）。
- 16IO project 的 wiring／sdkconfig 已改呢組腳；**OTA 16IO image 上 Zero 成功**（app `0c22584b`），
  `fs_format` 重新 seed 後：`act.match=1`、plan PSRAM **51,959 B**（4096 px ring）、
  render／encode／paint／effect 四個 task 全部 `running=1`，冇 crash。
- /pixel 內容（effects/map/mode/registry）已上傳；未有 16 條實體燈鏈，所以**視覺效果未驗**；
  真硬件要再做 level shifter／電源／reset gap 驗證。
- 因此之前講「Zero 只有 8 支 data 腳」係錯：8 支係**舊 wiring 的 dummy 排法**，唔係板上限。

---

<a id="7-314"></a>

### 7.314 2026-11-28（修正：單通道 write=r/g/b/w 殘留上一幀 RGB → 白／綠閃爍）

**現象**：16IO 測試切去每條一個顏色（`write:"r"/"g"/"b"`）之後，GPIO1 panel 仍然白色、
板載燈綠綠地，而且不停閃。

**根因**：`nc_px_layout` 的 `write=R/G/B/W` **只寫自己那個通道**（註解明寫），其餘通道保留原位；
環格會重用，上一版 `write:"rgb"`（白）在 G/B 通道的值冇清 → 新一幀只有 R 變，G/B 仍然高 →
變成白色；板載燈同理變綠。閃爍係因為 R/B 在呼吸，而 G/B 殘留。

**最終做法：保留配對層的「通道可組合」語義，paint 每幀按需要清 canvas。**

- 配對層本來就允許 `write:"r"` 只寫 R、另一個 job 寫 G（`pxLayout_test`／`pxShow_test` 明確驗
  「R 來自 job0、G 來自 job1，互不清走」）；所以**唔可以**在單通道 write 時把其他通道清零
  （試過，2 支 host test 立即 fail）。
- 正確做法：paint 每幀開始前由 `nc_px_layout_needs_clear()` 判斷：
  - 有任何 `write=r/g/b/w`（只寫一個通道）→ 要清；
  - flat 表未覆蓋全部 px → 要清；
  - 全部 `rgb/rgbw/ww/wwww`＋full coverage → 唔使清（0 cost）。
- 16IO 測試係 16 條單通道，所以會行 clear；實測：
  - `clear = 762 µs`
  - `apply = 2,353 µs`
  - `pair = 3,124 µs`
  - `render.enc = 9,490 µs`
  - `frame_us = 19,955 µs`（50 fps 邊緣，`fps_x10=489`）
- 呢 0.76 ms 係**正確性必要成本**；如果全部用 `write:"rgb"`（白色）就唔使清、pair 會回到 ~2.0 ms。
- 唔會清 DMA slot／唔會重新 submit；只清 CPU 寫的環格。

---

<a id="7-315"></a>

### 7.315 2026-11-28（16IO 測試內容擴充：4 個 mode、全部效果類型、不同格數）

**用家要求**：多一點變化和「格數分別」，所有不同效果都要試。

**新增 content（同一塊 16IO project，pixel 四層）**：
- **28 個 effect**，覆蓋全部 6 種 program type：`math_now`／`square_wave_now`／`pulse_wave`／
  `pulse`／`keep`／`starter`；另有 grid cell（64 px／16 px）專用 effects。
- **4 個 mode**（`0xF06D [id]` 切換）：
  - id 2 `led16grid4`（預設）：每 panel 4 段、4 色／效果輪流；
  - id 1 `led16test`：整塊空間波浪（蛇形），覆蓋全部六種 type（lane5 用 starter = 黑）；
  - id 3 `led16grid16`：每 panel 16 段；
  - id 4 `led16sync`：整塊同步呼吸（spacing=0）。
- map：`led16`（16 group）、`led16grid4`（64 group）、`led16grid16`（256 group）。
- `registry` auto_play 第一項改為 `led16grid4`。
- `show_upload --check`：9 個檔全部 OK；已上傳 + reload 到 Zero；PIPESTATS 正常
  （`pair≈2.12 ms`、`render.enc≈9.46 ms`、50 fps）。

**注意**：group 的 `sel` 係**鏈上線性範圍**（16×16 row-major 時 64 px = 4 行），
唔係 2D 幾何格；真 2D checkerboard 要 map 層支援多段 sel／座標映射，今次未做。

---

<a id="7-317"></a>

### 7.317 2026-11-28（NCLAYOUT 快取：全系列上限、總預算＋LRU、開機預建上限）

**用家問**：全系列是否已支援？組合多時快取會否佔大量空間、效果變差？

**現況／上限（先講清楚）**
- pixel 掃描表上限：`NC_PX_MAP_MAX=8`、`NC_PX_MODE_MAX=16`；
  mode entries／group／sel 是動態 pool（16IO 的 256 entries 正常）。
- 快取是 **每個 mode 一個 `.layout`**（key＝mode_hash＋map_hash＋px＋assets_hash＋ver），
  不是 mode×map 的 full Cartesian product；每個 mode 只用自己的 mapping。
- 原本做法：**開機預建所有 mode**，每個 layout 最多 32 KB；16 個 mode 最多 ~512 KB，
  接近 FAT 640 KB free，而且每個 build 39–137 ms → 組合多時 boot 慢、FAT 食滿。
- 冇 eviction：改 effects 後 assets_hash 改變，舊 key 的 `.layout` 永久留低。

**已調整**
- `NETCORE_PIXEL_LAYOUT_CACHE_KB`（預設 **128 KB**，0=不限）：`cache/*.layout` 總量上限。
- 超預算：按 **mtime 刪最舊**（純快取；下次切 mode 重建），當前要寫的檔會 skip。
- `NETCORE_PIXEL_LAYOUT_PREBUILD_MAX`（預設 **4**）：開機只預建 registry list 頭 4 個 mode；
  其餘 0xF06D 切換時才 build／load，避免 16×（39–137 ms）開機 build。
- 單張 >32 KB 仍然唔存（讀表同重建差不多）。
- 真機 16IO（4 modes）：開機預建 `present=4、built=0、ms=35`；pixdiag 正常；
  pipeline 50 fps。`apply` wall time 會含 encode 任務搶佔，唔係 cache 令每幀變慢。

**仍然唔支援**：如果要「每一個 mode × 每一個 map」都預先 cache，現在係 mode 各自 mapping，
唔會生成 Cartesian product；要真全組合要另立 mode，並受 16 modes／128 KB 預算限制。

---

<a id="7-318"></a>

### 7.318 2026-11-28（拆掉 map 8／mode 16／show list 16／scan 32 的硬上限）

**用家定案**：8／16／16／16 只係實作 static array，唔係 storage／效能推導，唔應該做用戶可見上限；
整體唔希望限制用戶設定，只有 RAM／FAT／快取預算呢類真實成本才要講。

**已改（真機 build＋host tests 綠）**
- `nc_px_layer_scan.c`：
  - 目錄 `.json` 檔名改 **動態 array**（原本 `SCAN_ENTRIES=32`，第 33 個檔唔掃）；
  - `nc_px_map_tbl_t`／`nc_px_mode_tbl_t` 改 `{n, rejected, cap, item*}`；item 按掃到檔案數
    `heap_caps_malloc`（PSRAM 優先），**冇 8／16 硬上限**；容量不足只會 `ESP_ERR_NO_MEM`；
  - `nc_px_layer_clear()` 釋放 map／mode／show 動態記憶體。
- `nc_px_show_t`：`list` 改動態 `char (*)[24]`，`nc_px_show_parse()` 按 list 長度 realloc；
  新增 `nc_px_show_free()`。registry list 唔再只 16 個。
- paint：prebuild 候選 array 由 `NC_PX_MODE_MAX` 固定 16 改按 `modes->n` malloc；
  show 迴圈改 uint32。`NC_PX_SHOW_LIST_MAX` 移除。
- mode entries／effects table／group／sel 本來已經係動態（之前已做），今次冇再動。

**仍然係硬上限（下一步）**
- 一個 program **16 段**（`NC_PX_SEG_MAX`）：`nc_px_asset_t.seg[16]` 同 compiled
  `nc_px_prog_t.seg[16]` inline；要拆要改 asset／program／layout cache 的 variable-length
  序列化，係另一個 refactor，今次未做。
- map／mode `id` 欄位仍然 0–255（`uint8_t`）；名稱為主，數字 id 係 legacy。
- `NC_PX_MODE_ENTRY_MAX=8` 只剩 legacy show／bench 固定 array，production paint 唔用。

**驗證**：16IO build 成功、host tests 全綠；16IO 本身 3 maps／4 modes，行為不變。

---

<a id="7-319"></a>

### 7.319 2026-11-28（program 段數動態；id 16-bit；移除單檔 256 KB cap）

**接 §7.318**：拆剩嘅硬上限。

**已改**
- `nc_px_asset_t`：`seg[16]` inline array → `nseg`＋`seg_off`，段放**全域 segment pool**
  （PSRAM 優先，倍增配置）；`nc_px_asset_seg()`／`nc_px_asset_seg_add()` accessor。
  Asset 被 copy（asset table／layout 的臨時表）時 offset 仍然有效。
- `nc_px_prog_t`：`seg[16]` → `nc_px_prog_seg_t *seg` 動態；`nc_px_engine_program_compile()`
  按 asset->nseg 配，`nc_px_engine_program_free()` 釋放。
- `NCLAYOUT` cache ver **1→2**：program segments 改成 variable-length（header＋每條 prog 的
  segments）；save/load 逐條 alloc/copy，舊 cache 自動當版本唔夾重建。
- `nc_px_layout_free()` 釋放每個 aprog 的 prog segments；show plan 加
  `nc_px_show_plan_free()`，compile 後被 skip 的 job 都會 free。
- map／mode `id` 由 `uint8_t` → **`uint16_t`（0–65535）**；JSON 解析上限 65535。
- `SCAN_FILE_MAX`（單檔 256 KB）移除；`read_all()` 由實際檔案大小 malloc，
  唯一失敗原因係冇記憶體。
- `SCAN_NAME_LEN` 32→64、`SCAN_PATH_LEN` 192→256。

**仍然係 storage／效能性質（非 count cap）**
- 檔名／名稱仍係固定 char array：`NC_PX_LAYER_NAME_MAX=24`、檔名 64；
  再大要改動態字串（會影響所有 struct）。
- NCLAYOUT payload 上限 1 MB（cache 安全檢查）；cache 總預算 128 KB、單張 32 KB。
- `NC_PX_LAYOUT_ASSET_MAX=32` 只剩 effect_bench 的固定 vptrs；production layout 的 aprog
  按 distinct 效果動態配置。

**驗證**
- host tests 全部通過；pxAsset 的「20 段」測試改為**完整保留 20 段**。
- 16IO build 成功；OTA 後 50 fps、pixdiag 正常；舊 cache ver1 重建（首次 3 個 mode，
  1,183 ms），之後直接讀。

---

<a id="7-320"></a>

### 7.320 2026-11-28（熱／冷分層策略：只有 active flat 表入 internal；A/B 重測）

**用家定案**：靈活性優先；唔係所有設定都要最好性能，只將「短板」放 internal／最好資源，
其他唔影響大流程的就 PSRAM。要有明確 SRAM 上限，但唔可以失控。

**實作**
- 新增 Kconfig `NETCORE_PIXEL_HOT_SRAM_KB`（預設 **64 KB**，0 = 全 PSRAM）。
- `nc_px_paint_task.c` 新增 `hot_flat_place()`：
  - **只處理「當前 mode 的 6 B flat 表」**（每幀 apply 的短板）；
  - budget = min(Kconfig, `free_internal − 48 KB reserve`)；flat bytes 超過 budget → PSRAM；
  - internal 配置失敗 → 明示 fallback PSRAM，唔會留低冇 flat；
  - 在 `content_apply_mode`、`content_swap_next`、`0xF07F` 之後套用。
- 其他一律留 PSRAM：map／mode／asset／group／sel／segment／layout aprog／job／run／
  program／inactive mode／FAT cache。next mode flat 仍然 PSRAM（warm），換場時才重新
  hotify 當前那張。

**A/B 重測（同一 layout，5 次取最小；`0xF07F`，現行 4fad835-dirty）**

| px | mode/runs | flat internal | flat PSRAM | 差距 |
|---|---:|---:|---:|---:|
| 4,096 | led16test／16 runs | **716–726 µs** | **1,787–1,853 µs** | 約 2.5× |
| 9,600 | full256／1 run（9600 project） | **2,439 µs** | **4,443 µs** | 約 1.82× |

- 4,096 → 9,600：internal **3.4×**、PSRAM **2.4×**；兩者都在 20 ms 內。
- PIPESTATS：16IO 熱 flat 後 `apply avg ≈1,519 µs`（之前 PSRAM 約 2,009）；
  9600 apply ≈2,883 µs（9600 project 物理 frame 288 ms，量 apply 本身）。
- 舊文件「4096 719 µs vs 9600 3.07 ms」係不同 mode／runs／舊 build 的數字，唔係同一條件；
  現行同一 A/B 量到 4096 internal 726 µs、9600 internal 2,439 µs，按 px 比例合理。
- 格式更新（動態 segments／cache ver2）**唔影響 flat 6 B 熱路徑**；差距來自 mode／runs／量測條件。

**策略排序（由最重要到最不重要）**
1. **active flat 表**：唯一每幀掃全 px 的短板 → 有 budget 就 internal，否則 PSRAM（fallback）。
2. next mode flat／layout：warm PSRAM；換場時 activate（copy/flatify）一次，不長期佔 SRAM。
3. value pool／task stack／encode 小 buffer：internal（現狀）。
4. asset／map／mode／segment／inactive layout／program：PSRAM（冷／換場才用）。
5. JSON／FAT layout cache：FAT cold；開機／換場才讀。

**未做（下一步可選）**
- next-mode flat 的背景 activate／預取（現時只 hotify 當前）。
- 依播放歷史動態調整 budget（目前固定 64 KB＋free reserve）。

---

<a id="7-322"></a>

### 7.322 2026-11-28（NCLAYOUT 哈希／重建邏輯審查＋修正；binary cache vs rebuild；SRAM 容量預測）

**「壓縮版本」定義釐清**：NCLAYOUT 本身就是 binary（唔係 JSON），即用家講嘅壓縮版；
15.9 ms 係 FAT 讀 **57.6 KB flat 表**，唔係 layout cache。layout cache 實測：
- 16IO grid16 mode：`cache_b = 7,456 B`；
- FAT 以 3.6 MB/s 計，讀一張約 **2.0 ms**；
- 加 flatify **631 µs** → cache hit 約 **2.6 ms**；
- cache miss build **39–137 ms**；預熱 swap 實測 **817 µs**。

**發現並修正兩個 hash／cache bug**
1. `content_prepare_next()` 同 `cache_prebuild_missing()` 的 cache key 用咗
   `assets_hash(s_content.assets)`（當前 mode），但實際 build 用 next mode 的 asset 表
   （`next_assets`／`tmp`）→ key 同內容唔一致，會 miss／讀錯。已改用對應 asset 表。
2. `content_prepare_next()` 建完 next layout 後**冇 save cache**，所以每次預建都係 cache miss；
   已補 `layout_cache_save()`（≤32 KB 且預算內）。
- 實測：首次 `next_us=23.9 ms`（miss＋build＋save）；之後 cache hit `next_us=6.85 ms`
  （包 asset 表 build／cache 讀／flatify，不只是 swap）。
- `content_swap_next()` 實測 `last_swap_us=817 µs`（含 hot_flat_place re-flatify）；
  新增 `0xF07F` 回覆 `last_swap_us`、`0xF07D` 回覆 `cache_b` 方便再量。

**SRAM 容量預測（真機當前）**
- `free_int = 148,671 B`（約 145 KiB）；policy reserve 48 KiB；
  hot budget = min(64 KiB, free_int−48 KiB) = **64 KiB**。
- 16IO flat：24,576 B → **可放 2 張**（48 KiB，current＋next）；
  9600 flat：57,600 B → **只可放 1 張**（2 張 115 KiB 超 budget）。
- 目前 policy 只 hotify current flat（16IO 24 KiB）；其他 aprog／program／segments 仍是 KB 級，
  可以選擇放入，但每幀影響極細，暫不放。

**結論**：cache hit 換場 0.8–2.6 ms，真係唔需要複雜預熱；預熱只對 cache miss（39–137 ms）
有意義。hash 修正後 next prefetch 有效，cache 亦會持久化。

---

<a id="7-323"></a>

### 7.323 2026-11-28（用家定案：**全 PSRAM**，消除容量焦慮；極限時間量測）

**決定**：`NETCORE_PIXEL_HOT_SRAM_KB` 預設改 **0**（全 PSRAM）；16IO project 亦明寫 0。
理由：實測 PSRAM 已經在 20 ms 內；internal SRAM 唔需要為 pixel 容量負責，亦避免容量焦慮。

**16IO 4,096 px 全 PSRAM 實測（真機）**
| 指標 | 值 |
|---|---:|
| pair（clear+apply+white+commit） | 3.08 ms |
| clear | 0.73 ms |
| apply | 2.33 ms |
| encode | 9.41 ms |
| tx | 0.80 ms |
| frame | 19.97 ms（50 fps） |
| 0xF07F A/B | internal 716 µs／PSRAM 1,900 µs |
| cache hit swap | 193 µs（冇 hotify 成本） |

**9,600 px**
- 單 lane：線路 288 ms／幀，apply PSRAM 4.44 ms → 線路主導。
- 16 lanes×600 並行（估算）：線路 18 ms、encode 10.4 ms、apply 4.44 ms；
  CPU 合計 14.8 ms <20 ms，margin 約 2–5 ms，全 PSRAM 仍然可行。

**Cache／換場（一次性）**
- cache hit 讀取約 2 ms＋flatify 0.34–0.63 ms ≈2.6 ms；
- 預熱 swap 193 µs；next cache hit 6.85 ms；cache miss 23.9 ms；
- cache miss build 39–137 ms／mode（只建一次）。

**結論**：pixel 全 PSRAM；internal free 約 100–148 KB、FAT 640 KiB free；
現時與 16×600 極限都仍在 20 ms 預算內。要更高 px／fps 才再考慮 hot flat，
但預設唔會佔 SRAM。

---

<a id="7-324"></a>

### 7.324 2026-11-28（啟動階段預建**全部** mode；runtime 不再 build）

**用家定案**：cache miss build／完整 build **唔應該喺 runtime 出現**，啟動階段就要做完。

**改動**
- `NETCORE_PIXEL_LAYOUT_PREBUILD_MAX` 預設 **0 = 全部 mode**（舊 default 4）；
  16IO project 明寫 0。
- `cache_prebuild_missing()`：limit=0 時用 `modes->n`，逐個 mode 預建＋save；
  reload（0xF06F）成功後亦再跑一次，等同重新啟動。
- 仍受 cache 總預算（128 KB）／單張 32 KB 限制；如果總 cache 超過預算，LRU 仍可能
  淘汰，要調高 `NETCORE_PIXEL_LAYOUT_CACHE_KB` 或 0=不限。

**真機（16IO 4 modes）**
| 情況 | 結果 |
|---|---|
| fs_format 後第一次開機 | `present=1、built=3、1,238 ms`（總共 4 張） |
| 第二次開機 | **`present=4、built=0、25 ms`** |
| next 預建 cache hit | **5.8 ms** |
| 預熱 swap | **206 us** |

→ runtime 切 mode 只讀 cache／swap，冇 build；只有 cache 被預算淘汰或 layout >32 KB
例外仍會重建（16IO 4 個 mode 合共遠低於 128 KB，唔會發生）。

---

<a id="7-325"></a>

### 7.325 2026-11-28（32 KB／128 KB 係政策唔係格式上限；cache 舊 key 清理）

**釐清**
- **32 KB**：單張 `.layout` 值唔值得存嘅**政策門檻**（可改），唔係格式上限。
- **128 KB**：cache 總量預算（Kconfig `NETCORE_PIXEL_LAYOUT_CACHE_KB`，0=不限），
  亦係政策，唔係格式上限。
- 真正格式限制：header／record 欄位闊度（aprog u16、counts 等）、單一 payload 1 MB
  安全檢查、FAT 容量。

**cache 估算公式（用家要求白話）**
```text
cache ≈ 44B header
      + 40B × 效果程式數（aprog）
      + 32B × 波形段數（segments）
      + 12B × 工作項數（jobs）
      + 16B × 連續區段數（runs）
```
- `aprog`：一個效果編譯後的小程式（每個不同 effect 一份）。
- `segments`：正弦／方波／脈衝等波形段。
- `jobs`：一個效果要寫哪個通道（r/g/b…）。
- `runs`：連續寫哪幾顆 pixel 的區段；通常係最大項。
- 例：16IO grid16 = 256 runs（4 KB）＋其他 ≈ **7.5 KB**。

**新增：cache 舊 key 清理**
- `cache_prebuild_missing()` 全部 mode 預建時收集目前有效 key；
  完成後 `cache_cleanup_stale()` 掃 `/data/cache/*.layout`，唔喺有效 key 清單就刪。
- 效果／map／mode 一改，key 變；舊 cache 唔再佔 128 KB 預算，亦唔會被 LRU 誤用。
- 真機驗證：手動放入 `deadbeef.layout` → reload 後 **exists=0**；
  4 個有效 cache 仍然 `present=4、built=0`。

**未改**：單張 >32 KB 仍然唔存（效能政策）；如果將來要保證所有 mode 零 runtime build，
可以調高門檻或改存大表。

---

<a id="7-326"></a>

### 7.326 2026-11-28（FAT cache 總量預設不限；32 KB 只保留效能門檻）

**用家定案**：cache 係 Flash／FAT 上的檔案，而 flash 以 MB 計（複雜板可 16 MB），
唔需要 128 KB 的 disk cache 總量上限；PSRAM／SRAM 容量同呢個數無關。

**改動**
- `NETCORE_PIXEL_LAYOUT_CACHE_KB` 預設 **0 = 不限**（不再 LRU 按總量刪）；
  16IO project 明寫 0。
- 舊 key 由 `cache_cleanup_stale()` 清，所以「不限」唔等於無限累積。
- 單張 >32 KB 仍然唔存：呢個係**讀表 vs 重建的效能取捨**，唔係容量上限。
- 真正上限只剩 FAT free（現板 data 分區 total 872,448 B、free 663,552 B；
  flash 本身係 4 MB，app／NVS／data 分區切分，唔係全部可放 cache）。
- PSRAM（~1.7 MB free）同 internal SRAM 都唔受 128 KB 影響。

**真機驗證（16IO）**
- `prebuild present=4、built=0、28 ms`；`pair=3.11 ms、apply=2.34 ms、
  frame=19.99 ms、50 fps`；
- FAT free 663,552 B（約 648 KiB），4 個 cache 遠低於容量。

---

<a id="7-327"></a>

### 7.327 2026-11-28（單張 32 KB 門檻也改為可調；預設不限）

**用家追問**：32 KB 限制呢？cache 在 flash（MB 計），唔需要容量上限。

**結論**：32 KB 從來唔係格式上限，只係「讀 cache 快唔快過重建」的效能政策。
已改成 Kconfig：

- `NETCORE_PIXEL_LAYOUT_CACHE_FILE_KB` 預設 **0 = 不限**；
- 設 >0 可保留舊政策（例如超大表讀取慢過重建時）；
- **真正硬上限**只剩：payload 1 MB 安全檢查、FAT free；
- 總量上限亦已預設 0（不限），舊 key 仍由 cleanup 清。

**影響**
- 16IO 現有 layout 1.6–7.5 KB，完全低於舊 32 KB，行為不變；
- 巨型 layout（幾千 runs）現在都會存 cache，啟動時建好，runtime 直接讀；
- 代價：>32 KB 的 cache 由 FAT 讀取可能比即場重建慢；如果某 project 真係咁，
  可把 `CACHE_FILE_KB` 設回 32（保留舊行為）。

**真機**：16IO `present=4、built=0、28 ms`；free_int 125 KB；50 fps。

---

<a id="7-328"></a>

### 7.328 2026-11-28（清走最後一批 cache 魔法數字）

**用家定案**：重建策略已經有；唔要奇奇怪怪的固定數字限制。

**已清**
- 單張 32 KB：改成 Kconfig `CACHE_FILE_KB`，預設 **0=不限**。
- 總量 128 KB：改成 Kconfig `CACHE_KB`，預設 **0=不限**。
- `layout_cache_file_max()` 不再 clamp 1 MB。
- NCLAYOUT load 的 **payload 1 MB 魔法上限移除**：改用實際檔案大小驗證
  （`file_size >= header + payload`），payload 太大只會 lalloc 失敗；
  save 亦唔再被 1 MB 擋。
- 舊名 `NC_PX_MODE_ENTRY_MAX`／`NC_PX_LAYOUT_ASSET_MAX` 改成
  `NC_PX_LEGACY_JOB_MAX`／`NC_PX_BENCH_ASSET_MAX`，只留舊 show／bench 用；
  production 動態，唔再似用戶限制。

**仍然存在（真格式／硬件）**
- 名稱／slice 的固定 char array（`NC_PX_LAYER_NAME_MAX=24` 等）——storage format；
- FAT free（現板 648 KiB）；
- PSRAM／internal RAM、DMI／線路速度。

**驗證**：16IO build 成功、host tests 全綠；cache `present=4、built=0、28 ms`，
50 fps 不變。


---

<a id="7-329"></a>

### 7.329 2026-11-28（全面體檢／驗收：修正 5 個隱藏問題，數字以最新量測為準）

詳見 [acceptance-2026-11-28.md](acceptance-2026-11-28.md)。

**最新真機（16IO、全 PSRAM）**：frame 20.59 ms（≈50 fps）、pair 3.01 ms、apply 2.26 ms、
encode 9.96 ms、prebuild present=4/built=0/26 ms、cache hit swap 188 µs、
free_int 125–196 KB、PSRAM free 1.80 MB、FAT free 648 KiB。

**今次修正的隱藏問題**
1. dynamic table 的 uint8 迴圈（>255 會 wrap）→ uint32/uint16；
2. `ref_is()` 數字 id cast uint8 → uint16；
3. `0xF06D` mode id 只 1 byte → 支援 2-byte LE，`s_pending_mode` uint16；
4. asset segment pool offset uint16 → uint32（總 segment >65,535）；
5. cache cleanup 改為 **pre-clean（先清舊 key 再 prebuild）**，避免舊 cache 佔滿 FAT 令新 save 失敗。

**驗收**：build matrix（16IO／Generic-PSRAM／Zero-Show／Matrix-Show／EffectPerf／C3／P4）
全通過；host tests 全綠；preset gates 全綠；stale cleanup 真機驗證。
**狀態：PASS**，已知非阻塞限制見 acceptance 文件 §5。


---

<a id="7-330"></a>

### 7.330 2026-11-28（全會話全面驗收：18 projects build、host/gates 全綠；報告 PASS）

完整報告：[acceptance-2026-11-28.md](acceptance-2026-11-28.md)。

- **18 個 project 全部 build 成功**（C3×1、P4×3、S3×14）。
- host tests／preset pair／schema／state budget／id／pixel config gates 全通過。
- `board.py check`：**0 errors、22 warnings**（舊 sdkconfig artifacts、P4 舊 WS2812 單線 enable0、
  舊 project `USB` 鍵等，非阻塞）。
- `selftest.py --skip-ota`：18/21；3 fail 係 16IO project 冇 hub／test bench，屬環境預期。
- 真機：cfg 29.8 ms、state 9.8 ms、NCSTATE hit、19 records/139 B、schema286；
  pixel frame 20.59 ms（約50fps）、pair 3.01 ms、apply 2.26、encode 9.96、
  cache present4/built0/26 ms、FAT free648 KiB、PSRAM free1.80 MB。
- 體檢修正：uint8 溢位、id 截斷、mode id 2-byte、seg_off uint32、cache pre-clean。
- **驗收狀態：PASS**。


---

<a id="7-331"></a>

### 7.331 2026-11-28（UTF-8 中文＋結構改寬後重測）

- name／JSON 字串支援 raw UTF-8；`\uXXXX` 已解碼；固定 array 截斷加 UTF-8 邊界 trim，
  8 個中文字（24 B）會乾淨截成 7 字（21 B），唔會切半個 codepoint。
- 檔名仍建議 ASCII；中文檔名視 FATFS LFN／VFS，未列保證。
- 結構尺寸：asset 42→44 B（+2）；map/mode 在 host 因 padding 不變；
  MCU 估算 mode 約 +4 B、asset +2 B。16IO 約 +76 B；1,000 modes 約 +6 KB；
  65,535 modes 約 +0.4 MB。
- 重測 16IO：frame **20.00 ms／50 fps**、pair 3.11 ms、apply 2.34 ms、
  encode 9.37 ms、PSRAM free 1.81 MB、FAT free 648 KiB；冇回歸。
- pxAsset_test 新增 UTF-8 測試：raw 中文／7 字／8 字截斷／`\u` 逃逸全部 PASS。

---

<a id="7-332"></a>

### 7.332 2026-11-28（Phase 1：pixel name dictionary 模組＋持久化＋更新政策）

**用家定案**：外部 JSON 保留完整 UTF-8 名；掃描後建 name→id 字典，內部只存 id；
正常只 lookup，不存在才 append；用 id 找到但實際 name 與實時值不同 → **直接覆蓋**；
手動刪字典檔才重建。

**已實作（Phase 1，尚未接入 struct）**
- `nc_px_name_dict.{h,c}`：
  - UTF-8 bytes→id，hash lookup＋open addressing；
  - `find`／`intern`（不存在 append、dirty）／`intern_id`（同 id 不同名直接覆蓋）；
  - atomic `save`（tmp→rename）＋`load`（magic/ver/CRC；缺失 NOT_FOUND、壞檔 INVALID_STATE）；
  - 手動刪檔 → 下次由 scan 重新加入。
- `nameDict_test` host 測試：中文、重複、同 id 同名/不同名覆蓋、save/load、
  缺失/壞檔，全部 PASS；已加入 run_all。
- 16IO build 成功。

**下一步 Phase 2**：asset／map／mode／group／entry／show 的 name 改存 id，
layout cache 改 name_id＋dictionary CRC；舊 cache 版本++。Phase 1 模組未改變現有行為。


---

<a id="7-333"></a>

### 7.333 2026-11-28（Phase 2/3：name dictionary 接入全部 pixel 名／refs；快取與真機重驗）

- `nc_px_name_dict` 已接入 asset／map／group／mode／entry／show：
  - 內部用 uint32 name_id；entry 用 group_id／effect_id；
  - `names.ncc` load/lookup／append／同 id 覆蓋／atomic save；
  - 手動刪 names.ncc → reload 重建並清舊 `.ncc`。
- 名長度：冇 24 B cap；pxAsset_test 18 個中文字（54 B）完整保留；
  8 字亦完整（唔再截 7 字）。
- 真機：
  - names.ncc 5,244 B／369 名；
  - 正常 reload／開機 cache **present=4、built=0、26 ms**；
  - 刪 names 後 reload：清 4 個舊 cache、重建、下次 reload 4/4；
  - frame 19.99 ms／約50fps、pair 3.12 ms、apply 2.35 ms、encode 9.39 ms；
  - PSRAM free 1.82 MB、internal free 196 KB。
- 全 host tests 綠；18/18 project build 成功（EffectPerf bench 名寫入已改 ID）。
- 修正：reload 路徑 stack 過大（512B path buffers → 256B，避免 paint task stack overflow）。


---

<a id="7-334"></a>

### 7.334 2026-11-28（name dictionary 最終驗證：18/18 build、host 全綠、真機 cache 4/4）

- 最後一輪 18/18 project build 成功；host tests 全部通過；board.py 0 errors／22 warnings。
- 真機：names.ncc 5,244 B／369 名；prebuild present=4、built=0、26 ms；
  frame 19.99 ms／50 fps、pair 3.12 ms、apply 2.35 ms、encode 9.39 ms；
  PSRAM free 1.82 MB、internal free 196 KB。
- 手動刪 names.ncc：清 4 個舊 .layout、重建字典；下一次 reload 4/4 cache hit。
- 名長：54 B 中文名完整保留；24 B 限制已移除；檔名仍受 FATFS 64 B／建議 ASCII。


---

<a id="7-335"></a>

### 7.335 2026-11-28（cache 副檔名統一 `.ncc`）

- `names.ncd` ＋ `<key>.layout` → **`names.ncc` ＋ `<key>.ncc`**，全部 derived cache 放 `/data/cache/`。
- header magic `NCNAMES`／`NCLAYOUT` 分辨；cleanup／trim 跳過 `names.ncc`。
- 舊 `.layout`／`names.ncd` 自動清走（migration）；實測 OTA 後 names.ncc 5,244 B、cache present=4／built=0。
- 刪 names.ncc → reload 清 4 個舊 cache、重建、下次 4/4 hit。
- `.json` 來源、`.nce/.nct` 編譯模組、`.part/.tmp/.bak` 暫存、`.bin` firmware 保持分類。
- 文件：`docs/03_notes/pixel-storage-layout.md`。

---

<a id="7-336"></a>

### 7.336 2026-11-28（所有 pixel cache 集中在 `/data/cache`）

- runtime cache：`names.ncc`＋`<key>.ncc` 全部喺 `/data/cache`。
- bench 診斷 cache 亦由 `/data/bench_layout.layout` 搬去
  `/data/cache/bench_layout.ncc`；只剩一個 cache 目錄。
- 舊 `names.ncd`／`*.layout` 已自動清走。
- `.part`／`.tmp`／`.bak` **唔係 cache**，係 atomic 寫入／last-known-good，
  刻意放喺目標檔旁邊；`.nce`／`.nct` 係編譯模組，亦唔係 cache。


---

<a id="7-337"></a>

### 7.337 2026-11-28（cache 自我描述：magic／version／key／CRC）

- `.ncc` 只係 cache 外層分類；真正 type 在 header magic：
  - `NCNAMES\0`：名稱字典（ver1、count、payload bytes、CRC）；
  - `NCLAYOUT`：layout（ver3、key、px、naprog/njobs/nruns/nvals、payload bytes、CRC）。
- loader 先驗 magic／version／key／長度／CRC；錯 type 或舊版會安全重建，唔會誤讀。
- 文件加 header 對照表；可用 `xxd -l 16` 一眼看 magic。


---

<a id="7-338"></a>

### 7.338 2026-11-28（cache 根升至 `/data/cache`，全系統共用）

- cache 由 `/data/pixel/cache` 升至 **`/data/cache`**；pixel cache 只住這裡。
- `/data/cache/names.ncc`、`/data/cache/<key>.ncc`、`/data/cache/bench_layout.ncc`。
- 舊 `/data/pixel/cache` 由 migration helper 清空並 rmdir；實測舊 path names.ncc exists=0。
- config／state 之後可直接用 `/data/cache`（同一個 root），唔需要再開新 cache 目錄。
- 真機：cache present=4／built=0、26 ms；names.ncc 5,244 B；PSRAM free 1.82 MB。

---

<a id="7-339"></a>

### 7.339 2026-11-28（固件缺口清單：10 條硬缺口＋`/host/` 定位）

- 新增 [`gap-review.md`](gap-review.md)：逐個 component 讀 code 對文件，列出 10 條
  硬缺口（RMT／PARLIO／真面板／ETH-SPI＋static IP／NC4 `out` 轉發／外掛
  0x3400 指令／device 層只有 LED／OTA rollback／跨機同步／UI-BLE）、半成品、工程債、
  文件漂移（AGENTS §2.2 誇大 transport、roadmap 過時）。
- **今次冇上板**：sandbox 開唔到 serial（Operation not permitted），全部係 code／文件
  證據，唔係即場 `status` 數字；凡標「未驗」維持未驗。
- 結論：核心路徑（S3＋I80＋NC4＋config/state＋OTA）冇基礎缺陷；「支援晶片都用得」
  未成立 —— C3 冇任何後端出到 WS2812（冇 LCD_CAM、RMT 未實作）。
- **`/host/` 定位（用家方向）**：唔應該做獨立角色／頂層目錄；本質係一個沙盒 backend
  （`nc_mod_backend_t` 只有 WAMR 一個實作）。但**唔可以原封搬入 `driver/`**
  （`driver` 只准 include `esp_driver_*`／`soc`；`nc_mod.c` 用 task_manager／config／mem），
  兩個合規落位：**(A)** `sys/ncm` 整包搬（建議先做）；**(B)** `driver/drv_wamr`＋`sys/ncm`
  分拆（要改 backend 介面，等第二個 backend／P4 AOT 才做）。遷移 checklist 見 gap-review §6.5。

---

<a id="7-340"></a>

### 7.340 2026-11-28（效果／模式歸屬釐清＋bench 清單）

- **四樣材料**（`gap-review.md` §4.1）：引擎＝`sw/pixel/engine/`（`program_value` 由
  `pixel_effect_task` 叫）；`components/effects/pixel_effects/` 5 個 C 效果
  **零呼叫**（`nc_pixel_effects_register()` 只有 header 註解＋`pxEngine_test`），
  係舊 8×8 引擎退役後留低嘅死代碼，但仍然每塊板都編。
- **模式管理冇獨立 component**：解析喺 `sw/pixel/asset`，選擇／`0xF06D`／輪播／
  reload／plan／cache 全部喺 `pixel_paint_task`（2,117 行）→ policy 同 mechanism 混住。
- **一幀流程**：paint task 建 plan → `nc_pipe_aprog_publish` → effect task 每 px
  `program_value()` 出 12-bit → `nc_pipe_effect_copy` → paint 寫環＋white mix →
  encode task 出 bus word → render task DMA → 燈。
- **bench 三種**：`0xF062` PXBENCH（`sw/pixel/nc_pixel_bench.c` 178 行，`NETCORE_PXBENCH`
  預設 n 但 6 個 project 明開，含 Matrix-LED-Textkit）；`0xF065/67/69/77`
  （`components/bench/effect_bench/`，只 EffectPerf 編）；`tools/hosttest/*_bench`
  （唔入 firmware）。`0xF062` 另有 test_action 第二份實作，兩者同時開會被
  `nc_action.c:115` 丟後來者並報錯。
- **`/host/` 加第三個落位 C**：`driver/drv_ncd`（純容器解析）＋`driver/drv_wamr`＋
  `sys/ncm`；原因係 `sw → sys` 方向令 parser 唔可以住 `sw/`。

---

<a id="7-341"></a>

### 7.341 2026-11-28（ncm 定位糾正：test-only 事實＋三拆方向）

- **事實查清**：`main.c` 所有 ncm 段落本來已經包喺 `#ifdef NC_ENABLE_TESTS`
  （`:4476`／`:4482`／`:4527`／`:4537`／`:4567`）；單獨開 `NC_ENABLE_NCM` 只會編
  component、冇人用 → **release 完全冇 ncm**。但 `AGENTS.md` §5 仍把「NCM 引擎」
  列做核心（房東）→ 文件同 code 相反，係「位置錯」觀感的來源。
- **用家方向（2026-11-28）**：`host` 角色取消，三拆 ——
  (1) `nc_mod.c`／`nc_mod_engine.c` 屬 **pixel 系列**；
  (2) 資源表／arena 帳／status 屬 **sys**（`nc_res.c` 應該消失，由呼叫方叫 sys API；
  status 要加 `nc_status_register()`，因為而家係 main 的 static `status_add`）；
  (3) main 的 glue（掃描／declare／載入／tick／`0xF0xx`）寫喺 **測試指令區**，
  唔寫入核心。
- **可行性**：任務用 `NC_TASK_AUTO_REG`（constructor）同指令用 `NC_ACTION_TABLE_DEF`
  都係自註冊 → main 可以完全唔識 ncm。
- **切法更正（用家兩次指正）**：唔係「解碼器獨立、其餘 pixel」，而係
  **「解碼＋運行」成套係一個插件工具**（`sw/plugin/`：`open`／`tick`／`render`／`close`）。
  `.nct`／`.nce` 只係 payload 兩種（`task_tick` vs `nce_render`），工具兩種都要跑；
  工具唔識 pixel／task／status。客戶端：`.nce` → `sw/pixel` adapter、`.nct` → `tasks/`、
  掃描／arena／`0xF0xx`／status → `test_ncm`。`nc_mod.c` 要**拆**，唔係搬。
- 詳見 [`gap-review.md`](gap-review.md) §6.4（解碼器／宿主分家）。

---

<a id="7-343"></a>

### 7.343 2026-11-28（拆出插件工具 `sw/plugin`：解碼＋運行；ncm 只剩政策）

**做咗（第一步，唔搬 main 的 glue）**
- 新 component `components/sw/plugin/`：`nc_ncd`／`nc_meta`／WAMR 引擎（由 `host/ncm` 搬入）
  ＋新外殼 `nc_plugin.c`（backend 註冊／暫停閘／四個動詞）。
- 對外 API：`nc_plugin_set_arena`／`set_backend`／`open`／`step`／`close`／`deinit`；
  把手係 opaque `nc_plugin_t`（WAMR 版 = slot 指標）。
- 引擎唔再識 `nc_mod_t`：改收 `nc_plugin_src_t`（name／payload／size／fmt／kind）；
  `nc_mod_name/payload/module_format` 三條 accessor 刪除。
- OTA 暫停改由呼叫方注入：`nc_plugin_set_pause_check(nc_ota_action_paused)` →
  **`plugin` 唔再 include `ota_action`**（全樹最後一條反向依賴消失）。
- `nc_mod.c` 只剩政策：掃描／arena／live／預算／attach；`nc_mod_set_backend()` 刪除。
- `main.c`：`nc_plugin_set_backend(nc_plugin_wamr_backend())`。
- CMake：`sw/plugin` 同 `host/ncm` 同一個 `NC_ENABLE_NCM` 閘；WAMR 依賴搬去 plugin。

**順手修好嘅既有問題**
- `--tests` 映像其實一直編唔過：`nc_test_action.c` 的 `0xF064 PROGBENCH` 仍在用
  `asset.seg[]`（2026-11-28 已改成全域 segment pool）＋`strcpy(name)`。
  已改用 `nc_px_asset_seg_add()`／`a->name = "bench"`。release 唔編 tests，之前驗收冇撞到。

**驗證（idf=v6.1.1 macOS）**
- `bash tools/hosttest/run_all.sh`：**26 支全過**（含 `mod_test`／`ncd_test`）。
- `make.py build ESP32-S3-Matrix --project ESP32-S3-Matrix-LED-Textkit --tests`：✔
- `make.py build …`（release，NC_ENABLE_NCM=OFF）：✔ `esp_net_core.bin` **799,680 B**
- **未上板**（serial 被 sandbox 擋）：WAMR 真的 instantiate／tick 仍然未驗；
  下一步係 `nc_mod.c` 三拆（scan／arena → `test_ncm`、status → sys）＋ `.nce` adapter。

---

<a id="7-344"></a>

### 7.344 2026-11-28（兩支插件測試；`NC_ENABLE_NCM` 取消）

**新增 host 測試（兩個世界各一支）**
- `tools/hosttest/pluginTask_test/`：`.nct`（無 manifest → kind 由副檔名）→
  工具收到 `kind=TASK`／payload size／name；每 tick 一次 `step(frame_id)`；
  `unload` 時 `close` 一次；重新載入 arena 回收後再走得通。
- `tools/hosttest/pluginEffect_test/`：`.nce` → `kind=EFFECT`；status 見到
  `"kind":"effect"`；**連續 3 次超支 17 ms → 標 bad、live=NULL**（效果唔可以拖死輸出）；
  unload 時 close。
- 兩支都用假 backend（唔需要 WAMR），所以 CI 跑得；真 WAMR 行為仍然要上板。
- host shim（`esp_*`／`dirent`／`mod_host.c`）由 `mod_test/include` 搬去
  `tools/hosttest/hostshim/`，三支測試共用。

**建置閘簡化**
- 取消 `NC_ENABLE_NCM`（佢一直只係跟 `NC_ENABLE_TESTS` 走，單獨開係 inert）。
  而家 `sw/plugin` ＋ `host/ncm` 都只喺 `NC_ENABLE_TESTS` 加入 → release 完全冇。

**驗證（idf=v6.1.1 macOS）**
- `bash tools/hosttest/run_all.sh` → **28/28**（新增 2 支全綠）。
- `--tests` build ✔；release build ✔ `esp_net_core.bin` 799,680 B（同上一節一樣）。
- 未上板：WAMR 實例化／tick 仍然未驗。

---

<a id="7-345"></a>

### 7.345 2026-11-28（ncm 接線搬出 main：`test_ncm_action`＋兩個 sys 接口）

**搬走嘅嘢（main.c 冇再出現任何 `nc_mod_*`／`nc_plugin_*`）**
- 新 `components/action/test_ncm_action/nc_ncm_boot.c`：掃描／arena 宣告（declare）、
  `nc_mod_init`（on_start）、8 KB boot task（載入）、task 登記（`NC_TASK_AUTO_REG`）、
  `ncm.info` provide、`"ncm"` status 區塊 —— 全部「元件自己現身」。
- main 只剩兩行通用接線：`nc_task_post_run()`（start_all 之後）＋
  `nc_status_append(keys, …)`（STATUS_GET 尾）。

**新嘅兩個 sys 接口**
- `sys/nc4/include/nc_status.h`：`nc_status_register(key, fn)`＋`nc_status_append()`；
  provider 回「值」JSON，外層 key 由工具補；重名／滿額明示拒絕。
  呢個係「元件唔使經 main 都可以有 status」的唯一辦法。
- `sys/task`：`nc_task_post_register()`／`nc_task_post_run()` —— start_all 之後的一次性
  回呼（runtime 載入要等 registry 唔再被搬動）。
- `NC_PLAN_CLS_BULK` 由 main.c 搬入 `nc_plan.h`（ncm 接線搬出後兩邊都要用）。

**驗證（idf=v6.1.1 macOS）**
- host tests **28/28**；`--tests` build ✔；release build ✔ **799,376 B**（−304 B）。
- 未上板：模組載入／tick／status 真機未驗。

---

<a id="7-346"></a>

### 7.346 2026-11-28（`.nce` 的 ABI descriptor 落地；status ncm 文件同步）

**做咗**
- `nc_plugin_src_t` 加 `px`／`mem_bytes`（loader 由 manifest 填）。
- `nc_plugin_desc_build()`（純函式，host 可測）：砌 ABI v0 descriptor
  （`px_count`／`fb_off=96+4K`／`fb_bytes`／`sc_off`／`sc_bytes`）；
  fb 放唔落線性記憶體 → 回 false，engine 拒絕開（唔會開一個一定 trap 的插件）。
- WAMR backend：instantiate 後把 28 B descriptor 寫入 guest offset 0，
  effect 的 `nce_init(0)` 帶一個參數（task 仍然 0 參數）。
- `pluginEffect_test` 新增 descriptor 檢查（px／fb_off／scratch／容量拒絕）。

**文件**
- `commands.md`：`status` 的 `ncm` 區塊改成實際欄位；註明「模組診斷 ≠ 播放模式」、
  只喺 ncm 任務起咗才有；`ncm` 而家排喺內建區塊之後（元件自註冊）。
- `gap-review.md` §6.7：`.nce` 合成進度＋兩個待拍板決定（四條 aprog vs 一條；
  邊個 tick 插件／FB 點交）。

**驗證（idf=v6.1.1 macOS）**
- host tests 28/28；`--tests` build ✔；release build ✔ 799,376 B。
- 未上板：descriptor 寫入／`nce_init` 真機未驗。

---

<a id="7-347"></a>

### 7.347 2026-11-28（`.nce` 值流信箱＋工具交 framebuffer；格式用現有 px×4）

**用家定案**：`.nce` 交一串 0–255，buffer **唔描述格式**；格式由配對層 `write` 決定。
長度就用**現有固定格式**：每 px 4 B（R,G,B,W）→ `px×4`，唔使另外定（唔使 manifest v2）。

**做咗**
- `sw/plugin`：`nc_plugin_frame(p, &fb, &bytes)`（vtable 加 `frame` hook）；
  WAMR backebd 用 descriptor 的 `fb_off`／`fb_bytes`（`wasm_runtime_addr_app_to_native`），
  slot 記住 `fb_bytes`。
- `sw/pixel/nc_px_nce.{h,c}`：**值流信箱**（雙緩衝＋原子換手＋seq；writer ncm task、
  reader effect task）＋ `nc_px_nce_to_vals()`（0–255 → `<<4` → 12-bit，`>>4` 復原無損）。
- 測試：新增 `nce_test`（信箱 init／publish/latest／換手／截短／轉換／deinit）；
  `pluginEffect_test` 加 `frame()` 檢查。host **29/29**。
- `sw/pixel` CMake 加 `nc_px_nce.c`。

**未做（接線）**
1. `nc_px_layout` 為 NCE asset 建 aprog（`nv = px×4`，唔 compile program）；
2. `pixel_effect_task` 見到 NCE aprog 就由信箱取值（`nc_px_nce_to_vals`），唔用 program；
3. ncm task 每 tick 之後 `nc_plugin_frame()` → `nc_px_nce_publish()`。

> 接線之前，引用 `.nce` 的 mode 仍然係「skip_prog（有數冇畫面）」——唔會靜默黑。

**驗證（idf=v6.1.1 macOS）**：host 29/29；`--tests` build ✔。未上板。

---

<a id="7-348"></a>

### 7.348 2026-11-28（更正：`.nce` 是「值流」，不是 4 B/px）

用家指正：**現有 program 效果係「一個正弦值／每 px」，配對層再決定寫去邊個通道**；
`.nce` 一樣 —— 佢交的是一串 **0–255 值**，長度由效果自己（例如 `led_n × 通道數`）決定，
排列方式（`rgb` / `r` / `g` / `b` / `w` / `ww`）由用户層透過配對層決定。

**所以 §7.347 的「每 px 4 B」係錯的**，已改：
- `nc_plugin_src_t.px` 語義＝**輸出值數**（同 program 的 `pixel_hint` 同義）；
- descriptor `fb_bytes = px`（每值 **1 B**），唔再 ×4；
- `NC_PX_NCE_BPP` = 1；信箱大小＝值數；
- 測試期望跟住改（64 值 → 64 B）。

**已知限制（接線前要處理）**：`NC_NCD_MAX_PX`／`NC_MOD_MAX_PIXELS` 仍然 4,096；
9,600 px × rgbw = 38,400 值會被拒 → 要為 EFFECT 提高上限，或者 manifest 另開 `values`。

**驗證**：host 29/29；`--tests` build ✔。未上板。

---

<a id="7-349"></a>

### 7.349 2026-11-28（回覆 JSON 上限改由 frame 容量推導）

**問題**：`NC4_REPLY_JSON_MAX = 2600` 係 2026-11-08 的經驗值（AI 揀）。frame 容量
8,205，即係**明明載得落，卻被個數字卡停**。回覆緩衝亦因此固定 2,615 B／decoder。

**改法（一個真相）**
- `NC4_REPLY_JSON_MAX = NC4_MAX_PAYLOAD - 2`（cmd echo 2 B）；`NC4_REPLY_FRAME_MAX`
  跟住推導，並加 `_Static_assert(NC4_REPLY_FRAME_MAX <= NC4_MAX_FRAME)`。
- 移除 `nc_test_action.c` 自己再 `#define NC4_REPLY_JSON_MAX 2600` 的重複定義
  （呢個就係「同一個數字有兩個真相」）。
- 行為：handler 仍然「滿就停」——砌唔落回合法 `reply_too_big`／`truncated`，
  唔會切半；分別只係「滿」由 2,600 變成真正 frame 容量。

**代價（要知）**
- 每個 decoder 的回覆緩衝 2,615 → 8,211 B；兩個 decoder＝plan 多 **~11 KB**（BULK class，
  有 PSRAM 就 PSRAM）。C3（冇 PSRAM）落 internal。
- status 全 key 而家真的一次過塞滿一條線 → 「分批問」仍然要保留，理由變成頻寬。

**未做（測試重點）**
- host 冇 status 砌 JSON 的 harness（全部喺 main.c）。要把「砌到滿」抽成可測函式，
  再加：剛好滿／差一 byte／細緩衝 三個 case，斷言**合法 JSON＋完整的區塊**。
  呢個係下一步，唔係已經有。

**驗證**：host 29/29；`--tests` build ✔；release build ✔。未上板。

---

<a id="7-350"></a>

### 7.350 2026-11-28（回收回覆緩衝 +11.2 KB；分頁定案同協議 schema 落地）

- `NC4_REPLY_JSON_MAX` 回到 **2,600**（每 decoder 緩衝 8,211 → 2,615 B，
  兩個 decoder 省 **~11.2 KB**）。理由：分頁（`more`＋`timeout_ms`）先係解法，
  緩衝唔需要同 frame 一樣大。
- **協議 schema 已改權威來源**：`mp_Net-Core/slave/schema/status.json` 的
  `0x1102 STATUS_RSP` payload 追加 `more(u8)`＋`timeout_ms(u16)`（尾段，舊主機安全）。
  C 側要跟同一佈局：`[len][json][more][timeout_ms LE]`，**唔可以**塞入 JSON body。
- 未做：C 側 `on_status_get` 先量後砌＋尾段 3 B；`timeout_ms` 暫 0（半雙工未啟用）。
- 驗證：host 29/29；`--tests` build ✔。

---

<a id="7-351"></a>

### 7.351 2026-11-28（STATUS_GET 裝置推頁；ncm 歸位；status_test）

- status 區塊改**固定次序表**，一頁一個 key、逐幀送出（裝置推）。
  尾段 `more=1` 直到最後一幀；主機見到就繼續收（`nc4.py` 已跟）。
- 一頁上限 2,597 B（`NC4_REPLY_JSON_MAX - 3`）；**總內容冇上限**。
- `nc_status_value(key,…)`：自註冊區塊（ncm）回到 key 表最後一頁，頁界穩定。
- 新 host 測試 `status_test`（註冊／重名／NULL／取値／append／keys 過濾）→ **30/30**。
- 已知：`timeout_ms` 暫 0（burst）；頁界測試（拼接 == 一次砌晒）未做。

---

<a id="7-352"></a>

### 7.352 2026-11-28（`.nce` 產出側接線：ncm tick → 值流信箱）

- `nc_mod` 加 tick hook：`nc_mod_set_tick_hook(fn)`，每次 `nc_plugin_step()` 成功後
  用插件把手叫一次（唔識 pixel）。
- `test_ncm_action` 註冊 `ncm_nce_publish()`：`nc_plugin_frame()` →
  `nc_px_nce_init(bytes)`（冪等）→ `nc_px_nce_publish()`。
- CMake：test_ncm_action 加 `pixel` 依賴。

**未接（消費側）**：
1. `nc_px_layout` 為 NCE asset 建 aprog（`nv = nc_px_nce_bytes()`；信箱未 init → 照舊 skip_prog）；
2. `pixel_effect_task` 由信箱取值（`nc_px_nce_to_vals`）而唔係 program_value。
   注意 host 測試（pxLayout_test）冇 link `nc_px_nce.c`，要 weak reference 或者補 shim。

**驗證**：`--tests` build ✔；host 30/30。未上板。

---

<a id="7-353"></a>

### 7.353 2026-11-28（更正模型：`.nct` 冇 px／fps；`.nce` 冇 fps）

用家指正：**fps 唔應該由插件控制**。`.nce` 只係「往緩衝區填，滿了就停」；
控制器（配對層／mode）先決定讀到邊一格停、或者跳到邊一格。`.nct` 亦唔需要 px／fps
（跑幾快由任務自己阻塞決定）。

- 動畫 `docs/00_pm/nct-nce-flow.html` 已按此更正（兩邊都冇 fps；效果冇幀率概念，
  只講「填滿就停」＋「控制器指定停／跳」）。
- **wire format 仍然有 `px`／`fps` 欄位**（manifest v1）：`fps` 而家係「可選、
  唔應該用嚟控制效果」；下一步要收窄（v2 或標 deprecated）。`px` 保留只作
  「緩衝區值數」（effect），task 忽略。

---

<a id="7-354"></a>

### 7.354 2026-11-28（模型再更正：manifest 是「介面」，不是固定參數）

用家指正：模組會**提供可輸入的參數**同**輸出的緩衝**（亦可能有輸入緩衝）；
交手全部經這個介面。例如 `px` 係**輸入參數**：模組用它自己算「需要幾多緩衝、交幾多」，
所以 px／大小**唔應該係 manifest 固定欄位**，而係「介面描述＋執行時計算」。
方向：**輸入唯讀、輸出唯寫**。

- 動畫已更新：manifest 一步改成「介面（輸入參數／輸出緩衝，大小由輸入算出）」；
  open 一步改成「交輸入 → 模組算輸出 → descriptor 的 fb_bytes 由模組回報」。
- **wire format 仍未改**（manifest v1 有 px／fps）：下一步要換成 interface 描述
  （input params ＋ output buffers），並由模組在 open 時回報實際大小。

---

<a id="7-355"></a>

### 7.355 2026-11-28（模組緩衝介面定案：申請→分區→說明→產出）

用家定案：模組開機時向系統申請輸入緩衝、自己分區、說明每區代表什麼；輸出緩衝一樣。
即生產者／消費者模式，向緩衝管理器申請（arena／nc_buf），唔可以自己 malloc。

- 三階段：`declare`（guest 寫 N 個 region）→ `bind`（host 由 arena 切、寫回位置）
  → `init`（guest 拿最終表）。
- 方向固定：in 唯讀、out 唯寫；唔夠記憶體明示拒絕，唔縮。
- `px` 係 **in region 的一個參數**（唔係 manifest 欄位）；`fps` 刪除。
- 設計文件：`docs/03_notes/module-buffer-interface.md`（含要改嘅 5 處）。

---

<a id="7-356"></a>

### 7.356 2026-11-28（`.nce` 消費側接線完成：layout aprog ＋ effect task 取值）

- `nc_px_layout`：`NC_PX_ASSET_NCE` 唔再 compile program；`nv = 信箱值數`
  （透過 `nc_px_layout_set_nce_values()` hook，`nc_px_nce.c` 用 constructor 註冊；
  host 測試冇註冊 → 0 → 照舊 skip）。值數 0 = 明示 skip（唔靜默）。
- `pixel_effect_task`：NCE aprog 由 `nc_px_nce_latest()` + `nc_px_nce_to_vals()`
  取值（未 publish → 全 0 黑，唔會讀亂數）。
- 至此 `.nce` 全鏈：ncm tick 填 → 信箱 → effect task 值流 → 配對 write → 環 → 燈。

**驗證**：`--tests` build ✔；host **30/30**。**未上板**（板跑舊 firmware，
未確認 board／project，所以未 flash）。

---

<a id="7-357"></a>

### 7.357 2026-11-28（STATUS_GET 分頁真機打通：18 key）

**真機（ESP32-S3-Zero，tests 映像 fw=b49a267-dirty）**
- `status`（空 keys）→ **18 個 key、合法 JSON**：sys/storage/cfg(+t,act,fm,dirty,
  state,schema)/log/rt/mem/provides/wifi/net/**ncm**；`ncm={}`（冇模組）。
- 逐個 key 全部 OK；`tasks`／`cmds` 超過一頁（3.1 KB／4.9 KB）→ 回
  `{"err":"block_too_big","key":…}`（明示，唔會靜默漏）。

**修咗三個真機 bug（都係靠逐幀計數捉出嚟）**
1. `tinyusb_cdcacm_write_flush(…,0)` 回 `ESP_ERR_TIMEOUT` 被當成送失敗 → 重送；
2. `reply_send_tail` 用 `strnlen` 校正長度時**跟住尾段膨脹**（每重送 +2 B）；
3. `cdc_send` 忽略 flush 結果 → 回 `ESP_OK`。

**已知限制**
- `tasks`／`cmds` 仍要 item 級分頁（下一刀）；查任務可先用 `0x1005`。
- `.nce` 真機驗證卡在 payload：`tools/poc/mod_poc/mod.wasm` 係 v0 契約
  （`nce_render` 4 個參數、fb 4 B/px），同現行 1 B/值 不一致。

---

<a id="7-358"></a>

### 7.358 2026-11-28（ncm 真機跑起：scan 見到模組，載入卡 NO_MEM）

**真機（Zero，tests 映像 fw=5bdcafa-dirty）**
- `status ncm`：`arena=32768, backend=wamr, frames` 持續增加 → 任務真跑。
- 加臨時診斷（loop 第一 tick 印，因為 post-start 早於 nclog）：
  `scan n=2 bad=0 bytes=338 loaded=0 msg=mini=ESP_ERR_NO_MEM`
  → **掃描正常**（.nce + .nct 都收到），係 **載入** 失敗：WAMR 在這塊板
  （tests 映像 internal heap ~78 KB）不夠 instantiate。
- 修過：`test_ncm_action` 加 `WHOLE_ARCHIVE`（constructor 才會被 link，之前任務根本冇登記）；
  `nc_mod_load_all` 對 kind=effect 唔再因為 tasks.json 冇條目而跳過。

**已知**
- `.nce` 檔案上傳要用 **FAT 相對路徑**（例：`/pixel/effects/x.nce`），
  用 `/data/pixel/...` 會 `err_write_fail`；上傳後要 `confirm`。
- 大 block（tasks／cmds）仍然 `block_too_big`（要 item 級分頁）。

---

<a id="7-359"></a>

### 7.359 2026-11-28（`.nce` 真機載入成功：live=mini, kind=effect）

**真機（Zero、tests 映像）**
```
status ncm → arena 32768, used 81, live "mini", backend wamr, frames 增加
             modules[]: {name mini, fmt wasm, kind effect, px 64, fps 30, ok 1, attached 0}
```

**修好嘅三個載入阻塞（都係真機捉出嚟）**
1. `test_ncm_action` 缺 `WHOLE_ARCHIVE` → constructor 被 linker 丟棄，任務根本冇登記；
2. `nc_mod_load_all` 對 kind=effect 仍然要求 tasks.json 啟用 → 改為效果唔受 affinity 限制；
3. `nc_mod_load_ex` 用 `hdr.mem_bytes > arena` 做閘 → 任何 >32 KB 線性記憶體的模組都
   NO_MEM（真機 `loaded=0 msg=NO_MEM`）；`mem_bytes` 係 WAMR 向 heap 要的，唔關 arena 事。
4. 另外：effect 唔再 `nc_task_attach`（唔係租戶任務，亦避免佔 NC_TASK_MAX）。

**診斷手段（保留）**
- `nc_mod` loop 第一 tick 印 `scan n/bad/bytes/loaded/msg`（post-start 早於 nclog，log 會掉失）；
- `nc_plugin_wamr_last_error()` 回報 WAMR 失敗階段（wasm_load／instantiate／exec_env／export）。

**未做**：效果要喺 mode 引用 `.nce` 才見光（下一個測試）；`tasks`／`cmds` 仍要 item 級分頁。

---

<a id="7-360"></a>

### 7.360 2026-11-28（`.nce` 上板：模組 live、mode 可選，layout 仍 0 jobs）

- 用家自製 `.nce`（wasm 帶 data segment：fb @4192 放 256 顆 RGB 交錯漸變，
  `px=1024`）→ 上傳 `/data/pixel/effects/mini.nce` → `status ncm`：
  `live=mini, px=1024, ok=1, used=860`。
- 新增 `/data/pixel/modes/minitest.json`（mapping=led16、map 一條
  `{group:"led16.g0", effect:"mini", write:"rgb"}`）。
- `0xF06D 0900` → 回 `{"ok":1,"queued":9,"mode":"led16grid16"}`；
  之後 paint 報：`layout 失敗：mode=minitest map=led16 jobs=0 runs=0 skipped=0`
  → **mode 認得、effect 認得（冇「唔存在」計數），但 layout 0 job**。
- 下一刀：查 `nc_px_layout` 對 NCE aprog 的處理（jobs 何時 +1、vs 效果數量／
  group 像素數），以及 `s_nce_values()` 在 plan build 時是否已 >0（信箱 init 時序）。

**已驗證**：`.nce` 掃描→解碼→WAMR→每 tick→status 全通（真機）。

---

<a id="7-361"></a>

### 7.361 2026-11-28（mode 引用 `.nce`：16 條 entry 只出 15 job，且 skipped=0）

- 新 mode `minitest2`（copy led16test、16 條 map，第一條改成
  `{group:"led16.g0", effect:"mini", write:"rgb"}`）上傳成功。
- `0xF06D 21` → 選中 mode；paint 報
  `layout：px=4096 jobs=15 runs=15 aprog=15 skipped=0`。
- 即係 **16 條 entry 只出 15 個 job，而 `skipped` 係 0** —— 有一條 entry 無聲消失，
  計數器完全冇反映（違反「唔可以靜默」）。`aprog=15` 亦表示 mini 冇被算入 distinct。

**下一步（已定位方向）**
1. 在 `nc_px_layout_build` 收尾加「`kept != nent` 時硬性 log（含兩數）」——唔用 ESP_LOG
   （該檔要 host 可編），改成回傳錯誤或經 paint 側比較 `njobs` vs `mode->nentry`；
2. 查 `find_asset("mini")` 為何解析唔到（名字字典 id？`.nce` 掃描只 intern stem，
   而 mode 用 name→id 解析；可能係 dict 未包含，或 asset 表未收 NCE）；
3. 修完再上板驗 `jobs=16`、`0xF06B` 有顏色。

---

<a id="7-362"></a>

### 7.362 2026-11-28（mode 引用 `.nce`：layout jobs=16 通過）

- 新增「mode 解析丟 entry」診斷：`nc_px_layer_set_drop_hook()`（parse 時即刻回報）
  ＋ `nc_px_mode_last_dropped()`；paint 註冊 hook → `ESP_LOGW`。舊版係**靜默**丟。
- 真機 reload 後：
  ```
  px_layer: mode 9（minitest）：1 項
  px_layer: mode 21（minitest2）：16 項
  px_paint: layout：px=4096 jobs=16 runs=16 aprog=16 skipped=0
  ```
  → **NCE entry 已入 plan（aprog 由 15 → 16）**，冇再丟 entry。
- 視覺驗證方法（留給人手）：`0xF06D 15 00` 選 minitest2，group g0 應見
  RGB 漸變（mini 的 data segment：R=255、G=0..255、B=64 交錯）。
  備註：`0xF06B SHOWFRAME` 對 4096 px 會回 `{"err":"big"}`，睇唔到 hex；
  要細 mapping 才可以直接驗顏色。

---

<a id="7-363"></a>

### 7.363 2026-11-28（NCE 入 plan 確認；細 mapping 測試遇 NOT_FOUND）

- `minitest2`（16 entry：15 個 program 效果 + 1 個 `mini`）→
  `layout jobs=16 runs=16 aprog=16`；led16test 本身係 16 個 distinct program 效果
  = 16 aprog → minitest2 有 16 aprog 即係 **mini 已入 distinct/aprog**。
- 另做 `/data/pixel/map/t16.json`（1 組 16 px）＋ `minitest3`（單條 mini）
  → `layout err=ESP_ERR_NOT_FOUND`。加短行 log 才睇到（長行被 nclog 截斷）。
  `NOT_FOUND` = `nent==0`，即係 mode 的 map 條目**冇入到 nentry**（hooks 冇 fire）。
  下一刀：查細 mapping 下 mode 解析為何 0 entry（可能 mapping t16 未入表／
  掃描次序：map 檔先於 modes？）。

---

<a id="7-364"></a>

### 7.364 2026-11-28（`intern_name` 改成零 malloc；t16+mini 仍 NOT_FOUND）

- 真機發現**同一份 mode 解析結果會變**：minitest2 一次 16 項／一次 15 項（mini 被丟）。
  根因係 `intern_name` 用 `nc_px_js_str_dup`（malloc）＋開機 heap 緊張 → BAD_ID → entry 靜默無效。
- 改為 stack buffer（64 B）＋`nc_px_js_str`，**零 malloc**，解析結果與記憶體狀態無關。
  重新 reload 真機：`mode 22（minitest3）：1 項`、`mode 24（minitest5）：1 項` → parse 穩定。
- 但 `mapping=t16`（1 組 16 px）＋`effect=mini` 仍然 `layout err=ESP_ERR_NOT_FOUND`，
  而 `mapping=led16`＋`mini` 可以出 aprog。下一步：
  1) 確認 NOT_FOUND 係嚟自 `find_map("t16")` 定 `layout_build`；
  2) 若係 map 表：查 map 掃描是否只收 `registry` 列出／id 衝突（t16 id=30）。

---

<a id="7-365"></a>

### 7.365 2026-11-28（重大：`.nce` framebuffer 一直被 memset 清走）

**根因**：`engine_open()` 先寫 descriptor 並設 `slot->fb_bytes`，但**之後**才
`memset(slot, 0, sizeof(*slot))`（正式初始化）→ `fb_bytes` 被清成 0 →
`engine_frame()` 永遠回 `ESP_ERR_NOT_SUPPORTED` → ncm 從來冇 publish →
`nc_px_nce_bytes()==0` → layout 對 NCE aprog 回 `skip_prog`（真機 `skips prog=1`）。

**修法**：`fb_bytes` 先存 local，`memset` 之後再寫入 slot。

**真機驗證**
```
plugin.wamr: 開 mini k=2 px=1024 task=0
ncm: pub: err=ESP_OK fb=0x… bytes=1024 px=1024     ← 之前 NOT_SUPPORTED
px_paint: build: mode=minitest5 nentry=1 px=4096    ← 之前 layout err=NOT_FOUND
```

**附帶修好**
- `intern_name` 零 malloc（同一份 mode 時而 16 項時而 15 項）。
- mode 切換回覆加 `"n":<entry 數>`（診斷）。
- layout 失敗短行 log（`layout err=`、`skips a=…g=…`），長行會被 nclog 截斷。
- `nc_plugin_wamr_open_info()` 回報最後一次 open 的 kind/px/mem。

---

<a id="7-366"></a>

### 7.366 2026-11-28（`.nce` 全鏈真機閉環：`status nce` 見到值流）

**真機證據（決定性）**
```
status nce → {"pub":491,"px":1024,
              "v":[255,0,64, 255,1,64, 255,2,64, 255,3,64]}   ← 就係 wasm data segment 的漸變
status（空 keys）→ 19 個 key、合法 JSON（新增 nce）
status ncm → live=mini、frames 增長
```

即係：`.nce` 的 wasm 線性記憶體 → `engine_frame` → 值流信箱 → **`status` 讀得到**，
而 layout 亦已建出 aprog（jobs 成功）。整條鏈喺真機閉環。

- 新增 `nc_px_nce_seq()`／`nc_px_nce_last()` 與 `status` 的 `nce` 區塊（診斷用，長期保留）。
- 清走測試用 modes（minitest／3／4／5）與 t16 mapping，保留 `minitest2`（示範 mode 21）
  同 `mini.nce`（示範效果）；`registry.json` auto_play 已還原。

---

<a id="7-367"></a>

### 7.367 2026-11-28（清走重複的 PXBENCH：0xF062 只剩一份實作）

- 以前 0xF062 有兩份：`test_action`（tests）＋ `main`（`CONFIG_NETCORE_PXBENCH`）；
  重複註冊 → 先到先得，行為取決於連結次序。
- 刪走 `test_action` 內整段（`bench_alloc`＋`on_pxbench`＋表項），0xF062 只由 main 提供；
  main 的守衛改為 `CONFIG_NETCORE_PXBENCH || defined(NC_TEST_ALLOW_0)` ——
  測試映像一定有（`NC_TEST_ALLOW_0` 係 CMake 在 `NC_ENABLE_TESTS=ON` 時必定義），
  量產映像維持 `CONFIG_NETCORE_PXBENCH` 控制（預設關）。
- 真機驗證（tests 映像）：`raw 0xF062 0108000a` → `{"lanes":1,"px":8,…,"pass50":1}`。
- 兩個 release 映像建置綠（Zero-Show、Matrix-LED-Textkit）。

---

<a id="7-368"></a>

### 7.368 2026-11-28（`test_action` 開始支援 `NC_TEST_ALLOW_<id>`；pixel 組已完成）

- 機制本來就有（`CMakeLists.txt` 由 `NC_TEST_IDS` 產生 `NC_TEST_ALLOW_0..7`），
  但 `test_action` 的指令從未用過；之前只有 native 模組受控。
- **pixel 組（ID 3）** 已包好：`on_matrix／on_render／on_sinbench／on_progbench`
  及 4 個表項全部 `#if defined(NC_TEST_ALLOW_3) && NC_TEST_ALLOW_3`。
- 雙向驗證：
  - `NC_TEST_IDS=0`（預設）→ 建置綠、pixel 指令唔收錄；
  - `NC_TEST_IDS=0,3`（獨立 build dir）→ `-- 測試 ID：0;3`、建置綠（證明 enabled 時可編）。
- 其餘組（1=measure、2=network、4=ncm）未包；network handlers 唔連續
  （2744–3410 中間夾住其他測試、`on_tcp_send` 喺 4540），要逐段包／先確認邊界。

---

<a id="7-369"></a>

### 7.369 2026-11-28（`test_action` 分組完成：ID 1 measure、ID 2 network）

- 58 個 `on_*` handler 全部加 `__attribute__((unused))`：容許只閘表項（指令收起）
  而唔會觸發 `-Wunused-function`（-Werror 綠）。
- 表項閘：
  - **ID 1 measure（17 條）**：DEV/HUB/TX_BENCH、BUS_STATS、MEM/TILE/STAGE_BENCH、
    HUB_STRESS/DUPLEX×4/SINGLE/MESH、STRESS、MUTEX_BENCH、BUF_BENCH、PARSER_SELFTEST；
  - **ID 2 network（11 條）**：NET_TUNE、NETBENCH(+RESULT)、TCP_SEND、ESPNOW×3、WIFI×4；
- 雙向驗證：
  - `NC_TEST_IDS=0`（預設）→ 建置綠、28 條指令唔收錄；
  - `NC_TEST_IDS=0,1,2,3` → `測試 ID：0;1;2;3`、建置綠。
- 加上上一輪 pixel（ID 3）整段包（function＋表項），`test_action` 的選配機制已齊；
  ID 4（ncm）喺 `test_action` 冇對應指令（ncm 測試喺 `test_ncm_action`，本身只喺 tests 編）。

---

<a id="7-370"></a>

### 7.370 2026-11-28（超頁 block 有可行指示；status 20 key 收尾）

- `block_too_big` 頁加 `hint`：`tasks → "0x1005"`、`cmds → 用專用指令／分批`。
  之前只講「太大」，主機唔知下一步；現在指示明確。
- 真機（tests 映像）：`status tasks` → `{"err":"block_too_big","key":"tasks","hint":"0x1005"}`；
  `status`（空 keys）→ **20 個 key、合法 JSON**：
  sys/storage/cfg(+6 子鍵)/log/rt/mem/provides/wifi/net/**nce**/**ncm** ＋
  tasks 的 err/key/hint（其餘 19 個正常）。
- `status nce` → `{"pub":497,"px":1024,"v":[255,0,64,255,1,64,…]}`（`.nce` 值流真機證據）。

**交付狀態**：paging、`.nce` 全鏈、測試分組、重複測試清理、hint 全部完成；
剩 `tasks`／`cmds` 的 item 級分頁（現有專用指令可用）＋ 肉眼驗證。

---

<a id="7-371"></a>

### 7.371 2026-11-28（驗收工具：逐項剔的網頁＋自動預填）

- `docs/00_pm/verify.html`：單檔網頁（無依賴），把今次交付拆成 A–G 七組共 23 項，
  每項有「做法／可複製指令／預期／備註」；✓ 通過、✕ 失敗、再按取消；
  進度存 localStorage、可分區看完成度、可匯出 JSON／Markdown、可匯入續做、可列印。
- `tools/verify_checks.py`：唯讀自動檢查（status／raw 查詢＋host 測試），
  輸出 `docs/00_pm/verify-results.json`（verify.html 可直接匯入）。
- 真機跑一次：**12 項自動檢查全過**（連線／分頁 13 幀收齊／hint／ncm／nce 值流／publish 增長／
  SHOWFRAME big／host 30-30）。肉眼（mode 燈色）同建置項目仍留給人手剔。

---

<a id="7-372"></a>

### 7.372 2026-11-28（命令類項目全部自動化：19/19 過，只剩 2 項給人）

`tools/verify_checks.py` 擴充到 21 項：連線 3、分頁 4、.nce 3、mode 3、清理/建置 8。
自動跑（真機＋本機）結果：**通過 19、失敗 0、待人手 2**：
- 新加：`mode-select`（0xF06D 21 回 queued=21）、`mode-layout`（reload 後抓
  `layout：px=4096 jobs=15 aprog=15 skipped=0`）、`build-release`、`build-tests`、
  `tests-ids`（讀 CMakeCache 證明 NC_TEST_IDS=0,1,2,3）、`close-registry`（讀回 JSON）、
  `close-docs`。
- 只剩 **mode-leds（肉眼睇燈）**、**close-export（你按匯出）**。
- `verify.html` 更新：兩項標「👁 要你睇」、加「只看要你睇的」過濾、其餘標「自動檢查」。

---

<a id="7-373"></a>

### 7.373 2026-11-29（驗收工具修正＋本機 16 lane × 600 px 邊界實測）

**背景**：pull 落嚟的 81 個 commit（11/27 15:44–11/28 22:54）帶了 `verify.html`／
`verify_checks.py`。本機環境同交付機唔同（SuperMini、6×20＋GPIO48 單燈），
所以先修工具、再用本機板重跑。

**工具修正**（[`tools/verify_checks.py`](../../tools/verify_checks.py)、
[`verify.html`](verify.html)）
1. `tests-pxbench` 根本冇入腳本（頁面永遠空白）→ 補上；而且同 `perf-16lane`
   合併成**一次** 0xF062（一個 boot 只跑一次 16×600，見「已知問題」3）。
2. 兩個 manual 項（`mode-leds`／`close-export`）原本寫在 `json.dump` **之後**＝死碼，
   JSON 永遠冇 → 移到寫檔之前。
3. `mode-layout` 以前 `jobs>0` 就過（15 vs 16 靜默掉 entry 都當通過）→ 改為
   **jobs == 切 mode 回覆的 `n`** 且 `skipped == 0`；cache 命中（冇 rebuild log）時
   用「組合由快取讀取：…（N 條目、R 段）」做同等證據。
4. 進度條方向反轉（完成越多、條越短）＋「總進度」數字反轉 → 修正；匯入 JSON 後
   補 `refreshCmds()`（之前指令仍用舊 port）；預設 port 唔再寫死另一部機。
5. 板／project／mode／perf 全部參數化（`--board --project --mode --perf-lanes/px/frames`），
   build 兩項跟 args 走（之前寫死 Zero-Show）；加 `--no-build`。
6. `N/A` 語義：冇 .nce／冇 ncm／冇 tests 映像唔再當失敗；status 讀取加重試。
7. 逐項即時輸出（之前跑完才印；板卡死時唔知停在哪一項）。

**新 project（測試用）**：[`ESP32-S3-SuperMini-16lane`](../../ports/project/S3/ESP32-S3-SuperMini-16lane)
- 同一塊 SuperMini，把 I80 填滿 16 條 lane：`D0..D5 = GPIO1..6`（真 6 條 × 20 顆）、
  `D6 = GPIO48`（板載單顆 RGB）、`D7..D15 = GPIO7..15`（dummy）。
- `I80_DIRECT=y`、`BUS_WIDTH=16`、`LANES=16`、`LEDS=600` → 真 pipeline 一次過
  16 lane × 600 px（DMA 線路 17.28 ms）。
- 物理限制：真燈只有 6×20＋1；每條 lane 600 px 只有頭 20 顆（第 7 條只有 1 顆）
  睇得到，其餘係「送出但冇燈」——用嚟摸 16×600 邊界。

**真機**（ESP32-S3-SuperMini、CID 52E4、fw `b888ad1-dirty`、tests 映像 909.1 KB）
```
i80_out : I80 adapter 就緒：16-bit、16 lane × 600 顆、一幀 86800 B、3 槽
px_paint: layout：px=600 jobs=3 runs=1800 aprog=3 skipped=0（mode 1 rgb_breath，n=3）
0xF06B  → {"err":"big","px":600}
0xF062 16×600（10 幀）：us_packed 18,790–18,827 µs（53.1–53.2 fps）、
                        us_pack 7,068、us_merge 8,579–8,614、sram=0（10/11 塊落 PSRAM）
0xF081（44,499 幀）：target 20,000 µs、avg 19,999、sd 453、min 9,859、max 26,596、
                     overrun 6、late 0
```
- **判讀**：CPU 編碼 18.8 ms > DMA 17.3 ms → CPU 係瓶頸；16×600 只剩 ~1.2 ms
  到 20 ms，實測 50 fps 可持續（44k 幀 6 次 overrun）。
- 記憶體：內部剩 148 KB、PSRAM 剩 1.75 MB；一幀 86.8 KB × 3 槽。

**驗收結果**（[`verify-results-supermini-16lane.json`](verify-results-supermini-16lane.json)）：
23 項＝**通過 17、失敗 0、N/A 4**（本機冇 .nce／ncm 模組）、**待人 2**
（`mode-leds` 睇燈、`close-export` 匯出）。

**已知問題（今次新發現）**
1. `0xF062` 的回覆用咗 `NC4_CMD_HUB_RSP`（0xF004）——`main.c` 的 copy-paste 遺留，
   client 等 0xF063 會永遠 timeout（0xF063 已被 SINBENCH 用）。工具暫收兩個 ID；
   正解係加專用 RSP ID＋更新 `commands.md`。
2. 換 project 後 `/config/tasks.json` 仍然係舊 project 的（`pixel_paint_task`／
   `pixel_effect_task` 寫 `[0,0]`＝唔跑）→ paint／effect 唔啟動，mode 全部
   `mode_not_found`。seed 只在檔案缺失時寫入（鐵律 6 的例子）；上傳 16IO 版
   `tasks.json` 後正常。
3. 一次（不可復現）：驗收腳本連續跑兩次 0xF062（細 bench＋16×600）之後板卡死
   （USB 仍在、冇 log），要 `esptool --chip esp32s3 ... chip_id --after hard_reset`
   救回。之後單跑多次都正常；腳本已改成一次。

**未完成**：`.nce`／ncm 項目（本機冇模組）；16 lane 的視覺確認（用戶肉眼）。

---

<a id="7-374"></a>

### 7.374 2026-11-29（WebMaster 測試台：一鍵送出 → 觀察 → 交接報告）

- **問題**：`verify.html` 係靜態 checklist —— 指令要自己貼去終端、回覆要自己抄，
  交接靠口述，agent 收到嘅係散裝文字。
- **新增**：WebMaster 左欄「測試」頁（`static/js/97-test.js`）＋三個 API
  （`/api/test/plans`、`/api/test/plan`、`/api/test/report`）；送指令重用既有
  `POST /api/cmd`，即時 log 重用 `/ws/log`。
- **計劃檔**：`web_tools/testplans/<name>.json`（每步：`send`／`check.regex`／
  `watch`／`manual`）。首批 `supermini-16lane.json`：9 步＝狀態 3、燈（含 2 步純觀察）
  3、邊界（0xF062 16×600、0xF081）2、收尾 1。
- **交接報告**：`artifacts/qa/testlab/<plan>-<ts>.json|md`（device、逐步 verdict／
  note／回覆摘要；md 尾段「要跟進」列 bad／unsure）。
- **真機驗證**：頁面送出 `0x1101 sys` → 14 ms 回覆 196 B；9/9 剔完 →
  `supermini-16lane-20261129-010216.md`（正常 9、異常 0）。WebMaster pytest：
  **293 passed**（3 個既有環境 fail：python 執行檔名、pycparser 解析）。
- **設計／P2 路線**：[`web-test-console-plan.md`](web-test-console-plan.md)
  （下一步：由 verify.html 生成計劃、報告歷史對比、異常自動寫 status、截圖附件）。

---

<a id="7-375"></a>

### 7.375 2026-11-29（心跳 log 降噪：firmware DEBUG ＋ WebMaster 過濾）

- `app_main` 每秒 `ESP_LOGI("t=… dt=… heap=…")` 會沖走有用嘅 log（WebMaster 終端最明顯）。
  → 改 `ESP_LOGD`（`CONFIG_LOG_MAXIMUM_LEVEL=3`＝INFO，**編譯唔入、零成本**）；
  要睇就將 log level 調到 DEBUG 再 build。存活證據用 `status sys` 的 `up_s`／task `loops`。
- 舊 firmware／其他來源：WebMaster 終端加「隱藏心跳」toggle（預設開、記 localStorage），
  逐行標 `hb` class 由 CSS 收埋；「下載」原檔照樣包含全部行。
- 真機：rebuild＋OTA（908.9 KB、−192 B）→ 5 s 抓 serial **0 行心跳**、`status sys` 正常；
  WebMaster 重連後終端 17 行、0 行心跳。

---

<a id="7-376"></a>

### 7.376 2026-11-29（心跳改做系統狀態；修正 `Reader.poll` 卡幀）

- **心跳不再靠編譯開關**：`app_main` 每秒心跳改為跟系統狀態 `log_debug_mode`
  （`NC_KEY_SYS_LOG_DEBUG`／`system.json:log_debug_mode`，**預設 0＝關**）：
  - `0x1103 STATUS_SET {"System":{"log_debug_mode":1}}`＋persist → **即時開**（全部等級、
    8 KB 環），再設 0 即時關；記住下次開機（NVS）。
  - 真機實測：預設 4 s 抓 serial **0 行心跳**；設 1 後 3 s **3 行**（1/s）；設 0 後
    **0 行**。回覆 `{"ok":1,"message":"log_debug_mode=1；即時生效，並記住下次開機"}`。
  - 平常的存活證據用 `status sys` 的 `up_s`／task `loops`。
- **`tools/nc4_demux.py` `Reader.poll()` 卡幀修正**：舊版只在「讀到新 bytes」之後才
  `_parse()`；一次 read 帶兩幀返嚟時第二幀留在 buffer，若裝置之後唔再出聲（最後一頁
  `more=0`）就永遠派唔出 → `wait_for()` 逾時。真機 `status`（20 key、13 頁）
  **5 次中 4 次失敗**；修好後 **5/5 成功**。同樣影響 `verify_checks` 的 `paging-all`。
- 驗收：`verify_checks.py`（本機板）paging-all/paging-more/mode/bench/fps 全過；
  `status` 連續 5 次 6714 B、20 key。

---

<a id="7-377"></a>

### 7.377 2026-11-29（可數的靜態診斷圖案：解決「睇唔出係咪正確」）

**問題**：視覺步驟原本只寫「見 RGB 漸變」，加上 `registry` 的 `auto_play` 每 500 幀
跳模式 —— 用戶睇到有燈，但唔知自己睇緊邊個模式、亦無從判斷正確性。

**解法**：新增一批**靜態、可數**的 diag 資產（16lane 測試 project 的 `/data/pixel`）：
- 效果：`diag_hi`／`diag_mid`／`diag_lo`（`keep` 段 → 4095／2048／0 常數）。
- mapping `diag`：用 Python slice 切段 — `all=":"`、`a="0:10"`、`b="10:20"`、
  `even="::2"`、`odd="1::2"`、`q0..q3="0:5/5:10/10:15/15:20"`。
- 模式：`diag_all`（全白）、`diag10`（頭 10 紅＋後 10 綠）、`diag_alt`（隔顆）、
  `diag_bands`（5 紅 5 綠 5 藍 5 白）。
- `registry.auto_play=false`：選邊個模式就停喺邊個（唔再每 500 幀跳）。

**真機驗證**（0xF06D 0A00/0B00/0C00/0D00）：
```
mode 10 -> {"ok":1,"queued":10,"n":6}   layout px=600 jobs=6  runs=60  skipped=0
mode 11 -> {"ok":1,"queued":11,"n":6}   layout px=600 jobs=6  runs=1800 skipped=0
mode 12 -> {"ok":1,"queued":12,"n":3}   layout px=600 jobs=3  runs=1800 skipped=0
mode 13 -> {"ok":1,"queued":13,"n":12}  layout px=600 jobs=12 runs=60  skipped=0
```
**測試計劃**改成 10 步：3 命令＋4 靜態視覺（全白／10+10／隔顆／四段）＋2 邊界＋收尾；
5 步標「agent 已驗」，剩 4 視覺＋收尾給用戶。頁面亦加咗計劃 intro（先送出 → 再睇燈 → 剔結果）。

---

<a id="7-378"></a>

### 7.378 2026-11-29（WebMaster：兩個 log 噪音源）

1. **索引輪詢風暴**：`rescan()` 以前 20 次 × 500 ms 問 `/api/manifest`
   （每次 = 1×FILE_QUERY + 2 幀），內容冇變就白等 10 s；而且開機讀唔到 manifest
   會自動觸發 rescan。→ 改成**最多 4 次 × 1 s**、見到變化即停；`init()` 只短重試
   2 次（800 ms），**唔再自動 rescan**（要按『重建索引』）。
2. **每幀一行**：終端以前把每個 NC4 幀印成 `«frame 0x2002 558 B»`。→ 預設收埋，
   加「顯示 frame」toggle（記 localStorage）；要除錯再勾。

驗證：頁面正常（測試台 5/10）、`#terminal` 載入即有 `hide-frame`＋`hide-hb`。

---

<a id="7-379"></a>

### 7.379 2026-11-29（FILE_SCAN 爆棧：`/pixel` 終於入 manifest）

**症狀**：WebMaster 檔案樹見唔到 `/pixel`；按「重建索引」之後裝置重啟，manifest
仍然只有 `/config` 5 個檔。

**根因**：`0x200B FILE_SCAN` 喺 decode0 handler 內**遞歸掃目錄＋逐檔 PSA SHA-256**，
而 decode0 棧只剩 ~256 B 餘裕 → stack overflow（真機：`A stack overflow in task
decode0 has been detected`、Backtrace `|<-CORRUPTED`、rst=4、重啟）。
所以 `manifest_save()` 永遠冇跑到，manifest 停在舊版。

**修法**：scan 丟去獨立 task（8 KB 棧、prio 3、`s_scan_running` 防重入）；
handler 只負責開 task，decoder 期間照常收指令。

**真機驗證**：
```
FILE_SCAN → FILE_SCAN 完成：27 個檔，manifest 已寫入
up_s 12→17、rst=3（冇重啟）
/manifest.json：27 個檔、其中 11 個 /pixel 條目
IDE 樹：pixel/effects.json、pixel/modes/diag10.json… 都見到
```

---

<a id="7-380"></a>

### 7.380 2026-11-29（修正 7.379：重建返去 decoder 自己做，改為加大 decode 棧）

- **用家定案**：重 build 索引要由解碼任務自己完成，唔可以另開 task（7.379 的做法撤回）。
- 真正限制：`decode0` 任務棧本來 **3,072 B**（註解寫「全 handler 實測 2,260 B」），
  但 `FILE_SCAN` 要遞歸掃目錄＋逐檔 PSA SHA-256，峰值 ~3.1 KB → 爆棧。
- **修法**：decode0／decode1 棧 **3,072 → 5,120 B**；`FILE_SCAN` 返去 handler 內。
- 真機（同一塊板、`0x200B` target=0）：
  ```
  FILE_SCAN 完成：27 個檔，manifest 已寫入
  up_s 10→16、rst=3（冇重啟）
  decode0 hwm = 2,036 B（峰值 ~3,084 B，剩 ~2 KB 餘裕）
  manifest：27 個檔、11 個 /pixel 條目
  ```
- **邊際只有 ~12 B**：舊棧 3,072 B、掃描峰值 ~3,084 B —— 只差 12 B 就爆。所以同一份 source 喺另一部機／另一個編譯器／另一個 IDF build 可能勉強過關；呢個就係「其他機器測試冇問題」的原因。去到 5,120 B 之後有 ~2 KB 餘裕，唔再靠運氣。
- **冇任何快取**：WebMaster 的 `/api/manifest` 每次都即時由裝置讀 `/manifest.json`
  （`files.fetch_manifest()` 直接 FILE_READ，冇 cache）；瀏覽器只喺記憶體持住份清單，
  直到 reload／按「重建索引」。之前一直係舊清單，係因為每次 scan 都爆棧重啟、寫唔入。
- UI 分工不變：連線／入檔案頁 → **下載 manifest**；要重建 → 另按「重建索引」（已唔會自動掃）。

---

<a id="7-381"></a>

### 7.381 2026-11-29（FILE_SCAN 改增量：PSRAM 狀態＋每 tick 一個檔＋streaming manifest）

- 舊做法一次過掃（2.1 s block decode、棧峰值 3,084 B、cJSON 樹）→ 換成
  **decode loop tick**：`FILE_SCAN` 只開始，狀態（7×DIR*＋路徑）放 **PSRAM**，
  每輪最多處理一個檔，邊行邊寫 `manifest.json.tmp`，完成先 rename（atomic）。
- 無新 task（用家要求）；`s_scan_mtx`＋`lock_try()` 保證唔 block decode。
- 真機：27 檔、**44 tick、busy 1.9 s、max tick 145 ms**、wall 2.76 s；
  decode0 hwm 2,468（峰值 ~2.65 KB）；manifest 同舊版 27/27 hash 一樣；
  掃描期間 status 照答。
- 成本分析：每檔 ~43 ms 係 VFS open/read + PSA setup 固定開銷，唔係資料量。
- 下一步（未做）：hash 重用（manifest 加 mtime）、位元組級分片、平價 hash。
  詳見 [file-scan.md](../03_notes/file-scan.md)。

---

<a id="7-382"></a>

### 7.382 2026-11-29（插件系統統一 ABI v2：第一步——契約＋region 佈局＋host 測試）

- 用家定案：`.nct`／`.nce` 要係**同一個插件系統**，唔可以一邊有參數另一邊冇。
- 現況差異（export／init 參數／descriptor／import／節奏／預算／manifest）整理成表。
- 新增 **ABI v2**（additive，v0/v1 保留）：一個 descriptor（24 B）＋ region 表
  （8 × 16 B，`{dir, align, name_id, bytes, offset, flags}`）；
  export 統一 `nc_declare`／`nc_bind`／`nc_init`／`nc_tick(seq,time_us)`／`nc_param`；
  兩個 kind 同一組 import；`px` 改為 in region、`fps` 刪除、排程搬去 host 政策。
- `nc_plugin_v2_layout()` 純函式：region → table＋descriptor，16/32/64 對齊、
  放唔落明示 false；`tools/hosttest/pluginUnified_test` 8 個 case 全過，
  run_all **31 支全綠**。
- 設計＋測試計劃（T1–T10，逐項對比 module-buffer-interface §5 五個要改嘅位）：
  [plugin-unified.md](../03_notes/plugin-unified.md)。
- 未做：WAMR backend declare→bind→init、manifest v2、`nc_px_nce` 用 region、
  modules 重 build、裝置 T6–T10。

---

<a id="7-383"></a>

### 7.383 2026-11-29（插件統一：三階段 open 入通用工具 ＋ WAMR hooks）

- `nc_plugin`：新增 `nc_plugin_open_v2()`／`nc_plugin_tick_v2()` ——
  declare（清表→guest 寫→回 N）→ 驗證／排版（`nc_plugin_v2_layout`）→ 寫 descriptor＋表
  → bind（guest 讀 offset，回 0）→ init（回 0）；任何一步失敗都 `close`。
  backend 冇 `linear`／`call` → `ESP_ERR_NOT_SUPPORTED`（舊引擎唔會靜默跑錯）。
- backend 表加兩個 v2 hook：`linear(p,&bytes)`、`call(p,fn,argc,argv,&ret)`；
  WAMR 版用 `wasm_runtime_get_default_memory()`（pages×bpp）同 lookup＋`call0_or_2`。
- 測試：`pluginUnified_test` 13 case（T1–T3 佈局、T5 三階段次序／tick 參數／
  declare>8／bind 非 0／region 放唔落／冇 v2 backend）；run_all **31 支全綠**；
  firmware（16lane tests）建置綠。
- 未做：manifest v2（T4/T9）、`nc_px_nce` 改 region（T7）、modules 改 v2（T6/T8）、
  裝置 T6–T10。

---

<a id="7-384"></a>

### 7.384 2026-11-29（插件統一：manifest v2 —— 只有身份＋mem_bytes）

- `nc_ncd`：加 **manifest v2**（24 B header）：magic／ver=2／kind／**abi（必須 2）**／
  flags／mem_bytes／meta_off／meta_size。解析規則：system 拒（ERR_KIND）、
  abi≠2 明示拒（**ERR_ABI**）、mem > 128 KB 拒、meta 出界拒、截斷回 MAGIC。
  解到的排程欄位交返 host：`core=-1、layer=0、prio=0、fps=0、px=0`。
- v1 繼續解得（`ver=1`），遷移期兩邊並存；v3 → ERR_VERSION。
- 測試：`ncd_test` 加 9 個 v2 case（effect／task 同 parser、system 拒、abi 拒、
  mem 超限、meta 出界、截斷、v3、v1 仍解）；run_all **31 支全綠**；
  16lane tests 建置綠。
- 未做：payload 載入層驗 ABI（T9 後半）、`nc_px_nce` region（T7）、
  modules 改 v2（T6/T8）、裝置 T6–T10。

---

<a id="7-385"></a>

### 7.385 2026-11-29（插件統一：loader 認 manifest v2 → 三階段 open ＋ v2 tick）

- `nc_mod`：`nc_mod_decl_t` 加 `ver`；manifest 區塊接受 24 B（v2），v2 唔再比對
  px／fps（px 係 in region）；解到 v2 時排程用 host 預設（core -1／layer 3／prio 3／
  stack 4096／budget 16 ms），cmds 交 meta。
- 載入：`decl.ver == 2` → `nc_plugin_open_v2()`（declare→bind→init），否則舊
  `nc_plugin_open()`；tick：v2 → `nc_plugin_tick_v2(seq, time_us)`，v1 → 舊 step。
- 測試：`mod_test` 加 v2 容器（24 B manifest）→ 載入成、declare/bind/init 都叫過、
  `nc_tick` 被叫；manifest abi=1 → `ERR_INVALID_ARG` 明示拒絕。run_all **31 支全綠**；
  16lane tests 建置綠。
- 未做：`nc_px_nce` 用 region（T7）、modules 改 v2（T6/T8）、裝置 T6–T10。

---

<a id="7-386"></a>

### 7.386 2026-11-29（插件統一：效果輸出由 OUT region 拿，唔再固定 FB_OFF）

- `nc_plugin`：加 `nc_plugin_region_ptr(p, n, &ptr, &bytes)` —— 由 guest region 表
  （+32）搵第 n 個 OUT region，驗 offset/bytes 喺線性記憶體內。
- `nc_plugin_frame()` 對 v2 handle 自動走第一個 OUT region（同 v1 固定 fb 同一個用途），
  `ncm_nce_publish()` 一行都唔使改。
- 測試：`pluginUnified_test` case 9 加 T7 —— `frame` 回 `guest+224`、`bytes=256`，
  第二個 OUT region 唔存在 → `NOT_SUPPORTED`。run_all **31 支全綠**；16lane tests 建置綠。
- 未做：modules 改 v2（T6/T8）、裝置 T6–T10。

---

<a id="7-387"></a>

### 7.387 2026-11-29（插件統一：模組工具鏈支援 v2 ＋ 第一個 v2 示範模組）

- `tools/ncm.py`：`pack --abi 2`（24 B manifest：magic／ver=2／kind／**abi=2**／
  mem／meta）；`dump` 認 v2（唔再讀 v1 的 core/layer/prio）；`--cmd` 同 abi=2 互斥。
- `tools/ncm_build.py`：`build.json` 加 `"abi": 2` → 傳 `--abi 2`、.c 的 export 改
  `nc_declare/nc_bind/nc_init/nc_tick/nc_param`；abi=2 唔准 `cmds`。
- 新示範模組 `modules/lab/plugin_v2_lab/`：wat 實作 declare（1 個 OUT region 4 B）→
  bind（讀 host 填的 offset）→ init → nc_tick（寫 seq/time/0xAA/count）。
  產物 `modules/out/plugin_v2_lab.nce` **284 B**、manifest v2、export 齊。
- 回歸：`python3 tools/ncm_build.py`（3 個 v1 模組）照 build；run_all **31 支全綠**。
- 未做：裝置 T6–T10（上傳 `plugin_v2_lab.nce`、mode 引用、`status nce` 睇值流）。

---

<a id="7-388"></a>

### 7.388 2026-11-29（插件統一：真機完成 v2 全鏈 —— declare→bind→init→tick→OUT region）

- 第一次上板失敗：`plugin_v2_lab：缺 export nce_render` —— WAMR 的 `engine_open`
  仍然要求舊 export。修法：`nc_plugin_src_t` 加 `abi`（loader 由 `decl.ver` 填 1／2），
  WAMR 對 `abi>=2` 唔再搵／要求 `task_tick`／`nce_render`，亦唔叫舊 init
  （v2 的 init 由通用工具叫 `nc_init`）；log 改印 `tick=nc_tick`。
- 真機（`plugin_v2_lab.nce`，284 B）：
  ```
  ncm: 載入 plugin_v2_lab（wasm 212 B, mem 65536 B, px 0, kind=effect, 可執行=1）
  ncm: live → plugin_v2_lab
  ncm: pub: err=ESP_OK ready=1 … bytes=4 px=0
  status ncm：ok=1 bad=0 kind=effect budget_us=16000
  status nce：{"pub":20,"px":4,"v":[19,157,170,19]}   ← seq／time／0xAA／count
  ```
- ABI 唔符（v2 manifest ＋ 舊 payload `task_tick`）：
  `bad_v2：nc_declare 失敗` → `插件開唔成（ESP_ERR_NOT_FOUND）→ 標記 bad`（明示，唔跑）。
- host：run_all **31 支全綠**；16lane tests 建置綠。
- 未做：T8（task kind 用同一份 wat 上板）、T10（超支降級對 v2 的驗證）。

---

<a id="7-389"></a>

### 7.389 2026-11-29（插件統一：真機 v2 task 也走同一條路）

- 同一份 `plugin_v2_lab.wat` 只改 `build.json` 的 `"kind": "task"` → `plugin_v2_task_lab.nct`（284 B）。
- 真機：上傳 `/tasks/plugin_v2_task_lab.nct` → 掃描 1 個可用、`kind=task`、`可執行=1`、
  `tm: register/start`；移除效果模組之後它成為 live：
  ```
  ncm live: plugin_v2_task_lab（kind=task, ok=1）
  status nce: {"pub":8,"px":4,"v":[7,189,170,7]}   ← seq／time／0xAA／count
  ```
  （同 effect 一模一樣的 declare→bind→init→nc_tick→OUT region；只差 kind 標籤。）
- 觀察（下一步優化）：task 模組 attach 時 `loops=0`，它靠 ncm 的 live 選擇被 tick；
  如果想「task 自己按 fps 跑、同 live 無關」，要在 attach_module 加 loop（政策問題）。
- 測試完已刪除 `/pixel/effects/plugin_v2_lab.nce`、`/tasks/plugin_v2_task_lab.nct`，
  板回到乾淨狀態（up_s 6、rst 3）。
- host：run_all **31 支全綠**。
- 未做：T10（v2 超支 3 次 → bad 的真機驗證）。

---

<a id="7-390"></a>

### 7.390 2026-11-29（插件統一：v2 預算量測同 v1 同一套 —— 3 次超支即 bad）

- `mod_test` 的假 backend 對 `nc_tick` 加「慢 tick」開關（17 ms > 16 ms 預算）；
  載入 v2 容器後連續 3 次 tick：
  ```
  W ncm: v2good 超支 25564 µs（strike 1/3）
  W ncm: v2good 超支 23635 µs（strike 2/3）
  E ncm: v2good 連續 3 次超支 → 停用
  ```
  第 1、2 次只記 strike、仍然 live；第 3 次停用＋`bad:1`。**v2 同 v1 走同一段
  量測／降級代碼**（`nc_mod_tick` 的 dt），冇分叉。
- run_all **31 支全綠**；plugin-unified T10 → ✅（host；裝置同一代碼路徑）。
- 未做：核心零件優化 —— task 模組 runner 政策（attach loops=0）、status 顯示 manifest
  `ver`、收掉 v1 遺留分支。

---

<a id="7-391"></a>

### 7.391 2026-11-29（插件統一：status 見到 manifest ver；模組 README 改 v2）

- `status ncm` 每個模組多一個 `"ver"`（1 = 舊、2 = 統一），主機／工具一眼看出契約版本。
  mod_test：v1 → `"ver":1`、v2 → `"ver":2`，兩個都 PASS。
- `modules/README.md` 的「對外 ABI」整段改寫：兩個 kind 同一組 export
  （`nc_declare`／`nc_bind`／`nc_init`／`nc_tick`／`nc_param`）、同一個 descriptor／
  region 表、同一組 import；`px` 係 in region、`fps` 唔喺契約；`build.json` 寫
  `"abi": 2`；舊 v0/v1 兼容期保留。
- run_all **31 支全綠**；16lane tests 建置綠。
- 刻意未做（記錄在案）：task 模組的 runner 政策（attach 時 loops=0，靠 ncm live
  選擇 tick）；v1 分支移除（等兼容期結束再收）。

---

<a id="7-392"></a>

### 7.392 2026-11-29（ncm loader 由 `components/host/` 搬入 `components/sys/`）

- 位置：`firmware/components/host/ncm/` → **`firmware/components/sys/ncm/`**
  （loader 係系統層：掃描／arena／live／預算／attach；「怎麼跑」仍在 `sw/plugin/`）。
  `components/host/` 整個層已移除。
- 跟住改：`firmware/CMakeLists.txt`（EXTRA_COMPONENT_DIRS）、三個 hosttest 的
  `run.sh` include／source 路徑、`sw/plugin` 與 `test_ncm_action` 的註解、
  現行文件路徑（status／handoff 的歷史記錄保持原樣）。
- 驗證：16lane tests 建置綠；`run_all.sh` **31 支全綠**。
- 文件加「**兩種格式**」提醒（`modules/README.md`）：wasm＝通用（S3 實測 ~15× 慢過 C）、
  aot＝更快更專用（預期 2–4×、綁架構、target 要對）；真機目前只驗過 wasm。

---

<a id="7-393"></a>

### 7.393 2026-11-29（架構身體檢查：獨立 CPU／只經緩衝 —— 5 項發現）

- 依分層表＋include／REQUIRES＋資料平面引用掃一次；報告：
  [architecture-audit-2026-11-29.md](../03_notes/architecture-audit-2026-11-29.md)。
- **P0-1** `sys/ncm` → `sw/plugin`：搬入 sys 之後系統層直接 call 共用工具（箭頭反轉）；
  建議把 `nc_ncd`／`nc_meta` 下沉 sys＋引擎 ops 依賴反轉，或正式列例外。
- **P0-2** task 模組唔係獨立任務：`attach_module()` `loops=0`，實際由 ncm live 選擇
  每 tick 拖住跑；建議 attach 一條 fps loop，live 只留俾 effect 消費。
- P2：`sw/plugin`→driver/soc 跳層、`bus_net`→`nc4` 反向、OUT region 單一緩衝（值流
  已有雙緩衝，暫安全）；P3：`nc_mod.c` 無條件 include `mod_host.h`、v1/v2 契約並存。
- **測試／示範內容**：`effects/pixel_effects/` 的 `breath`／`zone1`／`wave`／`solid`／
  `ramp` 5 支 C 效果**永遠編入**，但 `ports/*/data` 冇任何引用（資料面全部 JSON 效果）
  → 建議搬去 `modules/effects/`（`.nce`）或刪；`breath` 係用戶點名的例子。
  `test_*`／bench 已由 `NC_ENABLE_TESTS`／`NC_PROJECT` gate。
- 下一步（按報告 §5）：B1（task runner）→ A1（ncm 依賴）→ pixel_effects 搬 modules。

---

<a id="7-394"></a>

### 7.394 2026-11-29（架構檢查第一步：breath／zone1 移出主線 firmware）

- `firmware/components/effects/pixel_effects/` 的 `nc_effect_breath.c`、`nc_effect_zone1.c`
  係示範效果（`ports/*/data` 零引用）→ `git mv` 去
  **`modules/lab/native_effects_lab/`**（只作參考，唔會 build）；
  內建表／CMake／header 同步移除。剩 `wave`／`solid`／`ramp`（待確認）。
- `pxEngine_test`：breath／zone1 唔再由生產表登記，但引擎測試仍要覆蓋 →
  測試自己按舊次序登記（extern + `nc_px_engine_register`），golden 一致。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**（pxEngine golden OK）。
- 未做（按審計 §5）：task runner（B1）、`sys/ncm`→`sw/plugin` 依賴（A1，等用家選）、
  `wave`／`solid`／`ramp` 逐一確認。

---

<a id="7-395"></a>

### 7.395 2026-11-29（架構檢查：task 模組終於自己跑 —— attach 一條 fps loop）

- `sys/ncm`：`attach_module()` 而家填 `slot->loop`（`mod`，`period_ms = 1000/fps`、
  stack 6 KB、core = ncm core、prio 3、layer = 模組 level）並交 `loops=&loop` 俾任務管理器；
  `nc_mod_tick()` 見到 `self_tick`（task 模組已有自己 loop）就跳過 → 唔會 double tick。
- 量測／降級抽成 `slot_tick()`：effect（ncm 拖）同 task（自己 loop）共用同一份
  strike／bad 邏輯；`self_tick` 放喺 `#ifndef NC_MOD_HOST_TEST` 之外，host 測試照編。
- 真機（`plugin_v2_task_lab.nct`，kind=task、fps=1）：
  ```
  tm: register [plugin_v2_task_lab] kind=normal level=3（runtime）
  tm: start [plugin_v2_task_lab] kind=normal mem=0 loops=1 prov=0
  plugin_v2_task_lab normal 3 0  mod@c1/L3
  status tasks: {"name":"plugin_v2_task_lab",...,"started":1,"loops":1}
  ```
  以前係 `loops=0`（唔會跑）；而家有一條自己嘅 loop（1 Hz）。
- host：run_all **31 支全綠**；16lane tests 建置綠。
- 測試檔已由裝置刪除（`/manifest.json` 確認 `/tasks` 冇檔），並已送硬重置。
- 未做：A1（`sys/ncm`→`sw/plugin`，等用家選）、`wave`／`solid`／`ramp` 確認、A2–A4。

---

<a id="7-396"></a>

### 7.396 2026-11-29（審計修正：A4 誤判、A2／A3 建議列例外、wave／solid／ramp 保留）

- **A4 更正**：`nc_mod.c` 的 `mod_host.h` include 本來就喺 `#ifdef NC_MOD_HOST_TEST` 裡面，
  device build 唔會見到 → 之前「無條件 include」係誤判，報告已改。
- **A2（sw/plugin → driver gpio/soc）**：建議列 **approved exception** —— 佢係沙箱
  `nc_gpio_*` 白名單 import 的實作點，經多一層 sys 只會多 hop／stack；條件係白名單
  程式碼寫明只准安全腳位。
- **A3（bus_net → sys/nc4）**：建議列 **approved exception** —— 線路要交幀去 decoder
  係本質；條件係只經 `nc4_link_register`／bus API 交 bytes，唔 include nc4 私有 header。
- **wave／solid／ramp 保留**：三者係引擎原語（常量／漸變／波形），port 資料零引用但
  屬可重用積木；`breath`／`zone1`（示範）已移出（§7.394）。
- 未做：A1（等用家選 (a) 下沉＋ops 反轉／(b) 列例外）。

---

<a id="7-397"></a>

### 7.397 2026-11-29（審計發現：release 建置壞咗 —— ncm 搬入 sys 之後冇 gate 到）

- **症狀**：`make.py build … --project …-16lane`（冇 `--tests`）configure 失敗：
  `Failed to resolve component 'plugin' required by component 'ncm'`。
- **根因**：`components/sys` 係 `EXTRA_COMPONENT_DIRS` 之下，IDF 會掃佢所有子目錄 →
  `sys/ncm` 喺 **release 都會被當成 component**；舊的 `if(NC_ENABLE_TESTS)` gate 係喺
  `firmware/CMakeLists` 用「加唔加 extra dir」做，但 sys 掃描唔受佢控制。
- **試過**：喺 `sys/ncm/CMakeLists.txt` 頂加
  `if(NOT NC_ENABLE_TESTS) idf_component_register(); return() endif()` —— release 建得成，
  但 tests build 失敗（`nc_cfg.h`／`nc_meta.h` 找唔到；空註冊會自動 glob 源碼但冇 REQUIRES）。
  已 **revert**，回到 tests build 綠的狀態。
- **未修**（下一步）：把 ncm 的 component 目錄搬出自動掃描樹（例如獨立 extra-dir 只在
  tests 加入，唔放喺 `components/` 之下）；或者查清 `NC_ENABLE_TESTS` 喺 component
  CMakeLists 的可見性（為何 guard 行到 empty 分支）。
- 現況：tests 建置綠（revert 後已驗）；**release 仍然建唔到**，要盡快修。

---

<a id="7-398"></a>

### 7.398 2026-11-29（release 建置修好：`EXCLUDE_COMPONENTS ncm`）

- 承接 §7.397：`sys/ncm` 喺 `components/sys` 之下，IDF 一定掃到；release 因為
  `ncm REQUIRES plugin`（tests-only）而 configure 失敗。
- 修法：`firmware/CMakeLists.txt` 喺 `project()` 之前加
  ```cmake
  if(NOT NC_ENABLE_TESTS)
      list(APPEND EXCLUDE_COMPONENTS ncm)
  endif()
  ```
  IDF 官方機制：release 完全排除 ncm（唔編、唔 link、唔解析 plugin 依賴）；
  tests 照舊包含。**唔使搬目錄**，ncm 繼續住 `components/sys/ncm`。
- 驗證：
  - `make.py build … --project …-16lane`（release，NC_ENABLE_TESTS=OFF）→ **建置完成**（40 s）
  - `make.py build … --tests` → **建置完成**（42 s）
  - `run_all` → **31 支全綠**
- 審計 A6 → ✅ 已修。
- 未做：A1（`sys/ncm`→`sw/plugin`，等用家選 (a)／(b)）。

---

<a id="7-399"></a>

### 7.399 2026-11-29（設計：照 nc4 link／decode 模式，把 ncm 的「登記」同「啟動器」分家）

- 用家指示：中央一條任務專門跑模組；掃描／註冊／緩衝留開機路徑，啟動器可分開。
- 設計 [`ncm-runner-split.md`](../03_notes/ncm-runner-split.md)：
  ① 掃描／註冊（boot，sys/ncm，唯一接觸 sw/plugin）→ 寫 runtime 表（ops＋period＋budget）；
  ② 啟動器（一條中央任務）只識 runtime 表 → tick／預算／strike；
  ③ 消費者（值流）不變。
- 好處：A1 的 runtime 反向依賴消失（剩開機註冊，同 transport 登記 link 同性質）；
  per-module loop（每模組 6 KB stack）可以收掉，改為一條中央 runner。
- 未實作：`nc_mod_rt_t` 契約、`mod_runner_task`、把 `slot_tick()` 搬去 runner、
  host 排程測試。

---

<a id="7-400"></a>

### 7.400 2026-11-29（把 FPS 從系統概念移除：盤點＋執行計劃）

- 用家指示：核心唔應該有 FPS；時間節奏係任務／模組自己的事，甚至唔應該存在。
- 盤點：`firmware` 內 113 處 fps —— tasks 47、sys 26、sw/pixel 19、sw/plugin 14、
  action 7；工具／文件另有。
- 計劃 [`fps-removal-plan.md`](../03_notes/fps-removal-plan.md)：
  ① sys/ncm＋plugin 契約（移除 decl/slot/period/status 的 fps，loop 改固定 tick）；
  ② tools／modules（`--fps` 移除、header 寫 0、build.json 當 legacy）；
  ③ action／status；④ 效果引擎改 `step(now_us)`（時間基準）；⑤ tasks 改緩衝事件驅動；
  ⑥ 文件清一次；⑦ 加 grep 閘只准白名單。
- 風險：效果畫面會變（golden 要重影、要肉眼驗收）；任務節奏曲線會變（要重量）。
- 未開始改 code（下一步由 ① 開始，每步 build＋host 測試）。

---

---

[← 上一頁](page-03.md) · [索引](../status.md) · [下一頁 →](page-05.md)
