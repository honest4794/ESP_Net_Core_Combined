// host test 樁：畀 pixel I80 adapter 行 acquire → encode → submit → reclaim。
// 唔係硬件模擬器；只記錄提交、回報完成，讓測試檢查 ring 有冇還格。
#include <string.h>

#include "nc_hw.h"
#include "nc_i80_drv.h"
#include "nc_render.h"

// render_task 的 starvation 計數（host 測試唔行 render_task）。I80 adapter
// 遇到環冇新格／DMA 槽滿會叫呢個；測試只關心 ring release。
void nc_render_stat_starve(int why) { (void)why; }

static nc_i80_drv_cfg_t s_cfg;
static uint8_t s_slot[8192];
static uint32_t s_slot_bytes;
static bool s_installed;
static uint32_t s_submitted;

bool nc_hw_reserved(int pin) { (void)pin; return false; }
esp_err_t nc_hw_claim(int pin, const char *owner, const char *label, uint32_t flags)
{
    (void)pin;
    (void)owner;
    (void)label;
    (void)flags;
    return ESP_OK;
}

esp_err_t nc_i80_drv_install(const nc_i80_drv_cfg_t *cfg)
{
    s_cfg = *cfg;
    s_slot_bytes = cfg->slot_bytes;
    s_submitted = 0;
    s_installed = true;
    return ESP_OK;
}

void nc_i80_drv_uninstall(void) { s_installed = false; }
int nc_i80_drv_slots(void) { return NC_I80_DRV_SLOTS_MAX; }
uint32_t nc_i80_drv_slot_bytes(void) { return s_slot_bytes; }
uint8_t *nc_i80_drv_slot_buf(int slot) { (void)slot; return s_installed ? s_slot : NULL; }
bool nc_i80_drv_submit_cmd(int slot, int lcd_cmd, size_t bytes)
{
    (void)slot;
    (void)lcd_cmd;
    (void)bytes;
    if (!s_installed || s_slot_bytes > sizeof(s_slot)) {
        return false;
    }
    s_submitted++;
    return true;
}
bool nc_i80_drv_tx_param(int lcd_cmd, const void *params, size_t n)
{
    (void)lcd_cmd;
    (void)params;
    (void)n;
    return s_installed;
}
bool nc_i80_drv_slot_done(int slot) { (void)slot; return s_installed; }
uint32_t nc_i80_drv_submitted(void) { return s_submitted; }
uint32_t nc_i80_drv_done_count(void) { return s_submitted; }
uint32_t nc_i80_drv_fail(void) { return 0; }
uint32_t nc_i80_drv_inflight(void) { return 0; }
uint32_t nc_i80_drv_pclk(void) { return s_cfg.pclk_hz; }
uint32_t nc_i80_drv_underrun(void) { return 0; }
