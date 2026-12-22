---
name: fastled-cross-repo-delivery
description: 核對 FastLED 來源、ESP_Net_Core 資產、ColorPicker 及 MP4 Preview 的同步範圍。
---

# 交付

1. 先讀[預覽規則](references/storymode-preview.md)。掃描來源與適用目標的 branch、origin、HEAD 和未提交改動。依 stable key 查 catalog、schema、renderer、輸出及讀回。
2. 只更新受影響檔案。NC4 內部 generator 唔自動成為 FastLED effect。唔跨庫覆蓋接線、亮度或本機設定。
3. 比對 UI、USB、preset、playlist、生成物與實際畫面。按各庫規則驗證，逐項 stage。本庫只做本地 commit，推送須用戶授權。
4. 適用嘅網站發佈要核對 Actions、Pages 同一 SHA 及線上操作。MP4 正式分支由最新 origin/dev_MP4_App 起步。無網站改動就記不適用。
