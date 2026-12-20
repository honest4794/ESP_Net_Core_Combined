// tft.c — 純軟件 TFT 層（舊項目 TFT.py 的 C 版）：panel descriptor 解讀＋
// init／window／draw／背光；實際 SPI／I80 交 tft_bus_spi／tft_bus_i80。
//
// 呢一層只識「panel 語義」（descriptor）同「backend 契約」（nc_tft_bus_ops_t）；
// 唔識 SPI／I80 細節，亦唔識 LVGL／pixel／NC4。所有總線經同一個 tft 入口顯示。
//
// 2026-12-17（TFT 驅動統一）：型號 class 層退場；型號差異全部由 descriptor 表達。
// **cache 流程（用家定案）**：boot 時 owner 由 FAT `/data/tft/<profile>.json` 打包成
// `/data/cache/tft.ncst`（tft_cache.c，同其他 cache 一樣入字典／manifest）；呢個 loader
// **只讀 cache**。有 cache 後來源 <ID>.json 刪咗都照 boot；來源改咗會自動 rebuild。
// 冇內嵌 pack、冇 fallback；repo 型號庫 `ports/TFT/` 只做來源，唔入 firmware。
#include "nc_tft.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nc_tft_ctrl.h"
#include "nc_tft_panel.h"
#include "tft_cache.h"

static const char *TAG = "tft";

typedef struct {
    bool                      ready;
    bool                      inited;
    nc_panel_t                panel;
    nc_tft_window_t        win;          // 命令型：CASET/RASET/RAMWR／offset；framebuffer：未用
    const nc_tft_bus_ops_t *bus;
    void                     *bus_ctx;
    int                       pin_rst;
    int                       pin_bl;
    const nc_tft_ctrl_ops_t *ctrl;         // 控制腳（RST／背光／TE）
    nc_tft_ctrl_ops_t       *own_ctrl;     // renderer 自己創建的預設 GPIO/LEDC 實作
    bool                      bl_pwm;        // 真 PWM 調光？
    bool                      bl_on;
    uint8_t                   bl_pct;        // 0..100
    uint8_t                   rotation;       // index 0..3
    uint8_t                   color_order;    // 0=RGB 1=BGR
    uint8_t                   invert;
    uint8_t                   init_variant;
    uint8_t                   madctl;
    uint16_t                  raw_w;
    uint16_t                  raw_h;
    uint16_t                  view_w;
    uint16_t                  view_h;
    char                      src[8];        // 一律 "cache"（loader 只讀 cache）
    uint32_t                  draws;
    uint32_t                  pixels;
    uint32_t                  fail;
    char                      last_err[72];
} renderer_state_t;

static renderer_state_t s_r;

static void set_err(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_r.last_err, sizeof(s_r.last_err), fmt, ap);
    va_end(ap);
}

static void delay_ms(uint32_t ms)
{
    if (ms > 0) {
        vTaskDelay(pdMS_TO_TICKS(ms));
    }
}

static bool parse_into(const char *json, size_t len, nc_panel_t *out, const char *src)
{
    char err[96] = {0};
    if (!nc_panel_parse(json, len, out, err, sizeof(err))) {
        ESP_LOGE(TAG, "panel descriptor（%s）解析失敗：%s", src, err);
        set_err("descriptor %s: %s", src, err);
        return false;
    }
    return true;
}

// loader：只讀 `/data/cache/tft.ncst`（由 tft_cache.c 喺 boot 由來源 JSON 打包）。
// 唔會讀 /data/tft/*.json；冇有效 cache＝明示失敗，唔會 fallback 任何內嵌嘢。
static bool load_panel(const char *prof, nc_panel_t *out)
{
    char *buf = malloc(NC_PANEL_JSON_MAX + 1);
    if (buf == NULL) {
        set_err("malloc %u 失敗", (unsigned)(NC_PANEL_JSON_MAX + 1));
        return false;
    }
    size_t n = 0;
    if (!nc_tft_cache_load(prof, buf, NC_PANEL_JSON_MAX + 1, &n)) {
        ESP_LOGE(TAG, "panel %s 唔存在：冇有效 cache /data/cache/tft.ncst"
                      "（boot 打包失敗／來源同 cache 都冇）", prof);
        set_err("panel %s 唔存在（cache 冇）", prof);
        free(buf);
        return false;
    }
    if (!parse_into(buf, n, out, "cache")) {
        free(buf);
        return false;
    }
    free(buf);
    // 型號＝檔名（JSON 內唔使／唔會有 id；舊檔有 id 都忽略）。
    snprintf(out->id, sizeof(out->id), "%s", prof);
    snprintf(s_r.src, sizeof(s_r.src), "cache");
    ESP_LOGI(TAG, "panel %s 來自 cache /data/cache/tft.ncst（%u B）", prof, (unsigned)n);
    return true;
}

static esp_err_t bus_cmd(uint8_t cmd, const uint8_t *param, size_t n)
{
    if (s_r.bus == NULL || s_r.bus->cmd == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    const esp_err_t e = s_r.bus->cmd(s_r.bus_ctx, cmd, param, n);
    if (e != ESP_OK) {
        set_err("cmd 0x%02X 失敗：%s", cmd, esp_err_to_name(e));
    }
    return e;
}

static uint8_t rotation_index(int deg)
{
    switch (deg) {
    case 90:  return 1;
    case 180: return 2;
    case 270: return 3;
    default:  return 0;
    }
}

static void update_view(void)
{
    const bool swap = (s_r.rotation == 1 || s_r.rotation == 3);
    s_r.view_w = swap ? s_r.raw_h : s_r.raw_w;
    s_r.view_h = swap ? s_r.raw_w : s_r.raw_h;
}

esp_err_t nc_tft_install(const nc_tft_install_cfg_t *cfg)
{
    if (cfg == NULL || cfg->panel_id == NULL || cfg->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_r.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    memset(&s_r, 0, sizeof(s_r));

    char stem[NC_PANEL_ID_MAX];
    if (!nc_tft_profile_stem(cfg->panel_id, stem, sizeof stem)) {
        ESP_LOGE(TAG, "TFT profile 唔合法：%s（只准英數／底線／減號、≤%u 字元）",
                 cfg->panel_id, (unsigned)(NC_PANEL_ID_MAX - 1));
        set_err("profile 唔合法（英數／底線／減號、≤%u 字元）",
                (unsigned)(NC_PANEL_ID_MAX - 1));
        return ESP_ERR_INVALID_ARG;
    }
    // boot 打包：來源 /data/tft/<stem>.json → cache /data/cache/tft.ncst（每次 install 都同步；
    // 來源冇、cache 有效 → 保留 cache；來源改咗 → rebuild）。之後 load_panel 只讀 cache。
    const esp_err_t ce = nc_tft_cache_boot(stem);
    if (ce != ESP_OK) {
        if (ce == ESP_ERR_NOT_FOUND) {
            set_err("panel %s 唔存在（來源同 cache 都冇）", stem);
        } else {
            set_err("panel %s cache 建立失敗", stem);
        }
        return ce;
    }
    if (!load_panel(stem, &s_r.panel)) {
        return ESP_ERR_NOT_FOUND;
    }
    s_r.bus = cfg->bus;
    s_r.bus_ctx = cfg->bus->ctx;
    s_r.pin_rst = cfg->pin_rst;
    s_r.pin_bl = cfg->pin_bl;

    // descriptor ↔ backend 交叉核對（避免用錯協議，靜默錯畫面）
    const uint8_t want_kind = (s_r.panel.transport == NC_PANEL_TRANSPORT_I80) ? NC_TFT_LINK_I80
                            : (s_r.panel.transport == NC_PANEL_TRANSPORT_RGB) ? NC_TFT_LINK_RGB
                            : (s_r.panel.transport == NC_PANEL_TRANSPORT_DSI) ? NC_TFT_LINK_DSI
                                                                               : NC_TFT_LINK_SPI;
    if (cfg->bus->kind != want_kind) {
        ESP_LOGE(TAG, "descriptor transport=%s 同 backend kind 唔配",
                 nc_panel_transport_name(s_r.panel.transport));
        set_err("transport 同 backend 唔配");
        return ESP_ERR_INVALID_ARG;
    }
    // 契約 v2：caps==0 當舊 backend（向後相容），否則一定要有對應能力。
    const bool fb_panel = (s_r.panel.transport == NC_PANEL_TRANSPORT_RGB ||
                           s_r.panel.transport == NC_PANEL_TRANSPORT_DSI);
    if (cfg->bus->caps != 0) {
        if (!fb_panel && !nc_tft_bus_has(cfg->bus, NC_TFT_BUS_CAP_WINDOW_CMD)) {
            ESP_LOGE(TAG, "命令型 panel（%s）但 backend 冇 WINDOW_CMD cap",
                     nc_panel_transport_name(s_r.panel.transport));
            set_err("backend 冇 WINDOW_CMD");
            return ESP_ERR_INVALID_ARG;
        }
        if (fb_panel && !nc_tft_bus_has(cfg->bus, NC_TFT_BUS_CAP_FRAMEBUF)) {
            ESP_LOGE(TAG, "framebuffer panel（%s）但 backend 冇 FRAMEBUF cap",
                     nc_panel_transport_name(s_r.panel.transport));
            set_err("backend 冇 FRAMEBUF");
            return ESP_ERR_INVALID_ARG;
        }
    }
    s_r.win.caset = s_r.panel.reg_caset;
    s_r.win.raset = s_r.panel.reg_raset;
    s_r.win.ramwr = s_r.panel.reg_ramwr;
    s_r.win.xy_bytes = s_r.panel.xy_bytes;
    s_r.win.x_off = s_r.panel.x_off;
    s_r.win.y_off = s_r.panel.y_off;
    if (cfg->bus->lanes != NULL) {
        const uint8_t lanes = cfg->bus->lanes(cfg->bus->ctx);
        if (lanes != 0 && lanes != s_r.panel.lanes) {
            ESP_LOGE(TAG, "descriptor lanes=%u 同 backend lanes=%u 唔配",
                     (unsigned)s_r.panel.lanes, (unsigned)lanes);
            set_err("lanes 同 backend 唔配");
            return ESP_ERR_INVALID_ARG;
        }
    }
    if (cfg->bus->has_dc != NULL) {
        const bool has_dc = cfg->bus->has_dc(cfg->bus->ctx);
        if (has_dc != s_r.panel.dc) {
            ESP_LOGE(TAG, "descriptor dc=%d 同 backend dc=%d 唔配",
                     (int)s_r.panel.dc, (int)has_dc);
            set_err("dc 同 backend 唔配");
            return ESP_ERR_INVALID_ARG;
        }
    }

    // 模式 override（-1 = descriptor 預設）
    int rot_deg = (cfg->rotation >= 0) ? cfg->rotation : (s_r.panel.rotation * 90);
    if (rot_deg != 0 && rot_deg != 90 && rot_deg != 180 && rot_deg != 270) {
        set_err("rotation=%d 只可以 0/90/180/270", rot_deg);
        return ESP_ERR_INVALID_ARG;
    }
    s_r.rotation = rotation_index(rot_deg);
    if (cfg->color_order >= 0) {
        s_r.color_order = (cfg->color_order != 0) ? 1 : 0;
    } else {
        s_r.color_order = s_r.panel.color_order;
    }
    s_r.invert = (cfg->invert >= 0) ? (cfg->invert ? 1 : 0) : s_r.panel.invert;
    s_r.init_variant = (cfg->init_variant >= 0) ? (uint8_t)cfg->init_variant
                                                : s_r.panel.init_variant;
    if (s_r.init_variant > s_r.panel.n_variants) {
        ESP_LOGE(TAG, "init_variant=%u 但 panel %s 只有 0..%u 層 variants",
                 (unsigned)s_r.init_variant, s_r.panel.id,
                 (unsigned)s_r.panel.n_variants);
        set_err("init_variant=%u 超出 panel 層數（0..%u）", (unsigned)s_r.init_variant,
                (unsigned)s_r.panel.n_variants);
        return ESP_ERR_INVALID_ARG;
    }
    s_r.madctl = s_r.panel.madctl_rot[s_r.rotation];
    if (s_r.color_order == 1) {
        s_r.madctl |= s_r.panel.bgr_bit;
    }
    s_r.raw_w = s_r.panel.width;
    s_r.raw_h = s_r.panel.height;
    update_view();

    // 控制腳走 nc_tft_ctrl_ops_t：board 可以自己提供（expander／PMIC）；
    // 冇提供就建立預設 GPIO＋LEDC 實作。
    s_r.bl_pct = 100;
    if (cfg->ctrl != NULL) {
        s_r.ctrl = cfg->ctrl;
    } else {
        nc_tft_ctrl_ops_t *ops = calloc(1, sizeof(*ops));
        if (ops == NULL) {
            return ESP_ERR_NO_MEM;
        }
        const esp_err_t ce = nc_tft_ctrl_gpio_create(
            s_r.pin_rst, s_r.pin_bl, s_r.panel.backlight_active != 0, ops);
        if (ce != ESP_OK) {
            free(ops);
            return ce;
        }
        s_r.own_ctrl = ops;
        s_r.ctrl = ops;
    }
    s_r.bl_pwm = (s_r.ctrl != NULL && s_r.ctrl->pwm_capable != NULL)
                     ? s_r.ctrl->pwm_capable(s_r.ctrl->ctx) : false;

    s_r.ready = true;
    ESP_LOGI(TAG,
             "renderer：panel %s（%s）transport=%s lanes=%u dc=%d、raw %ux%u、rotation %d、"
             "UI %ux%u、MADCTL 0x%02X、fmt %u",
             s_r.panel.id, s_r.src, nc_panel_transport_name(s_r.panel.transport),
             (unsigned)s_r.panel.lanes, (int)s_r.panel.dc,
             (unsigned)s_r.raw_w, (unsigned)s_r.raw_h, rot_deg,
             (unsigned)s_r.view_w, (unsigned)s_r.view_h,
             (unsigned)s_r.madctl, (unsigned)s_r.panel.color_format);
    return ESP_OK;
}

void nc_tft_uninstall(void)
{
    if (s_r.own_ctrl != NULL) {
        if (s_r.own_ctrl->destroy != NULL) {
            s_r.own_ctrl->destroy(s_r.own_ctrl->ctx);
        }
        free(s_r.own_ctrl);
    }
    memset(&s_r, 0, sizeof(s_r));
}

bool nc_tft_ready(void)
{
    return s_r.ready;
}

static void bl_apply(void)
{
    if (s_r.ctrl == NULL || s_r.ctrl->backlight == NULL) {
        return;
    }
    (void)s_r.ctrl->backlight(s_r.ctrl->ctx, s_r.bl_on, s_r.bl_pct);
}

esp_err_t nc_tft_backlight(bool on)
{
    if (!s_r.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_r.ctrl == NULL || s_r.ctrl->backlight == NULL) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    s_r.bl_on = on;
    const esp_err_t e = s_r.ctrl->backlight(s_r.ctrl->ctx, on, s_r.bl_pct);
    if (e == ESP_ERR_NOT_SUPPORTED) {
        return e;
    }
    ESP_LOGI(TAG, "背光 %s（active=%u，%u%%%s）", on ? "ON" : "OFF",
             (unsigned)s_r.panel.backlight_active, (unsigned)s_r.bl_pct,
             s_r.bl_pwm ? " PWM" : "");
    return (e == ESP_OK) ? ESP_OK : e;
}

esp_err_t nc_tft_set_brightness(uint8_t percent)
{
    if (!s_r.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    s_r.bl_pct = (percent > 100u) ? 100u : percent;
    bl_apply();
    return ESP_OK;
}

uint8_t nc_tft_brightness(void)
{
    return s_r.bl_pct;
}

bool nc_tft_pwm_backlight(void)
{
    return s_r.bl_pwm;
}

// schema v2：item 自己寫咗 delay_ms（包括 0）就用 item；否則用 descriptor 的 init_delay_ms。
static uint16_t init_item_delay(const nc_panel_init_t *it)
{
    return it->c.has_delay ? it->c.delay_ms : s_r.panel.init_delay_ms;
}

static uint16_t init_cmd_delay(const nc_panel_cmd_t *c)
{
    return c->has_delay ? c->delay_ms : s_r.panel.init_delay_ms;
}

// 初始化成功後先寫一個全屏黑色 frame（背光仍然 OFF）。用 band 避免一次攞
// 153 KB；每 band 完成才繼續，全部送完 caller 才可以開背光。
static esp_err_t tft_clear_black(void)
{
    const uint16_t w = s_r.view_w;
    const uint16_t h = s_r.view_h;
    if (w == 0 || h == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_r.panel.color_format != NC_TFT_FMT_RGB565_LE &&
        s_r.panel.color_format != NC_TFT_FMT_RGB565_BE) {
        ESP_LOGE(TAG, "黑色首幀：未支援 color_format=%u", (unsigned)s_r.panel.color_format);
        return ESP_ERR_NOT_SUPPORTED;
    }
    const size_t row_bytes = (size_t)w * 2u;
    int lines = (int)(8192u / row_bytes);
    if (lines < 1) lines = 1;
    if (lines > h) lines = h;
    const size_t bytes = row_bytes * (size_t)lines;
    uint8_t *zero = calloc(1, bytes);
    if (zero == NULL) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t e = ESP_OK;
    for (int y = 0; y < h; y += lines) {
        const int bh = (h - y < lines) ? (h - y) : lines;
        const nc_tft_frame_t f = {
            .pixels = zero,
            .x = 0,
            .y = (uint16_t)y,
            .w = w,
            .h = (uint16_t)bh,
            .format = (uint8_t)s_r.panel.color_format,
        };
        e = nc_tft_submit(&f);
        if (e != ESP_OK) {
            break;
        }
    }
    if (e == ESP_OK) {
        ESP_LOGI(TAG, "黑色首幀完成：%ux%u（%d 段、band %d 行，%u B）；背光仍然 OFF",
                 (unsigned)w, (unsigned)h, (h + lines - 1) / lines, lines,
                 (unsigned)bytes);
    }
    free(zero);
    return e;
}

esp_err_t nc_tft_init(void)
{
    if (!s_r.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    // 用家定案（2026-12-20）：初始化期間背光一定 OFF（先黑屏）→ init 成功 →
    // 寫全屏黑色 → caller 才開背光。背光唔係 panel 邏輯供電，唔需要開住收 init。
    (void)nc_tft_backlight(false);
    s_r.inited = false;

    if (s_r.ctrl != NULL && s_r.ctrl->reset != NULL) {
        (void)s_r.ctrl->reset(s_r.ctrl->ctx, true);
        delay_ms(s_r.panel.reset.high_ms);
        (void)s_r.ctrl->reset(s_r.ctrl->ctx, false);
        delay_ms(s_r.panel.reset.low_ms);
        (void)s_r.ctrl->reset(s_r.ctrl->ctx, true);
        delay_ms(s_r.panel.reset.post_ms);
    }
    delay_ms(s_r.panel.reset.wait_ms);

    // init_repeat：整個 init（含 variant／delay）重複（RM67162 要 3 次）。
    for (uint8_t rep = 0; rep < s_r.panel.init_repeat; rep++) {
        for (uint8_t i = 0; i < s_r.panel.n_init; i++) {
            const nc_panel_init_t *it = &s_r.panel.init[i];
            esp_err_t e = ESP_OK;
            switch (it->op) {
            case NC_PANEL_OP_CMD:
                if (it->arg == NC_PANEL_ARG_MADCTL) {
                    const uint8_t v = s_r.madctl;
                    e = bus_cmd(s_r.panel.reg_madctl, &v, 1);
                } else if (it->arg == NC_PANEL_ARG_COLMOD) {
                    const uint8_t v = (s_r.panel.color_format == NC_PANEL_FMT_RGB888)
                                          ? s_r.panel.colmod_888 : s_r.panel.colmod_565;
                    e = bus_cmd(s_r.panel.reg_colmod, &v, 1);
                } else {
                    e = bus_cmd(it->c.cmd, it->c.len ? it->c.data : NULL, it->c.len);
                }
                delay_ms(init_item_delay(it));
                break;
            case NC_PANEL_OP_VARIANT:
                // 逐層疊加：init_variant=N → 跑 layer 0..N-1（層 1..N）。
                for (uint8_t layer = 0; layer < s_r.init_variant && e == ESP_OK; layer++) {
                    for (uint8_t k = 0; k < s_r.panel.n_variant[layer]; k++) {
                        const nc_panel_cmd_t *c = &s_r.panel.variants[layer][k];
                        e = bus_cmd(c->cmd, c->len ? c->data : NULL, c->len);
                        delay_ms(init_cmd_delay(c));
                        if (e != ESP_OK) {
                            break;
                        }
                    }
                }
                break;
            case NC_PANEL_OP_INV:
                e = bus_cmd(s_r.invert ? s_r.panel.reg_inv_on : s_r.panel.reg_inv_off,
                            NULL, 0);
                delay_ms(init_item_delay(it));
                break;
            case NC_PANEL_OP_DELAY:
                delay_ms(it->c.delay_ms);
                break;
            default:
                break;
            }
            if (e != ESP_OK) {
                s_r.fail++;
                return e;
            }
        }
    }

    esp_err_t e = nc_tft_set_window(0, 0, s_r.view_w - 1, s_r.view_h - 1);
    if (e != ESP_OK) {
        return e;
    }
    s_r.inited = true;
    const esp_err_t black_e = tft_clear_black();
    if (black_e != ESP_OK) {
        s_r.inited = false;
        set_err("黑色首幀寫入失敗：%s", esp_err_to_name(black_e));
        ESP_LOGE(TAG, "%s", s_r.last_err);
        return black_e;
    }
    // 等 panel 真係掃到一幀黑色先好開背光（ST7789 60Hz 約 16.7ms；
    // 對齊舊 mp_LVGL st7789_init 嘅 DISPON 後 20ms）。唔好寫完最後一 band
    // 同一刻就開燈，否則 panel 仲可能顯示上一幀／未完成同步。
    delay_ms(20);
    ESP_LOGI(TAG, "init 完成：variant %u（層 1..%u）、invert %u、repeat %u、delay %u ms、UI %ux%u",
             (unsigned)s_r.init_variant, (unsigned)s_r.init_variant,
             (unsigned)s_r.invert, (unsigned)s_r.panel.init_repeat,
             (unsigned)s_r.panel.init_delay_ms,
             (unsigned)s_r.view_w, (unsigned)s_r.view_h);
    return ESP_OK;
}

static esp_err_t put_u16(uint8_t *p, int v)
{
    p[0] = (uint8_t)((v >> 8) & 0xFF);
    p[1] = (uint8_t)(v & 0xFF);
    return ESP_OK;
}

esp_err_t nc_tft_set_window(int x0, int y0, int x1, int y1)
{
    if (!s_r.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (x0 < 0 || y0 < 0 || x1 < x0 || y1 < y0 ||
        x1 >= s_r.view_w || y1 >= s_r.view_h) {
        set_err("window (%d,%d)-(%d,%d) 超出 %ux%u", x0, y0, x1, y1,
                (unsigned)s_r.view_w, (unsigned)s_r.view_h);
        return ESP_ERR_INVALID_ARG;
    }
    // 契約 v2：window 協議落 backend（命令型送 CASET/RASET；framebuffer 只記 rect）。
    if (s_r.bus != NULL && s_r.bus->set_window != NULL) {
        const esp_err_t e = s_r.bus->set_window(s_r.bus_ctx, &s_r.win,
                                                x0, y0, x1 - x0 + 1, y1 - y0 + 1);
        if (e != ESP_OK) {
            set_err("set_window 失敗：%s", esp_err_to_name(e));
        }
        return e;
    }
    // 舊 backend／host mock：renderer 自己送（向後相容）
    const int ax0 = x0 + s_r.panel.x_off;
    const int ax1 = x1 + s_r.panel.x_off;
    const int ay0 = y0 + s_r.panel.y_off;
    const int ay1 = y1 + s_r.panel.y_off;
    uint8_t caset[4];
    uint8_t raset[4];
    size_t n = 0;
    if (s_r.panel.xy_bytes == 1) {
        caset[0] = (uint8_t)ax0;
        caset[1] = (uint8_t)ax1;
        raset[0] = (uint8_t)ay0;
        raset[1] = (uint8_t)ay1;
        n = 2;
    } else {
        put_u16(&caset[0], ax0);
        put_u16(&caset[2], ax1);
        put_u16(&raset[0], ay0);
        put_u16(&raset[2], ay1);
        n = 4;
    }
    esp_err_t e = bus_cmd(s_r.panel.reg_caset, caset, n);
    if (e != ESP_OK) {
        return e;
    }
    return bus_cmd(s_r.panel.reg_raset, raset, n);
}

esp_err_t nc_tft_write_pixels(const void *pixels, size_t bytes)
{
    if (!s_r.ready || !s_r.inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_r.bus == NULL || s_r.bus->write_pixels == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    const esp_err_t e = s_r.bus->write_pixels(s_r.bus_ctx, s_r.panel.reg_ramwr,
                                              pixels, bytes);
    if (e != ESP_OK) {
        s_r.fail++;
        set_err("write_pixels 失敗：%s", esp_err_to_name(e));
        return e;
    }
    s_r.draws++;
    s_r.pixels += (uint32_t)(bytes / 2u);
    return ESP_OK;
}

esp_err_t nc_tft_submit(const nc_tft_frame_t *frame)
{
    if (!s_r.ready || !s_r.inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (frame == NULL || frame->pixels == NULL || frame->w == 0 || frame->h == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    // 色彩格式係 stage 的責任；renderer 唔轉，唔配就大聲拒絕。
    if (frame->format != s_r.panel.color_format) {
        s_r.fail++;
        set_err("format %u 唔係 panel %u（stage 未轉？）",
                (unsigned)frame->format, (unsigned)s_r.panel.color_format);
        ESP_LOGE(TAG, "%s", s_r.last_err);
        return ESP_ERR_INVALID_ARG;
    }
    if (frame->x + frame->w > s_r.view_w || frame->y + frame->h > s_r.view_h) {
        s_r.fail++;
        set_err("frame (%u,%u %ux%u) 超出 %ux%u", (unsigned)frame->x,
                (unsigned)frame->y, (unsigned)frame->w, (unsigned)frame->h,
                (unsigned)s_r.view_w, (unsigned)s_r.view_h);
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t e = nc_tft_set_window(frame->x, frame->y,
                                         frame->x + frame->w - 1,
                                         frame->y + frame->h - 1);
    if (e != ESP_OK) {
        return e;
    }
    e = nc_tft_write_pixels(frame->pixels,
                                 (size_t)frame->w * (size_t)frame->h * 2u);
    if (e != ESP_OK) {
        return e;
    }
    // framebuffer 型（RGB／DSI）：寫入後推上屏／等 vsync；命令型通常冇 present。
    if (s_r.bus->present != NULL) {
        e = s_r.bus->present(s_r.bus_ctx);
        if (e != ESP_OK) {
            s_r.fail++;
            set_err("present 失敗：%s", esp_err_to_name(e));
            return e;
        }
    }
    // 非同步 backend：renderer 契約仍然係「回嚟＝送完」，所以喺度等完成。
    if (s_r.bus->wait_idle != NULL && nc_tft_bus_has(s_r.bus, NC_TFT_BUS_CAP_ASYNC)) {
        e = s_r.bus->wait_idle(s_r.bus_ctx);
        if (e != ESP_OK) {
            s_r.fail++;
            set_err("wait_idle 失敗：%s", esp_err_to_name(e));
            return e;
        }
    }
    return ESP_OK;
}

// ── 串流 frame（chunk ring）──
static struct {
    bool     active;
    uint32_t remaining;
    uint32_t total;
} s_stream;

esp_err_t nc_tft_frames_begin(const nc_tft_frame_t *frame)
{
    if (!s_r.ready || !s_r.inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (frame == NULL || frame->w == 0 || frame->h == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_r.bus == NULL || s_r.bus->frame_begin == NULL ||
        s_r.bus->frame_chunk == NULL || s_r.bus->frame_end == NULL) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (frame->format != s_r.panel.color_format) {
        s_r.fail++;
        set_err("stream format %u 唔係 panel %u", (unsigned)frame->format,
                (unsigned)s_r.panel.color_format);
        return ESP_ERR_INVALID_ARG;
    }
    if (frame->x + frame->w > s_r.view_w || frame->y + frame->h > s_r.view_h) {
        s_r.fail++;
        set_err("stream frame 超出 %ux%u", (unsigned)s_r.view_w, (unsigned)s_r.view_h);
        return ESP_ERR_INVALID_ARG;
    }
    const esp_err_t e = nc_tft_set_window(frame->x, frame->y,
                                          frame->x + frame->w - 1,
                                          frame->y + frame->h - 1);
    if (e != ESP_OK) {
        return e;
    }
    const esp_err_t be = s_r.bus->frame_begin(s_r.bus_ctx, s_r.panel.reg_ramwr);
    if (be != ESP_OK) {
        s_r.fail++;
        set_err("frame_begin 失敗：%s", esp_err_to_name(be));
        return be;
    }
    s_stream.active = true;
    s_stream.total = (uint32_t)frame->w * (uint32_t)frame->h * 2u;
    s_stream.remaining = s_stream.total;
    return ESP_OK;
}

esp_err_t nc_tft_frames_chunk(const void *pixels, size_t bytes, bool last)
{
    if (!s_stream.active) {
        return ESP_ERR_INVALID_STATE;
    }
    if (pixels == NULL || bytes == 0 || bytes > s_stream.remaining) {
        s_r.fail++;
        set_err("stream chunk %u B（剩 %u）", (unsigned)bytes,
                (unsigned)s_stream.remaining);
        return ESP_ERR_INVALID_ARG;
    }
    const esp_err_t e = s_r.bus->frame_chunk(s_r.bus_ctx, pixels, bytes, last);
    if (e != ESP_OK) {
        s_r.fail++;
        set_err("frame_chunk 失敗：%s", esp_err_to_name(e));
        return e;
    }
    s_stream.remaining -= (uint32_t)bytes;
    return ESP_OK;
}

esp_err_t nc_tft_frames_end(void)
{
    if (!s_stream.active) {
        return ESP_ERR_INVALID_STATE;
    }
    const bool complete = (s_stream.remaining == 0);
    const esp_err_t e = s_r.bus->frame_end(s_r.bus_ctx);
    s_stream.active = false;
    if (!complete) {
        s_r.fail++;
        set_err("stream 未送完（剩 %u B）", (unsigned)s_stream.remaining);
        return ESP_ERR_INVALID_STATE;
    }
    if (e != ESP_OK) {
        s_r.fail++;
        set_err("frame_end 失敗：%s", esp_err_to_name(e));
        return e;
    }
    s_r.draws++;
    s_r.pixels += s_stream.total / 2u;
    return ESP_OK;
}

uint16_t nc_tft_raw_width(void)  { return s_r.raw_w; }
uint16_t nc_tft_raw_height(void) { return s_r.raw_h; }
uint16_t nc_tft_view_width(void) { return s_r.view_w; }
uint16_t nc_tft_view_height(void){ return s_r.view_h; }
uint8_t  nc_tft_rotation(void)   { return (uint8_t)(s_r.rotation * 90); }
uint8_t  nc_tft_madctl(void)     { return s_r.madctl; }
uint8_t  nc_tft_color_format(void){ return s_r.panel.color_format; }
bool     nc_tft_qspi(void)       { return (s_r.panel.lanes > 1) && !s_r.panel.dc; }
const char *nc_tft_panel_id(void){ return s_r.panel.id; }
const char *nc_tft_panel_src(void){ return s_r.src; }
uint32_t nc_tft_draws(void)      { return s_r.draws; }
uint32_t nc_tft_pixels(void)     { return s_r.pixels; }
uint32_t nc_tft_fail(void)       { return s_r.fail; }
const char *nc_tft_last_err(void){ return s_r.last_err; }
