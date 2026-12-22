# effects/ — 波形（效果）

開機掃描三種載體（同一張表，key = name）：
  effects.json   多個效果（現有一支空殼，貼入 effects 陣列即可）
  <name>.json     單一效果，檔名就係 name
  <name>.nce      WAMR 插件模組

最小單一效果（複製改名）：
  {"name":"demo","program":[{"type":"math_now","F":10,"end_Time":256}]}

「有冇效果」同「會唔會播」係兩件事：播放由 /pixel/registry.json ＋ modes 決定。
