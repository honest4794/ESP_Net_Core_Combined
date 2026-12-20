// nc_enc_drv.h — 旋轉編碼器（A/B 正交）＋兩粒按鈕（confirm／back）。
//
// 只識 GPIO／PCNT 同「轉了幾格／按了邊粒掣」；唔知 LVGL、唔知 UI。UI 由 lvgl_task 消費：
//   轉 → nc_ui_adjust(±1)；confirm → nc_ui_confirm()；back → nc_ui_exit()。
//
// 解碼（2026-12-14 起）：
//   主路 = 硬件 PCNT（S3／P4／C6）：正交解碼在硬件完成，唔會漏格。`phases` 揀倍率
//   （4 = 每個 edge 都計、2 = 只計 A、1 = 每格一個 count）；`filter_ns` 係硬件
//   glitch 濾波。`steps` 仍然係「幾個 count 算一個邏輯步」——預設 4，
//   即機械編碼器一格（4 個正交 edge）＝一步，同舊版軟件解碼的輸出一致。
//   fallback = 軟件輪詢（SOC 冇 PCNT 或 PCNT 開唔到）：A/B 1 kHz task＋4-state 表，
//   會漏格，開機大聲 warn。
// 按鈕：兩條路都係 GPIO polling（30 ms debounce、700 ms 長按），latch 到 consume。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int      a;            // 正交 A（必填）
    int      b;            // 正交 B（必填）
    int      confirm;      // 旋鈕按下；-1 = 冇
    int      back;         // 返回鍵；-1 = 冇
    bool     invert;       // 反轉方向
    uint8_t  steps;        // 幾個硬件 count = 一個邏輯步（1..4；0 = 1）
                           //   PCNT phases=4 時：一格 = 4 個 count → steps=4（預設）
    uint8_t  phases;       // PCNT 硬件解碼倍率：1／2／4（0／其他 = 4）
    uint32_t filter_ns;    // PCNT glitch filter ns（0 = 關；上限 12000）
} nc_enc_drv_cfg_t;

// 正交解碼表（prev/curr = (A<<1)|B）。純函式，host test 直接驗。
// 順時針 sequence 00→01→11→10→00 每步 -1（方向由 UI／invert 決定）。
static inline int nc_enc_decode_step(int prev, int curr)
{
    static const int8_t table[16] = {
         0, -1,  1,  0,
         1,  0,  0, -1,
        -1,  0,  0,  1,
         0,  1, -1,  0,
    };
    return table[((prev & 3) << 2) | (curr & 3)];
}

// 套用 invert／steps（純函式；host test）。注意係「乘」：raw × steps；
// driver 的硬件 count 路徑用下面的除數版（steps 個 count 先算一步），兩者語義唔同。
static inline int nc_enc_apply(int raw, bool invert, uint8_t steps)
{
    const int s = (steps == 0) ? 1 : (int)steps;
    const int v = raw * s;
    return invert ? -v : v;
}

// 硬件 count 差量 → 邏輯步（純函式；host test）。
// `steps` 個 count 才出一步，餘數留在 *acc —— 半格唔會丟，亦唔會累積漂移。
// 例：steps=4，raw=+3 → 0（acc=3）；再 raw=+1 → +1（acc=0）；反向抵銷。
static inline int nc_enc_steps_div(int counts, int *acc, int steps)
{
    const int div = (steps > 0) ? steps : 1;
    const int t = *acc + counts;
    const int out = t / div;          // C 整數除法向零截斷，正負對稱
    *acc = t - out * div;
    return out;
}

// 同上，但處理「快速轉完後反方向」的餘數（純函式；host test）。
// 例子：右轉完剩 acc=3，即刻左轉 -4：舊算法 t=-1 → 0 步，要再轉一格先有
// -1（用家會覺「反方向唔得，要大格先轉」）。反方向的第一批 count 開始時
// 清走舊方向餘數，令下一個 detent 即時出 -1；同方向照保留餘數唔丟。
static inline int nc_enc_steps_div_dir(int counts, int *acc, int steps, int *dir)
{
    if (counts != 0) {
        const int d = (counts > 0) ? 1 : -1;
        if (*dir != 0 && d != *dir) *acc = 0;
        *dir = d;
    }
    return nc_enc_steps_div(counts, acc, steps);
}

esp_err_t nc_enc_drv_install(const nc_enc_drv_cfg_t *cfg);
void      nc_enc_drv_uninstall(void);
bool      nc_enc_drv_ready(void);

// 消費累積值（回傳後清零）。delta 已套 invert／steps。
void      nc_enc_drv_poll_inputs(void);
int       nc_enc_drv_raw(void);
int       nc_enc_drv_take_delta(void);
bool      nc_enc_drv_take_confirm(void);
bool      nc_enc_drv_take_back(void);

// 長按（display loop 每 tick 呼叫；按住 ≥700 ms 觸發一次）：
//   bit0 = confirm 長按、bit1 = back 長按。回傳後 flag 已清。
#define NC_ENC_LONG_CONFIRM 0x01u
#define NC_ENC_LONG_BACK    0x02u
uint8_t   nc_enc_drv_poll(uint32_t now_ms);

// ── 解碼來源（status／診斷用）──
bool      nc_enc_drv_hw(void);        // true = PCNT 硬件解碼（false = 軟件輪詢 fallback）
int       nc_enc_drv_counts(void);    // 硬件累計 count（軟件 fallback 回 -1）
uint8_t   nc_enc_drv_phases(void);    // 實際生效的 PCNT 倍率（軟件 fallback 回 0）

// ── 虛擬硬件注入（NC4 0x1401 HW_CTL／舊 hw_actions 遷移）──
// 同真實硬件事件入同一組 counters：UI 分唔到真硬件定注入。
// delta 係「已解碼後」的邏輯增量（唔再乘 steps／invert）。
void      nc_enc_drv_inject_delta(int delta);
void      nc_enc_drv_inject_confirm(void);
void      nc_enc_drv_inject_back(void);

// 帳面（status 用；累計，唔會清零）
uint32_t  nc_enc_drv_virtual(void);
uint32_t  nc_enc_drv_longs(void);
uint32_t  nc_enc_drv_edges(void);
uint32_t  nc_enc_drv_presses(void);
// 累計邏輯步數（detent；已套 invert／steps；虛擬注入都計）。對齊舊專案
// `mp_Net-Core/slave/tasks/control_panel.py` 的 `log_schema=["enc_pos"]`＋每次
// `[CP] enc_delta=±1 pos=N` —— 同一塊控制面板要答得出「轉咗幾格／而家位置」。
int32_t   nc_enc_drv_steps(void);

#ifdef __cplusplus
}
#endif
