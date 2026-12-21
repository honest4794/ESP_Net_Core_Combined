# drv_i80：I80（LCD_CAM 8080 並口）＋ GDMA。
#
# 只管硬體：腳位、PCLK、DMA 槽、完成回呼。唔知道像素／燈／環／任務。
# 腳位 claim 與保留腳政策留在上層（task adapter），所以呢個 component 唔依賴 sys/hw。
#
# 2026-12-22：esp_lcd 路已移除（用家決議：完全離開 esp_lcd）→ 只有自家直驅版。
# nc_i80_drv_direct.c：直接寫 LCD_CAM（LL＋AHB GDMA），只 route 真正用到的 lane。
idf_component_register(
    SRCS "nc_i80_drv_direct.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_gpio esp_driver_dma esp_hal_lcd esp_mm
                   esp_hw_support soc hal esp_rom heap log esp_timer
)
