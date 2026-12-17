// cacheDict_test — NCDICT（統一 cache key 字典）host test。
//
// 覆蓋：fixed descriptors、payload 命名／路徑、touch、dynamic upsert/remove、
// MODE/LAYOUT attrs、save→load、CRC／壞檔重建、payload 刪除＋forget、flags／owner 保護。
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "nc_cache_dict.h"

static int g_fail;

#define CHECK(cond, ...)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                         \
            printf(__VA_ARGS__);                                                \
            printf("\n");                                                       \
            g_fail++;                                                           \
        }                                                                       \
    } while (0)

static void make_file(const char *dir, const char *name, const char *data)
{
    char path[256];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (f != NULL) {
        fputs(data, f);
        fclose(f);
    }
}

static bool file_exists(const char *dir, const char *name)
{
    char path[256];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    struct stat st;
    return stat(path, &st) == 0;
}

static void fill_entry(nc_cache_dict_entry_t *e, nc_cache_kind_t kind, uint32_t id,
                       const char *payload, uint16_t flags, nc_cache_tbl_owner_t owner,
                       uint32_t fp)
{
    memset(e, 0, sizeof(*e));
    e->kind = kind;
    e->id = id;
    e->flags = flags;
    e->owner = owner;
    e->state = NC_CACHE_TBL_VALID;
    e->source_fp = fp;
    e->payload_ver = 5;
    snprintf(e->payload, sizeof e->payload, "%s", payload);
}

int main(void)
{
    char dir[] = "/tmp/ncdict_test_XXXXXX";
    CHECK(mkdtemp(dir) != NULL, "mkdtemp 失敗");
    /* 舊 .ncc／.ncr／.layout 一次過 migrate 清走；.ncst 唔可以誤刪 */
    make_file(dir, "names.ncc", "old");
    make_file(dir, "names.ncd", "old");
    make_file(dir, "schedule.ncc", "old");
    make_file(dir, "schedule.ncc.bak", "old");
    make_file(dir, "schedule.tmp", "old");
    make_file(dir, "ui_registry.ncr", "old");
    make_file(dir, "ui_registry.ncr.bak", "old");
    make_file(dir, "deadbeef.ncc", "old-layout");
    make_file(dir, "DEADBEEF.ncc.bak", "old-layout");
    make_file(dir, "deadbeef.ncc.tmp", "old-layout");
    make_file(dir, "old.layout", "old-layout");
    /* 舊 layout 未補零名／非 canonical 4 位 hex 要清；canonical layout_0007.ncst 要保留 */
    make_file(dir, "layout_1.ncst", "old-unpadded");
    make_file(dir, "layout_12.ncst", "old-unpadded");
    make_file(dir, "layout_000A.ncst", "old-uppercase");
    make_file(dir, "layout_0007.ncst", "new-canonical");
    make_file(dir, "keep.ncst", "new");
    char cfgpay[256];
    snprintf(cfgpay, sizeof cfgpay, "%s/cfg.ncst", dir);
    {
        FILE *f = fopen(cfgpay, "wb");
        if (f != NULL) {
            fputs("CFGDATA", f);
            fclose(f);
        }
    }

    CHECK(nc_cache_dict_init(dir) == ESP_OK, "init 成功");
    CHECK(nc_cache_dict_ready(), "ready");
    CHECK(!file_exists(dir, "names.ncc") && !file_exists(dir, "names.ncd") &&
          !file_exists(dir, "schedule.ncc") && !file_exists(dir, "schedule.ncc.bak") &&
          !file_exists(dir, "schedule.tmp") && !file_exists(dir, "ui_registry.ncr") &&
          !file_exists(dir, "ui_registry.ncr.bak") && !file_exists(dir, "deadbeef.ncc") &&
          !file_exists(dir, "DEADBEEF.ncc.bak") && !file_exists(dir, "deadbeef.ncc.tmp") &&
          !file_exists(dir, "old.layout") && !file_exists(dir, "layout_1.ncst") &&
          !file_exists(dir, "layout_12.ncst") && !file_exists(dir, "layout_000A.ncst"),
          "legacy .ncc／.ncr／.layout／舊 layout 名清走");
    CHECK(file_exists(dir, "keep.ncst") && file_exists(dir, "cfg.ncst") &&
          file_exists(dir, "layout_0007.ncst"),
          "新 .ncst 唔會被 legacy sweep 誤刪");
    CHECK(nc_cache_dict_total() == 9, "9 個 fixed entries（實得 %u）",
          (unsigned)nc_cache_dict_total());
    CHECK(strstr(nc_cache_dict_path(), "/keys.ncst") != NULL, "keys.ncst path");

    /* fixed：CFG 有 payload → refresh 後 VALID；store PINNED；manifest INDEX */
    const nc_cache_dict_entry_t *e = nc_cache_dict_find(NC_CACHE_KIND_CFG, 0);
    CHECK(e != NULL, "CFG entry");
    if (e != NULL) {
        CHECK((e->flags & NC_CACHE_F_PREDECLARED) != 0, "CFG PREDECLARED");
        CHECK(e->owner == NC_CACHE_TBL_OWNER_BOOT, "CFG owner boot");
        CHECK(strcmp(e->payload, "cfg.ncst") == 0, "CFG payload cfg.ncst");
        CHECK(e->state == NC_CACHE_TBL_VALID, "CFG state VALID（有 payload）");
        CHECK(e->payload_size == 7, "CFG payload size 7（實得 %u）", (unsigned)e->payload_size);
    }
    const nc_cache_dict_entry_t *st = nc_cache_dict_find(NC_CACHE_KIND_STORE, 0);
    CHECK(st != NULL && (st->flags & NC_CACHE_F_PINNED) != 0 &&
          (st->flags & NC_CACHE_F_AUTHORITATIVE) != 0, "STORE pinned/authoritative");
    const nc_cache_dict_entry_t *fi = nc_cache_dict_find(NC_CACHE_KIND_FILE_INDEX, 0);
    CHECK(fi != NULL && (fi->flags & NC_CACHE_F_INDEX) != 0, "manifest INDEX flag");
    CHECK(nc_cache_dict_find(NC_CACHE_KIND_STATE, 0) != NULL, "STATE fixed");
    CHECK(nc_cache_dict_find(NC_CACHE_KIND_UI_REGISTRY, 0) != NULL, "UI fixed");
    CHECK(nc_cache_dict_find(NC_CACHE_KIND_SCHEDULE, 0) != NULL, "SCHED fixed");
    CHECK(nc_cache_dict_find(NC_CACHE_KIND_MODE_CATALOG, 0) != NULL, "MODES fixed");
    CHECK(nc_cache_dict_find(NC_CACHE_KIND_NAME_DICT, 0) != NULL, "NAMES fixed");
    {
        const nc_cache_dict_entry_t *tf = nc_cache_dict_find(NC_CACHE_KIND_TFT, 0);
        CHECK(tf != NULL, "TFT fixed");
        if (tf != NULL) {
            CHECK((tf->flags & NC_CACHE_F_PREDECLARED) != 0 &&
                  (tf->flags & NC_CACHE_F_DERIVED) != 0, "TFT PREDECLARED|DERIVED");
            CHECK(tf->owner == NC_CACHE_TBL_OWNER_TFT, "TFT owner tft");
            CHECK(strcmp(tf->payload, "tft.ncst") == 0 && tf->payload_ver == 1,
                  "TFT payload tft.ncst ver 1");
        }
        CHECK(strcmp(nc_cache_dict_kind_name(NC_CACHE_KIND_TFT), "tft") == 0 &&
              strcmp(nc_cache_dict_owner_name(NC_CACHE_TBL_OWNER_TFT), "tft") == 0,
              "TFT kind／owner 名");
        char tfp[32] = {0};
        CHECK(nc_cache_dict_default_payload(NC_CACHE_KIND_TFT, 0, tfp, sizeof tfp) &&
              strcmp(tfp, "tft.ncst") == 0, "TFT default payload");
    }

    /* touch fixed：source_fp / ver / crc / gen++ */
    uint32_t g0 = e ? e->gen : 0;
    CHECK(nc_cache_dict_touch(NC_CACHE_KIND_CFG, 0, 0x1234u, 2, NC_CACHE_TBL_VALID, 0xABCDu),
          "touch CFG");
    e = nc_cache_dict_find(NC_CACHE_KIND_CFG, 0);
    CHECK(e != NULL && e->source_fp == 0x1234u && e->payload_ver == 2 &&
          e->payload_crc == 0xABCDu && e->gen == g0 + 1, "CFG touch 欄位／gen");
    {
        const uint32_t gen_same = e ? e->gen : 0;
        CHECK(nc_cache_dict_touch(NC_CACHE_KIND_CFG, 0, 0x1234u, 2, NC_CACHE_TBL_VALID, 0xABCDu),
              "unchanged touch 回 true");
        e = nc_cache_dict_find(NC_CACHE_KIND_CFG, 0);
        CHECK(e != NULL && e->gen == gen_same, "unchanged touch 唔 incremen gen／唔重寫");
    }
    CHECK(!nc_cache_dict_touch(NC_CACHE_KIND_CFG, 99, 1, 1, NC_CACHE_TBL_VALID, 0),
          "touch 不存在 key 回 false");

    /* fixed 保護：upsert 唔可以改 owner／flags／payload；remove 拒絕 */
    nc_cache_dict_entry_t evil;
    fill_entry(&evil, NC_CACHE_KIND_CFG, 0, "evil.ncst", 0, NC_CACHE_TBL_OWNER_LVGL, 1);
    CHECK(nc_cache_dict_upsert(&evil), "upsert fixed（只更新 metadata）");
    e = nc_cache_dict_find(NC_CACHE_KIND_CFG, 0);
    CHECK(e != NULL && e->owner == NC_CACHE_TBL_OWNER_BOOT &&
          (e->flags & NC_CACHE_F_PREDECLARED) != 0 &&
          strcmp(e->payload, "cfg.ncst") == 0, "fixed upsert 保持 descriptor");
    CHECK(nc_cache_dict_touch(NC_CACHE_KIND_CFG, 0, 0x1234u, 2, NC_CACHE_TBL_VALID, 0xABCDu),
          "再次 touch CFG（upsert 後）");
    CHECK(!nc_cache_dict_remove(NC_CACHE_KIND_CFG, 0, false), "fixed remove 拒絕");
    CHECK(!nc_cache_dict_remove(NC_CACHE_KIND_STORE, 0, true), "pinned remove 拒絕");

    /* payload 路徑／預設命名 */
    char path[256];
    CHECK(nc_cache_dict_default_payload(NC_CACHE_KIND_LAYOUT, 7, path, sizeof path) &&
          strcmp(path, "layout_0007.ncst") == 0, "layout default name（4 位 hex）");
    CHECK(nc_cache_dict_default_payload(NC_CACHE_KIND_LAYOUT, 10, path, sizeof path) &&
          strcmp(path, "layout_000a.ncst") == 0, "layout id 10 → layout_000a.ncst");
    CHECK(!nc_cache_dict_default_payload(NC_CACHE_KIND_LAYOUT, 65536, path, sizeof path),
          "layout id > 0xFFFF 冇 default");
    CHECK(!nc_cache_dict_default_payload(NC_CACHE_KIND_CFG, 1, path, sizeof path),
          "fixed 非 0 id 冇 default");
    CHECK(nc_cache_dict_payload_path(NC_CACHE_KIND_LAYOUT, 7, path, sizeof path) &&
          strstr(path, "/layout_0007.ncst") != NULL, "layout payload path 預設");
    CHECK(nc_cache_dict_payload_path(NC_CACHE_KIND_CFG, 0, path, sizeof path) &&
          strstr(path, "/cfg.ncst") != NULL, "cfg payload path");

    /* dynamic LAYOUT entry（mode_id=7）＋ payload file */
    make_file(dir, "layout_0007.ncst", "LAYOUT7");
    nc_cache_dict_entry_t le;
    fill_entry(&le, NC_CACHE_KIND_LAYOUT, 7, "layout_0007.ncst",
               NC_CACHE_F_DYNAMIC | NC_CACHE_F_DERIVED | NC_CACHE_F_EVICTABLE,
               NC_CACHE_TBL_OWNER_PIXEL_PAINT, 0xCAFEBABEu);
    le.attr[0] = 0;
    CHECK(nc_cache_dict_upsert(&le), "upsert LAYOUT/7");
    const nc_cache_dict_entry_t *l = nc_cache_dict_find(NC_CACHE_KIND_LAYOUT, 7);
    CHECK(l != NULL, "find LAYOUT/7");
    if (l != NULL) {
        CHECK(l->source_fp == 0xCAFEBABEu && l->payload_size == 7 &&
              l->state == NC_CACHE_TBL_VALID && l->gen == 1,
              "LAYOUT/7 upsert 欄位（fp=%08x size=%u state=%u gen=%u）",
              (unsigned)l->source_fp, (unsigned)l->payload_size, (unsigned)l->state,
              (unsigned)l->gen);
    }
    CHECK(nc_cache_dict_count_kind(NC_CACHE_KIND_LAYOUT) == 1, "count LAYOUT = 1");
    CHECK(nc_cache_dict_at_kind(NC_CACHE_KIND_LAYOUT, 0) != NULL &&
          nc_cache_dict_at_kind(NC_CACHE_KIND_LAYOUT, 1) == NULL, "at_kind bounds");

    /* dynamic MODE entry（id=mode_id；冇 payload；attrs） */
    nc_cache_dict_entry_t me;
    fill_entry(&me, NC_CACHE_KIND_MODE, 7, "",
               NC_CACHE_F_DYNAMIC | NC_CACHE_F_DERIVED, NC_CACHE_TBL_OWNER_MODE, 0x1111u);
    me.attr[NC_CACHE_MODE_ATTR_NAME_ID] = 42;
    me.attr[NC_CACHE_MODE_ATTR_MAPPING_ID] = 43;
    me.attr[NC_CACHE_MODE_ATTR_ASSETS_FP] = 0x2222u;
    me.attr[NC_CACHE_MODE_ATTR_LAYOUT_KEY] = 0xCAFEBABEu;
    CHECK(nc_cache_dict_upsert(&me), "upsert MODE/7");
    const nc_cache_dict_entry_t *m = nc_cache_dict_find(NC_CACHE_KIND_MODE, 7);
    CHECK(m != NULL && m->attr[0] == 42 && m->attr[1] == 43 && m->attr[2] == 0x2222u &&
          m->attr[3] == 0xCAFEBABEu && m->payload[0] == '\0', "MODE/7 attrs");

    /* stale：VALID→STALE；再 mark false */
    CHECK(nc_cache_dict_mark_stale(NC_CACHE_KIND_LAYOUT, 7), "mark LAYOUT stale");
    l = nc_cache_dict_find(NC_CACHE_KIND_LAYOUT, 7);
    CHECK(l != NULL && l->state == NC_CACHE_TBL_STALE, "LAYOUT STALE");
    CHECK(!nc_cache_dict_mark_stale(NC_CACHE_KIND_LAYOUT, 7), "STALE 再 mark false");

    /* save→load：reset 後重新 init 要讀返 dynamic entries／attrs */
    CHECK(nc_cache_dict_save(), "save");
    CHECK(!file_exists(dir, "keys.ncst.tmp"), "save 後冇 .tmp");
    nc_cache_dict_reset_for_test();
    CHECK(nc_cache_dict_init(dir) == ESP_OK, "re-init");
    CHECK(nc_cache_dict_total() == 11, "reload 11 entries（實得 %u）",
          (unsigned)nc_cache_dict_total());
    l = nc_cache_dict_find(NC_CACHE_KIND_LAYOUT, 7);
    CHECK(l != NULL && l->source_fp == 0xCAFEBABEu &&
          l->state == NC_CACHE_TBL_STALE && l->payload_size == 7, "reload LAYOUT/7");
    m = nc_cache_dict_find(NC_CACHE_KIND_MODE, 7);
    CHECK(m != NULL && m->attr[0] == 42 && m->attr[3] == 0xCAFEBABEu, "reload MODE/7 attrs");
    e = nc_cache_dict_find(NC_CACHE_KIND_CFG, 0);
    CHECK(e != NULL && e->source_fp == 0x1234u && e->payload_crc == 0xABCDu,
          "reload CFG touch 欄位");

    /* 非法 payload name 拒絕（path traversal） */
    nc_cache_dict_entry_t bad;
    fill_entry(&bad, NC_CACHE_KIND_LAYOUT, 9, "../evil.ncst",
               NC_CACHE_F_DYNAMIC | NC_CACHE_F_DERIVED, NC_CACHE_TBL_OWNER_PIXEL_PAINT, 1);
    CHECK(!nc_cache_dict_upsert(&bad), "payload '..' 拒絕");
    fill_entry(&bad, NC_CACHE_KIND_LAYOUT, 9, "a/b.ncst",
               NC_CACHE_F_DYNAMIC | NC_CACHE_F_DERIVED, NC_CACHE_TBL_OWNER_PIXEL_PAINT, 1);
    CHECK(!nc_cache_dict_upsert(&bad), "payload '/' 拒絕");
    fill_entry(&bad, NC_CACHE_KIND_LAYOUT, 9, "store.ncst",
               NC_CACHE_F_DYNAMIC | NC_CACHE_F_DERIVED, NC_CACHE_TBL_OWNER_PIXEL_PAINT, 1);
    CHECK(!nc_cache_dict_upsert(&bad), "LAYOUT 指向 fixed payload（store.ncst）拒絕");
    fill_entry(&bad, NC_CACHE_KIND_LAYOUT, 9, "layout_0008.ncst",
               NC_CACHE_F_DYNAMIC | NC_CACHE_F_DERIVED, NC_CACHE_TBL_OWNER_PIXEL_PAINT, 1);
    CHECK(!nc_cache_dict_upsert(&bad), "LAYOUT payload id 唔對拒絕");
    fill_entry(&bad, NC_CACHE_KIND_MODE, 9, "layout_0009.ncst",
               NC_CACHE_F_DYNAMIC | NC_CACHE_F_DERIVED, NC_CACHE_TBL_OWNER_MODE, 1);
    CHECK(!nc_cache_dict_upsert(&bad), "MODE 有 payload 拒絕");

    /* remove dynamic：LAYOUT delete_payload 會 unlink＋entry 消失；MODE 保留 payload */
    CHECK(nc_cache_dict_remove(NC_CACHE_KIND_LAYOUT, 7, true), "remove LAYOUT/7");
    CHECK(!file_exists(dir, "layout_0007.ncst"), "LAYOUT payload unlink");
    CHECK(nc_cache_dict_find(NC_CACHE_KIND_LAYOUT, 7) == NULL, "LAYOUT entry 消失");
    CHECK(!nc_cache_dict_remove(NC_CACHE_KIND_LAYOUT, 7, false), "重複 remove false");
    CHECK(nc_cache_dict_remove(NC_CACHE_KIND_MODE, 7, false), "remove MODE/7");
    CHECK(nc_cache_dict_find(NC_CACHE_KIND_MODE, 7) == NULL, "MODE entry 消失");

    /* 壞 dictionary（CRC 壞）→ rebuild：fixed 保留、dynamic 清空 */
    {
        char kpath[256];
        snprintf(kpath, sizeof kpath, "%s/keys.ncst", dir);
        FILE *f = fopen(kpath, "r+b");
        CHECK(f != NULL, "open keys.ncst");
        if (f != NULL) {
            fseek(f, -1, SEEK_END);
            int c = fgetc(f);
            fseek(f, -1, SEEK_END);
            fputc(c ^ 0xFF, f);
            fclose(f);
        }
    }
    nc_cache_dict_reset_for_test();
    CHECK(nc_cache_dict_init(dir) == ESP_OK, "corrupt → init rebuild");
    CHECK(nc_cache_dict_total() == 9, "corrupt rebuild fixed 9（實得 %u）",
          (unsigned)nc_cache_dict_total());
    CHECK(nc_cache_dict_find(NC_CACHE_KIND_LAYOUT, 7) == NULL, "corrupt rebuild 清 dynamic");
    CHECK(nc_cache_dict_find(NC_CACHE_KIND_CFG, 0) != NULL, "corrupt rebuild fixed 仍存在");

    /* touch 後 state：missing payload 保留 caller state 但 size=0；refresh_fixed 會 EMPTY */
    CHECK(nc_cache_dict_touch(NC_CACHE_KIND_STATE, 0, 0x55u, 2, NC_CACHE_TBL_VALID, 0),
          "touch STATE（冇檔）");
    st = nc_cache_dict_find(NC_CACHE_KIND_STATE, 0);
    CHECK(st != NULL && st->payload_size == 0 && st->state == NC_CACHE_TBL_VALID,
          "touch missing payload size 0");
    CHECK(nc_cache_dict_refresh_fixed(), "refresh_fixed");
    st = nc_cache_dict_find(NC_CACHE_KIND_STATE, 0);
    CHECK(st != NULL && st->state == NC_CACHE_TBL_EMPTY, "refresh_fixed missing → EMPTY");

    /* 畸形 dictionary：LAYOUT/7 指向 store.ncst → load 拒絕成個字典重建；
       store.ncst 必須原封不動（防 cleanup／delete 誤刪 fixed／權威檔）。 */
    {
        make_file(dir, "store.ncst", "STORE-DATA");
        uint8_t rec[84];
        memset(rec, 0, sizeof rec);
        rec[0] = NC_CACHE_KIND_LAYOUT;      /* kind u16 */
        rec[2] = (uint8_t)(NC_CACHE_F_DYNAMIC | NC_CACHE_F_DERIVED | NC_CACHE_F_EVICTABLE);
        rec[4] = NC_CACHE_TBL_OWNER_PIXEL_PAINT;
        rec[6] = NC_CACHE_TBL_VALID;
        rec[7] = 5;
        rec[8] = 7;                         /* id=7 */
        const char *evil = "store.ncst";
        memcpy(rec + 52, evil, strlen(evil) + 1);
        uint8_t hdr[32];
        memset(hdr, 0, sizeof hdr);
        memcpy(hdr, "NCDICT", 6);
        hdr[8] = 1; hdr[10] = 32; hdr[12] = 84;
        hdr[16] = 1;                        /* count=1 */
        hdr[20] = 1;                        /* generation=1 */
        /* CRC32 of rec */
        uint32_t c = 0xFFFFFFFFu;
        for (size_t i = 0; i < sizeof rec; i++) {
            c ^= rec[i];
            for (int b = 0; b < 8; b++) {
                c = (c >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(c & 1u)));
            }
        }
        c = ~c;
        hdr[24] = (uint8_t)(c & 0xFFu);
        hdr[25] = (uint8_t)((c >> 8) & 0xFFu);
        hdr[26] = (uint8_t)((c >> 16) & 0xFFu);
        hdr[27] = (uint8_t)((c >> 24) & 0xFFu);
        char kp[256];
        snprintf(kp, sizeof kp, "%s/keys.ncst", dir);
        FILE *kf = fopen(kp, "wb");
        CHECK(kf != NULL, "write malformed keys.ncst");
        if (kf != NULL) {
            fwrite(hdr, 1, sizeof hdr, kf);
            fwrite(rec, 1, sizeof rec, kf);
            fclose(kf);
        }
        nc_cache_dict_reset_for_test();
        CHECK(nc_cache_dict_init(dir) == ESP_OK, "malformed dict init rebuild");
    CHECK(nc_cache_dict_total() == 9, "malformed dict → fixed 9（實得 %u）",
          (unsigned)nc_cache_dict_total());
        CHECK(file_exists(dir, "store.ncst"), "malformed LAYOUT→store.ncst 唔會被刪");
        CHECK(nc_cache_dict_find(NC_CACHE_KIND_LAYOUT, 7) == NULL, "malformed LAYOUT 冇入 dictionary");
    }

    if (g_fail == 0) {
        printf("[cacheDict] OK\n");
        return 0;
    }
    printf("[cacheDict] %d FAIL\n", g_fail);
    return 1;
}
