// nc_enc_drv.c — 旋轉編碼器（A/B 正交）＋按鈕 latch。
//
// 解碼兩條路（2026-12-14：加硬件 PCNT 主路）：
//
//   1) 硬件 PCNT（S3／P4／C6）：正交解碼在硬件做，**唔會漏格** —— 之前 1 kHz
//      軟件輪詢仍然有「每隔幾格跳一批」（status §7.686），所以照舊專案
//      `mp_Net-Core` 的 `machine.Encoder` 做法改用 PCNT。
//      · `phases` = 硬件倍率：4 = 每個正交 edge 都計（預設；同舊軟件 4-state 表
//        1:1）、2 = 只計 A 兩條 edge、1 = 每格一個 count（MicroPython 預設）。
//      · `filter_ns` = 硬件 glitch filter（0 = 關；上限見 PCNT_LL_MAX_GLITCH_WIDTH，
//        80 MHz APB 下約 12.8 µs，所以 clamp 12000）。
//      · 用 IDF 的 overflow 補償（文件「Compensate Overflow Loss」3 步）：
//        `flags.accum_count = 1`＋watch point ±32000 —— hardware 到 limit 自動清零時，
//        driver 在 ISR 把 limit 加返 accum_value，`pcnt_unit_get_count()` 就係連貫位置。
//        **只開 accum_count 唔夠**：冇 watch point，limit event 永遠唔會開（實測查 IDF
//        pulse_cnt.c 的 `pcnt_ll_disable_all_events()`），位置每 32000 count 會跳返 0。
//      · `steps` 仍然係「幾個 count 算一個邏輯步」：phases=4＋steps=4 即
//        「機械編碼器一格（4 個 edge）＝一步」，同舊版輸出一致。
//
//   2) 軟件輪詢（fallback）：SOC 冇 PCNT（C3）或 PCNT 開唔到 → 1 kHz task 讀 A/B，
//      4-state 表解碼。會漏格，所以開機 `ESP_LOGE` 大聲講（鐵律 9：唔靜默降級）。
//
// 按鈕（confirm／back）由 trigger_task 每 5 ms 呼叫 `nc_enc_drv_poll_hw()` 讀 GPIO
// 電平（state debounce＋700 ms 長按）。2026-12-20 起 hardware owner 係 trigger_task，
// 事件經 nctx 0x1401 → hw_action → inject_*；lvgl_task 只 take_ui_*。
#include "nc_enc_drv.h"

#include <stdatomic.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/soc_caps.h"

#if defined(SOC_PCNT_SUPPORTED) && SOC_PCNT_SUPPORTED
#include "driver/pulse_cnt.h"
#endif

static const char *TAG = "drv_enc";

#define ENC_LONG_MS       700u
// PCNT 硬件計數範圍：同 MicroPython `machine.Encoder` 一樣取 ±32000（硬件上限
// ±32767，留 margin）。過界由 driver 的 accum_count ISR 累加，位置唔會斷。
#define ENC_PCNT_LIMIT    32000
// 80 MHz APB 下 glitch filter 上限 = 1023 tick ≈ 12.79 µs；clamp 到 12000 ns。
#define ENC_FILTER_NS_MAX 12000u

typedef struct {
    bool     ready;
    int      a;
    int      b;
    int      confirm;
    int      back;
    bool     invert;
    uint8_t  steps;
    uint8_t  phases;
    uint32_t filter_ns;
    bool     hw;                    // true = PCNT 硬件解碼
    atomic_int last_counts;         // PCNT 累計 count（take_delta 寫、status 讀）
    int      acc;                   // steps 除數餘數（軟件／硬件共用）
    atomic_int       last;          // (A<<1)|B（軟件 fallback 用）
    atomic_int       delta;         // raw 累積（軟件 fallback；未套 invert／steps）
    atomic_bool      confirm_hit;
    atomic_bool      back_hit;
    atomic_uint      edges;
    atomic_uint      raw_pos;       // 診斷：PCNT raw 正方向 count 總和
    atomic_uint      raw_neg;       // 診斷：PCNT raw 負方向 count 總和（abs）
    atomic_uint      presses;
    atomic_uint      longs;
    atomic_bool      home_hit;      // 經 buffer 嘅 long-back = Home
    atomic_int       virt_delta;    // 虛擬注入（已解碼邏輯增量）
    atomic_int       pos;           // 累計邏輯步數（detent；invert/steps 已套）
    atomic_uint      virt;          // 虛擬事件數
    bool             btn_active_high[2];
    struct {
        bool     down;
        bool     fired;
        uint32_t t0;
    } btn[2];                       // 0 = confirm、1 = back
#if defined(SOC_PCNT_SUPPORTED) && SOC_PCNT_SUPPORTED
    pcnt_unit_handle_t    unit;
    pcnt_channel_handle_t chan[2];
#endif
    TaskHandle_t poll_task;
} enc_state_t;

static enc_state_t s;
static void enc_poll_task(void *arg);

static void gpio_in_pullup(int pin)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&io);
}

#if defined(SOC_PCNT_SUPPORTED) && SOC_PCNT_SUPPORTED
// 正交解碼：channel A／B 的 edge 動作跟住 IDF rotary_encoder 範例，方向同
// `nc_enc_decode_step()` 一致（11→01→00→10→11 每 edge +1）。
// phases=4：兩條 channel 都開（每 edge 計）；phases=2：只開 A（每格 2 個 count）；
// phases=1：只開 A，B 低電平時 HOLD（每格 1 個 count）。
static esp_err_t pcnt_channels_init(void)
{
    if (s.filter_ns != 0) {
        pcnt_glitch_filter_config_t filter = { .max_glitch_ns = s.filter_ns };
        esp_err_t err = pcnt_unit_set_glitch_filter(s.unit, &filter);
        if (err != ESP_OK) {
            // 濾波開唔到唔等於解碼唔得：大聲講，照樣行（唔好靜默）。
            ESP_LOGW(TAG, "PCNT glitch filter %u ns 開唔到：%s（照樣解碼）",
                     (unsigned)s.filter_ns, esp_err_to_name(err));
        }
    }

    esp_err_t err;
    pcnt_chan_config_t ca = {
        .edge_gpio_num = s.a,
        .level_gpio_num = s.b,
    };
    err = pcnt_new_channel(s.unit, &ca, &s.chan[0]);
    if (err != ESP_OK) {
        goto fail;
    }
    // A 的 edge：上升 = 減、下降 = 加；B 低電平反轉方向。
    err = pcnt_channel_set_edge_action(s.chan[0],
                                       PCNT_CHANNEL_EDGE_ACTION_DECREASE,
                                       PCNT_CHANNEL_EDGE_ACTION_INCREASE);
    if (err != ESP_OK) {
        goto fail;
    }
    // phases=1 只在 A 下降沿（B 高）計一格 → B 低時 HOLD；其餘（2／4）反轉方向。
    err = pcnt_channel_set_level_action(s.chan[0],
                                        PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                        (s.phases == 1) ? PCNT_CHANNEL_LEVEL_ACTION_HOLD
                                                        : PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
    if (err != ESP_OK) {
        goto fail;
    }

    if (s.phases == 4) {
        pcnt_chan_config_t cb = {
            .edge_gpio_num = s.b,
            .level_gpio_num = s.a,
        };
        err = pcnt_new_channel(s.unit, &cb, &s.chan[1]);
        if (err != ESP_OK) {
            goto fail;
        }
        err = pcnt_channel_set_edge_action(s.chan[1],
                                           PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                           PCNT_CHANNEL_EDGE_ACTION_DECREASE);
        if (err != ESP_OK) {
            goto fail;
        }
        err = pcnt_channel_set_level_action(s.chan[1],
                                            PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                            PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
        if (err != ESP_OK) {
            goto fail;
        }
    }
    return ESP_OK;

fail:
    ESP_LOGE(TAG, "PCNT 設定失敗（phases=%u）：%s", (unsigned)s.phases,
             esp_err_to_name(err));
    return err;
}

static esp_err_t pcnt_init(void)
{
    pcnt_unit_config_t uc = {
        .low_limit = -ENC_PCNT_LIMIT,
        .high_limit = ENC_PCNT_LIMIT,
        .flags.accum_count = 1,     // ISR 累加 → get_count() 回連貫位置，唔使管 overflow
    };
    esp_err_t err = pcnt_new_unit(&uc, &s.unit);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "PCNT unit 建立失敗：%s", esp_err_to_name(err));
        return err;
    }
    err = pcnt_channels_init();
    if (err != ESP_OK) {
        return err;
    }
    // accum_count 只係裝 ISR；仲要 watch high/low limit 先有 overflow 補償
    //（IDF 文件「Compensate Overflow Loss」第 2 步）。冇呢兩步，hardware 到
    // ±32000 會清零而 accum_value 唔會加 → get_count() 跳返 0。
    err = pcnt_unit_add_watch_point(s.unit, ENC_PCNT_LIMIT);
    if (err == ESP_OK) {
        err = pcnt_unit_add_watch_point(s.unit, -ENC_PCNT_LIMIT);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "PCNT watch point ±%d 設定失敗：%s（overflow 補償會失效）",
                 ENC_PCNT_LIMIT, esp_err_to_name(err));
        return err;
    }
    err = pcnt_unit_enable(s.unit);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "PCNT enable 失敗：%s", esp_err_to_name(err));
        return err;
    }
    (void)pcnt_unit_clear_count(s.unit);
    err = pcnt_unit_start(s.unit);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "PCNT start 失敗：%s", esp_err_to_name(err));
        return err;
    }
    int cnt = 0;
    (void)pcnt_unit_get_count(s.unit, &cnt);
    atomic_store(&s.last_counts, cnt);
    return ESP_OK;
}

static void pcnt_deinit(void)
{
    if (s.unit == NULL) {
        return;
    }
    (void)pcnt_unit_stop(s.unit);
    (void)pcnt_unit_disable(s.unit);
    for (int i = 0; i < 2; i++) {
        if (s.chan[i] != NULL) {
            (void)pcnt_del_channel(s.chan[i]);
            s.chan[i] = NULL;
        }
    }
    (void)pcnt_del_unit(s.unit);
    s.unit = NULL;
}
#endif  // SOC_PCNT_SUPPORTED（C3 冇 PCNT）

static void enc_poll_task(void *arg)
{
    (void)arg;
    while (1) {
        nc_enc_drv_poll_inputs();
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

esp_err_t nc_enc_drv_install(const nc_enc_drv_cfg_t *cfg)
{
    if (cfg == NULL || cfg->a < 0 || cfg->b < 0 || cfg->a == cfg->b) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    memset(&s, 0, sizeof(s));
    s.a = cfg->a;
    s.b = cfg->b;
    s.confirm = cfg->confirm;
    s.back = cfg->back;
    s.invert = cfg->invert;
    s.steps = cfg->steps ? cfg->steps : 1;
    switch (cfg->phases) {
    case 0:
    case 4:
        s.phases = 4;
        break;
    case 1:
    case 2:
        s.phases = cfg->phases;
        break;
    default:
        ESP_LOGW(TAG, "phases=%u 無效（只收 1／2／4）→ 用 4", (unsigned)cfg->phases);
        s.phases = 4;
        break;
    }
    s.filter_ns = (cfg->filter_ns > ENC_FILTER_NS_MAX) ? ENC_FILTER_NS_MAX : cfg->filter_ns;
    if (s.filter_ns != cfg->filter_ns) {
        ESP_LOGW(TAG, "filter_ns=%u 超出硬件上限（80 MHz APB ≈12787 ns）→ clamp %u",
                 (unsigned)cfg->filter_ns, (unsigned)s.filter_ns);
    }

    // A/B＋兩鍵都係 input＋pull-up。PCNT 之後會自己將 A/B 接去 GPIO matrix，
    // 但 pull-up 要在建立 channel 之前設好。
    gpio_in_pullup(s.a);
    gpio_in_pullup(s.b);
    if (s.confirm >= 0) gpio_in_pullup(s.confirm);
    if (s.back >= 0) gpio_in_pullup(s.back);

    // 按鈕極性：idle 高 = active-low；idle 低 = active-high（呢塊板 IO1/IO2 idle 低）。
    s.btn_active_high[0] = (s.confirm >= 0) && (gpio_get_level((gpio_num_t)s.confirm) == 0);
    s.btn_active_high[1] = (s.back >= 0) && (gpio_get_level((gpio_num_t)s.back) == 0);

    s.ready = true;

    // ── 主路：PCNT 硬件正交解碼 ──
#if defined(SOC_PCNT_SUPPORTED) && SOC_PCNT_SUPPORTED
    if (pcnt_init() == ESP_OK) {
        s.hw = true;
    } else {
        pcnt_deinit();
        ESP_LOGE(TAG, "旋鈕：PCNT 開唔到 → 退回 1 kHz 軟件輪詢（會漏格，唔好當硬件解碼）");
    }
#else
    ESP_LOGE(TAG, "旋鈕：這粒晶片冇 PCNT → 軟件輪詢解碼（會漏格，唔好當硬件解碼）");
#endif

    if (!s.hw) {
        // 軟件 fallback：保留舊版 1 kHz task＋4-state 表。
        atomic_store(&s.last, (gpio_get_level((gpio_num_t)s.a) << 1) |
                              gpio_get_level((gpio_num_t)s.b));
        if (xTaskCreate(enc_poll_task, "enc_poll", 3072, NULL, 10, &s.poll_task) != pdPASS) {
            ESP_LOGE(TAG, "旋鈕：軟件輪詢 task 建立失敗 → 完全冇輸入（唔好當驅動 OK）");
        }
    }

    ESP_LOGI(TAG, "ENC 初始電平：A=%d B=%d C=%d K=%d",
             gpio_get_level((gpio_num_t)s.a), gpio_get_level((gpio_num_t)s.b),
             s.confirm >= 0 ? gpio_get_level((gpio_num_t)s.confirm) : -1,
             s.back >= 0 ? gpio_get_level((gpio_num_t)s.back) : -1);
    ESP_LOGI(TAG, "旋鈕就緒：%s（phases=%u steps=%u filter=%u ns）；"
             "A=%d B=%d confirm=%d back=%d%s",
             s.hw ? "PCNT 硬件正交解碼" : "軟件輪詢解碼（fallback）",
             (unsigned)s.phases, (unsigned)s.steps, (unsigned)s.filter_ns,
             s.a, s.b, s.confirm, s.back, s.invert ? " inverted" : "");
    return ESP_OK;
}

void nc_enc_drv_uninstall(void)
{
    if (!s.ready) {
        return;
    }
    if (s.poll_task != NULL) {
        vTaskDelete(s.poll_task);
        s.poll_task = NULL;
    }
#if defined(SOC_PCNT_SUPPORTED) && SOC_PCNT_SUPPORTED
    pcnt_deinit();
#endif
    s.hw = false;
    s.ready = false;
}

bool nc_enc_drv_ready(void)
{
    return s.ready;
}

bool nc_enc_drv_hw(void)
{
    return s.ready && s.hw;
}

int nc_enc_drv_counts(void)
{
    return s.hw ? atomic_load(&s.last_counts) : -1;
}

uint8_t nc_enc_drv_phases(void)
{
    return s.hw ? s.phases : 0;
}

void nc_enc_drv_poll_inputs(void)
{
    if (!s.ready || s.hw) {
        return;                       // 硬件 PCNT 已經計好，唔使軟件再讀 A/B
    }
    const int st = (gpio_get_level((gpio_num_t)s.a) << 1) |
                   gpio_get_level((gpio_num_t)s.b);
    const int prev = atomic_load_explicit(&s.last, memory_order_relaxed);
    const int d = nc_enc_decode_step(prev, st);
    if (st != prev) {
        // 一定要更新 last：否則 invalid 跳變會令 st != prev 永遠成立，
        // 每次 poll 都 log 同一行，而且狀態卡死。
        atomic_store_explicit(&s.last, st, memory_order_relaxed);
        // 只有合法單 bit 正交轉換才計 delta；11→00 呢類雙 bit 跳變只 resync。
        if (d != 0) {
            // fetch_add：take_delta() 用 exchange 清零，load/store 會有 race（重複計）。
            atomic_fetch_add_explicit(&s.delta, d, memory_order_relaxed);
            atomic_fetch_add_explicit(&s.edges, 1, memory_order_relaxed);
        }
    }
}

// ── hardware owner（trigger_task）────────────────────────────
// 只讀真 hardware 累積；UI 注入（virt_delta）唔會喺呢度被 consume。
int nc_enc_drv_take_hw_delta(void)
{
    int raw = 0;
    if (s.hw) {
        int cnt = atomic_load(&s.last_counts);
#if defined(SOC_PCNT_SUPPORTED) && SOC_PCNT_SUPPORTED
        if (s.unit != NULL && pcnt_unit_get_count(s.unit, &cnt) == ESP_OK) {
            raw = cnt - atomic_load(&s.last_counts);
            atomic_store(&s.last_counts, cnt);
        }
#else
        (void)cnt;
#endif
        if (raw != 0) {
            atomic_fetch_add(&s.edges, (unsigned)(raw > 0 ? raw : -raw));
            if (raw > 0) atomic_fetch_add(&s.raw_pos, (unsigned)raw);
            else atomic_fetch_add(&s.raw_neg, (unsigned)(-raw));
        }
    } else {
        raw = atomic_exchange(&s.delta, 0);
    }

    const int out = nc_enc_steps_div(raw, &s.acc, (int)s.steps);
    return s.invert ? -out : out;
}

// ── UI（lvgl_task）──────────────────────────────────────────
// 只 consume 經 nctx → 0x1401 → hw_action 回來嘅 delta。
int nc_enc_drv_take_ui_delta(void)
{
    const int total = atomic_exchange(&s.virt_delta, 0);
    if (total != 0) {
        atomic_fetch_add(&s.pos, total);   // pos = UI 已 consume 嘅累計步數
    }
    return total;
}

int32_t nc_enc_drv_steps(void)
{
    return atomic_load(&s.pos);
}

void nc_enc_drv_inject_delta(int delta)
{
    if (delta == 0) {
        return;
    }
    atomic_fetch_add(&s.virt_delta, delta);
    atomic_fetch_add(&s.virt, 1);
    atomic_fetch_add(&s.edges, 1);
}

void nc_enc_drv_inject_confirm(void)
{
    atomic_store(&s.confirm_hit, true);
    atomic_fetch_add(&s.presses, 1);
    atomic_fetch_add(&s.virt, 1);
}

void nc_enc_drv_inject_back(void)
{
    atomic_store(&s.back_hit, true);
    atomic_fetch_add(&s.presses, 1);
    atomic_fetch_add(&s.virt, 1);
}

void nc_enc_drv_inject_home(void)
{
    atomic_store(&s.home_hit, true);
    atomic_fetch_add(&s.virt, 1);
}

int nc_enc_drv_raw(void)
{
    if (!s.ready) return -1;
    int v = 0;
    if (gpio_get_level((gpio_num_t)s.a)) v |= 0x1;
    if (gpio_get_level((gpio_num_t)s.b)) v |= 0x2;
    if (s.confirm >= 0 && gpio_get_level((gpio_num_t)s.confirm)) v |= 0x4;
    if (s.back >= 0 && gpio_get_level((gpio_num_t)s.back)) v |= 0x8;
    return v;
}

uint32_t nc_enc_drv_virtual(void)
{
    return atomic_load(&s.virt);
}

bool nc_enc_drv_take_confirm(void)
{
    return atomic_exchange(&s.confirm_hit, false);
}

bool nc_enc_drv_take_back(void)
{
    return atomic_exchange(&s.back_hit, false);
}

bool nc_enc_drv_take_home(void)
{
    return atomic_exchange(&s.home_hit, false);
}

uint8_t nc_enc_drv_poll_hw(uint32_t now_ms)
{
    uint8_t flags = 0;
    const int pins[2] = { s.confirm, s.back };
    const uint8_t press_bit[2] = { NC_ENC_EV_CONFIRM, NC_ENC_EV_BACK };
    const uint8_t long_bit[2] = { NC_ENC_EV_LONG_CONFIRM, NC_ENC_EV_LONG_BACK };
    for (int i = 0; i < 2; i++) {
        if (pins[i] < 0 || !s.ready) {
            continue;
        }
        const int lvl = gpio_get_level((gpio_num_t)pins[i]);
        const bool down = s.btn_active_high[i] ? (lvl != 0) : (lvl == 0);
        if (down) {
            if (!s.btn[i].down) {
                s.btn[i].down = true;
                s.btn[i].fired = false;
                s.btn[i].t0 = now_ms;
                ESP_LOGI(TAG, "BTN %s down（GPIO %d）", i == 0 ? "confirm" : "back", pins[i]);
                flags |= press_bit[i];
                atomic_fetch_add(&s.presses, 1);
            } else if (!s.btn[i].fired && (now_ms - s.btn[i].t0) >= ENC_LONG_MS) {
                s.btn[i].fired = true;
                flags |= long_bit[i];
                atomic_fetch_add(&s.longs, 1);
            }
        } else {
            s.btn[i].down = false;
            s.btn[i].fired = false;
        }
    }
    return flags;
}

uint32_t nc_enc_drv_longs(void)
{
    return atomic_load(&s.longs);
}

uint32_t nc_enc_drv_edges(void)
{
    return atomic_load(&s.edges);
}

uint32_t nc_enc_drv_raw_pos(void) { return atomic_load(&s.raw_pos); }
uint32_t nc_enc_drv_raw_neg(void) { return atomic_load(&s.raw_neg); }

uint32_t nc_enc_drv_presses(void)
{
    return atomic_load(&s.presses);
}
