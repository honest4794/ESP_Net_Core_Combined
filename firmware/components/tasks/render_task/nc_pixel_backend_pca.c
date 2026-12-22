// nc_pixel_backend_pca.c — LED_PCA9685 → I2C write-only output backend。
//
// 設計（2026-12-22，用家要求）：
//   · render_task 係無情推送機器：submit 只 copy 已編碼 snapshot 入 queue，
//     幾十 µs 返回；唔做 I2C、唔等 ACK/reply、唔阻塞其他 lane。
//   · pca_w task（core0）逐塊 write 66B（address+reg 0x06+64 data），
//     block write 16ch；完成／錯誤只計數。落後就 drop（latest-wins queue 2）。
//   · 要 reply 的 I2C（scan／read sensor）保持喺 drv_i2c 控制通道，
//     同呢個 LED 輸出通道分開。
#include <sdkconfig.h>

#if CONFIG_NETCORE_PIXEL

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nc_pca9685.h"
#include "nc_render.h"

static const char *TAG = "px_pca";

#define PCA_BOARDS_MAX 16
#define PCA_Q_DEPTH 2
#define PCA_TASK_STACK 4096
#define PCA_TASK_PRIO 5

typedef struct {
    uint8_t bus, addr, ch;
    uint16_t duty[NC_PCA9685_CHANNELS];
} pca_board_t;

typedef struct {
    uint8_t n;
    pca_board_t b[PCA_BOARDS_MAX];
} pca_frame_t;

typedef struct {
    nc_pixel_backend_t be;
    uint8_t n;
    uint8_t bus[PCA_BOARDS_MAX], addr[PCA_BOARDS_MAX];
    uint8_t ch[PCA_BOARDS_MAX];
    uint16_t d_stay[PCA_BOARDS_MAX];
    uint16_t pwm_hz;
    uint8_t slots;
    const uint8_t *pay[NC_PX_MAX_LANES];
    uint32_t seq[NC_PX_MAX_LANES];
    uint8_t sent[NC_PX_MAX_LANES];
    int next;
    pca_frame_t enc;
    QueueHandle_t q;
    TaskHandle_t task;
    volatile uint32_t frames, done, err, drop;
} pca_be_t;

static pca_be_t s_be;

static bool pca_acquire(nc_pixel_backend_t *b, uint32_t post_seq, uint32_t *slot,
                        const uint8_t **payload, uint32_t *px, uint32_t *seq)
{
    pca_be_t *d = (pca_be_t *)b->ctx;
    const uint8_t *p = nc_px_ring_take(b->ring, post_seq, NULL, seq);
    if (p == NULL) {
        return false;
    }
    for (uint32_t i = 0; i < d->slots; i++) {
        const uint32_t k = (uint32_t)((d->next + i) % d->slots);
        if (d->seq[k] == 0) {
            d->next = (int)((k + 1u) % d->slots);
            d->seq[k] = *seq;
            d->pay[k] = p;
            d->sent[k] = 0;
            *slot = k;
            *payload = p;
            *px = d->be.ring != NULL ? nc_px_ring_px(d->be.ring) : 0;
            return true;
        }
    }
    nc_px_ring_untake(b->ring, *seq);
    return false;
}

static bool pca_encode(nc_pixel_backend_t *b, uint32_t slot)
{
    pca_be_t *d = (pca_be_t *)b->ctx;
    if (slot >= d->slots || d->pay[slot] == NULL) {
        return false;
    }
    const uint8_t *p = d->pay[slot];
    pca_frame_t *f = &d->enc;
    f->n = d->n;
    uint32_t off = 0;
    for (uint8_t i = 0; i < d->n; i++) {
        pca_board_t *bd = &f->b[i];
        bd->bus = d->bus[i];
        bd->addr = d->addr[i];
        bd->ch = d->ch[i];
        for (uint8_t c = 0; c < bd->ch && c < NC_PCA9685_CHANNELS; c++) {
            const uint32_t k = (off + c) * NC_PX_BPP + 3u;   // canonical RGBW: W byte
            const uint8_t w = p[k];
            bd->duty[c] = (uint16_t)(((uint16_t)w << 4) | (w >> 4));  // 8-bit → 12-bit
        }
        off += bd->ch;
    }
    return true;
}

static bool pca_submit(nc_pixel_backend_t *b, uint32_t slot, uint32_t seq)
{
    (void)seq;
    pca_be_t *d = (pca_be_t *)b->ctx;
    if (slot >= d->slots || d->seq[slot] == 0) {
        return false;
    }
    // 非阻塞 handoff：queue 滿只 drop（latest-wins），render_task 唔等。
    if (xQueueSend(d->q, &d->enc, 0) != pdTRUE) {
        d->drop++;
    } else {
        d->frames++;
    }
    d->sent[slot] = 1;       // data 已 copy；reclaim 可即還 ring 格
    return true;
}

static void pca_reclaim(nc_pixel_backend_t *b)
{
    pca_be_t *d = (pca_be_t *)b->ctx;
    for (uint32_t i = 0; i < d->slots; i++) {
        if (d->seq[i] != 0 && d->sent[i]) {
            nc_px_ring_release(b->ring, d->seq[i]);
            d->seq[i] = 0;
            d->pay[i] = NULL;
            d->sent[i] = 0;
        }
    }
}

static size_t pca_json(nc_pixel_backend_t *b, char *out, size_t cap)
{
    pca_be_t *d = (pca_be_t *)b->ctx;
    if (out == NULL || cap == 0) {
        return 0;
    }
    return (size_t)snprintf(out, cap,
                            "\"kind\":\"pca\",\"boards\":%u,\"q\":%u,\"frames\":%lu,"
                            "\"done\":%lu,\"err\":%lu,\"drop\":%lu}",
                            (unsigned)d->n,
                            (unsigned)(d->q ? uxQueueMessagesWaiting(d->q) : 0),
                            (unsigned long)d->frames, (unsigned long)d->done,
                            (unsigned long)d->err, (unsigned long)d->drop);
}

// pca_w：write-only LED channel；逐塊 block write，唔等 reply。
static void pca_writer(void *arg)
{
    pca_be_t *d = (pca_be_t *)arg;
    for (uint8_t i = 0; i < d->n; i++) {
        const esp_err_t e = nc_pca9685_init(d->bus[i], d->addr[i], d->pwm_hz);
        if (e != ESP_OK) {
            d->err++;
            ESP_LOGW(TAG, "PCA init board %u @0x%02X failed: %s",
                     (unsigned)i, d->addr[i], esp_err_to_name(e));
            continue;
        }
        uint16_t neutral[NC_PCA9685_CHANNELS];
        for (int c = 0; c < NC_PCA9685_CHANNELS; c++) {
            neutral[c] = d->d_stay[i];
        }
        (void)nc_pca9685_write(d->bus[i], d->addr[i], neutral,
                               NC_PCA9685_CHANNELS);
    }
    pca_frame_t fr;
    for (;;) {
        if (xQueueReceive(d->q, &fr, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        for (uint8_t i = 0; i < fr.n && i < d->n; i++) {
            const pca_board_t *bd = &fr.b[i];
            const esp_err_t e = nc_pca9685_write(bd->bus, bd->addr, bd->duty, bd->ch);
            if (e != ESP_OK) {
                d->err++;
            }
        }
        d->done++;
    }
}

nc_pixel_backend_t *nc_px_backend_pca(const nc_px_pca_cfg_t *cfg)
{
    if (cfg == NULL || cfg->n == 0 || cfg->n > PCA_BOARDS_MAX) {
        return NULL;
    }
    memset(&s_be, 0, sizeof(s_be));
    s_be.n = cfg->n;
    for (uint8_t i = 0; i < cfg->n; i++) {
        s_be.bus[i] = cfg->bus[i];
        s_be.addr[i] = cfg->addr[i];
        s_be.ch[i] = (cfg->ch[i] == 0) ? NC_PCA9685_CHANNELS : cfg->ch[i];
        s_be.d_stay[i] = cfg->d_stay[i];
    }
    s_be.pwm_hz = (cfg->pwm_hz == 0) ? NC_PCA9685_PWM_HZ_DEFAULT : cfg->pwm_hz;
    s_be.slots = (cfg->slots == 0) ? 3 : cfg->slots;
    if (s_be.slots > NC_PX_MAX_LANES) {
        s_be.slots = NC_PX_MAX_LANES;
    }
    s_be.q = xQueueCreate(PCA_Q_DEPTH, sizeof(pca_frame_t));
    if (s_be.q == NULL) {
        return NULL;
    }
    if (xTaskCreatePinnedToCore(pca_writer, "pca_w", PCA_TASK_STACK, &s_be,
                                PCA_TASK_PRIO, &s_be.task, 0) != pdPASS) {
        return NULL;
    }
    s_be.be.name[0] = '\0';
    snprintf(s_be.be.name, sizeof(s_be.be.name), "%s", "pca");
    s_be.be.ctx = &s_be;
    s_be.be.lanes = 1;
    s_be.be.width = 0;
    s_be.be.acquire = pca_acquire;
    s_be.be.encode = pca_encode;
    s_be.be.submit = pca_submit;
    s_be.be.reclaim = pca_reclaim;
    s_be.be.json = pca_json;
    return &s_be.be;
}

#endif  // CONFIG_NETCORE_PIXEL
