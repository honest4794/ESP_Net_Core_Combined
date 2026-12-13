#include "nc_drv_usb.h"

#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#if CONFIG_TINYUSB_CDC_ENABLED
#include "tinyusb.h"
#include "tinyusb_cdc_acm.h"
#endif

// 2026-12-13：整個 itf_of 都要喺 CONFIG_TINYUSB_CDC_ENABLED 之下。
// 之前只有 body 有 guard，function 簽名仍然用 tinyusb_cdcacm_itf_t ——
// 一旦 board 層關掉 TinyUSB（CP-F 用 USB-Serial-JTAG，冇 OTG），個 type
// 就唔存在，編譯即刻爆（實測 error: unknown type name）。
#if CONFIG_TINYUSB_CDC_ENABLED
static tinyusb_cdcacm_itf_t itf_of(uint8_t itf)
{
#if CONFIG_TINYUSB_CDC_COUNT >= 2
    return (itf == 1) ? TINYUSB_CDC_ACM_1 : TINYUSB_CDC_ACM_0;
#else
    (void)itf;
    return TINYUSB_CDC_ACM_0;
#endif
}
#endif

size_t nc_usb_cdc_write(uint8_t itf, const uint8_t *data, size_t len)
{
#if CONFIG_TINYUSB_CDC_ENABLED
    return tinyusb_cdcacm_write_queue(itf_of(itf), data, len);
#else
    (void)itf; (void)data; (void)len;
    return 0;
#endif
}

bool nc_usb_cdc_flush(uint8_t itf, uint32_t timeout_ms)
{
#if CONFIG_TINYUSB_CDC_ENABLED
    return tinyusb_cdcacm_write_flush(itf_of(itf), pdMS_TO_TICKS(timeout_ms)) == ESP_OK;
#else
    (void)itf; (void)timeout_ms;
    return true;
#endif
}
