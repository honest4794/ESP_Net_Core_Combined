// trigger_task — 觸發事件（input event）→ 規則 → 本機 NC4 指令。
//
// 架構邊界（2026-12-18 用家定案）：
//   · 呢個 task 只管「引發行為嘅事件＋規則」，唔擁有 general GPIO output、
//     唔係所有硬件嘅 owner。
//   · 將來規則會描述：某個 GPIO input 條件 → 執行某動作／發射某 NC4 frame，
//     可以延遲（例如隔幾毫秒／秒）。發射一律經 nc4_bus_local_send() → nctx，
//     再由 decoder → action 執行。
//   · 現在係第一版 scaffold：未有規則、唔會配置或讀寫任何 GPIO、唔會送 frame。
//     真正需要規則時才在這裏加 event source／rule table／延遲佇列。
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "nc_prio.h"
#include "nc_task.h"

static void trigger_loop(void *arg)
{
    (void)arg;
    for (;;) {
        nc_task_beat();
        // 未有事件來源；保持 task 活住並讓出 CPU，將來規則／queue 都喺呢度接。
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static const nc_task_loop_t s_loops[] = {
    {
        .name = "trigger_task",
        .fn = trigger_loop,
        .stack = 3072,
        .prio = NC_PRIO_OTHERS_MAX,
        .core = NC_TASK_CORE_ANY,
        .layer = 2,
        .period_ms = 0,
    },
};

static const nc_task_t s_task = {
    .name = "trigger_task",
    .kind = NC_TASK_SYSTEM,
    .level = 2,
    .order = 10,
    .loops = s_loops,
    .nloops = 1,
};

NC_TASK_AUTO_REG(trigger_task, &s_task);
