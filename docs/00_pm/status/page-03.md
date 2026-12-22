# status · 第 03 頁 / 共 10 頁（§7.201–§7.300）

> **分頁**：[← 上一頁](page-02.md) · [索引](../status.md) · [下一頁 →](page-04.md)
> **日期**：2026-11-24 – 2026-11-27　｜　**節數**：99　｜　每頁 100 個 §；原封由 `status.md` 切出。

---
<a id="7-201"></a>

### 7.201 2026-11-24（USB 實測推翻估算：SWAR 轉置只有 1.22×，不是 5–8×）

用家要求直接用 USB（OTA＋nc4）驗證，唔好講估算。做法：0xF077 variant 10，
在板上建 16 條 lane 的 packed 資料（每條 600 px → 5,400 B），比較：

| 做法 | 實測（3 次，min） | 正確性 |
|---|---:|---|
| 現況 `merge8_store` ＋ `merge8`（兩組 8 lane） | **22.52 ms** | — |
| 8×8 SWAR 轉置（64-bit 三步交換） | **18.51 ms** | **match=1（輸出逐 byte 相同）** |

即 **1.22×**，不是我之前估的 5–8×。原始回覆（USB nc4）：
`merge8=22515us swar=18516us match=1`。

**為什麼估算錯**：瓶頸不是轉置算術，是 **gather**——每個 byte index 要由 16 個
不同 lane 緩衝各讀 1 byte（PSRAM／cache），輸出 86.4 KB；算術只佔少數 cycle。
SWAR 每輪仍要做 16 次 load ＋ 組 u64 的移位，所以只得 22% 改善。

**下一步（改寫計劃 Task 6）**：真正有機會的是「**展開＋轉置一次過**」——
FastLED 的 wave3 正是每 16 個輸入 byte 直接產生 24 個 u16（48 bytes），
唔需要先 `wave_pack` 成 lane-major 再做第二次 merge。要先用原型量到真實倍數，
唔再靠估算。

<a id="7-202"></a>

### 7.202 2026-11-24（隨機配對三步實測：12.29 → 6.23 → 4.53 ms）

用家要求逐步解釋＋繼續測試。**「B」＝ byte（位元組）**：16 B ＝ 16 個位元組，唔係 16 bit。

| 做法 | 每顆資料 | 每顆要做什麼 | 實測 |
|---|---|---|---:|
| 現在 | 每「段」16 B：dst 4B／src 4B／count 4B／job 4B | 查 job → 查 aprog（兩次間接）、每顆 3 次 `%` | **12.29 ms** |
| 平面 8 B | dst 2B／c0 2B／c1 2B／c2 2B | 讀 8 B、寫 4 B；冇間接、冇 `%` | **6.23 ms** |
| **平面 4 B** | dst 2B／src 2B | 讀 4 B、3 次 `%`、寫 4 B | **4.53 ms（−63%）** |
| 平面 8 B 只讀表（唔寫入） | — | 量「讀表＋算值」成本 | 3.95 ms |

- 6.23 ms 的分解：**讀表＋算值 3.95 ms、寫入約 2.3 ms**。
- 4 B 版最快：表 76.8 → 38.4 KB，PSRAM 讀取減半；3 次 `%` 比讀 4 B 便宜。
- 建表成本 14.8 ms（一次性，跟組合建立／快取一起做）。
- 圖：`docs/assets/pixel-pairing/pairing-explained.png`。

<a id="7-203"></a>

### 7.203 2026-11-24（三種表在四種排列下的完整實測）

| 排列 | run 16 B（每段） | 平面 8 B（每顆） | 平面 4 B（每顆） |
|---|---:|---:|---:|
| 1 段（9,600 px） | 2.98 ms | 3.50 ms | **2.28 ms** |
| 500 組（500 段） | 3.73 ms | 3.29 ms | **2.38 ms** |
| 500 組（1,000 段） | 4.10 ms | — | — |
| 完全隨機（9,598 段） | 12.29 ms | 6.23 ms | **4.50 ms** |

**用家的模型檢討**：
1. 「組合內部越多越便宜」——對**表的大小**成立（段數 × 16 B），但對**執行時間**唔完全成立：
   run 版每段有固定開銷（查 job／aprog、3 次 `%`、內層 setup），所以就算 1 段都要 2.98 ms。
2. 「平面 8 B＝每顆都有自己的固定支出」——正確；但佢在「1 段」時反而慢過 run（3.50 vs 2.98），
   因為表由 16 B 變成 76.8 KB。
3. **第三個方案（4 B／顆）**：都係每顆固定支出，但只存 dst＋src，通道起點即時算；
   表 38.4 KB。**四種排列全部最快**（2.28 / 2.38 / 4.50 ms）。

**結論**：4 B 平面表係目前最佳；建表 14.8 ms 一次性、可入快取。

<a id="7-204"></a>

### 7.204 2026-11-24（平面 4 B／顆犧牲了什麼）

4 B 版最快（1 段 2.28、500 組 2.38、隨機 4.50 ms），但係用「通用性」換返嚟：

| 能力 | run 16 B | 平面 4 B |
|---|---|---|
| 每段不同**寫入型別**（rgb／rgbw／單通道／ww） | ✅ 有 `job` 指去 job（含 write） | ❌ 只支援 RGB（或每種型別一張表） |
| 一個 mode **多個效果**（各自值流） | ✅ `job`→`aprog` | ❌ 只有一個 `src`，冇 aprog 編號 |
| 覆蓋範圍／反轉／stride／跨型別 slice | ✅ 建表時展開 | ✅ 一樣（建表時已展開） |
| 效果值 12-bit | ✅ | ✅（表只存索引） |
| 像素上限 | u32（40 億） | **u16（65,535）** |
| 值索引上限 | u32 | **u16（65,535）** |
| 表大小 | 16 B × 段數（1 段 ＝ 16 B） | **4 B × 像素**（9,600 → 38.4 KB） |
| 快取檔 | 12.5 KB → 讀 10 ms | 38.4 KB → 讀約 25–40 ms（推算） |
| 建表 | 40–137 ms | **+14.8 ms**（一次性） |

**取捨**：
1. **寫入型別**：run 版每段可以是 rgb／rgbw／單通道／ww；4 B 版冇 job，只能 RGB。
2. **多效果混合**：run 版可同時引用多個效果（每段一個 aprog）；4 B 版只有一個 src，
   要合併值流（索引可能爆 65,535）或者加 byte。
3. **範圍**：dst／src 都係 2 B → 65,535。今日 9,600 px／38,400 值冇問題；
   將來超過就要 4 B 欄位（變 8 B／顆）。
4. **記憶體與快取**：表按像素增长（38.4 KB），run 表按段（1 段 16 B）。
   快取檔變大、讀取變慢；或者選擇唔快取、每次重建 14.8 ms。

**建議（保留能力）**：run 表仍然是「編譯後的正本」；載入時如果平均段長 < 門檻（例如 < 3 顆），
才展開成 4 B 平面表（+14.8 ms，可選快取）。rgbw／多效果維持 run 路徑。
如果想兩者兼得，可以試 **6 B／顆**（dst 2、src 2、aprog 1、write 1）——待原型。

<a id="7-205"></a>

### 7.205 2026-11-24（三表對比；用家指正：寫入型別重要、多效果要講清楚）

**用家指正**：
1. 「每段不同寫入型別（rgb／rgbw／單通道／ww）」是重要特性，不能丟。
2. 「一個 mode 多個效果」要講清楚：正常效果是**輪流播放**，不應該重疊；
   一個 mode 的 `map[]` 每條 = group ＋ effect ＋ write。

**釐清後的結論**：4 B 平面表可以**保留**這兩樣——只要「**每個 entry 一張表**」，
表頭帶 `write` 同 `aprog`，值流各自。所以：

| 能力 | 16 B run | 8 B／顆 | 4 B／顆 |
|---|---|---|---|
| 每段不同寫入型別 | 得（job→write） | 要分表（每表一型別） | 要分表（每表一型別） |
| 一個 mode 多個效果 | 得（job→aprog） | 要分表（每 effect 一張） | 要分表（每 effect 一張） |
| 覆蓋／反轉／stride／slice | 得 | 得 | 得 |
| 12-bit 值 | 得 | 得 | 得 |
| 像素／值索引上限 | u32 | u16（65,535） | u16（65,535） |
| 表大小（9,600 px） | 16 B × 段數 | 76.8 KB | **38.4 KB** |
| 快取讀取（推算） | 12.5 KB／10 ms | 76.8 KB／50–80 ms | 38.4 KB／25–40 ms |
| 建表 | 40–137 ms | +14.8 ms | +14.8 ms |

**實測速度**：1 段 → 2.98／3.50／**2.28**；500 組 → 3.73／3.29／**2.38**；
完全隨機 → 12.29／6.23／**4.50** ms。

**真正犧牲**（不是寫入型別／多效果）：
1. **範圍**：u16 → 65,535（今日 9,600／38,400 冇問題）。
2. **記憶體**：4 B × 像素（38.4 KB），run 表只 16 B × 段數。
3. **快取**：檔由 12.5 KB 變 38.4 KB，讀取變慢（推算 25–40 ms）。
4. **建表**：+14.8 ms（一次性）。
5. **8 B 版被 4 B 支配**：更大、冇多能力、1 段時更慢。

<a id="7-206"></a>

### 7.206 2026-11-24（重疊行為實測；分表成本實測）

**A. 群組重疊（A=0:4、B=2:5，重疊 px2、px3）**

host 測試（pxLayout_test [9]）：A 全部 0x100（>>4 = 16）、B 全部 0x200（>>4 = 32）：

| 像素 | 結果 |
|---|---|
| px0、px1（只有 A） | 16 |
| **px2、px3（A＋B）** | **32** |
| px4（只有 B） | 32 |

→ 現行行為是**後面的 entry 贏**（不是相加；相加會是 48）。所以用家想要的「最新／最後套用」**已經是現況**，
唔需要改；只需寫入文件（同一通道：後者覆蓋；不同通道：共存）。

**B. 分表成本（兩個 entry 各自一張 4 B 表）**

| 做法 | 實測（9,600 px、完全隨機） |
|---|---:|
| 單表 4 B（1 entry） | **4.50 ms** |
| 兩張表 4 B（2 entry，切半） | **6.23 ms（+1.7 ms）** |

→ 分表**唔係免費**：原型量到 +38%。原因未確定（兩個緊迴圈、同樣總寫入量），
所以「每個 entry 一張表」暫時唔可以當零成本；要再改原型（例如一次掃兩張表、共用一個迴圈）
先可以判斷係實質成本定係原型寫法造成。

**C. 8 B vs 4 B 的能力**：完全一樣（都係每顆一筆、都要分表）；4 B 只係細一半、快啲。
所以 8 B 被 4 B 支配（除非將來想要「免計算」而犧牲記憶體）。

<a id="7-207"></a>

### 7.207 2026-11-24（釐清 c0/c1/c2、寫入型別、多效果在 4 B 表的位置）

**c0/c1/c2 係咩**：現行 `nc_px_layout_apply` 只用一個 `src`，再按 write 型別算通道索引：

| write | 通道值索引 |
|---|---|
| rgb | `3×src`、`+1`、`+2`（每顆 3 個值） |
| rgbw | `4×src`、`+1`、`+2`、`+3`（每顆 4 個值） |

所以「9,600 顆 × 4 通道各自有值」**係效果層的值流**，配對層只需要「呢顆用第幾個 src」。
4 B（dst＋src）**保留這個特性**：stride 由表頭的 write 決定，src 逐顆前進。

**4 B 做不到的**：每顆的四個通道用**任意、唔連續**的值索引（例如 R 用 5、G 用 900）。
但注意：**現行 run 表都做唔到**（run 只有一個 src），所以 4 B 冇失去現有能力；
8 B（c0/c1/c2）可以做到，但我們建表時都係連續的，冇用到。

**寫入型別／多效果去邊**：搬去**表頭**（每個 entry 一張表）：
`{ write, aprog, nv, base }` ＋ 每顆 `{ dst 2B, src 2B }`。
所以 per-pixel 的 `job`／`aprog` 可以移除（用家講的「把記這個位的地方移除」＝對）。

**如果將來要「同一個 entry 內混合寫入型別」**：要加 1 B（5 B／顆），或者把群組拆開。

**未解決**：分表量到 +1.7 ms（4.50 → 6.23），要先查清楚係實質成本定係原型寫法。

<a id="7-208"></a>

### 7.208 2026-11-24（用測試決定：4 B 單表 vs 6 B 單表 vs 分表）

| 排列 | 4 B 單表（1 entry） | 4 B 兩表（2 entry） | 6 B 單表（write+aprog） |
|---|---:|---:|---:|
| 1 段（9,600 px） | **2.28 ms** | — | 2.98 ms |
| 500 組（500 段） | **2.38 ms** | — | 2.86 ms |
| 完全隨機（9,598 段） | **4.50 ms** | **6.23 ms** | **5.34 ms** |

**結論**：
1. **單 entry**（一個效果、一種 write）→ **4 B 表最快**（4.50 ms），write 放表頭。
2. **多 entry**（多效果／多 write）→ **6 B 單表**（5.34 ms）**贏過分表**（6.23 ms），
   而且 write／aprog 直接放每顆，冇分表切換。
3. 所以按 mode 決定：`nentry == 1` 用 4 B；`nentry > 1` 用 6 B。
4. 兩者都快過 run 表（run：2.98／3.73／12.29 ms，隨機最差）。

**記賬**：6 B 比 4 B 慢 0.5–0.85 ms（多讀 2 B／顆），但換來「一張表處理混合 write／多效果」。

<a id="7-209"></a>

### 7.209 2026-11-24（定案：統一用 6 B 表；4 B 只留文件做隱藏優化）

用家決定：**唔做複雜分層，統一用 6 B**（兼容性要緊；只差零點幾 ms）。
4 B 的測試只寫入文件，將來真的需要再查。

**「兩種情況」其實係咁講**（之前講得太複雜）：

| 情況 | 意思 | 之前建議 |
|---|---|---|
| 一個 mode 只有 **一個效果** | mode 的 `map[]` 只有一條 entry | 4 B 表（快 0.5–0.85 ms） |
| 一個 mode 有 **多個效果** | `map[]` 有多條 entry（不同 group／write） | 6 B 表 |

**定案**：無論幾多個效果，**一律用 6 B 單表**：
`{ dst 2B, src 2B, write 1B, aprog 1B }` ＋ 一次掃完。
- 實測（完全隨機）：**5.34 ms**（4 B 是 4.50、分表 6.23、run 12.29）。
- 兼容性：write／aprog 逐顆都有，唔需要分表。
- ⚠️ 實作注意：5.34 ms 係「全部 RGB」的量測；真正有混合 write 時，
  應該**按 write 分組**（entry 排序或預先分桶），避免每顆一個 switch。

**4 B 隱藏方法（文件備查，唔實作）**：單 entry 時 4 B 可省 0.5–0.85 ms；
若將來要追極限，查本節與 §7.208。

<a id="7-210"></a>

### 7.210 2026-11-24（為什麼 entry 上限是 8？來源與現況）

`NC_PX_MODE_ENTRY_MAX 8` 的來源：

- 它驅動 `NC_PX_JOB_MAX` → `nc_px_plan_t.job[8]`，每個 `nc_px_job_t` = **552 B**
  （含已編譯 program），所以 `nc_px_plan_t` = **4,424 B**（8 × 552 ＋ 表頭）。
- 這是**舊的 show 路徑**（`nc_px_show_plan()`）用的固定陣列；現時 grep 顯示
  **production 冇呼叫**，只有 host 測試（pxMap_bench／pxShow_test／pxLayout_test）用。

**production 實際用的 layout 路徑**（`nc_px_layout_build`）冇 8 這個限制：
entry 係動態 pool，真正的上限是：

| 項目 | 上限 | 原因 |
|---|---:|---|
| 一個 mode 的 distinct 效果（aprog） | **32** | `NC_PX_LAYOUT_ASSET_MAX`；每個 aprog 536 B（32 × 536 ≈ 17 KB） |
| 整棵樹的效果（assets） | **32** | `NC_PX_ASSET_MAX` |
| group 數 | 65,535 | `NC_PX_GROUP_MAX`（u16） |
| 像素 | 65,535 | 6 B 表的 dst 是 u16 |
| entry 數（同一效果可重複） | 動態 | 由 pool 容量／記憶體決定 |

**結論**：8 係舊路徑的殘留，唔係 production 限制；要更多效果，先要提
`NC_PX_ASSET_MAX`／`NC_PX_LAYOUT_ASSET_MAX`（aprog 536 B／個，32 個 ≈ 17 KB）。
舊 `nc_px_show_plan()` 如果冇用，可以刪或把上限改成動態。

<a id="7-211"></a>

### 7.211 2026-11-24（assets 與 aprog 是什麼；為什麼有 32／8）

**兩個名詞**：

| 名詞 | 意思 | 大小 | 現在上限 |
|---|---|---|---:|
| **assets** | `effects/effects.json` 裡的效果定義（program、pixel_n、step…）——整棵樹共用 | 262 B／個 | **32**（`item[32]`，`n` 是 uint8） |
| **aprog** | 某個 mode 引用某個效果時，**編譯出來的可執行副本**（536 B）；同一效果在同一 mode 只編一次，多條 entry 共用 | 536 B／個 | **32**（`NC_PX_LAYOUT_ASSET_MAX`） |

- 32 個 assets ≈ **8.4 KB**；32 個 aprog ≈ **17.2 KB**。
- 舊 `NC_PX_JOB_MAX 8`（plan 的 8 × 552 B = 4.4 KB）production 冇用，只有 host 測試。

**用家的原則：唔要魔法數字，用足欄位闊度**。照這個原則改：

| 項目 | 改成 | 新上限 |
|---|---|---|
| assets | 掃描 `effects.json` 數量後 lalloc | `n` uint16 → 65,535；實際由記憶體決定（262 B × N；255 個 ≈ 67 KB） |
| aprog | build 先數 distinct 效果，再 lalloc | `job.aprog` u16 → 65,535；記憶體 536 B × N（255 個 ≈ 137 KB） |
| 6 B 表 aprog | 1 B 欄位 | **255**（欄位闊度，不是魔法數字） |
| 舊 plan | 刪除或改動態 | 不再有 8 |

**耗盡時**：要明確 log（記憶體不足／欄位上限），唔好靜靜跳過。

<a id="7-212"></a>

### 7.212 2026-11-24（動態配置：寫幾多個就開幾多個）

用家要求：唔要固定 32，**寫幾個就開幾個**。查完現況：

| 位置 | 現況 | 大小 | 改成 |
|---|---|---:|---|
| `nc_px_asset.c` 的 `static nc_px_asset_tbl_t s_tbl` | 固定 32 | **8,386 B BSS** | 掃 count → lalloc（262 B × N） |
| pair 的 `s_content.assets` | 固定 32 | **8,386 B PSRAM** | 依 mode 的 distinct 效果數（最多 nentry × 262 B） |
| `layout_build` 的 aprog | 固定 32 | **17,152 B PSRAM** | 先數 distinct 效果 → 精確 lalloc（536 B × N） |
| 舊 `nc_px_plan_t` | 固定 8 | 4,424 B | 刪除（production 冇用） |

**做法**：`nc_px_asset_tbl_t` 改成 flexible array：

```c
typedef struct {
    uint16_t n;
    nc_px_asset_t item[];      // 實際數量由載入時決定
} nc_px_asset_tbl_t;

// 載入：第一次掃數，第二次 lalloc(n * sizeof(item)) 再填
```

**省幾多（常見情況）**：
- 整棵樹只有 2 個效果：8,386 → **524 B**（省 7.8 KB BSS）
- 一個 mode 用 3 個效果：8,386 → **786 B**（省 7.6 KB PSRAM）
- aprog 3 個：17,152 → **1,608 B**（省 15.5 KB PSRAM）

**上限**：`n` 用 uint16 → 65,535；實際由記憶體回答（lalloc 失敗 → 明確 log）。
**注意**：改成 flexible array 會改 ABI（`sizeof(nc_px_asset_tbl_t)` 由 8,386 變 2），
所有 `lalloc(sizeof(nc_px_asset_tbl_t))` 要改成 `sizeof + n * sizeof(item)`。

<a id="7-213"></a>

### 7.213 2026-11-24（夜間執行：零拷貝、開機預建、aprog 動態、抖動路徑）

依計劃逐個 Task 做，詳見 `docs/00_pm/night-report-2026-11-24.md`。

**完成並驗證**：
1. **零拷貝**：`ring_begin → apply → commit`，無 canvas、無 memset、無複製；
   64 px 上板 `clear=0`、`apply 31 µs`、`commit 7 µs`、**49.9 fps**；0xF06B 預覽正常。
2. **開機預建組合表**：首次缺 1 個 → `built=1, 269 ms`；第二次 → `built=0, 7 ms`；
   結果經 0xF079 的 `prebuild` 讀回。
3. **aprog 動態**：先數 distinct 效果再配置（移除固定 32）；suite 只剩兩個既有失敗。
4. **抖動**：`apply4`（多輸出）＋ `apply_dither`（逐子幀）；host 測試 [11] 過；
   2400 px × 4 子幀上板：`apply 9.06 ms`／視覺幀。
5. **Kconfig**：`SUBFRAMES`／`RING_SLOTS`／`MOCK_ONLY`；新 project Show2400 可建置。

**未完成**：mock-only lane 未生效（render 仍走 i80 → fps 13.9 係線路限制）；
assets 動態（仍 32）；6 B 單表；render 子幀接線完整驗證；chunked DMA（可選）。

**重要**：
- `pxEngine_test`／`pxProgram_test` 失敗係 **HEAD 既有**（`07cbc0c`），
  之前被舊 binary 遮住；`run_all.sh` 已改成每次強制重建。
- 裝置 FAT 寫入被鎖（`err_busy`），OTA 正常；要**斷電重插**，
  之後重新上傳 Zero-Show 的 `/pixel` 內容（目前板上係 2400 測試集）。

**補測（mock lane 生效後，2,400 px × 4 子幀）**：render **199.9 fps**（200 Hz 子幀、
視覺 50 fps）、apply **6.03 ms**／視覺幀、commit 12 µs、CPU ≈6.3 ms（31.5%）。
之前「mock lane 未生效」係 OTA 失敗、板跑舊映像，非程式問題。

<a id="7-214"></a>

### 7.214 2026-11-24（三張表：gamma／正弦／波表；gamma 實測 151 ns/值）

**問題**：使用者問「邊度來咁多表？邊張唔用？gamma 係咩、我邊度用、對效能影響幾大？」
答完之後把數字量實（`0xF065` 新增 `eff.gam_ns`／`gam_raw_ns`）。

**三張表的分工（全部在 `nc_px_engine_tables.c` ＋ `nc_effect_task.c`）**

| 表 | 大細 | 位置 | 用途 | 12-bit 路徑 |
|---|---:|---|---|---|
| gamma `s_gam[1024]` | 2,048 B | internal | linear 16-bit → 8.8（`pow 2.2`） | **唔用**（`>>4` 直接出 8-bit，同 MP 一致） |
| 正弦 `s_sin_lin[257]` | 514 B | internal | 引擎唯一正弦 | 用（建波表時） |
| 波表 `s_wave[]` | 512 B／效果 | internal | program 值的快取 | 用（每幀取值） |

冇「唔用」的表：舊 1024 點正弦表（`s_sin[1024]`，2 KB）已於 §7.135／§7.139 刪除。
gamma 只出現在 `CONFIG_NETCORE_CONTENT=n` 的 8-bit 引擎（breath／wave／zone1／ramp），
12-bit 三層路徑一次都唔會 call。

**實測（SuperMini、S3 240 MHz、EffectPerf 映像 `d60472bf`）**

| | ns/值 | 9,600 px × 4 值 |
|---|---:|---:|
| `nc_px_engine_gamma()` | **151** | **5.80 ms** |
| 對照：`>>8`（唔做 gamma） | 16.8 | 0.64 ms |

px=64（256 值）與 px=9,600（38,400 值）逐值成本一樣 → gamma 係「每值一次查表」，
同緩衝位置無關。8-bit 路徑每顆燈 call 1–3 次 → 9,600 px ≈ 1.4–4.3 ms/幀；
12-bit 路徑 = 0 次。

**踩到的坑**：我把 `effect_bench` 的改動建進 `PROJECT=S3/ESP32-S3-SuperMini` 的映像，
但 `firmware/CMakeLists.txt:129` 只在 `NC_PROJECT` 含 `EffectPerf` 時才加入那個 component
→ 0xF065 完全冇回覆（唔係 crash）。量測映像一定要 `NC_PROJECT_OVERRIDE=S3/ESP32-S3-Matrix-EffectPerf`。
另外 `tools/ota.py` 今次卡在 BEGIN（process 0 CPU、等唔到回覆）；改用
`esptool --before usb-reset --after watchdog-reset write-flash` 5 秒燒完（728,800 B）。

<a id="7-215"></a>

### 7.215 2026-11-25（Task 7：配對層改 6 B 單表）

計劃 Task 7 落地：runs 之外多一張**每顆一筆**的落點表，熱路徑唔再逐段計 `% nv`。

**形狀**（`nc_px_layout.h`）：`nc_px_flat6_t { uint16 dst; uint16 src; uint8 write; uint8 aprog; }`
＝ 6 B（`_Static_assert` 鎖住）。`src` 係**值流起點**（已經用 write 的步長換算好），
所以內圈係「讀 6 B → 查值 → 寫 4 B」，一次除法都冇。

**兩個同計劃唔同的決定**：

1. **`src` 存減約後的值流 index，唔係像素 index。** 計劃 Step 2 寫 `f[k].src = run->src + x`，
   之後每顆再 `×(3或4) % nv`；正式版建表時就算好 `(步長 × run->src) % nv`，之後每顆 +步長回繞。
   語義同 run 路徑的 `c3x/c3y/c3z` 完全一樣，但省走 9,600 次除法。
2. **唔按 write 分組。** 計劃 Step 3 想分組省 switch，但分組會改「重疊邊個贏」——run 路徑係
   dst 升序、後寫覆蓋先寫（`pxLayout_test [9]` 就係測這個）；按 write 分組之後全部 R 會排到
   全部 RGB 之前，重疊的燈就變 RGB 贏。所以保留單表 + 逐筆 switch（write 一段段咁變，
   分支預測器食得住）。要再快的下一步係「分表但另外記次序」，唔係犧牲語義。

**展開時機**：`nc_px_layout_build()` 同 `nc_px_layout_load()` 結尾自動叫 `nc_px_layout_flatify()`
（呼叫端唔使記）。表係**衍生資料**，唔入快取檔 → `NC_PX_LAYOUT_CACHE_VER` 唔使升。
讀完快取一樣重新展開，行為同 build 一模一樣。

**唔展開（退回 runs，唔會靜靜截斷）**：`px > 65,535`、`naprog > 255`、有值流 `nv > 65,535`
或 `nv == 0`、rgb 而 `nv < 3`／rgbw 而 `nv < 4`、總顆數 > 8×px（重疊太多）。
`nc_px_layout_apply()` 同 `apply_dither()` 都有兩條路；`apply4()`／`apply12()` 仍然只行 runs
（production 冇用它們；抖動 production 路徑係 `apply_dither`，已經行表）。

**記憶體**：6 B × 總顆數（9,600 px ＝ 57.6 KB，PSRAM）。runs 表照留（快取檔同退回路徑要用）。
0xF079 加 `flat_n`／`flat_b` 兩個欄位（`j` 由 900 → 1,000 B）。

**驗證**：`pxLayout_test` 新增 `test_flat6_matches_runs()`——同一份 layout「用表」同「強制
runs」各寫一次，**逐 byte 對拍**（8-bit ＋ 抖動 4 子幀 × 4 phase），再驗 `nflat == Σ run.count`、
`flat_bytes == nflat × 6`、`px > 65,535` 時拒絕展開。全套 host 測試綠；
SuperMini 映像建置 OK（36 s，esp_net_core.bin 0x9f070）。

**未做**：真機數字（用戶暫時冇硬件）。host 方向：9,600 px／500 組 6 B 表 0.012 ms vs
runs 0.023 ms ≈ **1.87×**（x86 唔可以外推 S3；等硬件返嚟跑 `tools/layout_bench.py --all`）。

<a id="7-216"></a>

### 7.216 2026-11-25（Task 8：掃描後精確配置，去魔法數字）

計劃 Task 8 落地：資產表唔再係「32 個」的固定陣列，改為**按實際數量配置**。

**形狀**（`nc_px_asset.h`）：

```c
typedef struct { uint16_t n; uint16_t cap; uint8_t owned; nc_px_asset_t *item; }
    nc_px_asset_tbl_t;        // 12 B 表頭（舊版：表頭 ＋ 32 × 262 B ＝ 8.4 KB BSS）
```

新 API：`nc_px_asset_tbl_alloc／free／use／reserve`（板上有 PSRAM 用 PSRAM；`use` 讓
呼叫端自己塞緩衝，`owned = 0` 本層唔會 free）。`reserve` 唔夠位就倍增（8 → 16 → …），
舊內容自動帶過去，所以掃描係**一次過**（唔使先數再 parse：數 `"name"` 出現次數會漏掉
靠檔名補名的效果）。

**三個呼叫點**：

1. 全域表（`nc_px_asset.c`）：`s_tbl` 由 8.4 KB BSS 變 12 B；`clear()` 保留緩衝（重掃唔使再配）。
   到 65,535（16-bit 欄位硬邊界）先明示拒絕，唔會靜靜 wrap。
2. pair 的 per-mode 表：按 `mode->nentry` 配置（distinct 效果一定 ≤ entry 數），
   `build_asset_tbl_into()` 唔再 drop 第 33 個效果；開機預建用的臨時表照樣重用。
3. aprog：本來就係先數 `ndistinct` 再精確配置（Task 8 Step 4 之前已做），今次只係確認
   `NC_PX_LAYOUT_ASSET_MAX` 唔再係硬上限。

**驗證**：`pxAsset_test` 改為「200 個全部收、第 200 個搵得到、第一個仲喺（倍增搬過都保住）、
`loaded = 200`、`rejected = 0`」（舊版係驗「只收 32 個」）；`pxLayout_test [13]` 新增 40 個
效果 × 各自 4 顆 → `naprog = 40`、`nflat = 160`、`skipped = 0`。全套 host 測試綠。
`nc_px_asset.c.obj` 的 `s_tbl` ＝ **12 B**（`nm`），EffectPerf 映像建置成功（35 s）。

**刻意未做**：`nc_px_plan_t`（舊 plan，`job[NC_PX_JOB_MAX]`）仍然存在——佢只係 A/B 對拍
同板上自測 action 用，production 走 `nc_px_layout`。拆它要連 `nc_px_show_plan／
nc_px_pair_apply` 一齊刪 ＋ 改 4 個檔，屬獨立清理（另開 Task）。現時超上限會明示
（`skipped++` ＋ log），唔會靜靜少咗。

**未做**：`status sys` 的 `h_int` 前後對比（用戶暫時冇硬件）。

<a id="7-217"></a>

### 7.217 2026-11-25（6 B 表真機量測：**擺位決定一切**；byte store 贏 word store）

Task 7 的 6 B 表上板量（SuperMini、EffectPerf 映像、9,600 px、reps=8 取最小）：

| 佈局 | 6 B 表位置 | apply（6 B 表） | apply（runs） | 倍數 |
|---|---|---|---|---|
| 100 組 1 段 | internal | 3,006 µs | 3,078 µs | 1.02× |
| 500 組 1 段 | internal | **2,954 µs** | 3,745 µs | 1.27× |
| 1000 組 1 段 | internal | 2,677 µs | 4,150 µs | 1.55× |
| 500 組 2 段 | internal | 2,684 µs | 4,012 µs | 1.49× |
| 1000 組 2 段 | internal | **2,185 µs** | 4,645 µs | **2.13×** |

**第一次量係輸的**：表放 PSRAM（`lalloc`）時 5,155／5,101／4,812 µs —— 即 **0.60–1.05×**，
慢過 runs。原因唔係算術，係頻寬：表 6 B × 9,500 ＝ 57 KB，每幀都要由 PSRAM 讀一次；
runs 表只有 8–32 KB，而且 32 KB L1 裝得落，跨幀都熱。**同一份程式、只改擺位，結果由 0.60× 變 2.13×。**

所以 `nc_px_layout_flatify()` 改成**只准 internal**（`heap_caps_malloc(MALLOC_CAP_INTERNAL)`）：
唔夠 internal 就唔建表、行返 runs（唔會靜默降級去一條更慢的路）。9,600 px ＝ 57.6 KB
internal（`h_dma` 開機 ~204 KB，扣完仲有 ~146 KB）。`0xF079` 的 `flat_int` 可以確認落咗邊。

**順手量到兩件事**：

1. **runs 在高段數時好貴**：2,000 段要 4,645 µs，比 100 段（3,078 µs）多 1.6 ms ≈ **840 ns／段**。
   每段開頭 11 次 `% nv`（Xtensa 冇硬件除，軟件除 ~20–40 cycles 一次）就係主因 —— 呢個
   正好係 6 B 表（值流起點預先算好）贏得最多的地方：段數越多，差距越大。
2. **32-bit store 反而慢**：把 rgb 的 4 個 byte store 改成一次 word store（`memcpy` 4 B），
   500 組由 2,954 → **4,393 µs（慢 1.5×）**。byte store 會被 store buffer 併入同一條 cache
   line，一次 word store 就冇了呢個好處。所以 `apply_flat` 刻意保留 4 個 byte store（已寫註解）。

**仍然未達標**：計劃驗收係「500 組 ≤ 2.5 ms」，而家 2.95 ms。剩下的成本係 canvas 本身
（9,600 px × 4 B ＝ 38.4 KB PSRAM，~310 ns/px），唔係表。要再快就要減 PSRAM 寫入量
（例如 16-bit packed canvas 或分塊 DMA），係另一個 Task。`apply12`（12-bit canvas、76.8 KB）
仍然係 5.4–6.4 ms，未展表（runs only）。

**2026-11-25 補：最極端的「完全隨機」**（9,600 px、1,067 組、每組 9 個單顆 sel
→ **9,598 條單顆 run**，dst 由固定種子 permutation 決定）：

| 路徑 | 6 B 表 | runs | 倍數 |
|---|---|---|---|
| `apply`（1 個 8-bit 幀） | **3,007 µs** | 11,950 µs | **3.97×** |
| `apply_dither`（production、4 子幀） | **19,969 µs** | 56,991 µs | 2.85× |
| `apply12`（12-bit、runs only） | — | 14,481 µs | — |

**呢個先係配對層的上限**——用戶講得對：唔可以只看 500 組連續段（1.27×），要睇
「每顆一條 run」的極端。原因就係 §7.217 上面量到的 **840 ns／段**：9,598 段 × 840 ns
≈ 8 ms 全部係 `% nv` 同表頭追蹤，換成 6 B 表之後呢筆**完全消失**。

**更值錢的一點**：6 B 表的 apply 幾乎**同佈局形狀無關**（100 組 3,006、500 組 2,954、
1000 組 2,677、2000 段 2,185、9,598 段 3,007 µs）；runs 就由 3,078 → 11,950 µs（3.9×）。
即係換表之後**幀預算唔再受 mode／map 寫法影響**——唔會因為某個 mode 寫得散就突然掉幀。

大 px 的抖動仍然貴：9,600 px × 4 子幀 ≈ 20 ms／視覺幀（4 次掃表），所以 4 子幀模式
照舊只應該配 2,400 px（16×150）用；9,600 px 用單子幀（3.0 ms）。（`apply12` 係 runs only，
完全隨機 14.5 ms——如果將來 12-bit 進 production 熱路徑，要一併展表。）

**2026-11-25 補二：真·「每一粒燈都單獨隨機」**（variant 3：**9,600 個 group，每個只有 1 粒燈**
→ 9,600 個 job、9,600 條單顆 run、dst 由固定種子 permutation 決定；比 variant 2 的
「9 粒一組」更徹底，bookkeeping 多 9 倍）：

| 路徑 | 6 B 表 | runs | 倍數 |
|---|---|---|---|
| `apply`（1 個 8-bit 幀） | **3,009 µs** | 19,025 µs | **6.32×** |
| `apply_dither`（production、4 子幀） | **19,971 µs** | 85,090 µs | 4.26× |
| `apply12`（12-bit、runs only） | — | 21,625 µs | — |

（`build_us` ＝ 312 ms，換場一次；`flat_n` ＝ 9,600、`flat_int` ＝ 1。）

**呢個數才係答案**：粒粒度越細，runs 越差（9,600 段 × 每段 11 次 `% nv` ＋ job／aprog
追蹤 → 19 ms），6 B 表就**完全不受影響**（variant 2 的 9,598 段係 3,007 µs、variant 3 的
9,600 段係 3,009 µs——一樣）。即係配對層的成本由「佈局形狀」變成「px 數」，上限被壓到
**約 3 ms／9,600 px**，同模式幾散無關。

順手修好 bench 一個真問題：`sels` 以前永遠 allocate `LB_SEL_MAX`（16,384 × 17 B ＝ 278 KB），
改成按實際需要（隨機佈局 ＝ px 個），所以 9,600 個 group 的 variant 3 才裝得落 2 MB PSRAM。

**2026-11-25 補三：通道級隨機（每個通道一條 entry）**（variant 4：`write` 依次 R／G／B／W，
同一粒燈的四個通道由四個唔同 entry 寫 → 9,600 條 entry／9599+ 條單顆 run）：

| 佈局 | 6 B 表 | runs | 倍數 |
|---|---|---|---|
| 2,400 粒 × 4 通道（9,600 條 entry） `apply` | **1,589 µs** | 12,144 µs | **7.64×** |
| 同上 `apply_dither` | 2,904 µs | 41,957 µs | 14.45×（見下註） |
| 2,400 粒 × RGB（2,400 條 entry） `apply` | 652 µs | 3,575 µs | 5.48× |
| 同上 `apply_dither` | 4,765 µs | 16,529 µs | 3.47× |

**每條 entry 的成本**：runs ≈ **1.27 µs／entry**（`% nv` ＋ job／aprog 追蹤），
6 B 表 ≈ **165 ns／entry**（讀 6 B ＋ 查值 ＋ 寫）。所以 entry 越細、越散，差距越大。

註：`apply_dither` 對 R／G／B／W 係**跳過**（同 run 路徑語義一致、唔會亂寫），所以
14.45× 主要係「跳得快」，唔係真的抖動工作；真正做抖動的係下面兩行（RGB）。

**上限總結**（9,600 條 entry 級）：配對層 apply ＝ **1.6–3.0 ms**（6 B 表）vs
**12–19 ms**（runs）。成本由「模式點寫」變成「entry 數」。

**2026-11-25 補四：一幀的總成本（最極端）**。9,600 px 一次過量「全尺寸值流 ＋ 9,600 條
entry」會 OOM／重開（entries 64 B × 9,600 ＋ groups／sels ＋ build 暫存 ≈ 2.4 MB > 2 MB
PSRAM），所以分兩段量再相加（同一塊板、同一日）：

| 最極端佈局 | 值流（效果層） | apply（配對層） | **一幀總成本** | 20 ms 預算 |
|---|---|---|---|---|
| 9,600 px、每粒一條 entry（6.32×） | 28,800 值 × 138 ns ≈ 3.98 ms | 3.01 ms | **≈ 7.0 ms** | ✅ 142 fps |
| 同上，用舊 runs 路徑 | 3.98 ms | 19.03 ms | **≈ 23.0 ms** | ❌ 43 fps |
| 2,400 px × 4 通道（7.64×） | 7,200 值 × 48 ns ≈ 0.35 ms | 1.59 ms | **≈ 1.9 ms** | ✅ |

值流單價用今次 session 早前在同一塊板量的：9,600 個值 48.3 ns／值、≥28,800 個值
138.2 ns／值（PSRAM 順序寫）。**結論：配對層換表之後，最極端佈局的一幀由 23 ms
（跌出 50 fps）變成 7 ms（142 fps）；成本重心由配對層搬去效果層的值流生成。**

<a id="7-218"></a>

### 7.218 2026-11-25（Task 7／8 收尾：舊 plan 去 8 條上限；計劃剔號補齊）

**Task 8 Step 5（舊 `nc_px_plan_t` 的 8 條上限）**：唔拆整條舊 path（`nc_px_pair_apply／
apply12／canvas12_to_8` 仍然係 `effect_bench`／`pipe_bench` 的量測基準），而係拿走
上限本身：

```c
typedef struct { uint8_t njobs, skipped; uint16_t px, jobcap; nc_px_job_t *job; } nc_px_plan_t;
esp_err_t nc_px_show_plan(..., nc_px_plan_t *out, nc_px_job_t *jobs, uint16_t jobcap);
```

容量唔夠會計入 `skipped`（明示，唔會靜靜 drop。舊版 `njobs < 8` 直接停，`skipped` 都唔加）。
4 個呼叫點按 mode entry 數提供容量：`nc_test_action`（板上的 prog_bench／bpp 自測）、
`pxShow_test`、`pxMap_bench`、`pxLayout_test`。全套 host 測試綠；EffectPerf 映像建置 OK（33 s）。

**Task 8 Step 7（上板量記憶體）**：SuperMini ＋ EffectPerf 映像、
`python tools/nc4.py --port COM29 status sys`：

| 項目 | 數值 |
|---|---|
| `s_tbl` 靜態大小（`nm --print-size nc_px_asset.c.obj`） | **12 B**（舊版 8,386 B） |
| 開機剩餘 internal（boot log） | **211,615 B**（最大連續 131,072） |
| `h_dma` | **203,827 B** |
| `h_ps` | **2,082,872 B** |

註：free heap 同改前一樣（211,615 B）——BSS 縮細嘅 8,374 B 被 linker 段對齊吸收，
唔會變成 free heap。真正的收益係「唔再有 8.4 KB 常駐 BSS」＋「效果多過 32 個唔會被 drop」。

**計劃書**：Task 1–5 的 28 個步驟已經補勾（實作 2026-11-24 完成並上板驗證，見
`night-report-2026-11-24.md`）；Task 6（可選、chunked DMA）保持未勾；Task 7 Step 5、
Task 8 Step 5／7 全部完成。計劃只剩「Task 6 可選」未做。

<a id="7-219"></a>

### 7.219 2026-11-25（Task 6 改寫：展開＋轉置一次過；host 原型逐 byte 全過）

**為什麼改寫**：原 Task 6 係 chunked DMA，但 §7.199 已證 async 已經重疊（frame ≈
max(encode, 18 ms)），chunk 只降低單次延遲；§7.201 量到 SWAR 轉置只有 1.22×
（22.52 → 18.51 ms），瓶頸係 **gather**（每個 byte index 要由 16 條 lane 各讀 1 B），
唔係移位算術。所以改成 FastLED wave3 的形狀：**每 16 個輸入 byte 直接產生 24 個 u16**
（48 B），唔經每條 lane 的 packed 中間緩衝（16×600 舊路徑要寫＋讀 172.8 KB）。

**新 API**（`nc_pixel_encode.c`／`nc_pixel_core.h`）：

```c
uint32_t nc_px_codec_pack_bus(nc_pixel_codec_t *const codec[], const uint8_t *rgbw,
                              uint32_t px, uint8_t *out, uint32_t lanes, uint32_t bus_width);
```

- 每顆燈對每條 lane 呼叫一次 `nc_px_codec_lane_px()`（抖動狀態照樣逐顆推進）；
- 每個線材 byte 做 8×8 SWAR 轉置，直接逐 tick 寫 bus word（16-bit = little-endian）；
- 唔經 `wave_pack`、唔經 `merge8`、冇 172.8 KB 中間緩衝；只寫 active ticks
  （reset 由呼叫端保持 0，同舊路徑一致）。
- **8-bit／無抖動廣播快路徑**：production 16×600 的 16 條 lane 共用同一份 payload 與
  codec 設定，`lane_px()` 對每條 lane 回同一個 byte ⇒ 只需編一次、把 mask 廣播成
  all／0；有抖動（bits>8 或 mode≠0）才逐 lane 推進＋轉置。

**Host 驗證**（`tools/hosttest/pixel_test`，新舊路徑逐 byte 對拍）：

| 配置 | 結果 |
|---|---|
| 8 lane／8-bit bus／WS2812／bc=3 | 相同 |
| 16 lane／16-bit bus／WS2812／bc=3 | 相同 |
| 16 lane／16-bit bus／WS2812W／12-bit dither／bc=3 | 相同 |
| 12 lane／16-bit bus（高 4 lane 空）／bc=4 | 相同 |
| 16 lane／16-bit bus／bc=8（高速時序） | 相同 |
| 8 lane／8-bit bus／spatial dither／bc=3 | 相同 |

`pixel_test` **360 checks 全過**（另加「全亮→全暗、16-bit 高位 byte 要清 0」的換幀測試）；
`bash tools/hosttest/run_all.sh` **20/20 全綠**。

**順手修一個真 bug（16-bit 高位殘留）**：`i80_encode` 的高位 byte 原本用
`nc_px_codec_pack_merge8()`（OR）。高位 byte 只會 0→1，lane 由亮變暗時會殘留
（16-bit 板會半邊「卡住」）；低位（off=0）與高位（off=1）是不同 byte，用
`merge8_store` 不會互相覆蓋。已改成兩組都用 store；8-bit 路徑行為不變。
呢個必須在 A/B 之前修，否則舊 path 的殘留位會被誤認為新 path 的錯。

**未做（等 16-lane 硬件）**：

- Step 0：現行 async 基線（`frame_us`／`enc_us`／`tx_us`／`inflight`）。
- Step 2：`python3 modules/lab/i80_pack_lab/run_ab.py --port <PORT> --px 9600 --variant 17 --reps 8`
  → `bus_old_us`／`bus_new_us`／`bus_ok`。
- Step 3：快 ≥20% 才接 production；現時 production 仍然係 `wave_pack` + `merge8`
  （唔想未量就換路徑）。

**Host 速度參考（x86，唔可外推）**：600 px × 16 lane、16-bit、bits=8，
舊路徑 0.117 ms → 新路徑 0.043 ms（2.72×，逐 byte 相同）。真機要等 variant 17。

**建置**：EffectPerf（704.2 KB）與 Zero-Show（685.8 KB）都 rc=0。
**Bench 已備好**：`nc_layout_bench.c` variant 17（舊路徑 vs 新 API，同一份 payload、
逐 byte 比對）；host 側 orchestration 在 `modules/lab/i80_pack_lab/run_ab.py`。

<a id="7-220"></a>

### 7.220 2026-11-24（Task 6 上板：24.0 → 6.36 ms（3.77×）；production 已接；修爆棧＋單 lane 回歸）

**板**：ESP32-S3（4 MB flash／2 MB PSRAM，MAC 24:ec:4a:2c:59:60），經 NC4 OTA
（`tools/ota.py`）上 EffectPerf／Matrix-LED-Textkit，毋須 download mode。

**先撞到一個爆棧（已修）**：任何 `0xF077`（連 variant 0）都會 panic 重啟。
decode0 任務 stack 只有 **3,072 B**，而 `on_layoutbench` 在回覆 JSON 由 `j[800]`
加到 `j[1200]` 之後，frame 係 **2,272 B**（objdump `entry a1, 0x8e0`），再加
`snprintf`／layout build／apply 就爆。改成 `static char j[1200]` 後 frame
**1,168 B**（`entry a1, 0x490`），variant 0 即刻正常。教訓：decode handler 的
大緩衝一律 static／heap，唔好放 stack。

**bench A/B（同一塊板、同一份 payload、逐 byte 對拍）**：

| px | 舊路徑 | 新路徑 | 倍數 | bus_ok |
|---|---:|---:|---:|---:|
| 9,600（16×600） | 24,018 µs | **6,365 µs** | **3.77×** | 1 |
| 2,400（16×150） | 4,765 µs | **1,166 µs** | **4.09×** | 1 |

reps=16 重跑：6,365／1,166 µs，同 reps=8 一樣。

**production 接線**（`i80_encode`）：
- 一次過 `nc_px_codec_pack_bus()`；刪走 8 個 packed 中間緩衝（16×600 省 43.2 KB PSRAM）。
- **單 lane／8-bit 專用快路徑**：1 lane 時逐 tick 廣播比舊 `merge8` 慢
  （64 px 實測 **840 µs** vs 舊 357 µs），所以 1 lane 用
  `nc_px_codec_wave_frame()` 的 LUT memcpy；之後 **139–165 µs**（快舊 ~2.2×）。
- 16-bit 高位 byte 的 OR→store 修正保留（§7.219）。

**上板驗證（Matrix、1 lane、8-bit、64 px、tests 映像 `0xF061`）**：

| 項目 | 值 |
|---|---|
| render fps | 50 |
| frames | 1,391 |
| fail | 0 |
| tx_us | 6–18 µs |
| enc_us（pack_bus 廣播） | 840 µs（回歸） |
| enc_us（單 lane 快路徑） | **139–165 µs** |

**仍然未做**：16-lane × 16-bit 實機（冇板）。bench 的 16-lane 數字係同一份 C
在板上跑，但未經真實 16 條線；Step 0 的 async 基線亦未量。

**操作筆記**：
- OTA：`python3 tools/ota.py --port <PORT> <image.bin>`；唔使 BOOT。
  本專案 TinyUSB composite 下 esptool 的自動 reset 無效，要人手 BOOT 才會入
  download mode。
- 換 project 後 `/data/config/tasks.json` 會沿用舊 level（render／pixel=-1）→
  `0x1103 STATUS_SET {"System":{"fs_format":1}}` ＋ REBOOT 重新 seed（會清 `/data`）。

<a id="7-221"></a>

### 7.221 2026-11-24（版本一致性：status／OTA／image 同一個 `PROJECT_VER`；IDF 版本寫法）

**問題（用家指正）**：每次測試的版本字串對不上。

- `status sys.fw` 硬編 **`0.1.2`**；
- OTA `0x2207`／image app descriptor 係 **`197e1e0-dirty`**；
- `tools/ota.py` 的 BEGIN `fw_ver` 又係 **`ota-YYYYMMDD-HHMMSS`**（每次不同）。
- 另外 build dir 會 cache `PROJECT_VER`：同一份 code，EffectPerf image 係
  `197e1e0`、release image 係 `197e1e0-dirty`（configure 時間不同）。

**修正**：

1. `status_put_sys()` 的 `fw` 改用 `esp_app_get_description()->version`
   （即 build 時的 `PROJECT_VER`），移除硬編 `FW_VERSION "0.1.2"`。
2. `tools/ncbuild/env.py` 新增 `project_ver()`（`git describe --tags --always --dirty`）；
   `builder.py` 每次 `idf.py` 都傳 `-DPROJECT_VER=...`，build dir 不會沿用舊值。
3. `tools/ota.py` 預設由 image 的 `esp_app_desc_t`（offset 0x30，32 B）讀 version，
   唔再用 timestamp；可用 `--fw-ver` 明確覆寫。
4. `info`：`status sys.idf` 仍然係 `esp_get_idf_version()`，即 v6.0.3。

**驗證（同一塊板、同一 image）**：

| 來源 | 版本 |
|---|---|
| image app descriptor（`tools/ota.py` 印） | `0c37516-dirty` |
| OTA `0x2207` | `0c37516-dirty` |
| `status sys.fw` | `0c37516-dirty` |
| `status sys.idf` | `v6.0.3` |

**IDF 版本**：`~/esp/esp-idf` 實測 `idf.py --version` = **v6.0.3**（git `76f5dedd`）；
`v6.1.0` tag **不存在**（只有 `v6.1`／`v6.1.1`）。文件已統一：macOS 寫 v6.0.3，
WSL 寫 v6.1／v6.1.1，唔再寫 v6.1.0。若用家想把 macOS 升到 v6.1.x，要另開 Task
（clone／install／rebuild，不能只改文件）。

<a id="7-222"></a>

### 7.222 2026-11-24（6 B 表放 internal vs PSRAM；flatify 成本；Flash 持久化評估）

真機 EffectPerf、9,600 px、0xF077 variant 20／21（min of 5）：

| 佈局 | flatify（internal） | apply（internal） | flatify（PSRAM） | apply（PSRAM） |
|---|---:|---:|---:|---:|
| 500 組（nflat 4,500） | **0.375 ms** | **1.225 ms** | 2.077 ms | 1.746 ms |
| 完全隨機（nflat 9,600） | **14.538 ms** | **3.006 ms** | 19.820 ms | 5.079 ms |

**用語（避免誤會）**：下表 `flatify` 係**建表速度**——**換場時一次性**，唔係每幀；
每幀只用 `apply` 那欄。同一個 mode 播放期間唔會再建表。

**結論**：
1. **flat 表放 internal 才快**：PSRAM 版 apply 慢 42%（500 組）／69%（隨機）；
   同之前的實作量測一致。**唔應該改放 PSRAM**。
2. **flatify 本身係換場一次性成本**：500 組 0.375 ms（可忽略）；**完全隨機 14.5 ms**
   （大過每幀 apply 的 3 ms，但只做一次）。
3. **Flash 半永久化唔值得**：EffectPerf 映像冇 `/data`（write/read = 0 µs，量唔到），
   但用快取實測推算：12.5 KB → 10 ms（≈1.25 MB/s），57.6 KB ≈ **46 ms**；
   比重新 flatify 的 14.5 ms（隨機）慢 3×，比 500 組的 0.375 ms 慢 120×。
   → **每次換場重新 flatify 就好，唔好寫 Flash。**

**pipeline 的 32 條值流**（同場確認）：係**每個 mode** 的**不同效果數**（值流條數），
唔係 mode 數；一個 mode 有 >32 個不同效果時 `nc_pipe_aprog_publish()` 會靜默 return。
最後一個固定上限，待改動態。

<a id="7-223"></a>

### 7.223 2026-11-24（Flash 持久化量測受阻：FAT 被 MSC 鎖住）

用家提出：flat 表可否半永久化存 Flash，換場前用 DMA／預讀取回，避免 14.5 ms 建表？

- 新增量測指令 **0xF07B FLATREAD**（讀 `map/matrix.json` 或 `/flat_bench.bin`，回 `{ok,bytes,us}`）。
- 上板後**讀取回 `err=open`**：`/data` 的 FAT 被 MSC 佔住（上傳／讀取都 `err_busy`），
  連讀都開唔到檔。這是之前已記錄的裝置狀態問題（要斷電重插，或把 `system.json` 的
  `links[].msc` 設 0）。
- **在解鎖之前量唔到真數字**；現有推算：快取 12.5 KB → 10 ms（≈1.25 MB/s），
  57.6 KB ≈ **46 ms**，比重新 flatify 的 14.5 ms 更慢。
- 另外：FAT 讀取走 SPI flash／cache，唔係「DMA 繞過 flash」；播放時大量讀檔會同
  XIP 爭 flash 頻寬，pair 任務亦會被阻塞（50 fps 下 46 ms ≈ 2–3 幀）。
- **結論（待解鎖後覆核）**：預讀仍然慢過重建，維持「換場時 flatify」。

<a id="7-224"></a>

### 7.224 2026-11-25（預讀可行性：57.6 KB 由 PSRAM 搬去 internal = 2.10 ms）

用家指出：預先讀取可以用背景時間，換場時就唔佔 CPU；現場 flatify 會佔 CPU。
呢個角度正確，所以量了「搬表」成本（EffectPerf、0xF077 variant 22）：

| 動作 | 時間 |
|---|---:|
| flatify（隨機、internal） | **14.5 ms**（換場時 CPU） |
| flatify（500 組） | **0.375 ms** |
| **memcpy 57.6 KB PSRAM → internal** | **2.10 ms**（≈27 MB/s） |

即係：如果表已經喺 PSRAM／flash-mmap，換場只需 **memcpy 2.1 ms**，比 flatify 隨機快 7×。

**但要先有「預讀」**：
- FAT 讀取係 CPU＋SPI flash，冇 async DMA 直入 RAM；背景讀 57.6 KB 約 46 ms（推算），
  會同 XIP／effect 爭 flash。
- 更好嘅做法係 **專用 raw partition ＋ `esp_partition_mmap`**：免 FAT、免 CPU 解檔，
  換場 memcpy 2.1 ms（或直接 XIP 用，但每幀讀 flash 會慢）。
- 真實 500 組 layout 的 flatify 只 0.375 ms，預讀只對「完全隨機 ＋ 頻繁切換」有明顯價值。

<a id="7-225"></a>

### 7.225 2026-11-25（可以放幾多張 flat 表？PSRAM／Flash 實測預算）

**實測基準（S3 Zero、9,600 px、1 lane）**：`free_ps = 1,763,092 B`（≈1.68 MB）、
`free_int = 189,767 B`（≈185 KB）、FAT `free = 667,648 B`（≈652 KB，總 852 KB）。

**每張表（6 B／顆）**：

| px | 一張 flat 表 |
|---:|---:|
| 64 | 384 B |
| 2,400 | 14,400 B（14.1 KB） |
| 9,600 | 57,600 B（56.3 KB） |

**可放張數（9,600 px）**：

| 位置 | 預算 | 張數 |
|---|---:|---:|
| PSRAM（保留 256 KB 給其他） | 256 KB | **4** |
| PSRAM（保留 512 KB） | 512 KB | **9** |
| PSRAM（用盡） | 1.68 MB | **30** |
| FAT（全部 free） | 652 KB | **11**（4 KB cluster → 實際約 10） |
| FAT（只用一半） | 326 KB | **5** |
| 專用 raw partition（要重分割） | 1 MB | **18** |

**2,400 px 版本**（14.4 KB／張）：PSRAM 512 KB → **36 張**；FAT 652 KB → **45 張**。

**實務結論**：
- 真正需要「同時存在」的只有 **當前 ＋ 下一張**：2 × 57.6 KB ＝ **115 KB PSRAM**，
  對 1.68 MB 的 free 係 6.5%，完全夠。
- 「所有 mode 都預先放好」：9,600 px 最多 FAT 約 10 張／PSRAM 30 張；
  但每張仍要 46 ms 讀（FAT）或 2.1 ms memcpy，所以張數唔係主要限制，**讀取時間才是**。
- 建議：**雙緩衝（current＋next）放 PSRAM**，切換時 memcpy 入 internal（2.1 ms）；
  要免 FAT 就開 1 MB raw partition（18 張）。

<a id="7-226"></a>

### 7.226 2026-11-25（真實配對地圖的 flatify：0.55 ms，不是 14.5 ms）

用 0xF07D 量**真實 layout**（9600 project、501 組 map、mode `full256` 覆蓋 9,600 px）：

| 指標 | 值 |
|---|---:|
| runs | 1（`full` 一條連續段） |
| nflat | 9,600 |
| flat 表大小 | 57,600 B |
| **flatify** | **537–564 µs（≈0.55 ms）** |

**修正之前的講法**：14.5 ms 係 bench 的「完全隨機 permutation」（9,598 條 1 顆 run）
worst case；**真實配對地圖係一張大表慢慢建立**，run 少而長，flatify 只 0.55 ms
（500 組 bench 亦只 0.375 ms）。所以：

- 換場 flatify **唔係問題**（<1 ms）；
- 真正貴的是 **layout 建立／快取載入**（build 40–137 ms、cache load 10 ms）；
- 「播放時預建下一張」仍然可行，但主要價值在 **預建 layout ＋ flat**（總共約 11 ms），
  唔係避免 14.5 ms；
- 一張 staging 表 57.6 KB 放 PSRAM 可以（current＋next 兩張），唔需要全部 mode 都放。

**下一步設計**：模式下播放時用 idle slice 預建下一個 mode 的 layout＋flat；
切換時 swap／memcpy（2.1 ms），達到「即時切換」。

<a id="7-227"></a>

### 7.227 2026-11-25（極端情況效能下限：隨機 9,600 px 全鏈成本）

用家要求「完全隨機」作為**性能下限**（唔係未來場景）。真機 EffectPerf、9,600 px：

| 階段 | 時間 |
|---|---:|
| layout build（9,598 條 run） | **152.1 ms** |
| flatify（runs → 6 B 表，internal） | **14.5 ms** |
| flatify（PSRAM） | 19.8 ms |
| 每幀 apply（6 B 表、internal） | **3.0 ms** |
| 每幀 apply（行 runs，冇表） | **12.0 ms** |

**切換下限（冇快取）＝ 152.1 ＋ 14.5 ＝ 166.6 ms**，之後每幀 3.0 ms。
（隨機 layout 的表 >32 KB，現行快取會跳過，所以冇「快取載入」可省。）

**分段可行性**：
- **flatify 14.5 ms**：完全可分（線性掃 runs，狀態＝run index／段內 offset／cursor／c）。
- **layout build 152 ms**：可分但複雜（bucket 填充 O(entries) + 合併 O(px)），係主要成本。
- **apply**：每幀必須掃完全部 px，**唔可以跨幀分段**（會撕裂畫面）；只可以在幀內分 chunk 串流。
- 串流來源如果係 FAT：57.6 KB × 50 fps ＝ 2.88 MB/s > FAT 實測 ~1.25 MB/s → 唔可行；
  raw partition／mmap 讀速待量（SPI flash 理論較高，可能 5–8 ms/幀）。

**記憶體**：apply 用 internal 最快；PSRAM 版 5.08 ms/幀仍然 <20 ms，可接受；
所以「一定要 PSRAM」唔成立——internal 預設，PSRAM 只係 staging。

<a id="7-228"></a>

### 7.228 2026-11-25（統一模型：flat 一律 PSRAM；真實 9,600 px 實測）

用家定案：**唔分大小，flat 表一律放 PSRAM**（6 B/px 會隨 px 長大，internal 唔係穩定容量）。

改動：`nc_px_layout_flatify()` 預設 `place_psram = true`；`flatify_place()` 留給量測／例外。
真機（9600 project、501 組 map、mode full256、9,600 px、1 run）：

| 指標 | 值 |
|---|---:|
| flatify | **550 µs** |
| apply（flat in internal） | **3.07 ms** |
| apply（flat in PSRAM） | **5.37 ms**（+2.3 ms／幀，仍然 <20 ms） |

**建表／存 Flash 的結論**：
- **唔應該開機建好全部寫 Flash**：FAT 寫 57.6 KB ≈ 1.2 s 級（12.5 KB→265 ms 推算），
  讀 57.6 KB ≈ 46 ms，比即場 flatify 0.55 ms 慢 80×；仲有磨損同 MSC 鎖問題。
- 需要同時存在嘅只有 **current ＋ next** 兩張：2 × 57.6 KB ＝ 115 KB（PSRAM free 的 6.8%）。
- 切換流程：layout 由快取 10 ms（或 build）＋ flatify 0.55 ms ≈ 11 ms；要 0 ms 就播放時預建下一張。
- map 本身開機已 scan 入 RAM，切換唔需要再讀 map 檔。

<a id="7-229"></a>

### 7.229 2026-11-25（playlist 預建下一張 ＋ swap 換場：246 µs；FAT/MSC 鎖已解）

**實作**：
- pair 常駐兩份 layout＋flat：`layout`（當前）＋ `next_layout`（playlist 下一個）。
- `content_prepare_next()`：播放時按 `registry.list` 次序預建（layout 快取／build ＋ flatify PSRAM）。
- `content_swap_next()`：切換只 swap layout／assets 指針，唔重建。
- 0xF079 加 `mode／show_nlist／next／next_ready／next_us／next_why`。
- Kconfig `NETCORE_USB_MSC_FORCE_OFF`（recovery：唔交碟，解 FAT 鎖）。

**真機（9,600 px、4 個 mode）**：

| 動作 | 時間 |
|---|---:|
| 預建下一張（g500，500 runs） | **19.7 ms** |
| 預建下一張（full9600，1 run） | **12.2 ms** |
| **切換（swap）** | **246 µs**（原本 rebuild 40–150 ms） |
| 每幀 apply（PSRAM flat） | 5.43 ms、fps 49.7–50.7 |

**FAT 被 MSC 鎖**：`system.json` 的 `nc4.links[].msc` 原為 1；用 recovery build
（FORCE_OFF）解鎖後上傳修正 config（`msc:0`），再回復正常映像；現時 `status storage`
= `mode:"app"、app_ready:1`，上傳／刪檔正常。

**注意**：device 上殘留舊 mode（id 撞）會令 playlist 的下一格載入失敗；已清走並重上
9600 內容；正式 Zero-Show 只有 1 個 mode，所以 next 為空（正常）。

<a id="7-230"></a>

### 7.230 2026-11-25（pipeline 去固定 32：40 個效果 mode 真機驗證）

`nc_pipeline.h` 的固定陣列（`nv[32]`／`aprog[32]`，3 份 ≈52 KB）改成
**按 naprog 配置／倍增**（PSRAM），frame 只傳 view 指標；effect 的 wave 指標陣列同樣動態。
冇再引用 `NC_PIPE_APROG_MAX`。

真機（9,600 px、43 個效果、mode `many40` 用 40 個不同效果）：

| 指標 | 值 |
|---|---:|
| jobs／runs／naprog | 40／40／**40** |
| effect frames | 627（有出幀） |
| fps | 49.9 |
| pair apply | 4.36 ms |
| 預建下一張 full9600 | 12.2–13.4 ms |
| 切換 full9600 | swap（jobs=1、next 已預建） |

之前 >32 會 `publish` 靜默 return（唔出 frame）；現在 40 個正常。

<a id="7-231"></a>

### 7.231 2026-11-25（flat chunk 預取：lab 有效、production 未見增益；Kconfig 預設關）

- 新增 `nc_px_layout_apply_range()`（6 B 表分段套用）＋ host 測試 [13] 逐 byte 對拍。
- pair 加 `NETCORE_PIXEL_APPLY_PIPE`（3 × 8 KB internal chunk、core0 worker memcpy，
  pair 只讀 internal；預設 **n**）。
- **bench（EffectPerf variant 23，9,600 px）**：

| 佈局 | direct PSRAM | internal | pipe 4 KB | pipe 8 KB | pipe 16 KB |
|---|---:|---:|---:|---:|---:|
| 500 組（4,500 顆） | 1,602 µs | 1,057 µs | 1,528 | 2,388 | **1,455** |
| 1 條 run（4,800 顆） | 5,027 µs | 2,653 µs | **1,587** | 2,526 | 1,638 |

- **production（9600、mode full256、9,600 px）**：`pipe=1、pipe_ok 540、pipe_fail 0`，
  但 apply 仍然 **4.99 ms**（同 direct 5.37 差不多），未達 bench 的 1.6 ms。
  懷疑 worker（core0）同 effect 爭 core／PSRAM 頻寬，或 chunk 邊界效應；
  已保留 Kconfig（預設關），未有 production 收益前不啟用。
- `flat_err`（layout + 0xF079）已加：6 B 表建唔到會 log 原因，唔再靜默降級。

<a id="7-232"></a>

### 7.232 2026-11-25（apply 優化實驗：RGB 專用／pipe core／值流 internal 全部無效）

真機 9600、mode full256（9,600 px、1 run、RGB、6 B 表 PSRAM），每項獨立量測：

| 實驗 | apply | 對照 |
|---|---:|---:|
| 基準（direct PSRAM） | 4,991–5,388 µs | — |
| uniform-RGB 專用內圈（去掉 switch） | 5,005 µs | **無增益** |
| pipe core0、8 KB chunk（ok 620、fail 0） | 5,422 µs | **無增益** |
| pipe core1、16 KB chunk | 5,422 µs | **無增益** |
| 值流 pool 放 internal（≤48 KB/塊） | 5,388 µs | **無增益**（many40 4,699） |

**解讀**：
- bench 的 pipe 1.6 ms（4,800 顆、vals 可能 internal）唔可以直接類比 production；
- production 5.4 ms ≈ 0.56 µs/px，主要係「flat 57.6 KB PSRAM 讀 + 值流 57.6 KB 讀 +
  環 38.4 KB PSRAM 寫」的合成成本，唔係 switch／單一指標；
- 5.4 ms ＝ 20 ms 預算的 27%，仍然可接受。

**保留的改動**：
- `flat_uniform`＋RGB 專用內圈（混合表照行通用路徑；無害）；
- 值流 pool：每塊 ≤48 KB 放 internal（平衡 SRAM／PSRAM，省 PSRAM；冇速度壞處）；
- pipe（`NETCORE_PIXEL_APPLY_PIPE`）預設關，只留 lab。

**下一個值得試**（未做）：uniform RGB 用 **4 B 表**（dst16＋src16，write/aprog 由 layout
統一）→ 讀取 57.6 → 38.4 KB；或量 cache miss／PSRAM 頻寬再決定。

<a id="7-233"></a>

### 7.233 2026-11-25（4 B 表 bench 潛力大；production 接線後板 USB 消失 → 已回退）

**bench（EffectPerf variant 24）**：uniform RGB、單 aprog 的 4 B 表（dst16＋src16）：

| 佈局 | 6 B（direct PSRAM） | 4 B | 比例 |
|---|---:|---:|---:|
| 500 組（4,500 顆） | 1,602 µs | **777 µs** | 2.06× |
| 1 條 run（4,800 顆） | 5,027 µs | **923 µs** | 5.45× |

→ 4 B 表值得做，但**production 接線後出事**：上板（9600、full256）後
`/dev/cu.usbmodem*` 完全消失（OS 層都冇 USB device），懷疑 app 喺 USB 初始化前
panic／卡住。因為冇 CDC 就冇 OTA，**要斷電重插；如果仍然冇 port，就要 BOOT＋插電
入 download mode，再用安全映像 flash**。

**處理**：
- 已把 production 的 4 B 表改動 **回退**（`nc_px_layout`／header／host test），
  repo 回到已驗證狀態；只保留 bench variant 24（EffectPerf 用）。
- 已重建安全映像：`artifacts/ESP32-S3-Zero.bin`（Zero-Show，64 px）。
- 板上前一次上傳的內容係 9600 測試集；恢復後要重新上傳 Zero-Show 內容。

**教訓**：新增表格式一定要先喺 EffectPerf／lab 驗證完整 boot，再入 production；
今次係直接上 9600 production，出事後冇遠端 recovery。

<a id="7-234"></a>

### 7.234 2026-11-25（零件時間圖＋FPS 穩定度工具）

- 新增 `tools/pixel_parts_time_fig.py` → `docs/assets/pixel-pairing/parts-time.png`：
  每幀 20 ms 預算、16×600 線路 18 ms vs encode 6.4 ms、一次性成本（cache 10 ms／
  build 40–152 ms／flatify 0.55–14.5 ms／預建 12 ms／swap 246 µs）、記憶體佔用。
- **FPS 穩定度**：render loop 逐幀記錄 dt（µs），統計 n／avg／sd／min／max／bad
  （|dt-target| > 20%），1 ms histogram（0–63 ms）；0xF081 讀、payload 1 清零。
- 工具 `tools/fps_trace.py`：輪詢 0xF081，印 target／avg／sd／max／bad／hist top，
  判 STABLE／BORDERLINE／UNSTABLE；可出 CSV 同 PNG（histogram＋fps 時間線）。
- **未上板驗證**：板嘅 USB 仍未返（見 §7.233），tool 只做過語法／編譯檢查。

<a id="7-235"></a>

### 7.235 2026-11-25（時間銀行：deadline 時鐘＋slack，吸收臨時尖峰）

用家要求：「空閒時儲起多餘時間（有上限），尖峰時釋放，之後再補回；平時要追得準」。

- 新模組 `nc_fps_clock`（純 C，可 host 測試）：deadline 固定在 grid；早完成 → 存
  `slack`（上限 Kconfig `NETCORE_PIXEL_SLACK_MS`，預設 50 ms）；遲到 → 先花 slack，
  deadline 留 grid（下一輪縮短等待追返）；存款不足 → `overrun`，deadline 重設
  `now + period`（唔爆追）。
- render 節拍由「固定週期 timer」改成「一次性 timer ＋ deadline 時鐘」。
- 0xF081 新增 `slack_us／catchup／overrun`；`fps_trace.py` 會顯示。
- Host 測試 `fpsclock_test`（5 組情境）＋全套測試 **全部通過**。
- **未上板**：板 USB 仍未返（§7.233）。

<a id="7-236"></a>

### 7.236 2026-11-25（修正：timer 仍然係設定週期；slack 只做緩衝／判定）

- 依用家指示：節拍**仍然係 `esp_timer_start_periodic(frame_interval_ms)`**，
  唔再用一次性 timer＋deadline 追趕；時間緩衝唔會改週期。
- slack 的用途改為「吸收判定＋指標」：早完成存入（上限 `NETCORE_PIXEL_SLACK_MS`，
  預設 50 ms，**初始就滿**）；遲到由緩衝吸收 → `catchup`；吸收唔到 → `overrun`。
- 0xF081 顯示 `slack_us／catchup／overrun`；`fps_drift.py` 可重複量 ppm，
  換算兩塊 ESP 的建議強制同步間隔。
- Host tests 全綠（含 `fpsclock_test` 5 組）；Zero-Show 建置成功。
- **未上板**：板 USB 仍未返（§7.233）。

<a id="7-237"></a>

### 7.237 2026-11-24（driver 層定案：硬件先、driver 後；LED 真係由 JSON 生效）

**起點**：`ports/hardware/S3/ESP32-S3-SuperMini/drivers.json`（未 track）—— 檔名多一個 `s`、
內容係舊專案 `slave/config.json` 的 flat 寫法（SPI／I2C／UART／PIN／I80 全部帶 GPIO）。

| 問題 | 事實 |
|---|---|
| 檔名 | 工具鏈只認 `driver.json`（`firmware/main/CMakeLists.txt`、`tools/board.py`）→ 成個檔 0 讀者 |
| 分層 | 硬件段落（PIN／SPI／I2C／I80／UART）寫入 driver 層 → 腳位有兩個出處，其中一個永遠係死資料 |
| schema | 舊 `GPIO:{spi:-1}` 寫法；新規矩係 `bus:{type,index}` ＋ `profile` |
| 空轉段 | `RMT`／`PARLIO`／`IMU` 在 firmware／`ports/_chips/` 都唔存在 |
| 真相 | LED lane 一直只係 Kconfig（`CONFIG_NETCORE_PIXEL_I80_*`）；`wiring.json` 的 I80 段得個註解 |

**定案**：driver 層**唔准寫腳位**；硬件先（`wiring.json`）→ `driver.json` 用 `bus` 引用 →
`tools/ncportgen.py` 併埋生成 `nc_led_cfg_t` → render 讀 struct（零 JSON 解析）。

**改動**：

| 檔案 | 做乜 |
|---|---|
| `firmware/components/sys/config/include/nc_cfg_types.h` | 新 `nc_led_cfg_t`（backend／bus／lanes／px／fmt／pins／timing）＋ `nc_led_backend_t` |
| `nc_cfg.h`／`nc_cfg_defaults.c` | `nc_cfg_defaults_led()`；`nc_port_led()` 用 weak（host test 冇生成檔回 NULL） |
| `tools/ncportgen.py` | 讀 `driver.json` 的 `LED`；由 `wiring.json` 的 `I80`／`SPI` 解析腳位；驗 schema（pins／lanes≤width／px／format↔order／timing）；`--project` 判斷「project 覆寫 pixel → board LED 讓位」 |
| `nc_render_task.c` | 三態：冇宣告→Kconfig；`enable=0`→只留 mock；`enable=1`→JSON 決定 backend／px／format／timing／pins。`MOCK_ONLY` 永遠贏 |
| `firmware/main/CMakeLists.txt` | ncportgen 傳 `--project`；project `sdkconfig.defaults` 加入生成物依賴 |
| `tools/board.py` | 守門：`drivers.json` 手誤、driver 層硬件段、`GPIO`（USB／`xsmt`／舊單線段例外）、`bus` 指唔到、LED schema、與 sdkconfig 的 `PIXEL_I80_*` 對帳、後端未編入 Kconfig |
| `ports/.../ESP32-S3-Matrix`、`.../ESP32-S3-Zero` | 腳位搬入 `wiring.json` 的 `I80`；`driver.json` 的 `LED` 改新 schema（值與 Kconfig 逐項相同） |
| `ports/.../ESP32-S3-SuperMini` | 刪 `drivers.json`；新 `driver.json`（全 `enable=0`，示範 schema；外接燈具仍然係 project sdkconfig） |

**行為不變的證明**：Matrix（`14,38,…`）同 Zero（`1,38,…`）的 pins／px（64）／format／lanes
與 Kconfig 逐項相同；`Zero-Show2400`／`Zero-Show9600`／`SuperMini-LED-Textkit` 的 project
覆寫了 `CONFIG_NETCORE_PIXEL_*` → `ncportgen` 生成的 `s_led.present = false` → render 完全
走舊路徑（`board.py check` 會 warn 講明邊個贏）。

**驗證**：`board.py check` 0 error；`tools/hosttest/portgen_test/test_led_schema.py` 24 項
（§7.238 加咗 I80／SPI 檢查之後係 34 項）
全過（codegen、讓位、壞 schema 要 build 失敗、分層守門、Kconfig 對帳）；`nc_port.c`
用 IDF 的 xtensa gcc 真編譯。

**未做**：`rmt`／`parlio` 後端（schema 已收，寫了會大聲報錯並跳過該 lane）；
project 層 `driver.json`（外接燈具目前只能經 project sdkconfig；下一步可以收成同一份 schema）。

<a id="7-238"></a>

### 7.238 2026-11-24（修正 §7.237：I80／SPI 型別化入 hardware.json，driver 層只剩裝置參數）

**使用者指正**：「我們不是已經有 `/data/config/hardware.json` 來處理硬件的初始化嗎？」
查證：`nc_cfg_apply_hardware()` 只有 `apply_eth / apply_sdio / apply_pin / apply_pwm /
apply_uart`；`root_keys` 有 `I80` 所以唔會計 unknown，但**冇 `apply_i80`**
→ `/data/config/hardware.json` 的 `I80.data/wr/cs` 改了**完全冇效果、連 warning 都冇**。
§7.237 把腳位生成入 `nc_led_cfg_t.pins[]`，等於繞過這個正路入口，而且多開一個出處。

**改法（照舊專案原有形狀，唔發明新欄位）**：

| 層 | 內容 |
|---|---|
| `wiring.json` → `nc_hardware_cfg_t.i80[]` | `{data[], wr, dc, cs, freq}`；**`bus_width` 由 `len(data)` 推出**（8／16），唔另設欄位；`dc` 是 esp_lcd 必要（舊專案 LCD 由 `PIN` 的 `tft_dc` 給） |
| 同樣 `SPI` → `nc_hardware_cfg_t.spi[]` | `{baud, phase, polarity, sck, mosi, miso}`；時脈式燈鏈（WS2801／APA102）用 |
| `/data/config/hardware.json` | 同一段，開機時由 `apply_i80()`／`apply_spi()` 覆蓋 → **改腳位唔使重 build** |
| `driver.json` 的 `LED` | 只剩 `backend／bus index／lanes／px／format／timing`（`pins[]`／`bus_width` 已刪） |
| `render` | 腳位由 `nc_cfg_hardware()->i80[led.bus]`／`spi[led.bus]` 取；Kconfig 仍然係 fallback |

**驗證**：`board.py check` 0 error；`test_led_schema.py` 34 項全過（§7.239 之後 38 項；含「driver 層冇再寫
pins」、「bus_width 由 data 長度推出」、「nc_cfg_load.c 有 apply_i80 且被呼叫」）；
9 塊板的 `nc_port.c` 全部生成成功；Matrix／Zero／SuperMini／P4-ETH 的 `nc_port.c`、
`nc_render_task.c`、`nc_cfg_load.c`、`nc_cfg_defaults.c` 全部用 IDF 的 xtensa gcc 編過
（-Werror）。**未跑完整 `make.py build`**：本機 sandbox 擋住 WSL（`Wsl/E_ACCESSDENIED`），
要在平日的 shell 跑一次 `python3 make.py build ESP32-S3-Matrix --fresh`。

**副作用（已處理）**：`ncportgen` 對 enable=1 但 `data` 唔係 8／16 支（或 SPI 未填
sck／mosi）的條目由「靜靜跳過」改成 **build 失敗** —— 否則 `driver.json` 的
`bus.index` 會同 `i80[]`／`spi[]` 的 index 錯位。

**遷移注意（上板前睇）**：舊裝置的 `/data/config/hardware.json` 種子是在 I80 還「未生效」
的年代寫的（`I80.enable=0`、`list:[]`）。新 firmware 會把那個 `enable=0` 當成**用戶明確
關閉** → `n_i80=0` → 燈鏈拿不到腳位。要用 **full flash**（`make.py flash … --full`）重新
seed 一次，或者手動把該檔的 I80 段改成新種子的內容。

<a id="7-239"></a>

### 7.239 2026-11-25（第一次在 WSL 真跑：抓到兩個缺陷 —— 讓位次序、產物側錄編碼）

之前只做得到「逐檔 xtensa 編譯」，今次在 **WSL Ubuntu 24.04 / IDF v6.0.3** 真跑
host test 同 build，抓到兩個真缺陷：

1. **讓位要贏過 `enable=0`**：SuperMini 的 board `LED` 是 `enable=0`，textkit project
   用 sdkconfig 開 6 條鏈。`ncportgen` 原本先判「enable=0 → present=true, enable=false」，
   令 render 當成「明確唔用燈」→ 只留 mock lane，**textkit 唔會點燈**。
   改成：project 覆寫 pixel 時，board 段**一律讓位**（`present=false` → render 用 Kconfig），
   唔理 board 段係 enabled 抑或 disabled。`test_led_schema` 加 4 項（現 **38 項**）。
2. **產物側錄 JSON 用了本機編碼**：`tools/ncbuild/artifacts.py` 的 `read_text()`／
   `write_text()` 冇指定 encoding —— Windows（cp950）寫的中文 `note`，WSL（UTF-8）讀就
   `UnicodeDecodeError`，而且係**建置成功之後**才爆在 `previous_size()`。
   改成寫入一律 UTF-8（LF），讀取逐個編碼試（UTF-8 → 本機 → cp950），舊檔仍然讀得返
   （`make.py outputs` 現在列得出 2026-11-23 那兩顆）。

**驗證（WSL，20 核）**：

| 項目 | 結果 |
|---|---|
| `bash tools/hosttest/run_all.sh` | **21/21 OK**（20 支＋上游新加的 `fpsclock_test`） |
| `make.py build ESP32-S3-Matrix --fresh` | 建置完成 **666.4 KB**（89 s） |
| `make.py build ESP32-S3-SuperMini --project …-LED-Textkit` | 建置完成 **666.6 KB** |
| 生成物（真 build 的 nc_port.c） | Matrix `.n_i80=1`（data／wr／dc 來自 wiring）；textkit `s_led = { .present = false }` ＋讓位註解 |
| 修正後重跑 build | 冇 traceback；`previous_size()` 正常顯示 `+0 B`／`-445312 B` |

註：WSL 的 git `core.autocrlf` 未設（Windows 是 `true`），所以在 WSL 看 `git diff` 會見到
全部檔案「已修改」——那是 CRLF/LF 假象（`--ignore-cr-at-eol` 之後 0 差異）。**唔好喺 WSL commit**。

<a id="7-240"></a>

### 7.240 2026-11-25（WSL 的 ESP-IDF 由 v6.0.3 升到 v6.1.1；6.1.1 建置驗證）

**環境**：WSL Ubuntu 24.04.1（WSL2、20 核、15.6 GB）。升級前 `~/esp/esp-idf` = v6.0.3
（commit `76f5dedd`）。repo 自己的 `.idf/esp-idf`（Windows）本身已經係 v6.1.1
（`051e4c4e`），所以今次係把 WSL 那邊對齊。

**做法**（shallow clone，所以用 tag 深度抓，唔重 clone）：

```bash
cd ~/esp/esp-idf
git fetch --depth=1 origin refs/tags/v6.1.1:refs/tags/v6.1.1
git checkout -f v6.1.1
git submodule update --init --recursive --depth 1
./install.sh esp32c3,esp32p4,esp32s3,esp32c6
. ./export.sh && idf.py --version     # → ESP-IDF v6.1.1
```

工具鏈**冇重新下載**：`~/.espressif` 本身已經有 6.1 需要的 `esp-15.2.0_20251204` 同
`python_env/idf6.1_py3.12_env`，所以 `install.sh` 只係核對。

**回退**（記錄用）：`git -C ~/esp/esp-idf checkout 76f5dedd && git submodule update --init --recursive`。

**6.1.1 建置驗證**（真 build，唔係只編譯；數字係 A/B 對照，見下面）：

| 板 | IDF 6.0.3 | IDF 6.1.1 | 差 |
|---|---|---|---|
| ESP32-S3-Matrix | 682,432 B（666.4 KB） | **692,016 B（675.8 KB）** | **+9,584 B** |
| ESP32-P4-ETH | 1,044,160 B（1019.7 KB） | **1,068,848 B（1043.8 KB）** | **+24,688 B** |

- 建置時間視負載：Matrix 81–129 s、P4-ETH 181–195 s（唔係固定值）。
- **6.1.1 的 size 可重現**：兩次獨立 `--fresh` 建置都係 692,016／1,068,848 B；
  sha256 會唔同（`PROJECT_VER`＝`git describe --dirty` 會嵌入 image，dirty 狀態一變就變）。
- ⚠ **更正**：本節初版寫 P4-ETH 差 `+30,992 B`，嗰個係 `previous_size()` 對住**更舊的
  產物**（唔係 6.0.3 那顆），唔係乾淨的 A/B。下面的對照方法才是準的。
- `make.py doctor`：`ESP-IDF /home/user/esp/esp-idf (v6.1.1)`、`idf.py ESP-IDF v6.1.1`、`esptool v5.7.0`
- build log **冇 deprecation**；只剩兩個本來就有的 warning（`nc4_line_net.c` 的
  `ws_producer`／`s_ws_http` unused；vendor `esp_hosted` 的 `start_req` unused）

**A/B 對照方法（可重現）**：同一份 code、同一部 WSL、兩個 IDF tag 各 `--fresh` 建一次，
量 `artifacts/build/<chip>_<board>/esp_net_core.bin` 的 byte 數：

```bash
cd ~/esp/esp-idf && git checkout -f 76f5dedd && git submodule update --init --recursive
IDF_PATH=~/esp/esp-idf python3 make.py build ESP32-S3-Matrix --fresh
IDF_PATH=~/esp/esp-idf python3 make.py build ESP32-P4-ETH    --fresh
# 記 size；再 git checkout -f v6.1.1、重複，兩邊相減
```

**6.1 的 breaking changes 對本專案的影響（逐項查過）**：

| 6.1 breaking change | 本專案 |
|---|---|
| MQTT 移去 component manager | 冇用 `esp_mqtt`／`mqtt_client` |
| 周邊 public header 移除 FreeRTOS 依賴 | 兩個 S3／P4 build 都過 |
| GPIO 巨集改名／移除（`MAX_PAD_GPIO_NUM` 等） | 冇用 |
| LCD 色彩 API 改 FourCC（取代 `bits_per_pixel`） | 專案冇用 `bits_per_pixel` |
| SPI 唔再收 `ESP_INTR_FLAG_SHARED` | 冇用 |
| `soc/uart_channel.h` 移除 | 冇 include |
| **ESP32-P4 預設 revision 改成 v3.0** | 已經有 `ports/_profiles/p4-rev3.defaults`／`p4-pre-rev3.defaults`；舊板要 `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y` |
| MbedTLS PSA 持久金鑰格式改 | 專案冇用 PSA 持久金鑰（NVS 只存設定） |

註：**macOS 那邊仍然是 v6.0.3**（AGENTS.md §0.5 寫的環境）。兩邊版本唔同，記錄量測時要
寫清楚用邊個。

<a id="7-241"></a>

### 7.241 2026-11-25（任務整合：component 改名 `pixel_effect_task`；畫波／推送拆兩個 loop；抖動併入配對定案）

**決策（用家 2026-11-25）**：`pixel_task`（8×8 引擎＋dither＋emit）唔再擴充；新管線係
**effect → pair（抖動併入）→ wave（畫波）→ push（推送）**，同一個系列
`components/tasks/pixel_effect_task/`。

**抖動放邊一步（圖：`artifacts/dither-vs-pair-order.png`）**：

| 次序 | 9,600 px 代價 | 判斷 |
|---|---:|---|
| A 抖動先 → 配對 | 多 28.8 KB frame、多 57.6 KB 流量、**+3.4 ms** | 可行但貴 |
| B 配對先 → 抖動 | 環要 8 B/px（76.8 KB×5 格）、多一次全掃、**~12 ms** | 唔可行 |
| **C 配對內圈（現況 `apply_dither`／`apply4`）** | **5.4 ms、零中間 buffer** | **定案** |

→ 抖動唔係獨立一步，係「配對寫入那一刻的函數」；要獨立任務就只出 phase／offset。

**改動**：

| 檔案 | 做乜 |
|---|---|
| `firmware/CMakeLists.txt` | `EXTRA_COMPONENT_DIRS` 由 `tasks/pipeline_task` 改 `tasks/pixel_effect_task` |
| `tasks/pixel_effect_task/` | component 改名；`nc_effect_task.c`→`nc_px_effect_task.c`、`nc_pair_task.c`→`nc_px_pair_task.c`、`nc_pipe_stats.c`→`nc_px_pipe_stats.c` |
| 任務名 | **暫時保留 `effect`／`pair`**（`tasks.json` 兼容）；component／檔名前綴標明同一系列，改名連 config 一次過搬留待下一步 |
| `tasks/render_task/nc_render_task.c` | 新增 `CONFIG_NETCORE_PX_SPLIT_PUSH`：開啟時 render 任務多一個 `push` loop；wave→push 用 8 格「格索引」隊列（唔 copy）；隊列滿明示 `fail++` 並還格 |
| `firmware/main/Kconfig.projbuild` | `NETCORE_PX_SPLIT_PUSH`（default n；未上板驗證前唔開） |
| `ports/project/S3/ESP32-S3-Zero-Show2400/sdkconfig.defaults` | trial 開啟 split（mock 後端先驗編譯／排程） |

**驗證（WSL，idf=v6.1.1）**：

| 項目 | 結果 |
|---|---|
| `bash tools/hosttest/run_all.sh` | **21/21 OK** |
| `make.py build ESP32-S3-Matrix --project …-Show`（split off） | 建置完成 **704.5 KB**（+0 B vs 上一顆）|
| `make.py build ESP32-S3-Zero --project …-Show2400 --fresh`（split on） | 建置完成 **704.8 KB** |

**未做**：① `pixel_task` 真正退役（Textkit 冇 `/data/pixel`，要靠 8×8 engine 或 effects.json）；
② 任務名改 `px_*` 連 `tasks.json`／`nc_task.c` alias 一齊遷移；③ 分核（暫時全部 `NC_CORE_ANY`）；
④ 上板量 `0xF081`／`0xF071`（split 前後）。

<a id="7-242"></a>

### 7.242 2026-11-25（pixel 四層四任務正式落地：pixel_effect／pair／wave／render；舊 pixel_task 退役）

> **2026-11-25 更正**：用家指出 ① `render` 係公用輸出層，唔應該叫 `pixel_render_task`；
> ② 畫波要獨立 component（之前同 render 迫在同一個 component，只見到三個）。
> 現行版本見 §7.243；本節保留為第一個 commit（8e2f03f）的歷史。

**決策（用家 2026-11-25）**：pixel 管線要「流程化存在」，四層各自係一個具體任務，
名字用簡單直覺的 `pixel_*_task`；舊 `pixel`（8×8 內建六效果）**直接退役**（嗰啲只係測試）。

| 層 | 任務名 | 角色 | order | core |
|---|---|---|---:|---|
| 1 | `pixel_effect_task` | 只 evaluate program → 12-bit 值流（雙 pool＋ack） | 22 | 0 |
| 2 | `pixel_paint_task` | 抖動＋配對（layout runs）→ write → white mix → prd 環 | 21 | 1 |
| 3 | `pixel_encode_task` | 環 → codec → 後端 DMA 槽（只傳格索引，唔 copy） | 11 | 1 |
| 4 | `pixel_render_task` | DMA 完成還格 → submit → I80；環／lane／節拍的主人 | 10 | 1 |

**改動**：

| 檔案／目錄 | 做乜 |
|---|---|
| `tasks/pixel_effect_task/` | 只留 effect＋pipe stats＋`nc_pipeline.h`；任務名 `effect` → `pixel_effect_task` |
| `tasks/pixel_paint_task/`（新 component） | pair 由 pixel_effect_task 拆出；任務名 `pair` → `pixel_paint_task` |
| `tasks/render_task/` → `tasks/pixel_render_task/` | wave／push 由「同一任務兩個 loop」升格成兩個任務；`CONFIG_NETCORE_PX_SPLIT_PUSH` 移除（永遠分開） |
| `tasks/pixel_task/` | **刪除**（舊 8×8 內建效果生產者） |
| `nc_task.c` | 新增 alias 鏈：`pixel_effect_task→effect→content→show`、`pixel_paint_task→pair→content→show`、`pixel_encode_task/pixel_render_task→render`；舊 `/data` config OTA 後仍然生效 |
| `firmware/CMakeLists.txt`／`main`／`test_action` | component 清單與依賴跟住改 |
| 8 個 project 的 `tasks.json` | 全部改新名；Matrix／Textkit／SuperMini 只留輸出層；EffectPerf 輸出層 level=-1 |

**wave → push 的實作**：8 格「格索引」隊列（`px_ready_t`），唔 copy 像素；wave 先確認
隊列有位才 acquire（避免 encode 後 release 環格會令後端 DMA 槽永久洩漏）；push loop
每次先 `reclaim`（DMA 完成才 release 環格）再 submit。隊列滿／submit 失敗都明示
`fail++` 並還格，唔靜默丟。

**驗證（macOS，idf=v6.1.1＝三個環境已統一；未上板）**：

| 項目 | 結果 |
|---|---|
| `bash tools/hosttest/run_all.sh` | **21/21 OK**（另加 task_test 兩個 alias case） |
| `make.py build ESP32-S3-Matrix --project …-Show --fresh` | **705.3 KB**（0xb0510） |
| `make.py build ESP32-S3-Zero --project …-Show2400` | **705.3 KB**（0xb0540，mock／PSRAM／四任務常開） |
| `make.py build ESP32-S3-Matrix --project …-LED-Textkit` | **665.0 KB**（0xa6400；−7,536 B，舊 pixel_task 移除） |
| `make.py build ESP32-S3-Matrix --project …-EffectPerf` | **715.4 KB**（0xb2d80；輸出層 level=-1、effect_bench 照跑） |

**已知取捨**：

- Matrix／Matrix-LED-Textkit／SuperMini-LED-Textkit 現在**只有輸出層、冇生產者**（舊
  `pixel_task` 已退役）；環係空，燈唔會更新。要效果就要用 Show 管線＋`/data/pixel` 資產。
- 舊 `0xF060 MATRIX` 仍然編譯，但引擎冇人 bind（`nc_px_engine_json` 會回 `ready:0`），
  只可以讀／寫設定，唔會再生產畫面；內建效果 registry 亦冇任務登記。
- 未上板：四任務的實際排程、`0xF061`（wave＋push 合併 stats）、split 前後差異全部未量。
- `pixel_render_task` 的 loop 只叫 `push`（submit／reclaim）；環同定時器仍在它的
  `on_start` 建立，所以 config 關掉佢會連 wave 都停（預期）。

<a id="7-243"></a>

### 7.243 2026-11-25（更正：畫波獨立 `pixel_encode_task` component；render 改回公用 `render_task`）

**用家回饋**：只見到三個任務（component 層面），而且 `pixel_render_task` 唔應該入 pixel
系列——render 係公用輸出層，其他子系統（LCD 等）都會用。

| 層 | 現行任務 | component | 說明 |
|---|---|---|---|
| 1 | `pixel_effect_task` | `tasks/pixel_effect_task/` | 只算效果值 |
| 2 | `pixel_paint_task` | `tasks/pixel_paint_task/` | 抖動＋配對 |
| 3 | `pixel_encode_task` | `tasks/pixel_encode_task/`（新） | 編碼（硬件格式）；只擁有 loop／節拍／生命週期 |
| 4 | `render` | `tasks/render_task/`（公用） | 推送／渲染；環／lane／後端／節拍的主人 |

**改動**：

- `pixel_render_task` component 改回 `render_task`，任務名 `render`；佢唔再有 pixel 前綴。
- 新增 `components/tasks/pixel_encode_task/`：`pixel_encode_task` 係獨立任務（order 11），
  經 `nc_render_encode_ready()`／`nc_render_encode_wait()`／`nc_render_encode_tick()` 叫
  render 做 acquire＋encode＋入隊；render 仍然擁有環／lane／後端／timer。
- `tasks.json`：`pixel_render_task` → `render`；其餘三個不變（共四條）。
- alias：`pixel_encode_task → render`（舊 config 只有 render 一條）；
  `render` 自己直接對名，唔使 alias。
- CMake：`render_task` 由 main／test_action／pair 直接依賴；`pixel_encode_task` 依賴
  `render_task`。

**驗證（macOS，idf=v6.1.1；未上板）**：

| 項目 | 結果 |
|---|---|
| `bash tools/hosttest/run_all.sh` | **21/21 OK** |
| Matrix-Show | 705.3 KB（`0xb0560`） |
| Matrix-LED-Textkit | 665.0 KB（`0xa6430`） |
| Zero-Show2400 | 705.4 KB（`0xb05b0`） |
| EffectPerf | 715.4 KB（`0xb2db0`） |
| tests 映像（Zero-Show） | 871.8 KB（`0xd9f30`，test_action 依賴 `render_task`） |
| ELF 任務名 | `pixel_effect_task`／`pixel_paint_task`／`pixel_encode_task`／`render`（冇 `pixel_render_task`） |

**核心配置**：四條任務各自有 `tasks.json` 的 `level`／`affinity`，用家可以自行分配
core（例如 effect core0、pair／wave／render core1，或再拆）。

<a id="7-244"></a>

### 7.244 2026-11-25（`pixel_wave_task` → `pixel_encode_task`；後端支援矩陣：I80／SPI 已實作，RMT／PARLIO 待做）

**用家回饋**：`wave` 這個名字容易引人誤解；同一個任務要支援多種硬件的「波」——
P4 的 PARLIO（並行訊號輸出）同 C 系列（C3/C6）的 RMT。

**改名**：

| 舊 | 新 |
|---|---|
| `pixel_wave_task`（component／任務） | **`pixel_encode_task`** |
| loop `wave` | loop `encode` |
| `nc_render_wave_ready/wait/tick` | **`nc_render_encode_ready/wait/tick`** |
| `tasks/pixel_wave_task/` | `tasks/pixel_encode_task/`（`nc_px_encode_task.c`） |

為什麼叫 encode：同一層要出 I80／SPI 的 bus word、RMT 的 symbol、PARLIO 的並行
word；「wave」只涵蓋 WS2812 波形，所以用「把像素編成該硬件線材格式」的 encode。

**後端支援矩陣**（詳見 [pixel-output-backends.md](../03_notes/pixel-output-backends.md)）：

| backend | 硬件 | 狀態 |
|---|---|---|
| `i80` | LCD_CAM 8080（8／16 lane） | **已實作**（production） |
| `spi` | WS2801／APA102 | **已實作**（production） |
| `rmt` | WS2812／自訂波形（C3/C6/S3） | **未實作**（driver adapter + pins 待做） |
| `parlio` | P4 並行輸出（1–16 data + clk） | **未實作**（driver adapter + pins 待做） |
| `direct`／`mock` | 量測／無硬件 | 已實作 |

**未做（實作順序）**：

1. `drv_rmt`（IDF `esp_driver_rmt`）＋ `nc_rmt_out.c`：bytes encoder、WS2812 時序、
   C3 板驗證（`bus_ok`／checksum）。
2. `hardware.json` 加 `RMT` typed 段（`data[]`／`resolution`）＋ `ncportgen`。
3. `drv_parlio`（IDF `esp_driver_parlio`）＋ `nc_parlio_out.c`：P4 驗證。
4. `hardware.json` 加 `PARLIO` typed 段（`data[]`／`clk`／`freq`）。

> `driver.json` 寫 `backend:"rmt"`／`"parlio"` 目前會在建 backend 時大聲報錯並停用
> 該 lane（`setup_backends()` 的既有行為）——唔會靜默退到 mock。

**驗證（macOS，idf=v6.1.1；未上板）**：

| 項目 | 結果 |
|---|---|
| `bash tools/hosttest/run_all.sh` | **21/21 OK** |
| Matrix-Show（四任務） | **705.5 KB**（`0xb05d0`） |
| Matrix-LED-Textkit（輸出層） | **665.1 KB**（`0xa6480`） |
| C3 DevKitM（冇 pixel 任務） | **552.3 KB**（`0x8a150`） |
| Show ELF 任務名 | `pixel_effect_task`／`pixel_paint_task`／`pixel_encode_task`／`render` |

RMT／PARLIO 未有 driver，所以冇真機數字。

<a id="7-245"></a>

### 7.245 2026-11-25（`pair` → `pixel_paint_task`；RMT／PARLIO 正式入規劃；緩衝環討論文件）

**用家回饋**：
① `pair` 唔夠直觀，改一個容易想像的名字；
② PARLIO（P4 並行輸出）、RMT（C 系列）要寫進規劃；
③ 下一步討論緩衝環：四層之間怎樣溝通、怎樣協同。

**改名**：

| 舊 | 新 |
|---|---|
| `pixel_pair_task`（component／任務） | **`pixel_paint_task`**（上色：把效果值塗到環的落點） |
| loop `pair` | loop `paint` |
| `nc_px_pair_task.c` | `nc_px_paint_task.c` |
| `tasks/pixel_pair_task/` | `tasks/pixel_paint_task/` |

alias：`pixel_paint_task → pair → content → show`（舊 `/data` config OTA 後仍然生效）。

**規劃**：

- `docs/00_pm/pixel-tiers-plan.md` 新增 **Task 9**：RMT（C3/C6/S3）＋ PARLIO（P4）
  驅動、hardware typed 段、上板驗收。
- `docs/00_pm/next-steps.md` 新增 §15（15.1–15.5）。
- `docs/00_pm/goal-hardware-acceleration.md` 硬件表加 PARLIO（P4）。
- `docs/03_notes/pixel-output-backends.md`：後端矩陣／契約。

**緩衝環討論**：新增 [pixel-ring-flow.md](../03_notes/pixel-ring-flow.md) 同互動圖
[pixel-buffers.html](pixel-buffers.html)，
記錄四段 handoff（effect pool → prd 環 → DMA 槽 → ready queue）、三種滿了策略、
四個張力（最新優先、4 子幀非原子、多後端冇 fanout、節拍主人）同七條待拍板問題。

**驗證（macOS，idf=v6.1.1；未上板）**：

| 項目 | 結果 |
|---|---|
| `bash tools/hosttest/run_all.sh` | **21/21 OK** |
| Matrix-Show（四任務） | **705.5 KB**（`0xb05e0`） |
| Show ELF 任務名 | `pixel_effect_task`／`pixel_paint_task`／`pixel_encode_task`／`render` |

**未做**：RMT／PARLIO 驅動仍然未實作；環的語義（最新 vs FIFO、subframe group、
fanout）等用家拍板。

<a id="7-246"></a>

### 7.246 2026-11-26（文件：pixel 技術進化日誌獨立成文，唔再靠 git log 做偵探）

用家要求：把「一步步登出來」的經驗（每一步改了什麼方法、量到什麼數字、提升幾多）
寫成獨立文件，唔好每次叫人翻 git log 或者散在 status 各節。

**新增 [`docs/04_evolution/pixel-evolution.md`](../04_evolution/pixel-evolution.md)**（當時在 `03_notes`，2026-11-26 搬入 `04_evolution/`）：

| 節 | 內容 |
|---|---|
| §0 | 名詞（**8×8 SWAR 轉置 ≠ 8×8 燈板**，附 4×4 例子）、enc_us 定義 |
| §1 | **編碼主線**：143 → 38.5 → 35.4 → 14.33 → **6.36 ms**；含 1.22× 失敗實驗、1-lane 840 µs 回歸、量測點警告（0xF062／0xF077／production 唔可以跨表比） |
| §2 | **配對主線**：runs 11.95 → 3.0 ms；6 B 表 PSRAM 0.60× vs internal 2.13×；flat 一律 PSRAM；swap 246 µs；負結果 6 條 |
| §3 | 環／零拷貝（含 16-bit 高位 OR→store 真 bug） |
| §4 | FPS 時間銀行（唔係 throughput，係穩定度） |
| §5 | 七條跨主線教訓（先量唔好估／改資料流 > 改算術／擺位決定一切…） |
| §6–9 | 未完成＋指令對照＋維護規則＋commit 索引 |

**索引接線**：`AGENTS.md` §3 目錄地圖、找東西次序新增第 6 條、§10.4 指針、
§17 維護表；`docs/README.md` 的 03_notes 表；`pixel-renderer.md` §10 指向日誌
（一份講歷史、一份講機制），避免兩份講同一件事。

**驗證**：純文件改動，冇 code／建置影響；連結以相對路徑（`../00_pm/status.md` 等）檢查過。

<a id="7-247"></a>

### 7.247 2026-11-26（全樹技術進化日誌：9 條主線一次過收攏）

用家要求：唔止 pixel 一條線，整棵樹的技術優化要一次過寫成「一步一步」的紀錄，
有數據、有改了什麼、有提升幾多，唔好每次翻 git log。

**新增 [`docs/04_evolution/tech-evolution.md`](../04_evolution/tech-evolution.md)**（全樹版）；
pixel 專文 [`pixel-evolution.md`](../04_evolution/pixel-evolution.md) 保留（細節參考它的 §1／§2）。

| 主線 | 代表數字 |
|---|---|
| A NC4 收發核心 | 每核一個 decoder（唔再共用鎖）；hub 102k → **257k ops/s**；靜態 −3,136 B；RING 2,226 mismatch → 0 |
| B 通道與網絡 | WS RTT P4 6.5 → **3.6 ms**、S3 14–16 → **7.4 ms**；WS 1 KB 1.87 → **5.51 MB/s**；P4 雙 stream **9.22／9.55 MB/s** |
| C 緩衝貼身化 | UART **−13.3 KB**、棧 **−6.4 KB**、`.bss` **−65 KB**；SD 4K 2,124 → 64K **8,460 KB/s（92%）** |
| D 任務／棧 | `stack_cover` 實測配棧；`0xF077` frame 2,272 → 1,168 B（爆棧修） |
| E 效果層 | wave table：gen 15.6 → **2.0 ms**；full8 16.57 → **4.41 ms**；12-bit canvas 20× 慢（PSRAM random） |
| F 配對 | 零拷貝 9.86 → **3.27 ms**；6 B 表 2.13×；隨機 3.97× |
| G 編碼 | 16×600 24.0 → **6.36 ms（3.77×）** |
| H USB／FAT／OTA | OTA 142–191 KB/s（典型 150）；FAT 64 KB chunk 92% 滿速 |
| I 建置／工具 | IDF 統一 v6.1.1；tests handler −6,512／−6,800 B；bench 家族 |

另有 **§11 跨主線負結果表**（12 條做過但無效：UART 環加大、C11 atomics、PSRAM tiling、
12-bit canvas、值流 internal、SWAR 單獨、1-lane 廣播、4 B 表、chunk 預取…），
同 **§12 量測方法規矩**（物理上限／達標率、量測點唔可以跨表比）。

**索引**：AGENTS §3 目錄地圖、找東西次序第 6 條（全樹→專文兩層）、§17 維護表；
docs/README.md 03_notes 表（2026-11-26 搬去 `04_evolution/`）；`pixel-evolution.md` §8 加互相指針。

**驗證**：純文件改動；相對連結與表格欄數用腳本檢查（0 問題）。

<a id="7-248"></a>

### 7.248 2026-11-26（文件分層：進化日誌獨立成 `docs/04_evolution/`）

用家問「進化日誌值唔值得獨立一個文件夾」。答：值得——`03_notes` 已經 80+ 份，講的是
「現況機制、為什麼這樣設計」；進化日誌講「點行到呢度」，會一直 append。兩種生命周期
唔同，混在一起會互相蓋過（一個會改寫、一個只會加）。

**結構**：

```text
docs/
├─ 00_pm/         現況快照、計劃、量測
├─ 01_protocol/   協議契約
├─ 02_guides/     操作
├─ 03_notes/      設計理由（現況機制）
└─ 04_evolution/  進化日誌（時間線）★ 新
   ├─ README.md            判準／導航／維護規則／新主線骨架
   ├─ tech-evolution.md    全樹 9 條主線
   └─ pixel-evolution.md   pixel 專文
```

- 兩份文件由 `03_notes` **`git mv`** 搬入（歷史保留）；檔名唔改，舊連結只改路徑。
- `03_notes` 的相對連結改成 `../03_notes/…`（pixel-output-backends／pixel-renderer／
  pixel-ring-flow／config-layers／driver-layer／task-model）。
- 索引：AGENTS §3 目錄地圖、找東西第 6 條、§10.4、**§16 權威順序新增第 6 層**
  （evolution 在 notes 之後、舊文件之前）、§17；`docs/README.md` 由「四個分類」改
  「五個分類」，03_notes **83 → 81**、04_evolution **3**。

**驗證**：純文件搬遷，冇 code／建置影響；全 repo 相對連結＋表格欄數用腳本掃過
（0 missing、0 mismatch）。

<a id="7-249"></a>

### 7.249 2026-11-26（4 子幀抖動修好：環改成「多子幀逐格 FIFO」，paint 續傳）

用家睇緩衝圖時發現：開 4 子幀（12→10 bit 時間抖動）但 encode 每次只攞環上最新一格，
其餘 3 格喺同一輪 `peek` 被假消費 —— 即係抖動等於冇做。呢個係真 bug，唔係畫錯。

**根因**：`nc_px_ring_peek()` 的合約係「最新優先、其餘即刻釋放」，而 paint 喺同一次
`content_frame_once()` 內連續 commit `ns` 格（`for (sf…)`）。encode 每個 tick 只攞一格，
所以 4 個子幀只有最後一個送到（`skipped ≈ frames×3`）。

**修法**（兩個改動缺一不可）：

1. **逐格 FIFO**：新增 `nc_px_ring_next(after_seq)`（回 seq 最小而 > 已交那一格，
   **唔會假消費**）；`nc_px_ring_take()`／`nc_px_ring_untake()` 依
   `CONFIG_NETCORE_PIXEL_SUBFRAMES` 揀政策：多子幀 FIFO、單子幀維持 mailbox（最新優先）。
   三個後端（i80／spi／direct）改用 `take/untake`。
2. **paint 續傳**：環滿停手之後，下一輪要由 `sf = s_sf_done` 續，唔可以再由 0 開始
   （否則同一個子幀重覆入環，抖動相位亂）。

**取捨**：多子幀由「丟舊幀」變成「背壓」——環滿就 paint busy++，換嚟四個子幀全部送到。
單子幀不變（舊幀冇意義，丟咗換低延遲）。

**驗證**（`idf=v6.0.3 (macOS)`；⚠ 政策要 v6.1.1，呢部機係 6.0.3，數字只作編譯／行為檢查）：

- `tools/hosttest/run_all.sh` **21/21**；`pixel_test` 新增
  `test_ring_ordered()`（next() 次序、唔改 state、唔假消費、peek 仍然最新優先）。
- 建置：`ESP32-S3-Zero-Show2400`（subframes=4，走 FIFO 分支）✔ 696.4 KB；
  `ESP32-S3-Matrix-Show`（subframes=1，走 mailbox 分支）✔。
- 模擬（緩衝圖同一段 JS，2,000 ticks）：FIFO 模式 encode 1,995／假消費 **0**；
  peek 模式 encode 499／假消費 1,497。**未上板**（本機冇板），
  `0xF061` 的 `skipped` 應為 0 這一條要上板確認。

<a id="7-250"></a>

### 7.250 2026-11-26（Textkit 燈效全面 JSON 化：RGB 呼吸／彩虹循環）

**目標**：`ESP32-S3-SuperMini-LED-Textkit`（6 條 WS2812 × 20 顆）的燈效完全由
`/data/pixel` 的 JSON 決定，唔使改 C、唔使重燒。

**新增**（`ports/project/S3/ESP32-S3-SuperMini-LED-Textkit/data/pixel/`）：

- `effects/effects.json`：7 個效果（`breath_r/g/b`、`rainbow_r/g/b`、`breathe`）。
  全部 `math_now`（正弦），`phi` 相隔 1365（≈120°）令三個色通道沿色環輪轉；
  `spacing=13` 令 20 顆攤開約一個色環（彩虹）。
- `map/textkit.json`：`full` = 全部 `ws2812`。
- `modes/rgb_breath.json`（三相變色呼吸）、`modes/rainbow.json`（空間彩虹＋漂移）、
  `modes/white_breath.json`（單效果 `write: rgb`，真正變光暗）。
- `registry.json`：`auto_play` ＋ 三個 mode。
- `README.md`：四層說明、條式（phi／spacing／step／end_Time）、想改咩對照表、
  亮度／電流、上傳步驟。

**為何要改 sdkconfig**：Textkit 原本只有輸出層（沒有生產者），加了
`CONFIG_NETCORE_CONTENT=y`（effect＋paint）＋`ESP_MAIN_TASK_STACK_SIZE=8192`
＋`PIXEL_PACK_PSRAM=y`；要 `--fresh` 重 build。

**工具**：`tools/show_upload.py` 的 map 由寫死 `map/matrix.json` 改成掃 `map/*.json`
（`file_list` 同 `check_tree` 兩處），同 modes 一樣可以多組。

**順手修正**：`nc_px_paint_task.c` 檔頭的資料流註解仍然寫「memset(canvas) →
show_frame」，已經係舊路徑；實際係零拷貝直寫環（`nc_px_layout_apply`）。同時註明
「layout 只寫覆蓋到的通道」→ 一個 mode 最好寫齊 R/G/B。

**驗證**（`idf=v6.0.3 (macOS)`；⚠ 政策要 v6.1.1，呢部機係 6.0.3；冇接板）：

- `python3 tools/show_upload.py --src …/data/pixel --check` → **6 個檔全部 OK**
  （7 個效果 `end_Time` 嚴格遞增、兩個 map／三個 mode 的 group／effect 引用都解析到）。
- `tools/hosttest/run_all.sh` → **21/21**。
- 建置 `ESP32-S3-SuperMini__ESP32-S3-SuperMini-LED-Textkit` → ✔ 696.1 KB
  （比之前 +34,400 B＝content 管線）。
- **未上板**：`/data/pixel` 係 runtime 資產（映像冇 embed，`strings` 0 命中），
  要 `show_upload.py` 上傳再 reboot 才見效果。

<a id="7-251"></a>

### 7.251 2026-11-26（JSON 燈效上板：正弦表冇 init＝所有效果「中位平線」）

**症狀**：Textkit 上傳四層 JSON 之後，`0xF06B` 的 hex 永遠一樣（`0c0c0c00`），
改 `phi`／`F`／`end_Time` 完全冇反應；只有 `l_max` 有作用（數值＝`l_max/2`）。
管線本身健康：`pair.n` 50 fps、`apply` 29 µs、四條任務 level=4。

**根因 1（主因）**：`nc_px_engine_sin_lin()` 讀的 `s_sin_lin[]` 預設全 0，
要 `nc_px_engine_tables_init()` 才建表。呢個 function 一直只有舊 8×8 引擎
（`nc_px_engine_core.c:323`）／`effect_bench`／`test_action` 會呼叫；
**Show 的 content 路徑（pixel_effect_task）漏了**。冇表 → `sin_lin()` 永遠回 2048
→ 每條 program 都係「中位平線」，相位（phi）、相位增量（F）、波長（end_Time）全部失效，
只剩 `l_max` 的線性比例。host 對拍證實：加 init 後 breath_r 由 `192 192 192`
變成 `192 199 207 214…`，breath_g（phi 120°）由同值變成 `358 354 350…`。

**根因 2**：layout 快取 key 只計 `mode_hash + map_hash + px`，**唔計 effects**。
改 `effects.json` 而 mode／map 冇改時，key 唔變 → 讀回舊 `prog`（舊 phi／F）。
修法：`nc_px_layout_cache_key()` 加 `assets_hash` 參數；paint 用 FNV 滾
「效果名＋每段欄位＋播放參數」成 32-bit 指紋餵入。

**改動**：
- `pixel_effect_task.c`：`waves_build()` 開頭 `nc_px_engine_tables_init()`（冪等）。
- `nc_px_layout.{h,c}`：cache key 加 `assets_hash`；`nc_px_paint_task.c` 新增
  `assets_hash()` 並在三個呼叫點傳入；bench／`pxLayout_test` 傳 0。

**上板驗證**（`idf=v6.0.3`、fw `4ad63aa-dirty`、app `349e0c99`、MAC `b4:3a:45:ad:52:e4`）：

- `0xF06B`：rainbow 每幀唔同、**每顆燈唔同**（例如 `160a02` / `170705` / `170308` / `16010c`），
  breath 隨時間漸變 → 動畫正常。
- `0xF071`：`pair.n` 1533 @ **50.0 fps**、`apply` 33 µs、**`drops=0`**（修復前 15,236）、
  `frame_max_us` 20,188。
- OTA 實測 **110.6 s @ 6.4 KB/s**（比文件記載 150 KB/s 慢很多；可能 hub／線材，待查）。

**未做**：mode 冇寫 `w` 通道時，環裡的 W 會殘留舊值（WS2812 3 B/px 唔受影響；
RGBW 才要處理）；README 已提醒「一個 mode 要寫齊 R/G/B」。

<a id="7-252"></a>

### 7.252 2026-11-26（reload 第三個坑：效果表唔清 → 改 JSON 要 reboot）

**症狀**：每次 `0xF06F` reload 都見到 `撞名：breath_r（保留第一個）`，而且
`pixel 樹：effects=10`（當時真正只有 7 個，另 3 個係已刪的測試效果）。

**根因**：`nc_px_layer_clear()` 只清 maps／modes／show，**唔清效果表**；
之後 `nc_px_asset_scan()` 重讀 `effects.json`，同名效果被當重複丟掉 → 舊的留在 RAM。
後果：改 `effects.json`（最常見的改法）**要 reboot 才生效**；刪走的效果仍然存在。

**修法**：`nc_px_layer_clear()` 開頭 `nc_px_asset_clear()`。

**測試**：`pxLayer_test` 新增 `[6] reload 清表`（加 1 個效果 → `layer_clear` →
`count == 0`），`run.sh` 補 link `nc_px_asset.c`／`nc_px_asset_scan.c`／`nc_px_layer_scan.c`。

**上板驗證**（fw `30895f2` = HEAD、app `85694f7c`、`idf=v6.0.3`）：

- reload log：`effects=7`、**冇撞名**；`pixel 樹 → effects=7 maps=1 modes=3 list=3` ✅
- `0xF071`：50.0 fps、`apply` 34 µs、`drops=0`、`frame_max_us` 20,671
- `0xF06B`：rainbow 每幀／每顆燈都唔同（`14000f` / `100013` / `0d0115` / `090317`）
- OTA 103.3 s @ 6.8 KB/s（兩次都係 ~6.8，懷疑 hub／線材，未深究）

**「改 JSON → 0xF06F → 即刻見效」三個坑已全部修齊**：
① 正弦表冇 init（7.251）、② cache key 唔認 effects（7.251）、③ reload 唔清效果表（本節）。

<a id="7-253"></a>

### 7.253 2026-11-26（Matrix-LED-Textkit 8×8 全面 JSON 化＋三個環境／配置坑）

用家：先設定這台機（Windows＋WSL）的測試環境，然後測 ESP32-S3-Matrix-LED-Textkit 的
8×8 RGB 輸出（期望「現在的版本可以透過 JSON 設定」）。

**環境**：`idf=v6.1.1 (WSL)` 建置；Windows 側 OTA／NC4（COM24）；板 ESP32-S3-Matrix
`cid=0x54EC`；最終板上 `fw=61293b7`、`app=d21227fc`、`rst=3`
（中途幾次 OTA 是 `4cae17f-dirty`，見下面第 4 個坑）。

**做咗咩**

1. **tenv 首次建立**（這台 Windows 機）：`tenv init --label "Windows .idf"`＋
   `tenv bind ESP32-S3-Matrix --project ESP32-S3-Matrix-LED-Textkit`（cid 0x54EC）。
   機器特性寫入 `machine.json` 的 `notes`：**PATH 上的 `bash` 是 WSL bash**，所以
   `make.py`／host test 要用 `bash -lc 'cd /mnt/c/… && IDF_PATH=/home/user/esp/esp-idf
   python3 make.py …'` 在 WSL 內跑；Windows 側只做 OTA／NC4。**Windows 側直接跑
   `make.py` 一定失敗**（bash 收到 `C:\…`），`make.py doctor` 的 board check 還會
   誤報「0 個錯誤」的 FAIL。
2. **Matrix-LED-Textkit 加內容管線**：`sdkconfig.defaults` 加 `CONFIG_NETCORE_CONTENT=y`、
   `ESP_MAIN_TASK_STACK_SIZE=8192`、`PIXEL_PACK_PSRAM=y`；`tasks.json` 開四層四任務；
   `data/pixel/` 新增四層 JSON（7 個 math_now 效果、map `matrix`（64 px full）、
   modes `rgb_breath`／`rainbow`／`white_breath`、registry，＋README）。
   8×8 = 64 顆 → rainbow 的 `spacing=4`（256/64＝1 個色環）。
3. **建置**：713.3 KB（`0xb2550`），分區剩 54%；`--fresh` 後再增量 15 s。
4. **OTA**：730,448 B／4.2 s ＝ **168.8–173.7 KB/s**（同一塊板、同一條線；
   之前 macOS 記錄的 6.8 KB/s 應該是 hub／線材，這次無此問題）。

**三個坑（都係「板起咗但唔點燈／JSON 唔生效」）**

1. **`render` `started=0`（完全唔點燈）**：`/data/config/hardware.json` 的 `I80.enable=0`
   → `i80_src()` 回 false → 這道 lane 停用 → render 拿不到後端，整個渲染器不啟動。
   根因是 `ports/project/*/data/config/hardware.json`（wiring.json 的鏡子）**過期**：
   `tools/sync_hardware_presets.py --check` 顯示 **9 塊板全部 DRIFT**（Matrix 的鏡子
   仍然 `"I80":{"enable":0,"data":[]}`，生成的預置應該是 enable=1＋
   `data=[14,38,39,40,41,42,47,48] wr=1 dc=2`）。已用 `ncportgen` 重新生成並寫回
   Matrix 的四個 project（Matrix／Matrix-LED-Textkit／Matrix-Show／Matrix-EffectPerf）。
   **其餘 C3／P4／S3 其他板仍未修**（跑 `tools/sync_hardware_presets.py` 一次搞定）。
2. **`msc=1` 令「改 JSON 即刻生效」失效**：MSC 把 FAT 交給 USB host 之後，裝置讀唔到
   `/data/pixel` → `0xF06F` reload 會話「掃唔到 /data/pixel/effects」→ fallback 每幀填黑；
   WebMaster 上傳也會 `err_busy`。`system.json` 的 `links[].msc` 改 **0** 之後：
   上傳 6/6 OK、reload log `effects=7 maps=1 modes=3 list=3`、畫面正常。
   （改 preset 之外，live `/config/system.json` 也要改，否則 OTA／重啟後照舊。）
3. **`show_upload.py` 在 Windows 會出壞路徑**：`str(Path)` 用反斜線 → PUT
   `/pixel/map%5Cmatrix.json`（裝置當成另一個檔名）。已改成 `relative_to(src).as_posix()`。
4. **WSL 的 git 令乾淨樹也變 `-dirty`**：Windows 側 `core.autocrlf=true`（checkout 成
   CRLF），WSL 側預設冇 → WSL 的 `git describe --dirty` 見到成個 repo 都「改過」，
   `PROJECT_VER` 永遠帶 `-dirty`（第一次 OTA 就是 `fw=4cae17f-dirty`，其實工作樹是乾淨的）。
   已在 repo 的 `.git/config` 設 `core.autocrlf true`（兩個 host 共用同一份 `.git/config`），
   `git describe` 由 `61293b7-dirty` 變回 **`61293b7`**；重 build＋OTA 後板上
   `fw=61293b7`、`app=d21227fc`。

**上板驗證（`0xF071`／`0xF06B`、三種 mode）**

- `status tasks`：`render`（push）／`pixel_encode_task`（encode）／`pixel_paint_task`（paint）／
  `pixel_effect_task`（effect）全部 `level=4`、`started=1`、`running=1`。
- `0xF071`：**50.0 fps**、`apply` 40–51 µs、`pair`／`eff` n 同步增長、**`drops=0`**、
  `frame_us` 20,004、`frame_max_us` 20,203、`enc_us` 154、`tx_us` 9、`starved` 2–3；
  環 `i80.prd` 3 格。
- `0xF06B`（64 px、4 B/px）：
  - `rainbow`：**64 顆 64 種顏色**（R／G／B 各自 0..23），幀間向前漂
    （`17090300`→`17020900`…）；
  - `rgb_breath`：64 顆同色，顏色隨時間繞色環（`16020a`→`120011`→`0c0115`）；
  - `white_breath`：64 顆同色、R=G=B，亮度 22→12 漸暗（`161616`→`0c0c0c`）。
- **JSON 迴路實測**：把 `effects.json` 的 `breathe.l_max` 由 384 改成 768 →
  `show_upload.py` 上傳 → `0xF06F` reload → `white_breath` 峰值 **23 → 46（2×）**；
  還原 384 再 reload → 回到 23。**證明「改 JSON → reload → 即刻見效」，不用重燒。**
- 附帶：`0xF06D` 反應的是「切換前」的 mode（切換在下一幀邊界），所以切完 1 s 後再讀
  `0xF06B` 才準；剛切換的一兩幀可能仍然是舊 mode 的畫面。

**未做**

- 其餘 8 塊板的 hardware.json 鏡子仍然是舊版（同一類潛在「唔點燈」）；
  跑 `python3 tools/sync_hardware_presets.py` 可一次修齊（未跑，避免動到不在測的板）。
- `tenv` 的 `build` lane 仍然印 Windows `.idf` 的命令（在這台機行不通）；
  實際做法已寫入 AGENTS §0.5 與 `machine.json.notes`，tenv 未自動判斷「bash 是 WSL」。
- 8×8 的視覺確認（人眼）由用家做；上面的 `0xF06B` 只證明環裡的值正確。

<a id="7-254"></a>

### 7.254 2026-11-26（階段①：I80 直接驅動——只 route 1 支腳，零 dummy）

用家決定先換驅動（保留介面）、之後才做稀疏 config。做完之後 Matrix 的 I80 輸出
**只需要 GPIO14 一支真腳**；WR／DC／未接燈的 7 支 data 線（38–42／47／48）唔再需要
真 GPIO —— 等於 FastLED 在 S3 用 LCD_CAM 的做法。

**關鍵認知**（見 [pixel-i80-pin-schema.md](../03_notes/pixel-i80-pin-schema.md) §8.1）：
LCD_CAM 的 i80 硬件仍然係 8／16-bit 並列；「要齊 10 支腳」是 **esp_lcd panel IO 的封裝
要求**。直接寫寄存器時可以只 route 用到的 data lane，word 數只由 DMA buffer／EOF 決定
（`lcd_always_out_en`），所以 1 lane 出得。FastLED 的 S3「I2S」driver 其實就係
LCD_CAM（唔經 esp_lcd），佢做到單腳係同一原理。

**改動**（fw `58a7196`）
- 新增 `nc_i80_drv_direct.c`：LL（`hal/lcd_ll.h`）＋ AHB GDMA（trigger 5）直寫 LCD_CAM。
  時鐘：PLL_F160M 160 MHz → 群除頻 2 → LCD_CLK 80 MHz → prescale 32 ＝ **2.5 MHz**。
  只 route `lane_pins`；完成中斷用 LCD_CAM 自己的 level interrupt（唔用 GDMA EOF，
  因為 FIFO 仲可以有 ≤16 word 未出）；PSRAM 槽自己 `esp_cache_msync`。
  同一時間只跑一筆（64 px 線路 1.84 ms vs 幀距 20 ms，唔需要管線化）。
- `nc_i80_drv.h` cfg 加 `lane_pins`／`lanes`；`nc_i80_drv.c`（esp_lcd 版）保留做回退。
- `CMakeLists.txt`：`CONFIG_NETCORE_PIXEL_I80_DIRECT` 二選一。
- `nc_i80_out.c`／`nc_render_task.c`：DIRECT 時只驗證／claim `lanes` 支腳，唔要求 wr／dc。
- Matrix-LED-Textkit `sdkconfig.defaults`：開 DIRECT=y。

**上板驗證**（idf=v6.1.1 (WSL)、fw `adc72b0-dirty`、app `9bcb9247`、rst=3、cid 0x54EC）

| 項目 | esp_lcd 版（7.253） | 直驅版（本節） |
|---|---|---|
| 四任務 running | ✅ | ✅（render push 有跑 = install 成功） |
| `0xF071` fps | 50.0 | **50.0** |
| `drops` | 0 | **0** |
| `enc_us` | 159 | 209 |
| `tx_us` | 11 | **38**（多了 4 µs FIFO 等待＋mount） |
| `frame_us` | 19,992 | 20,001 |
| `0xF06B` rainbow | 64 色 | **64 色**（正常） |
| 實際佔用 GPIO | 10（D0–D7＋WR＋DC） | **1（GPIO14）** |
| image 大小 | 730,448 B | **724,432 B**（唔再 link esp_lcd i80 panel IO） |

host test 21/21。回退：`CONFIG_NETCORE_PIXEL_I80_DIRECT=n` 重 build（一分鐘）。

**之後（階段②）**：config 稀疏化 `data:[14]`／`-1`＝未用／自動 8↔16-bit／`wr`、`dc` 消失；
屆時「寫一支腳」就同實際使用一致。

<a id="7-255"></a>

### 7.255 2026-11-26（階段①b：我們自己的驅動完整 LCD 化；wr／dc 唔再強制）

用家：把我們自己的 I80 驅動做成「夠完整 LCD 化」，同時**不強行要求輸入 `wr`／`dc`**，
要更彈性，但性能要拿捏。做完之後，**同一個驅動（`nc_i80_drv_direct.c`）同時支援
LED lane 同 LCD 面板**；esp_lcd 版只做對照／回退。

**改動**（`nc_i80_drv.h`／`nc_i80_drv_direct.c`／`nc_i80_drv.c`）
- 新增面板交易 API：`nc_i80_drv_submit_cmd(slot, lcd_cmd, bytes)`
  - `lcd_cmd >= 0` → cmd phase（`lcd_ll_set_command`，`cmd_bits` 預設 8）＋ param phase
  - `lcd_cmd < 0` → 純資料（同 `nc_i80_drv_submit()` 等價，LED 走這條）
- cfg 新增可選：`cmd_bits`、`dc_idle_level`／`dc_cmd_level`／`dc_dummy_level`／
  `dc_data_level`（`lcd_ll_set_dc_level` 一次設定）
- **`wr`／`dc`／`cs` 全部可選**：`>=0` 才 route（`wr`→`LCD_PCLK_IDX`、`dc`→`LCD_DC_IDX`、
  `cs` 軟件 GPIO 逐筆 assert／完成中斷 de-assert）；唔填=`-1` 完全唔影響 LED 模式。
  **唔會**像 esp_lcd 那樣「wr／dc 缺一就整條 lane 唔建立」。
- 性能：LED 快路徑加 **phase 形狀快取**（只有 cmd/data 形狀變才重寫 `lcd_ll_set_phase_cycles`
  ＋`blank_cycles`）；cmd 值本身每筆照寫。實測 `enc_us` 209→**186**、`tx_us` 38→**32**。
- esp_lcd 版同步實作 `nc_i80_drv_submit_cmd()`（用 `esp_lcd_panel_io_tx_color()` 的
  `lcd_cmd`），所以面板換底層時語義一致。
- 兩條 Kconfig 路徑都編得過（DIRECT=y 45 s／=n 81 s，兩個都 rc=0）。

**上板驗證（LED 回歸；面板未上板——冇面板）**
- fw `2cd136e-dirty`、app `0fd4709b`、rst=3、idf=v6.1.1 (WSL)
- `0xF071`：**50.0 fps**、**drops=0**、`starved=2`、`late=0`、`frame_us` 20,019、
  `enc_us` **186**、`tx_us` **32**
- `0xF06B`：rainbow 64 顆 64 色（`00101300`/`00111200`/`00121100`…）
- 未驗證：cmd phase／DC 電平／CS 時序（要真面板＋示波器）；文件已明講。

**下一步**：階段② config 稀疏化（`data:[14]`、`-1`＝未用、自動 8↔16-bit、`wr`/`dc` 消失）。

<a id="7-256"></a>

### 7.256 2026-11-26（wr／dc 改成「有登記才生效」，同 cs 一樣）

用家：`wr:1`／`dc:2` 應該同 `cs` 一樣——**有登記（>=0）才生效**，冇寫就唔用；
然後要再對比兩條驅動的「成品」，分清係寫法、緩衝使用、定其他問題。

**改動**
- `nc_cfg_load.c apply_i80()`：**唔再**因為 `wr`／`dc` 缺就丟棄整條 I80 entry
  （原本 `e.wr<0 || e.dc<0` → `continue`）；三個控制腳一律「有就記住、冇就 -1」。
- `nc_render.h` `nc_px_i80_cfg_t` 加 `.wr`／`.dc`／`.cs`（-1 = 冇登記）；
  `nc_render_task.c i80_src()` 多一個 `cs_out`，`setup_backends()` 把三支帶入。
- `nc_i80_out.c`（DIRECT）：只 route／claim **有登記**的三支；有登記就照樣做
  「有效腳、唔重複、非保留腳」檢查。冇寫就完全唔理，唔會像 esp_lcd 缺一就整條唔建立。
- esp_lcd 版行為不變（API 本身要求 pins[] 齊 data＋WR＋DC；缺會在 install 大聲報錯）。

**注意（語義變了）**：現在 `/data/config/hardware.json` 仍然寫了 `wr:1`／`dc:2`
→ 佢哋**會生效**（route＋claim），所以實際佔用由 1 支變 **3 支（GPIO14＋1＋2）**。
想「只用一支腳」就唔好寫 `wr`／`dc`（階段② 會順手示範）。

**上板驗證**（fw `e9c69a4-dirty`、app `615ad3f4`、rst=3、idf=v6.1.1 (WSL)）
- `0xF071`：**50.0 fps**、**drops=0**、`frame_us` 20,004、`enc_us` 216、`tx_us` 15
- `0xF06B`：rainbow 64 顆 64 色（`000f1400`/`00101300`/`00111200`…）
- host test 21/21、build rc=0

**兩條驅動「成品」對比（同一板、同一 project、同一 config）**

| 項目 | esp_lcd 版 | 直驅版 | 差異來源 |
|---|---|---|---|
| 內容（0xF06B） | rainbow 64 色 | 同 | **一致**：環由 pixel_paint 寫，兩版共用 |
| fps／drops | 50／0 | 50／0 | 一致 |
| 環槽 | 320 B × 3 | 同 | **緩衝由 `nc_i80_out` 分配**，兩版共用同一段 code → 大小一樣 |
| DMA 槽 | 320 B × 3（我們自己分配） | 同 | 同上；esp_lcd 另有 trans pool／queue（多幾百 B internal） |
| `enc_us` | 159 | 186–216 | **寫法**：直驅 submit 內有 msync 判斷＋phase 快取判斷 |
| `tx_us` | 11 | 15–38 | **寫法**：esp_lcd 只入 queue；直驅即刻 mount＋`gdma_start`＋4 µs 等 FIFO |
| 佔用 GPIO | 10 | 1（現時 3：config 有登記 wr／dc） | **設定**：唔寫 wr／dc 就 1 支 |
| flash | 730,448 B | 724,592 B | esp_lcd 依賴 |

→ **內容／緩衝語義兩版一樣**；差別全部係「提交方式（寫法）」同「flash／腳位」。
殘留 W 值（`0xF06B` 見到 `…3f`）係已知 **mode 冇寫 w 通道** 的內容問題
（status §7.251 未做），唔關驅動／緩衝事。

<a id="7-257"></a>

### 7.257 2026-11-26（階段②：稀疏 I80 data；Matrix 真正變回 1 支腳）

用家批准落階段②：`data:[14]`／`-1`＝未用／自動 8↔16-bit；順手把 Matrix preset 改成
單腳，驗證「寫一支腳就等於用一支腳」。

**改動**
- `nc_cfg_load.c apply_i80()`：`data` 元素 `<0`（-1／省略）＝**未用**（唔再算錯）；
  有效腳數自動決定寬度：**<=8 → 8-bit；9..16 → 16-bit**；>16 → 錯；0 支 → 錯。
  `nc_i80_cfg_t` 加 `n_used`（真腳數；`data[0..n_used-1]` 才是真的）。
  直驅版保持稀疏；**esp_lcd 版**解析時會由安全池自動補齊 width 支 data＋WR＋DC。
  `#include "sdkconfig.h"` 加 host-test guard（cfgstruct_test 直接編這個檔）。
- `nc_render_task.c i80_src()`：直驅版用 `n_used`（`lanes = min(LED.lanes, n_used)`），
  esp_lcd 版照舊要齊 width 支。
- `tools/ncportgen.py`：I80 生成支援稀疏（`n_used`、`data = used + -1`、wr/dc 可選）；
  預置 JSON 直接鏡像 wiring（所以 `data:[14]`）。
- `tools/board.py`：check 接受稀疏；冇 wr/dc 只 **warn**（直驅唔需要），
  有登記才一齊回 pins 做 esp_lcd 對照。
- Matrix 硬體層：`wiring.json` I80 `data:[14]`、刪 wr/dc；`sdkconfig.defaults` 的
  `CONFIG_NETCORE_PIXEL_I80_PINS="14"`；四個 Matrix project 的 `hardware.json` 重新生成。
- host test：`portgen_test` 對齊新 schema（3 個 check 更新）；`run_all.sh` **21/21 全綠**
  （cfgstruct 178/178 項、portgen 全 OK）。

**上板驗證**（fw `0ed60f6-dirty`、app `d2215077`、rst=3、idf=v6.1.1 (WSL)）
- 板上 `/config/hardware.json` 上傳稀疏版（5992 B，sha256 `8109d02b…`）→ reboot
- `0xF071`：**49.9 fps、drops=0**、`frame_us` 20,013
- `0xF06B`：rainbow **64 顆 64 色**（`16010c00`/`15000d00`/`14000e00`…）
- 有效資料腳 = **1 支（GPIO14）**；冇 WR／DC／dummy —— 寫一支腳就等於用一支腳。
- 註：boot 行（`I80 直驅就緒…`）在 USB CDC 起來之前印，log ring 抓唔到；
  但 render 有 `started=1` 而且 `0xF06B` 有正常畫面 = 驅動確實用稀疏設定安裝成功。

**留意**
- esp_lcd 版（`DIRECT=n`）用同一份稀疏 JSON 都會 work（解析層自動補 dummy＋wr／dc），
  但實際佔用會變 10 支（補出來的），唔會同直驅一樣 1 支。
- 16-bit 門檻：**>8 條有效腳**；寫 16 個槽但只有 1 支有效仍然係 8-bit（設計如此）。

<a id="7-258"></a>

### 7.258 2026-11-26（跑分全面重跑＋出圖；現況總記錄）

用家要求：**寫盡記錄現況**，把之前講過的跑分**全部重跑一次**，然後**畫一次圖**睇。

#### 一、身份／環境（呢節所有數字都掛在這組身份上）

| 項目 | 值 |
|---|---|
| 板 | ESP32-S3-Matrix（4 MB flash／2 MB PSRAM）＋64×WS2812 8×8 |
| cid | `54EC`（`.testenv/machine.json` 綁定） |
| IDF | **v6.1.1 (WSL)**（`make.py` 在 WSL 跑；OTA／NC4 在 Windows 側） |
| fw／app | `a7aad43`／`6c7c1c6e`（`rst=3`＝software reset，正常） |
| image | `artifacts/ESP32-S3-Matrix__ESP32-S3-Matrix-LED-Textkit.bin`，**726,800 B**，sha256 `cbfc78e035943252ac64755fb2d1b5ec9bf6cb73abcf8301020ad8a19da1aa03` |
| 建置 | 45 s（incremental）／`--fresh` 92 s |
| OTA | **141.1 KB/s**（726,800 B 用 5.0 s） |
| host test | **21/21 全綠**（cfgstruct 178/178 項、portgen 全 OK） |
| 圖 | [`bench-2026-11-26.png`](docs/assets/bench-2026-11-26.png)（Pillow 畫；重跑方法見 `modules/lab/bench_lab/README.md`） |

> WebMaster 佔住 COM24，所以 `tenv stamp` 的 `board=`／`cid=` 會係 `-`（正常）；
> 想 tenv 探板就先 `POST /api/port/release`。

#### 二、現行設定（runtime 真值）

| 項目 | 值 |
|---|---|
| I80 | **稀疏**：`data:[14]`（1 支真腳）／8-bit／**冇 wr／dc／cs** |
| 驅動 | **直驅**（`CONFIG_NETCORE_PIXEL_I80_DIRECT=y`）；只 route／claim GPIO14 |
| 環 | `i80.prd`：**320 B × 3 格**（internal，零拷貝） |
| 像素 | 64 px × 1 lane；`fmt` WS2812 GRB；`clk_hz=2,500,000`、`bit_cells=3` |
| mode | `rgb_breath`／`rainbow`／`white_breath`（JSON 四層資產） |
| 任務閘 | `render`／`pixel_encode_task`／`pixel_paint_task`／`pixel_effect_task` 全部 `level=4`、`started=1`、`running=1` |

#### 三、上板跑分（10 個樣本，每 0.6 s；`0xF071`）

| 指標 | min | median | max | 備註 |
|---|---:|---:|---:|---|
| fps（×10） | 499 | **500** | 500 | 49.9–50.0 |
| frame_us | 19,758 | **20,003** | 20,078 | 目標 20,000 |
| frame_max_us | — | 20,276 | — | 最差幀 +276 µs |
| enc_us | 147 | **150** | 194 | 編碼本體 |
| tx_us | 15 | **18** | 47 | 提交（直驅在 task context start） |
| eff_us | 13 | **14** | 14 | 效果層 |
| pair_us | 39 | **41** | 42 | 抖動＋配對 |
| apply_us | 31 | **33** | 34 | 套用 |
| commit_us | 6 | **6** | 6 | 落格 |
| lat_us（端到端） | 460 | **461** | — | max 762 |
| starved | 2 | 2 | 2 | render 偶爾冇新格（正常） |
| drops | 0 | **0** | 0 | 冇漏幀 |
| fill | 1 | 1 | 1 | 環有 1 格在用 |

#### 四、一幀 20 ms 去了邊（圖 A）

| 段 | 時間 | 佔幀 |
|---|---:|---:|
| **CPU 全部**（eff 14＋pair 41＋apply 33＋enc 150＋tx 18） | **256 µs** | **1.3%** |
| **DMA 線路**（64 px × 24 bit × 3 cells @2.5 MHz） | **1,843 µs** | **9.2%** |
| **idle**（等下一幀） | **17,904 µs** | **89.5%** |

→ CPU 餘量 >98%；幀率鎖 50 fps 係節拍器決定，唔係性能極限。

#### 五、三個 mode 的畫面檢查（`0xF06B`，每 mode 3 幀）

| mode | 不同顏色數 | 平均亮度 | 判定 |
|---|---|---|---|
| `rgb_breath` | 1 / 1 / 1 | 11.7 / 11.7 / 11.7 | ✅ 單色呼吸 |
| `rainbow` | 1 / **64** / **64** | 11.3 / 11.5 / 11.5 | ✅ 64 顆 64 色 |
| `white_breath` | 64 / 1 / 1 | 11.5 / 20.0 / 9.0 | ✅ 單色呼吸（呼吸值 20→9 有變化） |

> 切 mode 後第一幀仍可能係舊 mode 的畫面（paint 在幀邊界換場），屬已知、正常。

#### 六、記憶體帳（`status mem`／`status sys`）

| 帳 | 值 |
|---|---|
| buffers | 4 個、共 **8,727 B**：`nc4.reply0` 2,615×1（PSRAM）、`usb.rx` 4,128×1、`i80.prd` **320×3**、`usb0.slots` 256×4 |
| heap（internal） | **185,807 B** 可用 |
| h_dma | 178,019 B |
| h_ps（PSRAM） | **2,063,768 B** |

#### 七、兩條 I80 驅動的性能 A/B（同 code、只切 Kconfig；各 5 樣本）

| | esp_lcd 版 | 直驅版 | 判斷 |
|---|---|---|---|
| enc_us（中位） | 196 | 212（兩邊 range 151–217 重疊） | 量測變異，非驅動造成 |
| tx_us（中位） | 11 | 19 | **結構性**：直驅在 task context 做 mount＋gdma_start＋4 µs FIFO 等待；esp_lcd 交 ISR |
| fps／drops | 50／0 | 50／0 | 一樣 |
| flash | 730,448 B | **724,592 B**（階段①時；現 release 726,800 B 含後續功能） | 唔 link esp_lcd i80 |
| 佔用 GPIO | 10 | **1**（稀疏設定後） | 設計目標 |

結論：**唔值得**再追呢 8–19 µs；詳見 §7.256。

#### 八、本輪（2026-11-26）已完成嘅 commit

`c493fdc`（階段①上板）→ `2cd136e`（保留真熒幕接駁位）→ `a076219`（完整 LCD 化：
cmd/DC/CS）→ `3e55192`（AGENTS）→ `e9c69a4`（照 IDF 對照修正 clk／swizzle）→
`0ed60f6`（wr／dc 有登記才生效）→ `1c78a0b`（階段②稀疏 data，Matrix 1 支腳）→
`a7aad43`（背壓／frame 邊界文件）。全部**未 push**。

#### 九、仍然未驗證／未做（誠實清單）

- **LCD 面板**：cmd phase／DC 四段電平／CS 時序未有硬件驗證（冇面板）；多 device 切換未做。
- **16-bit 資料路徑**：冇 16-bit 硬件，未上板。
- **驅動 idle gap／underrun 上報**：內部有計數但未入 `0xF071`（想量「誰等誰」要加）。
- **深睡／重啟後 DMA 狀況**：未有專門測試。
- **push**：等用家明示。

<a id="7-259"></a>

### 7.259 2026-11-26（FPS 精度：照標準重跑＋「平均要準確 50.000」）

用家要求：照過去標準跑測試；而且**平均 fps 要非常準確、盡量平均 50**（兩粒 IC 要同步，
平均值偏了會慢慢走位）。→ 照做，並**升級量測工具**（舊法量化極限 ±50 ppm，睇唔到細節）。

#### 一、標準測試（原封不動，照 `docs/02_guides/fps-stability.md`）

`fps_trace --seconds 60 --reset`（fw a7aad43、idf=v6.1.1 (WSL)）：

| 指標 | 值 |
|---|---|
| frames | 2,983 |
| avg | **20,000 µs（50.00 fps）** |
| sd | **52 µs（0.26% of target）** |
| min / max | 19,582 / 20,484 µs（max deviation 484 µs） |
| bad | **0** |
| starved / late | 3 / 0 |
| slack / catchup / overrun | 50,000 µs（滿）/ 205 / 2 |
| verdict | **STABLE** |

`fps_drift`（舊法，5×20 s）：mean **−30 ppm**、sd 24.5、worst 50 —— 但呢個係
`avg_us` 整數 µs 的 **±50 ppm 量化極限**，唔可以當真。

#### 二、工具升級：`fps_drift.py --precise`（sub-ppm）

`0xF081` 本身有 `sum_us`（累計間隔）＋`n`（幀數），用差分就避開量化：

```text
avg = (sum_us_end − sum_us_start) / (n_end − n_start)
ppm = (avg − target) / target × 1e6
```

5 輪 ×60 s（`--windows 5 --window 60 --precise`）：

| 輪 | avg（µs） | ppm |
|---|---:|---:|
| 1 | 19,999.9907 | −0.47 |
| 2 | 20,000.0343 | +1.72 |
| 3 | 19,999.9663 | −1.68 |
| 4 | 20,000.0756 | +3.78 |
| 5 | 19,999.9243 | −3.78 |
| **平均** | **≈20,000.000** | **−0.09（sd 2.63、worst 3.78）** |

→ **設備內部時間基準 = 50.000 fps**（`esp_timer` 週期 20,000 µs = 1,600,000 個 80 MHz
cycle，整數無餘，所以唔會累積漂移）。

#### 三、絕對頻率：對外部參考（host NTP）量 600 s

設備內部「自己量自己」永遠≈0 ppm；真正嘅絕對誤差只來自 **XTAL**。用
`Δframes / Δhost_time` 對 host NTP 時鐘量 10 分鐘（30,001 幀）：

- 絕對 fps = 50.0014（+28 ppm，600 s 端點法；量化 33 ppm/幀）
- 90–600 s 線性回歸：**−4.9 ±8.7 ppm**（σ 8.7 ppm；前 90 s 有 host 時鐘調整暫態）
- 設備內部：−0.29 ppm
- → **純 XTAL 誤差在 ±10 ppm 量級**（S3 40 MHz XTAL 典型 ±10 ppm）

**量測極限**：host NTP root dispersion 0.168 s、poll 4,096 s；要 <5 ppm 要 GPS PPS 或
第二塊板對量。另註：`sum_us` 係 32-bit µs，**~71.6 min 會 wrap**，precise 窗口要 <60 min。

#### 四、兩粒 IC 要同步（結論）

- 兩塊板**各自內部**平均值都係 50.000，唔會靠自己漂。
- 兩塊之間只剩 **XTAL 差異 ≈ 2×XTAL ppm（10–30 ppm 量級）**；resync 間隔：

| 相對漂移 | 1 ms | 5 ms | 20 ms |
|---|---|---|---|
| 10 ppm | 100 s | 8 min | 33 min |
| 20 ppm | 50 s | 4 min | 17 min |
| 30 ppm | 33 s | 3 min | 11 min |
| 50 ppm | 20 s | 2 min | 7 min |

- 想「長期唔使理」：需要（a）定期 resync（master 廣播 frame index／tick）或
  （b）每粒用外部參考校準 ppm。注意 **esp_timer 粒度 1 µs = 50 ppm**，要 sub-ppm
  修正要用 dither（20,000／20,001 µs 交替 N 幀）。
- 呢兩樣**未做**（等用家決定要唔要；見下面建議）。

#### 五、圖／檔案

- 圖：[`fps-precision-2026-11-26.png`](docs/assets/fps-precision-2026-11-26.png)
  （A 內部 5 輪 ppm、B 絕對 600 s、C 兩 IC resync 表、D 標準測試摘要）
- 工具：`tools/fps_drift.py --precise`（新）；`tools/fps_trace.py`（不變）
- 原法數據：CSV `artifacts/_tmp/fps_drift_precise.csv`、絕對量測 `artifacts/_tmp/abs_fps.json`

#### 六、下一步建議（兩個 IC 長期同步）

1. **resync 機制**：master 每 N 秒廣播 frame index／tick，slave 對齊（最直接，
   容許 drift 越大就 resync 越密；已有 resync 表可定 N）。
2. **每粒 ppm 校準欄**：`system.json` 加 `fps_ppm`，用 dither 實作 sub-ppm 修正；
   校準值由 host 量（今次方法）寫入。
3. 兩者可以並存：先校準（拉長 resync 間隔），再用 resync 封頂。

<a id="7-260"></a>

### 7.260 2026-11-26（應用硬件 device 層 runtime 化：`/data/config/devices.json`）

用家：「我當初設計係像 mpy 一樣**現場改動**」——device 設定（WS2812／PCA／SD…）要喺
裝置上改到，唔使重 build。今次落地：**新增 runtime device 層**，第一個接 LED。

#### 一、新層

| 層 | 檔案 | 換它要重 build？ |
|---|---|---|
| F.device（build-time 預設） | `ports/hardware/<board>/driver.json` → build 時生成 `preset_devices.json` | 改板級預設要 |
| **F.device（runtime）** | **`/data/config/devices.json`** | ❌ **改完 reboot 即生效** |

- 第一次開機 / FAT 冇檔時由 embedded preset seed（內容＝driver.json 鏡像＋解釋）；
- `nc_cfg` 新 `apply_devices()` 解析（`nc_cfg_devices()` 取用）；render 的 `led_cfg()`
  **runtime devices 優先**，冇檔／冇宣告 LED 才退回 build-time `nc_port_led()`；
- 未支援 device（TFT／PCA9685／SD…）寫 `enable=1` → 開機 **大聲 warn**（鐵律 9），
  唔會靜默；
- device 只寫 `bus:{type,index}`＋型號參數，**腳位仍然只在 hardware.json**。

#### 二、上板驗證（fw `75421da-dirty`、app `fd0d188d`、idf=v6.1.1 (WSL)）

| 操作 | 結果 |
|---|---|
| 首次開機 | `/data/config/devices.json` 自動 seed（2,828 B，driver.json 鏡像） |
| 改 `"LED".enable = 0` + reboot | 環由 `i80.prd 320B×3` → **`mock.prd 320B×3`**（燈鏈明確停用） |
| 改回 `enable = 1` + reboot | 環回到 **`i80.prd`**；`0xF071` 49.9 fps、drops 0；`0xF06B` rainbow 64 顆 64 色 |

**過程中抓到 bug**：`driver.json` 寫 `"enable": 1`（數字），但 parser 用 `cJSON_IsTrue()`
只認 `true` → seed 出嚟即刻被當成「關」。已改成 `dev_enabled()`（`true/false` 同 `1/0`
都收）。呢個係 runtime layer 的實戰教訓，已寫入註解。

#### 三、檔案

- `firmware/components/sys/config/nc_cfg_load.c`：`apply_devices()`／`nc_cfg_devices()`／boot 載入／log
- `firmware/components/sys/config/include/nc_cfg_types.h`：`nc_devices_cfg_t`
- `firmware/components/tasks/render_task/nc_render_task.c`：`led_cfg()` runtime 優先
- `firmware/main/main.c`＋`firmware/main/CMakeLists.txt`：embed＋seed `devices.json`
- `tools/ncportgen.py`：`gen_preset_devices()`（driver.json → preset_devices.json）

#### 四、未做（明講）

- 只有 **LED** 有 device driver；其餘 device 仍然「聲明但有 warn」。
- 未支援 device 冇 runtime `error` 指令回報（只有開機 log）；`status cfg` 未顯示 devices 統計。
- 未有 WebMaster 專用 device 編輯頁（用現有檔案編輯就可以）。

<a id="7-261"></a>

### 7.261 2026-11-26（devices 預置補返 repo 鏡像：同 hardware.json 對稱）

用家睇完之後問「係咪失衡？我見唔到 driver.json」。查證：
- `driver.json` **仍然存在**（`ports/hardware/<chip>/<board>/driver.json`，5 塊板，git 追蹤）；
  佢係 **build-time 板級設定**，照設計**唔會**出現在裝置 `/data/config`。
- 但 `devices.json` 之前**只有裝置上有**（build 時生成、開機 seed），repo 睇唔到 →
  同 `hardware.json`（有 `ports/project/.../data/config/hardware.json` 鏡像）**唔對稱**。
  呢個就係「失衡」嘅真正來源。

**補齊**
- 新 `tools/sync_devices_presets.py`：由 driver.json 生成預置，鏡像到
  `ports/project/<chip>/<board>/data/config/devices.json`（default project），
  `--check` 可驗同步；同 `sync_hardware_presets.py` 一個做法。
- `firmware/main/CMakeLists.txt`：project 有 `data/config/devices.json` 就優先嵌入
  （同 hardware.json 一樣）；冇就用 ncportgen 即時生成。
- 已生成 5 個鏡像：P4-ETH、S3-Matrix、S3-N16R8、S3-SuperMini、S3-Zero-Show。

**兩個檔嘅分工（唔會打架）**

| 檔案 | 層 | 邊個睇 | 幾時用 |
|---|---|---|---|
| `ports/hardware/<board>/driver.json` | build-time 板級 | ncportgen／build | 產生預設；改完要重 build |
| `ports/project/.../data/config/devices.json` | project 預置（repo 鏡像） | build 時嵌入 | 給人睇／改；改完重 build 只影響**新 seed** 的裝置 |
| `/data/config/devices.json` | runtime（F.live） | nc_cfg | 開機讀；**改完 reboot 即生效** |

**Seed 語意（重要）**：`seed_file()` 只喺檔案**唔存在**時寫入 → 已經有
`/data/config/devices.json` 的板，OTA 新 firmware **唔會**覆蓋它。要套用新預置：
刪 `devices.json`＋reboot（或 `fs_format`）。換 project 亦一樣。

**驗證**：fw `ac3555c-dirty`、app `a0bb64d0`；環 `i80.prd 320B×3`、`0xF071` 49.9 fps／drops=0。

<a id="7-262"></a>

### 7.262 2026-11-26（runtime device 層正名：`/data/config/driver.json`；FAT 最高權威）

用家要求：「想它存在於 FAT，FAT 權限高過 `ports/hardware/<chip>/<board>/driver.json`，
壞了才返回過去。」→ 照做，runtime 檔名由 `devices.json` **正名為 `driver.json`**
（舊名仍然接受，兼容今日之前產生的機）。

**優先次序（三層）**

| 次序 | 來源 | 何時用 |
|---|---|---|
| ① **FAT `/data/config/driver.json`** | 用戶／現場改 | 存在且 JSON 合法 → **最高權威**（重啟即生效） |
| ② 舊名 `/data/config/devices.json` | 今日之前 seed 落去的機 | ① 唔存在時讀（兼容） |
| ③ build-time `ports/hardware/<board>/driver.json` | 板級 generated `nc_port_led()` | ①② 都冇、或者**壞檔** → 自動回退 |

- **壞檔行為**：JSON parse 失敗 → `present=false` → 回 build-time 預設，並且**大聲 warn**
  （`/data/config/driver.json 壞檔／讀唔到 → 回 build-time driver.json 預設`，鐵律 9）。
- 腳位仍然只在 `hardware.json`（FAT）／`wiring.json`（build-time）；device 只寫 bus 引用。

**repo 鏡像**：`tools/sync_driver_presets.py`（原 `sync_devices_presets.py` 改名）由
build-time driver.json 生成 `ports/project/<chip>/<board>/data/config/driver.json`
（5 個 project：P4-ETH／S3-Matrix／N16R8／SuperMini／Zero-Show）。
`firmware/main/CMakeLists.txt`：project 有鏡像就優先嵌入，冇就用 ncportgen 生成。

**上板實測**（fw `1b802f5-dirty`、app `3bff73ea`、idf=v6.1.1 (WSL)）

| 操作 | 環 | 結論 |
|---|---|---|
| 首次開機 seed `/config/driver.json` | `i80.prd` | FAT 檔出現、正常跑 |
| FAT 改 `LED.enable=0` + reboot | **`mock.prd`** | **FAT 權威 > build-time** |
| FAT 寫壞 JSON（`{ this is not json`）+ reboot | **`i80.prd`** | **壞檔自動回 build-time** |
| 還原合法 JSON（enable=1）+ reboot | `i80.prd`；49.9 fps／drops=0 | 正常 |

**WebMaster／IDE 注意（未修）**：reboot 之後 WebMaster 條 link 會斷，要重新 connect；
`POST /api/scan` 有時會令 link 斷（manifest 409）。繞路：先 release port →
`python tools/nc4.py --port COM24 raw 0x200B 00` → reclaim → reconnect → refresh。
而家 manifest 21 個檔，包括 `/config/driver.json`。**TODO**：WebMaster reboot 後自動重連＋自動 scan。

<a id="7-263"></a>

### 7.263 2026-11-26（狀態儲存格式：JSON 只做人機介面，機存緊湊二進位）

用家定案：設定系統一律「**出廠 → FAT 微調 → 壞了回退**」；而且值會登記入
**state manager**，所以要有**緊湊、版本化、可校驗**的二進位格式，**唔好直接存 JSON**。
效果同樣：JSON 只做輸入，讀完即刻轉 runtime 緊湊形態。

**已寫入設計文件**：[`state-storage-format.md`](docs/03_notes/state-storage-format.md)

- **統一四層**：L0 出廠（embedded）→ L1 FAT JSON（人手改）→ L2 派生二進位 cache
  → L3 壞檔回退（last-known-good／L0），全部有 magic＋ver＋crc32。
- **`NCB2`**：state manager 通用狀態 blob（字典＋TLV＋zigzag varint＋CRC）。
  取代現時 `nc_state` 嘅 raw struct（raw struct 一改 size 就 drop 值）。
- **`NCC2`**：config 派生 cache（`cfg_hash` 綁 L1 JSON；正常開機唔使 cJSON）。
- **`PXA2`**：pixel assets 編譯 cache（mode／effect program）；layout 已有 `.pxlt`，唔重做。
- 落地次序 P1（NCB2+state）→ P2（NCC2 hardware/driver）→ P3（PXA2）→ P4（status 顯示），
  合計約 3–4.5 日。

**原型量測**（`modules/lab/state_format_lab/ncb2_preview.py`）：通用 JSON→NCB2 在
Matrix 7 個 config/asset 檔由 13,971 B → **8,788 B（省 37.1%）**；固定 schema 預計再細 50%+。

<a id="7-264"></a>

### 7.264 2026-11-26（layout 快取改名：`.pxlt` → `.layout`；避免同舊專案撞名）

用家問「`.pxlt` 係咩？好似同舊專案撞名」+ 提供舊 repo `tools/PC/`（有 `PXLDv3Splitter.py`）。

**`.pxlt` 係咩**：firmware 自己生成嘅 **layout 二進位快取**（magic `PXLT`），
放喺裝置 `/data/cache/<key>.pxlt`；內容係「mode＋map＋px＋assets」編譯後嘅
aprog／job／runs 表。**唔係 repo 資產**（git 冇），純快取：刪咗只會下次重建、慢一次。
舊專案冇 `.pxlt`，但有 `tools/PC/PXLDv3Splitter.py`（**PXLD** v3，MicroPython 年代的
layout 打包器）——字頭太似，容易混淆。

**改名**（避免撞名）：
- 副檔名 `.pxlt` → **`.layout`**（NetCore Layout Table）
- magic `"PXLT"`(0x544C5850) → **`"NCLAYOUT"`**(0x544C434E)
- bench 路徑 `/data/bench_layout.pxlt` → `.layout`
- 舊 `.pxlt` 會因為 magic 唔夾自動當壞檔重建；已喺板上刪除舊檔。

**上板驗證**（fw `6322f7c-dirty`、app `2b3f0c35`、idf=v6.1.1 (WSL)）
- 刪 6 個舊 `.pxlt`＋reboot＋`FILE_SCAN`：manifest **18 個檔**、冇 `.pxlt`
- 新 `.layout` 自動出現：`7c46854b.layout`、`b953219b.layout`、`db1a33bf.layout`
  → 即係 firmware 寫入新格式、舊檔唔再用
- host test 21/21 全綠；LED 正常（i80.prd、49.9 fps／drops=0）

**舊專案工具對照（避免重複）**：`tools/PC/` 嘅工具係 MicroPython/WebREPL 年代
（`NetBusMaster`、`storage_tool`、`PXLDv3Splitter`、`upload_pixel_lab`…）；
本 repo `tools/` 係 ESP NC4 協議專用（`nc4.py`、`ota.py`、`tenv.py`、`ncportgen.py`…），
**冇直接重複**。唯一概念重疊係「上傳檔案」——但協議唔同（NC4 vs WebREPL），所以保留。

<a id="7-265"></a>

### 7.265 2026-11-26（狀態 schema：路徑字典 → (id, 值)；實測省 99%）

用家提出：舊專案 `slave/schema/` 已經有「schema 做資料」嘅做法；硬件有上限
（SPI≤2、I2C≤2、UART≤3、I80≤2、GPIO≤48…），所以狀態 key 係有限集合；
不如用 schema 定義「路徑 → u16 id ＋ 型別／範圍／預設」，儲存只寫 `(id, 值)`，
唔存 key 字串。→ 已設計＋原型量測。

**已寫入**：[`state-schema.md`](docs/03_notes/state-schema.md)

- key id：`domain(4b)|unit(4b)|index(4b)|field(4b)`（u16，總共 65,536 個 key）——**2026-11-27 已改 u32 8/8/8/8，見 §7.291**。
- 格式 `NCSTATE`：header 12 B（magic/ver/count/crc）＋ `(id varint, value zigzag varint)`
  按 id 升序；**sparse，只存同 default 唔同嘅值**。
- 型別／範圍／預設全部喺 schema；超出＝parse error（唔截斷）；schema ver 一改，
  舊 blob 自動拒讀。
- 同 NCB2 分工：NCSTATE＝固定 schema（最省）；NCB2＝動態／自描述（pixel assets 等）。
- 舊專案對照：`slave/schema/*.json` 係 **command schema**（cmd+payload 型別，
  `schema_codec.py` 編 dispatch 表）——同一哲學；我哋而家補 **state schema**。

**原型實測**（`modules/lab/state_schema_lab/schema_preview.py`）：

| | JSON | NCSTATE |
|---|---:|---:|
| hardware.json＋driver.json 合計 | 8,822 B | **85 B（省 99.0%）** |

85 B = Matrix 實際改咗嘅 21 個 key（schema 25 條）；全 config 估 150–400 B。

**落地計劃**：P1 schema 編譯＋NCSTATE codec＋host test（1 日）→ P2 `nc_state` v2 用 NCSTATE
（1 日）→ P3 JSON parser 改「路徑→id」（1 日）→ P4 status 顯示（0.5 日）。

**magic 登記表**已加入文件：NCB2／NCSTATE／NCC2／PXA2／NCLAYOUT，新格式一律 `NC` 字頭。

<a id="7-266"></a>

### 7.266 2026-11-26（硬件矩陣：列出所有硬件／IO 位置 → 儲存上限可算）

用家提出：JSON 列出所有支援硬件（預設 `enable: 0`），裏面填 GPIO＋少量數值，
令快速選配＆儲存上限明確（唔好唔知幾時爆）。→ 已設計＋原型計數。

**已寫入**：[`hw-matrix.md`](docs/03_notes/hw-matrix.md)

- 矩陣：**356 keys** 覆蓋所有支援硬件（pin 48 位置 × 3＝144 最大項；i80 2×22；
  led 2×10…）；加硬件＝加 unit，加欄位＝+7 B worst/key。
- NCSTATE 上限公式：`12 + N×7` → **worst 2,504 B**、典型（i80+led）**236 B**、
  Matrix 實際 ~160 B；NVS 4 KB blob 內 OK（餘裕 36%）。
- 未來增長：`N ≤ 583`；超過就拆 blob 或用前綴壓縮。
- **GPIO 48-bit bitmap**（`uint64_t`）：enable 時佔 bit，衝突 O(1)；
  reserved mask 預載（flash 26–37、USB 19/20、console 43/44、strapping 0/3/45/46）。
- 模板 JSON（全 enable=0）約 5.1 KB，只係人睇模板；儲存用 NCSTATE sparse。
- 編譯期不變量：`static_assert(12 + NC_HW_MATRIX_KEYS*7 <= 4096)` —— 加硬件時
  一超出就 **build 失敗**（唔會 runtime 先爆）。

原型：`modules/lab/state_schema_lab/hw_matrix_preview.py`（實跑：356 keys、
worst 2,504 B、template 5,082 B、bitmap 衝突檢查 OK）。

<a id="7-267"></a>

### 7.267 2026-11-26（SPI schema 定案：照舊專案補多線／force_machine）

用家提醒「SPI 有點特別麻煩，睇舊項目點設定」。查舊 repo `slave/driver/spi_drv.py`：

- **兩條路**：`lcd_bus.SPIBus`（DMA、多線：`data_pins` 1/2/4/8 條，QSPI／octal 都得；
  單線＝`data_pins[0]` 或 `GPIO.mosi`）／`machine.SPI`（單線同步；`force_machine=1`
  或 lcd_bus 失敗時用，`data_pins[0]` fallback 當 `mosi`）。
- `data_pins: []`／`null`／缺省 **三者等效**；`force_machine` 用嚟避 DMA 撕裂（APA102）。
- claim：`sck`／`mosi`／`miso`＋每條 data 線（label `spi{id}_d{i}`）。
- S3 Octal PSRAM：GPIO33–37 不可用（板級 reserved mask 已有）。

**矩陣更新**：`hw.spi` 由 7 → **17 欄位／通道**（id、baud、phase、polarity、sck、
miso、mosi、force_machine、lines、data0..data7），2 通道＝34 keys。
全矩陣 356 → **376 keys**；NCSTATE worst 2,504 → **2,644 B**（仍 <4 KB，餘裕 35%）。

已更新 [hw-matrix.md §1.1](docs/03_notes/hw-matrix.md)（含 ESP-IDF C 對應：
`spi_bus_config_t.data0..data7`、`spi_device_polling_transmit`），原型
`hw_matrix_preview.py` 亦改 17 欄位重跑。

<a id="7-268"></a>

### 7.268 2026-11-26（SPI 模式由 `data_pins` 長度決定——照 `mp_lcd_bus` 源碼確認）

用家：想**繼續用舊 JSON 形狀**，內部點轉化冇所謂；`data_pins: [14]` 會**部分決定模式**。
查 `C:\Users\bl24847\Documents\code\git\mp_lcd_bus\esp32_src\spi_bus.c`：

| `data_pins` 有效數 n | 模式 | `spi_bus_config_t` |
|---:|---|---|
| 0／缺省／`[]`／`null` | 未設定多線 | lcd_bus 用 `(mosi,)`；machine 用 `sck+mosi` |
| **1** | 單線（TX only） | `mosi_io_num = data[0]`（APA102／WS2801） |
| 2 | 半雙工 | `mosi=data[0]`、`miso=data[1]`、`SPI_DEVICE_HALFDUPLEX` |
| 3 | quad（含 WP） | `quadwp=data[2]` |
| 4 | quad（QIO） | `quadwp=data[2]`、`quadhd=data[3]` |
| 5–8 | octal | 再加 `data4..data7`；要 `SPICOMMON_BUSFLAG_OCTAL`（lcd_bus 冇設、C 版會設） |

其他源碼事實：`data=[...]`＋`clk`（n 1..8）或 `sck`＋`mosi` 兩種寫法；`host` 有效
`1..SOC_SPI_PERIPH_NUM-1`；`freq`＝舊 `baudrate`；`phase`／`polarity` machine 版才有；
`queue_depth`、`dc` 係 lcd_bus 參數；`force_machine=1` 走同步唔用 DMA（APA102）。

**schema 更新**：每 SPI 通道 17 → **19 keys**（加 `queue_depth`、`dc`），2 通道 38 keys；
全矩陣 376 → **380 keys**；NCSTATE worst 2,504…2,672 → **2,672 B**（NVS 4 KB 仍 OK）。
**模式係衍生值**（parse 時由 data0..7 有效數算出，唔存）；n>4 而芯片唔支援 octal →
明示 error，唔靜默降級。

文件：hw-matrix.md §1.1 已重寫（含源碼對照）；原型重跑。

<a id="7-270"></a>

### 7.270 2026-11-26（狀態形態三種＋激活機制：enable=0 零成本）

用家問：「FAT 同 PSRAM 嘅形態係咪唔同？我需要激活機制，唔需要全部一開始放上去。」
→ 已定案並寫入 [`state-activation.md`](docs/03_notes/state-activation.md)。

**三種形態（同一個事實，三種表示）**
- A. **FAT JSON**：路徑名＋完整值（人改；8.8 KB）
- B. **FAT／NVS NCSTATE**：sparse `(id, 值)`＋CRC（~160 B–2.7 KB）
- C. **RAM**：`uint32_t val[380]`（1,520 B）＋valid bitmap（48 B）＝**~1.6 KB，放 internal
  RAM 而唔係 PSRAM**（PSRAM 讀取慢 ~10×；只留俾已激活 unit 嘅大 buffer）。

**激活機制：declared ≠ enabled ≠ activated**
- `declared`（schema 有 entry）→ `enabled`（config enable=1）→ `activated`（driver 裝好、
  GPIO claim、buffer allocate、任務接上）；`activated ⊆ enabled ⊆ declared`。
- `enable=0`：**零 GPIO、零 buffer、零 driver**，只佔 `val[]` 4 B＋bitmap 1 bit。
- 開機分階段：B05-core（固定核心）→ B05-cfg（parse→NCSTATE→`val[]`，唔裝 driver）
  → B05-act（只 activate enabled=1，按依賴圖 topo 排序）→ B05-defer（enable=0 唔郁）。
- 激活狀態機：`off→requested→resources→ready→running`，失敗入 error 但唔拖死 boot；
  依賴圖（pin→spi→tft/apa102、i2c→pca9685/xl9555/gt1151q/husb238、i80→led…）。
- 記憶體帳：Matrix i80+led 激活 ≈3 KB；SPI 未接裝置 0；TFT ≈16–32 KB；唔激活全部 ≈幾 KB。
- Runtime `activate`／`deactivate` 指令排第二階段（先做「只裝 enabled」＋`status hw`）。

**落地**：A1 狀態機＋B05-act（1 日）→ A2 依賴圖＋GPIO claim＋refcount（0.5 日）→
A3 `status hw`（0.5 日）→ A4 runtime 指令（1–2 日，可選）。

<a id="7-271"></a>

### 7.271 2026-11-26（激活在「生成期」決定：ncportgen 輸出 preset_activation.json）

用家定案：**激活與否在生成過程（`ports/` → ncportgen）決定**，唔係 runtime 探測／動態開。

**ncportgen 新增 `gen_activation()`**（`tools/ncportgen.py`），生成
`preset_activation.json`：

```json
{ "version": 1, "units": [
  { "unit": "pin", "level": 0, "enabled": 0, "deps": [], "missing_deps": [] },
  { "unit": "usb",  "level": 0, "enabled": 1, "deps": [] , "missing_deps": [] },
  { "unit": "i80",  "level": 1, "enabled": 1, "deps": [],    "missing_deps": [] },
  { "unit": "led",  "level": 2, "enabled": 1, "deps": ["i80"], "missing_deps": [] },
  { "unit": "spi",  "level": 1, "enabled": 0, "deps": [],    "missing_deps": [] }
]}
```

- `enabled` 來源：bus 睇 `wiring.json` 的 `enable`；device 睇 `driver.json` 的 `enable`
  （LED 由 `gen_led` 結果，已計 project 讓位）。
- `level`＝激活次序（0 平台／1 bus／2 device）；`deps`＝依賴 unit；
  **生成期已檢查 missing_deps**（例如 spi device 但 spi 冇 enable → 即刻列出），
  唔使等開機才發現。
- **bus 唔依賴 PIN**（bus 自己擁有 GPIO；`PIN` 只係通用 label 表）——初版誤加
  `pin` dep，實跑發現 Matrix 的 PIN enable=0 但 I80/I2C 正常，已修正。
- Matrix 實跑：enabled = `usb`(0)、`i2c`(1)、`i80`(1)、`led`(2)；`spi` 等其餘 0。

**firmware 側（下一步 A1）**：ncportgen 會把同一張表編成 `const nc_act_desc_t
nc_port_act[]`（連 `nc_port.c`），B05-act 只按 `enabled=1`＋`level` 次序 install；
`enable=0` 永遠唔郁（零 GPIO／零 buffer）。runtime `activate` 指令**唔做**
（改 config → 重 build 或 reboot 生效，可預測、唔探測硬件）。

<a id="7-272"></a>

### 7.272 2026-11-26（中間產物必帶來源哈希：開機比對，一樣直接載入）

用家定案：中間產物（NCSTATE／NCC2／PXA2／activation）要寫入**來源 JSON 哈希**；
開機對哈希：**一樣＝直接載入，唔一樣＝重新生成**。

**統一 header**（`state-storage-format.md §8`）：

```text
magic | ver u16 | flags u16 | src_hash u32 | payload_len u32 | blob_crc u32
```

- `src_hash`：來源 JSON 嘅 CRC32（IEEE），按固定次序
  `crc32(hash, "<檔名>\0" + raw_bytes)`；用 FAT 上 raw bytes，唔做 normalization。
- `blob_crc`：payload CRC32；`ver`：格式版本（一改即拒讀舊 blob）。
- 開機：`file && ver 夾 && src_hash 同 && blob_crc 過` → 直接載入（hit）；
  否則 parse JSON 重新生成、atomic 替換、log miss（old→new）。
- **NCSTATE header 由 12 B → 16 B**（加 `src_hash`）；NCC2／PXA2 同樣；
  NCLAYOUT 本身 `key` 已係來源內容 hash，唔重複加（文件寫明等價關係）。

**生成期激活表**（ncportgen）已即時加：`preset_activation.json` 有
`src_hash: 0x014323ff`＋逐檔 `crc32`（wiring.json 0xa6490d8f、driver.json 0x7043699a）；
Matrix 實跑驗證。日後 compile 成 `nc_port_act[]` 時一併帶 ver/src_hash，
boot log／`status hw` 可核對。

<a id="7-273"></a>

### 7.273 2026-11-26（簡化：真正只有兩個格式——NCSTATE 狀態檔、NCLAYOUT layout 快取）

用家：「NCSTATE／NCC2／NCLAYOUT 有那麼多東西嗎？很多簡稱我實際上不知道是什麼。」
→ 係我哋之前列多咗。已簡化並寫入對照表（`state-storage-format.md §6.5`）：

| 簡稱 | 意思 | 狀態 |
|---|---|---|
| **NCSTATE** | 設定值嘅機讀檔（`state.ncst`，sparse id＋值＋CRC） | ✅ **唯一新格式，要做** |
| **NCLAYOUT** | layout 編譯快取（`.layout`，原 `.pxlt`） | ✅ **已經有**，firmware 自己寫 |
| NCB2 | 通用自描述 blob | ⏸ 暫緩（冇需要） |
| NCC2 | config 派生快取 | ❌ **取消**（NCSTATE 已做到同一件事） |
| PXA2 | pixel assets 編譯快取 | ⏸ 暫緩（parse 唔慢） |

**結論**：真正要記嘅只有 **NCSTATE**（設定值機讀檔）同 **NCLAYOUT**（layout 快取，已有）；
其餘係「將來有需要再算」，唔會而家做。文件保留只為防再撞名。

**下一步**維持：A1（firmware 讀 activation 表、只裝 enabled）＋P1（NCSTATE codec）——
而 P1 就係實現嗰「唯一新格式」。

<a id="7-274"></a>

### 7.274 2026-11-26（命名清楚化：`state.ncst` 與 `<key>.ncc`；唔再用代號）

用家：「NCS1／NCLT 不一定要四個字，但一定要描述清楚，現在根本不清不楚。」
→ 全部改成**自述式命名**，magic 直接用 ASCII 全名。

**最終只兩個格式**

| 檔案 | 格式 magic | 做咩 | 狀態 |
|---|---|---|---|
| `/data/config/state.ncst` | `"NCSTATE1"` | 設定值嘅機器版（sparse id＋值＋CRC） | ✅ 唯一新格式（未做，P1） |
| `/data/cache/<key>.layout` | `"NCLAYOUT"` | layout 計算結果快取 | ✅ **已改好、上板驗證** |

**改動（code）**
- `nc_px_layout.c`：header magic 由 `uint32_t "NCLT"` → **8-byte ASCII `"NCLAYOUT"`**；
  macro 改為 `NC_LAYOUT_MAGIC[]`（char 陣列，避免 GCC15 的
  `-Werror=unterminated-string-initialization`：`"NCLAYOUT"` 9 B 放唔落 char[8]）。
- paint task 三個 cache 路徑 `.nclt` → `.layout`；bench 路徑改 `bench_layout.layout`。
- 舊 `.pxlt`／`.nclt` 都會因 magic/路徑唔夾而自動重建（純快取）。

**上板驗證**（fw `a2e85c0-dirty`、app `0278b169`、idf=v6.1.1 (WSL)）
- 刪除 3 個舊 `.nclt` → reboot → `FILE_SCAN`：manifest **18 檔**；
- 新檔案出現：`7c46854b.layout`、`b953219b.layout`、`db1a33bf.layout`
  → firmware 真係寫 `"NCLAYOUT"` 格式；
- host test 21/21；LED 正常。

**取消／暫緩嘅代號**（文件已寫明）：`NCB2` ⏸、`NCC2` ❌ 取消、`PXA2` ⏸；
`state.ncst` 係唯一會新增嘅格式。命名規矩：**檔案名講用途、magic 用 ASCII 全名**，
唔再用要查表嘅代號。

<a id="7-275"></a>

### 7.275 2026-11-26（統一格式定案：NCSTATE 一個格式＋內部自描述；pixel 例外）

用家定案：**全部統一格式＋內部自描述**；pixel 系列可保留自己一個格式；
state manager 只有一個格式。並問「為什麼 NCSTATE1 有個 1」——答案：我加錯咗，
版本應該喺 header `ver u16`，唔應該放入名 → magic 改回 **`"NCSTATE"`（冇 1）**。

**最終只有兩個格式**（[`state-storage-format.md`](docs/03_notes/state-storage-format.md) 重寫）：
- `/data/config/state.ncst`：magic **`"NCSTATE\0"`**，state manager **唯一格式**；
- `/data/cache/<key>.layout`：magic **`"NCLAYOUT"`**，pixel layout 大表（例外）；
- 舊 `NCB2`／`NCC2`／`PXA2`／`NCS1`／`NCLT` **全部作廢**。

**NCSTATE 佈局**：header 24 B（magic 8＋ver/flags/count 6＋src_hash/len/crc 12）
＋逐筆 record `type u8 | key varint | len varint | value`。
- `type`：1=uint、2=sint、3=bytes、4=bool；`len` 令 reader 可以**跳過唔識嘅欄位**
  → 真正「內部自描述」，schema 只係加速／驗證表。
- **sparse**：只存同預設唔同嘅值。

**實測**（`modules/lab/state_schema_lab/unified_state_preview.py`）：
JSON 8,822 B → **NCSTATE 80 B（省 99.1%）**；9 筆 record、每筆平均 6.2 B；
舊構想（id+值無 type/len）約 52 B → 統一格式多 28 B，換嚟自描述＋向前兼容。
worst-case 380 key ≈ 3.1 KB（NVS 4 KB OK）。

**命名規矩**：magic 用 ASCII 全名、**唔加版本數字**（version 喺 header `ver`）；
檔案名講用途；新格式先喺 magic 表登記。

<a id="7-276"></a>

### 7.276 2026-11-26（P1 開始：NCSTATE codec＋host test 22/22；未接 runtime）

用家：「正可以執行測試了」→ 開始 P1（統一狀態格式實作第一步）。

**已實作（純 C codec，未接 runtime）**
- `firmware/components/sys/state/include/nc_state_blob.h`＋`nc_state_blob.c`：
  * header 26 B：`"NCSTATE\0"`（8）＋ver u16＋flags u16＋count u16＋
    src_hash u32＋payload_len u32＋blob_crc u32；
  * record：`type u8 | key varint | len varint | value`（type 1=uint 2=sint
    3=bytes 4=bool）；**未知 type 靠 len 跳過**（向前兼容）；
  * encode（size/cap 檢查、u16 count 上限）、decode（magic／ver／len／CRC 檢查、
    callback、n_skipped 統計）；錯誤明示唔靜默。
- 加入 `sys/state` component SRCS（IDF build 成功，image 0xb2ef0，partition 剩 53%）。

**Host test（新增 `stateBlob_test`，run_all 21→22 支）**
- round-trip：uint 0/127/128/0xFFFFFFFF、sint -1/INT32_MAX/INT32_MIN、bool、
  bytes（含空 bytes）；
- 壞 magic／ver／CRC／payload_len／截斷／NULL；
- **未知 type 跳過**（改 type 0x7F、重算 CRC → skipped=1，其餘照收）；
- bool 非法值（2）→ INVALID_SIZE；encode cap 不足 → 0；size() 與實際一致。
- `bash tools/hosttest/run_all.sh` → **22/22 全部通過**。

**上板**（fw `bd70185-dirty`、app `40a4f819`、idf=v6.1.1 (WSL)）：OTA 成功、
`rst=3`、`up_s` 正常；codec 未接 runtime，行為同之前一樣（LED 正常）。
**未做**：JSON→NCSTATE 生成、開機 hit/miss、`state.ncst` 落 FAT（下一步 P2）。

<a id="7-277"></a>

### 7.277 2026-11-26（P2 第一步：開機 JSON→`state.ncst`＋hash hit/miss＋.bak，上板驗證）

用家：「繼續繼續；開機時由 JSON 生成 state.bin。之前唔係商量咗叫 .NCSTATE？
而家做法係咪連保護性預設都少咗（失敗退還）」→ 已改檔名 **`state.ncst`**、
保護層唔減（多一層 `.bak`），並完成 P2 第一步上板。

**新增**（firmware `components/sys/state/`）
- `nc_state_file.[ch]`：FAT 檔案層——讀／寫／**原子替換**（`.tmp` → 舊檔 `.bak` → rename）、
  來源哈希（`crc32("<basename>\0"+raw bytes)` 逐檔累加）、`peek`／`load`／`size`。
- `nc_state_boot.[ch]`：B02 之後呼叫 `nc_state_boot_sync()`：
  * 由已 parse 的 cfg 造 18 筆 record（I80／LED／sys）；
  * peek `state.ncst`：ver／CRC／src_hash 全中 → **hit**（log）；
  * 否則 miss（原因明示）→ atomic 重寫，舊檔保留 `.bak`；
  * L0／L1 完全不變：JSON 壞 → 照舊回出廠預設。
- main.c：`(void)nc_state_boot_sync(NULL);`（`nc_cfg_boot()` 之後）。
- 新 host test `stateFile_test`：hash 次序／缺檔、save→peek/load、`.bak`、
  壞 magic／截斷／缺檔、無 `.tmp` 殘留；run_all **23/23 全綠**。

**上板驗證**（fw `b455bd1-dirty`、app `2bc43408`、idf=v6.1.1 (WSL)）
- 首次開機生成 `/config/state.ncst` **124 B**（magic `"NCSTATE\0"`、ver=1、
  count=18 筆、payload 98 B、CRC 正確）；manifest scan **19 個檔**見到它。
- 寫入 19 B 垃圾 → reboot：自動重生 **124 B**（magic 正確）；舊檔變
  `state.ncst.bak`（19 B）→ last-known-good 實測有效。
- 保護層：L0 出廠（firmware const）→ L1 JSON（權威）→ L2 NCSTATE（快取）→
  L2b `.bak`；任何一層壞都唔會令值變零。
- **RAM**：`val[380]`(1,520 B)＋bitmap(48 B)＝**1,568 B internal**；PSRAM **0 B**；
  暫態 decode ~124 B。舊路徑（JSON→struct）常駐 3,552 B＋開機 cJSON 暫態 20–35 KB。
- **flash**：+124 B 邏輯、+4 KB FAT cluster（＋`.bak` 4 KB）；/data free 745 KB → 影響 ~1.4%。

**未做（P3）**：driver／config 真正改讀 state（省 2 KB internal＋免 cJSON）；
hit 時跳過 JSON parse；schema key 表＋`status cfg` 顯示 hit/miss。

<a id="7-278"></a>

### 7.278 2026-11-26（檔名定案：`state.ncst`；格式名 NCSTATE 不變）

用家：`.NCSTATE` → **`.ncst`、`state.ncst`**，更清晰 → 已改。

- firmware `nc_state_boot.h`：`NC_STATE_PATH "/data/config/state.ncst"`（`.bak` 自動跟）。
- host test 臨時檔名同步；文件全部 `state.NCSTATE` → `state.ncst`；
  並加註：「檔名 state.ncst（短、清楚）；格式名仍然 NCSTATE，magic 唔變」。
- host test **23/23** 全綠；IDF build 成功。
- 上板（fw `a144855-dirty`、app `6e72798d`）：
  * `/config/state.ncst` = **124 B**、magic `"NCSTATE\\0"`（同之前一樣格式）；
  * 舊 `/config/state.NCSTATE` 及其 `.bak` 已刪（GET 確認 404）；
  * manifest 已修正（清走舊檔的 stale entry），`/config/state.ncst` 可見。
- 命名：**格式 NCSTATE（magic）、檔案 `state.ncst`、備份 `state.ncst.bak`**。

<a id="7-279"></a>

### 7.279 2026-11-26（P3 第一步：RAM store＋hit 對拍＋self-heal；status 見到）

用家：「繼續繼續」→ P3：state 載入 RAM store，hit 一定要同 JSON parse 結果**對拍**，
唔一致就當 miss 重寫（防舊 cache 靜默生效），並喺 status 顯示。

**新增**
- `nc_state_store.[ch]`：固定陣列 store（`NC_STATE_ENT`×64、bytes≤16）——
  put/get/find、`state_store_cb`（blob decode 直接入 store）、`from_recs`、
  **`cmp` 對拍**（回唔一致筆數＋first key；store 多出的舊 key 唔算）。
  全部 internal RAM：64×~24 B ≈ **1.5 KB 上限**（實際 18 筆 ≈ 430 B）。
- `nc_state_boot.c`：hit 時 load blob → store → `cmp`：
  * 全中 → hit，log「同 cfg 完全一致」；
  * 有唔同 → 當 miss，明示 `first key`、重寫（self-heal）。
- `status cfg`：新增 `"state":{"hit","cmp_ok","rebuilt","src","n","bytes","mism","first"}`。
- 新 host test `stateStore_test`（set/get/覆蓋/對拍/bytes 太長/store 滿/NULL），
  run_all **24/24 全綠**。

**上板驗證**（fw `87b13a0-dirty`、app `1c481edc`、idf=v6.1.1 WSL）
- 正常開機：`status cfg` → `state:{"hit":1,"cmp_ok":1,"rebuilt":0,"src":1910502425,
  "n":18,"bytes":124,"mism":0,"first":0}` → **18/18 完全一致**。
- **self-heal 測試**：下載 124 B state.ncst，將 `0x0C01`（LED enable）反轉並**重算
  正確 CRC**（格式合法、內容錯）→ PUT → reboot：
  * `state:{"hit":0,"cmp_ok":0,"rebuilt":1,"n":18,"bytes":124,"mism":1,"first":3073}`
    （first=0x0C01，即係改咗嗰個 key）→ 檔案自動重生，同原本 good 檔**逐 byte 一樣**；
  * 再開機 → 回 `hit:1, cmp_ok:1`。
- 證明：舊 cache 唔會靜默生效；壞檔／內容唔一致都會自動修復並大聲報。

**下一步（P3 剩餘）**：drivers／config 真正改讀 store（hit 時跳過 JSON parse）；
schema key table（path↔id）由 ncportgen 生成；`status` 加 store 命中率。

<a id="7-280"></a>

### 7.280 2026-11-26（P3 第二步：driver 真正由 state store 讀值）

用家：繼續 → 完成「driver 由 state 讀值」第一條真實消費者（render_task 的 LED），
同時統一 key id header＋read API。

**新增**
- `nc_state_keys.h`：key id **唯一 source of truth**（sys／I80／LED），boot 同 driver 共用。
- `nc_state_read.[ch]`：`nc_state_read_u32／i32／bool／str` —— 只回「store 真係有嘅值」，
  冇／型別唔啱回 false（呼叫端保留自己預設），**唔靜默轉型、唔截斷**。
- `nc_state_boot_store()`：把 RAM store 開放給其他 module（未 sync 回 NULL）。
- **render_task `led_cfg()`**：先照舊選 cfg（devices→defaults），再用 state store
  覆寫 LED 的 10 個 key（enable/backend/bus/lanes/px/fmt/clk/bitcells/t0h/t1h）；
  有覆寫就 log「燈鏈由 state.ncst（P3）決定：N 個 key」。
  → **driver 真係讀 state**，而唔係再讀 cfg struct。
- stateStore_test 加 read API 測試（有值／冇 key／型別唔啱／cap 唔夠／store 清空）。

**驗證**（fw `0827045-dirty`、app `08bce418`、idf=v6.1.1 WSL；host 24/24）
- OTA 後開機：`status cfg` → `state:{"hit":1,"cmp_ok":1,"n":18,"bytes":124,...}`；
- render 由 store 取到 LED 全部 key（10 個），LED 正常（user 可見）；
- 若 store 冇某 key（sparse）→ 自動保留 cfg 值，行為不變（安全 fallback）。

**下一步**：schema path↔id 生成（ncportgen）→ 擴展到 hardware 其他 unit →
最終 hit 時跳過 JSON parse（需要 schema 覆蓋 tasks/resources 後才做）。

<a id="7-281"></a>

### 7.281 2026-11-26（key schema 生成器＋SPI 擴充；run_all 驗 header 同步）

用家：可以自己驗證的就繼續 → 做 schema path↔id 生成器＋擴充 SPI／status store 數。

**新增**
- `schema/state-keys.json`：key **唯一 source of truth**（id／name／type／path／desc），
  現時 25 個：sys 3、I80 5、SPI 7、LED 10。
- `tools/gen_state_keys.py`：
  * 生成 `firmware/components/sys/state/include/nc_state_keys.h`（唔好手改）；
  * `--check` 驗 header 同 schema 同步；**`run_all.sh` 一開始就跑**，唔同步直接失敗；
  * 驗重複 id／name、未知 type、id 超出 u16。
- `nc_state_boot.c`：加 SPI records（enable／baud／phase／polarity／sck／mosi／miso）；
  SPI `enable=0` 時 cfg 的 `n_spi=0` → **唔會寫入**（sparse 語義：唔用就 0 byte）。
- `status cfg` 的 `state` 加 `"store":N`（RAM store 實際筆數）。

**驗證**（fw `708c6cb-dirty`、app `8dee95c5`、idf=v6.1.1 WSL；host 24/24）
- run_all 開頭 `state keys OK（25 個 key、schema v1）`；
- OTA 後開機：`state:{"hit":1,"cmp_ok":1,"n":18,"bytes":124,"store":18}`，
  `state.ncst` 仍 124 B —— Matrix 的 SPI `enable=0`，所以 SPI 7 個 key 唔會寫入
  （sparse 正確：schema 有 25 個 key ≠ 實際要存 25 筆）；
- reboot 後仍然 hit=1（冇無謂重寫）。

<a id="7-282"></a>

### 7.282 2026-11-26（生成期激活表編入 firmware；`status cfg` 見到 act）

用家：「你可以自己驗證的就直接繼續」→ 完成 2026-11-26 定案的「激活在生成期決定」：
ncportgen 生成的 activation 表**直接編成 `nc_port.c` 的 const 表**，firmware 讀它；
`preset_activation.json` 只係人睇的鏡像（同源、同 `src_hash`）。

**改動**
- `tools/ncportgen.py`：新增 `gen_activation_c()`——由同一份 activation 產生
  `nc_port_act_t s_act[]`（unit／level／enabled）＋`nc_port_activation()`、
  `nc_port_activation_src_hash()`；寫入 `nc_port.c`／`nc_port.h`。
- `main.c` `status cfg`：新增 `"act":{"src","n","en","units"}`（生成期決定、唔使開機猜）。
- 文件：state-activation.md 更新為「表由 ncportgen 編入 nc_port.c」。

**驗證**（fw `65fde01-dirty`、app `a7f02868`、idf=v6.1.1 WSL；host 24/24）
- `status cfg` → `"act":{"src":2718329389,"n":22,"en":4,"units":"usb,i2c,i80,led"}`
- 同 build 目錄的 `ncport_gen/preset_activation.json` 對數：
  `src_hash` 相同（2718329389；**build 有 project sdkconfig** 所以同手動跑
  ncportgen（0x014323ff）唔同——正常，兩者輸入唔同）；
  enabled units 一樣：`usb,i2c,i80,led`。
- 同時 `state` 仍 hit=1（n=18、bytes=124）→ activation 表同 state 機制並存無衝突。

<a id="7-283"></a>

### 7.283 2026-11-26（config hash 比對：FAT 同 build-time 預置一致性；status act.fat/match）

用家：可以自己驗證的就繼續 → 加「FAT JSON 同 build-time 預置 hash 比對」，
一眼睇到 activation 表係唔係對應目前 config（生成期 vs 現場改動）。

**改動**
- `ncportgen`：預置 JSON 文字先產生（同一份 bytes 寫檔＋計 hash）；
  新增 `nc_port_config_hash()`（crc32("hardware.json\\0"+bytes) →
  crc32("driver.json\\0"+bytes)，同 state 檔案層用同一條規則）。
- `main.c`：B02 之後 `cfg_fat_hash_sync()` 用同一 hashing 讀 FAT 的
  hardware.json／driver.json；唔同就 **大聲 warn**（activation 表係舊 build，
  改 enable 要 rebuild；其他值改完 reboot 生效）。
- `status cfg` 的 `act` 加 `"fat":<hash>,"match":0/1`。

**驗證**（fw `e29ebbf-dirty`、app `edceb8aa`、idf=v6.1.1 WSL；host 24/24）
- 未對齊時：`act.match=0`（fat≠build hash）→ 證實**發現到** FAT 係舊 preset；
- 將 FAT 的 hardware.json（5,763 B）／driver.json（2,703 B）換成 build-time
  preset 後 reboot：`act.match=1`（fat=2960301093）；
- 之後 `state` 因 config 改變 miss→重建（正常）；再 reboot：hit=1。
- 即係「FAT 最高權威」同「activation 生成期決定」兩件事都睇得到、唔會靜靜打架。

<a id="7-284"></a>

### 7.284 2026-11-26（開機分段量度：cfg 30.1 ms、state hit 8.2 ms、miss 寫檔 762 ms）

用家：可以自己驗證的就繼續 → 先量成本再決定「hit 時 skip JSON parse」。

**做法**：B02 包 `esp_timer_get_time()` 量 `nc_cfg_boot()`／`nc_state_boot_sync()`；
`status cfg` 加 `"t":{"cfg_us","state_us"}`。同時把 src_hash 改成
**parse 時順便計**（表驅動 CRC；檔名 `<layer>.json`，同 ncportgen 一致），
state sync 唔再重讀 13 KB JSON。

**實測**（Matrix、fw `5110f1a-dirty`、app `158f17f3`、idf=v6.1.1 WSL；3 次開機穩定）

| 階段 | 優化前 | 現在 |
|---|---:|---:|
| `cfg_us`（5 JSON parse＋型別化＋hash） | 29.1 ms | **30.1 ms**（+1 ms hash） |
| `state_us`（hit） | 24.4 ms | **8.2 ms**（−16.2 ms） |
| `state_us`（miss 寫檔） | — | **762 ms**（一次性；WL FAT） |

- 修正檔名後 `act.match=1`（FAT 同 build-time 預置一致）。
- 結論：skip JSON parse 最多省 ~30 ms，但要做齊 schema＋setter，風險高；
  **miss 寫檔 762 ms** 更值得先處理（延後到 boot 後寫；斷電只會下次再 miss）。

<a id="7-285"></a>

### 7.285 2026-11-26（省 WL 寫盤：hash 變但值一樣 → 唔重寫 state.ncst）

量到 miss 寫檔要 **762 ms**（WL FAT 寫 124 B＋commit），但好多「miss」只係
config 改咗同 state 無關嘅內容（comment／tasks／links…），值其實一樣。
→ 改為：**無論 hash 對唔對，都先載入舊 blob 對拍**；
- hash 對 + 值全中 → 真 hit；
- hash 唔對但**值一樣** → 保留舊檔、**唔寫盤**（status: hit=0, cmp_ok=1, rebuilt=0，
  `why="config hash 改咗但 state 值一樣"`）；
- 值有唔同／舊檔壞 → 才寫（唯一必要的一次性成本）。

**驗證**（fw `4efe9f8-dirty`、app `c804df10`、idf=v6.1.1 WSL；host 24/24）
- 原本：`t={"cfg_us":30415,"state_us":8265}`、state hit=1；
- `/config/system.json` append newline（hash 變、state 值不變）→ reboot：
  `t={"cfg_us":30126,"state_us":8283}`、`state:{"hit":0,"cmp_ok":1,"rebuilt":0,
  "src":4038124483,"n":18,"bytes":124}`；
  **state.ncst sha256 前後完全相同** → 真係冇寫盤（唔係 762 ms）；
- 還原 system.json → reboot：hit=1（正常）。

<a id="7-286"></a>

### 7.286 2026-11-26（統一狀態系統：階段總結文件）

用家：「先停低，將目前成果寫成總結／文件。」→ 已寫成
[`docs/03_notes/state-system.md`](docs/03_notes/state-system.md)，內容：

- 資料流（JSON→cfg→state.ncst→RAM store→driver）、四層保護＋`.bak`；
- NCSTATE 格式（26 B header、自描述 record、sparse、src_hash）；
- 已實作模組清單（codec／file／boot／store／read／schema 生成器／cfg hash／
  render 讀 state／activation const 表／status 欄位）；
- 激活（生成期決定）＋`status act` 語義（src/n/en/units/fat/match）；
- 量測：cfg_us 30.1 ms、state hit 8.2 ms、值有變寫檔 762 ms、值一樣 8.3 ms；
- 記憶體：state.ncst 124 B、RAM store ~430 B、**PSRAM 0**；
- 操作／驗證方法、測試 24/24、未做／已知限制（skip JSON parse、762 ms 寫檔、
  schema 覆蓋 links/tasks/resources 等）、主要 commits；
- 名詞對照（NCSTATE／NCLAYOUT；NCB2/NCC2/PXA2 已取消／暫緩）。

狀態：P2 完成（開機生成＋hit/miss＋self-heal＋值一樣唔寫）；
P3 進行中（RAM store＋driver 讀 state 已完成第一條；cfg 真正被取代仍未做）。

<a id="7-287"></a>

### 7.287 2026-11-26（schema registry：加／減能力只改一個地方；讀寫都經同一個 API）

用家：「我想要更系統化地有一個位置獲取讀寫 schema，讓更新添加減少能力更有系統。」
→ 把「key 名單」由散落的 C 常數變成 **schema registry**：一份 JSON 宣告，生成 runtime 表，
   boot／driver／工具全部經同一組查表＋驗證＋讀寫 API。

**改動**
- `schema/state-keys.json` v2：加 `units[]`（能力群組）＋每個 key 的 `unit`／`min`／`max`／
  `enum values[]`／`str max_len`；生成器驗「key 的 unit nibble == unit id」、範圍、enum 連續。
- `tools/gen_state_keys.py` 生成三份（`--check` 驗三份同步，`run_all.sh` 開頭跑）：
  `nc_state_keys.h`（id＋`NC_UNIT_*`）、`nc_state_schema_data.h`（型別／counts／CRC）、
  `nc_state_schema_data.c`（表：id／unit／type／min／max／enum／path）。
- 新增 `nc_state_schema.[ch]`：`nc_state_key()`／`nc_state_key_name()`／`nc_state_unit()`、
  `nc_state_key_in_range()`、`nc_state_schema_check()`（boot 同 set 共用同一條規則）。
- 新增 `nc_state_api.[ch]`（取代 `nc_state_read.[ch]`）：`nc_state_get_u32/i32/bool/str`
  （型別由 schema 決定）、`nc_state_set_u32/i32/bool/str`（驗型別＋範圍，失敗回
  `unknown_key`／`wrong_type`／`out_of_range`／`not_ready`／`no_space`）、`dirty` 計唔同 key。
- `nc_state_boot.c`：由 cfg 造完 records 後逐筆對 schema（`bad` 計數＋逐筆 log），
  防「code 加咗 key、schema 未加」的靜默 drift；同時開放可寫 store 給 `set`。
- `main.c` `status cfg` 加 `"schema":{"ver","crc","keys","units","bad","dirty"}`。
- 新增 host test `stateSchema_test`（查表／型別／範圍／enum／check／讀寫／dirty）；
  `stateFile_test` 在 macOS 要 `-D_DARWIN_C_SOURCE` 才有 `mkdtemp`（host 側修正）。

**驗證**（fw `6a5358a-dirty`、app `93c055d9`、idf=v6.1.1 macOS；host **25/25**）
- `status cfg` → `"schema":{"ver":2,"crc":4062868727,"keys":25,"units":4,"bad":0,"dirty":0}`；
- `state` 仍然 `hit=1, cmp_ok=1, rebuilt=0, n=18, bytes=124`（值冇變 → 冇重寫）；
- `t={"cfg_us":30354,"state_us":8297}`；`act.match=1`、四條 pixel 任務 `level=4 running=1`；
- reboot 後再查：`state hit=1`、schema 不變（持久性 OK）。

**過程中撞到的坑（重要，已寫入 AGENTS 排查表）**
- 第一次建置（冇 `--fresh`）重用咗 11/25 的舊 build dir `sdkconfig`：
  `CONFIG_ESP_MAIN_TASK_STACK_SIZE` 仍然係 **3,072**（11/26 `61293b7` 才改成 8,192），
  而正常開機實測 main stack 高水位 **4,980 B** → main task 爆棧 → panic 重開 loop，
  **USB 完全唔 enumerate、LED 全黑**（OTA 本身成功）。
- 用 `--fresh` 重建後即正常；`--fresh` 前後的 image 只差 32 B，所以「size 差唔多」唔代表
  config 一樣 —— 改過 `sdkconfig.defaults` 一律 `--fresh`，唔好靠增量 build。

**未做**：`set` 只改 RAM（reboot 仍以 JSON 為權威）；schema 覆蓋 links／routes／tasks／
resources 後才可以「hit 時 skip JSON parse」；`status schema` 逐 key 列表（工具用）未做。

<a id="7-288"></a>

### 7.288 2026-11-26（config 行為圖＋「可以設定什麼」一頁＋中央示範設定 S3×2）

用家：「畫圖或概念圖像我們的緩衝一樣描述現在的 config 行為，還有什麼 schema 可以設定什麼？
怎樣設定？順便建立一個中央的示範設定，暫時只有 S3 所以 S3 通用的有 PSRAM 和沒有 PSRAM 兩個版本。」

**做咗**
- 兩張生成圖（`tools/config_diagram.py`，數字／key 由程式讀，改 code 重跑即可）：
  * `docs/00_pm/config-layers.svg`：三來源（L0 硬體事實／build 預置／FAT live）→ B02
    型別化 → cfg struct → 4 個消費者 → `state.ncst`＋RAM store＋`nc_state_api` →
    底部「三種改法」（FAT／build／runtime set）＋權威鏈。
  * `docs/00_pm/schema-registry.svg`：`schema/state-keys.json` → 生成器 → 三份 C 檔 →
    查表／API；中間四個 unit 的 key 與範圍（直接由 schema 讀）＋讀寫語義／失敗碼；
    底部三種設定路徑＋未入 schema 清單。
  * PNG 版：`docs/assets/config-layers.png`、`docs/assets/schema-registry.png`。
- 新指南 `docs/02_guides/config-schema.md`：
  * §1 schema 覆蓋的 25 個 key（**由 `gen_state_keys.py --doc` 生成**，`--check` 驗同步；
    run_all 會檢查，所以唔會同 schema 漂移）；
  * §2 未入 schema 但可設的欄位（links／routes／tasks／resources／network／hardware 其餘段）；
  * §3 三種設定路徑（FAT live／build 預置＋Kconfig／runtime API）同生效時機；
  * §4 驗證清單（`status cfg` 的 state／act／schema 欄位）。
- 中央示範設定 `ports/presets/`（唔綁板、唔參與 make.py 掃描）：
  * `s3-generic-psram/`：2 lane × 256 px，環／packed 放 PSRAM；
  * `s3-generic-nopsram/`：1 lane × 64 px，全部 internal（**未上板**：手頭冇冇-PSRAM S3 板）；
  * 每個有 `sdkconfig.defaults`＋6 個 `data/config/*.json`＋README；頂層 README 有用法、
    差異表、驗證步驟、登記表。
- `tools/preset_check.py`：JSON 結構／version、schema 範圍（含 enum 寫名／index 兩種）、
  四層四任務（level=4、affinity 剛好一個 1）、兩版差異；`run_all.sh` 開頭跑。
- 文件：`docs/README.md`、`README.md`、`AGENTS.md` §3／§9／§17 加指針。

**驗證**
- `python3 tools/gen_state_keys.py --check` → schema／三份生成檔／doc 表同步（v2、25 key、4 unit、crc `0xf22a74f7`）。
- `python3 tools/preset_check.py` → `preset_check OK：2 個 preset、25 個 schema key 對過範圍`；
  兩版差異只有 4 個值（I80 data、num_pixels、LED.lanes、LED.px）。
- `bash tools/hosttest/run_all.sh` → **25/25**（開頭兩個靜態 check 都過）。
- 圖用 headless Chrome 出 PNG 目視檢查（兩張都冇截斷／重疊）。

**未做**：兩份 preset 都未逐項上板（psram 版可套落現有 Matrix 驗，但會蓋走現有 project 設定）；
`status schema` 逐 key 列表；schema 覆蓋 links／routes／tasks／resources。

<a id="7-289"></a>

### 7.289 2026-11-27（macOS 開發環境：IDF v6.0.3 → v6.1.1）

**為什麼**：`tools/testenv/policy.json` 要求 `v6.1.1`（compare=exact），而 macOS 一直
停在 v6.0.3（Windows `.idf`／WSL 早已是 v6.1.1）→ 同一份 code 兩個 image，數字唔可以互通。

**做了什麼**（`~/esp/esp-idf`）：

1. `git fetch --tags` → `git checkout v6.1.1`
2. **`git submodule update --init --recursive`**（關鍵；見下面陷阱）
3. `./install.sh esp32s3 esp32p4 esp32c3`（v6.1.x 的 Python venv 同工具鏈，esptool 5.7.0）

**陷阱（新，值得記）**：`git checkout` tag **唔會**更新 submodule 指標（`lib_esp32`／
`nimble`／`openthread`…共 11 個）→ `idf.py --version` 會報 **`v6.1.1-dirty`**，
而且 lib 版本同 tag 對唔上。跑完 `submodule update` 之後變回乾淨 `v6.1.1`。

**驗證**（macOS、`idf=v6.1.1`）：

- `idf.py --version` → `ESP-IDF v6.1.1`（無 `-dirty`）
- `python3 make.py doctor` → ✔（v6.1.1／esptool 5.7.0／pyserial 3.5／板 `/dev/cu.usbmodem1401`）；
  提示 3 個舊 build dir 的 sdkconfig 比 defaults 舊 → 要 `--fresh`
- `python3 tools/tenv.py brief` → `IDF：v6.1.1`，政策警告消失；`tenv verify` ✔
- `bash tools/hosttest/run_all.sh` → **25/25**
- **實測版本差**（同一份 code、同一 project、`--fresh`）：
  `ESP32-S3-SuperMini-LED-Textkit` **702.6 KB（6.0.3）→ 729.0 KB（6.1.1）＝ +27,008 B**，
  建置 54 s。歷史上的 Matrix +9,584 B／P4-ETH +24,688 B 仍然係 6.0.3→6.1.1 的參考值，
  但唔同 image 唔可以互相比。

**未做**：板上的 firmware 仍然係 **6.0.3 建的**（fw `30895f2`、app `85694f7c`）——
環境升級唔等於要即刻重燒；下次有 functional 改動時順手用 6.1.1 的 image 推上去即可
（預期行為一樣，但 `fw` 會變、size +27 KB）。→ **2026-11-27 已補，見 §7.290。**

---

<a id="7-290"></a>

### 7.290 2026-11-27（板上 firmware 推齊 6.1.1；macOS 側 OTA 只有 6.4 KB/s 的原因查清）

**為什麼**：§7.289 只升了環境，板上仍然係 6.0.3 建的 image（`fw 30895f2`／`app 85694f7c`）——
同一個 repo 兩顆 image 就係鐵律 12 講的情況。順手把 2026-11-25 起掛住的
「macOS OTA 只得 6.4–6.8 KB/s，待查」查清。

**做了什麼**（`idf=v6.1.1 (macOS)`、`ESP32-S3-SuperMini-LED-Textkit`、板 `/dev/cu.usbmodem1401`）：

1. 重建（**唔使 `--fresh`**：build dir 已經係 6.1.1）→ `PROJECT_VER=787baa5`，
   729.0 KB（`0xb63f0`＝746,480 B），比 00:39 那顆 **+0 B**——docs-only commit 唔會改 firmware。
2. 驗 image descriptor（唔靠工具自己印）：`version=787baa5`、`idf_ver=v6.1.1`、
   `sha256=6bff3bbcd1461c753932b69e50c3cdc5d1024c597230cb3a38140d250912da14`。
3. OTA：`BEGIN` 2.9 s（抹 729 KB）→ `WRITE` 108.8 s → `END` 驗證通過 → `APPLY`，`rst=3`。

**上板驗證**：

| 項目 | 值 |
|---|---|
| `status sys` | `fw=787baa5`、`app=94d81499`（舊 `85694f7c`）、`idf=v6.1.1`、`rst=3`、`heap=194,371` |
| `status tasks` | `render`／`pixel_encode_task`／`pixel_paint_task`／`pixel_effect_task` 四條 `level=4`、`started=1`、loop `running=1`；`nc4`／`net`／`hw_gpio` 照舊 |
| `status mem` | `nc4.reply0`／`usb.rx`／`i80.prd`／`mock.prd` 全部 `fill=0`，冇 OOM |
| 版本三方一致 | image descriptor `787baa5` ＝ OTA 印的 `version` ＝ `status fw` ✔ |

**新發現：macOS 側 OTA 慢唔係 OTA 的問題，係這條 VCP 的吞吐**

這塊板 `board.json` 的 `console = usb-serial-jtag`，NC4 的 `usb0` 亦走
**USB-Serial-JTAG**（`nc_cfg_chip.c`：esp32s3 `.usb_link="usb_jtag0"`、`NC_LINK_USBJTAG`），
唔係 TinyUSB CDC。macOS 上這條 VCP 實測 **~6.4 KB/s ＝ 64 B／10 ms**（同 payload 成正比）：

| payload | frame | `write()` | 收到回覆為止 |
|---:|---:|---:|---:|
| 64 B | 79 B | 0.1 ms | 13.4 ms |
| 1 KB | 1,039 B | 0.9 ms | 173.7 ms |
| 2 KB | 2,063 B | 0.2 ms | 333.9 ms |
| 4 KB | 4,111 B | 309.8 ms | 653.8 ms |

→ 4 KB 一個 chunk 要 ~640 ms；746,480 B ÷ 4 KB ＝ 182 chunk × 0.6 s ≈ 109 s，
同實測 108.8 s 對得上。

**判別實驗（兩個都做齊）**：

- `--window 4`（4 個 WRITE 在途、pipelining）：**113.0 s @ 6.5 KB/s**——冇改善
  → **唔係往返延遲，係每 byte 吞吐**。
- 細幀往返（`status sys` ×10，同一個 process 內）：median **12.9 ms**，所以 ping-pong 本身唔慢。

**結論**：macOS 側 OTA 就是 **~110 s／顆**（三次量測 110.6／103.3／108.8 s，三顆唔同 firmware
都一樣），唔關 hub／線材／firmware 事，係 macOS 對這條 USB-Serial-JTAG VCP 的排程
（64 B／10 ms）；**Windows 同一塊板、同一條線 168–173 KB/s**。要快就 Windows 側推，
或者改用 TCP transport。**`--window` 對這個瓶頸冇用，唔好再加 chunk。**

**未做**：macOS 為何係 64 B／10 ms（`bInterval`／`AppleUSBSerial` latency timer）未查到底；
要驗證可以將人格由 `NC_LINK_USBJTAG` 換成 TinyUSB CDC 做 A/B，但會動 USB 人格（影響
console／MSC），留返另一次。

---

<a id="7-291"></a>

### 7.291 2026-11-27（key id 改 u32；cache 失效改用「值」；熱路徑綁定位址；硬件覆蓋率對照）

**為什麼**：三件事一起做，因為都係同一個設計的前置：

1. PIN 有 48 支（P4 55）——4-bit index（0..15）根本放唔落，而且 P4／C3 的 I2S／I80
   數量同 S3 唔同，唔想再綁死。
2. `src_hash` 用「JSON 檔案 bytes」算 → 改一句 `_comment` 就清掉所有回寫值（而且
   `hit` 會永遠 0，因為 hash 一改語義就永遠對唔上）。
3. 用家要求「真正需要快速讀寫的可以直接攞位址，唔使每次查 key」。

**做了什麼**：

| 改動 | 檔案 | 內容 |
|---|---|---|
| key id u16→u32 | `schema/state-keys.json`＋`tools/gen_state_keys.py` | `domain(8)｜unit(8)｜index(8)｜field(8)`；25 個 key 重編（`0x00000002`…`0x000C000A`）；生成器驗 `id≠0`＋unit byte 對齊 |
| 型別放寬 | `nc_state_blob.h`／`store.h`／`schema*`／`api*`／`boot*` | `rec.key`／`ent.key`／`keydef.id`／所有 API 參數 → u32；blob decode 的 `(uint16_t)key` 截斷移除 |
| 值 hash | `nc_state_blob.c`＋`nc_state_boot.c` | 新增 `nc_state_blob_rec_crc()`；`src_hash` 改由「值集」算，唔再係 JSON bytes |
| hit 語義 | `nc_state_boot.c` | 判定只看值（`cache_ok && diff==0` → hit）；`src_hash` 降級為診斷／版本戳 |
| 熱路徑 | `nc_state_api.c/h` | `nc_state_bind_u32/i32()`：回傳 store 內值的 stable 位址 |
| 覆蓋率 | 新增 [`hw-coverage.md`](../03_notes/hw-coverage.md) | 三顆晶片真實資源 vs 380-key 大表；缺口＋成本 |

**驗證（host，25/25 全綠）**：

- `stateBlob_test` 加 `[9] rec_crc`（同值同 CRC、改值／改字串要變）
- `stateStore_test` 加 `[7] bind`（位址 stable、set 之後同一個 pointer 見到新值、
  型別唔對／未知 key／`out=NULL` 回 false）
- `stateSchema_test` 改驗 `(id>>16)&0xFF == unit`、未知 id 用 `0xFFFFFFFF`

**驗證（上板、`idf=v6.1.1`／`/dev/cu.usbmodem1401`／SuperMini-LED-Textkit）**：

| 階段 | 結果 | 意義 |
|---|---|---|
| S0 image（u32 id） | `rebuilt=1`、`mism=2`、`first=0x000C0001`（LED_ENABLE）、`bytes 48→50` | 舊 blob（u16 id）**自動重建**，冇靜默沿用；+1 B/key 同預估一致 |
| S1 image boot A | `hit=1`、`cmp_ok=1`、`src=769474519`、`bytes=50` | 值一樣 → hit（就算 blob 的 hash 係舊語義） |
| S1 image boot B | `hit=1`、`src` 一樣 | 重開機 hit 穩定；`schema crc=0x3A650CAA`、`bad=0` |
| 開機時間 | `cfg_us=24.3–24.5 ms`、`state_us=8.4–8.7 ms` | 同改動前一樣（state 仍然要讀檔對拍） |
| image size | 746,480 → 746,624（S0，+144 B）→ 747,264（S1，+640 B） | u32 key＋新函式；分區剩 52% |

**硬件覆蓋率（新發現，詳細見 hw-coverage.md）**：

- 大表（380 key）有 **4 個 unit 的通道上限寫錯**：`hw.i80` 2→**1**、`hw.i2s` 1→**2/3/1**、
  `hw.uart` 3→3/**6**/2、`hw.i2c` 2→2/**3**/1；`hw.pin` 48 只啱 S3（S3 45／P4 55／C3 22）。
- **真 bug 級**：`ports/project/S3/*/hardware.json` 有 `"ETH": {"driver": "rmii"}`，
  但 **S3 冇內建 MAC**（只有 P4 有）——enable 咗會 build／開機失敗。現時 `enable=0` 所以未爆。
- 大表**缺 9 類資源**：RMT／PCNT／MCPWM／ADC／TWAI／PARLIO／LCD(RGB)／touch／camera，
  合計 **+185 key**（380→565）；worst-case blob ≈ 5.1 KB（FAT 冇問題）。
- store 只載已啟動 unit（典型 30–60 key），但現時上限 64 筆**冇餘裕** → 建議四步內提到 96–128。

**未做**：activation 由 build-time 搬 boot-time（S4a/S4b，含 `not_active` 錯誤碼）；
commit 路徑（STATUS_SET 的 persist 位＋reboot 前 flush）；大表補齊 9 類；
`nc_state_apply_to_cfg()`（overrides 要在 B05 之前套入 cfg，否則 pin／freq 類 override 靜默失效）。

---

<a id="7-292"></a>

### 7.292 2026-11-27（狀態系統三合一圖：緩存前後、啟動次序、路線圖；帶 SMIL 動畫）

**為什麼**：§7.291 的三件事（u32 id／值集 CRC／activation 過濾）都是「隨時間變化」的
——緩存由 18 KB 降到 1.7 KB、開機次序有先後、路線圖有已完成／下一步。靜態圖只能講結果，
所以呢張圖加 SMIL 動畫（bar 生長、光點沿開機路徑、S2 呼吸）。

**產物**：

| 檔案 | 內容 |
|---|---|
| [`state-flow.svg`](state-flow.svg) | 1680×900，三格：① 緩存佔用（未過濾 vs 只載已啟動）② 開機次序（B02→state→**S2 apply_to_cfg**→B05→B08）＋activation 閘／miss 分支 ③ 路線圖 S0–S6＋四個不變量 pill |
| [`../assets/state-flow-2026-11-27.png`](../assets/state-flow-2026-11-27.png) | 上面那張的靜態截圖（動畫看不見時用） |
| [`tools/state_diagram.py`](../../tools/state_diagram.py) | 生成器；數字由 schema／§7.291 量測帶入，改完重跑就同步 |

**圖上帶出的三個數字**（同 §7.291 一致）：

- store：565 key × 32 B = **18,080 B**（上限 2,048 B → 第 65 筆之後靜默截斷）；
  activation 過濾後典型 **52 key = 1,664 B**（上限的 81%，餘 12 筆）。
- blob：現在 **50 B**；典型 480 B；worst 5,120 B。
- 開機：cfg parse **24.4 ms**、state merge **8.5 ms**（hit）。

**驗證**：SVG 用 `ElementTree` 驗 well-formed；真正渲染用瀏覽器開 `file://` 截圖
（1680×900，見 PNG），三格文字冇重疊、rail 唔壓 box 內文。

**未做**：圖上的 S2（apply_to_cfg）仍然是「未做」——畫圖唔等於做完，實作在下一步。

---

<a id="7-293"></a>

### 7.293 2026-11-27（state 只存數值：entry 32→12 B、字串退場、`s_store` 2,052→772 B）

**為什麼**：§7.292 的圖寫 70 筆 × 32 B，用家問「32 B 邊來的？為什麼要存字串？」
查完：`nc_state_ent_t` 每一筆都預留 `bytes[16]`（給字串），而且 `u`／`i` 各自 4 B
（同一筆只會用一個）。但 **firmware 早就已經有 enum**（`nc_px_format_t`＋
`nc_px_format_parse()`／`name()`），而 schema 本身就有 `enum` 型別——
字串只是 JSON 給人寫的輸入格式，不應該入 state。

**做法**：

| 改動 | 內容 |
|---|---|
| schema | `NC_KEY_LED_FMT`：`str` → `enum`（`ws2812／ws2812w／ws2815／ws2801／apa102`，＝`nc_px_format_t` 的 index） |
| store | `nc_state_ent_t` 32 → **12 B**：`key 4 + type 1 + pad 3 + union{u,i} 4`；`bytes[16]` 移除 |
| store 語義 | 收到 `NC_STATE_T_BYTES` → **明示 false**（state 只存數值；唔截斷） |
| schema API | 新增 `nc_state_enum_id(def, "ws2812")` → 0..4（名→index） |
| boot | `driver.json` 的 `"format": "ws2812"` 用 `enum_id()` 轉 index 才入 record；唔認得就 log 兼跳過 |
| render | `nc_state_get_u32(LED_FMT)` 取 index → `nc_state_enum_name()` 取名寫回 `fmt[]` |
| api | `nc_state_get_str()`／`set_str()` 退場（冇人再用） |

**驗證（host 25/25）**：

- `stateSchema_test`：`LED_FMT` 是 enum（`n_enum=5`）、`enum_id("apa102")==4`、
  `enum_id("nope")==-1`、`in_range(4)` 過／`in_range(5)` 拒、`str_ok()` 對 enum 回 false
- `stateStore_test`：`BYTES` 明示拒絕、enum 讀寫、`bind` 型別唔對改用 sint key 驗

**驗證（build＋上板，`idf=v6.1.1`／SuperMini-LED-Textkit）**：

| 項目 | 之前 | 之後 |
|---|---:|---:|
| `sizeof(nc_state_ent_t)` | 32 B | **12 B** |
| `s_store`（`nm` 量到） | `0x804`＝2,052 B | **`0x304`＝772 B（−1,280 B internal RAM）** |
| `s_recs`（開機暫存） | 768 B | 768 B（不變，blob 相容） |
| 字典表（flash） | `0x384`＝900 B | 900 B（不變，仍在 `.flash.rodata`） |
| image | 747,264 B | 747,296 B（+32 B） |

上板：`status sys` `fw=ee16d71-dirty`／`app=54774e80`／`rst=3`；
`status cfg` → `state{hit:1, n:5, bytes:50}`、`schema{keys:25, crc:0x74B03B1D, bad:0}`。
（LED_FMT 唔在這塊板的 records 內，所以 blob 值不變 → 正確地 hit。）

**容量結論**：Matrix 典型啟動 **70 筆**（sys 12＋PIN 6×3＋I80 22＋LED 10＋UART 6＋PWM 2），
70 × 12 = **840 B**；但現時上限 64 筆（772 B）仍然唔夠 → **S4 要一齊提到 96 筆＝1,156 B**。

**未做**：store 64→96（S4）；如果真的需要用戶自訂字串（SSID／裝置名），另設小字串池，
唔好再回到「每筆預留 16 B」。

---

<a id="7-294"></a>

### 7.294 2026-11-27（把「只用一次的 768 B」搬去 PSRAM；store 上限 64→96；state 佔 SRAM 2,820→1,160 B）

**為什麼**：用家要求「字典表可以放 PSRAM，不要浪費寶貴的 SRAM，容量亦要鬆動一點」。

**先講事實（ELF 量到）**：

| 東西 | 大小 | 位置 | 佔 SRAM |
|---|---:|---|---:|
| 字典表 `nc_state_schema_keys`＋字串 | 900 B（565 key 約 12 KB） | `.flash.rodata`（0x3c0a31e8） | **0 B**（flash XIP，唔使搬） |
| 值 store `s_store` | 772 B → **1,156 B** | `.dram0.bss` | 1,156 B（熱路徑） |
| 開機暫存 `s_recs`（32 筆 record） | **768 B → 4 B** | `.dram0.bss` → **PSRAM** | 4 B（pointer） |

真正浪費的不是表，是 `s_recs`：只在 B02 sync 用一次，之後永久閒置。

**做法**：

- `nc_state_boot.c`：`s_recs` 改成 `heap_caps_malloc(MALLOC_CAP_SPIRAM)`（開機一次）；
  冇 PSRAM 的板（C3）用 `#if CONFIG_SPIRAM` compile-time 回 internal 靜態陣列；
  PSRAM 分配失敗 → **明示 log＋跳過 state sync**（cfg／JSON 仍然權威，唔會靜默）。
- `NC_STATE_STORE_MAX` **64 → 96**：Matrix 典型 70 筆，64 會截斷。

**量測（`nm`＋上板）**：

| 項目 | 之前 | 之後 |
|---|---:|---:|
| `s_store` | `0x304`＝772 B | **`0x484`＝1,156 B**（96 筆） |
| `s_recs` | `0x300`＝768 B | **`0x4`＝4 B**（768 B 在 PSRAM） |
| **state 佔 SRAM 合計** | **2,820 B** | **1,160 B（−1,660 B，−59%）** |
| 字典表 | 900 B flash | 900 B flash（不變） |
| image | 747,296 B | 747,440 B（+144 B） |
| 上板 `h_ps` | 2,067,388 | **2,066,628（−760 B ≈ 768 B PSRAM 被用）** |
| 上板 state | hit=1、n=5、bytes=50 | 一樣（hit=1、n=5、bad=0、t=24.2/8.7 ms） |

**結論**：唔需要把字典表搬去 PSRAM（它已經 0 RAM）；要搬的是「只用一次的暫存」。
SRAM 由 2,820 → 1,160 B，同時容量由 64 → 96 筆（更寬鬆）。

**未做**：如果將來有「runtime 可改的表」（例如動態 device 清單），才用
`EXT_RAM_BSS_ATTR`（要開 `CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY`）或 PSRAM heap；
現時字典是 const，放 flash 最省。

---

<a id="7-295"></a>

### 7.295 2026-11-27（字典覆蓋剩餘配置：links／routes／tasks／wifi；新增 class＝value／struct）

**為什麼**：硬件（380 key）之外，剩下四層完全冇入字典——`system.json` 的
links／routes、`network.json` 的 wifi、`tasks.json` 的任務。用家要求逐層收進來。

**先分類（關鍵決定）**：

| 類 | 是什麼 | 處理 |
|---|---|---|
| **value** | 開機由 cfg 造 record 入 store、可回寫、熱路徑會讀 | 入 store（現 26 個） |
| **struct** | 由 cfg **直接消費一次**（net_lines／router／task manager 開機讀完就唔再用） | **只登記入字典**，唔入 store（現 135 個） |

理由：把 struct 類塞入 store 只會抄一份、仲要多 135×12＝1,620 B SRAM，冇任何好處。

**新增 unit／key（25 → 161 key、4 → 8 unit）**：

| unit | key 數 | 內容 | class |
|---|---:|---|---|
| `net`（1） | 3 | wifi enable／timeout_s／mode（ssid／pw／ip／credentials 留 JSON） | struct |
| `link`（2） | 64 | 8 條 × 8 欄：enable／kind／index／msc／port／iface／service／mem | struct |
| `route`（3） | 8 | 8 條 × decode 目標 bitmask（bit0=decode0；0=只轉發） | struct |
| `task`（4） | 60 | 20 條 × level／affinity／prio | struct |
| `sys`（0） | **+1** | `cID`（u16，0＝由 MAC 推導；JSON 的 "F5F9" → 0xF5F9） | **value** |

生成器加 `class`：`nc_state_keydef_t.cls`（`NC_STATE_CLS_VALUE／STRUCT`）、
`NC_STATE_KEY_VALUE`／`NC_STATE_KEY_STRUCT`；`gen_state_keys.py --doc` 的一覽表加 class 欄。

**量測（`idf=v6.1.1`／SuperMini）**：

| 項目 | 之前 | 之後 |
|---|---:|---:|
| schema key／unit | 25／4 | **161／8** |
| 字典表（`.flash.rodata`，`nm`） | 0x384＝900 B | **0x16A4＝5,796 B**（仍 **0 SRAM**） |
| value／struct | — | **26／135** |
| `s_store`／`s_recs` | 1,156／4 B | 一樣（struct 唔入 store） |
| image | 747,440 B | 760,560 B（+13,120 B，主要係字典字串） |

**兼容修正**：`tools/preset_check.py` 對數值 key 收到空字串（`"cID": ""` = 由 MAC 推導）
本來報錯，改成「空字串＝未設定，跳過」。

**未做**：net／link／route／task 的 record 產生（要等 S2 `apply_to_cfg()` 之後才有意義——
現時 net_lines／router／task manager 都係直接讀 cfg，唔讀 state）。

---

<a id="7-296"></a>

### 7.296 2026-11-27（S2–S6 一次過：apply_to_cfg／回寫／activation／大表 9 類／覆蓋率工具）

**S2 `nc_state_apply_to_cfg()`**：B02 之後、**B05 之前**把 store 的 value 蓋回 cfg
（sys 3＋cID、I80 5、SPI 7、LED 10）；render_task 手寫讀 key 的 50 行**已刪**，
統一由 cfg 拿 merge 後的值。cfg 新增 `nc_cfg_system_mut()/hardware_mut()/devices_mut()`
（明文只准開機階段用）。

**S3 回寫（語義＋實作都修正過）**：`nc_state_persist()`／`nc_state_persist_path()`；
`STATUS_SET` 支援 `{"state":{"key","value","persist":1}}`。**三個實測踩到的坑**：

1. **同名覆蓋**：原本叫 `nc_state_commit()`，但 `nc_state.c` 有個 NVS 世代的同名函式
   → linker 揀舊那個，寫入回 OK 但 blob 冇變（set 25 → 重啟 20）。改名 `nc_state_persist()`。
2. **爆棧**：`recs[96]×24 B = 2,304 B` 放 stack，而 `STATUS_SET` 喺 decode 任務（3,072 B）
   執行 → `rst=4` panic。改 heap；**再往下一層**：FAT 寫入路徑（VFS／FatFS）本身都超
   3 KB stack，所以最終設計係 **decode 只排隊、main 喺 reboot 前落盤**。
3. **判定條件**：原本用「cfg 同 blob 值唔一致」做重建條件 → 回寫值一 reboot 就冇。
   改成 hash 對得上 ＝ state（override）贏；hash 唔同 ＝ JSON 贏。

| 情況 | 判定 |
|---|---|
| blob `src_hash` ＝ cfg 值集 hash | **state（override）贏**：保留 blob 值，只 prune 停用 unit 的舊記錄 |
| 唔同（config 改過） | **JSON 贏**：重建，回寫值清掉（可預期） |
| 冇檔／壞檔 | 重建 |

reboot 指令：`dirty>0 || persist_pending` 時先落盤再 restart。

**S4 activation（開機由 cfg 決定）**：`nc_state_active_units()` mask；
sys／net 永遠啟動；I80／SPI 要 `enable`；LED 要 `devices.present && led_decl && led.enable`。
未啟動 unit 唔造 record、`set` 回 **`not_active`**。上板實測：LED px → `not_active`；
`inactive=22`（LED 10＋I80 5＋SPI 7）。

**S5 大表 9 類**：新增 unit rmt(32)／pcnt(12)／adc(60)／twai(15)／mcpwm(12)／
parlio(6)／lcd(12)／touch(28)／cam(8)＝**185 key**（class=struct，未有 driver 消費）。
schema：**161 → 346 key、8 → 17 unit**（2026-11-27 同日把 `task` 移出字典 → **286 key／16 unit**，
見 §7.297）。

**S6 覆蓋率工具**：新增 `tools/schema_coverage.py`
（`--config` 逐 key resolve、`--write docs/03_notes/schema-coverage.md`、
`--template` 由 schema 生成全部 key 的模板 JSON）；
模板寫入 `ports/presets/_schema-template/data/`（`_` 開頭＝參考模板，`preset_check` 跳過）。
Matrix 實測：**hit 52/346、type 0**（其餘 missing 係未用到的 hardware 類）；
`preset_check` 由 2 個 preset 驗到 **346 個 schema key**。

**上板（SuperMini，`idf=v6.1.1`）**：

| 項目 | 結果 |
|---|---|
| 開機 | `state{hit:1,n:4,store:6→4,apply:4,inactive:22}`；`sys{frame_ms:20,px:64,cid:"52E4"}` |
| set frame_ms=25 + persist | `ok；已排隊，reboot 前落盤` |
| **reboot 後** | `fm=25`、`sys.frame_ms=25`、`hit=1`、**`cmp_ok=0`**（state 贏）、`rst=3` |
| set LED px（未啟動） | `not_active`（S4） |
| 還原 20 → 排隊 → reboot | `fm=20`、`cmp_ok=1`（同 cfg 一致） |

---

<a id="7-297"></a>

### 7.297 2026-11-27（把 `task` 移出字典：任務／效果係熱插拔，字典一定失效）

**用家指正**：任務管理器會隨時熱插拔（`.nct`），字典一靜態化就失效；應該「拿管理器提供的
ID 去問它叫什麼」。效果器同理（`.nce`，目前幾條固定曲線，更適合掃描後再給 key）。

**做了什麼**：

- `schema/state-keys.json` **移除 `task` unit（60 key）** → **346 → 286 key、17 → 16 unit**；
  image **−5,264 B**（字典字串為主）。
- 新增**動態 key**機制（`nc_state_name_hash()` FNV-1a、`nc_state_key_is_dyn()`、
  `nc_state_dyn_set_s32()/get_s32()`）：`key = 0xF0<<24 ｜ hash24(name)`。
  名係跨開機穩定的身份，插模組／改次序都唔會令舊值對錯人。
- `nc_state_store_prune()` 保留 0xF0 域（否則開機 prune 會掃走任務值）。
- 設計與落地清單：[`state-dynamic-keys.md`](03_notes/state-dynamic-keys.md)。

**為什麼唔用 index**：插一個任務 → index 位移 → 舊值對錯任務（比冇值更危險）。
**未做**：任務管理器／效果管理器實際用 name-hash 讀寫（要同 `nc_task_list_json()`、
`.nce` 掃描對齊）、碰撞自查 log、孤兒值清理。

---

<a id="7-298"></a>

### 7.298 2026-11-27（靜態／動態緩衝分開報；plan 已經係「量度後申請」）

**用家要求**：把「固定預留一大塊靜態」同「按掃描量度動態申請」分開。

**查清現況**：緩衝其實已經有兩層——

| 類 | 內容 | 大小由誰定 | 實測（SuperMini） |
|---|---|---|---|
| 靜態 `.bss`／`.data` | 核心結構、固定表、小陣列 | C 宣告（開機前定死） | bss ≈104 KB、data ≈39 KB（linker symbol 量） |
| 動態 plan carve | per-link rx、模組 arena、pixel ring、reply frame | 服務 `nc_plan_declare()` 用 cfg／掃描值宣告 → 每 class 一次 carve | `decl=4`、`int=5,280 B`、`psram=2,615 B` |

所以「動態」不是新功能，而是一直在 plan 裡；之前文件寫「開機一次要齊」令人誤會成
「一定要預留最大量」。

**今次改動**：`status mem` 加 `static:{bss,data,total}`（用 linker symbol `_bss_start/_bss_end/
_data_start/_data_end` 實量，唔係估算），令「靜態 vs 動態」可以一眼對數。

**分界規則**（寫入 `docs/03_notes/buffers.md` §12）：細＋永遠要＋唔跟設定 → 靜態；
大＋跟 cfg／掃描 → plan 宣告；熱插拔數量（任務／效果）→ heap／plan ＋ 動態 key。

**未做**：模組 arena 仍然用固定上限；效果數量要掃完 `.nce` 才知——下一步把 plan 的
宣告時機推遲到掃描之後，bytes 由實測數量算。

---

<a id="7-299"></a>

### 7.299 2026-11-27（模組 arena 由掃描量決定：512 KB → 32 KB 起）

**延續 §7.298**：最後兩塊「固定上限」的第一塊——`ncm.arena` 以前無條件宣告
`NC_MOD_ARENA_MAX = 512 KB`。

**改法**：B06 掃描 `.nce`／`.nct` 時順便累加檔案大小（`nc_mod_scan_t.bytes`）；
`nc_mod_arena_bytes(scan) = clamp(檔案合計 + 模組數×1 KB, 32 KB, 512 KB)`，32 B 對齊。
`task_ncm_declare()` 用這個值宣告，boot log 印「掃到 N 個、檔案 B B → 宣告 A B」。

**量測**：tests 映像、SuperMini（裝置冇任何模組）→ `ncm.arena = 32,768 B`
（原本 524,288 B，**省 480 KB PSRAM**）。host `mod_test` 加四條斷言：空 → MIN、
NULL → MIN、2 個 5,000 B → 合計＋2 KB 且 32 對齊、超大 → MAX。

**未做**：效果層自己的 px×lane 緩衝已經跟 cfg；`.nce` 載入後的效果值流仍然共用 arena，
下一步才把它也納入 plan（等效果管理器掃描落地，見 `state-dynamic-keys.md`）。

---

<a id="7-300"></a>

### 7.300 2026-11-27（緩衝地圖：邊啲寫死、邊啲掃描；四個調查發現）

**圖**：[`buffer-map.svg`](buffer-map.svg)／PNG `docs/assets/buffer-map-2026-11-27.png`
（`python3 tools/buffer_diagram.py`；三塊：兩層對照／開機時序／逐項清單）。

**實測（SuperMini、release、`status mem`＋`nm`）**：

| 類 | 量 | 來源 |
|---|---:|---|
| 靜態 `.bss`＋`.data` | **143,559 B**（bss 104,272／data 39,287） | 編譯期（RTOS／lwIP／Wi-Fi／驅動骨架） |
| 動態 plan | **7,895 B**（reply0 2,615 psram；usb.rx 4,128＋i80.prd 576＋mock.prd 576 int） | cfg／核數／px×lane |
| 額外 nc_buf | ~~4,128 B（`usb0.rx`）~~ → **0**（§7.301 查清：同一塊記憶體重複登記） | — |
| flash 字典 | **12,404 B** | `.flash.rodata`，0 SRAM |

靜態佔 92.3%、動態 7.7%——所以「預留一大塊」的印象主要來自 RTOS 骨架，唔關業務緩衝事。

**四個發現**：

1. **`usb.rx` 同 `usb0.rx`**：§7.301 查清係**同一塊記憶體**（USJ parser 用 link 名再包一次），
   只係重複登記、帳目多算 4,128 B；已加 `nc_buf_find_region()` 去重，**冇 4 KB 浪費**。
2. **`mock.prd` 576 B 在 release 仍然建立**：測試後端唔應該出現在 production；可條件編譯省 576 B。
3. **`ncm.arena` 已經係掃描量**（0 模組 32,768 B，原 512 KB）——§7.299 生效。
4. **`nc4.reply0` 2,615 B 係按 decoder 數宣告**：單核只 1 條（雙核才 2 條），已經係彈性做法。

**結論**：真正「寫死」只有 RTOS／網絡骨架 143.6 KB；業務緩衝（12 KB）全部可以由 cfg／掃描
決定，而且 plan 的 bytes 喺 declare 之前就係實數，冇「先要一大塊再算」的步驟。

---

---

[← 上一頁](page-02.md) · [索引](../status.md) · [下一頁 →](page-04.md)
