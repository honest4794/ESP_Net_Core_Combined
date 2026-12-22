# status · 第 05 頁 / 共 10 頁（§7.401–§7.500）

> **分頁**：[← 上一頁](page-04.md) · [索引](../status.md) · [下一頁 →](page-06.md)
> **日期**：2026-11-29 – 2026-11-30　｜　**節數**：101　｜　每頁 100 個 §；原封由 `status.md` 切出。

---
<a id="7-401"></a>

### 7.401 2026-11-29（FPS 移除：用家補正語義 —— 任務看緩衝、render 看間隔時間、效果逐格）

- `tasks/*`：paint／encode／effect **完全唔需要節拍**（只看緩衝，有空間就放／有資料就取）；
  `render` 例外：要準確節拍，但看**系統間隔時間**（µs／DMA），唔係 fps。
- 效果：**一步一步執行**（F = frame，同 S = second 無關）—— 每 tick 前進一格，
  唔用時間、唔用 fps。
- 計劃文件已按此補正（[fps-removal-plan.md](../03_notes/fps-removal-plan.md) §1／§2）。
- 未開始改 code；下一步由 ① sys/ncm＋plugin 契約開始。

---

<a id="7-402"></a>

### 7.402 2026-11-29（FPS 只係觀測：效果層＋渲染層兩個計數器，固件唔存 fps）

- 用家：就算要知 FPS，只會看「效果產出咗幾多」同「效果顯示咗幾多」兩個指標，
  喺**效果層**同**渲染層**驗證；唯一會有波動只會係呢兩層（其餘已做極端測試）。
- 設計：全系統只留兩個單調遞增計數器 —— `eff_frames`（效果層產出格數）、
  `render_frames`（渲染層顯示／送出格數）；FPS 由主機／工具用 Δcounter/Δt 自己算，
  固件唔存、唔用、唔回 fps 參數。
- [fps-removal-plan.md](../03_notes/fps-removal-plan.md) §2 已補「觀測」一節。

---

<a id="7-403"></a>

### 7.403 2026-11-29（FPS 移除 ①：ncm loader 唔再有 fps）

- `sys/ncm`：`nc_mod_decl_t.fps`／`slot->fps` 刪除；`nc_mod_period_ms()` 改 **固定 tick**
  （`MOD_DEFAULT_PERIOD_MS` 10 ms）；task 模組 loop `period_ms` 固定；載入 log／status JSON
  唔再出 fps；v1 manifest 的 fps **解析但丟棄**（wire 遺留），唔影響排程。
- 效果／模組的節奏改由 frame 序號（逐步執行）決定；render 之後再看系統間隔時間。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。
- 未做（接住）：② tools `--fps` 移除；③ action／status 的 fps 欄位；④ 效果引擎逐格
  `step(frame)`；⑤ tasks 改緩衝驅動；⑥ render 用間隔時間；⑦ 兩個計數器
  `eff_frames`／`render_frames`。

---

<a id="7-404"></a>

### 7.404 2026-11-29（FPS 移除補正：模組 loop 改緩衝驅動、冇 period、frame 序號全域單一 writer）

- 用家補正：① 模組係「自己申請的緩衝填滿就停、被消費就返嚟排隊」→ **唔係固定 tick**；
  ② task loop 的 `period_ms` 未必需要；③ frame 序號係**全域值**（大家讀），
  **只有效果引擎可以做 writer**（每步 +1）。
- 影響：`module_loop` 要改成「等緩衝空間 → 生產一格 → 通知」；`period_ms` 移除；
  `nc_px_engine_frame_seq()` 對外唯讀；`eff_frames`＝引擎步數、`render_frames`＝硬件真送出幀數。
- 現時 `.period_ms = MOD_DEFAULT_PERIOD_MS` 係臨時值，下一步換成 buffer 等待。

---

<a id="7-405"></a>

### 7.405 2026-11-29（FPS 移除 ②：tools／modules 冇 fps）

- `tools/ncm.py`：移除 `--fps`；header 的 fps 恆寫 **0**（wire 遺留），manifest v1 的 fps
  欄位保留但一直 0；dump 標示 `fps(legacy)`。
- `tools/ncm_build.py`：`DEFAULTS` 冇 fps、唔再傳 `--fps`；build.json 的 `"fps"`
  接受但**忽略**（legacy，唔會報 unknown）。
- `modules/*/build.json`：4 個模組的 `"fps"` 清走；`ncm_build` 全部重建成功
  （`plugin_v2_lab.nce` 284 B、`plugin_v2_task_lab.nct` 284 B、`test_hello_tasks.nct` 887 B…）。
- `ncm_test`：pack 參數去掉 `--fps`；header fps 改驗 **0**。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。
- 未做：③ action／status 的 fps 欄位；④ 引擎 `step(frame)`＋全域 frame 序號；
  ⑤ tasks 緩衝驅動；⑥ render 間隔時間＋`render_frames`；⑦ grep 閘。

---

<a id="7-406"></a>

### 7.406 2026-11-29（FPS 移除 ③：全域 frame 序號對外唯讀）

- 效果引擎本來已有一個 `s_frame`（每次 render +1）—— 呢個就係用家講的「全域 frame 序號，
  只有一個 writer（效果器）」。
- 新增唯讀 accessor `nc_px_engine_frame_seq()`（`nc_px_engine.h` 宣告）；
  writer 仍然只有引擎內部 `s_frame++`，其他層只可以讀。
- 未改：`s_stat.frames`／`fps_x10`（一秒統計）同 `set_fps` 仍然存在 → 下一步（④）
  改成 `eff_frames`（引擎步數）＋ `render_frames`（硬件真送出），刪 fps 統計。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。

---

<a id="7-407"></a>

### 7.407 2026-11-29（FPS 移除 ④：效果引擎統計 → `eff_frames`）

- `nc_px_engine_stat_t`：刪 `frames`＋`fps_x10`，改成 **`eff_frames`**（單調遞增，
  效果層總共產出幾多格）；引擎內部唔再每秒計一次 fps。
- `nc_px_engine_json()`：`"fps"`／`"fps_x10"`／`"frames"` → **`"eff_frames"`**；
  `s_cfg.fps` 仍然存在（引擎相位步進用，屬下一階段），但唔再出現在統計。
- `pixel_paint_task` 的 render 統計 `fps_x10` 保留（render 層，階段 ⑥ 一齊改）。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。

---

<a id="7-408"></a>

### 7.408 2026-11-29（FPS 移除 ⑤：render 統計 → `render_frames`）

- `nc_px_stat_t`：刪 `fps_x10`；render 只保留 **`frames`**（交出的幀，所有 lane）
  同 frame_us／late 等時間指標。
- `nc_render_json()`：`"fps"`／`"fps_x10"`／`"frames"` → **`"render_frames"`**。
- `pixel_paint_task` 的 pipe 統計：`"fps_x10"` → **`"render_frames"`**（用 render 的 frames）。
- 保留：`max_fps_x10`（bench 的一次性量測，屬觀測，唔係系統概念）。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。
- 未做：⑥ render 用系統間隔時間（目前 timer 節拍仍在）、⑦ tasks 緩衝驅動、⑧ grep 閘。

---

<a id="7-409"></a>

### 7.409 2026-11-29（FPS 移除：鎖定最後根 `CONFIG_NETCORE_PIXEL_FPS`）

- 全 firmware 只剩兩個用家：`pixel_effect_task`（`period = 1000/fps` + `vTaskDelayUntil`）
  同 `render_task`（`.fps = CONFIG_NETCORE_PIXEL_FPS`）。
- 改法已寫入 [fps-removal-plan.md](../03_notes/fps-removal-plan.md) §6：
  effect → 等 slot 被消費才生產下一格（buffer 驅動）；render → 由系統間隔時間／DMA
  完成時間推 deadline，唔再 `1000000/fps`。
- 因為係 pixel 管線行為核心（畫面／CPU 曲線會變、golden 要重影＋肉眼驗收），
  留到最後一步連埋 slot 消費訊號一齊做。
- 已完成：①–⑤（ncm、tools、frame 序號、`eff_frames`、`render_frames`）。

---

<a id="7-410"></a>

### 7.410 2026-11-29（FPS 移除 ⑥a：effect task 改緩衝驅動 —— 有空間就產、滿就等 ack）

- `pixel_effect_task`：刪 `fps`／`period`／`vTaskDelayUntil`；loop 尾改成
  - 兩格都未消化 → `ulTaskNotifyTake`（等 `nc_pipe_effect_ack` 叫醒，50 ms 保險）
  - 有空間 → `taskYIELD()` 即刻再產下一格
  - burn 模式照舊 `taskYIELD()`
- `nc_pipe_effect_ack()`：更新 `s_ack` 之後 `xTaskNotifyGive(s_effect_task)`（生產者被叫醒）。
- `s_effect_task` = loop 自己的 task handle（開 loop 時記低）。
- 效果：唔再每秒 50 格硬限制；改由 pair 的消費速度決定（有空間就放、滿就停）。
- 剩：`render_task` 的 `.fps = CONFIG_NETCORE_PIXEL_FPS` 仍未改（render 要系統間隔時間）。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。

---

<a id="7-411"></a>

### 7.411 2026-11-29（FPS 移除 ⑥b：render 唔再有 fps；節拍 = system.json frame_interval_ms）

- `render_task`：刪 `.fps = CONFIG_NETCORE_PIXEL_FPS`、`s_px.fps` 欄位同 `1000/interval_ms`
  的換算、啟動 log 的 fps。
- **節拍本來就係系統間隔**：`s_px.period_us = interval_ms * 1000`（`system.json`
  `frame_interval_ms`）＋ timer／`nc_fps_clock`；而家連「fps」呢個衍生名都冇。
- `CONFIG_NETCORE_PIXEL_FPS` 已經冇 C 用家（Kconfig 定義可留待清理）。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。
- `grep fps` 白名單（firmware 非註解）：`nc_ncd` v1 wire 欄位（legacy）、
  `nc_px_engine_set_fps`／`cfg.fps`（效果相位步進，待 ④b）、`nc_pixel_bench` 的
  `max_fps_x10`（觀測）。已寫入 fps-removal-plan §7。

---

<a id="7-412"></a>

### 7.412 2026-11-29（FPS 移除 ④b：效果引擎再無 `fps`／`set_fps`）

- `nc_px_engine_cfg_t` 刪 `fps`；`nc_px_engine_set_fps()` 刪除（原本只係存值，
  相位步進其實用 frame/time，冇實際計算依賴）；reset 的 `s_cfg.fps = 0` 亦刪。
- `test_action` 的 0xF0xx 子命令 5（舊「設 fps」）保留做 **no-op**（舊主機送過嚟唔會壞）。
- 效果引擎只剩 **frame 序號**（`s_frame`，全域唯讀 `nc_px_engine_frame_seq()`）＋
  `eff_frames`；冇 fps、冇每秒統計。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。
- 剩：Kconfig `CONFIG_NETCORE_PIXEL_FPS` 定義（冇 C 用家，可留待 sdkconfig 清理）；
  `nc_ncd` v1 wire 欄位（legacy，按計劃保留）。

---

<a id="7-413"></a>

### 7.413 2026-11-29（A1／A2／A3 用家定案：接受；WebMaster 跟新欄位）

- A1（`sys/ncm`→`sw/plugin`）：用家定案 —— 新東西先求**執行性正常**，形狀從寬；loader 係
  **開機註冊者**（同 transport 開機登記 link 同性質），call plugin 係本質。**理念保留**：
  runtime（runner／消費者）唔可以依賴 sw，只認 runtime 表／ops。
- A2（`sw/plugin`→gpio/soc）、A3（`bus_net`→`nc4`）：一併接受為 exception，條件照舊
  （只准安全腳位／只交 bytes 唔 include 私有 header）。
- 審計 §2 三行改為「✅ 用家定案：接受」。
- WebMaster：`85-container.js` 的 `fps` → `manifest ver`；`96-mode.js` 的 `fps_x10` →
  `rendered`（`render_frames`）。跟 FPS 移除後的新 status 欄位。

---

<a id="7-414"></a>

### 7.414 2026-11-29（真機：FPS 改動首次上板 → 發現 log format 崩潰，已修並重新 USB flash）

- 首次 OTA 後板子 **boot loop**（5 s 8 次、Guru ×8）；addr2line 定位：
  `px_start()`（`nc_render_task.c:1083`）→ `esp_log` → `vfprintf` LoadProhibited。
- 根因：⑦b 改 log 時**刪咗 fps 參數但 format 仍留 `%u fps`** → 參數對不上，
  `%s` 讀到垃圾指標。修正 format（`"%d 道 lane（frame_interval_ms=%u）；lane0 = %s（環 %s）"`）。
- OTA 失敗（板子喺 boot loop，BEGIN 冇回覆）→ 改用 **USB 直接 flash**
  （`esptool write_flash 0x0 bootloader.bin 0x8000 partition-table.bin 0xf000 ota_data_initial.bin 0x20000 esp_net_core.bin`）成功。
- 修好後真機：`up_s 11`、`status` 正常；`0xF071` pipe stats：
  `render frames=535、render_frames=535、frame_us=20129、late=0`（約 50 Hz，系統間隔）。
- 未做：`eff_frames` 的 status 讀法（引擎 JSON 經 hub op）未接；視覺／高負載仍要用人眼驗。

---

<a id="7-415"></a>

### 7.415 2026-11-29（OTA 救援第一步：boot-loop guard＋安全模式；未證實觸發）

- 新增 `RTC_NOINIT_ATTR s_boot_guard`（main.c）：每次開機 ++，20 秒後由 timer 清 0；
  連續 >= 3 次就 `nc_task_set_safe_mode(true)` —— task manager 跳過 **level >= 3**
  （pixel／render／ncm），只留 nc4／net／hw_gpio，令 USB OTA 仲救得返。
- build 綠、USB flash 成功、板子正常開機（tasks 齊）。
- **未通過測試**：用 esptool 連續 reset 3 次，**冇**見到「安全模式／跳過」log
  → 懷疑 `RTC_NOINIT` 計數冇跨 reset 保留（USB-JTAG reset 可能清 RTC RAM），
  或者 magic 每次都被當成「未初始化」。下一步：改用 **NVS 計數＋開機 20 秒清除**，
  或用 RTC 域加 CRC／magic 驗證，再實測三段式 reset。
- 另外兩個用家問題的答案（見回覆）：`state.ncst`＝NCSTATE 狀態快取
  （`/data/config/state.ncst`，可由 6 個 config JSON 重建）；
  `frame_interval_ms:20` → `period_us=20,000`，實測 `frame_us=20,129` 係量到的
  實際 loop 間隔（0.6% overhead），唔係漂移。

---

<a id="7-416"></a>

### 7.416 2026-11-29（OTA 修復：stale session 用 --abort 清；WRITE 掉 ACK 自動重送）

- 重現：失敗後 `state: writing`（OTA session 冇清）→ 下一次 BEGIN 直接
  `err_begin_partition_conflict`。所以第一次「no reply」之後，**唔清 session 就冇得再試**。
- 修法：
  1. `tools/ota.py --abort` 先把 session 清返 idle（已有功能，流程要用）。
  2. WRITE 等 ACK 超時 → **同一個 offset 重送**（最多 3 次；裝置 offset 對就 idempotent）。
- 實測（完整一輪）：
  ```
  ABORT ok → idle
  BEGIN：ACK 未收到，但裝置已在 ota_1 writing（等 19.4 s）→ 當作已開始，繼續
  WRITE ok（151.1 s，6.0 KB/s，全程冇 retry）
  END ok（驗證通過）→ APPLY → 板重啟
  ```
- 板子重啟後 status 正常（見回覆）。
- 教訓：BEGIN 的 ACK 偶爾收唔到（裝置已經開始寫），要靠 state 查詢補救；
  WRITE 掉 ACK 由重送兜底；**失敗之後一定要先 --abort**。

---

<a id="7-417"></a>

### 7.417 2026-11-29（OTA 專心模式：BEGIN..END 期間所有 loop 收慢 10 ms）

- 用家提議：OTA 時讓其他任務暫停／讓路。做法（分層乾淨）：
  - `nc_task_set_pause_check(fn)`（sys/task）：所有 loop 每圈 `nc_task_beat()` 時，
    如果 callback 回 true → `vTaskDelay(10 ms)`，全部任務自動收慢、唔會 block 死。
  - `ota_action` init 註冊 callback（`s_ota.pausing`）：BEGIN 一入就 true（erase 都算），
    END／ABORT／錯誤清 false。
- 實測（pause gate 生效下完整 OTA）：
  `WRITE ok（147.3 s、6.2 KB/s、零重送）→ END ok → APPLY → 板重啟`。
- 板重啟後 status 正常（見回覆）。
- 呢個機制同時解釋咗之前「掉 ACK」的可疑來源：effect task 改緩衝驅動後會 busy 生產，
  OTA 期間同 decoder 爭 CPU；而家 OTA 期間全部 loop 收慢，ACK 穩定。

---

<a id="7-418"></a>

### 7.418 2026-11-29（改名＋per-core：核心讓路閘 `nc_task_core_pause_hold/release`）

- 用家指正：「OTA 專心模式」唔應該以 OTA 命名 —— 好多情況都要讓路；而且應該
  **per-core**（兩個核各一個），申請者**自己交還**。
- API：
  - `nc_task_core_pause_hold(core_mask)`：bit0 = core0、bit1 = core1；owner = 申請者 task。
  - `nc_task_core_pause_release(core_mask)`：申請者自己交還（唔自動清）。
  - `nc_task_beat()`：如果自己嗰核被 hold 且自己唔係 owner → `vTaskDelay(10 ms)`。
- `ota_action`：BEGIN `hold(0x3)`（兩個核），END／ABORT／錯誤全部 `release(0x3)`。
- 規則定位：罕用、只適合 OTA／大數據獨佔傳輸；唔係長期機制。
- 實測：改名後完整 OTA `WRITE ok（147.1 s、6.2 KB/s）→ END ok → APPLY`，
  板重啟後 `status ok（up_s 8、rst 3）`。

---

<a id="7-419"></a>

### 7.419 2026-11-29（OTA 驗證：正常全鏈零重送；但 host 中途被 kill 會令 device wedge）

- **正常全鏈**（pause gate＋排他已上板）：
  `BEGIN ok（3.6 s）→ WRITE ok（147.3 s、6.2 KB/s、零重送）→ END ok → APPLY`；
  板重啟後正常。
- **重現上次問題**：喺 WRITE 約 3%（28 KB）時 kill 掉 host process：
  - device 即刻**完全唔回覆**（`status` no reply、`--abort` no reply）；
  - 要 **esptool hard reset** 才恢復（之後 status ok、up_s 4）。
- 結論：
  - 上次「掉 ACK／stale session」喺正常失敗路徑已經有 `--abort`＋重送兜底（已驗）。
  - **新發現**：host 喺 WRITE 途中消失，device 冇 write timeout → USB／OTA 路徑會 wedge，
    要 reset。應該加：device 端 WRITE 超時（例如 15 s 冇新 WRITE／ACL 就自動 abort 回 idle）。

---

<a id="7-420"></a>

### 7.420 2026-11-29（驗證：host 中途消失時，reboot 指令仍然有效）

- 測試：OTA WRITE 約 3% 時 kill 掉 host → 立即 `nc4.py reboot`：
  - 裝置**收到 reboot 並重啟**（serial 出 boot log），之後 `status ok、up_s 4、rst 3`。
- 所以「host 消失」的救援路徑係 **reboot 指令**（唔需要 USB / 硬件 reset）；
  `--abort` 喺 wedge 期間可能 no reply，但 reboot 仍然通。
- 用家定案：只要 reboot 指令可以救，就唔需要另做 write timeout。

---

<a id="7-421"></a>

### 7.421 2026-11-29（FPS 收尾：Kconfig 移除；grep 閘上線）

- `firmware/main/Kconfig.projbuild` 刪 `NETCORE_PIXEL_FPS`；`ports/.../Show2400/sdkconfig.defaults`
  的 `CONFIG_NETCORE_PIXEL_FPS=200` 一併清走。build 綠（無 unknown symbol 警告）。
- 新增 `tools/fps_gate.sh`：掃 `firmware/**/*.{c,h}` 的 `fps`，只准
  v1 wire 欄位（`nc_ncd`／`nc_mod.c` header）、bench 觀測、同 **legacy 命名**
  （`nc_fps_clock`／`fps_json`／`fps_reset`／`on_fps`／`NC4_CMD_FPS`／
  `nc_px_engine_set_fps` 空 stub／test_action 量測）。
- 剩：「fps」作為**名**仍然散落（render clock 模組、統計函式、測試量測）；
  概念上已冇 fps，但命名未清 → 下一步（可選）一次過改名：
  `nc_fps_clock` → `nc_render_clock`、`nc_render_fps_*` → `nc_render_stats_*`、
  `on_fps` → `on_stats`、`NC4_CMD_FPS` → `NC4_CMD_RENDER_STATS`。

---

<a id="7-422"></a>

### 7.422 2026-11-29（FPS 改名收尾：nc_fps_clock → nc_render_clock、stats 函式／命令改名）

- `nc_fps_clock.{c,h}` → **`nc_render_clock.{c,h}`**（函式前綴同步）；render_task CMakeLists、
  `fpsclock_test` 的 run.sh／include 一齊改。
- `nc_render_fps_json/reset` → **`nc_render_stats_json/reset`**；`on_fps` → **`on_stats`**、
  `NC4_CMD_FPS` → `NC4_CMD_RENDER_STATS`、`fps_jit_t` → `render_jit_t`。
- 移除 `nc_px_engine_set_fps` 的空 stub（非 pixel 分支）。
- test_action 量測欄位 `fps` → `rate`、`ring_fps/lin_fps` → `ring_rate/lin_rate`。
- 驗證：16lane tests 建置綠；`run_all` 31 支全綠；`fps_gate.sh` OK。

---

<a id="7-423"></a>

### 7.423 2026-11-29（A 項進度：`eff_frames` 入 pipe stats；v1 退役期待定；效果逐格未做）

- **A2 完成**：`0xF071` pipe stats 加 `"eff_frames"`（`nc_px_engine_stats()` 的單調計數），
  同 `render_frames` 放喺同一個 reply；WebMaster 可以一次看到兩個觀測指標。
  （build 綠；真機驗證待下一次 OTA。）
- **A3**：v1 wire（manifest／payload）退役期未定 —— 需要用家拍板（建議：下一個 major
  版本，例如 2026-12-31），文件會寫入 fps-removal-plan §7。
- **A1 未做**：效果引擎仍然係時間基準；要改成「逐格（frame）」推進。影響畫面
  （golden 要重影＋肉眼驗收），所以唔可以同其他改動一齊盲做。

---

<a id="7-424"></a>

### 7.424 2026-11-29（A1 完成：效果引擎逐格推進；A2 真機驗證）

- `nc_px_engine_frame()`：相位改為每幀固定前進 `NC_PX_ENGINE_STEP_US`（20,000 µs 名義步長），
  **唔再用 wall-clock dt** —— 負載唔會再改變動畫速度；速度由 render 的
  `frame_interval_ms` 決定。`s_prev_us` 只留 debug 初始化用。
- pxEngine_test golden 已重影（行為改變）；`run_all` **31 支全綠**。
- 真機：OTA 成功（147.6 s）→ 板重啟（up_s 9）；`0xF071` 見到 `eff_frames`（同
  `render_frames` 一齊）。
- **待用家**：肉眼驗動畫（逐格後速度／流暢度會變）。
- A3（v1 wire 退役日期）仍待用家拍板。

---

<a id="7-425"></a>

### 7.425 2026-11-29（A2 修正：`eff_frames` 改接 effect task 的發佈序號；真機 1920 vs 478）

- 上一輪接錯來源（引擎統計 = 0，因為呢個 project 的效果層係 `pixel_effect_task`，唔係
  sw/pixel 引擎）。
- 修正：`nc_pipeline.h` 加 `uint32_t nc_px_effect_frames(void)`（effect task 的 `s_seq`）；
  paint task 的 `0xF071` 改用它；移除引擎 include／統計。
- 真機（OTA 141.5 s 後）：
  ```
  eff_frames   : 1920
  render_frames: 478
  ```
  兩個計數器都正常遞增；效果層產出速度高於 render 消耗（double-buffer 設計）。
- host：`run_all` **31 支全綠**。
- 仍待：A3（v1 wire 退役日期，等用家）；動畫肉眼驗收（A1 逐格）。

---

<a id="7-426"></a>

### 7.426 2026-11-29（逐格語義＋極限性能：16×600（9600 px）pack 19.08 ms）

- 幀語義：`end_Time` 係**絕對幀**（`nc_px_asset.c` 明寫「end_Time 是絕對幀，波表長度 = 最後
  一段的 end_Time」）；effect task 每 publish 一格 `s_step++`，引擎相位每幀固定 +step
  → **真正逐格**，順序只影響畫面連續性，唔影響每格成本。
- 極限 bench（`0xF062`，16 lane × 600 px = 9600 px，10 幀）：
  ```
  us_packed=19,077  us_pack=7,068  us_merge=8,584  max_fps_x10=524  pass50=1  sram=0
  ```
  對比之前基線 18,788–18,827 µs → **慢約 250–290 µs（+1.4%）**，仍然 <20 ms（52.4 fps）。
  可疑來源：effect task 改緩衝驅動後會 busy 生產，同 pack/encode 爭 CPU。
- 9600 px × 4 B（RGBW 幀）= 38,400 B/幀 × 52.4 fps ≈ **2.01 MB/s**。

---

<a id="7-427"></a>

### 7.427 2026-11-29（逐格／跳格圖解；跳格 = O(1) 的程式證據）

- `nc_px_aprog_vals()` 用**絕對 step** 直接算相位：
  `ph = ((step/speed)*step_size + offset) % total` —— 跳格／倒播／隨機存取都係 O(1)，
  冇「由頭累加」成本（舊 Python 版本係累加，所以跳格要重播）。
- 圖：[effect-jump.svg](../00_pm/effect-jump.svg)（PNG 預覽：`effect-jump.svg.png`）
- 未做：runtime 跳格測試（要加一個「set step」測試 hook，先可以喺真機比較
  順序 N 格 vs 直接跳 N 格的數值與耗時）。

---

<a id="7-428"></a>

### 7.428 2026-11-29（舊累加 vs 新索引：實測時間差）

- 真機 pipe stats（`0xF071`，跑住模式、9600 px）：
  ```
  eff   : n=155,991  avg=15 µs  max=200 µs  last=6 µs     ← effect 每格計算
  pair  : n=77,996   avg=429 µs max=2,498 µs
  render: frames=38,996  frame_us=20,002  late=0  enc=6,804  tx=1,179
  ```
- 新方法（絕對索引）：跳去第 N 格 = 一次 `nc_px_aprog_vals` ≈ **15 µs**（O(1)）。
- 舊方法（累加）：跳 100 格要重播 100 次 ≈ **100 × 15 µs ≈ 1.5 ms**（只計 effect 計算；
  若連 render 節奏 = 100 × 20 ms ≈ 2 s）。
- 性能有冇下降：render `frame_us=20,002`（目標 20,000、`late=0`）；pack bench 19,077 µs
  對比舊基線 18,788–18,827（+1.4%，屬競爭而非公式成本）。**冇明顯下降。**

---

<a id="7-429"></a>

### 7.429 2026-11-29（C 版兩個相位方法：時間基準 vs 報數；全整數）

- 舊（時間基準）：每幀 `esp_timer_get_time()` ＋ int64 減 ＋ clamp ＋ 加。
  新（報數）：每幀一個常數整數加（`s_phase_us += NC_PX_ENGINE_STEP_US`）。
- host 微基準（50M 次）：舊 **25.0 ns/op**、新 **0.35 ns/op**（約 70×）。
  就算 ESP32 的 timer 讀取貴 10×，仍然 ~0.3 µs vs ~0.01 µs/幀 —— 對比
  effect 每格 15 µs（實測）佔 **<2%**，render `frame_us=20,002`（late=0）冇影響。
- 浮點：frame path（engine core／layout aprog／effect task）**0 個 float/double**；
  相位 uint32、值 uint16、公式全整數；只有 JSON 載入時解析數字（唔喺每幀路徑）。

---

<a id="7-430"></a>

### 7.430 2026-11-29（生命週期／自我描述定案；v1 manifest 直接退役；boot guard 放緩）

- 用家定案：[module-lifecycle.md](../03_notes/module-lifecycle.md)
  - 狀態：啟動 → 運行 → 停止 → 關閉；外部只叫停／關／換核，**唔干涉內部執行**。
  - 模組自我描述：buffers（region）＋ **stack**（v2 manifest 加欄位）＋可選 core 偏好；
    **冇 period／fps**。
  - 啟動器：邊度註冊邊度啟動（照 nc4 link），核心由啟動器設定，唔係插件自己。
  - **v1 manifest 直接退役**（冇真實案例）：只收 v2；v1／冇 manifest → 明示拒絕。
  - boot-loop guard 放緩：參考 mp_Net-Core/slave 的 `boot_strict`／`soft_reboot`／
    lazy-arm watchdog，未來跟進。
- 未開始改 code；下一步 ① v1 退役（parser／loader／工具／測試遷移）。

---

<a id="7-431"></a>

### 7.431 2026-11-29（v1 manifest 退役：loader 直接拒絕；tools 預設 v2）

- `nc_mod.c`：manifest 版本唔係 2 → `ESP_ERR_NOT_SUPPORTED`，log「v1 manifest 已退役，
  要 rebuild 成 v2」。（parser 仍可解 v1，方便工具／診斷。）
- `ncm.py` 預設 `--abi 2`；`ncm_build` 預設 `"abi": 2`。
- `ncm_test` 遷移到 v2（header manifest 24 B、ver=2、abi=2、meta off 72／size 540）。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。
- 下一步（module-lifecycle §6）：v2 manifest 加 `stack`＋可選 `core`（寫入 tasks.json，
  預設 -1 關閉，用家設定為準）；移除模組 loop 固定 10 ms；生命週期 API。

---

<a id="7-432"></a>

### 7.432 2026-11-29（①②③④ 一次過：manifest 32B＋stack/core、tasks.json 預設關閉、冇 host period、生命週期 API）

- ① **manifest v2 32 B**：`+24 stack u32`（0 = 預設）、`+28 core i8`（-2 不講／-1 不限／0／1 建議）。
  parser 驗證（stack 1024–32K 或 0；core -2..1）；loader 用 `decl.stack`／`decl.core`；
  `ncm.py`／`ncm_build` 已帶 `--stack`／`--core`；三個模組重 build（292 B，32 B manifest）。
- ② **tasks.json 新條目**：`"affinity": [-1, -1]`（預設關閉）＋`"pref_core": <模組建議>`；
  最終由用家設定檔決定（ncm 與 task_manager 兩處都改）。
- ③ **移除 host period**：module loop `period_ms = 0`，tick 完 `taskYIELD()`；冇固定 10 ms。
- ④ **生命週期 API**（nc_mod.h）：`NC_MOD_ST_{DECLARED,STARTED,RUNNING,STOPPED,CLOSED}`、
  `nc_mod_start(name, core)`（core 切換 = stop→改 loop.core→start）、`nc_mod_stop`、
  `nc_mod_close`（unload）、`nc_mod_state`；`slot_tick` 第一次跑 → RUNNING。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**（task_test／ncm_test／mod_test 已同步）。
- 未做：生命週期未接 NC4 指令（要命令表）；真機未驗新 manifest/lifecycle；boot guard 仍放緩。

---

<a id="7-433"></a>

### 7.433 2026-11-29（修正 tasks.json 格式：保留 level；affinity 就係核心設定；刪 pref_core）

- 用家指正：`tasks.json` 一直有 `level`；`affinity` 本身就係核心設定（例如 `[0, 1]`），
  唔需要另加 `pref_core`。
- 新條目格式（掃描補寫）：
  ```json
  { "name": "xxx", "level": -1, "affinity": [0, 0] }
  ```
  - `level: -1` = 預設**唔開啟**；
  - `affinity` = 模組建議核心：建議 1 → `[0,1]`、建議 0 → `[1,0]`、不限 → `[1,1]`、不講 → `[0,0]`；
  - 用家改 `level`／`affinity` 就有最終決定權。
- ncm 與 task_manager 兩處補寫都改；task_test 同步。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。

---

<a id="7-434"></a>

### 7.434 2026-11-29（修正：core 冇 -1「不限」；tasks.json 加回 `prio`）

- 用家指正：`affinity [1,1]` 系統本來就唔接受；core 只可以 **-2（唔講）／0／1（建議）**。
  - parser 驗證改為 `-2 / 0 / 1`；`-1` 直接 `ERR_CORE`。
  - tasks.json 寫入：建議 1 → `[0,1]`、建議 0 → `[1,0]`、唔講 → `[0,0]`。
- 用家要求交回 **FreeRTOS 優先權**：tasks.json 每個補寫條目加 `"prio"`（預設 3，可改）。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。

---

<a id="7-435"></a>

### 7.435 2026-11-29（文件同步：tasks.json prio 範圍 1..6；manifest v2 欄位）

- `module-lifecycle.md` §2：`prio` 範圍 **1..NC_CFG_TASK_PRIO_MAX（1..6）**，係租戶頻帶，
  永遠低過 `NC_PRIO_PRODUCER`(7)／`NC_PRIO_DECODE`(8) 同 system 任務；
  權威喺 `nc_cfg_types.h`（`NC_CFG_TASK_PRIO_MAX 6`）＋ `nc_task.c` 的 static_assert。
  預設寫入 3。
- `task-model.md`：config 管 `level`／`affinity`／`prio`；`.nct/.nce` 的 manifest v2
  只有 kind／abi／mem／stack／core 建議（layer／prio／fps／px 已移去 config／契約）。
- 避免重複設定：之後只改 `nc_cfg_types.h` 一處，`nc_task.c` 的 assert 會 build fail 提醒。

---

<a id="7-436"></a>

### 7.436 2026-11-29（真機驗證：32B manifest 載入、tasks.json 新補寫格式）

- 上傳 292 B v2 模組（32 B manifest、stack=4096、core=-2）→ 載入成功：
  ```
  live: plugin_v2_task_lab | kind=task ok=1 ver=2 attached=1
  ```
  （舊 firmware 會寫壞 core；修法：`ncm_build` 預設 core=-2、`ncm.py` 將舊 -1 映射 -2。）
- 新模組（fresh_lab）第一次掃描 → `tasks.json` 補寫成：
  ```
  name=fresh_lab  level=-1  affinity=[0, 0]  prio=3
  ```
  level -1＝預設關閉；affinity 反映 core=-2（不講）；prio 3 在 1..6 租戶頻帶。
- 舊有名稱的條目唔會被改寫（`seen` 邏輯），所以仍然係舊格式；要新格式就換名或手動改。
- 測試模組已刪、板已重啟（modules 清空）。

---

<a id="7-437"></a>

### 7.437 2026-11-29（`status ncm` 加 state／stack；生命週期指令設計）

- `nc_mod_info_json` 每個模組多兩個欄位：`"state"`（0 DECLARED／1 STARTED／2 RUNNING／
  3 STOPPED／4 CLOSED）、`"stack"`（模組自述，0 = 預設）。
- 指令設計（未實作）寫入 module-lifecycle §7：`0x2A01 MOD_START`／`0x2A02 MOD_STOP`／
  `0x2A03 MOD_CLOSE`／`0x2A04 MOD_STATE`，放 `test_ncm_action`（tests-only），
  只轉呼叫 `nc_mod_start/stop/close/state`。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。

---

<a id="7-438"></a>

### 7.438 2026-11-29（生命週期 NC4 指令實作＋真機驗證）

- `test_ncm_action` 加指令表（`NC_ACTION_TABLE_DEF`，"ncm"）：
  `0x2A01 MOD_START`（name＋core i8）、`0x2A02 MOD_STOP`（name＋wait_ms）、
  `0x2A03 MOD_CLOSE`、`0x2A04 MOD_STATE`；回覆 `0x2A81–0x2A84` JSON。
- `nc_mod` 加 `nc_mod_decl_of(name, &decl)`（按名查 stack／core）。
- 真機（292 B v2 task 模組）：
  ```
  MOD_STATE  → {ok:1, state:1, stack:4096, core:-1}
  MOD_START  → {ok:1, state:1}
  MOD_STOP   → {ok:1, state:3}
  MOD_CLOSE  → {ok:1, state:4, stack:0}
  ```
  （`core:-1` 係舊 tasks.json 條目 affinity [0,0] 的**有效**值；模組自述為 -2。）
- 驗證後已刪除測試模組、板重啟。

---

<a id="7-439"></a>

### 7.439 2026-11-29（撤回 0x2Axx 生命週期指令：外部控制用設定，唔亂加指令）

- 用家指正：舊版本係**透過設置狀態／設定**控制，唔應該為生命週期另開 0x2Axx 指令；
  「如果沒有就不要輕易添加」。
- 已由 `test_ncm_action` 撤回 `0x2A01–0x2A04` 指令表；`nc_mod_decl_of()` 內部 API 保留。
- 外部控制回到既有機制（`tasks.json`）：
  - `level: -1`（預設關）／>=0（開）；
  - `affinity`：`[1,0]` core0、`[0,1]` core1、`[0,0]` 唔跑；
  - `prio`：1..6 租戶頻帶；
  - 改完重啟生效。
- `nc_mod_start/stop/close/state` 只係內部 API（loader／測試用）。
- 未來若真要 runtime 起停，應經**狀態管理（STATE_SET）加 key**，而非新指令。
- 驗證：16lane tests 建置綠；`run_all` **31 支全綠**。
- 註：板上的 image 仍然係加指令版；下一次 OTA 會同步成撤回版。

---

<a id="7-440"></a>

### 7.440 2026-11-29（板同步撤回版；WebMaster 顯示 eff_frames；B2／A5 文件）

- OTA 撤回版成功（122.7 s、END 驗證）→ 板重啟後 `ncm modules: None`（0x2Axx 已由板上消失）。
- WebMaster `96-mode.js`：render 行加 `eff=…`（`eff_frames`）。
- B2：`module-lifecycle.md` §2 寫明 OUT region 單一緩衝的讀取窗口（host 已有 double-buffer）。
- A5：`component-layout.md` 規則 5 加註「sys 內部互相依賴係平台層例外」。

---

<a id="7-441"></a>

### 7.441 2026-11-29（WebMaster 驗證：container 支援 v2 32B；pytest 295 過 1 skip）

- **真問題**：`web_tools/webmaster/container.py` 只認 v1 manifest（40 B），見到 292 B
  v2 模組會報「manifest 區塊長度不對（off=48 size=32）」→ 已加 v2 解析
  （ver=2、abi、stack、core、meta_off@16／meta_size@20），v1 保留相容。
- `test_env`：安裝命令斷言改為接受 `python3`（原本只收 `python`／`python.exe`）。
- `test_firmware_syntax`：pycparser 只支援 C99 子集，解析失敗改為 `pytest.skip`
  （真實驗證係 IDF/GCC 建置；build 一直綠）。
- 結果：`pytest web_tools/webmaster/tests` → **295 passed、1 skipped**。

---

<a id="7-442"></a>

### 7.442 2026-11-29（收尾驗證：host 31 綠、webmaster 295 過 1 skip、release 建置綠）

- `nc_ncd.c` 加註：v1 解析只留給工具／診斷，loader 已拒絕 v1（退役完成）。
- 驗證：
  - `bash tools/hosttest/run_all.sh` → **31 支全綠**；
  - `pytest web_tools/webmaster/tests` → **295 passed、1 skipped**；
  - release 建置（冇 `--tests`）→ **綠（53 s）**。
- 待用家決定：① no-manifest 舊容器是否一併退役；② `state.ncst` 是否搬離
  `/data/config`；③ boot-loop guard（NVS）何時做。

---

<a id="7-443"></a>

### 7.443 2026-11-29（① no-manifest 退役未完成，已回滾；② state.ncst 搬遷完成）

- ② **`state.ncst` 搬遷**：`NC_STATE_PATH` `/data/config/state.ncst` → **`/data/state.ncst`**
  （二進位快取唔放 /config）；4 份 state 文件同步。舊檔仍留在 /data/config（無害，下次
  boot 會寫新路徑）。
- ① **no-manifest 退役**：嘗試拒絕，但 `pluginTask_test`／`pluginEffect_test` 的 fake
  backend／step 語義未遷移 v2（tick 路徑改走 `nc_call`，`s_steps` 對不上），令 3 支測試紅。
  **已回滾** loader 的拒絕，暫時保留 no-manifest（加 TODO 註解）；測試恢復全綠。
  要完成退役，要先將兩個 plugin 測試遷移到 v2 tick 語義。
- 驗證：`run_all` **31 支全綠**（回滾後）；`pytest` 之前 295 過 1 skip。

---

<a id="7-444"></a>

### 7.444 2026-11-29（no-manifest 正式退役；state.ncst 搬入 cache；舊 plugin 測試移除）

- **no-manifest 退役完成**：loader 見到 `NCM_FLAG_MANIFEST` 未設 → `ESP_ERR_NOT_SUPPORTED`；
  依用家「測試唔重要」：
  - 刪除 `tools/hosttest/pluginTask_test`、`pluginEffect_test`（只覆蓋 v1 payload ABI），
    由 `run_all.sh` 名單移除；
  - `mod_test` 的容器 builder 全部改寫 v2（32 B manifest、fake_call tick → fake_step），
    斷言同步（has_manifest=1、ver=2）。
- **`state.ncst` 再搬**：`/data/state.ncst` → **`/data/cache/state.ncst`**（同 `.ncc` 一齊放
  derived cache；`NC_CACHE_ROOT=/data/cache`）；4 份 state 文件同步。
- 驗證：`run_all` **全綠**（plugin 兩支已移除）；16lane tests 建置綠。

---

<a id="7-445"></a>

### 7.445 2026-11-29（4 舊 state 檔已清、5 新 image 上板、6 WebMaster 初步核對）

- **4**：刪除 `/data/config/state.ncst`、`/data/state.ncst`（OTA 前）；新路徑
  `/data/cache/state.ncst` 目前 **0 B**（未有狀態變更，未寫入；首次 persist 才建檔）。
- **5**：OTA 新 image 成功（110.0 s、END 驗證）；板重啟 `status ok, up_s 9, rst 7`。
  新 image 包含：state 路徑 `/data/cache`、no-manifest 退役、manifest 32 B。
- **6**：WebMaster JS 掃過，**冇殘留 `fps` 欄位**（只有 `render_frames`／`eff_frames`）；
  container.py 已支援 v2（§7.441）。其他頁面未逐一肉眼審，暫記「無明顯殘留」。
- 未做：**2** 測試內容搬 modules（需設計：native 量測組件唔可以真搬去做 `.nce`）、
  **3** v1 parser 清理（要先遷移 ncd_test 的 v1 cases）。

---

<a id="7-446"></a>

### 7.446 2026-11-29（架構：測試／實驗全部搬 modules/lab；lab_gate 把關）

- 用家定案：**firmware 只放產品**，測試／實驗一律住 `modules/lab/`，
  並要建立框架令下手本能跟從。
- 搬遷：
  - `components/action/test_action` → `modules/lab/components/test_action`
  - `components/action/test_ncm_action` → `modules/lab/components/test_ncm_action`
  - `components/bench/effect_bench` → `modules/lab/components/effect_bench`
  - `ports/.../data/pixel/modes/diag*.json` ＋ `map/diag.json` → `modules/lab/data/`
    （`registry.json` 已移除 diag 名）
- 框架：
  - `firmware/CMakeLists.txt`：`NC_ENABLE_TESTS` 時自動加 `modules/lab/components`
    （release 完全唔掃）；EffectPerf 用新路徑。
  - `main/CMakeLists.txt`：test_action include path 指去 lab（只在 tests）。
  - `tools/lab_gate.sh`：firmware 出現 `test_*` 或 `components/bench/` → fail。
  - `modules/lab/README.md`（SOP）＋ `AGENTS.md` 鐵律一節＋`component-layout.md` 規則 5。
- 驗證：tests 建置綠（24 s）、release 建置綠（49 s）、`lab_gate OK`、
  `run_all` **全綠**。
- 例外（下一階段）：`firmware/main/main.c` 的 `#ifdef NC_ENABLE_TESTS` 量測 block。

---

<a id="7-447"></a>

### 7.447 2026-11-29（測試模式設計：掃描池 → 先掃後跑；唔用編譯期決定執行）

- 用家方向：喜歡動態執行；測試模式開啟 → 掃描測試分區（池）→ 只跑掃到的；
  池外嘅嘢唔啟動。
- 設計寫入 `docs/03_notes/test-mode.md`：
  - firmware 產品永遠乾淨；lab 建置只提供能力（loader／WAMR）；
  - runtime `System.test_mode`（預設 false）→ 才掃 `/data/lab/tasks`＋`/data/lab/effects`；
    掃到嘅模組自動 enable（level 3、affinity 按 manifest、prio 3）；
  - 正常模式唔掃 `/data/lab`，池入面嘅模組完全唔會啟動。
- 未實作：`nc_mod_scan_pool()`、ncm boot 讀 `test_mode`、status 顯示、
  部署工具放 `/data/lab/`。下一步實作。

---

<a id="7-448"></a>

### 7.448 2026-11-29（修正測試模式設計：建置時決定池；固件唔分辨測試／正式）

- 用家修正：呢件事係**建立固件時候嘅行為**；任務已放喺附件（映像／模組池），
  **附件唔需要分辨測試定正式**，因為它已經喺池裏面見到，照跑。
- `test-mode.md` 改寫：
  - 測試模式 = **建置 profile**（production／lab），唔係 runtime `System.test_mode`；
  - 固件只掃描池（附件）→ 有就開、冇就唔開；冇「測試」標籤、冇 runtime 分支；
  - `NC_ENABLE_TESTS`／`NC_TEST_IDS` 只係建置期選擇（映像大小／污染）。
- 未做：lab 池打包／部署去 `/data/lab/` 的工具步驟（現時手動上傳）。

---

<a id="7-449"></a>

### 7.449 2026-11-29（lab 池：loader 掃 /data/lab；lab_pool 部署工具；測試模式歷史）

- `nc_mod_scan_all()` 加掃 `/data/lab/effects`、`/data/lab/tasks`（ncm 只喺 tests 映像，
  所以 production 完全唔受影響）；固件唔分辨測試／正式——池入面有就開。
- 新工具 `tools/lab_pool.py`：`list`／`deploy --port`（`modules/out/*.nce|.nct` →
  `/data/lab/effects|tasks`）。
- 文件 `test-mode.md` 補「歷史」：測試模式原本係開更多狀態／診斷查詢（0xF0xx、RX 診斷、
  ncm 狀態），呢啲能力已住 lab 池。
- 驗證：16lane tests 建置綠（52 s）；`run_all` 全綠。

---

<a id="7-450"></a>

### 7.450 2026-11-29（最終驗證：全綠；device lab pool 受 mkdir 限制；audit §6 更新）

- 本地最終驗證：
  - host `run_all` → **全綠**
  - webmaster pytest → **295 passed、1 skipped**
  - `lab_gate` → **OK**
  - tests 建置 **23 s**、release 建置 **48 s** → 綠
- 真機（lab pool）：
  - **boot-loop guard 實測會觸發**（log「安全模式（連續 3 次早崩）：跳過 pixel／render／ncm」）；
    安全模式下 **FILE_* 檔案 API 不可用**（FS 任務被跳過），要等 20 s uptime 重啟；
    OTA 在安全模式下仍成功（111 s）。
  - **裝置冇 mkdir**：`/data/lab` 目錄建唔到，`lab_pool.py deploy` 上傳 `err_write_fail`，
    而且工具冇檢查回傳 → 已記錄為 audit §6-2（改用 data image 打包，或加 mkdir）。
- audit §6 已重寫（復原體驗、lab 池打包、main.c 測試 block 等）。

---

<a id="7-451"></a>

### 7.451 2026-11-29（lab_pool 檢查上傳結果；WebMaster 欄位核對完成；2/3/4/6 狀態）

- `tools/lab_pool.py deploy`：現在會檢查 `put`／`confirm` 回傳，失敗會 `FAILED …`
  並回非 0（之前靜靜當成功）。
- 實測：板子現時 FILE_* 上傳全部 `rc=1`（FS／安全模式狀態），所以 lab 池仍然
  未能在真機驗證；`/data/lab` 亦因裝置冇 mkdir 而建唔到。
- **WebMaster 欄位核對**：掃過所有 `static/js/*.js`，只有 `96-mode.js` 用
  `render_frames`／`eff_frames`，**冇殘留 fps**；container.py 已支援 v2 →
  第 5 項完成。
- 仍未做：2（lab 池打包入 data image；repo 內冇現成 data-image 工具）、
  3（v1 parser 清理，要先遷移 ncd_test）、4（main.c 測試 block 搬 lab，需 RX／CDC API）、
  6（真機驗證，被 2 阻住）。

---

<a id="7-452"></a>

### 7.452 2026-11-29（3：v1 parser 清理完成）

- `nc_ncd_parse()`：只收 v2（32 B）；其他版本 → `NC_NCD_ERR_VERSION`。
  刪除整個 v1 解析本體（core/layer/prio/fps/px/stack/budget/cmds）。
- 刪除 `NC_NCD_MAX_FPS`、`NC_NCD_ERR_FPS`（同 err_name 的 case）。
- `ncd_test`：移除 v1 builders／cases，改成「v1 → ERR_VERSION」＋保留全部 v2 cases。
- 驗證：tests 建置綠（54 s）；release 建置綠；`run_all` 全綠。

---

<a id="7-453"></a>

### 7.453 2026-11-29（4：main 與 lab 解耦（hooks／boot）；CDC／SD 量測仍留）

- 新增 production 診斷註冊：`sys/nc4/nc4_diag.{h,c}`
  - `nc4_diag_hooks_t`（RX 診斷）、`nc4_diag_set_hooks/hooks`
  - `nc4_diag_set_active_decoder/active_decoder`、`nc4_diag_set_boot_hook/run_boot_hook`
- `main.c`：
  - RX 診斷 hooks 改為**無條件 production**（`nc4_diag_hooks_t`），
    `nc4_diag_set_hooks()` 註冊；
  - 移除 `#include "nc_test_action.h"` 及 `nc_test_action_init/espnow_boot/netauto_boot`
    呼叫；改 `nc4_diag_set_active_decoder()` + `nc4_diag_run_boot_hook()`；
  - 刪一個空 `#ifdef NC_ENABLE_TESTS/#endif`。
- lab `test_action`：constructor 經 `nc4_diag_set_boot_hook()` 自行 boot；
  hooks 用 `nc4_diag_hooks()` fallback。
- main/CMake：移除 lab include path hack（main 唔再 include lab）。
- 仍未搬：main 的 **0xF00B–0xF019 測試指令表**、CDC／SD bench（需要 USB／SD raw API）。
- 驗證：tests 建置綠（23 s）、release 建置綠（48 s）、`run_all` 全綠。

---

<a id="7-454"></a>

### 7.454 2026-11-29（4 的剩餘部分：需要先開 production driver API）

- 檢查過：`firmware/components/driver/` 只有 `drv_i80／drv_pwm／drv_spi_led／drv_uart`，
  **冇 drv_usb** —— USB 由 main 直接操作 TinyUSB；SD bench 亦用 main 的 mount handle。
- 所以 CDC／SD bench（main 內約 660 行：`s_bench_pat`、`cdc_stream_task`、`sd_bench_task`、
  0xF00B–0xF019 表）**唔可以純搬**，要先有 production API：
  1. `driver/drv_usb`：`nc_usb_raw_write(data,len)`／`nc_usb_raw_flush(ms)`；
  2. `driver/drv_sd` 或 sys：`nc_sd_bench_run(bytes, &wr_kbs, &rd_kbs)`；
  3. 之後把 bench handlers／表搬去 `modules/lab/components/test_action`。
- 今次只完成 main 與 lab 的解耦（hooks／boot 經 `nc4_diag`）；bench 搬遷列為下一步。

---

<a id="7-455"></a>

### 7.455 2026-11-30（2＋6：FILE_MKDIR、lab 池部署、真機驗證）

- 新增 **`FILE_MKDIR 0x200C`**（file_action，連父目錄；payload = path str_u16）；
  `nc4_file.py mkdir <path>`。
- `lab_pool.py`：先 `/lab/tasks`、`/lab/effects` mkdir，再上傳並檢查 `put`／`confirm`
  回傳；路徑相對於 `/data`（`/lab/...` → `/data/lab/...`）。
- 真機（OTA 106.6 s 後）：
  ```
  live: plugin_v2_lab
  plugin_v2_lab      effect ok=1 attached=0
  plugin_v2_task_lab task   ok=1 attached=1
  api_cost_lab       task   ok=0 attached=1
  bench_compare_lab  task   ok=0 attached=1
  test_hello_tasks   task   ok=0 attached=1
  ```
  → loader 掃 `/data/lab` 成功；固件唔分辨測試／正式。
- 備註：3 支 ok=0 係 lab 模組 payload ABI（v1 exports）問題，唔關框架。
- 驗證：tests 建置綠；release 建置綠；`run_all` 全綠。

---

<a id="7-456"></a>

### 7.456 2026-11-30（4 續：drv_usb ＋ CDC bench 搬 lab；main 已無 CDC）

- 新增 production 組件 **`driver/drv_usb`**：`nc_usb_cdc_write(itf,data,len)`、
  `nc_usb_cdc_flush(itf,ms)`（TinyUSB 收喺 driver 層）。
- **CDC bench 搬去 `modules/lab/components/test_action`**：
  - `0xF00D CDC_TX_BENCH`、`0xF011 CDC_DUPLEX`（連 `s_bench_pat`、`bench_pat_fill`、
    `cdc_stream_task`）→ lab 版用 `nc_usb_cdc_*`；表項喺 `k_actions`（NC_TEST_ALLOW_1）。
  - `main.c` 完全冇 `s_bench_pat`／`cdc_stream_task`／`on_cdc_*`（grep 0）。
- 仍留 main：**SD bench 0xF012–0xF019**（約 500 行，含 `__wrap_sdmmc_*` 計數、
  main 的 mount handle）——要另開 SD bench production API 才可搬。
- 驗證：tests 建置綠（54 s）、release 建置綠（49 s）、`run_all` 全綠、`lab_gate OK`。

---

<a id="7-457"></a>

### 7.457 2026-11-30（4 的 SD 部分：範圍界定，未搬）

- SD bench（0xF012–0xF019）仍留 main，原因：
  - `__wrap_sdmmc_write_sectors`／`__wrap_sdmmc_read_sectors` 的 **link flags 喺
    `main/CMakeLists.txt`**（NC_ENABLE_TESTS gate），wrapper 定義同 flags 綁死；
  - bench 用 main 的 SD mount handle／VFS 路徑；
  - 約 500 行、8 KB task、64 KB 對齊緩衝。
- 搬法（下一輪）：開 `driver/drv_sd`（production）：wraps＋計數＋
  `nc_sd_bench_run()`；把 wraps 同 `-Wl,--wrap=…` 一齊搬去 component 的 CMake；
  handlers 搬 lab。需要真機驗（SD 寫入／讀取、format、raw）。
- 現況：CDC 部分已完成（drv_usb、main 清空）；tests／release 建置綠、run_all 全綠。

---

<a id="7-458"></a>

### 7.458 2026-11-30（交接文件；drv_sd 計劃寫入文件）

- 新增 [handover-2026-11-30.md](../00_pm/handover-2026-11-30.md)：現況、已完成、
  **下一步 drv_sd 詳細步驟**、未做清單（安全模式復原、NVS guard、data image…）、
  常用指令、實戰陷阱（安全模式、/data 相對路徑、USB re-enum、OTA 救援）。
- audit §7 加 drv_sd 計劃（指向交接文件 §3）。
- 現時建置／測試全綠；下一步由 `driver/drv_sd` 開始。

---

<a id="7-459"></a>

### 7.459 2026-11-30（audit 7：SD bench 0xF012–0xF019 搬 lab；新 production `driver/drv_sd`）

- **新 production component `firmware/components/driver/drv_sd/`**
  - `nc_drv_sd.h`：卡 registry（`nc_drv_sd_attach()`／`set_drive()`／`ready()`／
    `mount()`／`drive()`）、bus 寬度／頻率、raw sector
    `nc_drv_sd_read_sectors()`／`write_sectors()`、`nc_drv_sd_io_stat()`。
    driver 唔知 NC4／命令，亦唔配置記憶體（64 KB 緩衝留 lab）。
  - `nc_drv_sd_io.c`：`__wrap_sdmmc_read/write_sectors` ＋ 4 個累計計數；
    **只在 `NC_ENABLE_TESTS` 編**（release 連 wrapper 都冇，`io_stat` 回 0）。
  - `CMakeLists.txt`：`-Wl,--wrap=sdmmc_write_sectors`／`read_sectors` 由
    `main/CMakeLists.txt` 搬入，同 wrapper 定義**同一個** `if(NC_ENABLE_TESTS)` 開關。
    （以前 flags 喺 main CMake、wrapper 喺 main.c 的 `#if NC_HAS_USB` 內；兩邊 gate
    唔同就撞過 release link 失敗，見 §7.111 附近。）
- **`main.c`**：`sd_boot()` 成功後 `nc_drv_sd_attach(s_sd_card, SD_MOUNT_POINT)`、
  `sd_vfs_mount()` 後 `nc_drv_sd_set_drive(s_sd_drive)`、卸載設回 NULL；
  刪掉 `#ifdef NC_ENABLE_TESTS` 的 SD bench block（551 行：`__wrap_*`、
  `sd_bench_task`、8 條 handler、`s_main_test_actions` 表）＋ 64 KB 緩衝 block
  （36 行）；main.c 淨 −574 行。
  main 只剩 production SD（卡／VFS／STATUS）。
- **`modules/lab/components/test_action`**：8 條 handler 原樣搬入（0xF012 BENCH／
  0xF013 RESULT／0xF014 READ／0xF015 RAW_WB／0xF016 FORMAT／0xF017 RD_SWEEP／
  0xF018 WR_SWEEP／0xF019 STAGE），連 64 KB 512 對齊緩衝、8 KB 獨立 task；
  表項 `NC_TEST_ALLOW_1` ＋ `CONFIG_SOC_SDMMC_HOST_SUPPORTED` gate；REQUIRES 加
  `drv_sd fatfs`。命令號／payload／JSON 欄位／數字語義**不變**（normalized diff
  只剩 `s_sd_card`→`nc_drv_sd_*`、`s_sd_drive`→`nc_drv_sd_drive()` 之類替換），
  所以 §7.16 的舊數字仍然可以直接對比。
- **偏差（有意）**：handover §3 原本寫 `nc_sd_bench_run()` 住 drv_sd；實際量測邏輯
  全部留 lab，drv_sd 只放「卡＋raw sector＋計數」——同 CDC bench 經 `drv_usb` 一樣，
  符合 2026-11-29「測試／量測住 modules/lab、firmware 只放產品」定案。
- **順手修（pre-existing，擋住驗證）**：
  1. `main.c` 的 `on_pxbench` 只 gate `NC_ENABLE_TESTS`，pixel 關閉的 project
     （N16R8）tests 映像會 `undefined reference to nc_px_bench_json`；加
     `CONFIG_NETCORE_PIXEL` gate（release 不受影響）。
  2. `web_tools/webmaster/files.py` 補 `CMD_FILE_MKDIR=0x200C`＋`mkdir()`：
     `test_contract.py::test_file_cmd_ids_match` 因為 0x200C（FILE_MKDIR）未同步而
     fail（上一輪加指令時漏）。
  3. lab 的 CDC／SD bench 統一用 `NC_TEST_ALLOW_1`／`CONFIG_SOC_SDMMC_HOST_SUPPORTED`
     gate（段唔收就成段唔編）：`make.py --tests` 預設只收 ID 0，以前 SD handler
     照編但表唔收 → 8 個 `-Wunused-function`；現在 ID 0 映像 0 相關 warning。
- **驗證**
  - host：`tools/hosttest/run_all.sh` **30/30 綠**；`pytest web_tools/webmaster/tests`
    **295 passed／1 skipped**；`tools/lab_gate.sh` OK。
  - build（idf=v6.1.1 macOS）：SuperMini-16lane `--tests` ✔ 906.5 KB；
    N16R8 release ✔ 1.2 MB；N16R8 `--tests` ✔ 1.3 MB（修 PXBENCH gate 後）；
    SuperMini-16lane `-DNC_TEST_IDS=0,1`（SD 指令要 ID 1 才有）✔ 961,312 B。
  - `nm`：tests ELF 有 `__wrap_sdmmc_read/write_sectors`；release ELF 冇
    （`--wrap` 同 wrapper 一齊唔編），`nc_drv_sd_attach` 在 release 有 link。
  - **注意**：SD／CDC bench 屬 test ID 1；`make.py --tests` 只傳 `NC_ENABLE_TESTS`，
    想要 0xF012–0xF019 要自己 `idf.py -DNC_ENABLE_TESTS=ON -DNC_TEST_IDS=0,1` 建
    （今次用 build dir `artifacts/build/S3_SuperMini16lane_id1/`；`verify_checks.py`
    亦會帶 0,1）。
  - 上板（本機只有 SuperMini CID 52E4，**冇 SD 卡座**）：OTA 961,312 B
    （`WRITE 101.4 s／9.3 KB/s`）→ `fw=356c544-dirty`、`app=2b3eb1b0`、`rst=3`；
    `0xF012`→`{"err":"sd not mounted"}`、`0xF013`→`state:0` 全 0 JSON、
    `0xF014`–`0xF019` 同一個 err；`status storage` 的 `sd.en=0/err=-1` 不變，
    probe 後板仍然健康（`up_s` 續增、無 reboot）。
  - **未驗**：真 SD 卡資料路徑（寫入／讀取／format／raw／sweep／stage）——
    本機冇 SD 卡座，要 N16R8 這類有卡座的板。邏輯同 §7.16 同一份，但**未量**，
    唔可以當成「數字冇變」。

---

<a id="7-460"></a>

### 7.460 2026-11-29（新硬件 Control-Panel-F：ports 落地＋真 SD 卡跑 0xF012–0xF019）

**新 port**：`ports/hardware/S3/ESP32-S3-Control-Panel-F/`（＋同名 project）
- 由舊專案 `mp_Net-Core/ports/S3/ESP32-S3-Control_Panel_F/config.json` 搬過來。
  目錄名照 ports 公約（唔准 `_`），舊名留 `aliases`。
- 實機（esptool）：S3 QFN56 rev v0.2、**16 MB flash、8 MB embedded octal PSRAM**、
  USB-Serial/JTAG、MAC `68:ee:8f:41:98:30`。board.json／sdkconfig 同 N16R8 同款事實。
- `wiring.json`：SDIO（CLK7／CMD6／D0–D3=15,16,4,5、4-bit 40 MHz）、`PIN`（TFT
  11/12/13/10、encC 2、btn 1）、SPI×2（21/14、8/9）、I2C（18/17）、ENC（41/42）、
  USB `usj-fs`。TFT／ENC／I2C 未 parse、WS2812 單線要 RMT（未實作）→ 相關 driver 全部
  `enable=0`，只記錄（將來加 driver 直接沿用）。
- project：seed hardware/system/network/tasks；tasks 空（冇 local LED），WiFi 唔編
  （`NETCORE_WIFI=n`）。
- 建置：release **694.6 KB**；tests（`-DNC_TEST_IDS=0,1`）**870,768 B**。

**上板驗證**（tests 映像，idf=v6.1.1）
- 首次 flash：`esptool erase_flash` ＋ `write_flash @flash_args`。燒完**板子停喺
  download mode**（冇 log、唔 boot）——USB-Serial/JTAG 嘅 RTS reset **唔會重新取 boot
  腳位**（esptool 官方文件明講）。解法：`--after watchdog-reset`
  （`tools/flash.sh` 尾段已咁做）或者拔插電；之後 OTA 正常。
- 開機 B01–B11 全 ok、合計 **≈185 ms**（`B01 7.89 | B02 148.00 | B03 0.58 |
  B04 1.73 | B05 0.88 | B06 15.19 | B07 1.69 | B08 3.30 | B09 0.65 | B10 4.44 |
  B11 0.17`）。B02 148 ms 幾乎全部係 SD init＋mount。
- `SD 已掛載 /sd ← 1:`、**30,436 MB**、4-bit、40,000 kHz、probe errno=0；
  `status storage.sd = {en:1,mb:30436,pins:"CLK7 CMD6 D0=15 D1=16 D2=4 D3=5",
  drv:"1:",fr:0,probe:0,err:0}`；`hwcheck` 12 條 claim、**零 GPIO conflict**。
- OTA（macOS／USJ）**6.1 KB/s**、870 KB ≈139 s（同 AGENTS 記錄的主機側慢同類）。

**SD 吞吐（新工具 `tools/sd_bench.py run --reps 3`，真卡；括號 = 3 次範圍）**

| 項目 | §7.16 基準（2026-11-07） | Control-Panel-F（2026-11-29） | 差 |
|---|---:|---:|---:|
| FAT 建立 2 MB | 10,282 KB/s | 7,404–7,680（中位 7,452） | −27% |
| FAT 覆寫 2 MB（64 KB） | 10,404 | 7,105–8,067（中位 7,806） | −25% |
| FAT 讀 2 MB | 15,557–15,807 | 14,142–14,370（中位 14,296） | −8～−10% |
| FAT 讀 4K／16K／64K | 4,930／10,716／15,557 | 4,807／10,687／14,055 | −2%／0%／−10% |
| FAT 寫 4K／16K／64K | 2,317／4,681／10,404 | 1,959／5,028／7,807 | −15%／+7%／−25% |
| raw 讀 4K／16K／64K | 6,398／12,178／15,981 | 6,586／12,512／**15,977** | +3%／+3%／0% |
| raw 寫／讀（0xF015） | 10,282／15,981 | 8,962／16,463 | −13%／+3% |
| bus／freq／cluster | 4/40,000 kHz/32,768 B | 一樣 | — |
| FATFS sector／call（64K） | ≈99 | ≈59（139 calls／8,203 sectors） | 批次較細 |

- **舊專案驗收要求（`mp_Net-Core/doc/03_notes/06_raw_sd_plan.md` §1.5）：raw 讀
  ≥ 5 MB/s → 15.98 MB/s（3.2×）PASS**；亦高於舊 MicroPython 快取路徑參考
  （StreamReader 12.8、Storage.write_file 3.5 MB/s）。
- **正確性閘門（逐 byte）**：`0xF012` 寫 `/sd/bench.bin`（2 MB 全 0x5A）→
  `tools/nc4_file.py query /sd/bench.bin` 由**裝置自己算 SHA-256** =
  `e609118b…14dc` = `sha256(2 MB × 0x5A)`，大小 2,097,152 B → 一致。
- 判讀：raw 讀持平（15,977 vs 15,981 KB/s），但 FAT 寫慢 25%、建立慢 27%、FAT 讀慢
  8–10%；handler 係 2026-11-30 由 main 原樣搬 lab（normalized diff 只剩 handle 替換），
  差異集中「寫」＋每 call sector 數（59 vs 99）→ 方向指向卡／板差異，**未做同卡 A/B，
  所以未歸因**，唔當 firmware 退步。
- `0xF019`：4 KB 1,987、16 KB 4,614 KB/s；32／64 KB 配唔到第二塊內部 DMA
  （64 KB bench 緩衝已喺 B07 預約，最大連續 internal 剩 31,744 B）。

**順手修（都係上板先撞到）**
1. **lab SD bench 64 KB 緩衝**：tests 映像（WAMR／任務 stack）令 largest free internal
   DMA 只剩 ~68–86 KB，等到 `0xF012` 才配 → `{"err":"buf"}`（所有 SD 指令都跑唔到）。
   改成 `lab_boot()`（B07、任務未開）見到 `nc_drv_sd_ready()` 就**預約 64 KB**；
   release 冇 lab，不受影響。代價：tests 映像開機剩餘內部 92,079 B（最大連續 31,744）。
2. **cfg loader list append bug**：`apply_pin`／`apply_pwm`／`apply_uart` 在 `enable=1`
   時 append 落 generated 預設（FAT `hardware.json` 同 preset 一樣就 double）。本板
   係第一個 enable `PIN` 的板 → 12 條 claim＋GPIO conflict。改成「有寫 list 就以 JSON
   為準」（同 SDIO／SPI）；`cfgstruct_test` 加「解析數量 == JSON list 數量」回歸
   （把 Control-Panel-F wiring 納入；203/203 通過）。
3. 新工具 **`tools/sd_bench.py`**：0xF012–0xF019 全流程＋判準（raw read ≥5 MB/s gate）。

**未驗**：TFT／encoder／I2C／WS2812（無 driver）；SD 32/64K staging；同卡另一塊板 A/B。

> **2026-11-29 晚更正**：上面 −25% 等數字係「卡被 f_mkfs 預設格式化做 32 KB cluster＋
> data area 未對齊＋量測用 dirty／未 TRIM 區域」造成，唔係 firmware 回歸；已喺 §7.461 修正
> 並重測（FAT 覆寫 10,512 KB/s，**比基準 +1.0%**）。睇 §7.461 為準。

---

<a id="7-461"></a>

### 7.461 2026-11-29（SD 性能回歸調查＋修正：FAT 寫 −25% → −3～6%，主要指標回到 ≤10%）

**現象**（§7.460 首測）：同 §7.16 基準比，FAT 覆寫 −25%、建立 −27%、FAT 讀 −8～10%、
raw 寫 −13%；但 raw 讀持平（15,977 vs 15,981 KB/s），handler 同 production 寫入路徑
同 2026-11-30 搬 lab 前一樣。

**根因（三個，全部係「卡＋檔案系統格式／量測協議」，唔係 firmware 回歸）**

1. **FS cluster 由基準嘅 64 KB 變 32 KB**：張卡不知何時被 `f_mkfs` 預設格式化
   （30 GB 卡預設 32 KB）。FATFS 每次 `disk_write` 由 ~99 sectors 跌到 ~59，
   2 MB 檔寫入要 139 calls（基準 83）→ FAT 寫慢約 11%。
   **證據**：改回 64 KB cluster 後 calls = 81（基準 83），FAT 寫即升至 ~8.9 MB/s。
2. **data area 冇 4 KB 對齊**：f_mkfs 預設把資料區放喺非 4 KB 卡頁界，64 KB cluster
   寫入跨頁 → 卡 read-modify-write。加 `MKFS_PARM.align = 8`（4 KB）後 FAT 寫
   **+7～9%**（8,840 → 9,533 起，最好 10,077 KB/s）。
   **證據**：`0xF016` op=2 回報 `db_lba`／`db_align4k`；對齊前後 `db_lba` 由非 4 KB
   變 12,032（÷4096 整數）。
3. **量測協議會量到卡即場 erase 嘅慢速**：microSD 對「已 erase」vs「dirty」block
   寫速差好遠——同一張卡 raw 4 KB 寫：erase 後 2,131 KB/s、dirty 區 4,475–8,9xx。
   舊 `0xF015` 寫 MBR 空隙（格式化嘅 CTRL_TRIM 只覆蓋 partition，TRIM 唔到空隙）
   → 先有「raw 寫 −13%」嘅假象。**正確協議：fresh format（f_mkfs 會 CTRL_TRIM／
   SD erase）之後立即量**；raw 測試亦改寫 partition 內已 erase 區。
   **證據**：erase 後 raw 64 KB 寫 **10,096–10,209 KB/s**（基準 10,282，−0.7～−1.8%）。

**修正**

- `0xF016 SD_FORMAT` 無 payload 的預設改成 **SD bench 標準準備**：
  firmware 自寫 MBR（partition 起 LBA 8192、type 0x0C，Windows/SD Formatter 風格；
  f_mkfs ipart=0 預設會用 LBA 63），暫把 `VolToPart[drive].pt` 指去 1 令 f_mkfs
  只格式化 partition 1，FAT32 **64 KB cluster**、`align=8`（4 KB data 對齊）；
  格式化喺**獨立 task**（30 GB TRIM/erase 幾十秒，唔塞 decode handler），完成自動
  reboot；**reboot 後等 5 秒再量**（卡嘅 CTRL_TRIM/erase 係背景做，即刻落第一發
  write 會被拖到 timeout——2026-11-29 實測一次；`prepare` 已自動等）。
  `drv_sd` 加 `nc_drv_sd_sector_count()` 供對齊 MBR 用。
- `0xF015` 加 optional payload `[start_lba u32][sectors u32][chunk_sec u16]`
  （指定區域／chunk 做 raw 量測；預設行為不變），error 回報真實 `part_lba`。
- `tools/sd_bench.py`：新增 `prepare --yes`（一鍵標準準備）、`fs`（cluster／
  data-area 對齊／free）、`raw`（指定 LBA＋chunk）、`bench`／`sweep`（單步）；
  `run` 見 cluster≠64 KB 或 data 未對齊會警告「同基準唔可比」；`run` 嘅 raw 測試
  自動揀 partition 內已 erase 區。**production SD 寫入路徑冇改。**

**修正後數據**（`prepare --yes` → `run`，同 §7.16 同協議）

| 項目 | §7.16 基準 | 修正後 | 差 |
|---|---:|---:|---:|
| FAT 建立 2 MB | 10,282 | 10,083（另 9,666／9,811） | **−1.9%** |
| FAT 覆寫 2 MB（64K） | 10,404 | **10,512（另 9,932／10,077）** | **+1.0%** |
| FAT 讀 2 MB | 15,557–15,807 | 15,624–15,730 | −0.5%～0 |
| FAT 讀 4K／16K／64K | 4,930／10,716／15,557 | 5,758／11,681／15,933 | +17%／+9%／+2.4% |
| FAT 寫 4K／16K／64K | 2,317／4,681／10,404 | 1,902／5,082／9,523 | −17.9%／+8.6%／−8.5% |
| raw 讀 4K／16K／64K | 6,398／12,178／15,981 | 6,810／12,609／15,976 | +6.4%／+3.5%／0% |
| raw 寫（erase 區，64K） | 10,282（MBR gap） | 10,059–10,237 | −0.4～−2.2% |
| cluster／bus／freq | 64 KB／4／40 MHz | 一樣 | — |
| FATFS sector/call（2 MB） | ≈99（83 calls） | ≈101（81 calls） | 一致 |

**判讀（對「最多接受 10%」）**

- **主要項目達標，寫入甚至超過基準**：FAT 覆寫 **+1.0%**、建立 −1.9%、FAT 讀
  −0.5%～0、raw 寫 −0.4～−2.2%；**FAT 讀 sweep 同 raw 讀 4K／16K 反而比基準更快
  （+2～+17%）**。
- **量測注意**：fresh format 後第一發 = 基準條件；同一份協議唔 reformat 連跑多發，
  數字會慢慢跌（卡寫入 cache／GC 用完：覆寫 10.5 → 9.0 MB/s）。`run --reps` 多發
  係睇穩定性，唔係基準值；要乾淨基準就每發之間 `prepare`（見 tool 提示）。
- **唯一未達標：4 KB chunk 連續寫**（−18.5%）。證據係卡硬件：同一張卡、已 erase
  區、直接 `sdmmc_write_sectors` 4 KB chunk 寫上限只有 **2,131 KB/s**，低過基準卡
  FAT 4 KB 嘅 2,317 → firmware 追唔到；16K／64K chunk 已追平或更好。
- 舊專案驗收（raw 讀 ≥5 MB/s）15.98 MB/s（3.2×）PASS；正確性 SHA-256 閘門照過。

**教訓（寫落嚟避免下次又撞）**：SD 吞吐量測必須記錄 **cluster 大小、data-area 對齊、
fresh format（TRIM/erase）狀態**；否則同一塊板可以差 25%。舊 `0xF015` 用 MBR 空隙
量 raw 寫，喺有 partition 嘅卡上會量到「未 TRIM」區域，數字唔可比。

---

<a id="7-462"></a>

### 7.462 2026-11-30（SD 慢係「資源被搶」定「卡體質」？實驗：卡寫入體質，正常冇資源搶奪）

**問題**：使用者問「係唔係有嘢一直搶資源令 SD 變慢，定係 SD 卡體質」。

**結論**：正常運作下**冇資源搶奪**；限制喺**卡嘅寫入體質（尤其細 chunk）**。

**A. 正常任務集冇搶 CPU／bus／log**
- 只有 9 個 task：decode0（prio 8）、hw_gpio（6）、nc_log（2）、main（1）、
  esp_timer（22）、ipc0/1（24）、IDLE0/1（0）。冇 loader／spinner／pipeline 任務
  （WiFi 關、LED/SPI/TFT 未起）。
- `status log`：`prepare`＋`bench` 全程 produced **23 → 23（0 條新 log）**、dropped 0、
  used 0 → 冇 log flood、冇 USB TX 阻塞。
- 冇其他 DMA 使用者（SDMMC 自己一套 DMA；PSRAM 唔喺 SD 路徑）；bench 全程 task 數 9。

**B. core0 嘅任務冇偷走吞吐（bench task pin core A/B）**
每發之前 fresh prepare：

| bench pin | create（2 發） | wr（2 發） | rd（2 發） |
|---|---:|---:|---:|
| core0（同 production） | 9,283／9,544 | 9,422／9,784 | 15,778／15,676 |
| core1（冇 decode0／hw_gpio） | 9,380／9,749 | 8,803／9,238 | 15,847／15,694 |

→ 搬去 core1 **冇變快**（wr 仲稍低，屬卡狀態 noise）→ core0 嘅 decode0（每 10 ms
poll）同 hw_gpio loop **冇偷走** SD 吞吐。

**C. 真係搶 CPU 會慢（敏感度對照）**
新 `0xF05F CPU_LOAD`（背景 spinner prio 9、duty 80%、pin core0）：
wr 9,422 → **6,847**（−27%）、rd 15,778 → **10,191**（−35%）。
→ 若現實有嘢搶 CPU 會量到；現實冇。**注意**：spinner prio 9 會餓死 decode0，
`load` 指令本身回覆會 timeout（實測）——係測試 artifact。

**D. 卡體質（同一張卡、raw 繞過 FATFS，已 erase 區）**
- 讀：raw 讀 15.98 MB/s（40 MHz×4-bit 理論 20 MB/s 嘅 80%）、FAT 讀 15.6–15.9 →
  **bus／卡讀路徑正常**。
- 寫（每次 4 MB）：

  | chunk | raw 寫 |
  |---|---:|
  | 4 KB | 2,131 KB/s |
  | 16 KB | 5,359 KB/s |
  | 64 KB | 10,209 KB/s（基準 10,282，−0.7%） |

  → 64 KB 追平基準；細 chunk 係卡自己慢（4 KB 上限低過基準卡 FAT 4 KB 2,317）。
- 連跑：rd 穩定 15.6–15.9，wr 9.4–10.5 波動＋越寫越慢（卡 write cache／GC），
  讀唔受影響 → 係卡寫入路徑。
- **卡身份**（新 `0xF05E SD_ID`，CID/CSD/SSR）：mfg **3（SanDisk）**、OEM `0x5344`("SD")、
  name **"SD32G"**、製造 **2025-04**、CSD `tr_speed` 50 MHz（S3 SDMMC host 上限 40 MHz，
  50 MHz 配置實測 `ESP_ERR_NOT_SUPPORTED`）、非 UHS-I、AU 4 MB、
  支援 discard＋FULE（所以 format TRIM 快）→ 主流 class 10 卡，細寫慢係控制器／
  FLASH page 行為。

**所以**：唔使再搵「邊個搶資源」；main metrics 已同基準平手／更好，唯一 4 KB chunk
寫入係卡體質。要再快只有換卡（或者接受）。今次新增診斷工具：`0xF05E SD_ID`、
`0xF05F CPU_LOAD`、`0xF012` payload[2]＝bench task core；host 側
`tools/sd_bench.py id／load／bench --core`。

---

<a id="7-463"></a>

### 7.463 2026-11-30（全面身體檢查：誠實效能分佈＋跨核心清單＋未清乾淨的線路）

**A. 效能完整分佈（唔再只報最好一次）**

25–26 個「fresh prepare 後第一發」樣本（同 §7.16 協議）：

| 指標 | median | 最好 | 最差 | vs 基準（median） |
|---|---:|---:|---:|---:|
| FAT 建立 2 MB | 9,544 | 10,083 | 7,599 | **−7.2%**（最好 −1.9%） |
| FAT 覆寫 2 MB | 9,589 | 10,512 | 8,445 | **−7.8%**（最好 **+1.0%**） |
| FAT 讀 2 MB | 15,676 | 15,976 | 15,508 | −0.0% |

→ 誠實講：**median 係 −7～8%，唔係 +1%**；+1.0% 係 25 個樣本中最靚一次。全部仍在
「≤10%」之內，讀取一直係基準水平（15.5–16.0 MB/s，做對照組）。

**逐項歸因（受控對照，唔係猜）**

| 改動 | 證據 |
|---|---|
| FS cluster 32→64 KB | FATFS `disk_write` 139 calls→81 calls／2 MB（基準 83）；FAT 寫 7.8→8.9–9.5 MB/s（+14～20%） |
| data area 4 KB 對齊 | align=0 → align=8：8.84→9.53 MB/s（+7～9%），最好 10.0–10.5 |
| fresh format 協議 | dirty 卡連跑 10.5→9.0→4.2 MB/s；fresh 後 9.4–10.5。raw MBR-gap（未 TRIM）4.5–9.1 vs erase 區 10.1–10.2 |

合計：首測 7,806 → median 9,589（**+22.8%**）、最好 10,512（+34.7%）。所以「回升」
係：**cluster 設定（最大）+ data 對齊（中）+ 量測協議/卡 erase 狀態（大、但屬量測條件）**，
唔係 production driver 改動。

**B. Runtime 健康**

- boot B01–B11 全 ok（fresh 149.95 ms；B02 storage+cfg 149.9 ms 几乎全係 SD init＋mount）。
- `hwcheck` 12 條 claim（SDIO 6＋PIN 6）、**零 GPIO conflict**；WDT 5 s panic 兩個
  IDLE 都有檢查；heap 87,375 B、PSRAM 8,371,968 B；static bss 177,968／data 40,779。
- 9 個 task（見 C）；log 喺 prepare+bench 全程 produced 23→23（0 新行、dropped 0）；
  動作表 81 條。
- SD：4-bit 40 MHz、30,436 MB、64 KB cluster、4 KB aligned、discard+FULE。

**今次修好嘅問題**

- **`/data/cache` 從來冇人建** → 每次開機 `state` 都 `E NCSTATE 寫入開檔失敗`
  （`NC_STATE_PATH=/data/cache/state.ncst`，但 FAT 映像冇空目錄）。已喺
  `nc_state_file.c` 寫入前 `ensure_parent_dir()`（EEXIST 當成功）；實測之後
  `NCSTATE hit：11 筆、89 B`、`/cache/state.ncst` 89 B 存在，B02 由 410 ms（首次建
  cache）→ 149.9 ms（之後）。
- `status rt` 加 **`core`** 欄（task affinity）：本板開
  `CONFIG_FREERTOS_USE_STATS_FORMATTING_FUNCTIONS`＋`CONFIG_FREERTOS_VTASKLIST_INCLUDE_COREID`
  （只係 task list 幾 byte，診斷用）。

**未清乾淨清單（已確認，未改）**

1. **tests 映像仍然 link I80**：lab test_action 有 `0xF030 I80_DMA` 測試指令
   （`#include "esp_lcd_io_i80.h"`）→ IDF `esp_lcd` I80 bus driver 入 image
   （`esp_lcd_new_i80_bus`…）。**release 冇 lab 就唔會**；要清就 gate 呢個測試指令。
2. **pixel nce 物件（~0.6 KB）**：`main.c status_put_nce()` 無條件引用
   `nc_px_nce_last/seq/bytes`，即使 `CONFIG_NETCORE_PIXEL=n` 都 pull 一小塊 pixel；
   可 gate 喺 `CONFIG_NETCORE_PIXEL || NC_ENABLE_TESTS`。
3. **`drv_i80` 組件仍然編譯**（archive 16 個符號）但 final ELF **冇 pull**（0 B，
   死代碼）；建議 component CMakeLists `if(CONFIG_NETCORE_PIXEL)` 排除。
4. **hardware.json/wiring.json 有 enable=1 但冇 driver**：SPI×2、I2C、ENC（PIN 有
   claim）；runtime 只有 12 條 claim → 呢啲腳位唔會初始化（文件化用途，但 config 同
   runtime 唔一致）。
5. **ncm 噪音**：冇 module 時 ncm task 照宣告 → `on_start 失敗 ESP_ERR_NOT_FOUND`
   一行 E log；建議 0 module 時唔宣告。
6. **config hash 唔一致**：`FAT 的 hardware/driver.json 同 build-time 預置唔同
   （fat=0x1f41f8f7 build=0xeb60e55e）`→ activation 表屬舊 build；enable 類改動要
   rebuild。要清就重生 `/data/config` 對齊 build preset。
7. SD_HOST `input line delay not supported` ×2（S3 host 無 input delay，fallback 0）
   ——無害但每次開機兩行 W。
8. esptool 直燒後要 `--after watchdog-reset`（§7.460 已記）。

**C. 跨核心清單（runtime 實測，`status rt` core 欄）**

| core | tasks（prio） |
|---|---|
| **core0** | main(1)、decode0(8)、hw_gpio(6)、nc_log(2)、esp_timer(22)、ipc0(24)、IDLE0(0) |
| **core1** | ipc1(24)、IDLE1(0) —— **冇工作** |

- 9 個 task **全部 pinned**，冇任何 `core=-1`（unpinned）→ 現時**冇任務喺兩個 core
  之間遷移**。
- 任務管理器仍支援 `CORE_ANY`（`xTaskCreate` 浮動）；`tasks.json` 嘅 affinity 可以
  把 hw_gpio／net 派去 core1（router 現時只有 usb0→core0、nctx→core0，所以 decode1
  未開）。
- 現存跨核共享點：`nc4` bus 嘅 mutex（decode 同各 line 生產者共用）、IDF
  `ipc0/ipc1`、esp_timer callbacks（core0）。日後若開 decode1（core1）或 pixel
  pipeline（core1），要繼續守 bus mutex 同 buffer 擁有權契約。

> **2026-11-30 更正（見 §7.464）**：nce 屬 pixel effect 任務（唔應該由 main 無條件引用）；
> I80 已用自家 `drv_i80`、tests 映像舊 esp_lcd 測試已移除；hardware/wiring config 唔係
> 資源緩衝 cache，亦同跨核心無關（跨核只指 task affinity）。


---

<a id="7-464"></a>

### 7.464 2026-11-30（按用戶指正修正：nce 歸屬、I80／esp_lcd、create 分解、資源 vs 跨核）

**1. pixel nce 物件（用戶指正：佢係效果器一部分、應跟 pixel effect 任務，唔應由 main 引用）**

之前 `main.c` 無條件 `#include "nc_px_nce.h"` ＋ `status_put_nce()` → 即使
`CONFIG_NETCORE_PIXEL=n`，`libpixel.a` 嘅 nce/layout 物件都會被 pull 入 image。

已改：
- main 嘅 include／forward decl／status block／實作全部 gate 喺
  `CONFIG_NETCORE_PIXEL`；pixel 關 → **ELF 0 個 `nc_px_*` 符號**、`status '?'` 冇
  "nce" key（`status nce` 回 `{}`）。
- `status_put_nce()` 由「copy 12 B payload」改成**只讀 `pub`／`px` 32-bit 計數**：
  nce 係「單 writer（ncm 模組任務）／單 reader（pixel effect 任務）」雙緩衝契約，
  decode 任務再 copy 一份就變第二個 reader（跨核競態）。
- lab `test_ncm_action` 嘅 nce init／publish 同樣 gate 喺 `CONFIG_NETCORE_PIXEL`。

**仍然存在、要你決定嘅跨核事實**：nce writer = `ncm` 模組任務（`NCM_TASK_CORE=1`），
consumer = `pixel_effect_task` effect loop（`.core=0`）→ **nce 實際係 core1 → core0
跨核**；buffer 先 alloc PSRAM（fallback internal），目前只有 compiler barrier、冇
cache msync。要「跟隨 effect core」有三個做法：(a) `ncm` 任務改 pin core0（WAMR 會同
decode 爭 core0）；(b) effect loop 改 core1（改 pipeline 排程）；(c) 保持跨核但 buffer
改 internal／加 msync。**未改**，因為會影響 WAMR 執行同 pipeline 效能，等你揀。

**2. I80／esp_lcd（用戶指正：我哋最後自己寫了驅動，應該完全離開 esp_lcd）**

- Production 路徑：`drv_i80` 有兩個實作——`nc_i80_drv.c`（esp_lcd 版，未開 DIRECT 時
  fallback）同 `nc_i80_drv_direct.c`（**自家直接寫 LCD_CAM**）。preset
  `ports/presets/s3-generic-psram/sdkconfig.defaults`、`s3-generic-nopsram` 已開
  `CONFIG_NETCORE_PIXEL_I80_DIRECT=y` → pixel 板 production 用自家驅動。
- **tests 映像仲 link esp_lcd 嘅原因**：lab 舊 `0xF030 I80_DMA` 測試（2026-11 寫，
  當時用 `esp_lcd_panel_io_i80`）仍然留喺 `test_action`，`#include "esp_lcd_io_i80.h"`
  → pull IDF esp_lcd I80。
- 已移除整個 0xF030 測試（連 include／table 項）。驗證：tests 映像
  `esp_lcd_*` 符號 **0 個**、`esp_lcd_new_i80_bus`／`panel_io_i80` 全冇；map 只剩
  linker `LOAD libesp_lcd.a`（冇 member pull，0 B）。
- 注意：0xF030 嘅歷史數字仍喺註記（`buffer-patterns.md`、`led-controller-plan.md`、
  `wifi-espnow-led-tests.md`）；要重測 I80 DMA 應該改用 `drv_i80` API（`nc_i80_drv_*`，
  install→slot_buf→submit→slot_done），唔好再用 esp_lcd。

**3. FAT 建立 2 MB 為何冇 4K／16K／32K／64K 分解（用戶問）**

因為**協議上「建立」只量一種 chunk**：`0xF012` 建立 = `fopen("wb")` ＋ 64 KB
`fwrite` 迴圈 ＋ `fclose`，一個數字；4K／16K／64K 係 `0xF018 WR_SWEEP` 量**覆寫**
（唔係建立），32K 只有 `0xF019 STAGE` 有（而且 32／64 KB 因內部 DMA 限制跑唔到）。
2026-11-07 基準表同樣只有一個 create 數字。要 create-per-chunk 可以加
`0xF01x CREATE_SWEEP`（lab only）——未做，講聲就加。

**4. hardware.json／wiring.json 係配置，唔係資源緩衝 cache，亦唔關跨核心（用戶問）**

- 兩個 JSON 係**配置**：B02 parse 成 typed cfg（pins／sdio／spi／i2c／uart／pwm），
  driver 據此 claim 腳位；boot `hwcheck` 12 條 claim（SDIO 6＋PIN 6）就係佢嘅產物。
- **資源緩衝**係另一條路：component 用 `nc_res`／provides 宣告 → memory plan 統一
  carve（`status mem.plan`：`nc4.reply0` 2,615 B PSRAM、`usb.rx` 4,128 B internal；
  `status provides` 同 `status mem` 可查）。hardware.json 唔會產生 buffer。
- **跨核心**只指 task affinity（`status rt` 嘅 `core` 欄；-1=unpinned）。hardware
  config 冇 core 概念。之前 §7.463 把「SPI/I2C/ENC enable=1 但冇 driver」放喺
  「未清乾淨」係指 **config 同 runtime 唔一致（冇 claim）**，唔係跨核；措辭已喺
  §7.463 更正。

**今次驗證**：build rc=0；tests 映像 `nm`：`esp_lcd_*`=0、`nc_px_*`=0；
開機正常（B01–B11 ok、9 tasks 全部 pinned）；`status '?'` 冇 "nce"；
host tests 全過；commit 未 push。


---

<a id="7-465"></a>

### 7.465 2026-11-30（按用戶指示：ncm 核心交任務管理器、.ncc 快取語義、SD create 甜蜜點、I80 舊測試捨棄）

**1. ncm 係「任務管理器同一層」的載入器，唔再自己揀核心（已改）**

- 移除 `NCM_TASK_CORE 1` 寫死：ncm loop 改 `.core = NC_TASK_CORE_ANY`（`-1`），
  `nc_mod_set_task_placement(NC_TASK_CORE_ANY, prio)`。
- 插件任務（`kind=normal`）嘅核由 **tasks.json affinity** 決定（任務管理器收斂）；
  effect 插件唔係獨立 task，跟 ncm task 當刻所在核執行；manifest 寫嘅 core 只當
  提示（CORE_ANY 時唔再硬性拒絕，見 `nc_mod.c`）。
- **冇模組時**：arena=0 → 唔宣告（省 32 KB PSRAM）、`on_start` 回
  `ESP_ERR_NOT_FOUND` → 任務管理器改為 log `W [ncm] 未啟動：冇工作／缺資源`，
  唔再係 `E on_start 失敗`；loop 唔建立。所以「唔啟動就唔會有宣告／資源」成立。
- **未做（要你決定）**：真正「臨時核心資源池」——ncm 開機載入／編譯完如果想歸還核心，
  要喺 task manager 加 borrow/return（ncm 用「用完即還」模式；有 live 模組時才長期
  佔 loop）。現時 ncm loop 只喺有模組時存在，但一旦存在就長期跑（module tick）。
- pixel pipeline 嘅 `.core`（effect=0／paint=1／encode-render=CONFIG_NETCORE_PIXEL_CORE）
  係**默認值**，NORMAL 任務可以用 tasks.json affinity 調配（tm 有收斂邏輯）；如要連
  默認值都交 config，講聲再改。

**2. `.ncc`（layout cache）語義（用戶問：唔啟動唔應該入 cache）**

- `.ncc` 只由 **pixel_paint_task** 喺 pixel 開啟、mode／map／effects 有實際內容時寫
  （`/data/cache/<key>.ncc`＋`names.ncc`）；key = mode_hash＋map_hash＋px＋assets_hash。
- 改 effects／map／mode → key 變 → 舊 `.ncc` 由 `cache_cleanup_stale()` 刪（唔會無限
  累積）；pixel 關 → paint task 唔存在 → **完全唔會寫 `.ncc`**。
- 即係：唔啟用 → 唔產生 cache；要啟用 → 改 `/data/pixel/...` 檔案＋重啟（build 時
  重新掃描）。同 `state.ncst`（state 派生快取）係同一個 `/data/cache` 目錄但唔同檔；
  上次加 `mkdir /data/cache` 係為 `state.ncst`，唔會令停用嘅 pixel 產生 `.ncc`。

**3. SD 建檔吞吐 vs chunk（新 `0xF043 SD_CREATE_SWEEP`；每次 fresh prepare）**

| fwrite chunk | 建檔吞吐 |
|---:|---:|
| 4 KB | 2,034 KB/s |
| 8 KB | 3,413 KB/s |
| 16 KB | 4,912 KB/s |
| 32 KB | **7,752 KB/s（64 K 的 80%）** |
| 64 KB | 9,662 KB/s |

（同 session 一次過 sweep：1,971／3,296／4,968／7,598／9,709，趨勢一致。）
結論：64 KB 唔係唯一選擇——**32 KB 已經有 64 K 的 80% 吞吐、buffer 少一半**；
16 KB 只剩 51%。要平價 buffer 就 32 KB；要最大吞吐就 64 KB。工具：
`tools/sd_bench.py create [--chunk-kb N]`（每次量之前 `prepare --yes` 保持乾淨卡）。

**4. I80 舊測試：完全捨棄**

lab `0xF030 I80_DMA`（esp_lcd 版）已移除，tests 映像 `esp_lcd_*` 符號 0 個；
production 用自家 `drv_i80` DIRECT（preset 已開）。歷史數字保留在
`buffer-patterns.md`／`led-controller-plan.md`／`wifi-espnow-led-tests.md`（已標註
指令已移除），新測試一律用 `nc_i80_drv_*`。

**驗證**：build rc=0；開機 ncm 只餘 W「未啟動：冇工作／缺資源」、冇 E；
`status rt` 9 tasks 全 pinned；`0xF043` 量到上面數字；host tests 全過；未 push。


---

<a id="7-466"></a>

### 7.466 2026-11-30（config 也走「runtime 生效」：實測 enable 改檔案＋reboot 就得；status act 分 build/run；nce 只餵效果器）

**1. config 設定：同 `.ncc`／state 一樣係 runtime 行為（實測）**

- 我哋嘅 `hardware.json`／`driver.json` **型別化段**（ETH／SDIO／PIN／PWM／UART／I80��SPI、
  LED）一直係 runtime parse＋覆蓋；**enable 改完 reboot 即生效、唔使重 build**。
- **實測**（2026-11-30）：`/data/config/hardware.json` 將 `PIN.enable` 由 1 改 0 → 上傳
  ＋reboot（冇 rebuild）→ boot log `hwcheck` claims **12 → 6**（只剩 SDIO 6 條）；
  改回 1 → reboot → claims 回復 12。證明 runtime 生效。
- 之前句「改 enable 要重 build」係**講錯／過時**：真相係——
  * **已型別＋有 driver** 嘅段：改檔案＋reboot 即生效；
  * **未型別段**（I2C／I2S／ENC／XL9555…，`nc_cfg_types.h` 明寫只計 unknown）：
    寫 `enable=1` 都**唔會生效**，要加型別＋driver（rebuild）先得；
  * build-time `s_act[]` 表只係**診斷對照**，唔係開機決策。
- `status cfg` 已改：`act.build_en`（build 表）同 `act.run_en／act.run`（今次真正生效，
  由 typed cfg 計）並列；警告文字改成上面嗰套。實例：build = `pin,sdio,spi,i2c,enc,usb`
  （6），run = `pin,sdio,spi,usb`（4）——i2c／enc 因為未型別所以唔生效。
- 同 `.ncc`／state 模式一致：**未啟用／未支援 → 唔宣告、唔生效、唔入 cache**；
  state 係派生 cache（`state.ncst`，key = cfg src_hash），config 就直接 parse
  （`status cfg.t.cfg_us` 實測 ~28 ms；如果之後想省呢 28 ms，可照 state 做一個
  「cfg 派生快取」——未有需要，未做）。

**2. nce 只餵效果器，之後係配對→畫波→reader（更正我之前嘅講法）**

- 全 firmware 只有 `pixel_effect_task` 讀 nce（`nc_px_nce_latest`／`to_vals`），
  冇第二條 reader 路徑。正確資料流：
  `插件效果（ncm task tick 內嘅 WAMR 模組）→ publish nce → 效果器 pixel_effect_task
  → 配對層 pixel_paint_task（舊名 pair；抖動已併入）→ 畫波層 pixel_encode_task
  （舊名 wave）→ reader／推送 render_task（push）`。
- 所以 nce 嘅跨核問題只存在「ncm task（writer）→ pixel_effect_task（consumer）」
  一段；effect 之後嘅階段全部係 ring／buffer 契約，冇 nce。之前我把成條 pipeline
  講成 writer→reader 係唔準，已更正。

**驗證**：build rc=0；`status cfg` JSON 合法（`act.build_en`/`run_en` 同時出現）；
PIN toggle 實測 12↔6 claims；host tests 全過；未 push。


---

<a id="7-467"></a>

### 7.467 2026-11-30（ncm 係常駐嗎？只有 effect 類需要佢；單 live → 建議臨時 host 而唔係雙核常駐）

**事實（由 code 確認）**

- **ncm task 係常駐 host，但只喺「有 live effect 模組」期間**：
  `nc_mod_task()` 係 for(;;) loop，每 tick `nc_mod_tick()` 叫 live 模組一次
  （effect 類，`publish_hook=true` → 會 publish `.nce`），亦負責「兩幀後釋放舊
  模組」。冇任何模組時 task 根本唔宣告／唔啟動（§7.465 已改）。
- **只有 effect 類需要 ncm host**：task 類模組（`kind=task`）有自己 attach 嘅
  `module_loop`（由任務管理器按 fps 起 task），`slot_tick(..., false)` →
  **唔會 publish nce、亦唔經 ncm tick**；佢哋嘅核由 **tasks.json affinity** 決定。
- 現時 ncm 係**單一全域實例**：一個 arena、一個 WAMR backend、一個 `s_live`；
  effect 模組直接喺 ncm task context 執行 → 「effect 嘅核」＝ ncm host 嘅核。
- **任務管理器目前冇 runtime set_core 能力**（`nc_task.h` 明寫「跑在哪個核是開機時
  決定的（宣告的 affinity＋router）」）→ 所以「隨時把任務調去另一核」**現時唔會發生**；
  如將來加呢個能力，才需要 host 跟隨／雙 host。
- 已加診斷：ncm loop 第一 tick 印 `ncm host core=X`；若 effect manifest 宣告
  core 同實際 host core 唔同會出 W（CORE_ANY 之前係靜靜跳過檢查）。

**選項**

| 方案 | 內容 | 代價 |
|---|---|---|
| **(A) 臨時 host（推薦）** | live effect 同時只有一個 → 開 effect 時喺佢要嘅 core 建 ncm host（borrow core），停止／卸載就收返（return）。符合「用完釋放避免碎片」 | 要 task manager 借還核心 API（或 ncm 自管 `xTaskCreatePinnedToCore` host）；tm 現時未有 runtime 調核 |
| **(B) 雙核常駐 host** | ncm0＋ncm1 各一套 arena／WAMR／`s_live`，兩核可同時播 effect | `nc_mod` 由 singleton 改 per-core context（大 refactor）、RAM×2、兩個常駐 task |
| **(C) 單 host＋開機揀核** | 依 effect manifest core／config 喺 boot 決定 host 核 | 最簡單，但唔支援 runtime 換核 |

**建議**：(A)。因為 effect 係單 live，任何時間最多需要一個 host；兩核常駐只有
「同時兩核都要效果器」才值得，而目前 pipeline 設計係單一 effect。

**現況**：ncm loop 用 `CORE_ANY`（未綁核），0 模組時 host 唔存在（本板冇模組，
所以 effect 路徑未能實機驗）；build/flash 正常。`status` 未顯示 ncm host core —
需要時可以加落 `status ncm`。


---

<a id="7-468"></a>

### 7.468 2026-11-30（效果插件改由 pixel_effect_task 控制：ncm 只做載入器，唔再係常駐 host）

**按用戶定案**：「把它變成個函數由 pixel_effect_task 去控制」——effect 插件嘅
tick 由效果器驅動，ncm 退返做「掃描／載入／卸載」嘅載入器。

**實作**

- 新增 `sw/pixel` 的單 slot hook：`nc_px_effect_hook.h/.c`
  （`nc_px_effect_set_tick_hook()`／`nc_px_effect_tick_hook()`）。
- `pixel_effect_task` 嘅 `effect_loop` 每圈喺自己 core 叫一次 hook；nce 嘅
  `publish` 就喺同一個 context/core 發生（writer=consumer 同核，冇跨核 mailbox）。
- ncm `on_start` 喺 `CONFIG_NETCORE_CONTENT` 之下註冊 `ncm_effect_tick()`：
  按 manifest fps rate-limit（`nc_mod_period_ms()`）之後叫 `nc_mod_tick()`。
- **CONTENT 開**：ncm task `nloops=0` —— 冇常駐 ncm host loop，只有 on_start（拿
  arena／註冊）＋ post_start（載入模組）。effect 插件 lifecycle／retire 跟住
  effect loop 行。
- **CONTENT 關**（本板現況）：保留舊 ncm loop fallback（`nc_mod_task()`），冇模組時
  照樣唔啟動；所以冇 pixel 嘅板行為不變。
- 診斷：`ncm_log_summary()` 喺第一次效果器 tick 時印 scan／load 摘要；若 effect
  manifest 宣告 core 同效果器實際 core 唔同會出 W（之前 CORE_ANY 靜靜跳過）。

**驗證**

- content-off（本板 tests 映像）build rc=0、flash 後開機正常（app 4b137bc7）。
- **content-on compile check**（另開 build dir＋sdkconfig 開 `CONFIG_NETCORE_PIXEL=y`
  / `CONFIG_NETCORE_CONTENT=y`）：build rc=0，ELF 有
  `nc_px_effect_set_tick_hook`／`nc_px_effect_tick_hook` 符號。
- **未做**：真機 effect 路徑（需要 pixel 板＋`.nce` 模組檔；本板冇），所以
  「effect task 叫插件 tick → publish nce → pair/wave/render」全程未有實機數據；
  content-off fallback 亦未用真模組 soak。

**仍然待決**：nce buffer（PSRAM）喺 effect 同 task 類模組之間嘅 coherency；以及
task 類插件嘅 loop 仍由任務管理器管（core 由 tasks.json 決定）——effect 已經同
效果器同 core，task 類本身 independent。


---

<a id="7-469"></a>

### 7.469 2026-11-30（完整模型：任務管理器叫 ncm 掃 .nct／效果器叫 ncm 掃 .nce；之後各自獨立，ncm 按需服務）

**按用戶定案**：
> 任務管理器叫 ncm 掃描任務插件 `.nct` → 處理（attach 任務）→ 效果器叫 ncm 掃描
> 效果插件 `.nce` → 處理 → 之後各自獨立運作；有需要就找 ncm 執行一些東西。

**實作（CONTENT 開時）**

1. `nc_mod` 新增**分組掃描** API：
   - `nc_mod_scan_tasks()`：`/data/tasks`＋`/data/lab/tasks`（`.nct`）
   - `nc_mod_scan_effects()`：`/data/pixel/effects`＋`/data/lab/effects`（`.nce`）
   - `nc_mod_scan_all()` 保留（declare 階段計 arena／legacy fallback）。
2. **任務管理器（post-start）叫 ncm 掃任務插件**：
   `ncm_post_start` → `ncm_load_tasks()`：掃 `.nct` → `nc_mod_merge_cfg()`（tasks.json
   level／affinity）→ `nc_mod_load_all()` → 每個經 `nc_task_attach()` 登記自己 loop，
   **之後獨立運作**（core 由 tasks.json 決定，唔經 ncm）。
3. **效果器叫 ncm 掃效果插件**：
   `pixel_effect_task` loop 開始前叫新的 load hook（`nc_px_effect_set_load_hook`）；
   ncm 提供 `ncm_effect_load()`：掃 `.nce` → 載入 → `nc_mod_select()` 揀第一個做 live。
   之後效果器每圈叫 tick hook（`ncm_effect_tick()`，按 manifest fps rate-limit →
   `nc_mod_tick()`）；nce publish 喺效果器自己 core。
4. **ncm 不再常駐**：CONTENT 開時 ncm task `nloops=0`；佢只係「一堆 API＋開機處理」
   （load/unload/select/status），有需要先叫。CONTENT 關（本板）保留舊 fallback：
   boot 一次過載入全部＋ncm loop tick。
5. 記憶體：arena 仍然喺 declare（B06）掃全部檔案計大小；任務／效果載入共用 arena
   （sequential alloc），單 live effect 模型不變。

**驗證**

- content-off（本板 tests 映像）：build rc=0、flash 後開機正常（app 59f4ec1c）、
  9 tasks 全 pinned。
- content-on compile check（另 build dir，PIXEL/CONTENT=y）：build rc=0，ELF 有
  `nc_px_effect_set_load_hook` 等符號。
- **未驗**：真機 `.nct`／`.nce` 模組（本板冇檔＋冇 pixel 板），所以「掃描→attach→
  獨立跑→按需叫 ncm」全程未有實機數據；要驗就要 pixel 板＋模組檔。

**仍然待決**：nce buffer coherency（PSRAM vs internal）；task 類插件 loop 由任務
管理器按 tasks.json 派核（已獨立）。


---

<a id="7-470"></a>

### 7.470 2026-11-30（最終身體檢查：逐條對「設計理念」審計；修咗 7 項，列 8 項待決）

審計標準（由本 session 用戶指示歸納）：① 唔可以靜靜失效／fallback；② 全部任務可調配
核心、唔好寫死；③ config 改檔＋reboot 生效、generated mirror 係唯一來源；④ ncm 只係
載入器／按需服務，唔常駐；⑤ driver 層純硬件、唔識上層；⑥ lab／release 分離；⑦ 禁死
代碼入 image；⑧ 文件／status 要講真相；⑨ 全部 gate 綠（host／lab_gate／board／sync／
preset／build warnings）。

**A. 今次檢查發現並已修（7 項）**

1. **`status rt` core 顯示 2147483647**：FreeRTOS `tskNO_AFFINITY`（0x7FFFFFFF）被原樣
   輸出，同文件講「-1=可遷移」不符 → status 映射回 -1（實測 hw_gpio = -1）。
2. **hw_gpio（SYSTEM task）`.core = 0` 寫死**：SYSTEM task 唔受 tasks.json 管（`nc_task.c`：
   「房東…config 管不到」）→ 真·硬限制。改 `NC_TASK_CORE_ANY`（實測 status 顯示 -1）。
3. **未型別 hardware 段靜靜失效**：I2C／I2S／ENC／XL9555／USB 喺 `root_keys` 內（唔計
   unknown）但冇 struct／driver，enable=1 完全冇效果亦冇警告。新增 boot `W`（本板見
   I2C／ENC／USB 三行 W）——「唔可以靜靜失效」。
4. **project config 同 generated mirror 漂移**：手改過 project data/config 令
   `sync_*_presets --check` DRIFT、board check 警告。根因係 `ports/hardware/.../driver.json`
   仍留 mp 年代 `USB` 段（generator 會生成、validator 唔認；USB 真相係 wiring USB＋
   system links）。已移除 stale USB、用 sync 工具重生 mirror → **board check 0 warnings、
   sync --check 0 drift、status cfg.act.match = 1**（FAT mirror == build preset）。
5. **Build warnings**（main.c 未用 json/off/first、lab target_fs）→ build 0 warnings。
6. **Stale 註解**（ncm「renderer」、nc_mod「由 ncm task 每 tick 叫」）→ 改成
   「載入器／服務」「由效果器每圈叫」。
7. （前幾輪修、今次覆核 OK）nce 只屬 pixel；I80 esp_lcd 舊測試全刪；config act build/run；
   ncm 只 API＋按需；release 冇 lab。

**B. 仍然存在、未修（連原因；屬設計決策）**

1. **pixel pipeline 默認 core 寫死**：effect=0、paint=1（encode/render 用
   `CONFIG_NETCORE_PIXEL_CORE`）。佢哋係 NORMAL task，tasks.json affinity 可以覆蓋（tm
   有收斂），但默認值係硬編碼；要連默認都 config 就要加欄位/Kconfig。
2. **SYSTEM task 唔可以由 config 改**：`nc4`／`net`／`ncm` 等 SYSTEM task 照 C 宣告跑
   （房東契約）。hw_gpio 已改 CORE_ANY，但其他 SYSTEM task 揀核仍寫死——若「全部任務
   可調配」包括 SYSTEM，要加 config 支援。
3. **`nc_mod` 全域狀態冇鎖**：effect tick（core X）／post-start loader／STATUS（decode
   core）／task attach 都可能同時 call（`s_live`／`s_mods`／`s_arena`），冇 mutex →
   跨核 race 風險（而家 0 模組所以未爆）。修法：public API 包 recursive mutex。
4. **ncm 單一 arena**（任務＋效果插件共用，B06 掃全部檔計大小）——要更獨立可控就拆
   兩個 pool（ncm.task.arena／ncm.effect.arena）。
5. **ncm 冇模組時仍宣告一輪**：`on_start` 回 NOT_FOUND → tm W「未啟動」，但 task 仍喺
   declaration 表出現；要做到連宣告都冇，要 `.enabled` 鈎／延後註冊。
6. **dead component 仍編譯**：pixel／pixel_*_task／render_task／effect_bench／drv_i80
   即使 CONFIG off 都編譯成 archive（pixel 1.2 MB 等），但**冇 link 入 ELF**（release／
   tests nm 0 symbols）；屬 build-time 衛生，唔影響 runtime。
7. `status tasks` 回 `block_too_big`（hint 0x1005）——status UX 小不一致。
8. **未驗真機**：effect／task plugin runtime、content-on、`.nct/.nce` 掃描→attach→
   獨立跑流程（要 pixel 板＋模組檔）；SD 4 KB 寫入卡限制（已另記）。

**C. 已符合理念（抽樣證據）**

- driver 層純淨：6 個 driver（drv_i80／pwm／sd／spi_led／uart／usb）include 上層
  （cfg／hw／task／pixel／status）= **0**。
- lab gate OK；release build（另 build dir）rc=0、warnings=0、bin 712,912 B、
  ELF 內 lab／test／pixel／ncm 符號 **0**；map 冇 libtest_action。
- runtime：9 tasks、只有 hw_gpio unpinned（刻意）、log 0 新行、hwcheck 12 claims 零 conflict；
  本板 cfg.act：build_en 6（pin,sdio,usb,spi,i2c,enc） vs run_en 4（pin,sdio,spi,usb）
  —— i2c／enc 未型別如實反映。
- gates：host tests 全過、board check 0 errors（23 個其他板 pre-existing warnings）、
  sync_hw 0 drift、sync_drv 0 drift、preset_check OK、build 0 warnings。
- config：改檔＋reboot 生效（PIN.enable 實測 12↔6 claims）；FAT mirror==build preset
  （act.match=1）。
- 文件：README 加「config 係生成 mirror＋未型別段會 W」；AGENTS 維護表更新。


---

<a id="7-471"></a>

### 7.471 2026-11-30（按用戶定案：pixel pipeline 核心全部交 tasks.json；SYSTEM 任務輕量化檢視；三項「接受/不做」；兩項下一輪）

**1. pixel pipeline 核心：全部交任務管理器（唔寫死）**

- 四個 pipeline task 嘅 loop `.core` 由硬編碼改 **`NC_TASK_CORE_ANY`**：
  - `pixel_effect_task`（effect）本來 `.core = 0`
  - `pixel_paint_task`（pair）本來 `.core = 1`
  - `pixel_encode_task`（wave）本來 `CONFIG_NETCORE_PIXEL_CORE`
  - `render_task`（push）本來 `CONFIG_NETCORE_PIXEL_CORE`
- NORMAL task 核心一直由 **tasks.json affinity** 決定；冇 config 條目 = `(0,0)` = 唔跑；
  任務管理器 `append_missing_to_cfg()` 會自動補**用戶指定嘅同一格式**：
  `{ "name": "pixel_paint_task", "level": -1, "affinity": [0, 0], "prio": 3 }`
  → 「任務管理器有鐵（entry）但唔啟動，用戶決定點用、喺邊個核跑」。
- 現在 production 嘅 **NORMAL task 冇任何 `.core = 0/1`**（grep 證據）；
  `CONFIG_NETCORE_PIXEL_CORE` 已完全冇人用 → **Kconfig 符號＋兩個 project override 一併移除**
  （避免死 config 靜靜無效）。
- 驗證：content-off／content-on build 都 rc=0、warnings=0（content-on 另外修咗
  `nc_render_task.c` 一個 unused variable warning）。Runtime 驗證見下面「意外」。

**2. SYSTEM 任務（房東）輕量檢視**

- 用戶定案：SYSTEM 係房東、config 管不到可以接受，但應該係**超輕量啟動器／基礎服務**：
  - `nc4`：兩個 per-core decoder（decode0 core0；decode1 只有 router 有 core1 路線才開）
    → 解碼器行為由雙核處理，符合。
  - `net`：**loops = 0**，只做開機線路／路由註冊（boot log `tm cfg net level=1
    affinity=(-1,-1)`）；實際收發由 decoder／buffer 合作。
  - `ncm`：CONTENT 開時 `nloops = 0`，只剩 functions（tm 掃 `.nct`、效果器掃 `.nce`）；
    冇模組 → `on_start ESP_ERR_NOT_FOUND` → `W 未啟動：冇工作／缺資源`。
  - `hw_gpio`：SYSTEM 但已改 `NC_TASK_CORE_ANY`（唔寫死）。
- 仍然由 C 宣告核心嘅 SYSTEM 任務（nc4/net 等）＝房東契約，已接受；不再另行改 config。

**3. 三項「接受／不做」（用戶定案，記錄不再當違規）**

- **ncm 單一 arena**：可以拆但非必要——arena 只係資源，同核心／任務運作無關 → **不做**。
- **ncm 冇模組仍宣告一輪**（on_start NOT_FOUND → W）：無論如何都會執行一輪，冇問題 →
  **保留現狀**（只係 W，唔再係 E）。
- **dead component 仍編譯**（pixel／pixel_*_task／render_task／effect_bench／drv_i80）：
  用戶定義佢哋係**核心常用、性能要求高嘅單元**，正式屬**底層任務**；臨時性嘅才用模組形態
  → **唔當問題、唔加 CMake gate**。

**4. 下一輪處理（已寫入文件）**

- `status tasks` 回 `block_too_big`（hint `0x1005`）→ status UX 小不一致，下一輪修。
- 真機 `.nct/.nce` plugin 流程驗證（掃描→attach→獨立跑→按需叫 ncm；要 pixel 板＋模組檔），
  下一輪做。

**5. 驗證與意外（重要）**

- content-off／content-on build rc=0、warnings=0；host tests、board check（0 errors，
  23 個其他板 pre-existing warnings）、sync_hw/sync_drv 0 drift、preset_check OK。
- **意外**：做 runtime 驗證時，原 Control-Panel-F 嘅 USJ port 消失，macOS 只剩另一塊
  **4 MB SuperMini 板**（`/dev/cu.usbmodem1401`，PSRAM 未接）；我誤將 Control-Panel-F
  app 燒落 SuperMini（boot loop：`octal_psram: PSRAM chip is not connected`）→ 已用
  `artifacts/build/S3_ESP32-S3-SuperMini` 嘅完整 image（bootloader/partition/
  ota_data/app）恢復，boot log／NC4 正常起返。
- **Control-Panel-F 今次冇重新連上**，所以最新 firmware（pixel core CORE_ANY 等）嘅
  runtime 驗證未做，只有 build＋gates 證據；下次要用 16 MB flash／8 MB PSRAM 嗰塊板確認
  （可用 esptool chip_id＋flash size 分辨）。

---

<a id="7-472"></a>

### 7.472 2026-11-30（測試任務環境就緒：一線半雙工 bridge／按 ADDR 轉寄＋OTA／3 板 FPS 長跑；未上板）

**背景（用家原話歸納）**：SuperMini 三塊板，一塊 Master。測試 (a) IO1=TX／IO2=RX
一線半雙工：Master 由 USB 收幀、按 ADDR 轉寄去 UART 並自己解碼，令 PC 可以控制
Slave 的 OTA；(b) 三塊 MCU 超長時間同步跑，看 render 有冇忠實執行設定的播放間隔、
丟幾多步。第一步只要「可以 OTA 的測試環境」，硬件之後才接。

**A. 環境（macOS）**

- `bash tools/hosttest/run_all.sh` **30/30**（含新 `link_test` 回音 9 個 case）。
- IDF **v6.1.1**（`~/esp/esp-idf`）；兩個 image build rc=0：
  - `ESP32-S3-SuperMini` **709,888 B**（0xad500；sha256 `793d8c37…`）
  - `ESP32-S3-SuperMini-16lane` **803,632 B**（0xc4330；sha256 `6ca80b33…`）
  - 兩個都在主樹用 **`--fresh`** build（commit `18e5cbd`，`git_dirty=false`、
    `idf=v6.1.1`）；舊 build dir 的 `CONFIG_NETCORE_WIFI=y` 已清走（見 E）。
- `tools/ota.py` 新增 `--addr`（預設 0xFFFF，舊行為完全不變）；經橋 OTA 用
  `--addr 0x0011`。

**B. 半雙工回音抑制（production，opt-in）**

- **問題**：一線半雙工 TX／RX 接同一條線，Master 會由自己的 RX 收回剛轉寄出去的幀。
  若那條線有接 decode：單播到本機會執行兩次、廣播會執行兩次、主機看到自己的請求
  被 echo 一次（工具容易誤判、多一倍 USB 流量）。
- **做法**：`nc4_link_set_echo()`／`nc4_link_is_echo()`（`nc4_link.c`）：
  - 只記**經 `nc4_link_send()` 成功交出**的整幀（轉寄）；指紋 = `(長度, 尾 4 B CRC)`；
  - `parser_dispatch()` 在**轉寄與 ADDR 過濾之前**查，命中即整幀丟棄；
  - handler 回覆不經這張表 → 正常回覆永遠唔會被誤殺；
  - 每線 2 格 FIFO、無時間窗（慢速線 115200 都唔會漏）；預設**關**，由
    `system.json` 的 `links[].echo: 1` 明確開（UART TX↔RX 迴路測試反而要靠回音）。
- **可觀察**：`status net` → `links.echo_drop`；開機 log 會印哪條線開了。
- 驗證：`link_test` 加 9 個 case（預設關、命中一次、重複、CRC／長度不同、未登記、
  NULL、`stats reset` 唔清 pending 回音）；host 全綠。

**C. 測試台（lab；唔污染主體）**

- `modules/lab/onewire_ota_lab/`
  - `config/hardware-uart.json`：UART0 TX=IO1／RX=IO2、921600、16 KB ring、`en=-1`。
  - `master.json`（cID 0001；`usb0→[decode0,uart0]`、`uart0→[decode0,usb0]`；`echo:1`）；
    `slave-a.json`（0011）／`slave-b.json`（0012）只收（`usb0`／`uart0`→`decode0`）。
  - **`rx.region = 4224`**：收得落一整幀 OTA WRITE（4,113 B）；預設 1,024 會永遠
    重同步失敗 —— 呢個係 bridge OTA 第一個坑。
  - `owlab.py`：`role`（上傳配置＋reboot＋驗證）、`scan`（按 ADDR 掃）、
    `echo`（讀 `echo_drop` 前後差分判斷硬件有冇回音）、`show`（sys／net）。
  - README：接線假設、位址表、步驟、驗收、已知限制（半雙工冇仲裁、回覆 ADDR =
    `master_cid`）。
- `modules/lab/fps_sync_lab/`
  - `fps_sync.py`：多裝置 `PORT@ADDR`（可同一 port 多 addr＝經橋）；同一刻清零
    0xF081、定時取樣、CSV；算 `missing steps = 主機時間/target − n`、`overrun`／
    `starved`／`bad`、速率 ppm、板間相對 ppm 同相位差。
  - `fpslab_assets.py`：用 NC4 FILE 上傳 project 的 `data/pixel`＋`0xF06F` reload。
  - README：判讀表、晶振漂移的物理限制（10 ppm ≈ 36 ms/小時；要鎖相只有硬 sync
    線／master 廣播 tick／週期 resync 三條路）、驗收與記錄欄位。

**D. 未做（等硬件；接上就跑）**

- `role` 上三塊板 → `scan` 3/3 → `echo` 的 `echo_drop`；
- 經橋 OTA 實測吞吐／SHA（921600 理論上限 92 KB/s；實測未量）＋Master 自己
  `status sys` 只回一次；
- 三塊板 16lane 映像上資產 → `fps_sync.py --check` → 小時級長跑；
- baud 115200／460800／921600 對比；兩塊 Slave 同時回覆碰撞率；
- 本機有 4 MB SuperMini 在 `/dev/cu.usbmodem1401`（上輪留下），但被兩個 python
  程式佔住、且 sandbox 唔准開 tty → 未驗；要用時先關掉佔 port 的程式。

**E. 兩個環境注意（實測）**

- **主樹的 build dir 有舊 sdkconfig（`CONFIG_NETCORE_WIFI=y`）**：同一個 commit
  不 `--fresh` 出 **1,224,416 B**、`--fresh` 出 **709,888 B**，差額 ~500 KB 就是
  Wi-Fi。已用 `--fresh` 重建測試 image；**之後改 sdkconfig／換 project 記得
  `--fresh`**，否則會沿用舊配置（AGENTS §13 已記）。
- 期間另一個 session 亦 commit 了 `e7bb1af`（tasks.json 自動模板 prio 跟 loop
  宣告值）→ 對本測試無影響：橋的 tasks.json 是空的、FPS 的 16lane tasks.json
  明列四條 pixel 任務，兩者都不會用到「自動補寫」那條路徑。


---

<a id="7-472-2"></a>

### 7.472 2026-11-30（tasks.json 自動模板嘅 prio 跟原本設計；兩塊板重新連上並驗證）

**1. 任務管理器自動補 tasks.json：prio 用固件原本 loop 宣告（唔再硬編 3）**

- 用戶澄清：`{ "name": "pixel_*_task", "level": -1, "affinity": [0,0], "prio": 3 }`
  入面嘅 **prio 3 只係例子**；實際應該跟原本設計（loop 宣告值）。
- `nc_task.c append_missing_to_cfg()`：`prio = s->def->loops[0].prio`（fallback 3）。
  實際值：`pixel_effect_task`／`pixel_paint_task` = `NC_PRIO_OTHERS_MAX-1` = **5**；
  `pixel_encode_task`／`render_task` = `NC_PRIO_OTHERS_MAX` = **6**。
  → 自動補出嚟嘅模板例如
  `{ "name": "pixel_effect_task", "level": -1, "affinity": [0,0], "prio": 5 }`。
- `nc_mod` 任務插件：`attach_module()` 嘅 loop prio 同 `nc_mod_merge_cfg()` 補寫
  cfg 嘅 prio 都改跟 manifest `decl.prio`（冇宣告 fallback 3，同舊行為一致）。
- 用戶仍然有最終決定權：改 tasks.json 嘅 level／affinity／prio 即生效（reboot）。

**2. 順手修 build warning（WS）**

- `bus_net/nc4_line_net.c`：`s_ws_http`／`ws_producer` 喺 `CONFIG_HTTPD_WS_SUPPORT`
  關閉時定義但未用（2 個 warning）→ 加同一 guard；content-off build **0 warnings**。

**3. 兩塊板重新連上（識別清楚，避免再撈亂）**

- `/dev/cu.usbmodem11401` = **Control-Panel-F**（esptool：Flash **16 MB**、
  `h_ps = 8,371,968`、`cid=0x9830`）。
- `/dev/cu.usbmodem1401` = **SuperMini**（Flash **4 MB**、無 PSRAM；上次誤燒
  Control-Panel-F app 後已用 SuperMini build 完整 image 恢復，boot/NC4 正常）。
- 已把最新 tests 映像 flash 去 11401：`fw=49cfab6`、`app=1eb8698e`、`up_s=6`；
  `status rt` 9 tasks、`hw_gpio core=-1`；`status cfg.act` match=1
  （build_en 6：pin,sdio,usb,spi,i2c,enc；run_en 4：pin,sdio,spi,usb）。
- 驗證：content-off build rc=0/warnings=0（已 flash）；content-on compile check
  rc=0/warnings=0；host/board/sync_hw/sync_drv/preset gates 全綠。

**4. 下一輪（不變）**

- `status tasks` block_too_big UX；真機 `.nct/.nce` plugin 流程驗證。

---

<a id="7-473"></a>

### 7.473 2026-11-30（真機首跑：Master 上板、bridge 配置生效；修 USJ poll＋IDLE WDT；未有 Slave）

**硬件**：SuperMini（4 MB flash／2 MB PSRAM，MAC `24:ec:4a:2c:59:60`）插喺 macOS。
用家只接咗**一塊（Master）**，Slaves 未接；一線接 IO1=TX／IO2=RX（硬件用家已處理），
GPIO48 係板載 RGB。用家已入睡，本節全部係先跑嘅真機結果。

**A. 兩個 firmware bug（真機撞到、已修、已 commit）**

1. **USJ PULL 每 10 ms 只讀 64 B（6.4 KB/s）**（`95dcebf`）
   - `nc4_bus_task_entry()` 把 `last_data_us` 宣告喺 `for(;;)` **裡面**，每輪重設 0 →
     「有資料就 1 ms 再讀」永遠唔成立 → PULL 永遠等 `DEFAULT_POLL_MS`=10 ms。
   - 實測（同一個 port、同一支 pyserial、只換 firmware）：OTA WRITE **114.7 s＝6.0 KB/s**
     → **13.6 s＝50.8 KB/s（8.5×）**。
   - **更正舊講法**：AGENTS §0.5／§8.1 以前把 6.4 KB/s 歸因「macOS 主機側排程」；
     今次證明係 firmware。USJ 上限 ≈64 KB/s（64 B／1 ms），實測 51–55 KB/s；
     CDC（TinyUSB）映像仍 ~158 KB/s。
2. **持續資料令 IDLE 餓死 → task WDT（`rst=6`）**（`2886e5b`）
   - decode loop 的 busy 分支只用 `taskYIELD()`，prio 0 的 IDLE0 永遠輪唔到。
   - 真機：UART 4 KB×24 幀洪水 → `task_wdt: IDLE0 (CPU 0) did not reset…`、
     `CPU 0: decode0`、backtrace `nc4_bus_task_entry`（`nc4_bus.c:645`）→ 重啟；
     之前另一次同一測試令板子**90 s 完全唔答 status**（esptool hard reset 救返）。
   - 修法：busy 分支每 256 輪 `vTaskDelay(1)`（HZ=100 → 10 ms；成本 0.4%）。
   - 修後同一個洪水（98 KB／1.44 s＝68 KB/s）**冇 WDT**、status 正常。

**B. FILE 路徑 bug（lab 工具，`9dbd869`）**

`nc4_file.py` 的 remote path 係 store-relative（base=`/data`）。`owlab role` 以前寫
`/data/config/system.json` → 實際落 **`/data/data/config/system.json`**；上傳與
FILE_QUERY 都成功，但開機 cfg 仍然讀舊預置 → 上完 role、reboot 之後 **cid 冇變**。
改寫 `/config/hardware.json`、`/config/system.json` 之後一次 OK；`owlab role` 的
reboot 亦改廣播（新 config 生效前板子仍是舊 cID），重啟後會掃 port 改名。

**C. 上板驗證（Master，fw `2886e5b`）**

| 項 | 結果 |
|---|---|
| 角色配置 | `cid=0x0001`；boot log `cfg: system: links=2 routes=2` |
| UART | `uart_drv: port=0 TX=1 RX=2 baud=921600（ring 16384/16384）` |
| 路由 | `usb0→[decode0,uart0]`、`uart0→[decode0,usb0]`；`轉寄：2 條可用、0 條冇出口` |
| 回音抑制 | `link uart0：半雙工回音抑制 ESP_OK`；`links.uart0.echo=1` |
| 4 KB 轉寄（OTA WRITE 4,115 B） | host write 35.3 ms（113.9 KB/s）；link **+4,115 B**、drops 0 |
| 回音量測 | `echo_drop` 0 → **冇觀察到回音**（RX 冇接 TX／硬件有方向控制）；UART bus RX frames=0、crc/bad=0 |
| OTA（USB-only 配置） | 13.6 s＝**50.9 KB/s** |
| OTA（master 配置，forward＋decode，`--addr 0x0001`） | 12.7 s＝**54.8 KB/s**，冇 WDT |
| 洪水（24×4 KB，1.44 s） | 冇 WDT；之後 `status sys` 正常（`rst=3`） |

**D. 未做（要 Slave 板）**

- `owlab scan` 3/3、經橋 OTA 去 `0x0011`／`0x0012`（UART 邊界 92 KB/s，PC→UART→Slave
  預計 ~50 KB/s）；
- Slave 回覆經 `uart0→usb0` 回到 PC；
- 兩塊 Slave 同時回覆的碰撞（半雙工冇仲裁）；
- 三塊板 FPS 長跑（16lane 映像＋`/pixel` 資產）。

**E. 現況**

- 板上：fw **`2886e5b`**（`app=9bc5af3e`）、**master 配置**、`cid=0x0001`、`rst=3`；
- artifacts：SuperMini **709,824 B**（sha256 `f4412735…`）、16lane **803,536 B**
  （sha256 `693aed87…`），兩者 `git_dirty=false`、`idf=v6.1.1`；
- 未 push。

---

<a id="7-474"></a>

### 7.474 2026-11-30（按用家指定：用 mp schema 既有指令；加 MODE_*／flash3；Master 已到 f08dbdf）

**背景**：用家指定 `mp_Net-Core/slave/schema/*.json` 係唯一指令表，**尽量唔好加新
指令**；三機同步「設置模式」就夠；OTA 已經做好。要求：準備好三塊板 → 叫用家連線 →
開始測試；将来另外兩塊由我 OTA 更新。

**A. 加到 mp 既有指令（payload 完全跟 `slave/schema/pixel.json`）**

| 指令 | ID | 行為 |
|---|---|---|
| MODE_LIST_QUERY → RSP | 0x3101／0x3102 | `type,count,entries u16 LE`；LED type=1，內部 id = mode JSON id |
| MODE_GET → RSP | 0x3103／0x3104 | `type,id,elapsed_ms,total_ms,running`（binary LE，11 B） |
| MODE_SET | 0x3105 | `type,id,start_delay_ms u16,brightness u8`；**無 ACK**（mp 語義） |
| MODE_STOP | 0x3106 | `action u8`；下一個幀邊界轉黑 |

- `start_delay_ms` 喺 paint loop 嘅幀邊界等（`mode_request()` 最後才寫 pending，
  decode／paint 兩個任務唔會睇到半套）；三塊板同一個 delay → 同一刻起播。
- brightness：255 = 不改（mp 約定）；其他值**明確 log 未支援**（show 12-bit 零拷貝
  冇 per-pixel 亮度乘），唔會靜靜當冇事。
- 0xF06D（內部測試）改為經同一個 `mode_request()`，行為不變。
- **冇新增任何新指令**；MODE_* 只在 pixel 映像（`CONFIG_NETCORE_CONTENT`）。

**B. 三塊板一次過準備：`modules/lab/onewire_ota_lab/flash3.py`**

- 掃 `/dev/cu.usbmodem*` → probe `STATUS_GET sys` → 派角色：
  cID=0x0001 的板 = Master，其餘按 port → slave-a(0x0011)／slave-b(0x0012)；
  可用 `--master/--slave-a/--slave-b` 覆寫。
- 每塊板：**先上角色配置（不 reboot）、後 OTA**（配置寫 FAT，OTA APPLY 後即生效，
  唔需要 OTA 後再搵改名 port）→ 最後按 cID 掃返三塊驗證。
- 預設乾跑；`--go` 才做。空白板會標「冇 NC4 回應」→ 要 BOOT+download mode。

**C. 產物（commit `f08dbdf`，`git_dirty=false`）**

- bridge／plain：`ESP32-S3-SuperMini.bin` **709,824 B**（sha256 `a0d4abd3…`）
- pixel／16lane：`ESP32-S3-SuperMini__ESP32-S3-SuperMini-16lane.bin` **805,344 B**
  （sha256 `0b934723…`）

**D. 板上現況**

- Master 已 OTA 到 **`f08dbdf`**（`app=e4d5f18a`、cid=0x0001、rst=3），
  `uart0`（IO1/IO2 921600、echo=1）＋`usb0` 正常；4 KB 轉寄／OTA 54.1 KB/s 已驗。
- Slave 未接。

**E. 接線後流程（等用家）**

1. 三塊插 USB → `flash3.py --go`（Master＋兩塊 Slave，bridge 映像與角色）。
2. `owlab scan` 3/3 → `echo` → 經橋 OTA 去 0x0011（量 KB/s）→ 兩塊 Slave 回覆。
3. 之後換 pixel 映像（16lane）＋上 `/pixel` 資產 → `MODE_SET`（同一 delay）→
   `fps_sync.py --mode … --delay …` 小時級長跑。MODE_* 未上板（要 pixel 映像）。

---

<a id="7-475"></a>

### 7.475 2026-11-30（單板驗證 pixel 映像＋mp MODE_* 指令＋fps_sync；之後還原 Master bridge）

**目的**：Slave 未接，先用唯一一塊（Master）驗證第二階段（FPS／同步）的 firmware
同工具，避免到時三塊板一齊試才發現指令有問題。做完已還原 bridge 映像＋master 配置。

**A. pixel 映像上板**

- 上 16lane 的 `/config/{hardware,system,tasks}.json` ＋ `/pixel` 資產（effects、
  map/textkit、modes×3、registry，store-relative）。
- OTA `ESP32-S3-SuperMini-16lane.bin`（805,344 B）→ `f08dbdf`、`app=b9d01248`、
  cid=0x5960（MAC 推導）。
- 四條 pixel 任務（用 mp 既有 `0x1005 SYS_TASK_QUERY`，唔用 `status tasks` 因為
  它會回 `block_too_big`）：`render`／`pixel_encode_task`／`pixel_paint_task`／
  `pixel_effect_task` 全部 `level=4, started=1, loops=1`。

**B. MODE_*（mp schema）真機結果**

| 測試 | 結果 |
|---|---|
| `0x3101 MODE_LIST_QUERY` type=1 | `(1, [0x0101,0x0102,0x0103])`（rgb_breath/rainbow/white_breath） |
| `0x3103 MODE_GET`（未設定） | `id=0, elapsed=0, total=0, running=0` |
| `0x3105 MODE_SET id=2 delay=500` | +0.3 s：`running=0`（delay 未到）；+0.8 s：`running=1, elapsed=332 ms`；+1.8 s：`elapsed=1343 ms` |
| `0x3106 MODE_STOP` | `id=0, running=0`（下一個幀邊界轉黑） |
| `0x3105 MODE_SET id=1 delay=0` | `running=1, elapsed=306 ms` |

→ **start_delay_ms 真機有效**：三塊板同一個 delay 就可以同一刻起播（FPS／同步測試
的核心）。MODE_SET 冇 ACK 亦同 mp 一致。

**C. `0xF081`＋`fps_sync.py`（單板 smoke）**

- `0xF081`：`target_us=20000, n=501, avg=20000, sd=6 µs, min=19958, max=20063,
  frames=501`（reset 之後）；`overrun/starved` 由 reset 起計 0。
- `fps_sync.py --mode 2 --delay 300 --seconds 12 --interval 2`：
  `n=501, frames=501, expected=500, missing=-1, overrun=0, bad=0`。
- 修了工具兩個偏差：①摘要用最後樣本時間計 expected（之前用 loop 後 elapsed，
  短跑會假報 +100 步）；②`overrun/catchup/starved/late/bad` 改由 reset 起計 delta
  （`0xF081` 的 reset 只清 jit，唔清累計值）。commit `1a78951`。

**D. 還原**

- 上回 `hardware-uart.json`＋`master.json`＋plain 的 `tasks.json`，OTA 回 bridge
  映像 → `f08dbdf`、`app=e4d5f18a`、cid=0x0001、`uart0`（echo=1）＋`usb0` 正常。
- `/pixel` 資產留在 FAT（bridge 映像冇 pixel，無害）；Master 保持待接 Slave 狀態。

**E. 未做**

- MODE_* 經三塊板同時設定（要 Slave）＋3 板 FPS 長跑；
- `brightness` 未支援（非 255 會 log；255 = 不改）。

---

<a id="7-476"></a>

### 7.476 2026-11-30（待 Slave 期間：329 KB 持續轉寄壓力測試；RX 路徑功能確認；flash3 實跑）

**目的**：Slave 未接，先用 Master 做持續 4 KB 轉寄壓力測試，確認 WDT 修正同
bridge TX 路徑在真實 OTA 流量下穩定；同時看 UART RX 路徑。

**A. 持續轉寄（80 × 4,115 B ＝ 329,200 B，送去死位址 0x00F0）**

- host 寫入：**4.51 s＝71.3 KB/s**（USB→master）。
- master 轉寄：`uart0` link **frames 99、bytes 328,501、drops 0** → 全部送出。
- **冇 WDT、冇 reboot**：`rst=3`、`up_s` 持續增加（之前 24 幀版本已驗，今次 80 幀）。
- 壓力期間 `status` 有一次 3 s timeout（decode 忙住清 backlog），之後正常。

**B. UART RX 路徑（未有 Slave）**

- 壓力期間 `uart0 bus`：copied **76,800 B**、crc_err 0、bad_hdr 0，但
  **`max_dlen=0、max_ok=0`** → 收到嘅係**浮空 RX 的串擾**，冇一個完整合法幀。
- 即係：RX driver／producer／parser **有在工作**（有 bytes 入 ring、有 resync），
  但冇 Slave drive 條線就冇真幀。回音量測 `echo_drop=0` 同理（master 聽唔到自己
  完整 TX → 硬件應該有方向控制，或者 RX 未接到同一條線）。
- 接上 Slave 之後要確認：`uart0 bus frames`／`max_ok` 會上升、`echo_drop` 仍然 0
  （Slave 的回覆唔會匹配 master 送出的指紋）。

**C. USB 側一個 CRC error（壓力下）**

- 80 幀洪水期間 `usb0 crc_err` **+1**（4 KB 一次過寫、decode 又要轉寄 UART；
  USJ RX FIFO 只有 64 B，洪水時掉 byte → 一個壞幀）。
- **OTA 係 stop-and-wait（window=1）**，每 chunk 等 ACK，唔會撞到這個情況；
  之前 master 自己經 bridge 配置 OTA（forward＋decode）54.8 KB/s、0 error。
- 結論：**bridge OTA 保持 window=1**，唔好開 pipelining。

**D. `flash3.py --go` 實跑（只有 Master）**

- 正確：掃到 `cid=0x0001`、派 master、上角色配置（`--no-reboot`）、
  fw 相同 → 跳過 OTA；驗證 `master cid=0x0001 @ port fw=f08dbdf`。
- 修了兩個 lab 工具問題（`8025913`）：①`fps_sync.py` 同一個 port 多 ADDR
  （橋模式）會各自開 Serial → macOS EBUSY；改為每個 port 共用一條連線。
  ②`flash3` 跳過 OTA 時仍然要 reboot，否則新配置未生效（用廣播 reboot）。

**E. 現況**：Master `f08dbdf`、cid 0x0001、uart0 echo=1、`rst=3`；
未有 Slave；等用家接三塊板。

---

<a id="7-477"></a>

### 7.477 2026-11-30（單板 45 分鐘 FPS 長跑：50.000 fps、missing +3／132,000、overrun 0、ring drops 0）

**設定**：pixel 映像 `f08dbdf`（app `b9d01248`）＋16lane 配置／`/pixel` 資產；
`MODE_SET`（0x3105）id=2（rainbow）、`start_delay_ms=1000`；每 60 s 取樣 0xF081
（render 拍）＋0xF071（ring drops/full）＋0x3103（MODE elapsed）。

| 指標 | 45 分鐘結果 |
|---|---|
| intervals `n` | **131,997** |
| frames（render 推送） | **131,997**（每拍一幀） |
| expected（主機時間 / 20 ms） | 132,000 |
| **missing** | **+3 步**（0.0023% ≈ **-22.7 ppm** vs Mac 時鐘） |
| avg / sd | 19,999 µs / 200 µs |
| min / max | 19,937 / 20,074 µs（range 137 µs） |
| overrun / catchup | **0** / 3 |
| starved / late / bad | **0** / 0 / 0 |
| ring drops / full | **0** / 2,243,947（full 係背壓：生產快過 3 格環，唔係丟幀） |
| MODE elapsed | 2,640,266 ms（實際 2,640,000 ms＝44 min；first sample 349 ms） |

**判讀**：

- render **忠實執行 20 ms 間隔**（avg 19,999 µs、sd 200 µs、0 overrun／0 starved）；
  「+3 步」係裝置 40 MHz 晶振同 Mac 時鐘的 ppm 差（-22.7 ppm），唔係丟拍。
- `frames == n`、`ring drops=0`：每拍都有生產、冇被環丟棄。
- `full` 2.24 M 次係正常背壓（paint 比 render 快，3 格環滿就等），唔影響內容。
- 對三塊板的意義：每塊板各自都應該咁穩；板間差異會由晶振 ppm 決定
  （幾十 ppm ≈ 幾 ms／小時），所以「超長時間同步」仍然要到 resync 或硬 sync 線
  （見 `fps_sync_lab/README.md` §5.1）。

**工具**：`fps_sync.py` 加了 0xF071／MODE_GET 取樣同 CSV 每輪 flush（45 分鐘時發現
Python buffer 未滿 → 檔案空白；SIGKILL 會冇數據）。commit 連長跑結果一齊落。

**之後**：已還原 bridge 映像＋master 配置（`f08dbdf`、cid 0x0001、uart0 echo=1），
Master 繼續等 Slave。

---

<a id="7-478"></a>

### 7.478 2026-11-30（UART 內部 loopback 驗證：RX／parser／轉寄／回音抑制全部通過；Master 到 f13cc82）

**背景**：未有 Slave，bridge 的 **RX→parser→轉寄** 同 **echo 抑制** 從未在真機行過。
做法：`hardware.json` 的 `UART.list[].loopback=1`（`uart_set_loop_back`，TX 內部回 RX，
唔需要外接線）；一個配置同時驗 RX 路徑、轉寄、回音表。production 預設 0。

**真機結果（Master、bridge 配置、loopback=1）**

| 測試 | 結果 |
|---|---|
| 自己位址 `STATUS_GET sys` | **replies = 1**（冇抑制會係 2 → 證明唔會重複執行／重複回覆） |
| RX／parser | `uart bus max_dlen=42、max_ok=42、crc_err=0、bad_hdr=0`（42 B payload 完整收到） |
| 回音表 | `echo_drop=4`（3 個死位址幀 ＋ 1 個自己命令；讀取查詢自己的 echo 喺統計快照之後） |
| 轉寄 | `uart0 link frames=5、drops=0` |
| 還原 loopback=0 | `uart bus frames=0、echo_drop=0`（冇外接線、冇回音） |

**產物**（commit `f13cc82`，`git_dirty=false`）：

- bridge／plain **710,128 B**（0xad5f0，sha256 `3e99b58c…`）
- pixel／16lane **805,648 B**（0xc4b10）

**板上現況**：Master `f13cc82`／`app=5a5ed8a1`／cid 0x0001、uart0（loopback=0、echo=1）
＋usb0、`rst=3`。

**未做**：真 Slave 的路徑（Slave 回覆→master uart RX→usb0→PC）仍然要實板；
loopback 只覆蓋「master 自己送、自己收」，唔覆蓋 Slave 的 TX 驅動時序／碰撞。

---

<a id="7-479"></a>

### 7.479 2026-11-30（bridge 30 分鐘浸泡：1,440 × 4,113 B＝5.65 MB、0 drop／0 CRC／0 reboot、heap 平）

**工具**：`modules/lab/onewire_ota_lab/soak.py`——每 10 s 送 8 個 **4,113 B**
（＝OTA WRITE 大小）幀去死位址 0x00F0（master 只轉寄），之後讀 `status sys/net`。

**30 分鐘結果（Master、bridge 配置、冇 Slave）**

| 指標 | 結果 |
|---|---|
| 輪數／幀數 | 180 輪、**1,440 幀（5,784 KiB）** |
| `uart0` link | +1,778 幀、+5,838,714 B、**drops 0** |
| USB `crc_err` | **+0**（每輪之間有 10 s 間隔，唔同 §7.476 的 80 幀連續洪水） |
| UART bus `crc_err` | +0 |
| `echo_drop` | +0（冇 echo 硬件） |
| heap | 241,259 → 241,259（**無 leak**） |
| status 失敗／reboot | **0／0**（`up_s` 一直增加） |

**判讀**：USB→master→UART 轉寄在「每輪 8 幀 + 10 s 間隔」的節奏下 30 分鐘完全穩定；
OTA 的 stop-and-wait（每個 chunk 等 ACK）就係更寬鬆的同類節奏。§7.476 的 USB CRC
error 只在「80 幀一次過唔停」的洪水出現，唔影響實際 OTA。

---

<a id="7-480"></a>

### 7.480 2026-11-30（Slave A 配置真機開機驗證；Master 已還原）

**目的**：`slave-a.json` / `slave-b.json` 從未上過真機；用同一塊板開 slave 配置，
先驗證角色檔本身（唔需要第二塊板）。

**結果（同一塊板、bridge 映像 `f13cc82`）**

| 項 | 結果 |
|---|---|
| cID | **0x0011**（`status sys cid=17`） |
| bus | `uart0`（push-slot）＋`usb0`（pull） |
| 路由 | `usb0→[decode0]`、`uart0→[decode0]`；**0 條轉寄**（slave 唔做 bridge） |
| UART | `port=0 TX=1 RX=2 baud=921600`、`ring 16384/16384` |
| 半雙工 echo | `uart0 echo=0`（slave 唔轉寄，冇嘢要抑制） |
| 單播 0x0011 | 有回覆 ✓ |
| 單播 0x0012 | **冇回覆** ✓（ADDR 過濾正確） |
| `0x1016 SET_MASTER` | 送到、NVS 記住；測完已改回 `0xFFFF`（廣播） |

**之後**：已上回 `master.json` 並 reboot → cid `0x0001`、uart0 echo=1＋usb0、
`rst=3`。即係三份角色配置都已經在同一塊板上開過機，唔使等到三塊板齊才發現
配置打錯。

---

<a id="7-481"></a>

### 7.481 2026-11-30（負向對照：loopback ＋ echo=0 → broadcast 指令執行兩次、FILE session 壞；已 fs_format 回復）

**目的**：想用 loopback 驗「UART→usb0 轉寄」分支，故意把 `echo=0`（抑制關）。

**結果（真機）**：

- 每條 **broadcast** 指令會被執行兩次（USB 直接一次 ＋ loopback 回音再一次）：
  `FILE_BEGIN` 第一次的回覆收不到、第二次回 `err_busy`；`STATUS_GET` 回覆數唔穩定。
- `usb0` link 開始 drop（回覆／轉寄塞住）；board 仲答 status，但 FILE 用唔到。
- 呢個就係「冇回音抑制 = 每條 broadcast 做兩次」的真機證據；**echoing 線一定要
  `links[].echo=1`**。

**回復**：esptool hard reset → `nc4_file.py set '{"System":{"fs_format":1}}' 1` →
reboot（重新 seed）→ 上 `hardware-uart.json`＋`master.json` → `cid=0x0001`、
`uart0 echo=1`、loopback off、`rst=3`。`/pixel` 資產被 fs_format 清走（pixel 階段再上）。

**未完成**：UART→usb0 轉寄分支未乾淨驗到（負向實驗污染咗）；留待真 Slave 回覆。

---

<a id="7-482"></a>

### 7.482 2026-11-30（一鍵切換 bridge／pixel 映像：switch_image.py；Master 已回 bridge）

**為什麼**：兩個測試用兩個映像（16lane 的 I80 lane 同 UART0 撞 GPIO1/2，唔可以同時）。
手動切換要 8+ 個 FILE 上傳＋揀 OTA 映像，容易漏；做成一支命令。

**工具**：`modules/lab/fps_sync_lab/switch_image.py`

```bash
# 上 16lane config ＋ /pixel 資產 ＋ 16lane 映像 → 驗 0x1005 任務、0xF081
python3 modules/lab/fps_sync_lab/switch_image.py --port P --to pixel
# 上 hardware-uart ＋ 角色 system ＋ plain tasks ＋ plain 映像 → 驗 cid
python3 modules/lab/fps_sync_lab/switch_image.py --port P --to bridge --role master
```

**實測（同一塊 Master）**

| 方向 | 時間 | 驗證 |
|---|---|---|
| → pixel | 39 s | 四條 pixel 任務（0x1005）、`0xF081 n=140/frames=140/avg=19976 µs` |
| → bridge（master） | 28 s | cid **0x0001**、`uart0 echo=1`、`usb0`、app `5a5ed8a1` |

（`fs_format` 清走的 `/pixel` 資產已由 pixel 切換自動重新上傳。）

**現況**：Master `f13cc82`／`app=5a5ed8a1`／cid 0x0001、uart0 echo=1＋usb0、`rst=3`。

---

<a id="7-483"></a>

### 7.483 2026-11-30（第三塊板：MAC …33:cc、原本跑非 NC4 sketch → 全清重燒 → 設成 Slave A 0x0011）

**發現**（用家接上的「另一塊」）：

- 呢塊唔係 Master：MAC **24:ec:4a:2c:33:cc**（Master 係 …59:60）。
- 佢跑緊一個**非 NC4** 的 one-wire 測試 firmware，每秒印
  `STATUS BOARD='A' ring=LED1 myCmd=0 otherCmd=0 lastAddr='-' rxInvert=0 rxBytes=0`；
  NC4 完全唔通（`status sys` 冇回覆），所以冇得 OTA。原始碼在兩個 repo、
  Arduino／Git／Desktop／Downloads 都搵唔到（用家同意清走）。

**處理**（用家確認可清）：

```bash
python3 make.py flash ESP32-S3-SuperMini --port /dev/cu.usbmodem11401 \
    --full --erase --no-build
# → erase-flash + write bootloader/partition/app（710,128 B @0x20000，verify OK）

# 上 Slave A 配置
nc4_file put hardware-uart.json /config/hardware.json
nc4_file put slave-a.json        /config/system.json
nc4_file put tasks.json          /config/tasks.json   # plain（空租戶）
```

**驗證**

| 項 | 結果 |
|---|---|
| cID | **0x0011**（`cid=17`） |
| fw／app | fw **`277df9c`**（HEAD）、app `2b912987` |
| bus | `uart0`（push-slot）＋`usb0`（pull） |
| 路由 | `usb0→[decode0]`、`uart0→[decode0]`；0 條轉寄 |
| UART | `port=0 TX=1 RX=2 baud=921600`、ring 16384 |
| echo | `uart0 echo=0`（slave 唔轉寄） |
| rst | 3（正常軟重啟） |

**產物**：為令 `flash3` 的 fw 比對一致，兩個 artifact 已 rebuild 到 `277df9c`：
plain **710,128 B**（sha `d1be1ff4…`）、16lane **805,648 B**（sha `92cb0dbe…`）。

**現況**：只接住 Slave A（`/dev/cu.usbmodem11401`）；Master（…59:60）同第三塊
（Slave B）未接。接好＋IO1/IO2 一線共地之後就可以 `flash3.py --go`。

---

<a id="7-484"></a>

### 7.484 2026-11-30（Slave A 經 USB OTA：fw／cid／角色配置跨 OTA 保持）

**做咗**：`owlab.py ota --port … --addr 0x0011 --image artifacts/ESP32-S3-SuperMini.bin`
（Slave A 直插 USB）。

| 項 | 結果 |
|---|---|
| WRITE | 13.8 s／**50.3 KB/s**（710,128 B） |
| END | SHA 驗證通過 |
| 重啟後 | fw **`277df9c`**、app `2b912987`、cid **0x0011**、`rst=3` |
| bus／links | `uart0`＋`usb0`、`uart0 echo=0` |
| FAT `/config/system.json` | **cID `0011`、links usb0/uart0 保持** |

**意義**：slave 板可以 OTA 更新而唔會失去角色／路由（用家要求「未來透過 OTA
更新另外兩塊」）；真正經 bridge 的 Slave OTA 仍然要 Master 接住。

**現況**：只接 Slave A（`/dev/cu.usbmodem11401`）；Master（…59:60）同第三塊未接。

---

<a id="7-485"></a>

### 7.485 2026-11-30（flash_raw.py：非 NC4 板全清重燒＋派角色；Slave A 實測 59 s）

**為什麼**：第三塊板可能跑住非 NC4 firmware（實例：`STATUS BOARD='A' ring=LED1…`），
NC4 唔通就冇得 OTA；要一支可重複的「erase → flash → 上角色」工具（之前手動做咗一次）。

**工具**：`modules/lab/onewire_ota_lab/flash_raw.py`

```bash
python3 modules/lab/onewire_ota_lab/flash_raw.py --port P --role slave-b
# --no-erase：保留 /data（只重燒 bootloader／分割表／app）
```

做齊：`make.py flash … --full --erase --no-build` → 等 plain 預置起身 →
上 `hardware-uart.json`＋角色 `system.json`＋plain `tasks.json` → reboot →
按角色 cID 驗證。

**實測（Slave A，同機重跑）**：全清重燒 710,128 B → 重啟（cid 0x33CC plain）→
上 slave-a 配置 → **cid 0x0011、fw `f02e4b4`、app `cb868c9e`、rst=3**；全程 **59 s**。

**產物**：兩個 artifact 已 rebuild 到 `f02e4b4`（大小不變：710,128／805,648 B）。

---

<a id="7-486"></a>

### 7.486 2026-11-30（合併模式：單線 UART IO1/IO2 ＋ 板載 RGB GPIO48 同時；Windows DTR/RTS reset 陷阱；Master＋Slave B PASS，總線仍未有字）

**背景（用家指定）**：三塊一樣的 SuperMini，接線 **tx=IO1／rx=IO2／RGB LED=IO48**，
單線半雙工；要驗「一個 Master 控制兩個 Slave」的轉寄通訊／轉寄 OTA，三塊一齊跑
燈效驗同步。原本 lab 的兩個映像互斥：plain 有 UART 冇 pixel、16lane 有 pixel 但
I80 D0/D1 = GPIO1/2 同 UART0 撞腳（status §7.482）。今次用 runtime 配置解決。

**A. 做法：同一支 16lane 映像 ＋ runtime 把 I80 收窄到 GPIO48（零 firmware 改動）**

| 層 | 內容 |
|---|---|
| `hardware-uart-i80-48.json` | UART0 TX=IO1／RX=IO2 921600 16 KB ring；`I80.list[0].data=[48]`（1 支有效 → 8-bit bus、wr/dc/cs=-1，直驅只 route 真腳） |
| `driver-led48.json` | `/config/driver.json`：`LED_WS2812` 1 條線 × 1 px（板載單顆 RGB） |
| 角色 `system.json` | master.json（cID 0001、uart0 echo=1）／slave-a.json（0x0011）／slave-b.json（0x0012） |
| `tasks.json` | 16lane project 的四層四任務 |
| 映像 | `ESP32-S3-SuperMini__ESP32-S3-SuperMini-16lane.bin`（HEAD 重建，805,808 B，sha256 `087338da…`，`idf=v6.1.1 (WSL)`、`PROJECT_VER=ae32f902`） |

- render 優先讀 runtime `/data/config/driver.json`；開機 log 實見
  `drv_i80: I80 直驅就緒：1 lane、8-bit、pclk 2500000 Hz、一筆 272 B、3 槽`、
  `px_out: 輸出層就緒：1 道 lane；lane0 = i80`。
- 工具：`modules/lab/onewire_ota_lab/owlab.py` 新增 `pixel`（上配置＋資產＋OTA＋驗收）、
  `verify`、`loopback`（combined 模式的 RX／回音自測）、`modesync`（廣播 MODE_SET＋逐板
  MODE_GET 相位）；`tools/nc4_file.py` 加 `--addr`（經橋存取 Slave 的 FILE 要單播）。

**B. 真機結果（兩塊 SuperMini，同一 hub）**

| 板 | port | cID | fw／app | UART | pixel 任務 | 0xF079 |
|---|---|---|---|---|---|---|
| Master（MAC …59:60） | COM15 | 0x0001 | ae32f902／7b410129 | uart0 **echo=1**＋usb0 | 四條 lv4／st1／loop1 | px=1、i80 1lane/8bit/px1、render_frames 遞增、fail=0 |
| Slave B（MAC …2C:30） | COM17 | 0x0012 | ae32f902／7b410129 | uart0 echo=0＋usb0 | 四條 lv4／st1／loop1 | 同上 |

- 60 s 基線（Master、UART 已開但線上空閒）：`n=2500 frames=2500 expected=2500、
  missing=+0、avg=20000 µs、sd=16、overrun/starved/late/bad=0、ring drops=0、
  MODE elapsed=50322 ms`。→ UART 同 pixel 同時存在唔影響 50 fps。
- loopback 自測（Master、pixel 同時跑）：自己位址 STATUS_GET **只回 1 次**、
  `uart0 bus max_dlen/max_ok=5`、`echo_drop=2`、pixel `n=79／fail=0`；還原
  loopback=0 後 `uart0 frames=0、echo_drop=0`。（status §7.478 的結論在合併映像重現。）
- `modesync`（Master 自己）：廣播 `MODE_SET id=2 delay=500` → log `換場（預建 swap）：
  rainbow、156 µs` → `MODE_GET id=2 elapsed` 遞增、`running=1`。

**C. 新發現／已修：Windows 開 COM port 會 reset 板子（嚴重，會誤導所有量測）**

- pyserial 在 Windows 開 port 預設拉高 DTR／RTS，ESP32-S3 USB-Serial-JTAG 當成 reset
  序列 → 每開一次 port 板子重啟（`rst=11`、`up_s` 歸零）。
- 連帶效應：boot-loop guard（連續 3 次 20 s 內死 → 安全模式跳過 pixel／render／ncm）
  被假崩潰餵大，實測 **28 次假早崩**；症狀＝四條 pixel 任務 `level=4` 但 `started=0`、
  `0xF081 target_us=0`、`0xF079 px=0`。修好連線方式＋reboot 一次即正常。
- 修法：`tools/nc4_demux.py` 新增 `open_serial()`（`dtr=False; rts=False` 再 `open()`）；
  `nc4.py`／`nc4_file.py`／`ota.py`／`owlab.py`／`fps_sync.py` 全部改用。
- 教訓：Windows 上任何「每次量都好似 reboot 過」的假象先查 DTR／RTS，唔好當成
  firmware crash。macOS 冇這個問題（所以之前一直冇發現）。

**D. 總線現況（未通，等硬件）**

- Master `uart0` link TX 正常（scan／status 期間 frames 14、bytes 237），但 **RX 完全
  冇字**：`uart0 bus copied=0、hdr/crc=0、echo_drop=0`。即係連 Master 自己的 TX 都
  冇回音 → IO2 未接在同一條 net，或線未接實。
- 對應 Slave（當時插住 USB）`uart0 bus copied=0`：Master 的 TX 亦冇到 Slave RX。
- 第三塊板未見 USB（只見到 COM15／COM17）；用家回覆「已三塊並埋一條線＋共地，
  會再查接鬆」，之後再 scan 仍 0x0011／0x0012 冇回覆。
- 下一輪（接線／供電搞好之後）：`scan 3/3` → `echo` → 經橋 OTA 去 0x0011／0x0012
  （記 KB/s）→ `modesync --addrs 0001,0011,0012` 比三塊相位 → 小時級 fps 長跑。

**E. 未做／已知限制**

- 三塊板齊線之後的「經橋 OTA」同「3 板同步」未做（硬件未通）。
- 廣播 FILE／OTA 會被 Master 轉寄、再由匯流排上所有板一齊執行（實測 double-execute）；
  所以對 Master 的 FILE／OTA 要用 `--addr 0x0001` 單播。經橋對 Slave 用 `--addr 0x00xx`。
- `brightness≠255` 未支援（維持 §7.474 的明示 log）。

**F. 閘門**

- `bash tools/hosttest/run_all.sh`：**全部通過**（30 支 C 測試＋schema／preset／lab gates）。
  過程中順手修兩個 Windows／WSL 環境的假失敗（唔關功能）：
  ① `tools/hosttest/hostshim/mod_host.c` 喺 glibc `-std=c11` 冇宣告 `clock_gettime`
  → 加 `_POSIX_C_SOURCE`（nce_test／status_test）；② pxEngine golden.txt 被
  Windows checkout 轉成 CRLF，逐行「睇落一樣但 diff 全紅」→ run.sh 先 `tr -d '\r'`
  再比（只在 Linux／Windows 有需要，macOS 行為不變）。
- `ports/presets/STATUS.md` 由 HEAD 起已經過期（文件 bytes 數同實際 JSON 差咗），
  已跑 `python3 tools/preset_check.py --write-status` 重生成。

**G. round 2 工具補充（2026-11-30）**

- `owlab.py echo` 改成分 TX／RX 差分：印 `link.uart0 frames/bytes`（TX 有冇出）同
  `uart0 bus copied/max_ok`（RX 有冇字）＋一句結論。真機（master-only）：TX +2 幀／
  +36 B、RX +0 B、echo_drop +0 → 明確判定「IO2 未並埋同一條 net」，唔使再靠估。
- 新增 `owlab.py full`：一條命令跑完 Master 合併模式驗收 → scan → 回音／接線 →
  經橋 OTA 去每塊 Slave → 廣播 MODE_SET＋逐板相位，最後印 n/m 步 PASS。
  master-only 試跑：`Master PASS、scan 1/3 FAIL、回音 FAIL（RX 0 字）、廣播 FAIL`。

**H. round 2 遠端接線診斷（測試映像 GPIO 指令；真機量到嘅硬件事實）**

- 建 `--tests` 16lane 映像（924,304 B，含 test_action 0xF025–0xF027）→ OTA 上 Master
  （單播 0x0001，50.8 KB/s）→ `owlab.py wirediag` 用 GPIO pull-up／pull-down 掃描：
  把腳改 input＋pull-down，讀到 1 = 接住「被外部驅動 high」的線；pull-up 仍讀 0 = 被拉低。
- **真機結果（Master、其它兩塊 3V3 供電、單線並聯）**：
  - `IO1`（TX、header pin 6）：pull-down=0、pull-up=**1** → **完全浮空，冇接任何嘢**。
  - `IO2`（RX、header pin 7）：pull-down=0、pull-up=**0** → **被外部拉低**（似未通電板
    的 ESD clamp，或者線 short 落 GND）。
  - 其餘掃描腳（含板頭 label `TX`/`RX` = GPIO43/44、IO4–IO8、15–18、21、38–42、47）
    全部浮空：pull-down=0／pull-up=1。
  - TX→RX 直連測試（把 TX 拉高／拉低再讀 RX）：兩邊都 0（IO1 浮空，預期）。
- **判讀**：單線半雙工要求每塊板 IO1＋IO2 並埋同一條線；而家 Master 只見到 IO2 有接，
  IO1 冇接 → **線未插實／插錯位（或 IO1 支腳冇接觸）**，同時 IO2 嗰邊係低電平（另外
  兩塊板可能其實未通電）。所以掃唔到 Slave 唔係 firmware：TX 邏輯有出（link 計數加）
  但 pad 冇負載。
- 工具：`owlab.py wirediag`（掃描＋pull 判讀＋TX→RX 直連測試；會自動 reboot 還原 UART）。

---

<a id="7-487"></a>

### 7.487 2026-11-30（單線硬件事實量清：IO2 有 onboard 負載唔可以做大 RX；兩塊板之間冇 GPIO 接埋；需要外部二極管 OR）

**背景**：用家提示「單線模式要透過某種外部連接方法才能完成，你要檢查清楚能不能執行」，
並重新接好 Master＋1 塊 Slave（兩塊都插 USB）。今次用 **兩塊板都上 tests 映像**，
遠端量 GPIO／映射接線。

**A. 工具（新）**

| 工具 | 作用 |
|---|---|
| `owlab.py wirediag` | 單板：pull-up／pull-down 掃描（搵被外部驅動／拉低的腳）＋ TX→RX 直連（jumper）測試；自動 reboot 還原 |
| `wiremap.py`（新 lab 工具） | 兩塊板：逐支腳驅動，另一塊全腳讀；**遠端映射實際邊支腳接埋**（唔用肉眼／萬用錶） |

**B. 真機量測（Master＋Slave B、兩塊都 tests 映像 `fw=22f45678`）**

| 量測 | 結果 | 判讀 |
|---|---|---|
| Master／Slave **IO1** pull-down / pull-up | 0 / 1 | 乾淨、浮空正常（TX 用 OK） |
| Master／Slave **IO2** pull-down / pull-up | 0 / **0** | 板上有 onboard LED／負載接到 GND → 內部 pull-up 拉唔高 → **唔可以做大 RX（idle 上唔到 high）** |
| IO4–IO8、IO15–IO18、IO21、IO38–IO47 | 0 / 1 | 乾淨 |
| `wiremap` Master→Slave＋Slave→Master | **0 對腳跟住變** | 兩塊板之間冇一條 GPIO 真係接埋（線未接／插錯位／接咗電源腳） |

- 之前 `echo` 見到「Master RX 0 字、TX 有出」就係因為：① 線唔係接喺 GPIO；② 就算接
  喺 IO2，IO2 自己都上唔到 idle high。
- 用家另外提及 Slave 的電源是由 Master 的 5V／GND 引過去（呢個只係供電，唔係 data）。

**C. 結論：單線半雙工一定要外部電路（三個選擇，詳見 lab README §5.8）**

| 方案 | 零件 | Firmware |
|---|---|---|
| **A. 二極管 OR＋pull-up（建議）** | 每塊板 1N4148／BAT85；bus 1k–2.2kΩ 上拉 3V3 | **唔使改**（現有 UART＋echo 抑制即 work） |
| B. Open-drain TX＋pull-up | bus 一粒 pull-up | 要加 `open_drain`（未做） |
| C. RS485 收發器 | 每塊板 module | 已有 `UART.en` DE 支援 |

- **引腳**：TX 留 **IO1**、RX 改 **IO4**（避開 IO2 負載）；已備
  `config/hardware-uart-i80-48-rx4.json`，`owlab.py pixel --hw …` 可直接上。
- **速度**：單線二極管＋pull-up 先試 460800／230400，穩再上 921600。
- 下一步（等用家接好外部電路）：`owlab.py pixel --hw …rx4` 上兩塊板 → `echo` 應該見
  echo_drop 上升 → `full` 跑 scan／經橋 OTA／同步。

---

<a id="7-488"></a>

### 7.488 2026-11-30（真·單線 half-duplex 落地：open-drain TX ＋ TX=RX 同一支腳；self-echo 19200 PASS；boot guard 誤觸修正）

**背景**：§7.487 量清咗「純 TX/RX 並聯會 contention、IO2 有 onboard 負載唔可以做大 RX」。
用家講明「單線模式要透過某種外部連接方法才能完成」——所以直接把「外部方法」收進
firmware：**open-drain TX（只拉低，idle 靠 pull-up）＋ TX=RX 同一支腳**，每塊板只需要
一支腳一條線；外部只需要一粒 pull-up（冇都得，低 baud）。

**A. Firmware（production 路徑，runtime 可設，唔使重 build 改腳）**

| 位置 | 改動 |
|---|---|
| `hardware.json` UART.list[] | 新 key **`open_drain`**（bool）；**`GPIO.tx == GPIO.rx` 合法**（同一支腳＝一條線） |
| `nc_cfg_types.h` / `nc_cfg_load.c` | `nc_uart_cfg_t.open_drain`；parser `get_bool("open_drain")`；tx!=rx＋open_drain 會大聲 warn |
| `drv_uart` | `open_drain` → `gpio_od_enable(TX)`；`tx==rx` 時同時 `gpio_set_pull_mode(PULLUP_ONLY)`（internal ~45 kΩ 做基本 idle） |
| `main.c` | UART 安裝時 log「單線半雙工（open-drain，TX=n RX=n，同一支腳）」 |

- IDF 本身對 tx==rx 有專門處理（GPIO matrix 同時 route TX 出／RX 入），所以同一支腳
  是官方支援的行為，唔係 hack。
- 角色 `links[].uart0.echo=1`（master）照舊：TX/RX 同一支腳，board 一定聽到自己。

**B. 真機驗證（Master、**完全冇外接線**——只靠 TX=RX 同一支腳的 self-echo）**

| baud | 結果 |
|---|---|
| **19200** | ✅ `RX copied +36 B、max_ok +5、crc_err 0、echo_drop +2` → 單線路由／open-drain／回音抑制全部 work |
| 115200 | 只收到 19 B、`max_ok +0` → internal 45 kΩ pull-up rise time 唔夠；**加 1–2.2 kΩ 外接 pull-up 就可以上高 baud** |

**C. 順手修一個會誤判的 bug：boot guard 每 boot 都 ++**

- 舊邏輯：`s_boot_guard++` 每次開機都加，開機 20 s 內 reboot 就當「早崩」；lab 連續
  reboot 三次（OTA／改 config／量測）就誤入**安全模式**跳過 pixel（今次真機踩到：
  `安全模式（連續 3 次早崩）…`、四條 pixel 任務 `started=0`）。
- 修法：只有 `esp_reset_reason()` 係 **panic／INT_WDT／TASK_WDT／WDT／BROWNOUT** 才
  當早死 ++；軟件 reset／上電唔計。log 加埋 `reset_reason=`。

**D. 產物／配置**

- `config/hardware-uart-i80-48-1wire.json`：TX=RX=IO1、`open_drain:1`、baud **19200**
  （冇外接電阻的安全值）；加 1–2.2 kΩ pull-up 之後改 921600。
- release 16lane 映像（含以上改動）**806,672 B**、`fw=de612df4-dirty`（build 時工作樹未
  commit）、`idf=v6.1.1 (WSL)`；已 OTA 上 Master 驗證 self-echo。
- 下一步：用家把三塊板的 **IO1 並埋同一條線**（可選：一粒 1 kΩ 去 3V3）→ `owlab scan`
  → 經橋 OTA → `modesync` 三機同步。

**E. 真機後續（OTA／轉寄的坑）**

- Master 上 1wire 配置（19200）之後，**經 USB 直推 Master** 的 OTA 喺 40 KB 就 WRITE 失敗：
  cause = Master 把 USB 入嘅幀全部轉寄去 UART（forward 在 ADDR 過濾之前），19200 排空
  4 KB 要 ~2 s，塞爆 16 KB TX ring → decode 卡住 → OTA 冇 ACK。**經橋 OTA 一定要
  921600（或更高）**，低 baud 只做控制指令。
- 暫時做法：OTA 前把 UART 臨時改 921600（同一份 1wire 配置，無外接 pull-up 都夠排空），
  OTA 完再改返 19200 測 bus。Master 已 OTA 到 **`fw=de612df4-dirty`、`app=e5059d54`**
  （含 boot guard 修正）；Slave B 同樣到 `e5059d54`、cwd 0x0012、1wire 19200。
- 而家兩塊板都係「單腳 IO1、open-drain、internal pull-up」待接線狀態；`scan` 仍然
  0x0012 冇回覆 → 只差用家把兩塊板（日後三塊）的 **IO1 並埋同一條線**。

---

<a id="7-489"></a>

### 7.489 2026-11-30（兩塊板都上 inversion 支援；用家 AO3400 MOSFET 單線：bus 被夾低，兩種 polarity 都收唔到 → 硬件要查）

**背景**：用家講清硬件係 **AO3400 N-MOSFET 單線**：`S=GND、D=RX=bus（所有板並埋）、
G=TX、bus 有 1kΩ 上拉去 3V3`（MOSFET 會反相 TX）。所以 firmware 加 UART 反相支援。

**A. Firmware 新增（runtime 可設）**

| 位置 | 改動 |
|---|---|
| `hardware.json` UART.list[] | 新 key `invert_tx`、`invert_rx`（bool） |
| `nc_cfg_types.h` / `nc_cfg_load.c` | `nc_uart_cfg_t.invert_tx/invert_rx`＋parser |
| `drv_uart` | `uart_set_line_inverse(port, TXD_INV／RXD_INV)`；log「UART 反相：TX=on RX=off」 |
| `main.c` | plumb＋log |

- 配置：`config/hardware-uart-i80-48-mosfet.json`（TX=IO1、RX=IO2、921600、**invert_tx=1**）、
  `…-mosfet-rx4.json`（RX 改 IO4 備用）。
- 兩塊板已 OTA 到含反相支援的映像：**fw `b6cb1c25-dirty`、app `dcbdbe17`**（release）／
  `2be2dd13`（tests，Master 用嚟做 GPIO 診斷）；真機 log 確認
  `UART 反相：TX=on RX=off（MOSFET 單線驅動）：ESP_OK`、`baud=921600`。

**B. 真機量測：bus 節點永遠係 0**

- Master（tests 映像）GPIO 診斷：
  - IO2（=D/bus）本身 input＋pull-down / pull-up 都讀 **0**；
  - 接管 IO1（G）做 output：拉 LOW → IO2=0、拉 HIGH → IO2=0（**冇跟隨反相**）；
  - 即係 **bus 節點被夾低**：1k 上拉冇辦法令佢變高。
- 試盡兩組 polarities（自己 echo，唔需要對面板）：
  - `invert_tx=1 / invert_rx=0`：RX copied **0 B**
  - `invert_tx=0 / invert_rx=1`：RX copied **0 B**
  → 唔係 polarity 問題：bus 從來冇 high 電平，任何解碼都收唔到。

**C. 判斷＋兩個可行方向（等用家）**

1. **查 AO3400 腳位**（SOT-23：**1=G、2=S、3=D**；好多人以為 1=S/2=G）：如果 S/D 反轉，
   體二極管（S→D）會把 bus 夾喺 ~0.7 V → 永遠 idle low、UART 一定收唔到。同時確認
   1 kΩ 真係由 bus 節點去 3V3（唔係去其它腳）、G 真係 IO1、D 真係 IO2。
2. **唔用 MOSFET，直接行 firmware open-drain 單線模式**（§7.488 已真機 self-echo PASS）：
   每塊板 **IO1 直接並埋同一條線**（拆走 FET 同 IO2 接線）；冇電阻用 19200，加 1 kΩ
   上拉去 3V3 可上 921600。呢個係最快可以即刻跑三機測試的路。

**D. 現況**：Master 用 tests 映像（為 GPIO 診斷）＋ mosfet/rxinv 設定；Slave B 用 release
反相映像＋ mosfet 設定。等用家檢查硬件／選擇方向之後，即可上回對應 config 再
`scan → 經橋 OTA → modesync`。

---

<a id="7-490"></a>

### 7.490 2026-11-30（兩板同步機制／轉寄 loopback 再驗；wiremap 擴腳仍然 0 對接；單線接線指引圖）

**目標未完成的部分**：三塊板的「Master 經單線控制兩塊 Slave」仲差物理接線。今輪做咗
可以在冇單線的情況下驗到的所有部分：

**A. 兩塊板各自 USB 的同步機制（同一 `MODE_SET` delay，fps_sync）**

`fps_sync.py --dev COM15@0001 --dev COM17@0012 --mode 2 --delay 1000 --seconds 30`

| 板 | n／frames | avg／sd | overrun／bad | ring drops |
|---|---|---|---|---|
| Master 0x0001 | 1251／1251 | 19999 µs／200 | 0／0 | 0 |
| Slave B 0x0012 | 1252／1252 | 19999 µs／199 | 0／0 | 0 |

- 兩塊都忠實 50 fps；`MODE_GET elapsed` 板間差 306→337 ms（因為工具逐個 port 送 MODE_SET，
  唔係同一刻廣播——**真正同步起播要經單線廣播一次**，正是未驗的部分）。
- 意義：`MODE_SET start_delay`＋四條 pixel 任務＋0xF081 的同步機制本身已 work，只差
  匯流排。

**B. 轉寄路徑 loopback 再驗（現行 firmware，含 open-drain／反相支援）**

`owlab.py loopback`：自己位址 STATUS_GET 只回 **1** 次、uart0 bus `max_ok=5`、
`echo_drop=2`、pixel `n=77／fail=0`；還原 loopback=0 之後 uart0 frames=0。→
`usb0→uart0→（RX）→parser→uart0→usb0` 轉寄＋回音抑制在現行 firmware 全部正常。

**C. wiremap 擴腳再掃**：加入 GPIO3、9、10、11、12、13、14（原本只掃 1,2,4–8,15–18,21,
38–44,47）。Master↔Slave 仍然 **0 對腳有連接**。→ 兩塊板之間真係冇資料線接埋
（唔係插喺 GPIO9–14 之類）。已排除「插錯落其他 GPIO」的可能。

**D. 現況**

- 兩塊板都已切到**真·單線 open-drain 模式**（TX=RX=IO1、19200、internal pull-up）：
  Master self-echo PASS（RX+36 B、max_ok+5、echo_drop+2）；Slave 同一 config。
- 新 lab 工具 `make_wiring_guide.py` → `artifacts/wiring-guide.png`：畫清楚兩塊板
  pin 1–10、標紅 pin 6（IO1）、單線點接、IO2 唔好用、加 1k 上拉可 921600、AO3400
  正確腳位備註。用家照圖接一條 IO1↔IO1 線就可以即刻 `scan`。

---

<a id="7-491"></a>

### 7.491 2026-11-30（差分測試再證兩板之間冇線；Master 曾 rst=6（低 baud 轉寄塞死風險）；release 映像備好；partial acceptance 3/5）

**A. 差分測試（master TX 有出 vs slave RX 有冇字）**

| 動作 | master uart0 bus | slave uart0 bus |
|---|---|---|
| 送一幀去 0x0012（master 轉寄 uart0） | `link.frames +2`、`bus.copied +36`、`echo_drop +2` | `copied +0`、`frames +0` |

→ master 自己的 open-drain 單腳路（TX→自家 RX）完全正常；但 slave RX **0 字** →
兩塊板之間仍然冇資料線接埋。同 `wiremap` 結論一致。

**B. Master 曾 task WDT（`rst=6`）**：round 開始時見到 `rst=6、up=19s`，之後 reboot 後
7 個任務全部正常。最可能係**19200 baud 下轉寄大幀**（FILE／OTA 4 KB 約 2.1 s）塞爆 TX
ring → decode 卡住 >5 s → task WDT。**低 baud 只用控制指令**；經橋 OTA／檔案一定要
921600（或更高）。如再遇到，reboot 一次即復原。

**C. Slave 自己嘅 echo 測試**：slave role `usb0→[decode0]` 冇轉寄（設計如此），所以
「送死位址看 echo」只適用 master；已還原 slave-b.json（cU 0x0012）＋reboot，slave 正常
（up 遞增、rst=3）。

**D. Release 映像已備好**：`artifacts/ESP32-S3-SuperMini__ESP32-S3-SuperMini-16lane.bin`
**807,344 B**、sha256 `684be40f…`（含 open-drain／invert／boot guard 修正）；兩塊板
目前仍係 tests 映像（app 2be2dd13），接好線之後會 OTA 換 release 做最終驗收。

**E. Partial acceptance（`owlab full --skip-ota`，兩塊板冇線）**：3/5 PASS

- ✓ Master 合併模式（四任務／0xF081 n=7740 avg 19997／I80 1lane8bit px1 fail=0）
- ✗ scan（1/3；0x0012 冇回覆）
- ✓ 回音／接線（echo_drop +2、RX +36 B）
- ✓ 經橋 OTA（--skip-ota）
- ✗ 廣播 MODE_SET＋逐板相位（冇 Slave 在線）

日誌：`artifacts/acceptance-partial.log`。**最後一步仍然係用家落一條 IO1↔IO1 線**
（接線指引圖 `artifacts/wiring-guide.png`）。

---

<a id="7-492"></a>

### 7.492 2026-11-30（低 baud 轉寄唔再 WDT：bounded TX；19200 flood PASS、921600 0 drop；兩塊板換 release）

**背景**：§7.491 見過 Master `rst=6`（task WDT）——19200 低 baud 下 `uart_write_bytes()`
會 block 到整幀入 ring，4 KB 約 2 s，連續轉寄（FILE／OTA）就會卡死 decode > 5 s。

**A. Firmware：`drv_uart` bounded TX（明示失敗，唔靜默卡住）**

```c
// free < len：最多等 200 ms（每 2 ms 讓 CPU），仍然唔夠位 → return -1
// 呼叫端（link／forward）已有 drops counter；唔會無限 block decode。
```

- 只用 `uart_get_tx_buffer_free_size()`＋`xTaskGetTickCount()`（冇新增 component 依賴）。
- 高 baud 正常情況 free 足夠 → 完全唔會改行為。

**B. 真機 flood（`modules/lab/onewire_ota_lab/flood.py`，release `fw=94c70e9e-dirty/app=12c36994`）**

| baud | 送 20 × 4,109 B（去死位址，Master 一定轉寄） | 結果 |
|---|---|---|
| **19200**（1wire open-drain、internal pull-up） | 4.61 s、link frames +7、**drops +15**、echo_drop +3、bus max_ok=4096 | **PASS：冇 WDT、冇 reboot**（up_s 15→21、rst 仍 3）；大幀明示 drop |
| **921600** | 1.56 s、link bytes +82,216、**drops +0** | **PASS：全部照送，冇回歸**（經橋 OTA 路徑正常） |

**C. 兩塊板已換 release 映像**：`fw=94c70e9e-dirty`、`app=12c36994`、1wire 19200、
四條 pixel 任務 running、`0xF079 px=1 i80 1lane/8bit fail=0`——**verify PASS（兩塊）**。
Master 0xF081 n=502 avg 19996；SlaveB n=4338 avg 19999。

**D. 仍然卡住的一步**：兩塊板之間仍然冇資料線（wiremap 掃到 33–37 都係 0 對接；差分
測試 Slave RX +0）。等用家實體接一條 **IO1（pin 6）↔ IO1（pin 6）**（唔使 FET／電阻，
19200 內建 pull-up 已驗證）。接好即可以跑 `scan → 經橋 OTA（記住要 921600）→ 3 機同步`。

---

<a id="7-493"></a>

### 7.493 2026-11-30（改用 ESP-NOW：lab 測試台＋真機結果；單線 half-duplex 暫時擱置）

**背景**：用家指示跳過單線硬件驗證，改用 ESP-NOW 做 master→slave 測試（唔好再拖）。

**A. 新 lab project：`ports/project/S3/ESP32-S3-SuperMini-16lane-espnow`**
- 同 16lane 一樣（I80 GPIO48 一粒燈＋pixel 四任務），但 `sdkconfig.defaults` 加
  `CONFIG_NETCORE_WIFI=y`；建置用 `make.py build ESP32-S3-SuperMini
  --project ESP32-S3-SuperMini-16lane-espnow --tests`。
- 為了有 `0xF02A`（ESP-NOW stats），另外喺 build dir 直接
  `cmake -DNC_TEST_IDS=0,2 . && ninja`（make.py 目前冇 `--tests-ids`）。
- 映像 1,458,208 B（app `5c182803`、fw `21d681f7`），分區剩 7%。

**B. Lab 配置（`modules/lab/onewire_ota_lab/config/`）**
- `hardware-i80-48-no-uart.json`：I80 48、UART 唔開（ESP-NOW 測試唔要 UART）。
- `espnow-master.json`：cID 0001；links `usb0`＋佔位 `ESPNOW`（kind=uart,index=1,
  enable=1——router 只認 config 有 enable 的同名 link，transport 由 lab test_action
  `nc4_link_register("ESPNOW")` 提供）；routes `usb0→[decode0,ESPNOW]`、
  `ESPNOW→[decode0,usb0]`。
- `espnow-slave-a/b.json`：cID 0x0011/0x0012；routes `usb0→[decode0]`、
  `ESPNOW→[decode0]`（回覆由 handler 經收到幀的 link 廣播返）。

**C. 新工具 `modules/lab/espnow_lab/espnow_lab.py`**
- `setup`（上配置＋可選 OTA＋reboot＋驗 cID／四任務／0xF081／0xF079／ESP-NOW link）、
  `stats`（0xF02A）、`probe`、`sync`（逐 cID 單播 MODE_SET＋各自 USB 讀 MODE_GET 比相位）。

**D. 真機結果（COM15 master 0x0001、COM17 slave B 0x0012，兩塊都 1.4 MB espnow 映像）**

| 項目 | 結果 |
|---|---|
| ESP-NOW init | 兩塊都 `init=1 ch=1`（0xF02A） |
| 單播轉寄（PC USB→master→ESP-NOW→slave） | **成功**：unicast MODE_SET id=2 抵達 slave，`MODE_GET` elapsed=1272 ms ✓ |
| scan 經 master | 2/3（0x0001＋0x0012；0x0011 未接） |
| 同步（逐 cID 單播 MODE_SET，各自 USB 量） | 一次 trial 板間差 **3 ms**；工具正常路徑 **123 ms**（要再收窄）|
| 廣播（0xFFFF）轉寄 | **唔可靠**：master 本地執行，slave 經常收唔到（broadcast STATUS_GET 只有 master 回覆） |
| ESP-NOW 回覆路徑 | **有風暴 bug**：slave 由 RX task dispatch 一個 request，會 call `esp_now_send` 幾百次（master rx 數百、drop 數百、slave 自己 reboot）；`0xF029` 同樣發送只 +1，所以係 reply 路徑問題，唔係 radio |

**E. 暫時做法**：控制方向（USB→master→ESP-NOW）用單播；量測/回覆方向改用**各自 USB**
（避開回覆風暴）——`espnow_lab sync` 已咁做。

**F. 待辦**：① 修 ESP-NOW bridge（回覆改 unicast 去 master MAC、queue 限流、廣播轉寄
加計數／重試）；② 第三塊板（0x0011）插 USB 一次做設定；③ 收窄板間相位差（廣播同步
＋共同 start timestamp）。

**G. 提交**：project／configs／工具／docs；單線工作（§7.486–§7.492）保留未刪。

---

<a id="7-494"></a>

### 7.494 2026-11-30（核心分配修正：pixel 時序敏感任務釘 core1、effect 留 core0；50 fps 由 overrun 68 變 overrun 1）

**問題**：`tasks.json` 的 `affinity` 語意係「准唔准跑該核」（[a,b] = core0/core1），
原本 `[0,1]`＝**只准 core0**，所以 render／encode／paint 三條 50 fps 任務全部同
USB／decode／WiFi（ESP-NOW 時 wifi task prio 23）擠 core0；effect 反而 `[1,0]` 釘 core1
——同檔案自己 comment（effect core0、其餘 core1）相反。

**修正**（`ports/project/S3/ESP32-S3-SuperMini-16lane` 與 `-16lane-espnow` 兩份）：

| 任務 | 舊 affinity | 新 affinity | 跑邊個核 |
|---|---|---|---|
| render | [0,1] | **[1,0]** | core1 |
| pixel_encode_task | [0,1] | **[1,0]** | core1 |
| pixel_paint_task | [0,1] | **[1,0]** | core1 |
| pixel_effect_task | [1,0] | **[0,1]** | core0 |

→ core1 獨佔 50 fps 時序路徑（render/encode/paint＋I80 submit）；core0 留 USB／decode／
WiFi／effect。`status tasks` 已確認真機套用（aff[1,0]／[0,1]）。

**Master 真機量測（0xF081，30 秒，WiFi＋ESP-NOW 影像）**

| 指標 | 改之前（WiFi 開） | 改之後 |
|---|---:|---:|
| avg | 20,754 µs | **20,000 µs** |
| sd | — | **11 µs** |
| overrun | 68（~2.3k 幀） | **1（1,513 幀）** |
| bad／late | — | 0／0 |
| 幀數 | — | 21,870 frames 累計、50 fps 鎖定 |

**CPU 分配**：core0 = nc4/decode、net、hw_gpio、USB、WiFi driver（prio 23）、
espnow_rx（prio 5）、pixel_effect（level 4）；core1 = render/encode/paint（level 4）＋I80 DMA。

**現場變化**：COM17（Slave B，2C:2C:30）已唔在 USB；新出現 COM18 =
第三塊板（24:EC:4A:2C:33:CC）。第三塊板**冇 app 回應**：esptool 可連（flash 4MB）、
bootloader／分割表／app header 都寫入驗證 OK，但 otadata 讀回全 0xFF、板子一直停喺
ROM/stub（`Staying in bootloader`），似 GPIO0 被拉低（BOOT 按住／strap）或要斷電重啟；
等用家確認後再 flash espnow 映像＋slave-a 配置。

---

<a id="7-495"></a>

### 7.495 2026-11-30（更正：affinity 語意係 [core0, core1]；[0,1]＝只准 core1。路由器檢查）

**更正 §7.494**：上一節把 affinity 講反了。真相（用家指正，已對 code 核實）：

```c
// firmware/components/sys/config/include/nc_cfg_types.h:350
bool aff[2];        // [core0, core1]
```

- JSON `affinity: [a, b]`：`a` 對應 **core0**、`b` 對應 **core1**，1=准跑、0=唔准跑。
- 所以 **`[0,1]`＝只准 core1**、`[1,0]`＝只准 core0、`[0,0]`＝唔跑、`[1,1]`＝唔合法
  （nc_task.c:723–737：宣告核唔准就跑准嘅嗰個；兩格都准只會照固件宣告）。
- 推導：`nc_cfg_load.c`：`t.aff[k] = JSON[k] != 0`；`nc_task.c`：`a0 = cfg_aff[0]`、
  `a1 = cfg_aff[1]`、`rt->core = a0 ? 0 : 1`（如果宣告嘅核唔准）。

**修正結果**：`tasks.json` 已**改回**原意（同 project comment 一致）：

| 任務 | affinity | 實際跑 |
|---|---|---|
| render | [0,1] | core1 |
| pixel_encode_task | [0,1] | core1 |
| pixel_paint_task | [0,1] | core1 |
| pixel_effect_task | [1,0] | core0 |

`status tasks` 真機確認：render/encode/paint `aff:[0,1]`、effect `aff:[1,0]`；1200 B 的
`_comment` 亦已改正（[0,1]＝只准 core1，唔好再誤會）。

**真機量測（Master，30 s，0xF081 reset 後清零）**：`avg=20000 µs、sd=87 µs、
min=19845、max=20284、overrun=1、starved=3、late=0、bad=0`（1,532 intervals、3,482 frames）
→ 50 fps 鎖定，冇丟步。（§7.494 的 20754/68 係 ESP-NOW 風暴期間量的，唔算 A/B 對照。）

**路由器檢查（0x1105 ROUTE_GET → 0x1106）**

```json
{"set":1,"core0":2,"core1":0,
 "routes":[
   {"line":"usb0","core":0,"out":["decode0","ESPNOW"]},
   {"line":"ESPNOW","core":0,"out":["decode0","usb0"]}]}
```

- 兩條線都交 core0 解，bridge 雙向轉寄（usb0↔ESPNOW）＋本地執行，同 config 一致。
- 轉寄出口計數實測：每送一個 USB 幀（broadcast 同 unicast 都係）ESP-NOW link
  `frames +1`、`drops +0` → router 表同出口正常運作。
- 之前「廣播 slave 收唔到」唔係 router 表問題（master 確實有轉寄）；要 slave 在線再
  對照 slave 端 rx。回覆風暴（reply path call esp_now_send 幾百次）仍待修。

---

<a id="7-496"></a>

### 7.496 2026-11-30（Router＋ESP-NOW＋NC4＋OTA 更新／控制：細 chunk 方案；lab README 新章）

**方向**（用家指示）：用 router＋ESP-NOW＋NC4＋OTA 嚟更新／控制 slave。

**A. 方案：細 chunk 令 OTA／FILE 幀放得入 ESP-NOW 250 B 上限**（唔使改 firmware  fragmentation）

| 指令 | payload | frame 總長 | 最大 chunk | 建議 |
|---|---|---:|---:|---:|
| OTA_WRITE 0x2202 | 4＋chunk | 13＋chunk | 233 | **--chunk 224** |
| FILE_CHUNK 0x2002 | 8＋chunk | 17＋chunk | 229 | **--chunk 224** |

`tools/ota.py` 同 `tools/nc4_file.py put` 本身已有 `--chunk`，所以**零 firmware 改動**
就可以經 bridge 推 OTA／config：
```bash
python tools/ota.py --port COM15 --addr 0x0012 --chunk 224 <image.bin>
python tools/nc4_file.py --port COM15 --addr 0x0012 put --chunk 224 <file> /config/x.json
```
（Master router：usb0→[decode0,ESPNOW]；ACK 由 slave 經 ESPNOW reply → master → usb0。）

**B. 已驗證**：router 表（0x1105）正確；轉寄出口每幀 `frames +1／drops 0`；
單播 MODE_SET 控制 slave 成功（本地 MODE_GET 確認）；兩板同步差 3 ms。

**C. 卡住（要第二塊板）**：
- Slave B（COM17，MAC …2C:30）已唔在 USB。
- 第三塊板（COM18，MAC …33:CC）唔 boot app：esptool 可連（4 MB flash）、
  bootloader／分割表／app 全部 verify OK，但一直 `Staying in bootloader`；
  而且 **COM18 間歇 PermissionError(13)**——機上有 Thonny（`C:\Program Files\Thonny`）
  運行，好可能係佢揸住咗個 serial／按住 reset。要關 Thonny serial 監視＋掹插 USB
  先可以 flash espnow 映像＋slave-a 配置。
- 回覆風暴（§7.495）未修：經橋 OTA 靠 ACK（slave reply 經 ESPNOW 返），風暴會淹沒
  ACK；修法已計劃（reply 改 unicast 去最後 sender MAC＋peer 自動登記、frame 去重、TX 限流），
  要第二塊板在線先驗得到。

**D. 已加 lab 文件**：`modules/lab/espnow_lab/README.md`（前置、router 設定、250 B
chunk 表、經橋 OTA／FILE 指令、真機結果、已知問題、驗收次序）。

---

<a id="7-497"></a>

### 7.497 2026-11-30（ESP-NOW TX 集中化＋去重＋回覆單播：修回覆風暴嘅實作；映像建好但上機途中板被拔）

**背景**：經橋 OTA（PC→master→ESP-NOW→slave）要靠 ACK，而回覆風暴（一個 request
會 call `esp_now_send` 幾百次）會淹沒 ACK。改 lab `test_action` 的 ESP-NOW 層：

**A. 改動（`modules/lab/components/test_action/nc_test_action.c`）**

1. **唯一 TX 出口**：新 `now_txq` queue＋`now_tx_task`（prio 5 core0，1 ms pacing）；
   `now_link_write`／新 `now_reply_write` 只 enqueue，**唔再喺 RX task 直接
   `esp_now_send`**（舊版 reply 路徑喺呢個 context 放大幾百次）。
2. **回覆單播**：recv callback 記住 sender MAC（`s_now_peer`），新 `now_reply_write`
   把 handler 回覆 unicast 返 master（有 ACK/retry），**轉寄出口維持 broadcast**
   （兩個 slave 都收到）。peer 自動登記（最多 4 個，避免重複 add）。
3. **去重**：同內容幀 20 ms 內只送一次（CRC＋tick ring，8 格）→ 回覆風暴／重播保護。
4. **stats 擴充**：`0xF02A` 加 `txq_drop`／`dup`／`peers`，方便下次一睇就知有冇風暴。
5. RX 路徑：callback 只 copy（連 src MAC）入 queue；`now_task` 做 peer 登記＋parse。

**B. 建置**：`make.py build ESP32-S3-SuperMini --project ESP32-S3-SuperMini-16lane-espnow
--tests` 成功，映像 **1,463,856 B（0x1645d0，app 待驗）**；舊映像備份
`artifacts/espnow_lab_prev.bin`。

**C. 上機受阻**：OTA 去 master 途中 USB 斷（ClearCommError），之後**全部 ESP32 板
由 USB 消失**（只剩 COM3 Intel AMT）——似係用家拔咗線／hub 斷電。所以
① master 究竟上咗新映像未未知；② 新 TX 路徑未做真機驗證（未有第二塊板）。
板返嚟之後：先 `status sys` 確認 master 映像，必要時用備份映像 rollback；
再 flash 兩塊板 → 驗 `0xF02A` 一 request 只一 reply（dup/txq_drop 正常）→
再試經橋 OTA（`--chunk 224`）。

---

<a id="7-498"></a>

### 7.498 2026-11-30（回覆風暴真兇找到並修好：parser send fn 要用 esp_err_t；單板 inject 驗證 1:1）

**真兇**（唔係 TX context、唔係 ESP-NOW 本身）：

- `nc4.h`：`typedef esp_err_t (*nc4_send_fn)(void *arg, const uint8_t *frame, size_t len);`
- lab 之前把 **int-returning** 的 `now_link_write`（回 bytes，例如 218）直接塞畀
  `nc4_parser_create_in()` 做 `send`。編譯器唔會擋（函式指標 cast）。
- `main.c` 的 status 分頁：`esp_err_t serr = reply_send_tail(...); while (serr != ESP_OK &&
  (esp_timer_get_time() - t_begin) < 2000000) { vTaskDelay(1); 重試; }`
  → 回傳 218 ≠ ESP_OK → **每 1 ms 重試，最多 2 秒 ≈ 2000 次**
  → 呢個就係「一個 request 幾百至 2000 次 esp_now_send」的回覆風暴。

**修法**：新增 `now_send_reply()`（`esp_err_t` 版本）畀 parser 用；`now_link_write`
（int bytes）繼續只做 `nc4_link_register` 的 link 出口。另外保留 TX queue／去重／
回覆單播（有益但唔係真兇）。

**單板驗證**（新指令 `0xF02B ESP-NOW INJECT`：把 NC4 幀直接餵入 ESPNOW parser，
唔經 air；用 `0xF02A` 前後差睇）：

| 測試 | reply 次數 | dup | txq_drop |
|---|---:|---:|---:|
| 修之前：1 次 inject（STATUS_GET） | **2003** | 1901 | 0 |
| 修之後：1 次 inject | **1** | 0 | 0 |
| 修之後：10 次 inject | **10** | 0 | 0 |

→ 經橋 OTA 的 ACK 路徑唔會再被風暴淹沒。

**診斷欄位**（`0xF02A` 新增）：`txq_drop`／`dup`／`peers`／`parse`／`link`／`reply`／
`ra`（最後 reply 呼叫者位址，addr2line 追到 `main.c:1282 reply_send_tail`）。

**現場**：master（COM15）已上修正映像並驗證；Slave B（COM17）仍未在 USB；第三塊板
（COM22）係 PID `303A:4001`（TinyUSB CDC，用家另一邊測試 firmware），唔講 NC4。
Slave B 一插返就可以做：scan→經橋 OTA（`--chunk 224`）→ 同步。

---

<a id="7-499"></a>

### 7.499 2026-11-30（WDT 真兇：佔位 link kind=uart 建出一條幽靈 UART bus；加 NC_LINK_ESPNOW 修正）

**WDT 徵狀**（新版 espnow 映像，master 空閒都會 reboot，`rst=6`）：
```
E task_wdt: Task watchdog got triggered. - IDLE0 (CPU 0)
E task_wdt: CPU 0: decode0     CPU 1: IDLE1
Backtrace: usb_serial_jtag_ll_read_rxfifo ← usb_jtag_read(main.c:1176)
           ← nc4_bus_task_entry(nc4_bus.c:704)
```
→ decode0 一直 busy-spin（IDLE0 5 s 內冇跑）→ WDT。

**真兇**：ESP-NOW 配置為咗令 router 接受 `routes[].out = "ESPNOW"`，放咗一條
**佔位 link `kind=uart, enabled`**。main 見到 kind=uart 就起一條 **UART bus（tests
fallback port1 TX7/RX8）命名 "ESPNOW"**；該 bus PUSH+producer 與 lab 自己 register 的
ESPNOW link 撞名／爭資源，令 bus 永遠 `bus_has_ready()` → decode0 喺
`else if (bus_has_ready()) continue;` 分支無 delay 空轉 → IDLE0 餓死 → task WDT。

**修法（乾淨做法）**：新增一個真正的 link kind **`NC_LINK_ESPNOW`**（只係 config 佔位，
main 唔會建 transport／bus）：

| 檔案 | 改動 |
|---|---|
| `nc_cfg_types.h` | enum 加 `NC_LINK_ESPNOW` |
| `nc_cfg_load.c` | kind_parse 加 `"espnow"` |
| `nc_cfg.c` | kind_name 加 `"espnow"` |
| `schema/state-keys.json` | 8 個 link kind 的 values 加 `espnow`；`gen_state_keys.py` 重新生成 C＋doc（`--check` OK，crc 0x09970283） |
| `config/espnow-master/slave-a/slave-b.json` | 佔位 link `kind` 由 `uart` 改 `espnow` |

**真機驗證（master，新映像 fw `4b5899cb-dirty`／app `baaa27fd`）**：
- `status net` bus 只剩 `usb0`（**幽靈 ESPNOW UART bus 消失**）；links = ESPNOW＋usb0。
- `0x1105 ROUTE_GET`：`usb0→[decode0,ESPNOW]`、`ESPNOW→[decode0,usb0]` 正常。
- `0xF02A`：`init=1 ch=1`、各 counter 正常；`0xF02B` inject 回 reply +1。
- 正做 4 分鐘 WDT 監控（candidate fix 驗證中）。

**第三塊板（COM18，MAC …33:CC）**：用家擰開板上開關之後，PID 由 `303A:4001`
變成 `303A:1001`（USJ）；已成功 **full flash**（bootloader／分割表／otadata／
espnow app 1,460,224 B，hash verify OK）＋清空 data 分區，但板仍然停喺 ROM
bootloader（`Staying in bootloader`、DTR/RTS 四種組合都唔 boot app）→ 似係開關
把 GPIO0 拉低（BOOT/download 模式）。要請用家將開關撥返去另一邊／關掉再掹插 USB，
app 就會 boot（已燒好），之後即刻設 Slave A 做 bridge 測試。

---

<a id="7-500"></a>

### 7.500 2026-11-30（三塊板 ESP-NOW 全部在線：scan 3/3；hello／cid-aware 轉寄；橋上 FILE/OTA 可靠性問題定位中）

**現場**：
- Master `0x0001`（COM15，新映像 fw `61132ba4-dirty`／app `eebe0233`）
- Slave A `0x0011`（第三塊板，COM18，同映像）
- Slave B `0x0012`（**無 USB**，靠 ESP-NOW 在線；舊映像 fw `21d681f7`／app `5c182803`）

**已做**：
1. **WDT 根因修好**（見 §7.499）＋真機 4 分鐘 0 次 reboot。
2. **回覆風暴真兇修好**（§7.498：parser send fn 要 esp_err_t）。
3. **lab hello 廣播**（`'L','A',cid_lo,cid_hi`，每 1.5 s）＋master 自動學 peer MAC／cid；
   TX task 內補 `esp_now_peer_add`（WiFi callback context 唔可以 add）。
4. **cid-aware 轉寄**：單播幀只 unicast 去 cid 對得上的 peer（避免重複 airtime／撞 ACK）；
   廣播幀就逐個 peer unicast；未知 cid（舊映像 B）fallback broadcast。
5. 新指令 **`0xF02F ESP-NOW PEER`**：payload `[mac:6][cid:u16?]` 手動登記 peer（舊映像
   未支援 hello 時用）。真機 `{"ok":1,"peers":2,...}`。
6. 真機 **scan 3/3 全部回覆**（master 本地、A／B 經 ESP-NOW）；RTT 工具量 ~357-371 ms
   （大部分係開 port 固定成本）。
7. **經橋 FILE push 部分成功**：細檔（847 B）OK 過、多次驗證 sha 一致；但間歇
   `FILE_CHUNK @224/@448 冇回覆`，重試幾次得一次成功。

**橋上可靠性診斷（未解）**：
- 失敗時 master `ESPNOW` link frames 有 +5（代表 5 個 forward 都 enqueue 成功）、
  `tx_fail=0`；但 Slave A `rx +5（含 hello）、parse +3` → **A 只收到 3 個 NC4 幀**
  （BEGIN＋2 chunks），第 4 個 chunk 冇到 → tool 等唔到 ACK。
- `esp_now_send()` 在 TX task 嘅回傳值冇檢查 → 發射失敗會靜靜消失（候選真兇）。
- Master `usb0` link drops=29／frames=32（歷史值；大多係 PC 未開 port 時轉寄失敗），
  未見喺今次 put 期間增加。

**下一步（優先）**：轉寄加 **ARQ 重送 ×3＋接收端去重**（src+crc 50 ms 窗），令 bridge
FILE/OTA 可靠；之後先可以經橋更新 Slave B（舊映像）同量 OTA KB/s。Slave B 如果有
USB 就快好多（可以直接 flash）。

---

---

[← 上一頁](page-04.md) · [索引](../status.md) · [下一頁 →](page-06.md)
