# Trigger Task Minimal Scaffold Implementation Plan

**Goal:** 將已過時嘅 `tasks/hw_gpio` owner task 換成 `trigger_task` 骨架；保留 `hw_action`，但讓它直接控制 GPIO，唔再經 task queue。

**Architecture:** `trigger_task` 係 `NC_TASK_SYSTEM` 的未來 trigger rule 入口（目前空規則、idle heartbeat，未操作 GPIO，未送 NC4）。`hw_action` 喺 decoder task handler 直接 `gpio_config/gpio_set_level`（先做保留腳位／claim 檢查）；`main` 的 B05 `gpio_boot()` 直接套用 `hardware.json PIN.list`。移除 `hw_gpio` 的 `gpio` resource／snapshot／polling。

## Task 1：移除舊 owner

- Delete `firmware/components/tasks/hw_gpio/`（CMake、`nc_hw_gpio.c`、header）。
- `firmware/CMakeLists.txt` EXTRA_COMPONENT_DIRS `hw_gpio` → `trigger_task`。
- `firmware/main/CMakeLists.txt` `REQUIRES hw_gpio` → `trigger_task`。
- `firmware/main/main.c` 移除 `#include "nc_hw_gpio.h"`；B05 新增 `gpio_boot()` 套用 `PIN.list`（保留舊 `pin_ok`：range／reserved／claimed-by-other "gpio"）。
- `hw_action` 的 `PIN` 非按鈕 label：移除 `nc_hw_send("gpio", SET)`；改為直接 `gpio_config` output + `gpio_set_level`（保留 claim／reserved 檢查）。保留 VBTN／enc_delta／PWM 行為。
- `modules/lab/components/test_action` 移除依賴 `hw_gpio`、`nc_hw_gpio.h`、`on_hw_gpio`／`on_hw_snap` 及 0xF03E／0xF036 註冊；保留 0xF037 `nc_hw_json` info。

## Task 2：Trigger task 骨架

- Create `firmware/components/tasks/trigger_task/CMakeLists.txt` (`SRCS nc_trigger_task.c`, `REQUIRES task freertos`, `WHOLE_ARCHIVE`)。
- Create `nc_trigger_task.c`：`NC_TASK_AUTO_REG(trigger_task, &s_task)`；SYSTEM、level 2、order 10；loop `trigger_task`、stack 3072、prio `NC_PRIO_OTHERS_MAX`、core ANY、layer 2；每 100 ms `nc_task_beat()`。
- 註明目前係 scaffold：未有 GPIO rule table／source polling／delay／NC4 發射；未來只有 event→rule→`nc4_bus_local_send()`，唔擁有 output gpio。

## Task 3：Docs／驗證

- 更新 `AGENTS.md`、`README.md`、`docs/03_notes/{component-layout,hw-ownership,hw-pwm-uart,naming,writing-a-task,task-resources}.md`、`docs/01_protocol/commands.md`、`docs/00_pm/status.md`（新增 §7.801）；舊歷史 docs 保留歷史紀實。
- 搜尋剩餘 `hw_gpio`：code／active docs 應該零（歷史 status／AGENTS 舊列／舊 evolution 除外）。
- `git diff --check`；`bash tools/hosttest/run_all.sh` 46/46；Windows native IDF v6.1.1 ModeTest build；未上板；本地 commit、不 push。
