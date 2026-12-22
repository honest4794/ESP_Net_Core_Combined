# exdriver/drv_ws2812：WS2812／WS2812W／WS2815 zero-code（歸零碼）protocol conversion。
# 共用 codec base（format table／dither／lane order／codec object）喺 sw/pixel/nc_pixel_codec.c；
# 呢層只做 WS2812 系列 protocol；APA102／WS2801 喺 exdriver/drv_apa102。
# bench 要同時量 WS 與 APA 兩種 protocol，所以跟 drivers 留喺呢個 component。
idf_component_register(
    SRCS "nc_ws2812_codec.c" "nc_pixel_bench.c"
    PRIV_REQUIRES pixel drv_apa102 esp_timer heap
)
