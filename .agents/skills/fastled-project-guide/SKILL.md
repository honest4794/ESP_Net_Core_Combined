---
name: fastled-project-guide
description: 解讀舊 FastLED 演出、Master/Slave、USB 及接線，規劃轉入本庫 ESP-IDF 格式。
---

# 從舊演出找回設計意圖

先用一句繁中說明效果，再指出資料來源及驗證方法。讀[本庫規則](../../../AGENTS.md)及[移植計劃](../../../docs/00_pm/nightingale-migration.md)。舊檔只解讀，無須安裝 FastLED。

| 來源 | 本庫落點 |
|---|---|
| config/master.json、storyMode_*.json | 按 stable key 核對時間，再拆為 pixel/modes、registry、map、effects |
| project.json、slave<N>.json、接線表 | ports/hardware、project data/config、逐板 mapping |
| Master USB、ColorPicker、Configurator | 核對 NC4 命令、檔案權限、WebMaster 讀回及[診斷](../../../docs/02_guides/nightingale-nc4.md) |
| standalone | 用自身 mapping、playlist 及時鐘，獨立測試 |

機體用 project-automation-rules，房屋用 house-storymode-design。改演出前用 fastled-cross-repo-delivery 判斷預覽與同步範圍。對照[製作標準](../../../docs/storymode製作標準.md)。韌體由 make.py 建置，資產上載後重啟，先查能力再承諾相容。
