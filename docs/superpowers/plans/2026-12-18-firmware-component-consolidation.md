# Firmware Component Consolidation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 將 firmware 入面同一個功能被拆散嘅 component 收回同一個 component，唔改對外 API 同 runtime 行為。

**Architecture:** Cache 子系統收成 `sys/cache`（NCRED 檔層＋7-slot 狀態表＋NCDICT key 字典）；`sys/task` 同 `sys/task_manager` 收成 `sys/task`（型別／loop＋管理器）。**`sys/core` 保持獨立**：核數／指定核初始化係 main、wifi、任務管理器共用嘅低階 primitive；task 只用 `PRIV_REQUIRES` 依賴 core，唔會傳給 nc4 等 caller。原本嘅 `.c`／`.h`／public API 名稱保持不變。

**Tech Stack:** ESP-IDF 6.1.1 component CMake、C17、host tests（`tools/hosttest/*/run.sh`）。

---

## 已在盤點確認

- 真正需要合併：
  - `sys/nc_cache`（10.7 KB、NCRED 檔層）＋`sys/cache_tbl`（65.5 KB、狀態表＋字典）→ `sys/cache`。
  - `sys/task`（型別／loop 執行層）＋`sys/task_manager`（管理器）→ `sys/task`。
- **2026-12-18 修正**：首個 commit 曾將 `sys/core` 一齊併入 `sys/task`；用家提醒 core 係 nc4 等其他子系統都會用嘅共用低階 primitive（查核：nc4 直接呼叫嘅係 task 型別，冇直接 call `nc_core_*`；直接 caller 係 main／nc_wifi／task_manager）。已拆返獨立 `sys/core`，並將 task 中 manager-only 嘅 `config`／`core`／`log`／`esp_system` 依賴改 `PRIV_REQUIRES`，保持 nc4 只需要 task 公開介面。
- 有意不變：`sys/state`、`sys/store`、`sys/config`（狀態、FAT 擁有權、config 係三個獨立角色）；`bus_net`、bus adapters 分開；`pixel` 四層任務分開；`drv_*` 每個 driver 獨立。
- 額外發現：`bus/bus_core`＋`bus/bus_uart` 係 2026-11-10 起未接線嘅 prototype（無 caller、無 host test）。未經確認唔刪；今次只記錄喺文件。
- 基準：`bash tools/hosttest/run_all.sh` 46/46 通過（2026-12-18）。

## Task 1：Cache 合併

**Files:**
- Move: `firmware/components/sys/nc_cache/{nc_cache.c,include/nc_cache.h}` → `firmware/components/sys/cache/`
- Move: `firmware/components/sys/cache_tbl/{nc_cache_tbl.c,nc_cache_dict.c,include/nc_cache_tbl.h,include/nc_cache_dict.h}` → `firmware/components/sys/cache/`
- Delete: `firmware/components/sys/nc_cache/CMakeLists.txt`、`firmware/components/sys/cache_tbl/CMakeLists.txt`
- Create: `firmware/components/sys/cache/CMakeLists.txt`
  - `SRCS "nc_cache.c" "nc_cache_tbl.c" "nc_cache_dict.c"`
  - `INCLUDE_DIRS "include"`
  - `REQUIRES esp_timer`、`PRIV_REQUIRES freertos esp_timer`（同原本兩個 component 的聯集；API 不變）。
- Modify CMake 依賴：`firmware/main/CMakeLists.txt`、`firmware/components/{action/file_action,sw/tft,sw/pixel,tasks/schedule,sys/mode,sys/config,sys/state,tasks/pixel_paint_task,tasks/lvgl_task}/CMakeLists.txt` 將 `cache_tbl`／`nc_cache` → `cache`。
- Modify `tools/hosttest/**/run.sh` 的 include 與 source path：`nc_cache`、`cache_tbl` → `sys/cache`。

## Task 2：Task 合併

**Files:**
- Move: `firmware/components/sys/task_manager/nc_task.c` → `firmware/components/sys/task/nc_task.c`
- Delete: `firmware/components/sys/task_manager/CMakeLists.txt`
- 保持：`firmware/components/sys/core/{CMakeLists.txt,nc_core.c,include/nc_core.h}` 原封不動（獨立 component）。
- Modify: `firmware/components/sys/task/CMakeLists.txt`
  - `SRCS "nc_task_loop.c" "nc_task.c"`
  - `INCLUDE_DIRS "include" "."`
  - `REQUIRES freertos mem esp_timer`（維持舊 task 對外介面）
  - `PRIV_REQUIRES config core log esp_system`（只係管理器實作需要，唔外洩）
- Modify CMake 依賴：
  - `firmware/main/CMakeLists.txt`：`task_manager` → `task`，保留 `core`
  - `firmware/components/action/ota_action/CMakeLists.txt`：`task_manager` → `task`，補回原本經 task_manager 間接取得嘅 `log`／`esp_system`
  - `firmware/components/sys/ncm/CMakeLists.txt`：`task_manager` → `task`，補 `log`
  - `firmware/components/tasks/render_task/CMakeLists.txt`、`firmware/components/tasks/pixel_encode_task/CMakeLists.txt`：保留原本 `core` 依賴
  - `modules/lab/components/test_ncm_action/CMakeLists.txt`：`task_manager` → `task`
- Modify `tools/hosttest/task_test/run.sh`、`run.bat`：只移除 `task_manager` include/source path；保留 `core/include`（測試仍用自己的 `core_stub.c`，不直接編譯 `nc_core.c`）。

## Task 3：文件同步

- 更新 `AGENTS.md`：頂部「最後更新」、目錄地圖、快取段落、最新一行歷史記錄。
- 更新現行架構／快取文件中的 component 路徑：`docs/03_notes/component-layout.md`、`docs/03_notes/cache-files.md`、`docs/03_notes/cache-dictionary.md`、`docs/03_notes/naming.md`、`docs/03_notes/driver-layer.md` 等。
- 新增 `docs/00_pm/status.md` §7.x 記錄今次重構、審計結果、驗證。
- 歷史文件（例如 status 舊節、evolution）唔改寫過去紀實。

## Task 4：驗證

- [x] `git diff --check`
- [x] active code／build／test 檔案已無舊 component path；歷史文件保留舊紀實
- [x] `bash tools/hosttest/run_all.sh` → **46/46 OK**（改前＋改後）
- [x] firmware build：Windows native IDF v6.1.1（`.testenv/idf.cmd`；此機 make.py 的 Bash/WSL lane 不可用）`ESP32-S3-Control-Panel-F-ModeTest` → rc=0、1,702,960 B、0 errors
- [x] 檢查 diff／status，本地 commit；**不 push**。

## 完成摘要

- Cache：2 個 component → 1 個 `sys/cache`（3 個 `.c` 檔、3 個公開 header）。
- Task：2 個 component → 1 個 `sys/task`（型別／loop＋管理器）；`sys/core` 保持獨立。
- 總數：40 個 component → 38 個。
- 冇改任何 C API 名、payload 格式或 runtime 行為。Bus prototype 維持原狀，只在文件標明未接線。
