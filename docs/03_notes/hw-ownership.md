# 硬體 claim 與 `nc_hw` registry（2026-12-18 現況）

> **2026-12-18 用家定案**：舊 `hw_gpio` owner task 已退役。原因：一個 task 唔應該再
> 包辦所有 hardware；`trigger_task` 只會做「輸入事件 → 規則 → NC4 指令」。
> **2026-12-20 更新**：`trigger_task` 已接管實體 encoder（5 ms → nctx 0x1401 → UI）；
> 未做通用 GPIO 規則。
>
> 舊 2026-11-10 的 owner／command／snapshot 設計已由 git 保留；本頁只講現時。
> 相關：[component-layout.md](component-layout.md)、
> [hw-pwm-uart.md](hw-pwm-uart.md)、[commands.md](../01_protocol/commands.md)。

## 1. 現時邊界

- **`sys/hw`** 仍然係 pin 帳本：`nc_hw_init()`、`nc_hw_claim()`、
  `nc_hw_reserved()`、`nc_hw_pin_claimed_by_other()`、`nc_hw_claim_ok()`、
  `nc_hw_json()`。`main` 的 `ph_hwcheck()` 仍然按 hardware config claim 腳位，
  `status`／log 的 `0xF037 HW_INFO` 仍可看 resource／claim 表。
- **GPIO**：冇 owner task、冇 `"gpio"` resource、冇 snapshot。
  - 開機：`main.c` 的 `gpio_boot()`（B05）直接讀 `hardware.json` 的 `PIN.list`，
    逐支 `gpio_config()`；output 就寫 initial level。
  - Runtime：`hw_action` 收到 `0x1401 HW_CTL`（type PIN，非按鈕 label）時，
    喺 decoder task 的 handler context 直接做 `gpio_config()`／`gpio_set_level()`。
  - 兩者都先做舊有檢查：range、`nc_hw_reserved()`、`nc_hw_pin_claimed_by_other(pin, "gpio")`；
    唔會因為冇 owner task 就繞過 claim。
- **`nc_hw` 的 queue／snapshot API**（`nc_hw_register/send/recv/publish/snapshot`）仍然
  編譯喺 `sys/hw`，但 2026-12-18 起冇任何 producer／owner；`nc_hw_send("gpio", ...)`
  唔會再有作用。唔好當佢係現有 GPIO 控制路徑；日後有需要才建立真正 owner。
- **Encoder**（2026-12-20 起）：`trigger_task` 係唯一 hardware owner（SYSTEM、level 2、
  order 10、core 0、5 ms loop），用 `hardware.json ENC[0]` 安裝 `drv_enc`，
  `take_hw_delta()／poll_hw()` 讀 PCNT／GPIO → `nc4_bus_local_send(0x1401 HW_CTL)`
  → nctx → decode0 → `hw_action` → `inject_*` → `lvgl_task` 只 `take_ui_*`。
  網頁／NC4 的 `0x1401` 注入照舊經 `hw_action` 入同一 UI event queue。
- **`trigger_task`** 現時第一個 GPIO source 就係 encoder；未有通用 rule table／delay／
  其他 GPIO source。`hw_action` 仍係 decoder action layer，唔係 task。

## 2. `0x1401 HW_CTL` PIN 分支（現時）

| label／type | 動作 |
|---|---|
| PIN `btn`／`back` | `nc_enc_drv_inject_back()` |
| PIN `encC`／`confirm` | `nc_enc_drv_inject_confirm()` |
| PIN 其他 label | claim/reserved check → `gpio_config()` output → `gpio_set_level()`（同步，喺 decoder task） |
| VBTN id 0／1 | 注入 back／confirm |
| ENC_EVENT／`enc_delta` | `nc_enc_drv_inject_delta()` |
| ENC_EVENT／`enc_home` | `nc_enc_drv_inject_home()`（長按 back → Home） |
| PWM | `nc_pwm_drv_set()`（driver 直接） |

`0x1401` 仍然係單向（唔回覆；廣播 `EXEC_SILENT`），只用 log 表示結果。

## 3. 已移除的舊接口

- `components/tasks/hw_gpio/`（`nc_hw_gpio.c`／`nc_hw_gpio.h`）已刪。
- `nc_hw_register("gpio")`／`nc_hw_gpio_snap_t`／10 ms input polling／snapshot 已冇。
- lab `test_action` 的 `0xF03E HW_GPIO`、`0xF036 HW_SNAP` 已移除；
  **`0xF037 HW_INFO`** 保留（印 `nc_hw_json()` 的 claim 表，resources 可為空）。

## 4. 舊設計要點（只留作理解 claim／Pin 契約）

舊版 `hw_gpio` 係 `NC_TASK_SYSTEM`，登記 `"gpio"` resource，收 CFG／SET command、
每 10 ms sample input、publish `nc_hw_gpio_snap_t`。佢嘅唯一正式 consumer 係
`hw_action` 的 0x1401 非按鈕 PIN 輸出。正式 code 冇人讀 snapshot；
`PIN.list` 在所有 project preset 都 `enable=0`。以上係退役原因，唔係現時 API 指引。

## 5. 仍然有效的 claim 規則

- 每個 peripheral driver 喺 `ph_hwcheck()` 以 owner 名 claim 自己嘅腳位；
  重疊／保留腳位會令 `nc_hw_claim_ok() = false` 並 `ESP_LOGE`（fail-visible，仍然開機）。
- 現時 owners 包括 `sdio`、`eth`、`display`、`enc`、`pwm`、`uart`、`gpio`
  （`PIN.list` 專用）。`hw_action` 的一般 PIN 輸出用 `"gpio"` 名下嘅腳位。
- 外掛模組直接 `nc_gpio_*` 的既有缺口（繞 claim）未變，唔屬本次 refactor。
