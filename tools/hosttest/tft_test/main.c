// tft_test — 驗「TFT class 唔綁 SPI」：用 mock bus／mock HAL 跑完整 init＋draw，
// 逐條核對 descriptor 驅動出嚟嘅 panel 命令（唔需要真機）。
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nc_tft.h"
#include "nc_tft_bus.h"
#include "tft_cache.h"

// ── HAL stub 帳面（hals.c）──
extern int g_gpio_level[64];
extern int g_gpio_sets;
extern uint32_t g_delay_ms_total;
extern uint32_t g_ledc_duty;
extern int g_ledc_timer_cfg;
extern int g_ledc_channel_cfg;

// ── mock bus：記錄所有 cmd／pixels，模擬任何總線（SPI／I80 都係呢個契約）──
#define REC_MAX 256
typedef enum { REC_CMD = 0, REC_PIXELS } rec_kind_t;
typedef struct {
    rec_kind_t kind;
    uint8_t    cmd;
    uint8_t    data[16];
    uint8_t    n;
    size_t     bytes;
    uint8_t    px[32];
} rec_t;

static rec_t s_rec[REC_MAX];
static int    s_nrec;
static uint8_t s_mock_lanes = 1;
static bool    s_mock_dc = true;

static esp_err_t mock_cmd(void *ctx, uint8_t cmd, const uint8_t *param, size_t n)
{
    (void)ctx;
    if (s_nrec >= REC_MAX || n > sizeof(s_rec[0].data)) {
        return ESP_ERR_NO_MEM;
    }
    rec_t *r = &s_rec[s_nrec++];
    memset(r, 0, sizeof(*r));
    r->kind = REC_CMD;
    r->cmd = cmd;
    r->n = (uint8_t)n;
    if (param != NULL) {
        memcpy(r->data, param, n);
    }
    return ESP_OK;
}

static esp_err_t mock_pixels(void *ctx, uint8_t ramwr_cmd, const void *buf, size_t bytes)
{
    (void)ctx;
    if (s_nrec >= REC_MAX) {
        return ESP_ERR_NO_MEM;
    }
    rec_t *r = &s_rec[s_nrec++];
    memset(r, 0, sizeof(*r));
    r->kind = REC_PIXELS;
    r->cmd = ramwr_cmd;
    r->bytes = bytes;
    const size_t take = bytes < sizeof(r->px) ? bytes : sizeof(r->px);
    memcpy(r->px, buf, take);
    return ESP_OK;
}

static uint8_t mock_lanes(void *ctx) { (void)ctx; return s_mock_lanes; }
static bool    mock_dc(void *ctx)    { (void)ctx; return s_mock_dc; }

static nc_tft_bus_ops_t make_ops(nc_tft_bus_kind_t kind)
{
    nc_tft_bus_ops_t o;
    memset(&o, 0, sizeof(o));
    o.name = (kind == NC_TFT_LINK_I80) ? "mock-i80" : "mock-spi";
    o.kind = kind;                // renderer 只睇 kind／lanes／dc，唔睇邊條總線
    o.ctx = NULL;
    o.cmd = mock_cmd;
    o.write_pixels = mock_pixels;
    o.lanes = mock_lanes;
    o.has_dc = mock_dc;
    return o;
}

static void reset(void)
{
    s_nrec = 0;
    g_gpio_sets = 0;
    g_delay_ms_total = 0;
    memset(g_gpio_level, 0, sizeof(g_gpio_level));
    memset(s_rec, 0, sizeof(s_rec));
}

static esp_err_t submit_frame(int x, int y, int w, int h, uint8_t fmt, const void *px)
{
    nc_tft_frame_t f = {
        .pixels = px, .x = (uint16_t)x, .y = (uint16_t)y,
        .w = (uint16_t)w, .h = (uint16_t)h, .format = fmt,
    };
    return nc_tft_submit(&f);
}

static const rec_t *find_cmd(uint8_t cmd)
{
    for (int i = 0; i < s_nrec; i++) {
        if (s_rec[i].kind == REC_CMD && s_rec[i].cmd == cmd) {
            return &s_rec[i];
        }
    }
    return NULL;
}

static const rec_t *find_pixels(void)
{
    for (int i = 0; i < s_nrec; i++) {
        if (s_rec[i].kind == REC_PIXELS) {
            return &s_rec[i];
        }
    }
    return NULL;
}

static const rec_t *find_last_cmd(uint8_t cmd)
{
    for (int i = s_nrec - 1; i >= 0; i--) {
        if (s_rec[i].kind == REC_CMD && s_rec[i].cmd == cmd) {
            return &s_rec[i];
        }
    }
    return NULL;
}

static int count_cmd(uint8_t cmd)
{
    int n = 0;
    for (int i = 0; i < s_nrec; i++) {
        if (s_rec[i].kind == REC_CMD && s_rec[i].cmd == cmd) {
            n++;
        }
    }
    return n;
}

static int index_cmd(uint8_t cmd)
{
    for (int i = 0; i < s_nrec; i++) {
        if (s_rec[i].kind == REC_CMD && s_rec[i].cmd == cmd) {
            return i;
        }
    }
    return -1;
}


// ── 測試框架 ──
static int checks, fails;
static void ok(const char *name, int cond)
{
    checks++;
    if (cond) {
        printf("  PASS %s\n", name);
    } else {
        printf("  FAIL %s\n", name);
        fails++;
    }
}

static esp_err_t install_panel(nc_tft_bus_kind_t kind, const char *panel_id,
                               uint8_t lanes, bool dc, int8_t rot, int8_t color,
                               int8_t inv, int8_t variant)
{
    static nc_tft_bus_ops_t ops;
    ops = make_ops(kind);
    s_mock_lanes = lanes;
    s_mock_dc = dc;
    nc_tft_install_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.panel_id = panel_id;
    cfg.bus = &ops;
    cfg.pin_rst = 13;
    cfg.pin_bl = 10;
    cfg.rotation = rot;
    cfg.color_order = color;
    cfg.invert = inv;
    cfg.init_variant = variant;
    return nc_tft_install(&cfg);
}

static esp_err_t install(uint8_t lanes, bool dc, int8_t rot, int8_t color, int8_t inv,
                         int8_t variant)
{
    return install_panel(NC_TFT_LINK_SPI, "ST7789", lanes, dc, rot, color, inv, variant);
}

static void test_install_and_init(void)
{
    printf("· install／init（ST7789 descriptor；mock SPI 1-lane）\n");
    reset();
    ok("install OK", install(1, true, -1, -1, -1, -1) == ESP_OK);
    ok("panel id", strcmp(nc_tft_panel_id(), "ST7789") == 0);
    ok("descriptor 來源 cache（loader 只讀 cache）", strcmp(nc_tft_panel_src(), "cache") == 0);
    ok("view 320×240（rotation 90）", nc_tft_view_width() == 320 &&
                                      nc_tft_view_height() == 240);
    ok("madctl=0x60", nc_tft_madctl() == 0x60);
    ok("fmt=RGB565_BE", nc_tft_color_format() == NC_TFT_FMT_RGB565_BE);
    ok("qspi=false", !nc_tft_qspi());

    ok("init OK", nc_tft_init() == ESP_OK);
    ok("有 SLPIT 0x11", find_cmd(0x11) != NULL);
    const rec_t *mad = find_cmd(0x36);
    ok("MADCTL 0x36=0x60", mad != NULL && mad->n == 1 && mad->data[0] == 0x60);
    const rec_t *col = find_cmd(0x3A);
    ok("COLMOD 0x3A=0x55", col != NULL && col->n == 1 && col->data[0] == 0x55);
    ok("inversion 0x21（invert=0 → inv_off? 錯就要睇）", find_cmd(0x20) != NULL &&
                                                          find_cmd(0x21) == NULL);
    ok("DISPON 0x29", find_cmd(0x29) != NULL);
    ok("variant 0 唔展開（冇 0xB2）", find_cmd(0xB2) == NULL);
    const rec_t *caset = find_cmd(0x2A);
    ok("CASET 全屏 0..319", caset != NULL && caset->n == 4 &&
                            caset->data[0] == 0x00 && caset->data[1] == 0x00 &&
                            caset->data[2] == 0x01 && caset->data[3] == 0x3F);
    const rec_t *raset = find_cmd(0x2B);
    ok("RASET 全屏 0..239", raset != NULL && raset->n == 4 &&
                            raset->data[2] == 0x00 && raset->data[3] == 0xEF);
    ok("RST pin13 最後 high", g_gpio_level[13] == 1);
    ok("init 完成後背光仍然 OFF（先黑屏）",
       nc_tft_pwm_backlight() ? g_ledc_duty == 0 : g_gpio_level[10] == 0);
    ok("init 成功已寫全屏黑色（draws>0／pixels=view 面積）",
       nc_tft_draws() > 0 && nc_tft_pixels() == 320u * 240u);
    ok("有 RST／BL GPIO 動作", g_gpio_sets >= 4);
    ok("delay 有做（≥270 ms）", g_delay_ms_total >= 270);

    // 背光：LEDC PWM
    ok("背光 PWM 後端可用", nc_tft_pwm_backlight());
    ok("LEDC timer／channel 有配置", g_ledc_timer_cfg >= 1 && g_ledc_channel_cfg >= 1);
    ok("預設亮度 100%", nc_tft_brightness() == 100);
    ok("熄燈時 set_brightness(40) → 唔會漏光",
       nc_tft_set_brightness(40) == ESP_OK && nc_tft_brightness() == 40 &&
       g_ledc_duty == 0);
    ok("backlight(true) → 40%", nc_tft_backlight(true) == ESP_OK &&
                              g_ledc_duty == (40u * 1023u) / 100u);
    ok("backlight(false) → duty 0", nc_tft_backlight(false) == ESP_OK &&
                                    g_ledc_duty == 0);
}

static void test_mode_overrides(void)
{
    printf("· 模式 override（rotation／BGR／variant）\n");
    nc_tft_uninstall();
    reset();
    ok("install rotation=0", install(1, true, 0, 0, 0, 0) == ESP_OK);
    ok("view 240×320", nc_tft_view_width() == 240 &&
                        nc_tft_view_height() == 320);
    ok("madctl=0x00", nc_tft_madctl() == 0x00);
    ok("init OK", nc_tft_init() == ESP_OK);
    const rec_t *mad = find_cmd(0x36);
    ok("送 MADCTL 0x00", mad != NULL && mad->data[0] == 0x00);
    const rec_t *caset = find_cmd(0x2A);
    ok("CASET 0..239", caset != NULL && caset->data[2] == 0x00 &&
                          caset->data[3] == 0xEF);

    nc_tft_uninstall();
    reset();
    ok("install BGR（rotation 90）", install(1, true, 90, 1, 0, 0) == ESP_OK);
    ok("madctl=0x68（0x60|BGR 0x08）", nc_tft_madctl() == 0x68);

    nc_tft_uninstall();
    reset();
    ok("install init_variant=1", install(1, true, -1, -1, -1, 1) == ESP_OK);
    ok("init OK（variant 1）", nc_tft_init() == ESP_OK);
    const rec_t *b2 = find_cmd(0xB2);
    ok("展開 variant 1：0xB2 5 bytes", b2 != NULL && b2->n == 5 && b2->data[0] == 0x0C);
    ok("variant 1 有 0xD0", find_cmd(0xD0) != NULL);
    ok("variant 1 全部 9 條（數 B2/B7/BB/C0/C2/C3/C4/C6/D0）",
       find_cmd(0xB7) && find_cmd(0xBB) && find_cmd(0xC0) && find_cmd(0xC2) &&
       find_cmd(0xC3) && find_cmd(0xC4) && find_cmd(0xC6) && find_cmd(0xD0));

    nc_tft_uninstall();
    reset();
    ok("install invert=1", install(1, true, -1, -1, 1, 0) == ESP_OK);
    ok("init OK（invert）", nc_tft_init() == ESP_OK);
    ok("invert=1 → 0x21", find_cmd(0x21) != NULL && find_cmd(0x20) == NULL);
}

static void test_submit(void)
{
    printf("· submit：renderer 只認 buffer（唔再 swap／轉格式）\n");
    nc_tft_uninstall();
    reset();
    ok("install", install(1, true, -1, -1, -1, -1) == ESP_OK);
    ok("init", nc_tft_init() == ESP_OK);
    const uint32_t d0 = nc_tft_draws();
    const uint32_t p0 = nc_tft_pixels();
    reset();

    // stage 已經轉好 BE；renderer 要原封不動送出。
    uint8_t px[8] = { 0x34, 0x12, 0x78, 0x56, 0xBC, 0x9A, 0xF0, 0xDE };
    ok("submit 2×2 @(2,3)",
       submit_frame(2, 3, 2, 2, NC_TFT_FMT_RGB565_BE, px) == ESP_OK);
    const rec_t *caset = find_cmd(0x2A);
    ok("CASET 2..3", caset != NULL && caset->n == 4 &&
                     caset->data[1] == 0x02 && caset->data[3] == 0x03);
    const rec_t *raset = find_cmd(0x2B);
    ok("RASET 3..4", raset != NULL && raset->n == 4 &&
                     raset->data[1] == 0x03 && raset->data[3] == 0x04);
    const rec_t *pix = find_pixels();
    ok("RAMWR 0x2C＋8 B", pix != NULL && pix->cmd == 0x2C && pix->bytes == 8);
    ok("buffer 原封不動（唔 swap）", pix != NULL && pix->px[0] == 0x34 &&
       pix->px[1] == 0x12 && pix->px[2] == 0x78 && pix->px[3] == 0x56);
    ok("submit 加一次 draw／4 px", nc_tft_draws() == d0 + 1 &&
                                   nc_tft_pixels() == p0 + 4);
    ok("fail=0", nc_tft_fail() == 0);
    ok("越界 window 會被拒",
       submit_frame(319, 239, 2, 2, NC_TFT_FMT_RGB565_BE, px) != ESP_OK);
    ok("格式唔配（LE 對 BE panel）→ 拒絕",
       submit_frame(0, 0, 1, 1, NC_TFT_FMT_RGB565_LE, px) == ESP_ERR_INVALID_ARG);
}

static void test_backend_match(void)
{
    printf("· descriptor ↔ backend 交叉核對\n");
    nc_tft_uninstall();
    reset();
    ok("QSPI backend 但 descriptor 1-line+DC → 拒絕",
       install(4, false, -1, -1, -1, -1) == ESP_ERR_INVALID_ARG);
    nc_tft_uninstall();
    reset();
    ok("lanes 4 + DC=true（唔配）→ 拒絕",
       install(4, true, -1, -1, -1, -1) == ESP_ERR_INVALID_ARG);
    nc_tft_uninstall();
    reset();
    ok("同 descriptor 一致才收", install(1, true, -1, -1, -1, -1) == ESP_OK);
    nc_tft_uninstall();
    reset();
    ok("SPI backend 對 I80 descriptor → 拒絕",
       install_panel(NC_TFT_LINK_SPI, "ST7796", 8, true, 0, 0, 0, 0)
           == ESP_ERR_INVALID_ARG);
    nc_tft_uninstall();
    reset();
    ok("I80 backend 對 SPI descriptor → 拒絕",
       install_panel(NC_TFT_LINK_I80, "ST7789", 8, true, 0, 0, 0, 0)
           == ESP_ERR_INVALID_ARG);
    nc_tft_uninstall();
}

static void test_i80(void)
{
    printf("· I80 descriptor（ST7796；mock I80 backend 8-bit）\n");
    nc_tft_uninstall();
    reset();
    ok("install ST7796（kind=I80、8 lanes、DC）",
       install_panel(NC_TFT_LINK_I80, "ST7796", 8, true, -1, -1, -1, -1) == ESP_OK);
    ok("panel id ST7796", strcmp(nc_tft_panel_id(), "ST7796") == 0);
    ok("descriptor 來源 cache（loader 只讀 cache）", strcmp(nc_tft_panel_src(), "cache") == 0);
    ok("view 320×480（rotation 0）", nc_tft_view_width() == 320 &&
                                    nc_tft_view_height() == 480);
    ok("madctl=0x00", nc_tft_madctl() == 0x00);
    ok("qspi=false（I80 唔係 QSPI）", !nc_tft_qspi());
    ok("init OK", nc_tft_init() == ESP_OK);
    const uint32_t d0 = nc_tft_draws();
    const uint32_t p0 = nc_tft_pixels();
    ok("SWRESET 0x01", find_cmd(0x01) != NULL);
    ok("SLPOUT 0x11", find_cmd(0x11) != NULL);
    const rec_t *mad = find_cmd(0x36);
    ok("MADCTL 0x36=0x00", mad != NULL && mad->n == 1 && mad->data[0] == 0x00);
    const rec_t *col = find_cmd(0x3A);
    ok("COLMOD 0x3A=0x55", col != NULL && col->n == 1 && col->data[0] == 0x55);
    ok("有 F0 CSCON（C3）", find_cmd(0xF0) != NULL);
    ok("有 gamma E0／E1", find_cmd(0xE0) != NULL && find_cmd(0xE1) != NULL);
    ok("DISPON 0x29", find_cmd(0x29) != NULL);
    const rec_t *caset = find_cmd(0x2A);
    ok("CASET 0..319", caset != NULL && caset->n == 4 &&
                       caset->data[2] == 0x01 && caset->data[3] == 0x3F);
    const rec_t *raset = find_cmd(0x2B);
    ok("RASET 0..479", raset != NULL && raset->n == 4 &&
                       raset->data[2] == 0x01 && raset->data[3] == 0xDF);
    reset();
    uint8_t px[4] = { 0xCD, 0xAB, 0x34, 0x12 };
    ok("submit 1×2 @(5,6)",
       submit_frame(5, 6, 1, 2, NC_TFT_FMT_RGB565_BE, px) == ESP_OK);
    const rec_t *pix = find_pixels();
    ok("RAMWR 0x2C＋4 B、buffer 原封不動",
       pix != NULL && pix->cmd == 0x2C && pix->bytes == 4 &&
       pix->px[0] == 0xCD && pix->px[1] == 0xAB);
    ok("submit 加一次 draw／2 px", nc_tft_draws() == d0 + 1 &&
                                  nc_tft_pixels() == p0 + 2);
    nc_tft_uninstall();
}

// schema v2：variants 逐層疊加（唔再係「只跑第 N 層」）。
static void test_cumulative_variants(void)
{
    printf("· variants 逐層疊加（ST7789 v2：layer1＋layer2；v3：＋layer3）\n");
    nc_tft_uninstall();
    reset();
    ok("install init_variant=2", install(1, true, -1, -1, -1, 2) == ESP_OK);
    ok("init OK", nc_tft_init() == ESP_OK);
    const rec_t *b2 = find_cmd(0xB2);
    ok("v2 有 layer1 的 0xB2", b2 != NULL && b2->n == 5 && b2->data[0] == 0x0C);
    const rec_t *bb = find_cmd(0xBB);
    ok("v2 有 layer1 的 0xBB=0x1A", bb != NULL && bb->n == 1 && bb->data[0] == 0x1A);
    const rec_t *c4 = find_cmd(0xC4);
    ok("v2 有 layer1 的 0xC4=0x20", c4 != NULL && c4->data[0] == 0x20);
    const rec_t *d0 = find_cmd(0xD0);
    ok("v2 有 layer1 的 0xD0（2 bytes）", d0 != NULL && d0->n == 2 && d0->data[1] == 0xA1);
    // 逐層疊加：layer1 送 0x35/0x2C/...，layer2 再覆寫；最後一次送出的值才係 register 真值。
    const rec_t *b7 = find_last_cmd(0xB7);
    ok("v2 layer2 最後覆寫 B7=0x75（layer1 先送 0x35）",
       b7 != NULL && b7->data[0] == 0x75 && count_cmd(0xB7) == 2);
    const rec_t *c0 = find_last_cmd(0xC0);
    ok("v2 layer2 最後覆寫 C0=0x80", c0 != NULL && c0->data[0] == 0x80);
    const rec_t *c2 = find_last_cmd(0xC2);
    ok("v2 layer2 C2=01 FF", c2 != NULL && c2->n == 2 &&
                              c2->data[0] == 0x01 && c2->data[1] == 0xFF);
    const rec_t *b0 = find_cmd(0xB0);
    ok("v2 layer2 B0=00 E8", b0 != NULL && b0->n == 2 && b0->data[1] == 0xE8);
    ok("v2 未開 layer3（冇 gamma E0/E1）",
       find_cmd(0xE0) == NULL && find_cmd(0xE1) == NULL);

    nc_tft_uninstall();
    reset();
    ok("install init_variant=3", install(1, true, -1, -1, -1, 3) == ESP_OK);
    ok("init OK（v3）", nc_tft_init() == ESP_OK);
    ok("v3 有 layer1 B2", find_cmd(0xB2) != NULL);
    const rec_t *b7v3 = find_last_cmd(0xB7);
    ok("v3 仍然係 layer2 的 B7=0x75", b7v3 != NULL && b7v3->data[0] == 0x75);
    const rec_t *e0 = find_cmd(0xE0);
    const rec_t *e1 = find_cmd(0xE1);
    ok("v3 有 layer3 gamma E0/E1（各 14 bytes）",
       e0 != NULL && e1 != NULL && e0->n == 14 && e1->n == 14);
}

// schema v2：init_variant 超出 descriptor 層數 → 明示拒絕（唔再靜默唔送）。
static void test_variant_range(void)
{
    printf("· init_variant 超出 panel 層數 → 拒絕\n");
    nc_tft_uninstall();
    reset();
    ok("ST7796（冇 variants）init_variant=2 → ESP_ERR_INVALID_ARG",
       install_panel(NC_TFT_LINK_I80, "ST7796", 8, true, -1, -1, -1, 2)
           == ESP_ERR_INVALID_ARG);
    nc_tft_uninstall();
    reset();
    ok("ST7796 init_variant=0 → OK",
       install_panel(NC_TFT_LINK_I80, "ST7796", 8, true, -1, -1, -1, 0) == ESP_OK);
    nc_tft_uninstall();
    reset();
    ok("ST7789 init_variant=3 → OK", install(1, true, -1, -1, -1, 3) == ESP_OK);
    nc_tft_uninstall();
}

// schema v2 新能力：reset 時序、init_delay_ms、item delay 覆寫（含 0）、init_repeat、
// 以及 fixture 的 cumulative variants。TESTPANEL 喺 tools/hosttest/tft_test/fixtures/。
static void test_init_v2_fixture(void)
{
    printf("· schema v2 時序（TESTPANEL fixture：reset 3/7/11/13、delay 20、repeat 2）\n");
    nc_tft_uninstall();
    reset();
    ok("install TESTPANEL", install_panel(NC_TFT_LINK_SPI, "TESTPANEL", 1, true,
                                          -1, -1, -1, 0) == ESP_OK);
    ok("view 16×8", nc_tft_view_width() == 16 && nc_tft_view_height() == 8);
    ok("madctl=0x11（descriptor rot[0]）", nc_tft_madctl() == 0x11);
    ok("init OK", nc_tft_init() == ESP_OK);
    // 每輪：slpout(5) + madctl(20) + 0xB0(20) + inv(0) + delay(30) + dispon(20) = 95
    // 兩輪＝190；reset 3+7+11+13＝34；黑色首幀後 settle 20 → 244 ms
    ok("delay 總數=244 ms（reset 34＋2×95＋黑幀 settle 20；item delay 0 唔加預設）",
       g_delay_ms_total == 244);
    ok("init_repeat=2：SLPOUT／DISPON／0xB0／inv 各 2 次",
       count_cmd(0x11) == 2 && count_cmd(0x29) == 2 &&
       count_cmd(0xB0) == 2 && count_cmd(0x20) == 2);
    ok("MADCTL 送 0x11（每輪一次）", count_cmd(0x36) == 2 &&
       find_cmd(0x36) != NULL && find_cmd(0x36)->data[0] == 0x11);
    const rec_t *b0 = find_cmd(0xB0);
    ok("0xB0 3 bytes 01 02 03", b0 != NULL && b0->n == 3 &&
       b0->data[0] == 0x01 && b0->data[1] == 0x02 && b0->data[2] == 0x03);
    ok("RST pin13 最後 high", g_gpio_level[13] == 1);

    nc_tft_uninstall();
    reset();
    ok("install TESTPANEL variant=2", install_panel(NC_TFT_LINK_SPI, "TESTPANEL", 1,
                                                    true, -1, -1, -1, 2) == ESP_OK);
    ok("init OK（variant=2）", nc_tft_init() == ESP_OK);
    // 每輪多 layer1 0xC0(20) + layer2 0xC1(20)＝135；兩輪 270；reset 34；
    // 黑色首幀後 settle 20 → 324 ms
    ok("delay 總數=324 ms（2 層 variants 都跑、repeat 2＋黑幀 settle 20）",
       g_delay_ms_total == 324);
    ok("layer1 0xC0 同 layer2 0xC1 各 2 次", count_cmd(0xC0) == 2 && count_cmd(0xC1) == 2);
    const int i0 = index_cmd(0xC0);
    const int i1 = index_cmd(0xC1);
    ok("layer 次序：0xC0 先過 0xC1", i0 >= 0 && i1 > i0);
    nc_tft_uninstall();
}

// cache 流程：來源 /data/tft/<ID>.json → /data/cache/tft.ncst；loader 只讀 cache。
// 有 cache 之後刪來源仍 boot；來源改 → rebuild；cache 爛 → rebuild；兩者都冇 → 明示失敗。
static void test_cache_flow(void)
{
    printf("· cache 流程（NCTFT：來源→cache、刪來源仍 boot、rebuild）\n");
    const char *src = NC_TFT_PANEL_DIR "/CACHEPANEL.json";
    const char *cache = NC_TFT_CACHE_PATH;

    FILE *f = fopen(src, "rb");
    ok("cache flow：讀到 CACHEPANEL 來源", f != NULL);
    if (f == NULL) {
        return;
    }
    (void)fseek(f, 0, SEEK_END);
    const long sz = ftell(f);
    (void)fseek(f, 0, SEEK_SET);
    char *orig = (char *)malloc((size_t)sz + 1);
    size_t got = 0;
    if (orig != NULL && sz > 0) {
        got = fread(orig, 1, (size_t)sz, f);
        orig[got] = '\0';
    }
    fclose(f);

    struct stat st;
    nc_tft_uninstall();
    reset();
    ok("cache flow：有來源 → install", install_panel(NC_TFT_LINK_SPI, "CACHEPANEL", 1,
                                                    true, -1, -1, -1, 0) == ESP_OK);
    ok("cache flow：src=cache", strcmp(nc_tft_panel_src(), "cache") == 0);
    ok("cache flow：cache 檔已建立", stat(cache, &st) == 0 && st.st_size > 48);
    const long cache_len = (stat(cache, &st) == 0) ? (long)st.st_size : 0;
    nc_tft_uninstall();

    // 刪來源：cache 有效 → 照 boot（loader 唔讀 /data/tft）。
    ok("cache flow：刪來源檔", remove(src) == 0);
    reset();
    ok("cache flow：刪咗 <ID>.json 仍可由 cache boot",
       install_panel(NC_TFT_LINK_SPI, "CACHEPANEL", 1, true, -1, -1, -1, 0) == ESP_OK);
    ok("cache flow：來源冇、src 仍 cache", strcmp(nc_tft_panel_src(), "cache") == 0);
    nc_tft_uninstall();

    // 來源返嚟但 cache 爛 → 由來源 rebuild。
    f = fopen(src, "wb");
    if (f != NULL) {
        (void)fwrite(orig, 1, got, f);
        fclose(f);
    }
    f = fopen(cache, "wb");
    if (f != NULL) {
        (void)fwrite("broken", 1, 6, f);
        fclose(f);
    }
    reset();
    ok("cache flow：cache 爛 → 由來源 rebuild",
       install_panel(NC_TFT_LINK_SPI, "CACHEPANEL", 1, true, -1, -1, -1, 0) == ESP_OK);
    ok("cache flow：rebuild 後 cache 大細返", stat(cache, &st) == 0 &&
       (long)st.st_size == cache_len);
    nc_tft_uninstall();

    // 來源改內容（多一個換行）→ CRC 變 → rebuild，cache 大細 +1。
    f = fopen(src, "ab");
    if (f != NULL) {
        (void)fwrite("\n", 1, 1, f);
        fclose(f);
    }
    reset();
    ok("cache flow：來源改咗 → rebuild OK",
       install_panel(NC_TFT_LINK_SPI, "CACHEPANEL", 1, true, -1, -1, -1, 0) == ESP_OK);
    ok("cache flow：rebuild 後 cache 大細 +1", stat(cache, &st) == 0 &&
       (long)st.st_size == cache_len + 1);
    nc_tft_uninstall();

    // 來源冇、cache 都冇 → 明示 NOT_FOUND。
    (void)remove(src);
    (void)remove(cache);
    reset();
    ok("cache flow：來源同 cache 都冇 → NOT_FOUND",
       install_panel(NC_TFT_LINK_SPI, "CACHEPANEL", 1, true, -1, -1, -1, 0) == ESP_ERR_NOT_FOUND);
    nc_tft_uninstall();

    // 還原來源（＋再建 cache），唔影響其他測試。
    f = fopen(src, "wb");
    if (f != NULL) {
        (void)fwrite(orig, 1, got, f);
        fclose(f);
    }
    reset();
    ok("cache flow：還原來源後 install",
       install_panel(NC_TFT_LINK_SPI, "CACHEPANEL", 1, true, -1, -1, -1, 0) == ESP_OK);
    nc_tft_uninstall();
    free(orig);

    // 多 profile：cache 記住全部見過嘅型號；刪另一個來源仍可切換去佢。
    const char *st6 = NC_TFT_PANEL_DIR "/ST7796.json";
    FILE *f6 = fopen(st6, "rb");
    ok("cache flow：讀到 ST7796 來源", f6 != NULL);
    if (f6 != NULL) {
        (void)fseek(f6, 0, SEEK_END);
        const long sz6 = ftell(f6);
        (void)fseek(f6, 0, SEEK_SET);
        char *orig6 = (char *)malloc((size_t)sz6 + 1);
        size_t got6 = 0;
        if (orig6 != NULL && sz6 > 0) {
            got6 = fread(orig6, 1, (size_t)sz6, f6);
            orig6[got6] = '\0';
        }
        fclose(f6);
        ok("cache flow：刪 ST7796 來源", remove(st6) == 0);
        reset();
        ok("cache flow：刪咗另一型號來源仍可切換（cache 有全部 profile）",
           install_panel(NC_TFT_LINK_I80, "ST7796", 8, true, -1, -1, -1, 0) == ESP_OK);
        ok("cache flow：切換後 src=cache", strcmp(nc_tft_panel_src(), "cache") == 0);
        nc_tft_uninstall();
        f6 = fopen(st6, "wb");
        if (f6 != NULL && orig6 != NULL) {
            (void)fwrite(orig6, 1, got6, f6);
            fclose(f6);
        } else if (f6 != NULL) {
            fclose(f6);
        }
        free(orig6);
    }
}

int main(void)
{
    printf("tft_test — TFT class 唔綁總線（mock backend／mock HAL）\n");
    printf("  （來源 NC_TFT_PANEL_DIR → cache NC_TFT_CACHE_PATH；loader 只讀 cache；冇內嵌 pack）\n");

    test_install_and_init();
    test_mode_overrides();
    test_submit();
    test_backend_match();
    test_i80();
    test_cumulative_variants();
    test_variant_range();
    test_init_v2_fixture();
    test_cache_flow();
    // 冇檔＝明示失敗（唔會 fallback 任何內嵌 driver）。
    nc_tft_uninstall();
    reset();
    ok("唔存在 panel → ESP_ERR_NOT_FOUND",
       install_panel(NC_TFT_LINK_SPI, "NOPE", 1, true, -1, -1, -1, 0) == ESP_ERR_NOT_FOUND);
    ok("last_err 講 panel 唔存在", strstr(nc_tft_last_err(), "唔存在") != NULL);
    nc_tft_uninstall();
    // 容忍 profile 寫成 "ST7789.json"（同檔名一樣）；內部用 stem。
    reset();
    ok("profile=ST7789.json → 接受", install_panel(NC_TFT_LINK_SPI, "ST7789.json", 1,
                                                   true, -1, -1, -1, 0) == ESP_OK);
    ok("panel id 仍係 stem ST7789", strcmp(nc_tft_panel_id(), "ST7789") == 0);
    nc_tft_uninstall();

    printf("—— %d/%d\n", checks - fails, checks);
    return fails == 0 ? 0 : 1;
}
