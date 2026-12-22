// host test 用 I80 driver 樁（只畀 pixel I80 adapter 回歸用；真正 driver 喺
// firmware/components/driver/drv_i80/include/nc_i80_drv.h）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define NC_I80_DRV_SLOTS_MAX 3

typedef struct {
    const int *pins;
    const int *lane_pins;
    uint8_t    lanes;
    int        wr_pin;
    int        dc_pin;
    int        cs_pin;
    bool       cs_active_high;
    uint8_t    cmd_bits;
    uint8_t    dc_idle_level;
    uint8_t    dc_cmd_level;
    uint8_t    dc_dummy_level;
    uint8_t    dc_data_level;
    uint32_t   pclk_hz;
    uint32_t   slot_bytes;
    uint8_t    slots;
    uint8_t    bus_width;
} nc_i80_drv_cfg_t;

esp_err_t nc_i80_drv_install(const nc_i80_drv_cfg_t *cfg);
void      nc_i80_drv_uninstall(void);
int       nc_i80_drv_slots(void);
uint32_t  nc_i80_drv_slot_bytes(void);
uint8_t  *nc_i80_drv_slot_buf(int slot);
bool      nc_i80_drv_submit_cmd(int slot, int lcd_cmd, size_t bytes);
bool      nc_i80_drv_tx_param(int lcd_cmd, const void *params, size_t n);
bool      nc_i80_drv_slot_done(int slot);
uint32_t  nc_i80_drv_submitted(void);
uint32_t  nc_i80_drv_done_count(void);
uint32_t  nc_i80_drv_fail(void);
uint32_t  nc_i80_drv_inflight(void);
uint32_t  nc_i80_drv_pclk(void);
uint32_t  nc_i80_drv_underrun(void);
