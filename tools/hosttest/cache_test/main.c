// cache_test — 統一快取表／狀態管理器核心（nc_cache_tbl）host 測試。
// 覆蓋：狀態機記錄、owner 寫入權、publish/get/hit/miss、gen、STALE→rebuild、
// keyed-set、lookup ops、JSON 契約、cap／非法 slot 安全。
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

static char s_note_paths[8][64];
static bool s_note_present[8];
static int s_note_n;
static void test_note_hook(const char *p, bool present)
{
    if (s_note_n < 8) {
        snprintf(s_note_paths[s_note_n], sizeof s_note_paths[0], "%s", p);
        s_note_present[s_note_n] = present;
    }
    s_note_n++;
}

int main(void)
{
    char buf[2048];
    const uint32_t k1 = 0x12345678u;

    nc_cache_tbl_reset_all();
    /* 初始：全部 EMPTY，JSON 形狀正確 */
    const size_t n0 = nc_cache_tbl_status_json(buf, sizeof buf);
    CHECK(n0 > 0);
    CHECK(strstr(buf, "\"cache\":{\"slots\":{") != NULL);
    CHECK(strstr(buf, "\"cfg\":{\"state\":\"empty\",\"key\":0,\"gen\":0") != NULL);
    CHECK(strstr(buf, "\"px_layout\":{\"state\":\"empty\"") != NULL);
    CHECK(strstr(buf, "\"res_index\":{\"state\":\"empty\"") != NULL);

    /* owner mapping */
    CHECK(nc_cache_tbl_slot_owner_id(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_OWNER_BOOT);
    CHECK(nc_cache_tbl_slot_owner_id(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_OWNER_LVGL);
    CHECK(nc_cache_tbl_slot_owner_id(NC_CACHE_TBL_PX_ASSETS) == NC_CACHE_TBL_OWNER_PIXEL_PAINT);
    CHECK(nc_cache_tbl_slot_owner_id(NC_CACHE_TBL_PX_MODE_CATALOG) == NC_CACHE_TBL_OWNER_MODE);
    CHECK(nc_cache_tbl_slot_owner_id(NC_CACHE_TBL_RES_INDEX) == NC_CACHE_TBL_OWNER_FILE_ACTION);
    CHECK(strcmp(nc_cache_tbl_slot_owner(NC_CACHE_TBL_PX_LAYOUT), "pixel_paint") == 0);

    /* publish + owner 閘：錯 owner 要被拒（denied++），唔改狀態 */
    CHECK(nc_cache_tbl_publish(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_LVGL,
                               NC_CACHE_TBL_VALID, k1, 0, 120, NULL, 0) == 0);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_EMPTY);
    uint32_t g = nc_cache_tbl_publish(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_BOOT,
                                      NC_CACHE_TBL_VALID, k1, 0, 120, "cfg", 3);
    CHECK(g == 1);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_VALID);
    CHECK(nc_cache_tbl_key(NC_CACHE_TBL_CFG) == k1);
    CHECK(nc_cache_tbl_gen(NC_CACHE_TBL_CFG) == 1);
    CHECK(strcmp((const char *)nc_cache_tbl_get(NC_CACHE_TBL_CFG, NULL), "cfg") == 0);

    /* second publish → gen 自動 +1 */
    g = nc_cache_tbl_publish(NC_CACHE_TBL_CFG, NC_CACHE_TBL_OWNER_BOOT,
                             NC_CACHE_TBL_VALID, k1 + 1, 0, 90, "cfg2", 4);
    CHECK(g == 2);

    /* hit／miss：VALID get 一次 hit；EMPTY get 一次 miss；STALE get 仍回舊值＋miss */
    nc_cache_tbl_reset_all();
    CHECK(nc_cache_tbl_publish(NC_CACHE_TBL_UI_PAGES, NC_CACHE_TBL_OWNER_LVGL,
                               NC_CACHE_TBL_VALID, 42, 0, 5, "ui", 2) == 1);
    CHECK(nc_cache_tbl_get(NC_CACHE_TBL_UI_PAGES, NULL) != NULL);      // hit
    CHECK(nc_cache_tbl_get(NC_CACHE_TBL_PX_ASSETS, NULL) == NULL);     // miss (EMPTY)
    CHECK(nc_cache_tbl_mark_stale(NC_CACHE_TBL_UI_PAGES, "test") == true);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_STALE);
    CHECK(nc_cache_tbl_get(NC_CACHE_TBL_UI_PAGES, NULL) != NULL);      // stale 仍回舊值
    CHECK(nc_cache_tbl_needs_rebuild(NC_CACHE_TBL_UI_PAGES, NC_CACHE_TBL_OWNER_LVGL) == true);
    CHECK(nc_cache_tbl_needs_rebuild(NC_CACHE_TBL_UI_PAGES, NC_CACHE_TBL_OWNER_BOOT) == false);
    /* rebuild publish → VALID、gen +1 */
    CHECK(nc_cache_tbl_publish(NC_CACHE_TBL_UI_PAGES, NC_CACHE_TBL_OWNER_LVGL,
                               NC_CACHE_TBL_VALID, 43, 0, 7, "ui2", 3) == 2);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_UI_PAGES) == NC_CACHE_TBL_VALID);

    /* keyed-set（px_layout）：同一 slot 多 key、hit／miss、gen */
    nc_cache_tbl_reset_all();
    CHECK(nc_cache_tbl_kv_publish(NC_CACHE_TBL_PX_LAYOUT, NC_CACHE_TBL_OWNER_PIXEL_PAINT,
                                  0x111u, "L1", 2) == 1);
    CHECK(nc_cache_tbl_kv_publish(NC_CACHE_TBL_PX_LAYOUT, NC_CACHE_TBL_OWNER_PIXEL_PAINT,
                                  0x222u, "L2", 2) == 2);
    CHECK(nc_cache_tbl_kv_publish(NC_CACHE_TBL_PX_LAYOUT, NC_CACHE_TBL_OWNER_LVGL,
                                  0x333u, "L3", 2) == 0);   // 錯 owner
    CHECK(nc_cache_tbl_kv_count(NC_CACHE_TBL_PX_LAYOUT) == 2);
    uint32_t kvg = 0;
    CHECK(strcmp((const char *)nc_cache_tbl_kv_get(NC_CACHE_TBL_PX_LAYOUT, 0x111u, &kvg), "L1") == 0);
    CHECK(kvg == 1);
    CHECK(nc_cache_tbl_kv_get(NC_CACHE_TBL_PX_LAYOUT, 0x999u, NULL) == NULL);  // miss
    uint32_t kk = 0;
    CHECK(nc_cache_tbl_kv_key_at(NC_CACHE_TBL_PX_LAYOUT, 0, &kk) && kk == 0x111u);

    /* lookup ops：owner 登記；find／at／count 經 manager 搜 */
    nc_cache_tbl_reset_all();
    nc_cache_tbl_lookup_t ops = { .find = find_kind, .at = at_kind, .count = cnt_kind, .ctx = NULL };
    CHECK(nc_cache_tbl_set_lookup(NC_CACHE_TBL_RES_INDEX, NC_CACHE_TBL_OWNER_FILE_ACTION, &ops) == true);
    CHECK(nc_cache_tbl_set_lookup(NC_CACHE_TBL_RES_INDEX, NC_CACHE_TBL_OWNER_LVGL, &ops) == false);
    CHECK(nc_cache_tbl_publish(NC_CACHE_TBL_RES_INDEX, NC_CACHE_TBL_OWNER_FILE_ACTION,
                               NC_CACHE_TBL_VALID, 7, 0, 1, NULL, 0) == 1);
    CHECK(strcmp((const char *)nc_cache_tbl_find(NC_CACHE_TBL_RES_INDEX, 0, "alpha"), "A") == 0);
    CHECK(nc_cache_tbl_find(NC_CACHE_TBL_RES_INDEX, 0, "nope") == NULL);
    CHECK(nc_cache_tbl_count(NC_CACHE_TBL_RES_INDEX, 0) == 2);
    CHECK(strcmp((const char *)nc_cache_tbl_at(NC_CACHE_TBL_RES_INDEX, 0, 1), "B") == 0);
    CHECK(nc_cache_tbl_at(NC_CACHE_TBL_RES_INDEX, 0, 9) == NULL);

    /* legacy note/hit/miss 仍可用；DEFAULT */
    nc_cache_tbl_reset_all();
    nc_cache_tbl_note(NC_CACHE_TBL_CFG, NC_CACHE_TBL_DEFAULT, 0xAAu, 9u);
    CHECK(nc_cache_tbl_state(NC_CACHE_TBL_CFG) == NC_CACHE_TBL_DEFAULT);
    CHECK(nc_cache_tbl_key(NC_CACHE_TBL_CFG) == 0xAAu);
    nc_cache_tbl_hit(NC_CACHE_TBL_CFG);
    nc_cache_tbl_miss(NC_CACHE_TBL_CFG);
    const size_t n1 = nc_cache_tbl_status_json(buf, sizeof buf);
    CHECK(n1 > 0);
    CHECK(strstr(buf, "\"cfg\":{\"state\":\"default\",\"key\":170,\"gen\":0,\"us\":9,") != NULL);
    CHECK(strstr(buf, "\"hit\":1,\"miss\":1,\"bytes\":0,\"denied\":0,\"n\":0,\"owner\":\"boot\"") != NULL);

    /* 非法 slot 安全；空指針／cap 不夠 */
    nc_cache_tbl_note((nc_cache_tbl_slot_t)99, NC_CACHE_TBL_VALID, 1u, 1u);
    nc_cache_tbl_hit((nc_cache_tbl_slot_t)99);
    nc_cache_tbl_miss((nc_cache_tbl_slot_t)99);
    CHECK(nc_cache_tbl_publish((nc_cache_tbl_slot_t)99, NC_CACHE_TBL_OWNER_BOOT,
                               NC_CACHE_TBL_VALID, 1, 0, 0, NULL, 0) == 0);
    CHECK(nc_cache_tbl_get((nc_cache_tbl_slot_t)99, NULL) == NULL);
    CHECK(strcmp(nc_cache_tbl_slot_name((nc_cache_tbl_slot_t)99), "?") == 0);
    CHECK(strcmp(nc_cache_tbl_slot_owner((nc_cache_tbl_slot_t)99), "none") == 0);
    CHECK(strcmp(nc_cache_tbl_state_name(NC_CACHE_TBL_STALE), "stale") == 0);
    char small[16];
    CHECK(nc_cache_tbl_status_json(small, sizeof small) == 0);
    CHECK(nc_cache_tbl_status_json(NULL, 0) == 0);

    /* 所有 slot 都有 owner（冇 owner none） */
    for (int s = 0; s < NC_CACHE_TBL_SLOT_N; s++) {
        CHECK(nc_cache_tbl_slot_owner_id((nc_cache_tbl_slot_t)s) != NC_CACHE_TBL_OWNER_NONE);
    }

    /* 統一檔案索引 hook：note 前暫存、hook 後即時送；非法 path／暫存檔 filter */
    {
        static char got[4][64];
        static int ngot;
        /* callback 用 file-scope，下面定義 */
        (void)got; (void)ngot;
    }
    {
        nc_cache_tbl_set_file_hook(NULL);
        nc_cache_tbl_note_file("/cache/nope.tmp");     // filter
        nc_cache_tbl_note_file("/cache/manifest.ncst"); // filter
        nc_cache_tbl_note_file("../bad");               // filter
        nc_cache_tbl_note_file("/data/cache/cfg.ncst"); // pending SET
        nc_cache_tbl_forget_file("/cache/old.ncc");     // pending DEL
        nc_cache_tbl_set_file_hook(test_note_hook);
        CHECK(s_note_n == 2);
        CHECK(strcmp(s_note_paths[0], "/cache/cfg.ncst") == 0 && s_note_present[0] == true);
        CHECK(strcmp(s_note_paths[1], "/cache/old.ncc") == 0 && s_note_present[1] == false);
        nc_cache_tbl_note_file("/cache/modes.ncst");
        nc_cache_tbl_forget_file("/cache/gone.ncc");
        CHECK(s_note_n == 4);
        CHECK(strcmp(s_note_paths[2], "/cache/modes.ncst") == 0 && s_note_present[2] == true);
        CHECK(strcmp(s_note_paths[3], "/cache/gone.ncc") == 0 && s_note_present[3] == false);
        nc_cache_tbl_set_file_hook(NULL);
    }

    if (s_fail == 0) {
        printf("[cache] OK\n");
        return 0;
    }
    printf("[cache] %d FAIL\n", s_fail);
    return 1;
}
