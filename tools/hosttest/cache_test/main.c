// cache_test — 統一快取 registry／狀態登記（nc_cache_tbl）host 測試。
// final v2：manager 只係 state registry＋lookup dispatch；冇 data／KV／get／peek／
// needs_rebuild。覆蓋：owner 閘、publish/gen/bytes、STALE/clear、lookup ops、
// on_path_changed 前綴（含 exact 根）、note ring（容量 16／filter／normalize／drops）、
// status JSON 契約、非法 slot／cap 安全。
#include <stdio.h>
#include <string.h>

#include "nc_cache_tbl.h"

static int s_fail;

#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);          \
            s_fail++;                                                    \
        }                                                                \
    } while (0)

static const void *find_kind(uint32_t kind, const char *q, void *ctx)
{
    (void)ctx;
    if (kind == 0) {
        if (strcmp(q, "alpha") == 0) return "A";
        if (strcmp(q, "beta") == 0) return "B";
    }
    return NULL;
}
static const void *at_kind(uint32_t kind, uint32_t i, void *ctx)
{
    (void)ctx;
    if (kind == 0) return (i == 0) ? "A" : ((i == 1) ? "B" : NULL);
    return NULL;
}
static uint32_t cnt_kind(uint32_t kind, void *ctx)
{
    (void)ctx;
    return (kind == 0) ? 2u : 0u;
}

static char s_note_paths[64][64];
static bool s_note_present[64];
static int s_note_n;
static void test_note_hook(const char *p, bool present)
{
    if (s_note_n < 64) {
        snprintf(s_note_paths[s_note_n], sizeof s_note_paths[0], "%s", p);
        s_note_present[s_note_n] = present;
    }
    s_note_n++;
}
static void note_reset(void)
{
    nc_cache_tbl_set_file_hook(NULL);
    memset(s_note_paths, 0, sizeof s_note_paths);
    memset(s_note_present, 0, sizeof s_note_present);
    s_note_n = 0;
}

static void publish_all_valid(void)
{
    (void)nc_cache_tbl_publish(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_BOOT,
                               NC_CACHE_TBL_VALID, 1, 0, 0, 0);
    (void)nc_cache_tbl_publish(NC_CACHE_TBL_UI_PAGES, NC_CACHE_TBL_OWNER_LVGL,
                               NC_CACHE_TBL_VALID, 1, 0, 0, 0);
    (void)nc_cache_tbl_publish(NC_CACHE_TBL_PX_ASSETS, NC_CACHE_TBL_OWNER_PIXEL_PAINT,
                               NC_CACHE_TBL_VALID, 1, 0, 0, 0);
    (void)nc_cache_tbl_publish(NC_CACHE_TBL_PX_MODE_CATALOG, NC_CACHE_TBL_OWNER_MODE,
                               NC_CACHE_TBL_VALID, 1, 0, 0, 0);
    (void)nc_cache_tbl_publish(NC_CACHE_TBL_PX_NAMES, NC_CACHE_TBL_OWNER_PIXEL_PAINT,
                               NC_CACHE_TBL_VALID, 1, 0, 0, 0);
    (void)nc_cache_tbl_publish(NC_CACHE_TBL_PX_LAYOUT, NC_CACHE_TBL_OWNER_PIXEL_PAINT,
                               NC_CACHE_TBL_VALID, 1, 0, 0, 0);
    (void)nc_cache_tbl_publish(NC_CACHE_TBL_RES_INDEX, NC_CACHE_TBL_OWNER_FILE_ACTION,
                               NC_CACHE_TBL_VALID, 1, 0, 0, 0);
}

static void expect_px(const char *ctx, nc_cache_tbl_state_t want)
{
    const nc_cache_tbl_slot_t px[] = {
        NC_CACHE_TBL_PX_ASSETS, NC_CACHE_TBL_PX_NAMES,
        NC_CACHE_TBL_PX_MODE_CATALOG, NC_CACHE_TBL_PX_LAYOUT,
    };
    for (unsigned i = 0; i < sizeof(px) / sizeof(px[0]); i++) {
        if (nc_cache_tbl_state(px[i]) != want) {
            printf("FAIL %s: px slot %u state=%s want=%s\n", ctx, i,
                   nc_cache_tbl_state_name(nc_cache_tbl_state(px[i])),
                   nc_cache_tbl_state_name(want));
            s_fail++;
        }
    }
}

int main(void)
{
    char buf[4096];
    const uint32_t k1 = 0x12345678u;

    nc_cache_tbl_reset_all();
    note_reset();

    /* 初始：全部 EMPTY；status JSON 形狀（final v2 冇 n／data/KV） */
    const size_t n0 = nc_cache_tbl_status_json(buf, sizeof buf);
    CHECK(n0 > 0);
    CHECK(strstr(buf, "\"cache\":{\"slots\":{") != NULL);
    CHECK(strstr(buf, "\"cfg\":{\"state\":\"valid\",\"key\":0") == NULL);
    CHECK(strstr(buf, "\"px_layout\":{\"state\":\"empty\"") != NULL);
    CHECK(strstr(buf, "\"n\":") == NULL);

    /* owner mapping（owner 係邏輯角色，唔係 task；見 header） */
    CHECK(nc_cache_tbl_slot_owner_id(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_OWNER_BOOT);
    CHECK(nc_cache_tbl_slot_owner_id(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_OWNER_LVGL);
    CHECK(nc_cache_tbl_slot_owner_id(NC_CACHE_TBL_PX_ASSETS) == NC_CACHE_TBL_OWNER_PIXEL_PAINT);
    CHECK(nc_cache_tbl_slot_owner_id(NC_CACHE_TBL_PX_MODE_CATALOG) == NC_CACHE_TBL_OWNER_MODE);
    CHECK(nc_cache_tbl_slot_owner_id(NC_CACHE_TBL_RES_INDEX) == NC_CACHE_TBL_OWNER_FILE_ACTION);
    CHECK(strcmp(nc_cache_tbl_slot_owner(NC_CACHE_TBL_PX_LAYOUT), "pixel_paint") == 0);

    /* publish + owner 閘：錯 owner 要被拒（denied++），唔改狀態 */
    CHECK(nc_cache_tbl_publish(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_LVGL,
                               NC_CACHE_TBL_VALID, k1, 0, 120, 3) == 0);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_EMPTY);
    uint32_t g = nc_cache_tbl_publish(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_BOOT,
                                      NC_CACHE_TBL_VALID, k1, 0, 120, 3);
    CHECK(g == 1);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_key(NC_CACHE_TBL_CFG) == k1);
    CHECK(nc_cache_tbl_gen(NC_CACHE_TBL_CFG) == 1);
    CHECK(nc_cache_tbl_bytes(NC_CACHE_TBL_CFG) == 3);
    CHECK(nc_cache_tbl_status_json(buf, sizeof buf) > 0);
    CHECK(strstr(buf, "\"cfg\":{\"state\":\"valid\",\"key\":305419896,\"gen\":1,"
                      "\"us\":120,\"hit\":0,\"miss\":0,\"bytes\":3,\"denied\":1,"
                      "\"owner\":\"boot\"}") != NULL);

    /* second publish → gen 自動 +1；gen 指定；STALE 唔收；clear 保留 gen／統計 */
    g = nc_cache_tbl_publish(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_BOOT,
                             NC_CACHE_TBL_VALID, k1 + 1, 0, 90, 4);
    CHECK(g == 2);
    g = nc_cache_tbl_publish(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_BOOT,
                             NC_CACHE_TBL_VALID, k1 + 2, 7, 80, 5);
    CHECK(g == 7);
    CHECK(nc_cache_tbl_publish(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_BOOT,
                               NC_CACHE_TBL_STALE, 1, 0, 0, 0) == 0);
    CHECK(nc_cache_tbl_clear(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_LVGL) == false);
    CHECK(nc_cache_tbl_clear(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_BOOT) == true);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_EMPTY);
    CHECK(nc_cache_tbl_gen(NC_CACHE_TBL_CFG) == 7);      // clear 保留 gen
    CHECK(nc_cache_tbl_key(NC_CACHE_TBL_CFG) == 0);
    CHECK(nc_cache_tbl_bytes(NC_CACHE_TBL_CFG) == 0);

    /* STALE：VALID → STALE；EMPTY／DEFAULT 唔轉；publish 恢復 VALID、gen+1 */
    nc_cache_tbl_reset_all();
    CHECK(nc_cache_tbl_mark_stale(NC_CACHE_TBL_UI_PAGES, "empty") == false);
    CHECK(nc_cache_tbl_publish(NC_CACHE_TBL_UI_PAGES, NC_CACHE_TBL_OWNER_LVGL,
                               NC_CACHE_TBL_DEFAULT, 0xAAu, 0, 9, 0) == 1);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_DEFAULT);
    CHECK(nc_cache_tbl_mark_stale(NC_CACHE_TBL_UI_PAGES, "default") == false);
    CHECK(nc_cache_tbl_publish(NC_CACHE_TBL_UI_PAGES, NC_CACHE_TBL_OWNER_LVGL,
                               NC_CACHE_TBL_VALID, 42, 0, 5, 2) == 2);
    CHECK(nc_cache_tbl_mark_stale(NC_CACHE_TBL_UI_PAGES, "test") == true);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_STALE);
    CHECK(nc_cache_tbl_mark_stale(NC_CACHE_TBL_UI_PAGES, "again") == false);
    CHECK(nc_cache_tbl_clear(NC_CACHE_TBL_UI_PAGES, NC_CACHE_TBL_OWNER_LVGL) == true);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_EMPTY);

    /* lookup ops：owner 登記；find／at／count 經 manager 搜；NULL query 唔計 hit */
    nc_cache_tbl_reset_all();
    nc_cache_tbl_lookup_t ops = { .find = find_kind, .at = at_kind, .count = cnt_kind, .ctx = NULL };
    CHECK(nc_cache_tbl_set_lookup(NC_CACHE_TBL_RES_INDEX, NC_CACHE_TBL_OWNER_LVGL, &ops) == false);
    CHECK(nc_cache_tbl_set_lookup(NC_CACHE_TBL_RES_INDEX, NC_CACHE_TBL_OWNER_FILE_ACTION, &ops) == true);
    CHECK(nc_cache_tbl_set_lookup(NC_CACHE_TBL_RES_INDEX, NC_CACHE_TBL_OWNER_FILE_ACTION, NULL) == false);
    CHECK(nc_cache_tbl_publish(NC_CACHE_TBL_RES_INDEX, NC_CACHE_TBL_OWNER_FILE_ACTION,
                               NC_CACHE_TBL_VALID, 7, 0, 1, 0) == 1);
    CHECK(strcmp((const char *)nc_cache_tbl_find(NC_CACHE_TBL_RES_INDEX, 0, "alpha"), "A") == 0);
    CHECK(nc_cache_tbl_find(NC_CACHE_TBL_RES_INDEX, 0, "nope") == NULL);
    CHECK(nc_cache_tbl_find(NC_CACHE_TBL_RES_INDEX, 0, NULL) == NULL);
    CHECK(nc_cache_tbl_count(NC_CACHE_TBL_RES_INDEX, 0) == 2);
    CHECK(strcmp((const char *)nc_cache_tbl_at(NC_CACHE_TBL_RES_INDEX, 0, 1), "B") == 0);
    CHECK(nc_cache_tbl_at(NC_CACHE_TBL_RES_INDEX, 0, 9) == NULL);
    CHECK(nc_cache_tbl_status_json(buf, sizeof buf) > 0);
    CHECK(strstr(buf, "\"res_index\":{\"state\":\"valid\",\"key\":7,\"gen\":1,\"us\":1,"
                      "\"hit\":5,\"miss\":0,\"bytes\":0,\"denied\":1,\"owner\":\"file_action\"}") != NULL);
    (void)nc_cache_tbl_clear(NC_CACHE_TBL_RES_INDEX, NC_CACHE_TBL_OWNER_FILE_ACTION);
    /* clear 保留 lookup ops：EMPTY 下 find 仍經 ops 回值（但計 miss） */
    CHECK(strcmp((const char *)nc_cache_tbl_find(NC_CACHE_TBL_RES_INDEX, 0, "alpha"), "A") == 0);

    /* on_path_changed 前綴矩陣（final：exact 根都算） */
    nc_cache_tbl_reset_all();
    publish_all_valid();
    nc_cache_tbl_on_path_changed("/pixel/map/m.json");
    expect_px("pixel child", NC_CACHE_TBL_STALE);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_RES_INDEX) == NC_CACHE_TBL_STALE);

    nc_cache_tbl_reset_all();
    publish_all_valid();
    nc_cache_tbl_on_path_changed("/pixel");              // exact root
    expect_px("pixel root", NC_CACHE_TBL_STALE);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_RES_INDEX) == NC_CACHE_TBL_STALE);

    nc_cache_tbl_reset_all();
    publish_all_valid();
    nc_cache_tbl_on_path_changed("/data/pixel/x.json");
    expect_px("data/pixel child", NC_CACHE_TBL_STALE);

    nc_cache_tbl_reset_all();
    publish_all_valid();
    nc_cache_tbl_on_path_changed("/ui/pages/a.json");
    expect_px("ui child", NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_STALE);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_RES_INDEX) == NC_CACHE_TBL_STALE);

    nc_cache_tbl_reset_all();
    publish_all_valid();
    nc_cache_tbl_on_path_changed("/ui");                 // exact root
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_STALE);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_PX_LAYOUT) == NC_CACHE_TBL_VALID);

    nc_cache_tbl_reset_all();
    publish_all_valid();
    nc_cache_tbl_on_path_changed("/config/system.json");
    expect_px("config child", NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_STALE);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_RES_INDEX) == NC_CACHE_TBL_STALE);

    nc_cache_tbl_reset_all();
    publish_all_valid();
    nc_cache_tbl_on_path_changed("/config");             // exact root
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_STALE);

    nc_cache_tbl_reset_all();
    publish_all_valid();
    nc_cache_tbl_on_path_changed("/cache/cfg.ncst");     // derived cache：唔 mark 源 slot
    expect_px("cache child", NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_RES_INDEX) == NC_CACHE_TBL_VALID);
    nc_cache_tbl_on_path_changed("/data/cache/x.ncst");
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_RES_INDEX) == NC_CACHE_TBL_VALID);

    nc_cache_tbl_reset_all();
    publish_all_valid();
    nc_cache_tbl_on_path_changed("/other/x.txt");
    expect_px("other", NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_RES_INDEX) == NC_CACHE_TBL_STALE);

    /* 檔案索引 note hook：filter／normalize／pending→hook／次序 */
    nc_cache_tbl_reset_all();
    note_reset();
    nc_cache_tbl_note_file("/cache/nope.tmp");          // filter
    nc_cache_tbl_note_file("/cache/nope.bak");          // filter
    nc_cache_tbl_note_file("/cache/nope.part");         // filter
    nc_cache_tbl_note_file("/cache/manifest.ncst");     // filter
    nc_cache_tbl_note_file("/cache/keys.ncst");         // filter：dictionary index 唔入 manifest
    nc_cache_tbl_note_file("../bad");                   // filter
    nc_cache_tbl_note_file("/data/cache/cfg.ncst");     // pending SET → /cache/cfg.ncst
    nc_cache_tbl_forget_file("/cache/old.ncc");         // pending DEL
    nc_cache_tbl_note_file("/cache/same.ncst");         // same path SET→DEL 次序
    nc_cache_tbl_forget_file("/cache/same.ncst");
    CHECK(nc_cache_tbl_note_drops() == 0);
    nc_cache_tbl_set_file_hook(test_note_hook);
    CHECK(s_note_n == 4);
    CHECK(strcmp(s_note_paths[0], "/cache/cfg.ncst") == 0 && s_note_present[0] == true);
    CHECK(strcmp(s_note_paths[1], "/cache/old.ncc") == 0 && s_note_present[1] == false);
    CHECK(strcmp(s_note_paths[2], "/cache/same.ncst") == 0 && s_note_present[2] == true);
    CHECK(strcmp(s_note_paths[3], "/cache/same.ncst") == 0 && s_note_present[3] == false);
    nc_cache_tbl_note_file("/cache/modes.ncst");
    nc_cache_tbl_forget_file("/cache/gone.ncc");
    CHECK(s_note_n == 6);
    CHECK(strcmp(s_note_paths[4], "/cache/modes.ncst") == 0 && s_note_present[4] == true);
    CHECK(strcmp(s_note_paths[5], "/cache/gone.ncc") == 0 && s_note_present[5] == false);

    /* note ring：capacity 16（真正 16，唔係 N-1）；滿咗丟最舊；drops 可見 */
    nc_cache_tbl_reset_all();       // 清 slot＋pending ring；hook 保留
    note_reset();
    for (int i = 1; i <= 18; i++) {
        char p[64];
        snprintf(p, sizeof p, "/cache/%08x.ncc", (unsigned)i);
        nc_cache_tbl_note_file(p);
    }
    CHECK(nc_cache_tbl_note_drops() == 2);
    nc_cache_tbl_set_file_hook(test_note_hook);
    CHECK(s_note_n == 16);
    CHECK(strcmp(s_note_paths[0], "/cache/00000003.ncc") == 0);
    CHECK(strcmp(s_note_paths[15], "/cache/00000012.ncc") == 0);

    /* reset_all 清 pending ring，但保留已註冊 hook */
    note_reset();
    nc_cache_tbl_note_file("/cache/pending.ncst");
    nc_cache_tbl_reset_all();
    nc_cache_tbl_set_file_hook(test_note_hook);
    CHECK(s_note_n == 0);
    CHECK(nc_cache_tbl_note_drops() == 0);
    nc_cache_tbl_set_file_hook(NULL);

    /* 非法 slot／cap／NULL 安全 */
    CHECK(nc_cache_tbl_publish((nc_cache_tbl_slot_t)99, NC_CACHE_TBL_OWNER_BOOT,
                               NC_CACHE_TBL_VALID, 1, 0, 0, 0) == 0);
    CHECK(nc_cache_tbl_state((nc_cache_tbl_slot_t)99) == NC_CACHE_TBL_EMPTY);
    CHECK(nc_cache_tbl_gen((nc_cache_tbl_slot_t)99) == 0);
    CHECK(nc_cache_tbl_key((nc_cache_tbl_slot_t)99) == 0);
    CHECK(nc_cache_tbl_bytes((nc_cache_tbl_slot_t)99) == 0);
    CHECK(nc_cache_tbl_find((nc_cache_tbl_slot_t)99, 0, "x") == NULL);
    CHECK(nc_cache_tbl_at((nc_cache_tbl_slot_t)99, 0, 0) == NULL);
    CHECK(nc_cache_tbl_count((nc_cache_tbl_slot_t)99, 0) == 0);
    CHECK(strcmp(nc_cache_tbl_slot_name((nc_cache_tbl_slot_t)99), "?") == 0);
    CHECK(strcmp(nc_cache_tbl_slot_owner((nc_cache_tbl_slot_t)99), "none") == 0);
    CHECK(strcmp(nc_cache_tbl_state_name(NC_CACHE_TBL_STALE), "stale") == 0);
    char small[16];
    CHECK(nc_cache_tbl_status_json(small, sizeof small) == 0);
    CHECK(nc_cache_tbl_status_json(NULL, 0) == 0);
    for (int s = 0; s < NC_CACHE_TBL_SLOT_N; s++) {
        CHECK(nc_cache_tbl_slot_owner_id((nc_cache_tbl_slot_t)s) != NC_CACHE_TBL_OWNER_NONE);
    }

    if (s_fail == 0) {
        printf("[cache] OK\n");
        return 0;
    }
    printf("[cache] %d FAIL\n", s_fail);
    return 1;
}
