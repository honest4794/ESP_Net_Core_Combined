// nc_ws2812_codec.c — WS2812／WS2812W／WS2815 zero-code（歸零碼）protocol conversion。
//
// 共用 codec base（format table／dither／lane order／lane_px）喺 sw/pixel/nc_pixel_codec.c；
// 呢支只做 WS2812 系列：wave LUT、wave frame、I80 多 lane bus packing。
// APA102／WS2801 clocked conversion 喺 exdriver/drv_apa102。
#include "nc_pixel_codec_priv.h"

#include <stdlib.h>
#include <string.h>

// 8-bit 值 → 8 個 bit 的波形單元（bit_cells × 8 bytes）查表。
// 為什麼要共用：16 條 lane 各有 codec，如果每個 codec 一份 LUT，光表就 16×6 KB。
// 實務上同一塊板所有 lane 的波形設定一樣；設定一變就重建。
static uint8_t *s_wave_lut;
static uint32_t s_lut_bytes;     // 每個值的 bytes（= 8 × bit_cells）
static uint32_t s_lut_bc, s_lut_t0, s_lut_t1;
static uint8_t *s_pack_lut;      // 8-bit → packed 波形（LSB-first，ceil(8*bit_cells/8) bytes）
static uint32_t s_pack_bytes;

// 建立／重建共享 LUT（init 時做；熱路徑只讀）。
static void wave_lut_build(uint32_t bc, uint32_t t0h, uint32_t t1h)
{
    const uint32_t t_lo = (t0h == 0) ? 1u : (t0h >= bc ? bc - 1u : t0h);
    const uint32_t t_hi = (t1h <= t_lo) ? bc : (t1h >= bc ? bc : t1h);
    const uint32_t bytes = bc * 8u;
    if (s_wave_lut != NULL && s_lut_bc == bc && s_lut_t0 == t_lo && s_lut_t1 == t_hi) {
        return;                              // 同一個設定：重用
    }
    if (s_wave_lut != NULL) {
        free(s_wave_lut);
        s_wave_lut = NULL;
    }
    s_wave_lut = (uint8_t *)malloc(256u * bytes);
    if (s_wave_lut == NULL) {
        s_lut_bytes = 0;
        return;
    }
    s_lut_bytes = bytes;
    s_lut_bc = bc;
    s_lut_t0 = t_lo;
    s_lut_t1 = t_hi;
    const uint32_t pb = (bc * 8u + 7u) / 8u;
    if (s_pack_lut != NULL) {
        free(s_pack_lut);
        s_pack_lut = NULL;
    }
    s_pack_lut = (uint8_t *)calloc(256u, pb);
    s_pack_bytes = (s_pack_lut != NULL) ? pb : 0;
    if (s_pack_lut != NULL) {
        for (uint32_t v = 0; v < 256u; v++) {
            uint8_t *pk = s_pack_lut + v * pb;
            uint32_t u = 0;
            for (int bit = 7; bit >= 0; bit--) {
                const uint32_t hi = ((v >> bit) & 1u) ? t_hi : t_lo;
                for (uint32_t k = 0; k < bc; k++, u++) {
                    if (k < hi) {
                        pk[u >> 3] |= (uint8_t)(1u << (u & 7u));
                    }
                }
            }
        }
    }
    for (uint32_t v = 0; v < 256u; v++) {
        uint8_t *p = s_wave_lut + v * bytes;
        for (int bit = 7; bit >= 0; bit--) {
            const uint32_t hi = ((v >> bit) & 1u) ? t_hi : t_lo;
            for (uint32_t k = 0; k < bc; k++) {
                *p++ = (k < hi) ? 1u : 0u;
            }
        }
    }
}

// 線材位元組 → 時序單元（歸零碼），8-bit 一查表 memcpy。
static uint32_t wave_of(const nc_pixel_codec_t *c, const uint8_t *lane, uint32_t lane_bytes,
                        uint8_t *out, uint32_t cap)
{
    const nc_px_wave_cfg_t *w = &c->cfg.wave;
    const uint32_t bc = w->bit_cells;
    const uint32_t need = lane_bytes * 8u * bc;
    if (cap < need || bc == 0) {
        return 0;
    }
    const uint32_t bytes = bc * 8u;
    if (s_wave_lut == NULL || s_lut_bytes != bytes) {
        // 未 init 或 LUT 建不到：退回逐 bit（正確但慢）。
        const uint32_t bit_cells = bc;
        const uint32_t t_lo = (w->t0h == 0) ? 1u : (w->t0h >= bit_cells ? bit_cells - 1u : w->t0h);
        const uint32_t t_hi = (w->t1h <= t_lo) ? bit_cells : (w->t1h >= bit_cells ? bit_cells : w->t1h);
        uint32_t o = 0;
        for (uint32_t i = 0; i < lane_bytes; i++) {
            const uint8_t v = lane[i];
            for (int bit = 7; bit >= 0; bit--) {
                const uint32_t hi = ((v >> bit) & 1u) ? t_hi : t_lo;
                for (uint32_t k = 0; k < bit_cells; k++) {
                    out[o++] = (k < hi) ? 1u : 0u;
                }
            }
        }
        return o;
    }
    uint8_t *o = out;
    for (uint32_t i = 0; i < lane_bytes; i++) {
        memcpy(o, s_wave_lut + (uint32_t)lane[i] * bytes, bytes);
        o += bytes;
    }
    return need;
}

// 「和上一顆一模一樣」就抄：**這是關鍵的省工路徑**，但它必須先經過 dither_ch。
// 教訓（2026-11-18）：第一版用「R,G,B,W 一樣就跳過」—— 抖動是**有狀態**的，
// 跳過就等於凍結它的誤差回饋（長亮 / 長暗）。所以正確的順序是：
//   每顆都呼叫 lane_px（逐通道 dither_ch，誤差回饋照樣推進）→ 得到線材位元組 →
//   只有「線材位元組和上一顆完全相同」才複製那段樣式。
// dither_ch 對 bits=8 是零成本，bits=11/12 也只是幾次整數運算。
uint32_t nc_px_codec_wave_frame(nc_pixel_codec_t *c, const uint8_t *rgbw, uint32_t px,
                                uint8_t *out, uint32_t cap)
{
    if (c == NULL || rgbw == NULL || out == NULL || c->spec->clk) {
        return 0;
    }
    wave_lut_build(c->cfg.wave.bit_cells, c->cfg.wave.t0h, c->cfg.wave.t1h);
    const uint32_t total = nc_px_codec_total_units(c);
    if (cap < total) {
        return 0;
    }
    if (px > c->px) {
        px = c->px;
    }
    const uint32_t lb = c->spec->lane_bytes;
    uint8_t lane[4];
    uint32_t first_off = 0;
    uint32_t first_len = 0;
    uint8_t first_lane[4] = { 0, 0, 0, 0 };
    uint32_t o = 0;
    for (uint32_t i = 0; i < px; i++) {
        const uint32_t zone = (c->cfg.zone_px == 0) ? 0u : (i / c->cfg.zone_px);
        (void)nc_px_codec_lane_px(c, rgbw + i * NC_PX_BPP, zone, lane);
        // 全黑（GRB 全是 0）直接生成，不參與「和上一顆一樣就抄」的比對：
        // 全黑是 reset 的形狀（全拉低），抄它會把 reset 提前／複製到畫面中間。
        // 反過來說，只要 bit 串不是全 0，抄的是「上一顆的波形段」，那是安全且唯一的省工。
        bool dark = true;
        for (uint32_t k = 0; k < lb; k++) {
            if (lane[k] != 0) {
                dark = false;
                break;
            }
        }
        if (i > 0 && !dark && memcmp(lane, first_lane, lb) == 0) {
            memcpy(out + o, out + first_off, first_len);
            o += first_len;
            continue;
        }
        const uint32_t n = wave_of(c, lane, lb, out + o, cap - o);
        if (n == 0) {
            return 0;
        }
        memcpy(first_lane, lane, lb);
        first_off = o;
        first_len = n;
        o += n;
    }
    // reset：拉低（時序單元 = 0）
    memset(out + o, 0, total - o);
    return total;
}

uint32_t nc_px_codec_wave_frame_or(nc_pixel_codec_t *c, const uint8_t *rgbw, uint32_t px,
                                   uint8_t *out, uint32_t cap,
                                   uint32_t stride, uint32_t off, uint8_t shift)
{
    if (c == NULL || rgbw == NULL || out == NULL || c->spec->clk || stride == 0) {
        return 0;
    }
    wave_lut_build(c->cfg.wave.bit_cells, c->cfg.wave.t0h, c->cfg.wave.t1h);
    const uint32_t total = nc_px_codec_total_units(c);
    if (cap < total) {
        return 0;
    }
    if (px > c->px) {
        px = c->px;
    }
    uint8_t lane[4];
    const uint32_t lb = c->spec->lane_bytes;
    const uint32_t bytes = s_lut_bytes;          // 每個線材 byte 的 LUT 長度
    if (s_wave_lut == NULL || bytes == 0) {
        return 0;
    }
    uint32_t o = 0;
    for (uint32_t i = 0; i < px; i++) {
        const uint32_t zone = (c->cfg.zone_px == 0) ? 0u : (i / c->cfg.zone_px);
        (void)nc_px_codec_lane_px(c, rgbw + i * NC_PX_BPP, zone, lane);
        for (uint32_t b = 0; b < lb; b++) {
            const uint8_t *lut = s_wave_lut + (uint32_t)lane[b] * bytes;
            for (uint32_t k = 0; k < bytes; k++) {
                if (lut[k] != 0) {
                    out[(o + k) * stride + off] |= (uint8_t)(lut[k] << shift);
                }
            }
            o += bytes;
        }
    }
    return total;
}

uint32_t nc_px_codec_wave_pack(nc_pixel_codec_t *c, const uint8_t *rgbw, uint32_t px,
                               uint8_t *out, uint32_t cap)
{
    if (c == NULL || rgbw == NULL || out == NULL || c->spec->clk) {
        return 0;
    }
    wave_lut_build(c->cfg.wave.bit_cells, c->cfg.wave.t0h, c->cfg.wave.t1h);
    if (px > c->px) {
        px = c->px;
    }
    const uint32_t lb = c->spec->lane_bytes;
    const uint32_t pb = s_pack_bytes;
    if (s_pack_lut == NULL || pb == 0) {
        return 0;
    }
    const uint32_t need = px * lb * pb;
    if (cap < need) {
        return 0;
    }
    uint8_t *o = out;
    if (c->fast_ok) {
        // 專化熱路徑（WS2812/SK6812、8-bit、無抖動）：唔經 lane_px／色序迴圈。
        const uint8_t *map = c->fast_map;
        for (uint32_t i = 0; i < px; i++) {
            const uint8_t *src = rgbw + i * NC_PX_BPP;
            for (uint8_t b = 0; b < lb; b++) {
                memcpy(o, s_pack_lut + (uint32_t)src[map[b]] * pb, pb);
                o += pb;
            }
        }
        return need;
    }
    uint8_t lane[4];
    for (uint32_t i = 0; i < px; i++) {
        const uint32_t zone = (c->cfg.zone_px == 0) ? 0u : (i / c->cfg.zone_px);
        (void)nc_px_codec_lane_px(c, rgbw + i * NC_PX_BPP, zone, lane);
        for (uint32_t b = 0; b < lb; b++) {
            memcpy(o, s_pack_lut + (uint32_t)lane[b] * pb, pb);
            o += pb;
        }
    }
    return need;
}

// FastLED 式 spread LUT：nibble 的 bit j → 第 j 個 byte（值 0/1）。
static const uint32_t s_spread_nibble[16] = {
    0x00000000u, 0x00000001u, 0x00000100u, 0x00000101u,
    0x00010000u, 0x00010001u, 0x00010100u, 0x00010101u,
    0x01000000u, 0x01000001u, 0x01000100u, 0x01000101u,
    0x01010000u, 0x01010001u, 0x01010100u, 0x01010101u,
};

void nc_px_codec_pack_merge8(const uint8_t *lane[8], uint32_t packed_bytes,
                             uint8_t *out, uint32_t stride, uint32_t off)
{
    if (lane == NULL || out == NULL || stride == 0) {
        return;
    }
    for (uint32_t j = 0; j < packed_bytes; j++) {
        const uint32_t b0 = (lane[0] != NULL) ? lane[0][j] : 0u;
        const uint32_t b1 = (lane[1] != NULL) ? lane[1][j] : 0u;
        const uint32_t b2 = (lane[2] != NULL) ? lane[2][j] : 0u;
        const uint32_t b3 = (lane[3] != NULL) ? lane[3][j] : 0u;
        const uint32_t b4 = (lane[4] != NULL) ? lane[4][j] : 0u;
        const uint32_t b5 = (lane[5] != NULL) ? lane[5][j] : 0u;
        const uint32_t b6 = (lane[6] != NULL) ? lane[6][j] : 0u;
        const uint32_t b7 = (lane[7] != NULL) ? lane[7][j] : 0u;
        // 低 nibble（bit0..3）→ 4 個 output byte；高 nibble（bit4..7）→ 另外 4 個。
        const uint32_t lo = s_spread_nibble[b0 & 15u] | (s_spread_nibble[b1 & 15u] << 1)
                          | (s_spread_nibble[b2 & 15u] << 2) | (s_spread_nibble[b3 & 15u] << 3)
                          | (s_spread_nibble[b4 & 15u] << 4) | (s_spread_nibble[b5 & 15u] << 5)
                          | (s_spread_nibble[b6 & 15u] << 6) | (s_spread_nibble[b7 & 15u] << 7);
        const uint32_t hi = s_spread_nibble[b0 >> 4] | (s_spread_nibble[b1 >> 4] << 1)
                          | (s_spread_nibble[b2 >> 4] << 2) | (s_spread_nibble[b3 >> 4] << 3)
                          | (s_spread_nibble[b4 >> 4] << 4) | (s_spread_nibble[b5 >> 4] << 5)
                          | (s_spread_nibble[b6 >> 4] << 6) | (s_spread_nibble[b7 >> 4] << 7);
        uint8_t *dst = out + (j * 8u) * stride + off;
        dst[0 * stride] |= (uint8_t)lo;
        dst[1 * stride] |= (uint8_t)(lo >> 8);
        dst[2 * stride] |= (uint8_t)(lo >> 16);
        dst[3 * stride] |= (uint8_t)(lo >> 24);
        dst[4 * stride] |= (uint8_t)hi;
        dst[5 * stride] |= (uint8_t)(hi >> 8);
        dst[6 * stride] |= (uint8_t)(hi >> 16);
        dst[7 * stride] |= (uint8_t)(hi >> 24);
    }
}

// 同 pack_merge8，但用 **store** 覆蓋（唔用 OR）。
// 目的：16-bit 時第一組（lane 0–7）可以把整格寫死，之後的組才 OR，
// 這樣就唔需要每幀先 memset 整格（16×600 省 ~2–3.6 ms）。
void nc_px_codec_pack_merge8_store(const uint8_t *lane[8], uint32_t packed_bytes,
                                   uint8_t *out, uint32_t stride, uint32_t off)
{
    if (lane == NULL || out == NULL || stride == 0) {
        return;
    }
    for (uint32_t j = 0; j < packed_bytes; j++) {
        const uint32_t b0 = (lane[0] != NULL) ? lane[0][j] : 0u;
        const uint32_t b1 = (lane[1] != NULL) ? lane[1][j] : 0u;
        const uint32_t b2 = (lane[2] != NULL) ? lane[2][j] : 0u;
        const uint32_t b3 = (lane[3] != NULL) ? lane[3][j] : 0u;
        const uint32_t b4 = (lane[4] != NULL) ? lane[4][j] : 0u;
        const uint32_t b5 = (lane[5] != NULL) ? lane[5][j] : 0u;
        const uint32_t b6 = (lane[6] != NULL) ? lane[6][j] : 0u;
        const uint32_t b7 = (lane[7] != NULL) ? lane[7][j] : 0u;
        const uint32_t lo = s_spread_nibble[b0 & 15u] | (s_spread_nibble[b1 & 15u] << 1)
                          | (s_spread_nibble[b2 & 15u] << 2) | (s_spread_nibble[b3 & 15u] << 3)
                          | (s_spread_nibble[b4 & 15u] << 4) | (s_spread_nibble[b5 & 15u] << 5)
                          | (s_spread_nibble[b6 & 15u] << 6) | (s_spread_nibble[b7 & 15u] << 7);
        const uint32_t hi = s_spread_nibble[b0 >> 4] | (s_spread_nibble[b1 >> 4] << 1)
                          | (s_spread_nibble[b2 >> 4] << 2) | (s_spread_nibble[b3 >> 4] << 3)
                          | (s_spread_nibble[b4 >> 4] << 4) | (s_spread_nibble[b5 >> 4] << 5)
                          | (s_spread_nibble[b6 >> 4] << 6) | (s_spread_nibble[b7 >> 4] << 7);
        uint8_t *dst = out + (j * 8u) * stride + off;
        dst[0 * stride] = (uint8_t)lo;
        dst[1 * stride] = (uint8_t)(lo >> 8);
        dst[2 * stride] = (uint8_t)(lo >> 16);
        dst[3 * stride] = (uint8_t)(lo >> 24);
        dst[4 * stride] = (uint8_t)hi;
        dst[5 * stride] = (uint8_t)(hi >> 8);
        dst[6 * stride] = (uint8_t)(hi >> 16);
        dst[7 * stride] = (uint8_t)(hi >> 24);
    }
}

// 8×8 bit-matrix transpose（Hacker's Delight §7-3）：輸入 byte k = lane k 的 8 個 bit，
// 輸出 byte i 的 bit k = lane k 的 bit i。同 nc_px_codec_pack_merge8() 的規則一樣。
static inline uint64_t pack_bus_t8(uint64_t x)
{
    uint64_t t;
    t = (x ^ (x >> 7)) & 0x00AA00AA00AA00AAULL; x = x ^ t ^ (t << 7);
    t = (x ^ (x >> 14)) & 0x0000CCCC0000CCCCULL; x = x ^ t ^ (t << 14);
    t = (x ^ (x >> 28)) & 0x00000000F0F0F0F0ULL; x = x ^ t ^ (t << 28);
    return x;
}

// 每個 tick 一個 bus word：k < t_lo 全部 lane 高、t_lo..t_hi 只有 mask 的 lane 高。
static inline void pack_bus_emit(uint8_t *out, uint32_t *tick, uint32_t stride,
                                 uint16_t all, uint16_t mask,
                                 uint32_t t_lo, uint32_t t_hi, uint32_t bc)
{
    for (uint32_t k = 0; k < bc; k++) {
        const uint16_t w = (k < t_lo) ? all : ((k < t_hi) ? mask : 0u);
        if (stride == 2) {
            out[*tick * 2u] = (uint8_t)w;
            out[*tick * 2u + 1u] = (uint8_t)(w >> 8);
        } else {
            out[*tick] = (uint8_t)w;
        }
        (*tick)++;
    }
}

// 一次過「展開＋轉置」：見 header 的契約。核心係「每顆燈只掃一次」：
//   pixel → lanes 個 lane_px（含抖動）→ 每個線材 byte 做 8×8 轉置 → 逐 tick 寫 bus word。
// 舊路徑係「lane-major：16 × wave_pack 寫 172.8 KB 中間緩衝，再 merge8 讀返」；
// 呢度冇中間緩衝，輸出 buffer 只寫一次（86.4 KB），所以成本應該貼近記憶體下限。
uint32_t nc_px_codec_pack_bus(nc_pixel_codec_t *const codec[], const uint8_t *rgbw,
                              uint32_t px, uint8_t *out, uint32_t lanes, uint32_t bus_width)
{
    if (codec == NULL || rgbw == NULL || out == NULL || lanes == 0 || lanes > 16 ||
        (bus_width != 8 && bus_width != 16) || lanes > bus_width) {
        return 0;
    }
    nc_pixel_codec_t *c0 = codec[0];
    if (c0 == NULL || c0->spec->clk || px == 0 || px > c0->px) {
        return 0;
    }
    const uint32_t lb = c0->spec->lane_bytes;
    const uint32_t bc = c0->cfg.wave.bit_cells;
    if (lb == 0 || lb > 4 || bc == 0) {
        return 0;
    }
    // 所有 lane 共用同一份波形／格式（production 就是這樣）；唔同就明示失敗，
    // 唔好靜靜用 lane0 的時序去編其他 lane。
    for (uint32_t k = 1; k < lanes; k++) {
        if (codec[k] == NULL || codec[k]->spec != c0->spec ||
            codec[k]->cfg.wave.bit_cells != bc ||
            codec[k]->cfg.wave.t0h != c0->cfg.wave.t0h ||
            codec[k]->cfg.wave.t1h != c0->cfg.wave.t1h ||
            codec[k]->cfg.bits != c0->cfg.bits ||
            codec[k]->cfg.dither_mode != c0->cfg.dither_mode ||
            codec[k]->cfg.zone_px != c0->cfg.zone_px ||
            codec[k]->px != c0->px) {
            return 0;
        }
    }
    // 同 wave_lut_build() 的 clamp 完全一致（0 個 cell 當 1；1 位高電平至少 1 cell）。
    uint32_t t_lo = c0->cfg.wave.t0h;
    uint32_t t_hi = c0->cfg.wave.t1h;
    t_lo = (t_lo == 0) ? 1u : (t_lo >= bc ? bc - 1u : t_lo);
    t_hi = (t_hi <= t_lo) ? bc : (t_hi >= bc ? bc : t_hi);
    const uint32_t stride = (bus_width == 16) ? 2u : 1u;
    const uint16_t all = (uint16_t)((1u << lanes) - 1u);
    // production 的 16 條 lane 共用同一份 payload、同一份 codec 設定，而且預設
    // bits=8／dither=0 ⇒ lane_px() 對每條 lane 都回同一個 byte。呢個情況唔需要
    // 16 次 lane_px ＋ 轉置：編一次、把 mask 廣播成 all／0 就係逐 byte 一樣的輸出。
    // 有抖動（bits>8 或 mode!=0）就一定要逐 lane 推進，唔可以用廣播。
    const bool broadcast = (c0->cfg.bits == 8 && c0->cfg.dither_mode == 0);
    uint8_t lv[16][4];
    uint32_t tick = 0;
    for (uint32_t i = 0; i < px; i++) {
        const uint32_t zone = (c0->cfg.zone_px == 0) ? 0u : (i / c0->cfg.zone_px);
        if (broadcast) {
            (void)nc_px_codec_lane_px(c0, rgbw + i * NC_PX_BPP, zone, lv[0]);
            for (uint32_t ch = 0; ch < lb; ch++) {
                const uint8_t v = lv[0][ch];
                // s_pack_lut 是 MSB-first：先送 bit7，所以 b 由 7 數到 0。
                for (int b = 7; b >= 0; b--) {
                    const uint16_t m = (((v >> b) & 1u) != 0u) ? all : 0u;
                    pack_bus_emit(out, &tick, stride, all, m, t_lo, t_hi, bc);
                }
            }
            continue;
        }
        // 每條 lane 每顆只呼叫一次 lane_px（抖動狀態照樣逐顆推進）。
        for (uint32_t k = 0; k < lanes; k++) {
            (void)nc_px_codec_lane_px(codec[k], rgbw + i * NC_PX_BPP, zone, lv[k]);
        }
        for (uint32_t ch = 0; ch < lb; ch++) {
            uint64_t xl = 0, xh = 0;
            for (uint32_t k = 0; k < lanes; k++) {
                if (k < 8) {
                    xl |= (uint64_t)lv[k][ch] << (8u * k);
                } else {
                    xh |= (uint64_t)lv[k][ch] << (8u * (k - 8u));
                }
            }
            xl = pack_bus_t8(xl);
            xh = pack_bus_t8(xh);
            for (int b = 7; b >= 0; b--) {
                const uint32_t sh = (uint32_t)b * 8u;
                const uint16_t m = (uint16_t)(((xl >> sh) & 0xFFu) |
                                              (((xh >> sh) & 0xFFu) << 8));
                pack_bus_emit(out, &tick, stride, all, m, t_lo, t_hi, bc);
            }
        }
    }
    return tick;
}

// 逐線獨立來源（2026-11-28）：同 pack_bus 的「非廣播」路徑一樣逐 lane 推進，
// 但每條 lane 有自己的 pointer／剩餘 px；過咗自己 px 之後該 lane 出 0（reset）。
// 唔用 broadcast 快路徑：內容／長度唔同，一定要逐 lane。
static inline void pack_bus_emit_seg(uint8_t *out, uint32_t *tick, uint32_t stride,
                                     uint16_t active, uint16_t bits,
                                     uint32_t t_lo, uint32_t t_hi, uint32_t bc)
{
    for (uint32_t k = 0; k < bc; k++) {
        const uint16_t w = (k < t_lo) ? active : ((k < t_hi) ? bits : 0u);
        if (stride == 2) {
            out[*tick * 2u] = (uint8_t)w;
            out[*tick * 2u + 1u] = (uint8_t)(w >> 8);
        } else {
            out[*tick] = (uint8_t)w;
        }
        (*tick)++;
    }
}

__attribute__((optimize("O3")))
static uint32_t pack_bus_seg_impl(nc_pixel_codec_t *const codec[], const uint8_t *rgbw,
                                  const uint16_t *px_line, const uint32_t *off,
                                  uint32_t lanes, uint32_t max_px,
                                  uint8_t *out, uint32_t bus_width, bool mask_only,
                                  uint32_t px0, uint32_t px_cnt)
{
    if (codec == NULL || rgbw == NULL || px_line == NULL || off == NULL || out == NULL ||
        lanes == 0 || lanes > 16 || (bus_width != 8 && bus_width != 16) ||
        lanes > bus_width || max_px == 0) {
        return 0;
    }
    nc_pixel_codec_t *c0 = codec[0];
    if (px0 >= max_px) {
        return 0;
    }
    // 分段（chunk）：只編 [px0, px0+npx) 這一段，npx = 0 表示整幀。
    const uint32_t npx = (px_cnt == 0 || px_cnt > max_px - px0) ? (max_px - px0) : px_cnt;
    if (c0 == NULL || c0->spec->clk || c0->px < px0 + npx) {
        return 0;
    }
    const uint32_t lb = c0->spec->lane_bytes;
    const uint32_t bc = c0->cfg.wave.bit_cells;
    if (lb == 0 || lb > 4 || bc == 0) {
        return 0;
    }
    for (uint32_t k = 1; k < lanes; k++) {
        if (codec[k] == NULL || codec[k]->spec != c0->spec ||
            codec[k]->cfg.wave.bit_cells != bc ||
            codec[k]->cfg.wave.t0h != c0->cfg.wave.t0h ||
            codec[k]->cfg.wave.t1h != c0->cfg.wave.t1h ||
            codec[k]->cfg.bits != c0->cfg.bits ||
            codec[k]->cfg.dither_mode != c0->cfg.dither_mode ||
            codec[k]->cfg.zone_px != c0->cfg.zone_px) {
            return 0;
        }
    }
    uint32_t t_lo = c0->cfg.wave.t0h;
    uint32_t t_hi = c0->cfg.wave.t1h;
    t_lo = (t_lo == 0) ? 1u : (t_lo >= bc ? bc - 1u : t_lo);
    t_hi = (t_hi <= t_lo) ? bc : (t_hi >= bc ? bc : t_hi);
    const uint32_t stride = (bus_width == 16) ? 2u : 1u;
    const uint16_t all = (uint16_t)((1u << lanes) - 1u);
    const uint8_t *src[16];
    uint32_t left[16];
    uint8_t  need_zero[16];
    uint8_t  lv[16][4];
    // 快路徑：8-bit、無抖動、非時鐘燈（production 最常見）→ 直接由 RGBW 取線材 byte，
    // 唔使逐 pixel 經 lane_px()／lane_order()／dither 檢查。
    bool fast = (c0->fast_ok != 0 && c0->fast_lb == lb && lb <= 4);
    for (uint32_t k = 1; k < lanes && fast; k++) {
        fast = (codec[k]->fast_ok != 0 && codec[k]->fast_lb == lb);
    }
    const uint8_t *fmap = c0->fast_map;
    for (uint32_t k = 0; k < lanes; k++) {
        src[k] = rgbw + (size_t)(off[k] + px0) * NC_PX_BPP;
        left[k] = (px_line[k] > px0) ? (px_line[k] - px0) : 0u;
        if (left[k] > npx) {
            left[k] = npx;
        }
        need_zero[k] = 0;
        memset(lv[k], 0, sizeof(lv[k]));
    }
    // 最常見：16 條線 px 全部等於 max，而且 8-bit／無抖動（bench／預設 production）：
    // 冇 lane 結束／padding，active mask 固定 all；省掉 left／need_zero 分支。
    // 分段時看的是「這一段每條線都有 npx 顆」（left == npx），不是整幀等長。
    bool equal_px = true;
    for (uint32_t k = 0; k < lanes; k++) {
        if (left[k] != npx) {
            equal_px = false;
            break;
        }
    }
    if (fast && equal_px) {
        uint32_t tick2 = 0;
        const bool fast16 = (lanes == 16 && lb == 3 && bc == 3 && t_lo == 1 && t_hi == 2);
        if (fast16) {
            // 16 lane／3 通道／WS2812 的最熱路徑：一次過由 16 個 src 取 3 bytes，
            // 直接砌 3 組 64-bit lane word → 3 次 transpose → 每 bit 寫 3 words。
            const uint8_t m0 = fmap[0], m1 = fmap[1], m2 = fmap[2];
            uint16_t *o16 = (uint16_t *)out;
            for (uint32_t i = 0; i < npx; i++) {
                uint64_t l0 = 0, l1 = 0, l2 = 0, h0 = 0, h1 = 0, h2 = 0;
                for (uint32_t k = 0; k < 8; k++) {
                    const uint8_t *sp = src[k];
                    const uint32_t p4 = *(const uint32_t *)sp;   // RGBW 4 bytes，一次讀
                    const uint32_t sh = 8u * k;
                    l0 |= (uint64_t)((p4 >> (8u * m0)) & 0xFFu) << sh;
                    l1 |= (uint64_t)((p4 >> (8u * m1)) & 0xFFu) << sh;
                    l2 |= (uint64_t)((p4 >> (8u * m2)) & 0xFFu) << sh;
                    src[k] += NC_PX_BPP;
                }
                for (uint32_t k = 8; k < 16; k++) {
                    const uint8_t *sp = src[k];
                    const uint32_t p4 = *(const uint32_t *)sp;
                    const uint32_t sh = 8u * (k - 8u);
                    h0 |= (uint64_t)((p4 >> (8u * m0)) & 0xFFu) << sh;
                    h1 |= (uint64_t)((p4 >> (8u * m1)) & 0xFFu) << sh;
                    h2 |= (uint64_t)((p4 >> (8u * m2)) & 0xFFu) << sh;
                    src[k] += NC_PX_BPP;
                }
                l0 = pack_bus_t8(l0); h0 = pack_bus_t8(h0);
                l1 = pack_bus_t8(l1); h1 = pack_bus_t8(h1);
                l2 = pack_bus_t8(l2); h2 = pack_bus_t8(h2);
                // ★ 2026-12-02 修：線材係 **byte 序列**，唔係 bit 交錯。
                //   舊版（b4006e2 起的 16 lane 快路徑）在同一個 bit index 一次過寫齊
                //   3 個線材 byte（每組 9 個 word：byte0/byte1/byte2 各一個 cell），
                //   實際送出去就變成 G7 R7 B7 G6 R6 B6 … 交錯。WS2812 收到之後
                //   每個 byte 都係「三個通道的 bit 混在一起」→ 顏色全錯（單色 mode
                //   會變成另一隻暗暗的色），而且 3 個 byte 邊界一移位就更亂。
                //   正確次序：byte0 的 bit7..bit0 → byte1 的 bit7..bit0 → byte2 的…
                //   一共 3 × 8 個 cell ＝ 72 個 word／px（同 units 對得上）。
                const uint64_t lw[3] = { l0, l1, l2 };
                const uint64_t hw[3] = { h0, h1, h2 };
                for (uint32_t wb = 0; wb < 3u; wb++) {
                    for (int b = 7; b >= 0; b--) {
                        const uint32_t sh = (uint32_t)b * 8u;
                        const uint16_t m = (uint16_t)(((lw[wb] >> sh) & 0xFFu) |
                                                      (((hw[wb] >> sh) & 0xFFu) << 8));
                        o16[tick2 + 1u] = m;
                        if (!mask_only) {
                            o16[tick2] = all;
                            o16[tick2 + 2u] = 0;
                        }
                        tick2 += 3u;
                    }
                }
            }
            return tick2;
        }
        uint8_t lv2[16][4];
        for (uint32_t i = 0; i < npx; i++) {
            for (uint32_t k = 0; k < lanes; k++) {
                const uint8_t *sp = src[k];
                lv2[k][0] = sp[fmap[0]];
                lv2[k][1] = sp[fmap[1]];
                lv2[k][2] = (lb > 2) ? sp[fmap[2]] : 0;
                lv2[k][3] = (lb > 3) ? sp[fmap[3]] : 0;
                src[k] += NC_PX_BPP;
            }
            for (uint32_t ch = 0; ch < lb; ch++) {
                uint64_t xl = 0, xh = 0;
                for (uint32_t k = 0; k < lanes; k++) {
                    if (k < 8) {
                        xl |= (uint64_t)lv2[k][ch] << (8u * k);
                    } else {
                        xh |= (uint64_t)lv2[k][ch] << (8u * (k - 8u));
                    }
                }
                xl = pack_bus_t8(xl);
                xh = pack_bus_t8(xh);
                for (int b = 7; b >= 0; b--) {
                    const uint32_t sh = (uint32_t)b * 8u;
                    const uint16_t m = (uint16_t)(((xl >> sh) & 0xFFu) |
                                                  (((xh >> sh) & 0xFFu) << 8));
                    if (bc == 3 && t_lo == 1 && t_hi == 2) {
                        if (stride == 2) {
                            uint16_t *o = (uint16_t *)out;
                            o[tick2 + 1u] = m;
                            if (!mask_only) {
                                o[tick2] = all;
                                o[tick2 + 2u] = 0;
                            }
                            tick2 += 3u;
                        } else {
                            out[tick2 + 1u] = (uint8_t)m;
                            if (!mask_only) {
                                out[tick2] = (uint8_t)all;
                                out[tick2 + 2u] = 0;
                            }
                            tick2 += 3u;
                        }
                    } else {
                        pack_bus_emit_seg(out, &tick2, stride, all, m, t_lo, t_hi, bc);
                    }
                }
            }
        }
        return tick2;
    }

    uint32_t tick = 0;
    for (uint32_t i = 0; i < npx; i++) {
        const uint32_t zone = (c0->cfg.zone_px == 0) ? 0u : (i / c0->cfg.zone_px);
        uint16_t active = 0;
        for (uint32_t k = 0; k < lanes; k++) {
            if (left[k] > 0) {
                active |= (uint16_t)(1u << k);
                if (fast) {
                    const uint8_t *sp = src[k];
                    for (uint32_t b = 0; b < lb; b++) {
                        lv[k][b] = sp[fmap[b]];
                    }
                } else {
                    (void)nc_px_codec_lane_px(codec[k], src[k], zone, lv[k]);
                }
                src[k] += NC_PX_BPP;
                if (--left[k] == 0) {
                    need_zero[k] = 1;
                }
            } else if (need_zero[k] != 0) {
                memset(lv[k], 0, sizeof(lv[k]));
                need_zero[k] = 0;
            }
        }
        for (uint32_t ch = 0; ch < lb; ch++) {
            uint64_t xl = 0, xh = 0;
            for (uint32_t k = 0; k < lanes; k++) {
                if (k < 8) {
                    xl |= (uint64_t)lv[k][ch] << (8u * k);
                } else {
                    xh |= (uint64_t)lv[k][ch] << (8u * (k - 8u));
                }
            }
            xl = pack_bus_t8(xl);
            xh = pack_bus_t8(xh);
            for (int b = 7; b >= 0; b--) {
                const uint32_t sh = (uint32_t)b * 8u;
                const uint16_t m = (uint16_t)(((xl >> sh) & 0xFFu) |
                                              (((xh >> sh) & 0xFFu) << 8));
                if (bc == 3 && t_lo == 1 && t_hi == 2) {
                    // 最常見的 WS2812 波形：每個 bit = [active][bit mask][0]
                    if (stride == 2) {
                        uint16_t *o = (uint16_t *)out;
                        o[tick] = active;
                        o[tick + 1u] = m;
                        o[tick + 2u] = 0;
                        tick += 3u;
                    } else {
                        out[tick] = (uint8_t)active;
                        out[tick + 1u] = (uint8_t)m;
                        out[tick + 2u] = 0;
                        tick += 3u;
                    }
                } else {
                    pack_bus_emit_seg(out, &tick, stride, active, m, t_lo, t_hi, bc);
                }
            }
        }
    }
    return tick;
}

uint32_t nc_px_codec_pack_bus_seg(nc_pixel_codec_t *const codec[], const uint8_t *rgbw,
                                  const uint16_t *px_line, const uint32_t *off,
                                  uint32_t lanes, uint32_t max_px,
                                  uint8_t *out, uint32_t bus_width)
{
    return pack_bus_seg_impl(codec, rgbw, px_line, off, lanes, max_px, out,
                             bus_width, false, 0, 0);
}

uint32_t nc_px_codec_pack_bus_seg_mask(nc_pixel_codec_t *const codec[], const uint8_t *rgbw,
                                       const uint16_t *px_line, const uint32_t *off,
                                       uint32_t lanes, uint32_t max_px,
                                       uint8_t *out, uint32_t bus_width)
{
    return pack_bus_seg_impl(codec, rgbw, px_line, off, lanes, max_px, out,
                             bus_width, true, 0, 0);
}

// 分段（chunk）版：只編 [px0, px0+px_cnt) 這一段，輸出由 out[0] 開始。
// 用途：DMA 槽細到放得落 internal RAM（16×600 的 86,800 B 大槽寫入只有
// 14.5 MB/s，實測 6 ms／幀，見 docs/00_pm/status.md §7.546），
// 拆成 N 段之後每段槽都寫 internal，寫入成本變幾十 µs。
uint32_t nc_px_codec_pack_bus_seg_mask_range(nc_pixel_codec_t *const codec[],
                                             const uint8_t *rgbw,
                                             const uint16_t *px_line, const uint32_t *off,
                                             uint32_t lanes, uint32_t max_px,
                                             uint8_t *out, uint32_t bus_width,
                                             uint32_t px0, uint32_t px_cnt)
{
    return pack_bus_seg_impl(codec, rgbw, px_line, off, lanes, max_px, out,
                             bus_width, true, px0, px_cnt);
}
