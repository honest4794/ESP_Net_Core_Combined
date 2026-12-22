# map/ — 像素映射（邊粒燈屬於邊一組）

一個檔一張 map，最小範例（複製改名）：
  {"id":1,"name":"matrix","groups":[
    {"id":1,"name":"full","sel":[{"type":"ws2812","sel":":"}]}]}

mode 用 "mapping":"<map 名>" ＋ "map":[{"group":"<map>.<group>",
"effect":"<效果名>","write":"rgb"}] 引用。
夾內冇檔＝未定義任何 map（pair 只會 W log，唔會 boot loop）。
