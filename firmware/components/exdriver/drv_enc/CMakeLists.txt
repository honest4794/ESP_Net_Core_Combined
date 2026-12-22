# drv_enc：旋轉編碼器（A/B 正交；PCNT 硬件解碼＋軟件輪詢 fallback）＋
# confirm／back 按鈕。只管 GPIO／PCNT；UI 事件映射留 lvgl_task。
idf_component_register(
    SRCS "nc_enc_drv.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_gpio esp_driver_pcnt log
)
