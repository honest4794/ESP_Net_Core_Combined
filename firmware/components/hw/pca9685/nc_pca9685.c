// nc_pca9685.c — PCA9685 register 編碼＋同步交易（實際送出由 writer task／UI 呼叫）。
#include "nc_pca9685.h"

#include <string.h>

#ifndef NC_PCA9685_HOST_TEST
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nc_i2c_drv.h"
#endif

void nc_pca9685_put_duty(uint8_t out[4], uint16_t duty12)
{
    if (out == NULL) {
        return;
    }
    if (duty12 > 4095u) {
        duty12 = 4095u;
    }
    if (duty12 == 0u) {
        out[0] = 0; out[1] = 0; out[2] = 0; out[3] = 0x10;   // Full OFF
    } else if (duty12 >= 4095u) {
        out[0] = 0; out[1] = 0x10; out[2] = 0; out[3] = 0;   // Full ON
    } else {
        out[0] = 0; out[1] = 0;
        out[2] = (uint8_t)(duty12 & 0xFFu);
        out[3] = (uint8_t)((duty12 >> 8) & 0x0Fu);
    }
}

uint8_t nc_pca9685_prescale(uint16_t pwm_hz)
{
    if (pwm_hz == 0) {
        pwm_hz = NC_PCA9685_PWM_HZ_DEFAULT;
    }
    // datasheet: prescale = round(25MHz / (4096 × freq)) - 1
    double v = 25000000.0 / (4096.0 * (double)pwm_hz);
    long p = (long)(v + 0.5) - 1;
    if (p < 1) {
        p = 1;
    }
    if (p > 255) {
        p = 255;
    }
    return (uint8_t)p;
}

#ifndef NC_PCA9685_HOST_TEST

esp_err_t nc_pca9685_init(int bus, uint8_t addr, uint16_t pwm_hz)
{
    const uint8_t prescale = nc_pca9685_prescale(pwm_hz);
    // 同舊 mpy：SLEEP|AI|ALLCALL → PRESCALE → RESTART|AI|ALLCALL。
    // 保留 AI（auto-increment）係 block write 64B 嘅前提；ALLCALL 保留無害。
    uint8_t mode = 0x31;
    esp_err_t e = nc_i2c_drv_write_reg(bus, addr, 0x00, &mode, 1);
    if (e != ESP_OK) {
        return e;
    }
    e = nc_i2c_drv_write_reg(bus, addr, 0xFE, &prescale, 1);
    if (e != ESP_OK) {
        return e;
    }
    mode = 0xA1;
    e = nc_i2c_drv_write_reg(bus, addr, 0x00, &mode, 1);
    if (e == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(1));    // oscillator wake-up（≥500µs）
    }
    return e;
}

esp_err_t nc_pca9685_write(int bus, uint8_t addr,
                           const uint16_t *duty12, uint8_t nch)
{
    if (duty12 == NULL || nch == 0 || nch > NC_PCA9685_CHANNELS) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t buf[1 + NC_PCA9685_CHANNELS * 4];
    const size_t n = nc_pca9685_build_block(buf, sizeof(buf), duty12, nch);
    if (n == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    return nc_i2c_drv_write(bus, addr, buf, n);
}

esp_err_t nc_pca9685_set_channel(int bus, uint8_t addr,
                                 uint8_t ch, uint16_t duty12)
{
    if (ch >= NC_PCA9685_CHANNELS) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t b[4];
    nc_pca9685_put_duty(b, duty12);
    return nc_i2c_drv_write_reg(bus, addr, (uint8_t)(0x06u + ch * 4u), b, 4);
}

#endif  // NC_PCA9685_HOST_TEST

size_t nc_pca9685_build_block(uint8_t *out, size_t cap,
                              const uint16_t *duty12, uint8_t nch)
{
    if (out == NULL || duty12 == NULL || nch == 0 || nch > NC_PCA9685_CHANNELS) {
        return 0;
    }
    const size_t need = 1u + (size_t)nch * 4u;
    if (cap < need) {
        return 0;
    }
    out[0] = 0x06;                  // LED0_ON_L（auto-increment）
    for (uint8_t i = 0; i < nch; i++) {
        nc_pca9685_put_duty(&out[1 + (size_t)i * 4], duty12[i]);
    }
    return need;
}
