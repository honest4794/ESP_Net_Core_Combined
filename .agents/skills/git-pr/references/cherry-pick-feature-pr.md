# 抽取流程

1. 核對 git remote、status、目標 ref，依 merge-base 檢查 log 及 diff。列出有混合內容嘅 commit。
2. 獲授權後由確認嘅遠端 base 建獨立工作樹，按依賴次序 cherry-pick。混合提交先分離所需變動，衝突停低列出選擇。
3. 複核 base 到 HEAD 嘅每個檔案，執行 git diff --check、完整 host 及適用板測。清楚列出未測項目。
4. 只按已授權範圍推功能分支及開 PR，核對 base、head、diff 和網址。唔強推。
