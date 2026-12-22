# exdriver/drv_apa102：APA102／WS2801 嘅 clocked（SPI 時脈式）protocol conversion。
# 借 drv_ws2812 的共用 codec base；只做「每顆燈 → 位元樣本」。
idf_component_register(
    SRCS "nc_apa102_codec.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES drv_ws2812
)
target_include_directories(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../../sw/pixel/include")
