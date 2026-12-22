// nc_pixel_backend_pca.c — LED_PCA9685 → render_task 內的 pca backend。
//
// 2026-12-22 用家更正：render_task 必須掌握所有渲染流程（LED/LCD）。PCA LED
// 係 render_task 一條 lane：acquire→encode(W→12-bit)→submit→reclaim 全部喺
// render_task；唔另開「渲染 task」。
//
// 只有 **I2C 線速傳輸** 係 async：submit 逐塊 call `nc_i2c_drv_write_async()`
// （driver 內部 i2c_w 做 sync IDF call；data copy 入 queue，render_task 即刻
// 返回）。i2c_w 係 transport（好似 DMA engine），唔係渲染 owner；完成
// callback 只 update done/err 計數。要 reply 嘅 I2C（scan／read sensor）用
// 另一條 channel／其他 task 管理，唔會入 render_task。
#include <sdkconfig.h>

#if CONFIG_NETCORE_PIXEL

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "nc_i2c_drv.h"
#include "nc_pca9685.h"
#include "nc_render.h"

static const char *TAG = "px_pca";

#define PCA_BOARDS_MAX 16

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
    volatile uint32_t frames, done, err, drop;
} pca_be_t;

static pca_be_t s_be;

// i2c_w task context callback：一塊板 async write 完。
static void pca_done_cb(void *ctx, esp_err_t err)
{
    pca_be_t *d = (pca_be_t *)ctx;
    if (err != ESP_OK) {
        d->err++;
        ESP_LOGW(TAG, "PCA async write failed: %s", esp_err_to_name(err));
    } else {
        d->done++;
    }
}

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
            *px = (d->be.ring != NULL) ? nc_px_ring_px(d->be.ring) : 0;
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
    // render_task 只 submit；async write copy buffer→queue，唔等 I2C。
    for (uint8_t i = 0; i < d->n; i++) {
        const pca_board_t *bd = &d->enc.b[i];
        uint8_t buf[1 + NC_PCA9685_CHANNELS * 4];
        const size_t n = nc_pca9685_build_block(buf, sizeof(buf), bd->duty, bd->ch);
        if (n == 0) {
            d->drop++;
            continue;
        }
        const esp_err_t e = nc_i2c_drv_write_async(bd->bus, bd->addr, buf, n,
                                                   pca_done_cb, d);
        if (e == ESP_OK) {
            d->frames++;
        } else {
            d->drop++;               // queue full / invalid：計數，唔阻塞 render_task
        }
    }
    d->sent[slot] = 1;               // data 已 copy 入 async queue；reclaim 可即還 ring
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
                            "\"kind\":\"pca\",\"boards\":%u,\"pending\":%d,"
                            "\"frames\":%lu,\"done\":%lu,\"err\":%lu,\"drop\":%lu}",
                            (unsigned)d->n, nc_i2c_drv_async_pending(),
                            (unsigned long)d->frames, (unsigned long)d->done,
                            (unsigned long)d->err, (unsigned long)d->drop);
}

nc_pixel_backend_t *nc_px_backend_pca(const nc_px_pca_cfg_t *cfg)
{
    if (cfg == NULL || cfg->n == 0 || cfg->n > PCA_BOARDS_MAX) {
        return NULL;
    }
    memset(&s_be, 0, sizeof(s_be));
    s_be.n = cfg->n;
    s_be.pwm_hz = (cfg->pwm_hz == 0) ? NC_PCA9685_PWM_HZ_DEFAULT : cfg->pwm_hz;
    s_be.slots = (cfg->slots == 0) ? 3 : cfg->slots;
    if (s_be.slots > NC_PX_MAX_LANES) {
        s_be.slots = NC_PX_MAX_LANES;
    }
    for (uint8_t i = 0; i < cfg->n; i++) {
        s_be.bus[i] = cfg->bus[i];
        s_be.addr[i] = cfg->addr[i];
        s_be.ch[i] = (cfg->ch[i] == 0) ? NC_PCA9685_CHANNELS : cfg->ch[i];
        s_be.d_stay[i] = cfg->d_stay[i];
        // 一次性 init（boot／on_start，唔係 frame path）；失敗只計 err，frame 照試。
        const esp_err_t e = nc_pca9685_init(s_be.bus[i], s_be.addr[i], s_be.pwm_hz);
        if (e != ESP_OK) {
            s_be.err++;
            ESP_LOGW(TAG, "PCA init board %u @0x%02X failed: %s",
                     (unsigned)i, s_be.addr[i], esp_err_to_name(e));
            continue;
        }
        uint16_t neutral[NC_PCA9685_CHANNELS];
        for (int c = 0; c < NC_PCA9685_CHANNELS; c++) {
            neutral[c] = s_be.d_stay[i];
        }
        const esp_err_t we = nc_pca9685_write(s_be.bus[i], s_be.addr[i], neutral,
                                              NC_PCA9685_CHANNELS);
        if (we != ESP_OK) {
            s_be.err++;
        }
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
