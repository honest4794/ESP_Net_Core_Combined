// cache_test — 統一快取表（nc_cache）host 測試。
// Phase A：只係「記錄＋診斷」，冇 IO；所以測試聚焦狀態機記錄、hit/miss 計數、JSON 契約。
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

int main(void)
{
    char buf[2048];

    /* 初始：全部 EMPTY，JSON 形狀正確 */
    const size_t n0 = nc_cache_tbl_status_json(buf, sizeof buf);
    CHECK(n0 > 0);
    CHECK(strstr(buf, "\"cache\":{\"slots\":{") != NULL);
    CHECK(strstr(buf, "\"cfg\":{\"state\":\"empty\"") != NULL);
    CHECK(strstr(buf, "\"px_layout\":{\"state\":\"empty\"") != NULL);
    CHECK(strstr(buf, "\"res_index\":{\"state\":\"empty\"") != NULL);

    /* 記錄狀態／key／耗時 */
    nc_cache_tbl_note(NC_CACHE_TBL_CFG, NC_CACHE_TBL_VALID, 0x12345678u, 120u);
    nc_cache_tbl_note(NC_CACHE_TBL_UI_PAGES, NC_CACHE_TBL_STALE, 42u, 0u);
    nc_cache_tbl_note(NC_CACHE_TBL_PX_LAYOUT, NC_CACHE_TBL_DEFAULT, 7u, 9u);

    /* hit／miss 計數（唔改狀態） */
    nc_cache_tbl_hit(NC_CACHE_TBL_PX_ASSETS);
    nc_cache_tbl_hit(NC_CACHE_TBL_PX_ASSETS);
    nc_cache_tbl_miss(NC_CACHE_TBL_PX_ASSETS);

    /* 非法 slot 要安全（唔可以越界） */
    nc_cache_tbl_note((nc_cache_tbl_slot_t)99, NC_CACHE_TBL_VALID, 1u, 1u);
    nc_cache_tbl_hit((nc_cache_tbl_slot_t)99);
    nc_cache_tbl_miss((nc_cache_tbl_slot_t)99);

    const size_t n1 = nc_cache_tbl_status_json(buf, sizeof buf);
    CHECK(n1 > 0);
    CHECK(strstr(buf,
                 "\"cfg\":{\"state\":\"valid\",\"key\":305419896,\"us\":120,"
                 "\"hit\":0,\"miss\":0,\"owner\":\"boot\"}") != NULL);
    CHECK(strstr(buf, "\"ui_pages\":{\"state\":\"stale\",\"key\":42,") != NULL);
    CHECK(strstr(buf,
                 "\"px_assets\":{\"state\":\"empty\",\"key\":0,\"us\":0,"
                 "\"hit\":2,\"miss\":1,\"owner\":\"pixel_effect\"}") != NULL);
    CHECK(strstr(buf, "\"px_layout\":{\"state\":\"default\",\"key\":7,\"us\":9,") != NULL);

    /* 名字／owner／state 名 */
    CHECK(strcmp(nc_cache_tbl_slot_name(NC_CACHE_TBL_CFG), "cfg") == 0);
    CHECK(strcmp(nc_cache_tbl_slot_owner(NC_CACHE_TBL_PX_LAYOUT), "pixel_paint") == 0);
    CHECK(strcmp(nc_cache_tbl_state_name(NC_CACHE_TBL_STALE), "stale") == 0);
    CHECK(strcmp(nc_cache_tbl_slot_name((nc_cache_tbl_slot_t)99), "?") == 0);

    /* cap 唔夠／空指針 → 回 0，唔可以寫爆 */
    char small[16];
    CHECK(nc_cache_tbl_status_json(small, sizeof small) == 0);
    CHECK(nc_cache_tbl_status_json(NULL, 0) == 0);

    if (s_fail == 0) {
        printf("[cache] OK\n");
        return 0;
    }
    printf("[cache] %d FAIL\n", s_fail);
    return 1;
}
