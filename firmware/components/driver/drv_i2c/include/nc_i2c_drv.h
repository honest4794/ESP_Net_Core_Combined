// I2C master 驅動（2026-12-22）：hardware.json 的 I2C.list → 1 條 bus／item。
//
// 只管 bus 同基本 transaction；device 語義（PCA9685 等）由上面 driver 做。
// bus index = hardware.json I2C.list 的 index；腳位由 hardware 層提供。
//
// 全部 transaction 都係 synchronous：caller task 會 block 到 transfer 完。
// ESP-IDF i2c_master 用 interrupt＋semaphore 等，唔係 busy-wait；呢段時間
// caller task 唔佔 CPU，其他 task／idle 可以跑，但 caller 自己唔會做其他事。
// 例如 render_task 用嚟 submit PCA9685：block 時間 ≈ 線速 bytes×9/baud。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NC_I2C_DRV_MAX 3
#define NC_I2C_DRV_ASYNC_MAX 96

// Async 完成 callback：喺 I2C worker task context（唔係 ISR）執行；
// 可以 give semaphore／set flag，但唔好長時間阻塞。
typedef void (*nc_i2c_drv_async_cb_t)(void *ctx, esp_err_t err);

typedef struct {
    int      sda;
    int      scl;
    uint32_t freq_hz;
} nc_i2c_drv_cfg_t;

// 按 cfg[0..n-1] 安裝 bus；重複呼叫 = no-op。回 ESP_OK 至少一條成功。
esp_err_t nc_i2c_drv_install(const nc_i2c_drv_cfg_t *cfg, int n);
int       nc_i2c_drv_count(void);
bool      nc_i2c_drv_ready(int bus);

// 掃 0x08..0x77；addrs 最多寫 max 個，回傳找到數（n_found 可為 NULL）。
esp_err_t nc_i2c_drv_scan(int bus, uint8_t *addrs, int max, int *n_found);
esp_err_t nc_i2c_drv_probe(int bus, uint8_t addr);

// 基本 transaction。addr = 7-bit（0x08..0x77）；timeout 用內建 50 ms。
esp_err_t nc_i2c_drv_write(int bus, uint8_t addr, const uint8_t *data, size_t len);
esp_err_t nc_i2c_drv_read(int bus, uint8_t addr, uint8_t *data, size_t len);
// 任意 write-then-repeated-start-read（例如一些 sensor 的 multi-byte command）。
esp_err_t nc_i2c_drv_transmit_receive(int bus, uint8_t addr,
                                      const uint8_t *wdata, size_t wlen,
                                      uint8_t *rdata, size_t rlen);
// 寫／讀 register（先送 1 byte reg；PCA9685 這類 auto-increment 晶片用）。
esp_err_t nc_i2c_drv_write_reg(int bus, uint8_t addr, uint8_t reg,
                               const uint8_t *data, size_t len);
esp_err_t nc_i2c_drv_read_reg(int bus, uint8_t addr, uint8_t reg,
                              uint8_t *data, size_t len);
// 巴士卡死時 reset 控制器狀態（唔改 config／device handle）。
esp_err_t nc_i2c_drv_bus_reset(int bus);

// ── Async submit（non-blocking）：由 driver 內部 worker task 做實際 sync write ──
// 實作方式：張 data 複製入 queue（32 entries），render/task 即刻返回；worker 喺 core0 做
// blocking i2c_master_transmit；完成後喺 worker context 叫 cb(ctx, err)。
// 咁就唔使用 IDF 單一 async device callback（唔受「每 bus 只一個 async device」限制），
// buffer 亦由 driver 複製，caller 可以即刻重用；代價係一次 task switch。
// 回 ESP_OK = 已入隊；queue 滿回 ESP_ERR_TIMEOUT；len > 96 回 ESP_ERR_INVALID_ARG。
esp_err_t nc_i2c_drv_write_async(int bus, uint8_t addr,
                                 const uint8_t *data, size_t len,
                                 nc_i2c_drv_async_cb_t cb, void *ctx);
int  nc_i2c_drv_async_pending(void);   // 排隊中＋進行中嘅 async writes
bool nc_i2c_drv_async_idle(void);

#ifdef __cplusplus
}
#endif
