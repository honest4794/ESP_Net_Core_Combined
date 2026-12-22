# modes/ — 模式（效果 × 映射 × 播放參數）

一個檔一個 mode，最小範例（複製改名）：
  {"id":2,"name":"color","mapping":"matrix","maxF":0,
   "map":[{"group":"matrix.full","effect":"breathe","write":"rgb"}]}

次序／自動播放由 /pixel/registry.json（list、auto_play、hold_ms、on_end）決定；
UI 模式卡同 0x3101／0x3103 讀同一份。夾內冇檔＝冇模式可播。
