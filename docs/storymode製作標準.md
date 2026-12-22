# StoryMode 製作標準

由夜鶯 928fa833f 的製作標準、目錄及 uniform_coding_style 整理。用於設計及驗收，現有 firmware 能力見 [移植計劃](00_pm/nightingale-migration.md)。目前可用嘅例子有 [Matrix DVD](../example/matrix-dvd8/) 同[三角波值流](../example/triangle/tri_breath.json)。

## 先試單一輸出

確認版本、負責人、交付日期、板型、實接狀態及供電。依[接線規則](../.agents/skills/project-automation-rules/references/project_automation_rules.md)核對每路方向、燈數及輸出。先用低亮度單色辨認首尾，再試一個效果。保留接線表來源，未接就標未接。註解放設計文件或程式碼，輸出合法 JSON。

| 輸出 | 記錄格式 |
|---|---|
| RGB | RGB 編號、部位、粒數、色序、首尾與預期畫面 |
| PWM | PCA 位址、CH 範圍、部位、裝置數量與動作 |
| ESP | 輸出編號、GPIO、部位、裝置數量與動作 |

## 每幕點寫

每幕有 stable key、唯一 mode id、中文名、時長、參與板及起點。先定速度、週期、亮度上限、色盤、方向、重複及淡入淡出。中間流程寫時間與動作，效果名獨立列。下表係示範。

| 時段 | 畫面 | 部位與目的 | 實際效果及參數 |
|---|---|---|---|
| 0–1 秒 | 線性漸亮 | 單路提示燈啟動 | tri_breath 第一段，tri_now，F=5，phi=3072 |
| 1–2 秒 | 線性漸暗 | 同一路回到暗位 | 第二段，phi=1024，end_Time=100 |

值流由 mode 的 map 指定 group、effect、write。要改既有組合就編輯 JSON，新演算法考慮 .nce，獨立任務先評估 .nct。唔用 CRGB 做中間畫布。分清實際燈數與共用時間軸，唔自動補黑。

## 夜鶯跨板對照

只用於核對夜鶯 storyMode_2。Slave 3 頭胸及背包 RGB1 實接 44 粒。「冰藍中心擴散」用 100 個虛擬位置，其他段落要按各自參數核對，唔固定用 55。Slave 2 雙翼呢段用 70 個虛擬位置，S4 左右臂 RGB1／RGB9 同步，S5 裙甲、S6 雙腿各一支線。S1 平台獨立。

以下時間由各自 track 起點計。Slave 3 RGB1 喺演出第 16.5 秒啟動，Slave 2 RGB1 喺第 18 秒啟動。參見[跨板效果](00_pm/nightingale-migration.md#跨板效果)。

| 片段相對時間 | 流光 |
|---|---|
| 0–29 秒 | 由頭胸／背包擴散到雙翼、雙臂、裙甲及雙腿 |
| 29–58 秒 | 冰藍彗星向下，雙腿晚約 250 ms 接入 |
| 58–87 秒 | 從雙腿向上，72.5 秒沿原路折返，保留拖尾 |

## 上載前後

- [ ] 逐路對照接線與時段，檢查色序、電流、越界、重疊覆蓋、停播及迴圈。
- [ ] 分別驗 standalone 同 Master 的清單、延遲、轉場及休息。核對 timer 時長。更新 mode、map、registry 和演出說明。
- [ ] 跑全套 host 及適用嘅板測。NC4 FILE 上載後 reboot，讀回內容、任務及實際首尾幀。測試方法見[三板診斷](02_guides/nightingale-nc4.md)。
