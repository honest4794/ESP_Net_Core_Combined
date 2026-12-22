# 雙 decoder 並行下嘅 handler shared static（future／opt-in known limitation）

> **狀態**：v0.1.0 default **全部 project 單 decoder（decode0）**；`decode1` 仍保留喺 code，
> 但唔再係 v0.1.0 出貨配置。只有你自行把 route 改返 `decode1` 時，以下限制才適用。
> 原本受影響的 S3 Mini-Nano／N16R8 同 P4-ETH／NANO／WIFI6-DB 已全部改回 `decode0`。

## 一句話

系統嘅硬規則是「兩核獨立運作、唯一接口係緩衝／queue、核心之間唔直接溝通」。
雙 decoder 並行本身係設計許可；但部分 action handler 仍然用 function-static 可變 scratch
（例如 `FILE_MKDIR`／`FILE_DELETE` 嘅 `static req/full/...`、`0x3101 MODE_LIST` 嘅
`static p[]`）。如果兩條 link 分別 route 去 `decode0`／`decode1`，同一個 handler 可以同時
喺兩個 core 執行，而兩個 core 寫住同一份 static memory——呢個係**已知的 reentrancy 限制**。

單 decoder 路徑唔會遇到；一般 USB／UART／WiFi 都 route 去同一個 decoder 時，亦由
per-decoder lock 序列化。只有「兩個 decoder 同時收到會踩到同一份 static state 嘅
command」才會中。

## 為何 v0.1.0 先改回單 decoder

- 雙 decoder 係之前測試階段的一部份；第一個版本先放回 core0，減少一個未解 correctness
  面向。用家 2026-12-22 定案：五個有 `decode1` route 的 default 全部改回 `decode0`。
- 主要驗證平台 Matrix 本身已經只有一個 decoder。
- NC4 指令密度低；兩個 decoder 同時處理**重疊** command 的機會率很低。
- 架構硬規則「核心之間唔可以直接溝通」高於呢個修正；要修就要先有一套好嘅排隊／
  ownership 設計，唔可以臨時加一個全域 cross-core mutex 了事。
- v0.1.0 定位係 developer preview；先發第一版，會喺 release notes 同 README 明示。

**唔係**「兩核經 buffer 溝通就等於安全」；上述 static 唔經 buffer，亦唔係 per-decoder。
呢份文件係記錄已接受嘅限制，避免將來誤以為雙 decoder 任意 command 都安全。

## v0.1.0 使用指引

- v0.1.0 全部 default project 已經係單 decoder（`decode0`），正常使用唔需要特別處理。
- 如果你自行把 route 改返 `decode1`：避免兩條 link 同一時間打**同一個 command**，或者
  任何會用到同一份 shared mutable state 嘅 command（尤其 FILE、MODE、STATUS）。
- 如果雙 decoder 行為有懷疑：先 reboot；唔好當成日常量測或量產路徑。

## 新 handler 規則（即時生效）

新加／修改 command handler **唔可以**再用 function-static mutable scratch（除非能證明
只會由單一 decoder 執行）。要用：

- `ctx->decoder` 擁有嘅 per-decoder workspace／reply buffer；
- 或者 handler 自己用 stack（要量過棧）；
- 或者經既有 buffer／queue 交去一個 owner task 處理。

## 日後正解（未排期）

1. 把 handler 嘅 mutable scratch 搬入 per-decoder context（`nc4_ctx_t` 已帶
   `ctx->decoder`；可加 scratch accessor／plan 一齊宣告）。
2. 或者做 command ownership＋既有 queue；唔用跨核直接 lock。
3. Audit 其他 shared mutable state（mode catalog／layer 表 reload 等），再補並行測試。

詳情見 `docs/03_notes/core-isolation.md` 嘅 I2「兩核之間冇共享可變狀態」，以及
`firmware/components/sys/nc4/nc4.c` 頂部「handler 必須 reentrant」嘅註解。
