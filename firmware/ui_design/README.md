# `firmware/ui_design/` — 正式運行版本（firmware 專用 UI 設計 snapshot）

> **呢度係 firmware 唯一嘅 UI 設計來源**（build 內嵌＋真機 FAT seed）。
> 同 `web_tools/ui_design/`（WebMaster 設計工作區）**完全獨立**：兩邊唔會互相讀／寫。
>
> **流程**：喺 WebMaster 設計好 → 用家講「要邊一份設計」→ 由 agent／人手將嗰份
> `web_tools/ui_design/targets/<design>/fw/*.json` 抄入呢度 `pages/`（＋更新
> `project.json` 的 pages 清單，按需要更新 `ui.json`／theme／fonts）→
> `python3 tools/ui_spec.py check` → `python3 tools/ui_spec.py baseline`（如刻意改設計）→
> rebuild／上板。**唔好**直接將 `web_tools/ui_design/` 當 firmware 用。
>
> 唔好喺呢度加 `targets/`（HTML 設計稿）或工具工作副本；嗰啲只喺 `web_tools/ui_design/`。
>
> 檔案：`project.json`／`ui.json`／`theme*.json`／`icons.json`／`osd.json`／
> `actions.json`／`bindings.json`／`fonts/*.bin`／`pages/*.json`／`baseline.json`。
> Build：`firmware/components/tasks/lvgl_task/CMakeLists.txt`（`ui_page_pack.py` 打包 pages＋
> 內嵌 theme/icons/osd/fonts）、`firmware/main/CMakeLists.txt`（內嵌 `ui.json` seed）。
> 驗證：`tools/ui_spec.py check`（預設讀呢度）、`check-baseline`；`run_all.sh` 有閘門。
