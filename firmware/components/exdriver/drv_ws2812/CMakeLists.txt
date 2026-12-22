# exdriver/drv_ws2812：WS2812／WS2812W／WS2815 嘅 zero-code（歸零碼）protocol
# conversion；亦放共用 LED codec base（format table、dither、lane order）。
# APA102／WS2801 嘅 clocked protocol 喺 exdriver/drv_apa102。
idf_component_register(
    SRCS "nc_pixel_encode.c"
    INCLUDE_DIRS "include"
)
# nc_pixel_core.h 係 pixel 的公開契約 header；呢層唔依賴 pixel task／ring，
# 只 include 它的型別／API 宣告（避免 pixel→drv 再由 drv→pixel 的循環）。
target_include_directories(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../../sw/pixel/include")
