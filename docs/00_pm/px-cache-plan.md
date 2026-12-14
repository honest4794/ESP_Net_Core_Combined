# 像素資產快取（RAM 表）統一計劃 — v4

> **2026-12-14**：本文件經多輪討論後重寫。規則以本文件為準；
> 圖見 [`px-cache-flow.html`](px-cache-flow.html)（PNG：`px-cache-flow.png`）。
>
> **For agentic workers:** 照 Task 順序做；每步勾 `- [ ]`。
> 每個 Task 做完要 `bash tools/hosttest/run_all.sh` 全綠（**本機環境 bash 被封，需在可跑 bash 的環境補跑**）。
>
> **硬約束**：`0xF0xx` 係測試／量測指令區（AGENTS §6）——**快取正確性唔准依賴 `0xF06F`**。

**Goal:** 把 RAM 解析表（`s_maps`／`s_modes`／`s_show`）變成有版本、有自動失效、有單一寫入者的快取；所有組件改為「搵狀態管理員攞參數」，唔再各自讀 JSON／各自揸一份。

**Architecture:** 開機掃 FAT 下所有 `*.json`，用 sha256 對 cache hash 和 default hash 決定：用 cache／重建／用預設。有效值寫入 cache（值＋輸入 hash），由狀態管理員作為唯一參數入口。

---

## 1. 開機判斷規則（最終版，4 條）

| # | 條件 | 結果 |
|---|---|---|
| ① | `file_hash == cache.hash` | 直接用 cache（唔讀 JSON、唔 parse） |
| ② | `file_hash == default_hash`（同出廠一樣＝從未配置過） | **有 cache → 用 cache；冇 cache → 建立 cache**（由預設值寫入，hash=default_hash） |
| ③ | hash 同 cache、同預設都唔同（真係改過） | **重建**：parse JSON → 成功就寫 cache（記新 hash）→ 用新結果 |
| ④ | JSON 損毀（parse 失敗） | 用預設 |
| ⑤ | 檔案唔存在 + cache 有 | 直接用 cache（內容係空都算有效） |
| ⑥ | 檔案唔存在 + 冇 cache | 用預設 |

**已確認嘅語義：**
- 缺檔有 cache → 保留 cache（**唔等於**還原預設）。
- 損毀 → 預設（安全：系統唔改 `.json`；設定變更經系統／恢復備份）。
- 同預設一樣 → 有 cache 就用 cache，冇才建立。

---

## 2. 生命週期（統一狀態機）

```
EMPTY ──①建立──▶ VALID ◀──③重建成功── STALE ◀──②hash變── VALID
                    │                    │
                    └──⑦讀取(0成本)      └──④損毀──▶ DEFAULT
                                   EMPTY ──⑥冇檔冇cache──▶ DEFAULT
```

- **讀取** = ⑦：必須 VALID 且 key 相同（或「缺檔但有 cache」）。
- **建立** = ①：只喺 EMPTY（開機第一次）。
- **重建** = ②→③：key 變才做，**只喺 owner 任務、只做有變部分**。
- **預設** = ④／⑥：損毀，或完全冇檔又冇 cache。

三條硬規則：
- **R1** 熱路徑只准 hit（paint 每幀、effect 每 tick 唔准 parse／opendir）。
- **R2** 只有 owner 可以 build；`get()` 唔會代你建。
- **R3** 失敗要明示（log／status），唔准靜默變空表。

---

## 3. 七個 slot（集中表）

| slot | owner | key | 備註 |
|---|---|---|---|
| `cfg` | boot | `cfg_fat_hash`（已有） | B02 尾 |
| `ui_pages` | lvgl | res gen | |
| `px_assets` | pixel_effect | gen／manifest sha | 唯一向外讀碟 |
| `px_mode_catalog` | pixel_effect | 跟 `px_assets` 同 gen | 派生（零 IO） |
| `px_names` | pixel_effect | 跟 `px_assets` 同 gen | 派生 |
| `px_layout` | pixel_paint | mode+map+px+assets+gen | keyed-set（多 key） |
| `res_index` | file_action | — | NCMANIF（已有） |

**失效觸發**：FAT 事件（`manq` SET/DEL）為主路徑；每 N 秒掃 FAT 下所有 `*.json`（stat mtime/size）為保險，有變就補一筆 `SET`。

---

## 4. Task 進度

- [x] **Task A（Phase A）**：新增 `firmware/components/sys/cache_tbl/`（`nc_cache_tbl.{h,c}`；原本叫 `sys/cache`／`nc_cache.h`，因同既有 `sys/nc_cache` 撞名而改名），
      slot 表 7 個＋狀態機記錄 API＋`status cache`；`main.c` 登記 `cfg`、`pixel_paint_task` 登記 `px_assets`；
      host 測試 `tools/hosttest/cache_test/` 加入 `run_all.sh`。**零讀取路徑改動**。
      （已驗：host 全綠含 cache_test；WSL2 IDF v6.1.1 build OK；OTA fw=2bf57125；status cache 7 slot、cfg=valid。）
- [ ] **Task B**：`nc_px_assets_gen()`＋layout cache key 加 gen
- [ ] **Task C**：自動失效（manq／週期 `*.json` 核對 → STALE → 唯一 writer reload）
- [ ] **Task D**：收走 `nc_px_layer_clear()`、paint apply 核對 gen
- [ ] **Task E**：狀態管理員鍵值／寫入權（下一輪設計）

---

## 5. 驗收（每 Task）

| 項目 | 命令 | 通過標準 |
|---|---|---|
| Host 測試 | `bash tools/hosttest/run_all.sh` | 全綠，含 `cache_test` |
| 建置 | `python3 make.py build ESP32-S3-Control-Panel-F --project ESP32-S3-Control-Panel-F-ModeTest` | rc=0 |
| 上板 | `python3 tools/ota.py ...` | `status cache` 見 7 個 slot、cfg＝valid |

---

## 6. 唔做（本計劃之外）

- ❌ 搬 studio 分支嘅 `nc_state_files` listing cache（＋10 KB static、cache 錯層）。
- ❌ 把 FS 操作由 `sw/pixel` 搬走。
- ❌ paint 10 個 `0xF0xx` bench handler 搬去 `components/bench/`。
- ❌ 引入 NCSTATE key（下一輪：狀態管理員）。
