// ncManif_test — NCMANIF 檔索引格式（header＋SET／DEL／FLAG record、逐筆 CRC）
//
// golden bytes 由 Python zlib.crc32 算出（同 C 的 CRC32 一致），
// 咁樣 C／Python 兩邊就會釘死在同一個 wire 格式，唔會各自漂移。
#include <stdio.h>
#include <string.h>

#include "nc_manifest.h"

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

// ── 測試用檔案工具 ──
static FILE *manif_open(const char *path)
{
    (void)remove(path);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL, "開測試 manifest %s", path);
    if (f == NULL) {
        return NULL;
    }
    uint8_t h[NC_MANIF_HDR];
    const size_t hn = nc_manif_hdr(h, sizeof h);
    CHECK(hn == NC_MANIF_HDR, "砌 header");
    if (fwrite(h, 1, hn, f) != hn) {
        CHECK(false, "寫 header 落 %s", path);
    }
    return f;
}

static void manif_put(FILE *f, const uint8_t *rec, size_t n)
{
    if (f != NULL && n > 0 && fwrite(rec, 1, n, f) != n) {
        CHECK(false, "寫 record 落 manifest");
    }
}

static void manif_close(FILE *f)
{
    if (f != NULL && fclose(f) != 0) {
        CHECK(false, "close manifest");
    }
}

// 改檔案指定 offset 嘅一個 byte（反轉）——用嚟測 CRC／magic／version 壞。
static void flip_byte_at(const char *path, long off)
{
    FILE *f = fopen(path, "r+b");
    CHECK(f != NULL, "開 %s 改 byte", path);
    if (f == NULL) {
        return;
    }
    if (fseek(f, off, SEEK_SET) == 0) {
        const int c = fgetc(f);
        if (c != EOF && fseek(f, off, SEEK_SET) == 0) {
            (void)fputc(c ^ 0xFF, f);
        }
    }
    (void)fclose(f);
}

static void append_bytes(const char *path, const uint8_t *b, size_t n)
{
    FILE *f = fopen(path, "ab");
    CHECK(f != NULL, "開 %s append", path);
    if (f == NULL) {
        return;
    }
    if (fwrite(b, 1, n, f) != n) {
        CHECK(false, "append %zu bytes", n);
    }
    (void)fclose(f);
}

static const uint8_t k_set[] = {
    0x01, 0x02, 0x00, 0x2f, 0x61, 0x34, 0x12, 0x00, 0x00,
    0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
    0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
    0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
    0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
    0x01, 0x85, 0x9f, 0xc7, 0xb7,
};
static const uint8_t k_del[] = {
    0x02, 0x02, 0x00, 0x2f, 0x61, 0x55, 0x05, 0x42, 0x3e,
};
static const uint8_t k_flag[] = {
    0x03, 0x02, 0x00, 0x2f, 0x61, 0x00, 0x56, 0xdb, 0x61, 0x02,
};

int main(void)
{
    uint8_t buf[256];
    uint8_t sha[32];
    memset(sha, 0xAA, sizeof sha);

    printf("[1] header\n");
    CHECK(nc_manif_hdr(buf, 8) == 0, "cap 太細要回 0");
    const size_t hn = nc_manif_hdr(buf, sizeof buf);
    CHECK(hn == NC_MANIF_HDR, "header %zu", hn);
    CHECK(memcmp(buf, "NCMANIF\0", 8) == 0, "magic");
    CHECK(nc_manif_hdr_ver(buf, hn) == NC_MANIF_VER, "ver");
    CHECK(nc_manif_hdr_ver(buf, 8) == 0, "不足 16 B 要當唔係");
    buf[0] = 'X';
    CHECK(nc_manif_hdr_ver(buf, hn) == 0, "magic 錯要當唔係");
    buf[0] = 'N';

    printf("[2] SET record（golden）\n");
    const size_t sn = nc_manif_rec_set(buf, sizeof buf, "/a", 0x1234u, sha, 1);
    CHECK(sn == sizeof k_set, "長度 %zu", sn);
    CHECK(memcmp(buf, k_set, sizeof k_set) == 0, "bytes 唔同 golden");
    CHECK(nc_manif_rec_len(buf, sn) == sn, "rec_len");
    CHECK(nc_manif_rec_len(buf, sn - 1) == 0, "截斷要回 0");
    CHECK(nc_manif_rec_set(buf, 10, "/a", 1, sha, 0) == 0, "cap 太細要回 0");
    CHECK(nc_manif_rec_set(buf, sizeof buf, "", 1, sha, 0) == 0, "空 path 要拒");
    CHECK(nc_manif_rec_set(buf, sizeof buf, "/a", 1, NULL, 0) == 0, "sha NULL 要拒");

    printf("[3] DEL record（golden）\n");
    const size_t dn = nc_manif_rec_del(buf, sizeof buf, "/a");
    CHECK(dn == sizeof k_del, "長度 %zu", dn);
    CHECK(memcmp(buf, k_del, sizeof k_del) == 0, "bytes 唔同 golden");
    CHECK(nc_manif_rec_len(buf, dn) == dn, "rec_len");

    printf("[4] FLAG record（golden）\n");
    const size_t fn = nc_manif_rec_flag(buf, sizeof buf, "/a", 0);
    CHECK(fn == sizeof k_flag, "長度 %zu", fn);
    CHECK(memcmp(buf, k_flag, sizeof k_flag) == 0, "bytes 唔同 golden");
    CHECK(nc_manif_rec_len(buf, fn) == fn, "rec_len");

    printf("[5] 未知 type／超長 path\n");
    {
        uint8_t bad[8] = {9, 1, 0, 'x', 0, 0, 0, 0};
        CHECK(nc_manif_rec_len(bad, sizeof bad) == 0, "未知 type 要回 0");
        char longp[NC_MANIF_PATH_MAX + 2];
        memset(longp, 'p', sizeof longp - 1);
        longp[sizeof longp - 1] = '\0';
        longp[0] = '/';
        CHECK(nc_manif_rec_del(buf, sizeof buf, longp) == 0, "超長 path 要拒");
    }

    printf("[6] 查詢（SET／FLAG／DEL 最新狀態）\n");
    {
        const char *mp = "/tmp/ncManif_find_test.bin";
        (void)remove(mp);
        FILE *f = fopen(mp, "wb");
        CHECK(f != NULL, "開測試 manifest");
        if (f != NULL) {
            uint8_t h[NC_MANIF_HDR];
            nc_manif_hdr(h, sizeof h);
            fwrite(h, 1, sizeof h, f);
            uint8_t r[256];
            size_t n;
            n = nc_manif_rec_set(r, sizeof r, "/a", 0x1234u, sha, 1);
            fwrite(r, 1, n, f);
            n = nc_manif_rec_set(r, sizeof r, "/b", 0x10u, sha, 0);
            fwrite(r, 1, n, f);
            n = nc_manif_rec_flag(r, sizeof r, "/a", 0);
            fwrite(r, 1, n, f);
            n = nc_manif_rec_del(r, sizeof r, "/b");
            fwrite(r, 1, n, f);
            fclose(f);
            nc_manif_entry_t e;
            CHECK(nc_manif_find(mp, "/a", &e), "/a 要搵到");
            CHECK(e.size == 0x1234u && e.flags == 0, "/a 最新 state：size=%u flags=%u", e.size, e.flags);
            CHECK(!nc_manif_find(mp, "/b", &e), "/b 已 DEL");
            CHECK(!nc_manif_find(mp, "/nope", &e), "唔存在");
            CHECK(!nc_manif_find("/tmp/no_such_manifest_xyz", "/a", &e), "檔唔存在");
            CHECK(nc_manif_validate(mp), "完整 manifest validate 要 true");
            CHECK(!nc_manif_validate("/tmp/no_such_manifest_xyz"), "缺檔 validate 要 false");
            (void)remove(mp);
        }
    }

    printf("[7] 壞 CRC：find 要停（之前 entry 有效）\n");
    {
        const char *mp = "/tmp/ncManif_crc_test.bin";
        FILE *f = manif_open(mp);
        uint8_t r[256];
        const size_t n_ok = nc_manif_rec_set(r, sizeof r, "/ok", 1, sha, 0);
        manif_put(f, r, n_ok);
        const size_t n_bad = nc_manif_rec_set(r, sizeof r, "/bad", 2, sha, 0);
        manif_put(f, r, n_bad);
        const size_t n_lost = nc_manif_rec_set(r, sizeof r, "/lost", 3, sha, 0);
        manif_put(f, r, n_lost);
        manif_close(f);
        // 改 /bad 嘅 CRC 最後一個 byte。
        flip_byte_at(mp, (long)(NC_MANIF_HDR + n_ok + n_bad - 1));
        nc_manif_entry_t e;
        CHECK(nc_manif_find(mp, "/ok", &e), "壞 CRC 之前嘅 entry 仍然有效");
        CHECK(!nc_manif_find(mp, "/bad", &e), "壞 CRC 嘅 record 唔可以當有效");
        CHECK(!nc_manif_find(mp, "/lost", &e), "壞 CRC 之後要停，唔可以讀落去");
        CHECK(!nc_manif_validate(mp), "壞 CRC → validate false");
        (void)remove(mp);
    }

    printf("[8] 壞 CRC（第一筆／改 payload／改 path）\n");
    {
        const char *mp = "/tmp/ncManif_crc2_test.bin";
        uint8_t r[256];
        nc_manif_entry_t e;

        // 第一筆 CRC 壞 → 之後全部唔計（包括原本好嘅）。
        FILE *f = manif_open(mp);
        const size_t n1 = nc_manif_rec_set(r, sizeof r, "/a", 1, sha, 0);
        manif_put(f, r, n1);
        const size_t n2 = nc_manif_rec_set(r, sizeof r, "/b", 2, sha, 0);
        manif_put(f, r, n2);
        manif_close(f);
        flip_byte_at(mp, (long)(NC_MANIF_HDR + n1 - 1));
        CHECK(!nc_manif_find(mp, "/a", &e), "第一筆 CRC 壞 → /a 唔計");
        CHECK(!nc_manif_find(mp, "/b", &e), "第一筆 CRC 壞 → 要停，/b 唔計");
        CHECK(!nc_manif_validate(mp), "第一筆 CRC 壞 → validate false");
        (void)remove(mp);

        // 改 payload（size 欄）但唔改 CRC → CRC 唔夾。
        f = manif_open(mp);
        const size_t ns = nc_manif_rec_set(r, sizeof r, "/p", 0x1234u, sha, 0);
        manif_put(f, r, ns);
        manif_close(f);
        flip_byte_at(mp, (long)(NC_MANIF_HDR + 3 + 2));   // path "/p" 之後嘅 size 低位
        CHECK(!nc_manif_find(mp, "/p", &e), "payload 改咗 → CRC 唔夾 → 唔計");
        CHECK(!nc_manif_validate(mp), "payload 改咗 → validate false");
        (void)remove(mp);

        // 改 path 一個 byte → CRC 唔夾。
        f = manif_open(mp);
        const size_t np = nc_manif_rec_del(r, sizeof r, "/x");
        manif_put(f, r, np);
        manif_close(f);
        flip_byte_at(mp, (long)(NC_MANIF_HDR + 3));       // path 第一個 char
        CHECK(!nc_manif_find(mp, "/x", &e), "path 改咗 → CRC 唔夾 → 唔計");
        CHECK(!nc_manif_validate(mp), "path 改咗 → validate false");
        (void)remove(mp);
    }

    printf("[9] 截斷（truncated）／尾段垃圾\n");
    {
        const char *mp = "/tmp/ncManif_trunc_test.bin";
        uint8_t r[256];
        nc_manif_entry_t e;

        // 最後一筆無咗 3 個 byte（斷電 append）：前面 entry 有效；validate false。
        FILE *f = manif_open(mp);
        const size_t nh = nc_manif_rec_set(r, sizeof r, "/head", 1, sha, 0);
        manif_put(f, r, nh);
        const size_t nt = nc_manif_rec_set(r, sizeof r, "/tail", 9, sha, 0);
        manif_put(f, r, nt - 3);
        manif_close(f);
        CHECK(nc_manif_find(mp, "/head", &e), "半截尾之前嘅 entry 有效");
        CHECK(!nc_manif_find(mp, "/tail", &e), "半截 record 唔可以讀");
        CHECK(!nc_manif_validate(mp), "半截尾 → validate false");
        (void)remove(mp);

        // 只欠 1 個 CRC byte。
        f = manif_open(mp);
        const size_t nt1 = nc_manif_rec_set(r, sizeof r, "/tail", 9, sha, 0);
        manif_put(f, r, nt1 - 1);
        manif_close(f);
        CHECK(!nc_manif_find(mp, "/tail", &e), "欠 1 byte CRC → 唔計");
        CHECK(!nc_manif_validate(mp), "欠 1 byte CRC → validate false");
        (void)remove(mp);

        // 完整 record 後面多 2 個 garbage byte。
        f = manif_open(mp);
        const size_t ng = nc_manif_rec_set(r, sizeof r, "/ok", 1, sha, 0);
        manif_put(f, r, ng);
        manif_close(f);
        const uint8_t junk[2] = {0x00, 0x00};
        append_bytes(mp, junk, sizeof junk);
        CHECK(nc_manif_find(mp, "/ok", &e), "尾段垃圾唔影響已讀到嘅 entry");
        CHECK(!nc_manif_validate(mp), "尾段多餘 bytes → validate false");
        (void)remove(mp);

        // 只有 10 B header（連 header 都唔夠）。
        uint8_t short_hdr[10];
        memset(short_hdr, 0, sizeof short_hdr);
        FILE *sf = fopen(mp, "wb");
        CHECK(sf != NULL, "開短 header 檔");
        if (sf != NULL) {
            const size_t hn = nc_manif_hdr(short_hdr, sizeof short_hdr);
            CHECK(hn == 0, "cap 太細 header 要回 0");
            memcpy(short_hdr, "NCMANIF", 7);
            (void)fwrite(short_hdr, 1, sizeof short_hdr, sf);
            (void)fclose(sf);
        }
        CHECK(!nc_manif_validate(mp), "短 header → validate false");
        CHECK(!nc_manif_find(mp, "/ok", &e), "短 header → find false");
        (void)remove(mp);
    }

    printf("[10] SET／FLAG／DEL 次序＋重複 SET／DEL 後再 SET\n");
    {
        const char *mp = "/tmp/ncManif_seq_test.bin";
        FILE *f = manif_open(mp);
        uint8_t r[256];
        size_t n;

        n = nc_manif_rec_set(r, sizeof r, "/a", 0x11u, sha, 1);   // pending=1
        manif_put(f, r, n);
        n = nc_manif_rec_flag(r, sizeof r, "/a", 0);              // 清 pending
        manif_put(f, r, n);
        n = nc_manif_rec_set(r, sizeof r, "/b", 0x22u, sha, 0);
        manif_put(f, r, n);
        n = nc_manif_rec_del(r, sizeof r, "/b");                  // DEL
        manif_put(f, r, n);
        n = nc_manif_rec_flag(r, sizeof r, "/b", 1);              // DEL 之後 FLAG：要忽略
        manif_put(f, r, n);
        n = nc_manif_rec_flag(r, sizeof r, "/no_such", 1);        // 唔存在 FLAG：忽略
        manif_put(f, r, n);
        n = nc_manif_rec_set(r, sizeof r, "/c", 0x33u, sha, 1);
        manif_put(f, r, n);
        n = nc_manif_rec_del(r, sizeof r, "/c");
        manif_put(f, r, n);
        n = nc_manif_rec_set(r, sizeof r, "/c", 0x44u, sha, 0);   // DEL 之後再 SET：返嚟
        manif_put(f, r, n);
        n = nc_manif_rec_set(r, sizeof r, "/a", 0x55u, sha, 0);   // 覆蓋 /a
        manif_put(f, r, n);
        n = nc_manif_rec_flag(r, sizeof r, "/a", 1);              // 再 FLAG
        manif_put(f, r, n);
        manif_close(f);

        nc_manif_entry_t e;
        CHECK(nc_manif_find(mp, "/a", &e), "/a");
        CHECK(e.size == 0x55u && e.flags == 1, "/a 最新：size=%u flags=%u（預期 0x55／1）", e.size, e.flags);
        CHECK(!nc_manif_find(mp, "/b", &e), "/b 已 DEL（之後 FLAG 唔可以復活）");
        CHECK(nc_manif_find(mp, "/c", &e), "/c DEL 後再 SET 要返嚟");
        CHECK(e.size == 0x44u && e.flags == 0, "/c：size=%u flags=%u（預期 0x44／0）", e.size, e.flags);
        CHECK(!nc_manif_find(mp, "/no_such", &e), "唔存在");
        CHECK(nc_manif_validate(mp), "整串 SET／FLAG／DEL 要 validate true");
        (void)remove(mp);
    }

    printf("[11] validate：header 壞／type 壞／path 唔規範／只有 header\n");
    {
        const char *mp = "/tmp/ncManif_val_test.bin";
        uint8_t r[256];
        nc_manif_entry_t e;

        // 只有 header（空 FS scan 結果）：validate true、find false。
        FILE *f = manif_open(mp);
        manif_close(f);
        CHECK(nc_manif_validate(mp), "只有 header 係合法 manifest");
        CHECK(!nc_manif_find(mp, "/a", &e), "空 manifest 搵唔到");
        (void)remove(mp);

        // magic 壞。
        f = manif_open(mp);
        const size_t n_m = nc_manif_rec_set(r, sizeof r, "/a", 1, sha, 0);
        manif_put(f, r, n_m);
        manif_close(f);
        flip_byte_at(mp, 0);
        CHECK(!nc_manif_validate(mp), "magic 壞 → validate false");
        CHECK(!nc_manif_find(mp, "/a", &e), "magic 壞 → find false");
        (void)remove(mp);

        // version 壞。
        f = manif_open(mp);
        manif_put(f, r, n_m);
        manif_close(f);
        flip_byte_at(mp, 8);
        CHECK(!nc_manif_validate(mp), "ver 壞 → validate false");
        CHECK(!nc_manif_find(mp, "/a", &e), "ver 壞 → find false");
        (void)remove(mp);

        // 未知 type（type 9）：之前嘅 entry 有效、validate false。
        f = manif_open(mp);
        manif_put(f, r, n_m);
        const uint8_t bad_type[6] = {9, 2, 0, '/', 'z', 0};
        manif_put(f, bad_type, sizeof bad_type);
        manif_close(f);
        CHECK(nc_manif_find(mp, "/a", &e), "未知 type 之前嘅 entry 有效");
        CHECK(!nc_manif_find(mp, "/z", &e), "未知 type 唔計");
        CHECK(!nc_manif_validate(mp), "未知 type → validate false");
        (void)remove(mp);

        // path 冇 leading slash（CRC 係啱嘅）：validate false；find 到呢度要停。
        f = manif_open(mp);
        manif_put(f, r, n_m);
        const size_t n_badp = nc_manif_rec_del(r, sizeof r, "noslash");
        manif_put(f, r, n_badp);
        const size_t n_after = nc_manif_rec_set(r, sizeof r, "/after", 7, sha, 0);
        manif_put(f, r, n_after);
        manif_close(f);
        CHECK(nc_manif_find(mp, "/a", &e), "唔規範 path 之前嘅 entry 有效");
        CHECK(!nc_manif_find(mp, "noslash", &e), "唔規範 path 唔可以 match");
        CHECK(!nc_manif_find(mp, "/after", &e), "唔規範 path 之後要停");
        CHECK(!nc_manif_validate(mp), "唔規範 path → validate false");
        (void)remove(mp);
    }

    if (g_fail == 0) {
        printf("ncManif_test OK\n");
        return 0;
    }
    printf("ncManif_test FAIL（%d 項）\n", g_fail);
    return 1;
}
