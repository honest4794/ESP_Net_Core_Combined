# JSON 自動格式化（工具層統一，2026-12-22）

> **2026-12-22 更新**：WebMaster 自動格式化部分已按用家指示撤回（`web_tools/**` 還原
> 至 `33c0f0e5`；手動「格式化」button 保留）。工具層 canonical（`tools/json_fmt.py`、
> `ncportgen`／sync／ports 重排／canonical gate）保留。詳見 status §7.894。

**Goal:** 由 WebMaster 現有 `formatting.py`（compact-if-fits）做唯一真相，令
JSON 由「工具寫出嚟」一刻已經係標準格式；WebMaster 儲存亦自動格式化，唔再要
每次手動撳「格式化」。

## 現況問題

- `formatting.py` / `/api/format` 已經存在，但：
  - `ncportgen.py`、`sync_driver_presets.py` 用 `json.dumps(indent=2)` 產生
    `preset_*.json`／project mirrors（非 canonical）。
  - `api_file_put` 原樣寫入任何 bytes；IDE `ideSave()` 直接 PUT，唔會 call
    formatter（只有手動「格式化」button 會）。
  - `ports/**/*.json` 仍大量非 canonical（2026-12-22 量到 90/285）。

## 設計

1. `tools/json_fmt.py`：薄 wrapper，動態載入 `web_tools/webmaster/formatting.py`
   （server 保持唯一實作；純 stdlib、無 fastapi 依賴）。
2. 生成器／sync tool 全部用 canonical output（LF＋尾換行）：
   - `ncportgen.py`：`preset_hardware.json`／`preset_driver.json`／
     `preset_activation.json`／`nc_port_summary.json`。
   - `sync_driver_presets.py`：逐 bytes 比較 canonical text；Windows 寫 LF
     (`newline=""`)，避免 CRLF 令下次又要格式化。
   - `sync_hardware_presets.py`：逐 bytes 比較（唔止 read_text）。
3. WebMaster server `PUT /api/file`：`.json` 自動過 formatter（settings 的
   `inline_max`／`min_depth`／`sort_keys`）；非空 invalid JSON 400 回
   `kind=bad_json,line,col`；非 JSON／空 JSON 原樣寫；回應加 `format` metadata。
4. IDE `ideSave()`：`.json` 先 call `/api/format`（靜默）→ 更新 editor、成功才
   PUT；JSON 壞就唔寫（儲存＋重啟同樣跟）。手動「格式化」button 重用同一 helper。
5. 一次性用 `format_text` 重排 `ports/**/*.json`（semantics 不變）＋加
   `.gitattributes` LF；`ncportgen` 出 canonical 後 rebuild/OTA，device files
   canonical。
6. 測試：`portgen_test` 全 ports canonical gate＋generator preset canonical；
   `test_format.py` 加 PUT auto-format／bad JSON／non-JSON；`test_server.py`
   更新舊 raw upload 期望；`test_frontend.py` 檢查 IDE save call formatter。

## Steps

- [x] 加 `tools/json_fmt.py`；`ncportgen.py` + `sync_*` 改用 canonical output。
- [x] 加 server auto-format；加 IDE auto-format on save；bump `80-ide.js?v=`。
- [x] 一次性 canonicalize `ports/**/*.json`；加 `.gitattributes` LF。
- [x] 加／改 tests：host 46/46、webmaster pytest。
- [x] rebuild + OTA Matrix；確認 device `/data/config/{hardware,driver}.json`
      `format_text changed=False`；runner 效能／格式成本記錄。
- [x] status §7.893、AGENTS、commit（不 push）。
