// nc_apa102_codec.c — APA102／WS2801（SPI 時脈式）protocol conversion。
// 由 sw/pixel/nc_pixel_codec.c 共用 codec base 借 lane_px／dither／format table；
// 呢一支只做「每顆燈 → 位元樣本」嘅 clocked 輸出。
#include "nc_pixel_codec_priv.h"

#include <string.h>

uint32_t nc_px_codec_spi_frame(nc_pixel_codec_t *c, const uint8_t *rgbw, uint32_t px,
                               uint8_t *out, uint32_t cap)
{
    if (c == NULL || rgbw == NULL || out == NULL || !c->spec->clk) {
        return 0;
    }
    if (px > c->px) {
        px = c->px;
    }
    // 先寫「位元組緩衝」（頭部 + 每顆燈 + 尾巴），再展開成位。
    // SPI codec 的暫存：唔跟 NC_PX_MAX_LEDS（16,384 × 4 = 65 KB BSS 太重）。
    // SPI 只服務小鏈；超過就回 0（I80 走另一條路，唔受影響）。
    static uint8_t bytes[2048 * 4 + 16];
    const uint32_t head = c->spec->head_bytes;
    const uint32_t tail = c->spec->tail_bytes;
    const uint32_t lb = c->spec->lane_bytes;
    const uint32_t nbytes = head + px * lb + tail;
    if (nbytes == 0 || nbytes > sizeof(bytes)) {
        return 0;
    }
    if (cap < nbytes * 8u) {
        return 0;
    }
    memset(bytes, 0, nbytes);
    for (uint32_t i = 0; i < px; i++) {
        const uint32_t zone = (c->cfg.zone_px == 0) ? 0u : (i / c->cfg.zone_px);
        nc_px_codec_lane_px(c, rgbw + i * NC_PX_BPP, zone, bytes + head + i * lb);
    }
    uint32_t o = 0;
    for (uint32_t i = 0; i < nbytes; i++) {
        // SPI 預設 MSB first（WS2801：SDI 在 CKI 上升緣取樣；APA102 相同）
        for (int bit = 7; bit >= 0; bit--) {
            out[o++] = (uint8_t)((bytes[i] >> bit) & 1u);
        }
    }
    return o;
}
