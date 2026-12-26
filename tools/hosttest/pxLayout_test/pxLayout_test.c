// pxLayout_test — 排版編譯器（nc_px_layout）：group.sel → dst 順序 runs 的 host 測試。
//
// 覆蓋：
//   1. 單一 group（連續鏈）與舊 plan＋pair 逐 byte 對拍
//   2. 反序 slice "31:15:-1"（舊 path 表達不到）
//   3. 隔顆 slice "::2"
//   4. 重疊寫（兩個 group 寫同一批燈的不同通道）
//   5. 500 個 group × 16×600 任意組合（run 數、覆蓋率、抽樣值）
//   6. 編譯／配對的 host 時間（僅供參考，唔係真機數字）
// clock_gettime／CLOCK_MONOTONIC 要 POSIX feature macro（gcc 13 預設 -std=c17 會收埋）
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "nc_px_layout.h"
#include "nc_px_engine.h"
#include "nc_px_show.h"

static int g_fail;

static void check(bool cond, const char *name)
{
    printf("  %s %s\n", cond ? "PASS" : "FAIL", name);
    if (!cond) {
        g_fail++;
    }
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

// 一個簡單的 program 資產：pixel_n 顆、math_now、波長 256
static void make_asset(nc_px_asset_t *a, const char *name, uint16_t pixel_n)
{
    memset(a, 0, sizeof(*a));
    a->name_id = nc_px_name_dict_global_intern(name, strlen(name));
    a->name = nc_px_name_dict_global_str(a->name_id);
    a->kind = NC_PX_ASSET_PROGRAM;
    a->pixel_hint = pixel_n;
    a->step = 1;
    a->spacing = 0;
    a->offset = 0;
    a->speed = 1;
    a->reverse = false;
    nc_px_seg_t *seg = nc_px_asset_seg_add(a);
    seg->type = NC_PX_SEG_MATH_NOW;
    seg->f = 10;
    seg->l_max = 384;
    seg->l_lim = 0;
    seg->phi = 0;
    seg->end_f = 256;
}

// 值流：固定公式（方便抽樣核對）
static void fill_vals(uint16_t *v, uint32_t n, uint32_t seed)
{
    for (uint32_t i = 0; i < n; i++) {
        v[i] = (uint16_t)((i * 37u + seed * 101u) & 0xFFFu);
    }
}

// ── [1] 單一 group 連續鏈：新舊 path 對拍 ──
static void test_single_chain(void)
{
    printf("[1] 單一 group（0:32）新舊 path 對拍\n");
    nc_px_asset_t asset;
    make_asset(&asset, "breathe", 64);
    nc_px_asset_tbl_t assets = { .n = 1, .cap = 1,
                                      .item = (nc_px_asset_t[]){ asset } };

    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 32 } };

    nc_px_group_sel_t sel[] = { { .hw = NC_PX_HW_WS2812, .slice = ":" } };
    nc_px_group_t group = { .id = 1, .name = "full", .sel = sel, .nsel = 1 };
    nc_px_map_t map = { .id = 1, .name = "matrix", .group = &group, .ngroups = 1 };

    nc_px_mode_entry_t entry = {
        .group = "matrix.full", .effect = "breathe", .write = NC_PX_WRITE_RGB,
        .has_range = false, .start = 0, .stop = 0, .step = 0,
    };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 1, .entry = &entry };

    nc_px_layout_t l;
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &l) == ESP_OK, "layout 建立");
    check(l.px == 32, "px = 32");
    check(l.njobs == 1, "1 個 job");
    check(l.nruns == 1 && l.run[0].dst == 0 && l.run[0].src == 0 && l.run[0].count == 32,
          "1 條 run：dst 0..31 / src 0..31");
    check(l.aprog[0].nv == 64, "nv = pixel_n 64（唔再 cap 256 以下的 64 也照用）");

    uint16_t vals[64];
    fill_vals(vals, 64, 3);
    uint16_t *vptrs[1] = { vals };
    uint8_t canvas[32 * 4];
    memset(canvas, 0, sizeof(canvas));
    nc_px_layout_apply(&l, vptrs, canvas);

    // 舊 path：plan＋pair_apply
    static nc_px_plan_t plan;
    static nc_px_job_t plan_jobs[1];
    check(nc_px_show_plan(&mode, &map, &assets, inv, 1, &plan, plan_jobs, 1) == ESP_OK,
          "舊 plan 建立");
    uint8_t old_canvas[32 * 4];
    memset(old_canvas, 0, sizeof(old_canvas));
    nc_px_pair_apply(&plan.job[0], vals, 64, old_canvas);
    check(memcmp(canvas, old_canvas, sizeof(canvas)) == 0, "新舊 path 逐 byte 相同");
    nc_px_layout_free(&l);
}

// ── [2] 反序 slice ──
static void test_reverse(void)
{
    printf("[2] 反序 slice（31:15:-1）\n");
    nc_px_asset_t asset;
    make_asset(&asset, "breathe", 64);
    nc_px_asset_tbl_t assets = { .n = 1, .cap = 1,
                                      .item = (nc_px_asset_t[]){ asset } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 32 } };

    nc_px_group_sel_t sel[] = { { .hw = NC_PX_HW_WS2812, .slice = "31:15:-1" } };
    nc_px_group_t group = { .id = 1, .name = "rev", .sel = sel, .nsel = 1 };
    nc_px_map_t map = { .id = 1, .name = "matrix", .group = &group, .ngroups = 1 };
    nc_px_mode_entry_t entry = {
        .group = "rev", .effect = "breathe", .write = NC_PX_WRITE_R,
    };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 1, .entry = &entry };

    nc_px_layout_t l;
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &l) == ESP_OK, "layout 建立");
    check(l.njobs == 1, "1 個 job（反序段唔會被丟棄）");
    // 反序：dst 升序時 src 遞減，兩者唔可以合併成一段 → 16 條 run（每條 1 顆）
    check(l.nruns == 16 && l.run[0].dst == 16 && l.run[0].src == 15 &&
          l.run[15].dst == 31 && l.run[15].src == 0,
          "16 條 run：dst 16..31 ← src 15..0（反序保留）");

    uint16_t vals[64];
    fill_vals(vals, 64, 1);
    uint16_t *vptrs[1] = { vals };
    uint8_t canvas[32 * 4];
    memset(canvas, 0, sizeof(canvas));
    nc_px_layout_apply(&l, vptrs, canvas);
    check(canvas[31 * 4 + 0] == (uint8_t)(vals[0] >> 4), "pixel 31 = vals[0]（反序第一顆）");
    check(canvas[16 * 4 + 0] == (uint8_t)(vals[15] >> 4), "pixel 16 = vals[15]");
    nc_px_layout_free(&l);
}

// ── [3] 隔顆 slice ──
static void test_step(void)
{
    printf("[3] 隔顆 slice（::2）\n");
    nc_px_asset_t asset;
    make_asset(&asset, "breathe", 64);
    nc_px_asset_tbl_t assets = { .n = 1, .cap = 1,
                                      .item = (nc_px_asset_t[]){ asset } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 32 } };

    nc_px_group_sel_t sel[] = { { .hw = NC_PX_HW_WS2812, .slice = "::2" } };
    nc_px_group_t group = { .id = 1, .name = "even", .sel = sel, .nsel = 1 };
    nc_px_map_t map = { .id = 1, .name = "matrix", .group = &group, .ngroups = 1 };
    nc_px_mode_entry_t entry = {
        .group = "even", .effect = "breathe", .write = NC_PX_WRITE_G,
    };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 1, .entry = &entry };

    nc_px_layout_t l;
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &l) == ESP_OK, "layout 建立");
    check(l.job[0].nled == 16, "16 顆（唔再只取 4 粒）");
    check(l.nruns == 16, "16 條 run（每顆一段）");
    uint16_t vals[64];
    fill_vals(vals, 64, 5);
    uint16_t *vptrs[1] = { vals };
    uint8_t canvas[32 * 4];
    memset(canvas, 0, sizeof(canvas));
    nc_px_layout_apply(&l, vptrs, canvas);
    bool ok = true;
    for (int k = 0; k < 16; k++) {
        if (canvas[k * 2 * 4 + 1] != (uint8_t)(vals[k] >> 4)) {
            ok = false;
        }
        if (canvas[(k * 2 + 1) * 4 + 1] != 0) {
            ok = false;
        }
    }
    check(ok, "偶數顆 = vals[k]，奇數顆不動");
    nc_px_layout_free(&l);
}

// ── [3b] range 係 group 的子集（group 大過 range；唔可以因為 tmp 太細而 skip）──
static void test_range_subset_of_group(void)
{
    printf("[3b] range 子集（group 32、range 0:16）\n");
    nc_px_asset_t asset;
    make_asset(&asset, "breathe", 64);
    nc_px_asset_tbl_t assets = { .n = 1, .cap = 1,
                                  .item = (nc_px_asset_t[]){ asset } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 32 } };

    nc_px_group_sel_t sel[] = { { .hw = NC_PX_HW_WS2812, .slice = ":" } };
    nc_px_group_t group = { .id = 1, .name = "full", .sel = sel, .nsel = 1 };
    nc_px_map_t map = { .id = 1, .name = "matrix", .group = &group, .ngroups = 1 };
    nc_px_mode_entry_t entry = {
        .group = "full", .effect = "breathe", .write = NC_PX_WRITE_RGB,
        .has_range = true, .start = 0, .stop = 16, .step = 0,
    };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 1, .entry = &entry };

    nc_px_layout_t l;
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &l) == ESP_OK,
          "layout 建立（group 大過 range 都要成功）");
    check(l.njobs == 1 && l.skipped == 0 && l.skip_empty == 0,
          "1 個 job、冇 skip");
    check(l.nruns == 1 && l.run[0].dst == 0 && l.run[0].src == 0 && l.run[0].count == 16,
          "16 條：dst 0..15 / src 0..15");
    nc_px_layout_free(&l);
}

// ── [4] 重疊寫（R 與 G 兩個 job 打同一批燈）──
static void test_overlap(void)
{
    printf("[4] 重疊寫（同一批燈：job0 寫 R、job1 寫 G）\n");
    nc_px_asset_t a0;
    nc_px_asset_t a1;
    make_asset(&a0, "red", 16);
    make_asset(&a1, "green", 16);
    nc_px_asset_tbl_t assets = { .n = 2, .cap = 2,
                                      .item = (nc_px_asset_t[]){ a0, a1 } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 8 } };

    nc_px_group_sel_t s0[] = { { .hw = NC_PX_HW_WS2812, .slice = "0:8" } };
    nc_px_group_sel_t s1[] = { { .hw = NC_PX_HW_WS2812, .slice = "0:8" } };
    nc_px_group_t groups[2] = {
        { .id = 1, .name = "g0", .sel = s0, .nsel = 1 },
        { .id = 2, .name = "g1", .sel = s1, .nsel = 1 },
    };
    nc_px_map_t map = { .id = 1, .name = "m", .group = groups, .ngroups = 2 };
    nc_px_mode_entry_t entries[2] = {
        { .group = "g0", .effect = "red", .write = NC_PX_WRITE_R },
        { .group = "g1", .effect = "green", .write = NC_PX_WRITE_G },
    };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 2, .entry = entries };

    nc_px_layout_t l;
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &l) == ESP_OK, "layout 建立");
    uint16_t v0[16];
    uint16_t v1[16];
    fill_vals(v0, 16, 2);
    fill_vals(v1, 16, 9);
    uint16_t *vptrs[2] = { v0, v1 };
    uint8_t canvas[8 * 4];
    memset(canvas, 0, sizeof(canvas));
    nc_px_layout_apply(&l, vptrs, canvas);
    bool ok = true;
    for (int k = 0; k < 8; k++) {
        if (canvas[k * 4 + 0] != (uint8_t)(v0[k] >> 4)) {
            ok = false;
        }
        if (canvas[k * 4 + 1] != (uint8_t)(v1[k] >> 4)) {
            ok = false;
        }
    }
    check(ok, "R 來自 job0、G 來自 job1，互不清走");
    nc_px_layout_free(&l);
}

// ── [5] 500 個 group × 16×600 任意組合 ──
static void test_500_groups(void)
{
    printf("[5] 500 個 group（16×600 = 9,600 px，隨機組合）\n");
    enum { PX = 9600 };
    nc_px_asset_t asset;
    make_asset(&asset, "breathe", 64);
    nc_px_asset_tbl_t assets = { .n = 1, .cap = 1,
                                      .item = (nc_px_asset_t[]){ asset } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = PX } };

    enum { NG = 500 };
    static char slices[NG][NC_PX_SLICE_MAX];
    static nc_px_group_sel_t sels[NG];
    static nc_px_group_t groups[NG];
    static nc_px_mode_entry_t entries[NG];
    static char names[NG][NC_PX_LAYER_NAME_MAX];
    static char eff[NG][NC_PX_LAYER_NAME_MAX];

    // 把 9,600 px 由頭到尾切成 500 段（長度 2–120，總和 = PX），次序打亂
    uint32_t lens[NG];
    uint32_t rem = 9600;
    uint32_t seed = 12345;
    for (int i = 0; i < NG - 1; i++) {
        seed = seed * 1103515245u + 12345u;
        const uint32_t choices[] = { 2, 3, 12, 19, 40, 120 };
        uint32_t ln = choices[(seed >> 16) % 6];
        if (ln > rem - (uint32_t)(NG - 1 - i)) {
            ln = 1;
        }
        lens[i] = ln;
        rem -= ln;
    }
    lens[NG - 1] = rem;
    // 隨機排列段落次序（group 之間任意跳）
    for (int i = NG - 1; i > 0; i--) {
        seed = seed * 1103515245u + 12345u;
        const int j = (int)((seed >> 8) % (uint32_t)(i + 1));
        const uint32_t t = lens[i];
        lens[i] = lens[j];
        lens[j] = t;
    }
    uint32_t pos = 0;
    for (int i = 0; i < NG; i++) {
        const uint32_t ln = lens[i];
        snprintf(slices[i], sizeof(slices[i]), "%u:%u", (unsigned)pos, (unsigned)(pos + ln));
        sels[i].hw = NC_PX_HW_WS2812;
        memcpy(sels[i].slice, slices[i], sizeof(sels[i].slice));
        snprintf(names[i], sizeof(names[i]), "g%d", i);
        snprintf(eff[i], sizeof(eff[i]), "breathe");
        groups[i].id = (uint8_t)(i & 0xFF);
        groups[i].name_id = nc_px_name_dict_global_intern(names[i], strlen(names[i]));
        groups[i].name = nc_px_name_dict_global_str(groups[i].name_id);
        groups[i].sel = &sels[i];
        groups[i].nsel = 1;
        entries[i].group_id = nc_px_name_dict_global_intern(names[i], strlen(names[i]));
        entries[i].group = nc_px_name_dict_global_str(entries[i].group_id);
        entries[i].effect_id = nc_px_name_dict_global_intern(eff[i], strlen(eff[i]));
        entries[i].effect = nc_px_name_dict_global_str(entries[i].effect_id);
        entries[i].write = NC_PX_WRITE_RGB;
        pos += ln;
    }
    check(pos == PX, "切段總和 = 9,600");
    nc_px_map_t map = { .id = 1, .name = "big", .group = groups, .ngroups = NG };
    nc_px_mode_t mode = { .id = 1, .name = "big", .nentry = NG, .entry = entries };

    nc_px_layout_t l;
    const double t0 = now_ms();
    const esp_err_t e = nc_px_layout_build(&mode, &map, &assets, inv, 1, &l);
    const double t1 = now_ms();
    check(e == ESP_OK, "layout 建立（500 個條目）");
    check(l.px == PX, "px = 9,600");
    check(l.njobs == NG, "500 個 job（唔再截 8）");
    check(l.aprog[0].nv == 64, "值流 64 值（共用一個 asset）");
    uint32_t covered = 0;
    for (uint32_t r = 0; r < l.nruns; r++) {
        covered += l.run[r].count;
    }
    check(covered == PX, "run 覆蓋 9,600 顆");
    check(l.nruns >= 500 && l.nruns <= PX, "run 數合理（>=500 段）");

    // 抽樣：每條 run 的 dst/src 對應正確（dst 升序、src 與 group 次序一致）
    bool mono = true;
    for (uint32_t r = 1; r < l.nruns; r++) {
        if (l.run[r].dst < l.run[r - 1].dst) {
            mono = false;
        }
    }
    check(mono, "runs dst 嚴格非遞減");

    static uint16_t vals[64];
    fill_vals(vals, 64, 7);
    uint16_t *vptrs[1] = { vals };
    static uint8_t canvas[PX * 4];
    memset(canvas, 0, sizeof(canvas));
    const double t2 = now_ms();
    nc_px_layout_apply(&l, vptrs, canvas);
    const double t3 = now_ms();
    // 抽 20 顆核對
    bool spot = true;
    for (uint32_t r = 0; r < l.nruns && spot; r += (l.nruns / 20 + 1)) {
        const nc_px_lrun_t *run = &l.run[r];
        const uint32_t x = run->count / 2;
        const uint32_t k = run->src + x;
        const uint8_t want = (uint8_t)(vals[(3u * k) % 64] >> 4);   // rgb：R = vals[3k]
        if (canvas[(run->dst + x) * 4 + 0] != want) {
            spot = false;
        }
    }
    check(spot, "抽樣 20 顆：dst ← vals[src] 正確");

    printf("  build %.2f ms、apply %.2f ms（host x86，含 500 段隨機次序）\n",
           t1 - t0, t3 - t2);

    // 6 B 表 vs run 路徑（同一份 layout、同一個 canvas；host 數字只睇方向，
    // 真機要用 tools/layout_bench.py 量）
    check(l.nflat == PX, "9,600 px 全部展開（1 顆 1 筆）");
    nc_px_layout_t lr = l;
    lr.flat = NULL;
    lr.nflat = 0;
    const uint32_t reps = 50;
    double f_ms = 0.0;
    double r_ms = 0.0;
    for (int round = 0; round < 2; round++) {
        const double a0 = now_ms();
        for (uint32_t i = 0; i < reps; i++) {
            nc_px_layout_apply(&l, vptrs, canvas);
        }
        const double a1 = now_ms();
        for (uint32_t i = 0; i < reps; i++) {
            nc_px_layout_apply(&lr, vptrs, canvas);
        }
        const double a2 = now_ms();
        f_ms = (a1 - a0) / (double)reps;
        r_ms = (a2 - a1) / (double)reps;
    }
    printf("  apply：6 B 表 %.3f ms、runs %.3f ms（%.2f×，host 參考）\n",
           f_ms, r_ms, (f_ms > 0.0) ? (r_ms / f_ms) : 0.0);
    nc_px_layout_free(&l);
}


// ── [6] 由真實 map／mode JSON（500 組）走完整條：count → pool → parse → compile ──
static void test_json_500(void)
{
    printf("[6] 500 組 map／mode JSON → parse → compile\n");
    enum { NG = 500, PX = 9600 };
    // 組 JSON：500 個 group，每組一段連續 slice（長度由 2..120 變化）
    size_t cap = 64u + NG * 220u;
    char *map_js = malloc(cap);
    char *mode_js = malloc(cap);
    if (map_js == NULL || mode_js == NULL) {
        free(map_js);
        free(mode_js);
        check(false, "malloc");
        return;
    }
    size_t n = 0;
    n += (size_t)snprintf(map_js + n, cap - n, "{\"id\":1,\"name\":\"big\",\"groups\":[");
    uint32_t pos = 0;
    uint32_t expect_jobs = 0;
    static const uint32_t lens[6] = { 2, 3, 12, 19, 40, 120 };
    for (int i = 0; i < NG; i++) {
        uint32_t ln = lens[i % 6];
        if (pos + ln > PX) {
            ln = PX - pos;
        }
        if (ln > 0) {
            expect_jobs++;
        }
        n += (size_t)snprintf(map_js + n, cap - n,
                              "%s{\"id\":%d,\"name\":\"g%d\",\"sel\":[{\"type\":\"ws2812\","
                              "\"sel\":\"%u:%u\"}]}",
                              (i == 0) ? "" : ",", i + 1, i, (unsigned)pos,
                              (unsigned)(pos + ln));
        pos += ln;
    }
    snprintf(map_js + n, cap - n, "]}");
    n = 0;
    n += (size_t)snprintf(mode_js + n, cap - n, "{\"id\":1,\"name\":\"big\",\"map\":[");
    for (int i = 0; i < NG; i++) {
        n += (size_t)snprintf(mode_js + n, cap - n,
                              "%s{\"group\":\"g%d\",\"effect\":\"breathe\",\"write\":\"rgb\"}",
                              (i == 0) ? "" : ",", i);
    }
    snprintf(mode_js + n, cap - n, "]}");

    uint32_t ng = 0;
    uint32_t ns = 0;
    check(nc_px_map_count(map_js, strlen(map_js), &ng, &ns) == ESP_OK, "map count");
    check(ng == NG && ns == NG, "count = 500 組／500 段");
    nc_px_group_t *grp = calloc(ng ? ng : 1, sizeof(*grp));
    nc_px_group_sel_t *sel = calloc(ns ? ns : 1, sizeof(*sel));
    nc_px_map_pool_t pool = { .group = grp, .cap_group = ng, .sel = sel, .cap_sel = ns ? ns : 1 };
    nc_px_map_t map;
    check(nc_px_map_parse(map_js, strlen(map_js), &pool, &map) == ESP_OK, "map parse");
    check(map.ngroups == NG, "map 500 組");

    uint32_t ne = 0;
    check(nc_px_mode_count(mode_js, strlen(mode_js), &ne) == ESP_OK, "mode count");
    check(ne == NG, "mode count = 500");
    nc_px_mode_entry_t *ent = calloc(ne ? ne : 1, sizeof(*ent));
    nc_px_mode_t mode;
    check(nc_px_mode_parse(mode_js, strlen(mode_js), ent, ne, &mode) == ESP_OK, "mode parse");
    check(mode.nentry == NG, "mode 500 條目");

    nc_px_asset_t asset;
    make_asset(&asset, "breathe", 64);
    nc_px_asset_tbl_t assets = { .n = 1, .cap = 1,
                                      .item = (nc_px_asset_t[]){ asset } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = PX } };

    nc_px_layout_t l;
    const double t0 = now_ms();
    const esp_err_t e = nc_px_layout_build(&mode, &map, &assets, inv, 1, &l);
    const double t1 = now_ms();
    check(e == ESP_OK, "由 JSON 直接 compile");
    check(l.njobs == expect_jobs, "job 數 = 非空組數（500 組內）");
    check(l.px == PX, "px = 9,600");
    uint32_t covered = 0;
    for (uint32_t r = 0; r < l.nruns; r++) {
        covered += l.run[r].count;
    }
    check(covered == PX, "run 覆蓋 9,600");
    printf("  JSON→compile %.2f ms（%u 組→%u job、%u runs，含 parse）\n",
           t1 - t0, (unsigned)NG, (unsigned)l.njobs, (unsigned)l.nruns);
    nc_px_layout_free(&l);
    free(grp);
    free(sel);
    free(ent);
    free(map_js);
    free(mode_js);
}


// 複製一個 asset（連 segments）：seg_off 指向全域 segment pool，直接改原 asset 的 segment
// 會影響其他測試；所以每個欄位測試都用獨立 clone。
static void clone_asset(nc_px_asset_t *dst, const nc_px_asset_t *src)
{
    *dst = *src;
    dst->nseg = 0;
    for (uint16_t i = 0; i < src->nseg; i++) {
        const nc_px_seg_t *s = nc_px_asset_seg(src, i);
        nc_px_seg_t *d = nc_px_asset_seg_add(dst);
        if (s != NULL && d != NULL) {
            *d = *s;
        }
    }
}

static uint32_t hash_one_asset(const nc_px_asset_t *a)
{
    nc_px_asset_tbl_t t = { .n = 1, .cap = 1, .item = (nc_px_asset_t *)a };
    return nc_px_layout_assets_hash(&t);
}

// nc_px_asset_seg() 對外唯讀；測試要改自己 clone 出嚟嗰份（唔影響原 asset）。
static nc_px_seg_t *first_seg_mut(nc_px_asset_t *a)
{
    return (nc_px_seg_t *)(uintptr_t)nc_px_asset_seg(a, 0);
}

// 測試用 key 公式（同 nc_px_layout.c 一樣：FNV-1a over 6 × u32 LE）。
static uint32_t expect_cache_key(uint32_t mode_hash, uint32_t map_hash, uint32_t px,
                                 uint32_t assets_hash, uint32_t ver, uint32_t nce)
{
    const uint32_t v[6] = { mode_hash, map_hash, px, assets_hash, ver, nce };
    uint32_t h = 2166136261u;
    for (int i = 0; i < 6; i++) {
        for (int k = 0; k < 4; k++) {
            h ^= (uint8_t)(v[i] >> (k * 8));
            h *= 16777619u;
        }
    }
    return h;
}

// ── [7] 組合快取：存檔／讀回（同一 key）逐項一致；key 唔夾要拒絕 ──
static void test_cache_roundtrip(void)
{
    printf("[7] 組合快取：save → load\n");
    nc_px_asset_t asset;
    make_asset(&asset, "breathe", 64);
    nc_px_asset_tbl_t assets = { .n = 1, .cap = 1,
                                      .item = (nc_px_asset_t[]){ asset } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 64 } };

    nc_px_group_sel_t sel[] = { { .hw = NC_PX_HW_WS2812, .slice = ":" } };
    nc_px_group_t group = { .id = 1, .name = "full", .sel = sel, .nsel = 1 };
    nc_px_map_t map = { .id = 1, .name = "m", .group = &group, .ngroups = 1, .hash = 0x1111 };
    nc_px_mode_entry_t entry = { .group = "full", .effect = "breathe",
                                 .write = NC_PX_WRITE_RGB };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 1, .entry = &entry, .hash = 0x2222 };

    nc_px_layout_t a;
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &a) == ESP_OK, "建立");
    // 內容 key：paint 用 nc_px_layout_assets_hash() 計效果表指紋（呢度直接由表計）。
    const uint32_t assets_hash = nc_px_layout_assets_hash(&assets);
    const uint32_t key = nc_px_layout_cache_key(mode.hash, map.hash, 64u, assets_hash);
    const char *path = "/tmp/pxlayout_cache_test.bin";
    const char *tmp = "/tmp/pxlayout_cache_test.bin.tmp";
    struct stat st;
    check(nc_px_layout_save(&a, path, key) == ESP_OK, "存檔");
    check(stat(path, &st) == 0, "存檔後正式檔存在");
    check(stat(tmp, &st) != 0, "存檔後冇留 .tmp");

    nc_px_layout_t b;
    check(nc_px_layout_load(&b, path, key, &assets) == ESP_OK, "讀回");
    check(b.px == a.px && b.njobs == a.njobs && b.nruns == a.nruns && b.nvals == a.nvals,
          "尺寸／條目／段數一致");
    check(b.job[0].write == a.job[0].write && b.job[0].nled == a.job[0].nled,
          "job 一致");
    check(b.run[0].dst == a.run[0].dst && b.run[0].count == a.run[0].count &&
          b.run[0].src == a.run[0].src, "run 一致");
    check(b.aprog[0].nv == a.aprog[0].nv, "值流長度一致");

    uint16_t vals[64];
    fill_vals(vals, 64, 4);
    uint16_t *vp[1] = { vals };
    uint8_t ca[64 * 4], cb[64 * 4];
    memset(ca, 0, sizeof(ca));
    memset(cb, 0, sizeof(cb));
    nc_px_layout_apply(&a, vp, ca);
    nc_px_layout_apply(&b, vp, cb);
    check(memcmp(ca, cb, sizeof(ca)) == 0, "配對結果逐 byte 相同");

    nc_px_layout_t c;
    check(nc_px_layout_load(&c, path, key ^ 1u, &assets) == ESP_ERR_INVALID_STATE,
          "key 唔夾 → 拒絕（由呼叫端重建）");

    // 覆寫（同一路徑、新 key）：remove → rename 成功；舊 key 讀唔到、新 key 讀到。
    const uint32_t key2 = nc_px_layout_cache_key(mode.hash, map.hash, 65u, assets_hash);
    check(nc_px_layout_save(&a, path, key2) == ESP_OK, "覆寫存檔（remove → rename）");
    check(stat(tmp, &st) != 0, "覆寫後冇留 .tmp");
    nc_px_layout_t d;
    check(nc_px_layout_load(&d, path, key2, &assets) == ESP_OK, "覆寫後讀新 key");
    nc_px_layout_free(&d);
    check(nc_px_layout_load(&d, path, key, &assets) == ESP_ERR_INVALID_STATE,
          "覆寫後舊 key 被拒");

    // 失敗路徑：父目錄唔存在 → 開唔到 .tmp；唔會留正式檔。
    const char *bad = "/tmp/pxlayout_no_such_dir_xyz/bad.ncc";
    check(nc_px_layout_save(&a, bad, key) != ESP_OK, "開唔到 tmp → 失敗");
    check(stat(bad, &st) != 0, "失敗後冇正式檔");

    nc_px_layout_free(&a);
    nc_px_layout_free(&b);
    (void)remove(path);
    (void)remove(tmp);
}


// ── [14] cache key：完整內容輸入（pixel_hint／kind／seg／version／NCE 值數）──
static uint32_t s_test_nce_values;
static uint32_t test_nce_fn(void)
{
    return s_test_nce_values;
}

static void test_cache_key(void)
{
    printf("[14] cache key：內容輸入敏感度（ver=5）\n");
    check(NC_PX_LAYOUT_CACHE_VER == 5u, "NC_PX_LAYOUT_CACHE_VER == 5（舊 content-key cache 自動失效）");

    nc_px_asset_t base;
    make_asset(&base, "keyA", 64);
    const uint32_t h0 = hash_one_asset(&base);
    check(hash_one_asset(&base) == h0, "assets_hash 決定性");
    check(nc_px_asset_seg(&base, 0) != NULL, "base 有 segment");

    // 相同內容、segments 放喺 pool 另一位置（seg_off 唔同）→ hash 一樣：
    // 內容 hash，唔係 pointer／offset hash。
    nc_px_asset_t clone;
    clone_asset(&clone, &base);
    check(hash_one_asset(&clone) == h0, "相同內容（seg_off 唔同）→ 同 hash");

    // 影響 layout 的每個欄位改少少 → assets_hash 都要變。
    nc_px_asset_t m = base;
    m.pixel_hint = 65;
    const uint32_t h_ph = hash_one_asset(&m);
    check(h_ph != h0, "pixel_hint 改 → assets_hash 變");

    m = base;
    m.kind = NC_PX_ASSET_NCE;
    const uint32_t h_kind = hash_one_asset(&m);
    check(h_kind != h0, "kind 改 → assets_hash 變");

    m = base;
    m.name_id = nc_px_name_dict_global_intern("keyB", 4);
    check(hash_one_asset(&m) != h0, "name_id 改 → assets_hash 變");

    m = base; m.step = 2;
    check(hash_one_asset(&m) != h0, "step 改 → assets_hash 變");
    m = base; m.spacing = 1;
    check(hash_one_asset(&m) != h0, "spacing 改 → assets_hash 變");
    m = base; m.offset = 1;
    check(hash_one_asset(&m) != h0, "offset 改 → assets_hash 變");
    m = base; m.speed = 2;
    check(hash_one_asset(&m) != h0, "speed 改 → assets_hash 變");
    m = base; m.reverse = true;
    check(hash_one_asset(&m) != h0, "reverse 改 → assets_hash 變");

    // nseg：加多一段（內容唔同）。
    clone_asset(&m, &base);
    nc_px_seg_t *ns = nc_px_asset_seg_add(&m);
    if (ns != NULL) {
        *ns = *nc_px_asset_seg(&base, 0);
    }
    check(hash_one_asset(&m) != h0, "nseg 改 → assets_hash 變");

    // 全部 7 個 segment 欄位：逐個改，hash 都要變。
    nc_px_seg_t *sg;
    clone_asset(&m, &base); sg = first_seg_mut(&m); sg->type = NC_PX_SEG_SQUARE_WAVE_NOW;
    check(hash_one_asset(&m) != h0, "seg.type 改 → assets_hash 變");
    clone_asset(&m, &base); sg = first_seg_mut(&m); sg->f = 11;
    const uint32_t h_seg = hash_one_asset(&m);
    check(h_seg != h0, "seg.f 改 → assets_hash 變");
    clone_asset(&m, &base); sg = first_seg_mut(&m); sg->l_max = 385;
    check(hash_one_asset(&m) != h0, "seg.l_max 改 → assets_hash 變");
    clone_asset(&m, &base); sg = first_seg_mut(&m); sg->l_lim = 1;
    check(hash_one_asset(&m) != h0, "seg.l_lim 改 → assets_hash 變");
    clone_asset(&m, &base); sg = first_seg_mut(&m); sg->phi = 1;
    check(hash_one_asset(&m) != h0, "seg.phi 改 → assets_hash 變");
    clone_asset(&m, &base); sg = first_seg_mut(&m); sg->end_f = 257;
    check(hash_one_asset(&m) != h0, "seg.end_f 改 → assets_hash 變");
    clone_asset(&m, &base); sg = first_seg_mut(&m); sg->pulse = 2048;
    check(hash_one_asset(&m) != h0, "seg.pulse 改 → assets_hash 變");

    // 表內資產數目亦係內容（重複一份）。
    nc_px_asset_t two[2];
    two[0] = base;
    two[1] = clone;
    nc_px_asset_tbl_t t2 = { .n = 2, .cap = 2, .item = two };
    check(nc_px_layout_assets_hash(&t2) != h0, "資產數目改 → assets_hash 變");

    // key 由 6 個輸入組成：mode_hash／map_hash／px／assets_hash／ver／NCE 值數。
    const uint32_t k0 = nc_px_layout_cache_key(0x1111u, 0x2222u, 64u, h0);
    check(k0 == expect_cache_key(0x1111u, 0x2222u, 64u, h0, NC_PX_LAYOUT_CACHE_VER, 0u),
          "key = FNV(mode, map, px, assets_hash, ver, NCE 值數)");
    check(k0 != expect_cache_key(0x1111u, 0x2222u, 64u, h0,
                                 NC_PX_LAYOUT_CACHE_VER - 1u, 0u),
          "版本入 key（ver 3 的 key 一定唔同）");
    check(nc_px_layout_cache_key(0x1111u, 0x2222u, 64u, h_ph) != k0,
          "pixel_hint 改 → key 變");
    check(nc_px_layout_cache_key(0x1111u, 0x2222u, 64u, h_kind) != k0,
          "kind 改 → key 變");
    check(nc_px_layout_cache_key(0x1111u, 0x2222u, 64u, h_seg) != k0,
          "seg.f 改 → key 變");
    check(nc_px_layout_cache_key(0x1113u, 0x2222u, 64u, h0) != k0, "mode_hash 改 → key 變");
    check(nc_px_layout_cache_key(0x1111u, 0x2223u, 64u, h0) != k0, "map_hash 改 → key 變");
    check(nc_px_layout_cache_key(0x1111u, 0x2222u, 65u, h0) != k0, "px 改 → key 變");
    check(nc_px_layout_cache_key(0x1111u, 0x2222u, 64u, h0 ^ 1u) != k0,
          "assets_hash 改 → key 變");

    // NCE runtime 值數（layout.c 的 s_nce_values）：
    // 未註冊 = 0；註冊後一改即 key 變。
    s_test_nce_values = 0;
    nc_px_layout_set_nce_values(test_nce_fn);
    check(nc_px_layout_cache_key(0x1111u, 0x2222u, 64u, h0) == k0,
          "NCE 值數 0 → 同未註冊一樣");
    s_test_nce_values = 64;
    const uint32_t k_nce = nc_px_layout_cache_key(0x1111u, 0x2222u, 64u, h0);
    check(k_nce != k0, "NCE 值數 0 → 64：key 變");
    check(k_nce == expect_cache_key(0x1111u, 0x2222u, 64u, h0,
                                    NC_PX_LAYOUT_CACHE_VER, 64u),
          "NCE 值數入 key");
    nc_px_layout_set_nce_values(NULL);
}


// ── [15] layout cache 檔名規則：layout_<mode_id:04x>.ncst（4 位 hex）；legacy <8hex>.ncc 只作 migration ──
static void test_cache_file_key(void)
{
    printf("[15] layout cache 檔名（layout_<mode_id:04x>.ncst；legacy <8hex>.ncc migration）\n");
    char nm[64];
    uint32_t mid = 0;
    check(nc_px_layout_cache_payload_name(1, nm, sizeof nm) && strcmp(nm, "layout_0001.ncst") == 0,
          "payload name = layout_0001.ncst");
    check(nc_px_layout_cache_payload_name(7, nm, sizeof nm) && strcmp(nm, "layout_0007.ncst") == 0,
          "payload name = layout_0007.ncst");
    check(nc_px_layout_cache_payload_name(10, nm, sizeof nm) && strcmp(nm, "layout_000a.ncst") == 0,
          "mode 10（0x000a）→ layout_000a.ncst（4 位 hex）");
    check(nc_px_layout_cache_payload_name(65535, nm, sizeof nm) && strcmp(nm, "layout_ffff.ncst") == 0,
          "payload name = layout_ffff.ncst");
    check(!nc_px_layout_cache_payload_name(65536, nm, sizeof nm), "mode id > 0xFFFF 回 false");
    check(nc_px_layout_cache_payload_mode("layout_0007.ncst", &mid) && mid == 7u,
          "layout_0007.ncst → mode 7");
    check(nc_px_layout_cache_payload_mode("layout_000a.ncst", &mid) && mid == 10u,
          "layout_000a.ncst → mode 10");
    check(nc_px_layout_cache_payload_mode("layout_ffff.ncst", &mid) && mid == 65535u,
          "layout_ffff.ncst → mode 65535");
    check(!nc_px_layout_cache_payload_mode("schedule.ncst", NULL), "schedule.ncst 唔當 layout");
    check(!nc_px_layout_cache_payload_mode("layout_7.ncst", NULL), "舊未補零 layout_7.ncst 唔當新 layout");
    check(!nc_px_layout_cache_payload_mode("layout_.ncst", NULL), "冇 id 唔收");
    check(!nc_px_layout_cache_payload_mode("layout_0007.ncc", NULL), "舊 .ncc 唔當新 layout");
    check(!nc_px_layout_cache_payload_mode("layout_0007.ncst.bak", NULL), ".bak 唔收");
    check(!nc_px_layout_cache_payload_mode("layout_000g.ncst", NULL), "非 hex id 唔收");
    check(!nc_px_layout_cache_payload_mode("layout_000A.ncst", NULL), "大寫唔係 canonical 4 位小寫 hex");
    check(!nc_px_layout_cache_payload_mode("layout_00001.ncst", NULL), "5 位 hex 唔收");
    check(!nc_px_layout_cache_payload_mode(NULL, NULL), "NULL 唔收");
    check(!nc_px_layout_cache_payload_name(7, NULL, 0), "cap 0 回 false");
    /* legacy content-key recognizer（migration 清理用） */
    uint32_t k = 0;
    check(nc_px_layout_cache_file_key("deadbeef.ncc", &k) && k == 0xdeadbeefu,
          "legacy deadbeef.ncc → key 0xdeadbeef");
    check(nc_px_layout_cache_file_key("DEADBEEF.ncc", &k) && k == 0xdeadbeefu,
          "大寫 hex 都得");
    check(!nc_px_layout_cache_file_key("schedule.ncc", NULL), "schedule.ncc 唔當 layout");
    check(!nc_px_layout_cache_file_key("names.ncc", NULL), "names.ncc 唔當 layout");
    check(!nc_px_layout_cache_file_key("deadbee.ncc", NULL), "7 位 hex 唔收");
    check(!nc_px_layout_cache_file_key("deadbeef0.ncc", NULL), "9 位 hex 唔收");
    check(!nc_px_layout_cache_file_key("deadbeeg.ncc", NULL), "非 hex 唔收");
    check(!nc_px_layout_cache_file_key("deadbeef.layout", NULL), "舊 .layout 唔當 layout cache");
    check(!nc_px_layout_cache_file_key("deadbeef.ncc.bak", NULL), ".bak 唔收");
    check(!nc_px_layout_cache_file_key("deadbeef.ncc.tmp", NULL), ".tmp 唔收");
    check(!nc_px_layout_cache_file_key("deadbeef.ncst", NULL), "legacy 唔收 .ncst");
    check(!nc_px_layout_cache_file_key("", NULL), "空字串唔收");
    check(!nc_px_layout_cache_file_key(NULL, NULL), "NULL 唔收");
}


// ── [9] 群組重疊：同一顆被兩個 entry 寫到，現在是疊加還是最後贏？ ──
static void test_overlap_same_channel(void)
{
    printf("[9] 群組重疊（A=0:4、B=2:5，重疊 2、3）\n");
    nc_px_asset_t assetA, assetB;
    make_asset(&assetA, "A", 4);
    make_asset(&assetB, "B", 4);
    nc_px_asset_tbl_t assets = { .n = 2, .cap = 2,
                                      .item = (nc_px_asset_t[]){ assetA, assetB } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 5 } };

    nc_px_group_sel_t selA[] = { { .hw = NC_PX_HW_WS2812, .slice = "0:4" } };
    nc_px_group_sel_t selB[] = { { .hw = NC_PX_HW_WS2812, .slice = "2:5" } };
    nc_px_group_t groups[2] = {
        { .id = 1, .name = "A", .sel = selA, .nsel = 1 },
        { .id = 2, .name = "B", .sel = selB, .nsel = 1 },
    };
    nc_px_map_t map = { .id = 1, .name = "m", .group = groups, .ngroups = 2 };
    nc_px_mode_entry_t entries[2] = {
        { .group = "A", .effect = "A", .write = NC_PX_WRITE_RGB },
        { .group = "B", .effect = "B", .write = NC_PX_WRITE_RGB },
    };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 2, .entry = entries };
    nc_px_layout_t lay;
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &lay) == ESP_OK, "建立");
    printf("  jobs=%u runs=%u\n", (unsigned)lay.njobs, (unsigned)lay.nruns);

    // A 全部 0x100、B 全部 0x200
    uint16_t va[8], vb[8];
    for (int i = 0; i < 8; i++) { va[i] = 0x100; vb[i] = 0x200; }
    uint16_t *vp[2] = { va, vb };
    uint8_t out[5 * 4] = { 0 };
    nc_px_layout_apply(&lay, vp, out);
    for (int px = 0; px < 5; px++) {
        printf("  px%d: R=%u G=%u B=%u\n", px, out[px * 4 + 0], out[px * 4 + 1], out[px * 4 + 2]);
    }
    nc_px_layout_free(&lay);
}


// ── [11] apply4 抖動：4 子幀平均 ≈ 12-bit>>4 ──
static void test_apply4(void)
{
    printf("[11] apply4 抖動（4 子幀）\n");
    nc_px_asset_t a;
    make_asset(&a, "w", 4);
    nc_px_asset_tbl_t assets = { .n = 1, .cap = 1,
                                      .item = (nc_px_asset_t[]){ a } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 4 } };
    nc_px_group_sel_t sel[] = { { .hw = NC_PX_HW_WS2812, .slice = ":" } };
    nc_px_group_t g = { .id = 1, .name = "full", .sel = sel, .nsel = 1 };
    nc_px_map_t map = { .id = 1, .name = "m", .group = &g, .ngroups = 1 };
    nc_px_mode_entry_t en = { .group = "full", .effect = "w", .write = NC_PX_WRITE_RGB };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 1, .entry = &en };
    nc_px_layout_t lay;
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &lay) == ESP_OK, "建立");
    uint16_t v[4] = { 4095, 2048, 17, 1234 };
    uint16_t *vp[1] = { v };
    uint8_t o[4][16];
    uint8_t *outs[4] = { o[0], o[1], o[2], o[3] };
    memset(o, 0, sizeof(o));
    nc_px_layout_apply4(&lay, vp, outs, 4, 0);
    bool ok = true;
    for (int px = 0; px < 4; px++) {
        const uint32_t idx = (3u * (uint32_t)px) % 4u;   // rgb stride = 3，nv = 4
        const uint32_t want = ((uint32_t)v[idx] + 8u) >> 4;
        uint32_t sum = 0;
        for (int sf = 0; sf < 4; sf++) {
            sum += o[sf][px * 4 + 0];
        }
        const uint32_t avg = (sum + 2u) >> 2;
        if (avg + 1 < want || avg > want + 1) {
            ok = false;
        }
    }
    check(ok, "4 子幀平均 = 12-bit>>4（±1）");
    nc_px_layout_free(&lay);
}

// ── [12] 6 B 落點表：同 run 路徑逐 byte 相同（混合 write／重疊／stride）──
// 這張表是衍生資料：runs 係真相，表只係把「每顆一筆」攤平。任何一個 byte 唔同
// 就係回歸——用戶見到嘅畫面要靠它。
static void test_flat6_matches_runs(void)
{
    printf("[12] 6 B 落點表（對拍 run 路徑）\n");
    nc_px_asset_t a, b;
    make_asset(&a, "A", 24);          // rgb 8 顆剛好 24 個值
    make_asset(&b, "B", 8);
    nc_px_asset_tbl_t assets = { .n = 2, .cap = 2,
                                      .item = (nc_px_asset_t[]){ a, b } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 8 } };
    // g0 全鏈寫 rgb；g1 隔顆只寫紅（同 g0 重疊 → 後寫贏）；g2 前半寫 rgbw
    nc_px_group_sel_t s0[] = { { .hw = NC_PX_HW_WS2812, .slice = ":" } };
    nc_px_group_sel_t s1[] = { { .hw = NC_PX_HW_WS2812, .slice = "::2" } };
    nc_px_group_sel_t s2[] = { { .hw = NC_PX_HW_WS2812, .slice = "0:8:2" } };
    nc_px_group_t groups[3] = {
        { .id = 1, .name = "g0", .sel = s0, .nsel = 1 },
        { .id = 2, .name = "g1", .sel = s1, .nsel = 1 },
        { .id = 3, .name = "g2", .sel = s2, .nsel = 1 },
    };
    nc_px_map_t map = { .id = 1, .name = "m", .group = groups, .ngroups = 3 };
    nc_px_mode_entry_t en[3] = {
        { .group = "g0", .effect = "A", .write = NC_PX_WRITE_RGB },
        { .group = "g1", .effect = "B", .write = NC_PX_WRITE_R },
        { .group = "g2", .effect = "A", .write = NC_PX_WRITE_RGBW },
    };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 3, .entry = en };
    nc_px_layout_t lay;
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &lay) == ESP_OK, "建立");
    check(sizeof(nc_px_flat6_t) == 6, "nc_px_flat6_t 就係 6 B");
    // 2026-12-02 起 flat 表改「按需」：runs ≤ NC_PX_APPLY_RUNS_MAX（64）時 build 唔展開，
    // apply 直接行 runs（換場預建由 38 ms → 18.5 ms，見 status §7.550）。
    check(lay.nflat == 0, "runs ≤ 64：build 之後唔展開 6 B 表（按需）");
    check(nc_px_layout_flatify(&lay) == ESP_OK, "按需 flatify 成功");
    uint32_t total = 0;
    for (uint32_t r = 0; r < lay.nruns; r++) {
        total += lay.run[r].count;
    }
    check(lay.nflat == total, "表長度 = Σ run.count（重疊的顆都保留）");
    check(nc_px_layout_flat_bytes(&lay) == (size_t)lay.nflat * 6u, "flat_bytes = nflat × 6");

    uint16_t va[24], vb[8];
    for (int i = 0; i < 24; i++) {
        va[i] = (uint16_t)(0x100 + i * 7);
    }
    for (int i = 0; i < 8; i++) {
        vb[i] = (uint16_t)(0x800 + i * 3);
    }
    uint16_t *vp[2] = { va, vb };

    uint8_t out_flat[8 * 4], out_runs[8 * 4];
    memset(out_flat, 0xAA, sizeof(out_flat));
    memset(out_runs, 0xAA, sizeof(out_runs));
    nc_px_layout_apply(&lay, vp, out_flat);       // 6 B 表
    nc_px_layout_t lr = lay;                     // 同一份 layout，強制行 run 路徑
    lr.flat = NULL;
    lr.nflat = 0;
    nc_px_layout_apply(&lr, vp, out_runs);
    check(memcmp(out_flat, out_runs, sizeof(out_flat)) == 0, "8-bit 寫入：逐 byte 一樣");

    bool same = true;
    for (uint32_t ph = 0; ph < 4; ph++) {
        for (uint8_t sf = 0; sf < 4; sf++) {
            uint8_t d1[8 * 4], d2[8 * 4];
            memset(d1, 0x5A, sizeof(d1));
            memset(d2, 0x5A, sizeof(d2));
            nc_px_layout_apply_dither(&lay, vp, d1, 4, sf, ph);
            nc_px_layout_apply_dither(&lr, vp, d2, 4, sf, ph);
            if (memcmp(d1, d2, sizeof(d1)) != 0) {
                same = false;
            }
        }
    }
    check(same, "抖動寫入：4 子幀 × 4 phase 全部一樣");

    // 邊界：px 超過 16-bit 就唔展開（唔可以靜靜截斷），apply 照行 runs
    nc_px_layout_t t;
    if (nc_px_layout_build(&mode, &map, &assets, inv, 1, &t) == ESP_OK) {
        t.px = 70000;
        check(nc_px_layout_flatify(&t) == ESP_ERR_INVALID_SIZE, "px > 65,535 → 拒絕展開");
        check(t.nflat == 0 && t.flat == NULL, "拒絕之後冇表（nflat = 0）");
        uint8_t o1[8 * 4], o2[8 * 4];
        memset(o1, 0x33, sizeof(o1));
        memset(o2, 0x33, sizeof(o2));
        nc_px_layout_apply(&t, vp, o1);
        nc_px_layout_apply(&lay, vp, o2);
        check(memcmp(o1, o2, sizeof(o1)) == 0, "冇表時 apply 照行 runs，結果一樣");
        nc_px_layout_free(&t);
    }
    nc_px_layout_free(&lay);
}

// ── [13] 40 個效果（舊上限 32）：資產表／aprog 都按實際數量配置 ──
// 每個效果寫自己 4 顆，40 × 4 = 160 顆 ＝ 160 筆表（冇重疊）。
static void test_many_effects(void)
{
    printf("[13] 40 個效果（舊上限 32）\n");
    const uint16_t n = 40;
    nc_px_asset_tbl_t *t = nc_px_asset_tbl_alloc(n);
    check(t != NULL, "資產表：按 40 個配置（表頭 ＋ 40 × 每項）");
    if (t == NULL) {
        return;
    }
    t->n = n;
    for (uint16_t i = 0; i < n; i++) {
        char name[16];
        snprintf(name, sizeof(name), "e%u", (unsigned)i);
        make_asset(&t->item[i], name, 4);
    }
    nc_px_group_t *grp = calloc(n, sizeof(*grp));
    nc_px_group_sel_t *sels = calloc(n, sizeof(*sels));
    nc_px_mode_entry_t *en = calloc(n, sizeof(*en));
    if (grp == NULL || sels == NULL || en == NULL) {
        check(false, "暫存配置");
        nc_px_asset_tbl_free(t);
        free(grp);
        free(sels);
        free(en);
        return;
    }
    for (uint16_t i = 0; i < n; i++) {
        grp[i].id = (uint16_t)(i + 1);
        char nb[24], eb[24];
        snprintf(nb, sizeof(nb), "g%u", (unsigned)i);
        snprintf(eb, sizeof(eb), "e%u", (unsigned)i);
        grp[i].name = nc_px_name_dict_global_intern_cstr(nb);
        grp[i].name_id = nc_px_name_dict_global_intern(nb, strlen(nb));
        grp[i].sel = &sels[i];
        grp[i].nsel = 1;
        sels[i].hw = NC_PX_HW_WS2812;
        snprintf(sels[i].slice, sizeof(sels[i].slice), "%u:%u",
                 (unsigned)(i * 4u), (unsigned)(i * 4u + 4u));
        en[i].group = nc_px_name_dict_global_intern_cstr(nb);
        en[i].group_id = nc_px_name_dict_global_intern(nb, strlen(nb));
        en[i].effect = nc_px_name_dict_global_intern_cstr(eb);
        en[i].effect_id = nc_px_name_dict_global_intern(eb, strlen(eb));
        en[i].write = NC_PX_WRITE_RGB;
    }
    nc_px_map_t map = { .id = 1, .name = "m", .group = grp, .ngroups = n };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = n, .entry = en };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = n * 4u } };
    nc_px_layout_t lay;
    check(nc_px_layout_build(&mode, &map, t, inv, 1, &lay) == ESP_OK, "建立");
    check(lay.naprog == n, "aprog 數 = 40（唔再截 32）");
    check(lay.skipped == 0, "冇 skip");
    // 40 條 run 仍然 ≤ 64 → build 唔展開；按需 flatify 之後才 160 筆。
    check(lay.nflat == 0, "runs = 40 ≤ 64：按需政策下唔展開");
    check(nc_px_layout_flatify(&lay) == ESP_OK, "按需 flatify 成功");
    check(lay.nflat == (uint32_t)n * 4u, "6 B 表 = 40 × 4 = 160 筆");
    nc_px_layout_free(&lay);
    nc_px_asset_tbl_free(t);
    free(grp);
    free(sels);
    free(en);
}


// ── [13] apply_range 分段 == 一次過 apply ──
static void test_apply_range(void)
{
    printf("[13] apply_range 分段\n");
    nc_px_asset_t a, b;
    make_asset(&a, "A", 24);
    make_asset(&b, "B", 8);
    nc_px_asset_tbl_t assets = { .n = 2, .cap = 2,
                                 .item = (nc_px_asset_t[]){ a, b } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 8 } };
    nc_px_group_sel_t s0[] = { { .hw = NC_PX_HW_WS2812, .slice = ":" } };
    nc_px_group_t g = { .id = 1, .name = "g0", .sel = s0, .nsel = 1 };
    nc_px_map_t map = { .id = 1, .name = "m", .group = &g, .ngroups = 1 };
    nc_px_mode_entry_t en = { .group = "g0", .effect = "A", .write = NC_PX_WRITE_RGB };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 1, .entry = &en };
    nc_px_layout_t lay;
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &lay) == ESP_OK, "建立");
    check(nc_px_layout_flatify(&lay) == ESP_OK, "按需 flatify");
    check(lay.nflat > 0, "有 flat 表");
    uint16_t va[24];
    for (int i = 0; i < 24; i++) {
        va[i] = (uint16_t)(0x300 + i * 5);
    }
    uint16_t *vp[1] = { va };
    uint8_t whole[8 * 4], parts[8 * 4];
    memset(whole, 0x11, sizeof(whole));
    memset(parts, 0x22, sizeof(parts));
    (void)nc_px_layout_apply(&lay, vp, whole);
    uint32_t off = 0;
    for (uint32_t k = 0; k < 5; k++) {
        const uint32_t n = (lay.nflat + 4u) / 5u;
        (void)nc_px_layout_apply_range(&lay, vp, parts, off, n);
        off += n;
    }
    check(memcmp(whole, parts, sizeof(whole)) == 0, "分段 == 一次過（逐 byte）");
    nc_px_layout_free(&lay);
}

// ── [16] .nce 緩衝值數：mode.params.pixel_n 在配對（build layout）前生效 ──
static void test_nce_pixel_n(void)
{
    printf("[16] .nce pixel_n：配對前邏輯值數\n");
    nc_px_asset_t a;
    make_asset(&a, "nceA", 64);
    a.kind = NC_PX_ASSET_NCE;             // 阻值由信箱提供，唔 compile program
    nc_px_asset_tbl_t assets = { .n = 1, .cap = 1,
                                 .item = (nc_px_asset_t[]){ a } };
    const nc_px_hw_inv_t inv[] = { { .hw = NC_PX_HW_WS2812, .base = 0, .px = 16 } };
    nc_px_group_sel_t sel[] = { { .hw = NC_PX_HW_WS2812, .slice = ":" } };
    nc_px_group_t group = { .id = 1, .name = "full", .sel = sel, .nsel = 1 };
    nc_px_map_t map = { .id = 1, .name = "mock16", .group = &group, .ngroups = 1 };
    nc_px_mode_entry_t en = {
        .group = "full", .effect = "nceA", .write = NC_PX_WRITE_R,
    };
    nc_px_mode_t mode = { .id = 1, .name = "m", .nentry = 1, .entry = &en };
    nc_px_layout_t lay;

    s_test_nce_values = 64;               // 信箱 bytes＝64 values
    nc_px_layout_set_nce_values(test_nce_fn);
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &lay) == ESP_OK,
          "冇 pixel_n：照信箱值數");
    check(lay.aprog[0].nv == 64, "冇 pixel_n：nv = 信箱 64");
    nc_px_layout_free(&lay);

    mode.nparam = 1;
    mode.param[0].effect_id = a.name_id;
    mode.param[0].key_id = nc_px_name_dict_global_intern("pixel_n", 7);
    mode.param[0].value = 8;              // 只取 64 個 mailbox values 的頭 8 個
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &lay) == ESP_OK,
          "pixel_n=8：build layout 成功");
    check(lay.aprog[0].nv == 8, "pixel_n=8：配對用 nv = 8（配對前已生效）");
    nc_px_layout_free(&lay);

    mode.param[0].value = 100;            // 大過 mailbox：夾返 64
    check(nc_px_layout_build(&mode, &map, &assets, inv, 1, &lay) == ESP_OK,
          "pixel_n=100 > mailbox：build 成功");
    check(lay.aprog[0].nv == 64, "pixel_n 大過信箱：夾返 mailbox 64");
    nc_px_layout_free(&lay);
    nc_px_layout_set_nce_values(NULL);
}

static void test_cross_breath(void)
{
    const char *doc =
        "{\"name\":\"left\",\"pixel_n\":3,\"step\":1,\"program\":["
        "{\"type\":\"cross_breath\",\"cycle_frames\":8,\"path_start\":0,"
        "\"path_length\":3,\"path_total\":6,\"l_lim\":10,\"l_max\":1010,"
        "\"swipe\":800,\"comet\":4095,\"end_Time\":16}]}";
    nc_px_asset_clear();
    nc_px_engine_tables_init();
    check(nc_px_asset_add_json(doc, strlen(doc), "left") == ESP_OK, "跨板呼吸解析");
    const nc_px_asset_t *left = nc_px_asset_find("left");
    if (!left) { check(false, "缺少 left"); return; }
    nc_px_asset_t right = *left;
    right.nseg = 0;
    nc_px_seg_t *seg = nc_px_asset_seg_add(&right);
    if (!seg) { check(false, "缺少 right"); return; }
    *seg = *nc_px_asset_seg(left, 0);
    seg->path_start = 3;
    nc_px_aprog_t a = {.asset=left, .nv=3}, b = {.asset=&right, .nv=3};
    check(nc_px_engine_program_compile(left, &a.prog) == ESP_OK &&
          nc_px_engine_program_compile(&right, &b.prog) == ESP_OK, "兩板編譯");
    uint16_t v[6] = {0};
    for (unsigned t = 0; t < 17; t++) {
        if (nc_px_aprog_vals(&a, t, v, 3) != 3 || nc_px_aprog_vals(&b, t, v + 3, 3) != 3) {
            check(false, "兩板輸出長度");
            break;
        }
        if (t == 0 || t == 16) check(v[0] == 800 && !v[1] && !v[5], "掃光起點及循環");
        if (t == 3) check(v[2] == 800 && !v[3], "跨板前");
        if (t == 4) check(v[3] == 800 && !v[4], "跨板後");
        if (t == 8) check(v[0] == 4095 && v[1] == 10, "彗星及呼吸低點");
        if (t == 11) check(v[2] > v[3] && v[3] > v[4], "跨板彗星分數混合");
        if (t == 12) check(v[3] == 4095 && v[0] == 1009, "12-bit 峰值");
        if (t == 15) check(v[5] > v[0] && v[0] > v[1], "尾端回到起點");
    }
    // 來源 rgbVirtualBranchDirectedIndex 對 6 粒燈嘅順序。向內最後重疊係原實作行為。
    const unsigned order[][6] = {{0,1,2,3,4,5}, {5,4,3,2,1,0}, {2,3,1,4,0,5}, {0,4,1,3,2,2}};
    seg->cycle_frames = 6;
    bool ok = true;
    for (unsigned d = 0; d < 4; ++d) {
        seg->direction = d;
        for (unsigned start = 0; start < 6; start += 3) {
            seg->path_start = start;
            for (unsigned t = 0; t < 6; t++) {
                nc_px_aprog_vals(&b, t, v, 3);
                nc_px_aprog_vals(&b, t + 6, v + 3, 3);
                for (unsigned i = 0; i < 3; ++i) {
                    bool on = false;
                    for (unsigned k = 0; k <= t; k++) on |= order[d][k] == start + i;
                    ok &= v[i] == (on ? 800 : 0);
                    ok &= (v[i+3] == 4095) == (order[d][t] == start + i);
                }
            }
        }
    }
    check(ok, "全局四方向掃光及彗星接位");
    nc_px_engine_program_free(&a.prog);
    nc_px_engine_program_free(&b.prog);
}

// 由 Python 傳入轉換後嘅原生 JSON，逐格核對分色同抖動。
static int story_test(unsigned n, unsigned steps, unsigned count, unsigned max_level)
{
    char *line = NULL;
    size_t cap = 0;
    nc_px_group_t group[32];
    nc_px_group_sel_t sel[256];
    nc_px_map_pool_t pool = {.group=group, .cap_group=32, .sel=sel, .cap_sel=256};
    nc_px_map_t map;
    nc_px_mode_entry_t entries[96];
    nc_px_mode_t mode;
    nc_px_engine_tables_init();
    if (n < 1 || n > 256 || count > 96 || !count || getline(&line, &cap, stdin) < 0 ||
        nc_px_asset_add_json(line, strlen(line), NULL) != ESP_OK || nc_px_asset_count() != (int)count ||
        getline(&line, &cap, stdin) < 0 || nc_px_map_parse(line, strlen(line), &pool, &map) != ESP_OK ||
        getline(&line, &cap, stdin) < 0 || nc_px_mode_parse(line, strlen(line), entries, 96, &mode) != ESP_OK ||
        mode.nentry != count) return 2;
    free(line);
    nc_px_asset_t items[96];
    for (unsigned i = 0; i < count; ++i) items[i] = *nc_px_asset_at(i);
    nc_px_asset_tbl_t assets = {.item=items, .n=count, .cap=count};
    nc_px_hw_inv_t inv = {.hw=NC_PX_HW_WS2812, .px=n};
    nc_px_layout_t lay;
    if (nc_px_layout_build(&mode, &map, &assets, &inv, 1, &lay) != ESP_OK ||
        lay.naprog != count || nc_px_layout_needs_clear(&lay) || lay.px != n) return 3;
    uint16_t v[96][256], *vp[96], raw[256*4];
    for (unsigned i = 0; i < count; ++i) vp[i]=v[i];
    uint8_t frames[4][256*4], *dst[] = {frames[0],frames[1],frames[2],frames[3]}, one[256*4];
    for (unsigned t = 0; t < steps; ++t) {
        if (t == 1500 && nc_px_layout_flatify(&lay) != ESP_OK) return 4;
        uint32_t nf = lay.nflat;
        if (t < 1500) lay.nflat = 0;
        for (unsigned ch = 0; ch < count; ch++)
            if (nc_px_aprog_vals(&lay.aprog[ch], t, vp[ch], n) != lay.aprog[ch].nv) return 5;
        memset(raw, 0xff, sizeof raw);
        memset(frames, 0xaa, sizeof frames);
        nc_px_layout_apply12(&lay, vp, raw);
        nc_px_layout_apply4(&lay, vp, dst, 4, t);
        for (unsigned sf = 0; sf < 4; ++sf) {
            memset(one, 0xaa, sizeof one);
            nc_px_layout_apply_dither(&lay, vp, one, 4, sf, t);
            if (memcmp(one, dst[sf], n*4)) return 6;
            for (unsigned i = 0; i < n*4; i++) {
                if (i%4 == 3) { if (one[i] != 0) return 7; continue; }
                if (raw[i] > max_level || one[i] != (raw[i]>>4) + (((sf+t)%4) < ((raw[i]%16+2)/4))) return 8;
            }
        }
        lay.nflat = nf;
        if (steps != 3000) {
            uint32_t hash = 2166136261u;
            for (unsigned i = 0; i < n * 4; i++) hash = (hash ^ raw[i]) * 16777619u;
            printf("%u\n", hash);
        } else if (t == 0 || t == 218 || t == 219 || t == 300 || t == 1200 || t == 2100)
            printf("%u %u %u %u\n", t, raw[0], raw[1], raw[2]);
    }
    nc_px_layout_free(&lay);
    return 0;
}

// 直接讀 ZIP 中的 map / mode，驗證多路 RGB 的選取順序與值數。
static int nce_story(const char *name, unsigned values, unsigned params)
{
    nc_px_group_t group;
    nc_px_group_sel_t sel[4];
    nc_px_map_pool_t pool = {.group=&group, .cap_group=1, .sel=sel, .cap_sel=4};
    nc_px_map_t map;
    nc_px_mode_entry_t entry;
    nc_px_mode_t mode;
    char *line = NULL;
    size_t cap = 0;
    if (getline(&line, &cap, stdin) < 0 || nc_px_map_parse(line, strlen(line), &pool, &map) != ESP_OK ||
        getline(&line, &cap, stdin) < 0 || nc_px_mode_parse(line, strlen(line), &entry, 1, &mode) != ESP_OK ||
        mode.nentry != 1 || mode.nparam != params) return 2;
    free(line);
    nc_px_asset_t a;
    make_asset(&a, name, 567);
    a.kind = NC_PX_ASSET_NCE;
    nc_px_asset_tbl_t assets = {.item=&a, .n=1, .cap=1};
    nc_px_hw_inv_t inv = {.hw=NC_PX_HW_WS2812, .px=189};
    nc_px_layout_t lay;
    s_test_nce_values = 567;
    nc_px_layout_set_nce_values(test_nce_fn);
    if (nc_px_layout_build(&mode,&map,&assets,&inv,1,&lay) != ESP_OK ||
        lay.naprog != 1 || lay.skipped || lay.aprog[0].nv != values) return 3;
    uint16_t input[567], *vp[] = {input}, raw[189*4] = {0};
    for (unsigned i=0; i<567; ++i) input[i]=i+1;
    nc_px_layout_apply12(&lay,vp,raw);
    unsigned found=0;
    for (unsigned i=0; i<189; ++i) {
        if (!raw[4*i]) continue;
        for (unsigned j=0; j<3; ++j)
            if (raw[4*i+j] != ++found) return 4;
        printf("%u ", i);
    }
    nc_px_layout_free(&lay);
    return found == values ? 0 : 5;
}

int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1],"nce")) return nce_story(argv[2],atoi(argv[3]),atoi(argv[4]));
    if (argc >= 2) return story_test((unsigned)atoi(argv[1]), argc >= 3 ? (unsigned)atoi(argv[2]) : 3000,
                                    argc == 4 ? (unsigned)atoi(argv[3]) : 3, argc == 4 ? 1152 : 960);
    test_single_chain();
    test_reverse();
    test_step();
    test_range_subset_of_group();
    test_overlap_same_channel();
    test_apply4();
    test_apply_range();
    test_flat6_matches_runs();
    test_many_effects();
    test_500_groups();
    test_json_500();
    test_cache_roundtrip();
    test_cache_key();
    test_cache_file_key();
    test_overlap();
    test_nce_pixel_n();
    test_cross_breath();
    printf("\n%s（%d 個失敗）\n", g_fail ? "FAIL" : "ALL PASS", g_fail);
    return g_fail ? 1 : 0;
}
