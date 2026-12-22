// PCA9685 16ch × 12-bit PWM（write-only LED output path）。
//
// 呢個 driver 只做 PCA9685 暫存器語義；I2C bus 由 drv_i2c 提供。
// LED 播放唔需要讀 reply：寫完即算，錯誤由 caller 計數；需要 reply 的
// scan／read 走 drv_i2c 控制通道，唔好放入 render_task。
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NC_PCA9685_CHANNELS 16
#define NC_PCA9685_PWM_HZ_DEFAULT 1000

// 12-bit duty → PCA9685 LEDn_ON_L..OFF_H 4 bytes（0=Full OFF、4095=Full ON）。
void    nc_pca9685_put_duty(uint8_t out[4], uint16_t duty12);
// PWM 頻率 → PRESCALE（0xFE），1..255；25 MHz oscillator。
uint8_t nc_pca9685_prescale(uint16_t pwm_hz);

// MODE1 0x31 → PRESCALE → MODE1 0xA1；init 完寫入 d_stay 可由 caller 做。
esp_err_t nc_pca9685_init(int bus, uint8_t addr, uint16_t pwm_hz);

// Block write：一次 address + reg 0x06 + nch×4 bytes（auto-increment）。
// 16ch → 65 data bytes＋address = 66 wire bytes；nch 1..16。
// 呢個係 sync（init／control／UI 用）；LED playback 用 build_block＋async submit。
esp_err_t nc_pca9685_write(int bus, uint8_t addr,
                           const uint16_t *duty12, uint8_t nch);

// 只砌 buffer（唔做 I2C）：out[0]=0x06、之後 nch×4；回傳長度 1+4*nch。
// 給 async submit 用（caller 自己交去 nc_i2c_drv_write_async）。
size_t nc_pca9685_build_block(uint8_t *out, size_t cap,
                              const uint16_t *duty12, uint8_t nch);

// 單 channel 4 bytes（UI 手動控制／control channel 用）。
esp_err_t nc_pca9685_set_channel(int bus, uint8_t addr,
                                 uint8_t ch, uint16_t duty12);

#ifdef __cplusplus
}
#endif
