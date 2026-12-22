// nc_pixel_codec 內部結構（shared base／WS2812／APA102 driver 共用；唔係公開 ABI）。
#pragma once

#include "nc_pixel_core.h"

struct nc_pixel_codec {

    nc_px_codec_cfg_t         cfg;
    const nc_px_formatspec_t *spec;
    uint32_t                  px;
    uint32_t                  zones;
    uint32_t                  frame;
    uint8_t                   fast_ok;      // 8-bit／無抖動：直接 4→lane bytes
    uint8_t                   fast_map[4];  // 線材 byte → RGBW 通道
    uint8_t                   fast_lb;
    int32_t                   acc[NC_PX_CODEC_ZONES_MAX][4];
};