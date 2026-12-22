# modules/lab —— 測試／實驗專用（firmware 只放產品）

## 鐵律

`firmware/` 唔可以有任何測試／實驗內容：

- 唔可以有 `components/**/test_*` 目錄（測試指令、測試任務都唔得）；
- 唔可以有 `components/bench/`；
- 唔可以有「只係為量測／示範而存在」的 effect／mode／資產。

測試同實驗一律住呢度：

```
modules/lab/
├── components/     ← C 測試組件（test_action、effect_bench…；ncm_boot 已搬去 components/sys/ncm_boot）
├── data/           ← 測試資產（diag 模式、測試 map…）
└── README.md
```

## 建置

| build | 收唔收 lab？ |
|---|---|
| release／production | **唔收**（`NC_ENABLE_TESTS=OFF`，連目錄都唔掃） |
| `make.py build … --tests` | **收** `modules/lab/components`（連 `components/*/test_*` 都唔會再有） |
| `EffectPerf` project | 收 `modules/lab/components/effect_bench` |

## 為什麼

- 本體（firmware）要乾淨：唔編譯、唔 link、唔註冊，連「命名上嘅測試」都唔應該存在。
- 「唔存在」比「靠命名／runtime 開關」可靠；新嘅測試組件放 `modules/lab/components/`，
  唔使改 `firmware/CMakeLists.txt`。
- 用 `tools/lab_gate.sh` 檢查：firmware 一旦出現 `test_*`／`bench/` 就 fail。

## 新測試組件 SOP

1. 喺 `modules/lab/components/<name>/` 開 component（CMakeLists.txt 照舊）。
2. 需要嘅 production 組件用 `REQUIRES`（同以前一樣）。
3. `make.py build … --tests` 會自動收；release 永遠唔會見到。
4. 唔好把測試資料放返 `ports/*/data`（放 `modules/lab/data/`）。

## 2026-12-22 大掃除（用家定案：一次性 lab 唔留；方法／結果留 docs）

一次性 lab 嘅**方法同結果已經記喺 docs**；唔使跟第一個 release 出街。以下 12 個
lab 已由 working tree 移除（git 歷史仍然搵得返；要重跑就 `git show <old>:<path>`）：

| 已刪 lab | 做咩 | 方法／結果見 |
|---|---|---|
| `bench_lab` | 跑分／出圖（0xF071×10、0xF06B×3 mode、status） | `docs/00_pm/status` 歷史 §§（2026-11-26 前後） |
| `espnow_lab` | 3 板 ESP-NOW 驗收 | [acceptance-3board-2026-12-01.md](../../docs/00_pm/acceptance-3board-2026-12-01.md) |
| `fps_sync_lab` | 3 板 FPS 同步／飄移 | [sync-test-2026-12.md](../../docs/03_notes/sync-test-2026-12.md) |
| `log_tick_lab` | tick log 實驗 | `docs/00_pm/status` 歷史 §§ |
| `net_rx_lab` | 網絡 RX 緩存大小量測 | [net-rx-buffer-2026-12-04.md](../../docs/03_notes/net-rx-buffer-2026-12-04.md) |
| `onewire_ota_lab` | 一線 OTA／bridge／3 板驗收 | [acceptance-3board-2026-12-01.md](../../docs/00_pm/acceptance-3board-2026-12-01.md) |
| `p4_nano_cp_ota` | P4-NANO 板載 C6 OTA | [p4-nano-c6-flash.md](../../docs/02_guides/p4-nano-c6-flash.md) |
| `p4_nano_net_lab` | P4-NANO 有線 vs Wi-Fi、hosted staging patch | [p4-nano-net-2026-12-04.md](../../docs/03_notes/p4-nano-net-2026-12-04.md) |
| `p4_wifi6_db_c5_ota` | P4-WIFI6-DB 板載 C5 OTA | [s3-wifi-bringup-2026-12-05.md](../../docs/03_notes/s3-wifi-bringup-2026-12-05.md) |
| `sp485_lab` | RS-485 角色／cID 設定 | [command-matrix.md](../../docs/01_protocol/command-matrix.md) |
| `state_format_lab` | NCB2 header 壓縮率原型 | [state-storage-format.md](../../docs/03_notes/state-storage-format.md) |
| `sync_lab` | 多板同步 | [sync-test-2026-12.md](../../docs/03_notes/sync-test-2026-12.md)、[pixel-paint-cost-2026-12-02.md](../../docs/03_notes/pixel-paint-cost-2026-12-02.md) |

**保留**（第一個 release 仍然用／被引用）：

- `components/`（`--tests` 映像＋EffectPerf 用：`test_action`／`effect_bench`；`ncm_boot` 2026-12-22 搬去 `firmware/components/sys/ncm_boot/`，已係 release 基礎能力）
- `native_effects_lab/`（hosttest `pxEngine_test` 要 compile 嘅 breath／zone1）
- `data/`（diag 測試資產）、`feed_test_mode.py`（WebMaster 餵測試 mode）
- `api_cost_lab/`、`bench_compare_lab/`、`plugin_v2_lab/`、`plugin_v2_task_lab/`、
  `memclass_lab/`、`state_schema_lab/`、`i80_pack_lab/`（細；docs／test-register 仍有引用）
