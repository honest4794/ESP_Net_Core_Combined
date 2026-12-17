// panel_test — panel descriptor（文件化驅動）＋內嵌 pack 表＋型號庫的 host 測試。
//
// 驗「文件本身」：pack 表完整、JSON → struct 解析正確、ST7789／ST7796 真值、
// schema v2 新欄位（cumulative variants／init_delay_ms／init_repeat／reset／caps）、
// ports/_panel_lib/ 7 個舊專案 controller 逐個解析＋關鍵數值；
// 壞 descriptor 會被拒絕。唔需要 IDF／板。
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nc_panels_gen.h"
#include "nc_tft_panel.h"

static int fails;
static int checks;

static void ok(const char *name, int cond)
{
    checks++;
    if (!cond) {
        printf("  FAIL %s\n", name);
        fails++;
    } else {
        printf("  PASS %s\n", name);
    }
}

static int parse_packed(const nc_panel_src_t *src, nc_panel_t *out)
{
    char err[96] = {0};
    return nc_panel_parse(src->json, src->len, out, err, sizeof(err)) ? 1 : 0;
}

static const nc_panel_src_t *find(const char *id, size_t n)
{
    const nc_panel_src_t *all = nc_panels_all(&n);
    for (size_t i = 0; i < n; i++) {
        if (strcmp(all[i].id, id) == 0) {
            return &all[i];
        }
    }
    return NULL;
}

static char *slurp(const char *path, size_t *len_out)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    const long sz = ftell(f);
    if (sz < 0 || sz > 64 * 1024) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char *buf = malloc((size_t)sz + 1);
    if (buf == NULL) {
        fclose(f);
        return NULL;
    }
    const size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    *len_out = n;
    return buf;
}

// 有效 delay 總和（init 一次，再乘 init_repeat）——同 tft.c 的 init 語意一致。
static uint32_t semantic_init_delay(const nc_panel_t *p)
{
    uint32_t total = 0;
    for (uint8_t i = 0; i < p->n_init; i++) {
        const nc_panel_init_t *it = &p->init[i];
        switch (it->op) {
        case NC_PANEL_OP_CMD:
        case NC_PANEL_OP_INV:
            total += it->c.has_delay ? it->c.delay_ms : p->init_delay_ms;
            break;
        case NC_PANEL_OP_VARIANT:
            for (uint8_t layer = 0; layer < p->init_variant; layer++) {
                for (uint8_t k = 0; k < p->n_variant[layer]; k++) {
                    const nc_panel_cmd_t *c = &p->variants[layer][k];
                    total += c->has_delay ? c->delay_ms : p->init_delay_ms;
                }
            }
            break;
        case NC_PANEL_OP_DELAY:
            total += it->c.delay_ms;
            break;
        default:
            break;
        }
    }
    return total * p->init_repeat;
}

// init 會送出幾多條 panel command（cmd／inv／variant 展開；唔計 delay op；乘 repeat）。
static int semantic_cmd_sends(const nc_panel_t *p)
{
    int n = 0;
    for (uint8_t i = 0; i < p->n_init; i++) {
        const nc_panel_init_t *it = &p->init[i];
        switch (it->op) {
        case NC_PANEL_OP_CMD:
        case NC_PANEL_OP_INV:
            n++;
            break;
        case NC_PANEL_OP_VARIANT:
            for (uint8_t layer = 0; layer < p->init_variant; layer++) {
                n += p->n_variant[layer];
            }
            break;
        default:
            break;
        }
    }
    return n * p->init_repeat;
}

static uint32_t reset_total(const nc_panel_t *p)
{
    return (uint32_t)p->reset.high_ms + p->reset.low_ms + p->reset.post_ms + p->reset.wait_ms;
}

static int find_cmd_len(const nc_panel_t *p, uint8_t cmd)
{
    for (uint8_t i = 0; i < p->n_init; i++) {
        if (p->init[i].op == NC_PANEL_OP_CMD && p->init[i].c.cmd == cmd) {
            return p->init[i].c.len;
        }
    }
    return -1;
}

static int has_cmd(const nc_panel_t *p, uint8_t cmd)
{
    return find_cmd_len(p, cmd) >= 0;
}

// 砌一個最小合法 descriptor（用嚟測 schema 新欄位／上限）。
static void make_json(char *dst, size_t cap, const char *version,
                      const char *panel_extra, const char *root_extra,
                      const char *init)
{
    snprintf(dst, cap,
             "{\"version\":%s,\"id\":\"X\","
             "\"transport\":{\"kind\":\"spi\",\"lanes\":1,\"dc\":true},"
             "\"panel\":{\"width\":16,\"height\":8,\"rotation\":0%s},%s"
             "\"madctl\":{\"rot\":[0,0,0,0],\"bgr_bit\":0},"
             "\"colmod\":{\"RGB565\":1,\"RGB888\":1},"
             "\"regs\":{\"slpout\":1,\"madctl\":1,\"colmod\":1,\"caset\":1,\"raset\":1,"
             "\"ramwr\":1,\"inv_on\":1,\"inv_off\":1,\"dispon\":1},"
             "\"init\":%s}",
             version, panel_extra, root_extra, init);
}

static void make_cmds(char *dst, size_t cap, int n)
{
    size_t off = 0;
    off += (size_t)snprintf(dst + off, cap - off, "[");
    for (int i = 0; i < n; i++) {
        off += (size_t)snprintf(dst + off, cap - off,
                                "%s{\"op\":\"cmd\",\"cmd\":\"0x11\"}",
                                (i == 0) ? "" : ",");
    }
    snprintf(dst + off, cap - off, "]");
}

static void make_data_cmd(char *dst, size_t cap, int nbytes)
{
    size_t off = 0;
    off += (size_t)snprintf(dst + off, cap - off,
                            "[{\"op\":\"cmd\",\"cmd\":\"0x11\",\"data\":[");
    for (int i = 0; i < nbytes; i++) {
        off += (size_t)snprintf(dst + off, cap - off, "%s0", (i == 0) ? "" : ",");
    }
    snprintf(dst + off, cap - off, "]}]");
}

static void test_packed(void)
{
    size_t n = 0;
    const nc_panel_src_t *all = nc_panels_all(&n);
    ok("內嵌 pack 表非空", all != NULL && n > 0);
    printf("  （pack 咗 %u 個 panel）\n", (unsigned)n);

    const nc_panel_src_t *st = find("ST7789", n);
    ok("pack 表有 ST7789", st != NULL);
    if (st == NULL) {
        return;
    }
    nc_panel_t p;
    ok("ST7789 descriptor 解析成功", parse_packed(st, &p));
    ok("id 正確、version=2", strcmp(p.id, "ST7789") == 0 && p.version == 2);
    ok("transport=spi、1 line、有 DC",
       p.transport == NC_PANEL_TRANSPORT_SPI && p.lanes == 1 && p.dc);
    ok("raw 240×320", p.width == 240 && p.height == 320);
    ok("預設 rotation 90、RGB、唔 invert",
       p.rotation == 1 && p.color_order == 0 && p.invert == 0);
    ok("color_format=RGB565_BE", p.color_format == NC_PANEL_FMT_RGB565_BE);
    ok("MADCTL rot 對照 0x00/0x60/0xC0/0xA0",
       p.madctl_rot[0] == 0x00 && p.madctl_rot[1] == 0x60 &&
       p.madctl_rot[2] == 0xC0 && p.madctl_rot[3] == 0xA0);
    ok("BGR bit=0x08", p.bgr_bit == 0x08);
    ok("COLMOD 565=0x55、888=0x66", p.colmod_565 == 0x55 && p.colmod_888 == 0x66);
    ok("display regs caset/raset/ramwr=0x2A/2B/2C",
       p.reg_caset == 0x2A && p.reg_raset == 0x2B && p.reg_ramwr == 0x2C);
    ok("display regs madctl/colmod=0x36/0x3A", p.reg_madctl == 0x36 && p.reg_colmod == 0x3A);
    ok("init 序列有 6 項", p.n_init == 6);
    ok("init 有 variant／inv op",
       ({ int has_v = 0, has_i = 0;
          for (int i = 0; i < p.n_init; i++) {
              if (p.init[i].op == NC_PANEL_OP_VARIANT) has_v = 1;
              if (p.init[i].op == NC_PANEL_OP_INV) has_i = 1;
          }
          has_v && has_i; }));
    ok("init 有 MADCTL／COLMOD 模式 op",
       ({ int has_m = 0, has_c = 0;
          for (int i = 0; i < p.n_init; i++) {
              if (p.init[i].op == NC_PANEL_OP_CMD && p.init[i].arg == NC_PANEL_ARG_MADCTL) has_m = 1;
              if (p.init[i].op == NC_PANEL_OP_CMD && p.init[i].arg == NC_PANEL_ARG_COLMOD) has_c = 1;
          }
          has_m && has_c; }));
    ok("variants 3 層：9／5／2 條（cumulative layers）",
       p.n_variants == 3 && p.n_variant[0] == 9 && p.n_variant[1] == 5 &&
       p.n_variant[2] == 2);
    ok("variant 1 第一條 = 0xB2 5 bytes",
       p.variants[0][0].cmd == 0xB2 && p.variants[0][0].len == 5 &&
       p.variants[0][0].data[0] == 0x0C);
    ok("variant 2 第一條 = 0xB7 0x75（layer2 覆寫）",
       p.variants[1][0].cmd == 0xB7 && p.variants[1][0].data[0] == 0x75);
    ok("variant 3 gamma E0/E1 各 14 bytes",
       p.variants[2][0].cmd == 0xE0 && p.variants[2][0].len == 14 &&
       p.variants[2][1].cmd == 0xE1 && p.variants[2][1].len == 14);
    ok("x/y offset 預設 0", p.x_off == 0 && p.y_off == 0);
    ok("xy_bytes=2", p.xy_bytes == 2);
    ok("v2 預設：init_delay_ms=0、init_repeat=1、reset 10/50/50/100",
       p.init_delay_ms == 0 && p.init_repeat == 1 &&
       p.reset.high_ms == 10 && p.reset.low_ms == 50 &&
       p.reset.post_ms == 50 && p.reset.wait_ms == 100);
    ok("ST7789 語意：5 條 command、init delay 170ms、reset 210ms",
       semantic_cmd_sends(&p) == 5 && semantic_init_delay(&p) == 170 &&
       reset_total(&p) == 210);

    const nc_panel_src_t *st6 = find("ST7796", n);
    ok("pack 表有 ST7796", st6 != NULL);
    if (st6 == NULL) {
        return;
    }
    nc_panel_t q;
    ok("ST7796 descriptor 解析成功", parse_packed(st6, &q));
    ok("ST7796 version=2、I80 8-bit、320×480",
       q.version == 2 && q.transport == NC_PANEL_TRANSPORT_I80 && q.lanes == 8 &&
       q.width == 320 && q.height == 480);
    ok("ST7796 冇 variants（n_variants=0）", q.n_variants == 0);
    ok("ST7796 語意：19 條 command、init delay 720ms、reset 210ms",
       semantic_cmd_sends(&q) == 19 && semantic_init_delay(&q) == 720 &&
       reset_total(&q) == 210);
}

static void test_schema_v2(void)
{
    printf("· schema v2（新欄位＋上限＋negative）\n");
    char json[4096];
    char init[4096];
    nc_panel_t p;
    char err[96];

    // 最小 descriptor：rotation／color_format／color_order／invert 全部可省（defaults 對齊 docs）。
    ok("最小 descriptor（省 rotation/color_format）→ 接受",
       nc_panel_parse(
           "{\"id\":\"X\",\"transport\":{\"kind\":\"spi\",\"lanes\":1,\"dc\":true},"
           "\"panel\":{\"width\":16,\"height\":8},"
           "\"madctl\":{\"rot\":[0,0,0,0],\"bgr_bit\":0},"
           "\"colmod\":{\"RGB565\":1,\"RGB888\":1},"
           "\"regs\":{\"slpout\":1,\"madctl\":1,\"colmod\":1,\"caset\":1,\"raset\":1,"
           "\"ramwr\":1,\"inv_on\":1,\"inv_off\":1,\"dispon\":1},"
           "\"init\":[{\"op\":\"cmd\",\"cmd\":\"0x11\"}]}",
           strlen("{\"id\":\"X\",\"transport\":{\"kind\":\"spi\",\"lanes\":1,\"dc\":true},"
                  "\"panel\":{\"width\":16,\"height\":8},"
                  "\"madctl\":{\"rot\":[0,0,0,0],\"bgr_bit\":0},"
                  "\"colmod\":{\"RGB565\":1,\"RGB888\":1},"
                  "\"regs\":{\"slpout\":1,\"madctl\":1,\"colmod\":1,\"caset\":1,\"raset\":1,"
                  "\"ramwr\":1,\"inv_on\":1,\"inv_off\":1,\"dispon\":1},"
                  "\"init\":[{\"op\":\"cmd\",\"cmd\":\"0x11\"}]}"),
           &p, err, sizeof(err)));
    ok("省略 rotation → 0；省略 color_format → RGB565_BE（同 docs）",
       p.rotation == 0 && p.color_format == NC_PANEL_FMT_RGB565_BE &&
       p.version == 1 && p.init_delay_ms == 0 && p.init_repeat == 1);

    // 新欄位：init_delay_ms／init_repeat／reset／item has_delay
    make_json(json, sizeof(json), "2", "",
              "\"init_delay_ms\":7,\"init_repeat\":3,"
              "\"reset\":{\"high_ms\":1,\"low_ms\":2,\"post_ms\":3,\"wait_ms\":4},",
              "[{\"op\":\"cmd\",\"cmd\":\"0x11\"},"
              "{\"op\":\"inv\",\"delay_ms\":0},"
              "{\"op\":\"delay\",\"delay_ms\":9}]");
    ok("v2 欄位解析成功", nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    ok("init_delay_ms=7、init_repeat=3", p.init_delay_ms == 7 && p.init_repeat == 3);
    ok("reset 1/2/3/4", p.reset.high_ms == 1 && p.reset.low_ms == 2 &&
                        p.reset.post_ms == 3 && p.reset.wait_ms == 4);
    ok("cmd 冇 delay_ms → has_delay=0", p.n_init == 3 && p.init[0].c.has_delay == 0);
    ok("inv 明寫 delay_ms=0 → has_delay=1、delay=0",
       p.init[1].op == NC_PANEL_OP_INV && p.init[1].c.has_delay == 1 &&
       p.init[1].c.delay_ms == 0);
    ok("語意 delay = (7+0+9)×3 = 48", semantic_init_delay(&p) == 48);

    // variants 逐層疊加資料
    make_json(json, sizeof(json), "2", "",
              "\"variants\":{\"1\":[{\"cmd\":\"0xB0\"}],"
              "\"2\":[{\"cmd\":\"0xB1\",\"delay_ms\":3}]},",
              "[{\"op\":\"variant\"}]");
    ok("variants 1/2 解析成功", nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    ok("n_variants=2、各層 1 條",
       p.n_variants == 2 && p.n_variant[0] == 1 && p.n_variant[1] == 1);
    ok("layer1 0xB0 has_delay=0；layer2 0xB1 delay=3",
       p.variants[0][0].cmd == 0xB0 && p.variants[0][0].has_delay == 0 &&
       p.variants[1][0].cmd == 0xB1 && p.variants[1][0].has_delay == 1 &&
       p.variants[1][0].delay_ms == 3);

    // init_variant 要 <= 層數
    make_json(json, sizeof(json), "2", ",\"init_variant\":2",
              "\"variants\":{\"1\":[]},", "[{\"op\":\"variant\"}]");
    ok("init_variant=2 但只有 layer1 → 拒絕",
       !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_json(json, sizeof(json), "2", ",\"init_variant\":2",
              "\"variants\":{\"1\":[],\"2\":[]},", "[{\"op\":\"variant\"}]");
    ok("init_variant=2、有 layer1+2 → 接受",
       nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));

    // 連續性
    make_json(json, sizeof(json), "2", "",
              "\"variants\":{\"1\":[],\"3\":[]},", "[{\"op\":\"variant\"}]");
    ok("variants 跳層（1、3）→ 拒絕",
       !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_json(json, sizeof(json), "2", "",
              "\"variants\":{\"2\":[]},", "[{\"op\":\"variant\"}]");
    ok("variants 由 2 開始 → 拒絕",
       !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));

    // 範圍
    make_json(json, sizeof(json), "3", "", "", "[{\"op\":\"cmd\",\"cmd\":\"0x11\"}]");
    ok("version=3 → 拒絕", !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_json(json, sizeof(json), "2", "",
              "\"reset\":{\"high_ms\":1,\"bogus\":2},",
              "[{\"op\":\"cmd\",\"cmd\":\"0x11\"}]");
    ok("reset 未知欄位 → 拒絕", !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_json(json, sizeof(json), "2", "", "", "[]");
    ok("init 空 array → 拒絕", !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_json(json, sizeof(json), "2", "", "",
              "[{\"op\":\"cmd\",\"cmd\":\"0x11\",\"data\":[1.5]}]");
    ok("data 浮點 1.5 → 拒絕（唔截斷）",
       !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_json(json, sizeof(json), "2", "", "",
              "[{\"op\":\"cmd\",\"cmd\":\"0x11\",\"delay_ms\":5.5}]");
    ok("delay_ms 浮點 5.5 → 拒絕（唔截斷）",
       !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_json(json, sizeof(json), "2", "", "",
              "[{\"op\":\"cmd\",\"cmd\":\"0x11\"}]");
    {
        // width 16.5：直接砌（make_json 固定整數 width）
        const char *fj =
            "{\"version\":2,\"id\":\"X\","
            "\"transport\":{\"kind\":\"spi\",\"lanes\":1,\"dc\":true},"
            "\"panel\":{\"width\":16.5,\"height\":8,\"rotation\":0},"
            "\"madctl\":{\"rot\":[0,0,0,0],\"bgr_bit\":0},"
            "\"colmod\":{\"RGB565\":1,\"RGB888\":1},"
            "\"regs\":{\"slpout\":1,\"madctl\":1,\"colmod\":1,\"caset\":1,\"raset\":1,"
            "\"ramwr\":1,\"inv_on\":1,\"inv_off\":1,\"dispon\":1},"
            "\"init\":[{\"op\":\"cmd\",\"cmd\":\"0x11\"}]}";
        ok("panel.width 浮點 16.5 → 拒絕（唔截斷）",
           !nc_panel_parse(fj, strlen(fj), &p, err, sizeof(err)));
    }
    make_json(json, sizeof(json), "2", "", "\"init_repeat\":0,",
              "[{\"op\":\"cmd\",\"cmd\":\"0x11\"}]");
    ok("init_repeat=0 → 拒絕", !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_json(json, sizeof(json), "2", "", "\"init_delay_ms\":5001,",
              "[{\"op\":\"cmd\",\"cmd\":\"0x11\"}]");
    ok("init_delay_ms=5001 → 拒絕", !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_json(json, sizeof(json), "2", "", "\"reset\":{\"high_ms\":5001},",
              "[{\"op\":\"cmd\",\"cmd\":\"0x11\"}]");
    ok("reset.high_ms=5001 → 拒絕", !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_json(json, sizeof(json), "2", "",
              "\"variants\":{\"1\":[]},", "[{\"op\":\"variant\",\"delay_ms\":1}]");
    ok("variant op 帶 delay_ms → 拒絕",
       !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));

    // caps：init 64 OK／65 拒；data 40 OK／41 拒
    make_cmds(init, sizeof(init), 64);
    make_json(json, sizeof(json), "2", "", "", init);
    ok("init 64 條 → 接受", nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    ok("64 條 init 全部 parse（n_init=64）", p.n_init == 64);
    make_cmds(init, sizeof(init), 65);
    make_json(json, sizeof(json), "2", "", "", init);
    ok("init 65 條 → 拒絕", !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_data_cmd(init, sizeof(init), 40);
    make_json(json, sizeof(json), "2", "", "", init);
    ok("data 40 bytes → 接受", nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));
    make_data_cmd(init, sizeof(init), 41);
    make_json(json, sizeof(json), "2", "", "", init);
    ok("data 41 bytes → 拒絕", !nc_panel_parse(json, strlen(json), &p, err, sizeof(err)));

    // 舊有負面
    ok("壞 JSON → false", !nc_panel_parse("{}", 2, &p, err, sizeof(err)));
    ok("未知 init op → false", !nc_panel_parse(
        "{\"id\":\"X\",\"transport\":{\"kind\":\"spi\",\"lanes\":1,\"dc\":true},"
        "\"panel\":{\"width\":1,\"height\":1,\"rotation\":0},"
        "\"madctl\":{\"rot\":[0,0,0,0],\"bgr_bit\":0},"
        "\"colmod\":{\"RGB565\":1,\"RGB888\":1},"
        "\"regs\":{\"slpout\":1,\"madctl\":1,\"colmod\":1,\"caset\":1,\"raset\":1,"
        "\"ramwr\":1,\"inv_on\":1,\"inv_off\":1,\"dispon\":1},"
        "\"init\":[{\"op\":\"nope\"}]}", 300, &p, err, sizeof(err)));
}

// 由舊專案 TFT.py 搬過嚟的 7 個型號（ports/_panel_lib/）；數值同舊碼對照過。
static void test_panel_lib(const char *dir)
{
    printf("· 型號庫（%s）\n", dir);
    typedef struct {
        const char *id;
        uint8_t transport;
        uint8_t lanes;
        int dc;
        uint16_t w, h;
        uint8_t rot;
        uint8_t color_order;
        uint8_t invert;
        uint16_t x_off, y_off;
        uint8_t col565, col888;
        uint8_t mad0, mad1, mad2, mad3;
        uint16_t init_delay;
        uint8_t repeat;
        uint32_t reset_ms;
        int sends;
        uint32_t delay_ms;
        uint8_t nvariants;
        uint8_t bgr;
    } exp_t;
    static const exp_t exp[] = {
        { "ST7735",  NC_PANEL_TRANSPORT_SPI, 1, 1, 240, 240, 0, 0, 0, 0, 0,
          0x05, 0x06, 0x00, 0x60, 0xC0, 0xA0, 10, 1, 210, 15, 150, 0, 0x08 },
        { "GC9A01",  NC_PANEL_TRANSPORT_SPI, 1, 1, 240, 240, 0, 0, 0, 0, 0,
          0x55, 0x66, 0x08, 0x68, 0xC8, 0xA8, 10, 1, 210, 50, 500, 0, 0x08 },
        { "GC9D01",  NC_PANEL_TRANSPORT_SPI, 1, 1, 240, 240, 0, 0, 0, 0, 0,
          0x05, 0x06, 0x00, 0x60, 0xC0, 0xA0, 5, 1, 210, 49, 490, 0, 0x08 },
        { "ILI9341", NC_PANEL_TRANSPORT_SPI, 1, 1, 240, 320, 0, 0, 0, 0, 0,
          0x55, 0x66, 0x48, 0x28, 0x88, 0xE8, 10, 1, 375, 21, 330, 0, 0x08 },
        { "NV3030B", NC_PANEL_TRANSPORT_SPI, 1, 1, 240, 240, 0, 1, 1, 0, 20,
          0x05, 0x05, 0x00, 0x60, 0xC0, 0xA0, 0, 1, 270, 34, 210, 0, 0x08 },
        { "RM67162", NC_PANEL_TRANSPORT_SPI, 4, 0, 240, 536, 0, 0, 0, 0, 0,
          0x55, 0x55, 0x00, 0x60, 0xC0, 0xA0, 0, 3, 710, 18, 420, 0, 0x08 },
        { "SH8601",  NC_PANEL_TRANSPORT_SPI, 4, 0, 536, 240, 0, 0, 0, 0, 0,
          0x55, 0x55, 0xF0, 0xF0, 0xF0, 0xF0, 0, 1, 560, 7, 120, 0, 0x08 },
    };
    for (size_t i = 0; i < sizeof(exp) / sizeof(exp[0]); i++) {
        const exp_t *e = &exp[i];
        char path[512];
        snprintf(path, sizeof(path), "%s/%s.json", dir, e->id);
        size_t len = 0;
        char *json = slurp(path, &len);
        char err[96] = {0};
        nc_panel_t p;
        char name[160];
        snprintf(name, sizeof(name), "%s：檔案讀到＋parse 成功", e->id);
        if (json == NULL) {
            ok(name, 0);
            continue;
        }
        const int parsed = nc_panel_parse(json, len, &p, err, sizeof(err));
        free(json);
        ok(name, parsed);
        if (!parsed) {
            printf("      err=%s\n", err);
            continue;
        }
        snprintf(name, sizeof(name), "%s：version=2、id 同檔名一致", e->id);
        ok(name, p.version == 2 && strcmp(p.id, e->id) == 0);
        snprintf(name, sizeof(name), "%s：transport/尺寸/模式預設", e->id);
        ok(name, p.transport == e->transport && p.lanes == e->lanes &&
                 (p.dc ? 1 : 0) == e->dc && p.width == e->w && p.height == e->h &&
                 p.rotation == e->rot && p.color_order == e->color_order &&
                 p.invert == e->invert && p.x_off == e->x_off && p.y_off == e->y_off);
        snprintf(name, sizeof(name), "%s：MADCTL／COLMOD／BGR", e->id);
        ok(name, p.madctl_rot[0] == e->mad0 && p.madctl_rot[1] == e->mad1 &&
                 p.madctl_rot[2] == e->mad2 && p.madctl_rot[3] == e->mad3 &&
                 p.bgr_bit == e->bgr && p.colmod_565 == e->col565 &&
                 p.colmod_888 == e->col888);
        snprintf(name, sizeof(name), "%s：init_delay=%u、repeat=%u、reset=%u、n_variants=%u",
                 e->id, (unsigned)e->init_delay, (unsigned)e->repeat,
                 (unsigned)e->reset_ms, (unsigned)e->nvariants);
        ok(name, p.init_delay_ms == e->init_delay && p.init_repeat == e->repeat &&
                 reset_total(&p) == e->reset_ms && p.n_variants == e->nvariants);
        snprintf(name, sizeof(name), "%s：command 數=%d、init delay=%u ms（舊碼對照）",
                 e->id, e->sends, (unsigned)e->delay_ms);
        ok(name, semantic_cmd_sends(&p) == e->sends &&
                 semantic_init_delay(&p) == e->delay_ms);
    }

    // 特別數值（唔靠表）
    char path[512];
    size_t len = 0;
    char *json;
    nc_panel_t p;
    char err[96] = {0};

    snprintf(path, sizeof(path), "%s/GC9D01.json", dir);
    json = slurp(path, &len);
    ok("GC9D01：0x6E 參數 32 bytes、最後送 DISPON 0x29",
       json != NULL && nc_panel_parse(json, len, &p, err, sizeof(err)) &&
       find_cmd_len(&p, 0x6E) == 32 && has_cmd(&p, 0x29));
    free(json);

    snprintf(path, sizeof(path), "%s/GC9A01.json", dir);
    json = slurp(path, &len);
    ok("GC9A01：有 0x35 TEON、SLPOUT 0x11",
       json != NULL && nc_panel_parse(json, len, &p, err, sizeof(err)) &&
       has_cmd(&p, 0x35) && has_cmd(&p, 0x11));
    free(json);

    snprintf(path, sizeof(path), "%s/RM67162.json", dir);
    json = slurp(path, &len);
    ok("RM67162：QSPI 4 線、init_repeat=3、0x51 亮度",
       json != NULL && nc_panel_parse(json, len, &p, err, sizeof(err)) &&
       p.lanes == 4 && !p.dc && p.init_repeat == 3 && has_cmd(&p, 0x51));
    free(json);

    snprintf(path, sizeof(path), "%s/SH8601.json", dir);
    json = slurp(path, &len);
    ok("SH8601：QSPI 4 線、MADCTL 0xF0、init 有 CASET 0x2A／RASET 0x2B",
       json != NULL && nc_panel_parse(json, len, &p, err, sizeof(err)) &&
       p.lanes == 4 && !p.dc && p.madctl_rot[0] == 0xF0 &&
       has_cmd(&p, 0x2A) && has_cmd(&p, 0x2B));
    free(json);

    snprintf(path, sizeof(path), "%s/ILI9341.json", dir);
    json = slurp(path, &len);
    ok("ILI9341：reset 5/20/150/200、最後有 gamma E0/E1",
       json != NULL && nc_panel_parse(json, len, &p, err, sizeof(err)) &&
       p.reset.high_ms == 5 && p.reset.low_ms == 20 && p.reset.post_ms == 150 &&
       p.reset.wait_ms == 200 && has_cmd(&p, 0xE0) && has_cmd(&p, 0xE1));
    free(json);

    snprintf(path, sizeof(path), "%s/NV3030B.json", dir);
    json = slurp(path, &len);
    ok("NV3030B：y_offset=20、預設 BGR＋invert、reset 10/10/50/200",
       json != NULL && nc_panel_parse(json, len, &p, err, sizeof(err)) &&
       p.y_off == 20 && p.color_order == 1 && p.invert == 1 &&
       p.reset.high_ms == 10 && p.reset.low_ms == 10 && p.reset.post_ms == 50 &&
       p.reset.wait_ms == 200);
    free(json);
}

int main(int argc, char **argv)
{
    printf("panel_test — 文件化面板 descriptor（schema v2＋型號庫）\n");
    const char *libdir = (argc > 1) ? argv[1] : "ports/_panel_lib";

    test_packed();
    test_schema_v2();
    test_panel_lib(libdir);

    printf("—— %d/%d\n", checks - fails, checks);
    return fails == 0 ? 0 : 1;
}
