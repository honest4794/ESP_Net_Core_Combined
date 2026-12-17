// nc_tft_panel.h — panel descriptor（JSON）→ struct（內部標頭）。
//
// 呢一層係純資料解析：只依賴 cJSON／string，冇 IDF／GPIO／SPI，
// 所以 host test 可以直接編佢驗 descriptor。
//
// 2026-12-17（TFT 驅動統一）：schema v2 — 一個型號＝一份 JSON。舊專案 9 個
// controller 的差異全部可以用 descriptor 表達：
//   · variants 逐層疊加（init_variant=N 跑 1..N 層）
//   · init_delay_ms（每條 cmd／inv 的預設 delay；item 的 delay_ms 可覆寫，包括 0）
//   · init_repeat（整個 init 重複；RM67162＝3）
//   · reset{high_ms,low_ms,post_ms,wait_ms}（面板專屬 RST 時序）
//   · data 上限 40 B（GC9D01 0x6E 用 32 B）、init 上限 64 條（GC9A01 50 條）
// cap 數值要同 tools/panel_check.py 一致；超過＝明示 parse 錯誤，唔會截斷。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NC_PANEL_ID_MAX         24
#define NC_PANEL_DESC_MAX       64
#define NC_PANEL_INIT_MAX       64     // 舊專案最多 50（GC9A01）＋餘裕
#define NC_PANEL_PARAM_MAX      40     // 舊專案最多 32（GC9D01 0x6E）
#define NC_PANEL_VARIANT_MAX    16     // 每層命令數（ST7789 最多 9）
#define NC_PANEL_VARIANT_LAYERS 4      // init_variant 0..3（層 1..3 對應 idx 0..2）
#define NC_PANEL_NAME_MAX       12
#define NC_PANEL_REG_MAX        16
#define NC_PANEL_JSON_MAX       (16 * 1024)  // FAT descriptor 上限；超過明示拒絕

typedef enum {
    NC_PANEL_TRANSPORT_SPI = 0,
    NC_PANEL_TRANSPORT_I80 = 1,
    NC_PANEL_TRANSPORT_RGB = 2,
    NC_PANEL_TRANSPORT_DSI = 3,
} nc_panel_transport_t;

typedef enum {
    NC_PANEL_FMT_RGB565_LE = 0,
    NC_PANEL_FMT_RGB565_BE = 1,
    NC_PANEL_FMT_RGB888    = 2,
} nc_panel_fmt_t;

typedef enum {
    NC_PANEL_OP_CMD = 0,     // 送 cmd（＋可選 params；mode 可以係 madctl／colmod）
    NC_PANEL_OP_VARIANT,     // 展開 variants 層 1..init_variant（逐層疊加）
    NC_PANEL_OP_INV,         // 按 invert 送 inv_on／inv_off
    NC_PANEL_OP_DELAY,       // 純延時
} nc_panel_op_t;

typedef enum {
    NC_PANEL_ARG_RAW = 0,    // data 由 descriptor 直接給
    NC_PANEL_ARG_MADCTL,     // 值由 rotation／color_order 計
    NC_PANEL_ARG_COLMOD,     // 值由 color_format 選 colmod_565／888
} nc_panel_arg_t;

typedef struct {
    uint8_t  cmd;
    uint8_t  len;
    uint16_t delay_ms;       // item 自己寫的 delay（has_delay=1 才有效）
    uint8_t  has_delay;      // 有寫 delay_ms（包括 0）→ 唔用 descriptor 的 init_delay_ms
    uint8_t  data[NC_PANEL_PARAM_MAX];
} nc_panel_cmd_t;

typedef struct {
    uint8_t  op;      // nc_panel_op_t
    uint8_t  arg;     // nc_panel_arg_t（OP_CMD 有意義）
    nc_panel_cmd_t c;
} nc_panel_init_t;

typedef struct {
    uint16_t high_ms;   // RST 初始 high 保持時間
    uint16_t low_ms;    // RST low pulse
    uint16_t post_ms;   // RST 拉返 high 之後保持時間
    uint16_t wait_ms;   // 之後再等（畀面板內部 reset 完成）
} nc_panel_reset_t;

typedef struct {
    uint8_t  version;        // descriptor version（1／2）
    char     id[NC_PANEL_ID_MAX];  // ＝ TFT.profile／檔名（由 load_panel 填入；JSON 冇 id 欄位）
    char     desc[NC_PANEL_DESC_MAX];

    // transport
    uint8_t  transport;       // nc_panel_transport_t
    uint8_t  lanes;
    bool     dc;
    uint8_t  qspi_cmd_op;
    uint8_t  qspi_write_op;

    // 模式設定（默認值；renderer cfg 可以 override）
    uint16_t width;
    uint16_t height;
    uint16_t x_off;
    uint16_t y_off;
    uint8_t  rotation;
    uint8_t  color_order;     // 0=RGB 1=BGR
    uint8_t  invert;
    uint8_t  color_format;    // nc_panel_fmt_t
    uint8_t  init_variant;    // 0..3（number of variant layers to apply）
    uint8_t  backlight_active;

    // 初始化行為（schema v2）
    uint16_t init_delay_ms;   // cmd／inv 之後的預設 delay（0＝冇）
    uint8_t  init_repeat;     // 整個 init 幾多次（1..8）
    nc_panel_reset_t reset;   // RST 時序
    uint8_t  n_variants;      // descriptor 真正有幾層 variant（0..3；要連續）

    // MADCTL／COLMOD 對照
    uint8_t  madctl_rot[4];   // rotation 0/90/180/270 的 MADCTL 基底
    uint8_t  bgr_bit;
    uint8_t  colmod_565;
    uint8_t  colmod_888;

    // 顯示指令 regs
    uint8_t  reg_slpout;
    uint8_t  reg_madctl;
    uint8_t  reg_colmod;
    uint8_t  reg_caset;
    uint8_t  reg_raset;
    uint8_t  reg_ramwr;
    uint8_t  reg_inv_on;
    uint8_t  reg_inv_off;
    uint8_t  reg_dispon;
    uint8_t  xy_bytes;

    // 初始化序列＋變體（逐層疊加）
    nc_panel_init_t init[NC_PANEL_INIT_MAX];
    uint8_t  n_init;
    nc_panel_cmd_t  variants[NC_PANEL_VARIANT_LAYERS][NC_PANEL_VARIANT_MAX];
    uint8_t  n_variant[NC_PANEL_VARIANT_LAYERS];
} nc_panel_t;

// JSON → struct。成功 true；失敗 false 並填 err（可為 NULL）。
// 預設：version=1、init_delay_ms=0、init_repeat=1、reset={10,50,50,100}。
bool nc_panel_parse(const char *json, size_t len, nc_panel_t *out,
                    char *err, size_t errcap);

const char *nc_panel_transport_name(uint8_t t);

#ifdef __cplusplus
}
#endif
