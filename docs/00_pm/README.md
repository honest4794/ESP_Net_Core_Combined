# docs/00_pm/ — 項目管理層

這一層只回答三個問題：**做到哪了？接下來做什麼？為什麼當初這樣決定？**

它不放技術細節。技術細節在隔壁三層。

---

## 放什麼 / 不放什麼

| 放這裡 | 不放這裡（去哪） |
|---|---|
| 現況快照（數字、已完成、卡住的事） | 協議規格 → `01_protocol/` |
| 路線圖 / 分期 / 里程碑 | 操作步驟、怎麼 build、怎麼測 → `02_guides/` |
| 決策紀錄（選了什麼、放棄什麼、代價） | 設計原理、架構推導 → `03_notes/` |
| 待辦、風險、開放決策 | 程式碼 → `firmware/` |

判準：**「這件事讀完會不會讓你少寫一行程式？」**
會 → 那是 `03_notes/`。不會、但會讓你少走一段冤枉路 → 才是這裡。

---

## 現有文件

| 文件 | 性質 | 更新時機 |
|---|---|---|
| [status.md](status.md) | **分頁索引（2026-12-22 起，§7.917）**：最新 §、頁碼表、全 § 目錄；內容頁係 [`status/page-01…10.md`](status/page-01.md)（每頁 100 個 §）、原頭部 1–9 節 → [`status/overview.md`](status/overview.md)。搵 §：`python3 tools/status_pages.py find 780` | 每次量測 / 每個 Phase 結束 |
| [state-ownership-plan.md](state-ownership-plan.md) | **下一階段方向草案（未實作）**：state manager 現況審計＋per-leaf producer／task 控制範圍／所有人可讀 status 的提案、接口、phases、待用家拍板問題；**cache dictionary owner 分開** | 下一階段設計討論 |
| [gap-review.md](gap-review.md) | **缺口清單**：固件功能面 10 條硬缺口、半成品、工程債；§6 是 `/host/` 定位與遷移方案 | 每次補完一條缺口時 |
| [roadmap.md](roadmap.md) | **計劃**：Phase 0–5 現況（0／1 已完成）、非目標、開放決策 | 改變優先順序時 |
| [test-register.md](test-register.md) | **測試冊**：每個功能／測試的收納層級（L0–L3）、驗證證據、性能數字 | 每次驗證／收納時追加 |
| [goal-hardware-acceleration.md](goal-hardware-acceleration.md) | **終極目標**：L3 硬件加速的定義、S3/P4 能力表、里程碑 M1–M5、量測方法 | 里程碑推進時 |
| [briefing-2026-11-22-sdio-nc4.html](briefing-2026-11-22-sdio-nc4.html) | **對外彙報（17 頁，單檔可離線）**：SDIO 1-bit／4-bit、chunk、buffer 三組實測＋判讀；NC4 四個機制、域↔零件對照、兩條控制路徑、易錯點。← → 換頁、F 全螢幕、可印 PDF | 有新量測或新零件時 |
| [px-cache-plan.md](px-cache-plan.md) | **（已被統一 dictionary 取代，保留作歷史）快取系統 final v2 設計／收尾（2026-12-15）**：`.ncc` 年代；現行權威在 [`../03_notes/cache-files.md`](../03_notes/cache-files.md)＋[`../03_notes/cache-dictionary.md`](../03_notes/cache-dictionary.md)；更舊 plan 在 [`../04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md) | 只作歷史 |
| [state-mgr-map.html](state-mgr-map.html)（PNG：[state-mgr-map.png](state-mgr-map.png)） | **歷史圖（2026-12-14，已過時）**：當時 manager 仍係 cache owner（有 `data`／KV／`get`／`peek`）、layout 用 `assets_gen`、cfg cache ver 1、UI cache 永遠 miss、`schedule.ncc` 未入索引。**睇現況請用 [`cache-files.md`](../03_notes/cache-files.md)＋[`status.md`](status.md) §7.783**；本圖只作歷史參考 | 歷史參考（唔再更新） |
| [boot-cache-map.html](boot-cache-map.html)（PNG：[boot-cache-map.png](boot-cache-map.png)／GIF：[boot-cache-map.gif](boot-cache-map.gif)） | **Phase A 歷史快照（已過時）**：B01–B11 開機時間線、當時 actual cache ⇄ `cache_tbl` 2／7 接線；睇現況請用 [`cache-files.md`](../03_notes/cache-files.md)＋[`status.md`](status.md) §7.783 | 歷史參考（唔再更新） |
| [px-cache-flow.html](px-cache-flow.html)（PNG：[px-cache-flow.png](px-cache-flow.png)） | **歷史流程圖（2026-12-14）**：當時快取流程；已被 final v2 取代（見 [`cache-files.md`](../03_notes/cache-files.md)） | 歷史參考（唔再更新） |

### 圖（由 `tools/*_diagram.py` 產生，唔好手改）

| 圖 | 內容 |
|---|---|
| [boot.svg](boot.svg) | 開機 11 階段：每階段做什麼／決定什麼／產出／失敗（詳細版） |
| [boot-cores.svg](boot-cores.svg) | 決策表（D1–D12）＋核落點（core0／core1）＋唔啟動矩陣＋B02 總閘 |
| [core-timeline.svg](core-timeline.svg) | 每階段時間、核在做什麼、緩衝佔用 |
| [architecture.svg](architecture.svg) | 抽象架構：七層、一幀旅程、排程、契約、初始化次序 |
| [network-lines.svg](network-lines.svg) | 網絡線路層：line → service claim → decoder／HTTP static |
| [buffers.svg](buffers.svg) | 緩衝拓撲與記憶體帳 |

### 維護規則

`status.md` 自 2026-12-22 起**分頁**（每頁 100 個 §）：`status.md` 係索引；新一節加去
最後一頁（`status/page-NN.md`）尾（heading `### 7.N ...` 前加 `<a id="7-N"></a>`），
再跑 `python3 tools/status_pages.py index` → `check`。舊節保留做歷史，唔覆蓋；
想知「現在」睇最新一節。搵舊 §：`python3 tools/status_pages.py find 780`。

`roadmap.md` 只記「還沒做／已定案」的決定。做完的項目移到 `status.md` 的已完成區，
或直接刪掉（git 有紀錄）。

---

## 之後可能要加的

目前只有兩份。當專案變大時，這幾種東西值得獨立成檔：

- `decisions/` — 架構決策紀錄（ADR）：一頁一個「為什麼選 A 不選 B」，格式固定
  （背景 / 選項 / 決定 / 代價）。目前散在 `roadmap.md` 的「開放決策」與各篇 notes 裡。
- `backlog.md` — 沒有排進 Phase 的雜項（nice-to-have、技術債）。
- `CHANGELOG.md` — 對外版本的變更紀錄（現在還沒有對外版本，先不需要）。
