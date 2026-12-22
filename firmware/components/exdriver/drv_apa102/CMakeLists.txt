# exdriver/drv_apa102：APA102／WS2801 clocked（SPI 時脈式）protocol conversion。
# 共用 codec base 喺 sw/pixel/nc_pixel_codec.c；呢支只做 clocked 輸出。
idf_component_register(
    SRCS "nc_apa102_codec.c"
    PRIV_REQUIRES pixel
)
