// trigger_task — 輸入事件 → 規則 → 本機 NC4 指令。
//
// 2026-12-20：encoder hardware 第一個 source。trigger_task 係 drv_enc 的 owner：
//   · 5 ms poll PCNT／GPIO；take_hw_delta()／poll_hw() 只讀真 hardware。
//   · 每個事件 pack 成 0x1401 HW_CTL → nc4_bus_local_send() → nctx 中間緩衝
//     → decoder0 → hw_action → nc_enc_drv_inject_* → lvgl UI。
//   · nctx 滿（ESP_ERR_NO_MEM）就留住 pending，下一 loop 重試；唔靜默丟事件。
//   · 同 nctx 嘅 decode0 同核（core0，全部 project 的 nctx route 都係 decode0），
//     所以 nc4_bus_kick() 係同核 notify，唔會變跨核 IPC。
//
// 其他 GPIO 輸出／PWM 仍由 hw_action 直接做；呢個 task 只係輸入事件 owner。
#include <stdint.h>
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "nc_cfg.h"
#include "nc_enc_drv.h"
#include "nc_prio.h"
#include "nc_task.h"
#include "nc4_bus.h"

static const char *TAG = "trigger";

#define NC4_CMD_HW_CTL      0x1401u
#define HW_TYPE_VBTN        8u
#define HW_TYPE_ENC_EVENT   0xFEu
#define TRIGGER_PERIOD_MS   5u

#define PENDING_BTN_CONFIRM 0x01u
#define PENDING_BTN_BACK    0x02u

static bool     s_init_done;
static int      s_pending_delta;   // 未成功送入 nctx 的硬件邏輯步
static uint8_t  s_pending_btn;     // bit0 confirm／bit1 back，未送出的 press
static bool     s_pending_home;    // long back = Home 未送出
static int64_t  s_last_err_us;

// 0x1401 HW_CTL payload：type | id | label_len(u16 LE) | label | value(u16 LE)
static size_t pack_hw_ctl(uint8_t *out, size_t cap, uint8_t type, uint8_t id,
                          const char *label, uint16_t value)
{
    if (out == NULL || label == NULL) {
        return 0;
    }
    const size_t ll = strlen(label);
    if (ll > 0xFFu) {
        return 0;
    }
    const size_t need = 2u + 2u + ll + 2u;
    if (need > cap) {
        return 0;
    }
    out[0] = type;
    out[1] = id;
    out[2] = (uint8_t)(ll & 0xFFu);
    out[3] = (uint8_t)((ll >> 8) & 0xFFu);
    memcpy(out + 4, label, ll);
    out[4 + ll] = (uint8_t)(value & 0xFFu);
    out[5 + ll] = (uint8_t)(value >> 8);
    return need;
}

static esp_err_t send_hw_ctl(uint8_t type, uint8_t id, const char *label,
                             uint16_t value)
{
    uint8_t payload[64];
    const size_t n = pack_hw_ctl(payload, sizeof(payload), type, id, label, value);
    if (n == 0) {
        return ESP_ERR_INVALID_SIZE;
    }
    return nc4_bus_local_send(NC4_CMD_HW_CTL, payload, n);
}

static void note_send_err(esp_err_t err)
{
    if (err == ESP_OK) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    if (s_last_err_us == 0 || (now - s_last_err_us) >= 1000000) {
        ESP_LOGW(TAG, "0x1401 → nctx 失敗：%s（保留 pending 重試）",
                 esp_err_to_name(err));
        s_last_err_us = now;
    }
}

static void flush_pending_delta(void)
{
    if (s_pending_delta == 0) {
        return;
    }
    int32_t send = s_pending_delta;
    if (send > 32767) {
        send = 32767;
    } else if (send < -32768) {
        send = -32768;
    }
    const esp_err_t e = send_hw_ctl(HW_TYPE_ENC_EVENT, 0, "enc_delta",
                                     (uint16_t)(int16_t)send);
    if (e == ESP_OK) {
        s_pending_delta -= send;
        ESP_LOGI(TAG, "ENC hw delta=%+d → 0x1401 → nctx", (int)send);
    } else {
        note_send_err(e);
    }
}

static void flush_pending_button(void)
{
    // 用舊 0x1401 VBTN semantics（id0=back／id1=confirm）。press value0 之後
    // value1 復位 hw_action 的 prev；就算中途失敗，重送同一 pair 唔會多按一次。
    for (int i = 0; i < 2; i++) {
        const uint8_t bit = (i == 0) ? PENDING_BTN_CONFIRM : PENDING_BTN_BACK;
        if ((s_pending_btn & bit) == 0) {
            continue;
        }
        const uint8_t id = (i == 0) ? 1u : 0u;
        esp_err_t e = send_hw_ctl(HW_TYPE_VBTN, id, "vbtn", 0);
        if (e == ESP_OK) {
            e = send_hw_ctl(HW_TYPE_VBTN, id, "vbtn", 1);
        }
        if (e == ESP_OK) {
            s_pending_btn &= (uint8_t)~bit;
            ESP_LOGI(TAG, "%s press → 0x1401 VBTN → nctx", i == 0 ? "confirm" : "back");
        } else {
            note_send_err(e);
        }
    }
}

static void flush_pending_home(void)
{
    if (!s_pending_home) {
        return;
    }
    const esp_err_t e = send_hw_ctl(HW_TYPE_ENC_EVENT, 0, "enc_home", 0);
    if (e == ESP_OK) {
        s_pending_home = false;
        ESP_LOGI(TAG, "long back → 0x1401 enc_home → nctx");
    } else {
        note_send_err(e);
    }
}

static void trigger_init(void)
{
    if (s_init_done) {
        return;
    }
    s_init_done = true;
    const nc_hardware_cfg_t *hw = nc_cfg_hardware();
    if (hw == NULL || hw->n_enc == 0) {
        ESP_LOGI(TAG, "hardware.json 冇 ENC → 未有 hardware encoder source");
        return;
    }
    const nc_enc_cfg_t *e = &hw->enc[0];
    const nc_enc_drv_cfg_t ec = {
        .a = e->a, .b = e->b, .confirm = e->confirm, .back = e->back,
        .invert = e->invert, .steps = e->steps,
        .phases = e->phases, .filter_ns = e->filter_ns,
    };
    const esp_err_t err = nc_enc_drv_install(&ec);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "ENC hardware owner 就緒（%s）→ 0x1401/nctx",
                 nc_enc_drv_hw() ? "pcnt" : "sw");
    } else {
        ESP_LOGE(TAG, "ENC install 失敗：%s → 冇 hardware encoder", esp_err_to_name(err));
    }
}

static void trigger_loop(void *arg)
{
    (void)arg;
    trigger_init();
    while (!nc_task_exit_requested()) {
        if (nc_enc_drv_ready()) {
            const int d = nc_enc_drv_take_hw_delta();
            if (d != 0) {
                s_pending_delta += d;
            }
            const uint8_t ev = nc_enc_drv_poll_hw(
                (uint32_t)(esp_timer_get_time() / 1000));
            if (ev & NC_ENC_EV_CONFIRM) {
                s_pending_btn |= PENDING_BTN_CONFIRM;
            }
            if (ev & NC_ENC_EV_BACK) {
                s_pending_btn |= PENDING_BTN_BACK;
            }
            if (ev & NC_ENC_EV_LONG_BACK) {
                s_pending_home = true;
            }
        }
        flush_pending_delta();
        flush_pending_button();
        flush_pending_home();
        nc_task_beat();
        vTaskDelay(pdMS_TO_TICKS(TRIGGER_PERIOD_MS));
    }
    if (nc_enc_drv_ready()) {
        nc_enc_drv_uninstall();
    }
}

static const nc_task_loop_t s_loops[] = {
    {
        .name = "trigger_task",
        .fn = trigger_loop,
        .stack = 3072,
        .prio = NC_PRIO_OTHERS_MAX,
        // 同 nctx 的 decode0 同核；nc4_bus_local_send 的 kick 必須同核。
        .core = 0,
        .layer = 2,
        .period_ms = 0,
        .watchdog = true,   // 5s 冇 beat = UI 輪詢/輸入停咗 → TWDT 重開
    },
};

static const nc_task_t s_task = {
    .name = "trigger_task",
    .is_task = true,
    .kind = NC_TASK_SYSTEM,
    .level = 2,
    .order = 10,
    .loops = s_loops,
    .nloops = 1,
};

NC_TASK_AUTO_REG(trigger_task, &s_task);
