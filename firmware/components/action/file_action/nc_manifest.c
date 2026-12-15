// NCMANIF 編碼（詳見 include/nc_manifest.h）。
//
// 刻意唔依賴 esp_rom_crc32（host test 要跑）：自帶一個標準 CRC32，
// 同 Python 的 zlib.crc32 完全一致（poly 0xEDB88320、init/final 取反）。
#include "nc_manifest.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static const uint8_t k_magic[8] = {'N', 'C', 'M', 'A', 'N', 'I', 'F', 0};

static uint32_t crc32_update(uint32_t crc, const void *data, size_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return crc;
}

static uint32_t crc32_of(const void *data, size_t n)
{
    return ~crc32_update(0xFFFFFFFFu, data, n);
}

static void wr_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void wr_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

// 砌 record 的共用頭：type + path_len + path。回傳寫到 payload 的 offset；
// 0 = 參數錯／cap 不夠。
static size_t rec_head(uint8_t *out, size_t cap, uint8_t type, const char *path)
{
    if (out == NULL || path == NULL) {
        return 0;
    }
    const size_t plen = strlen(path);
    if (plen == 0 || plen > NC_MANIF_PATH_MAX) {
        return 0;
    }
    const size_t need = 1 + 2 + plen + 4;          // 頭 + path + 尾 CRC
    if (cap < need) {
        return 0;
    }
    out[0] = type;
    wr_u16(out + 1, (uint16_t)plen);
    memcpy(out + 3, path, plen);
    return 3 + plen;
}

// 收尾：計 CRC（覆蓋 type..payload）、寫落尾。
static size_t rec_tail(uint8_t *out, size_t body_len)
{
    wr_u32(out + body_len, crc32_of(out, body_len));
    return body_len + 4;
}

size_t nc_manif_hdr(uint8_t *out, size_t cap)
{
    if (out == NULL || cap < NC_MANIF_HDR) {
        return 0;
    }
    memcpy(out, k_magic, sizeof(k_magic));
    wr_u16(out + 8, NC_MANIF_VER);
    wr_u16(out + 10, 0);
    wr_u32(out + 12, 0);
    return NC_MANIF_HDR;
}

size_t nc_manif_rec_set(uint8_t *out, size_t cap, const char *path,
                        uint32_t size, const uint8_t sha[32], uint8_t flags)
{
    if (sha == NULL) {
        return 0;
    }
    const size_t off = rec_head(out, cap, NC_MANIF_REC_SET, path);
    if (off == 0) {
        return 0;
    }
    if (cap < off + 4 + 32 + 1 + 4) {
        return 0;
    }
    wr_u32(out + off, size);
    memcpy(out + off + 4, sha, 32);
    out[off + 36] = flags;
    return rec_tail(out, off + 37);
}

size_t nc_manif_rec_del(uint8_t *out, size_t cap, const char *path)
{
    const size_t off = rec_head(out, cap, NC_MANIF_REC_DEL, path);
    if (off == 0) {
        return 0;
    }
    return rec_tail(out, off);
}

size_t nc_manif_rec_flag(uint8_t *out, size_t cap, const char *path, uint8_t flags)
{
    const size_t off = rec_head(out, cap, NC_MANIF_REC_FLAG, path);
    if (off == 0) {
        return 0;
    }
    if (cap < off + 1 + 4) {
        return 0;
    }
    out[off] = flags;
    return rec_tail(out, off + 1);
}

uint16_t nc_manif_hdr_ver(const uint8_t *buf, size_t len)
{
    if (buf == NULL || len < NC_MANIF_HDR || memcmp(buf, k_magic, sizeof(k_magic)) != 0) {
        return 0;
    }
    return (uint16_t)(buf[8] | (uint16_t)(buf[9] << 8));
}

size_t nc_manif_rec_len(const uint8_t *rec, size_t cap)
{
    if (rec == NULL || cap < 1 + 2) {
        return 0;
    }
    const uint8_t type = rec[0];
    const size_t plen = (size_t)(rec[1] | (uint16_t)(rec[2] << 8));
    if (plen == 0 || plen > NC_MANIF_PATH_MAX) {
        return 0;
    }
    size_t body = 3 + plen;
    switch (type) {
    case NC_MANIF_REC_SET:  body += 4 + 32 + 1; break;
    case NC_MANIF_REC_DEL:                    break;
    case NC_MANIF_REC_FLAG: body += 1;        break;
    default:                return 0;
    }
    body += 4;                                // CRC
    return (body <= cap) ? body : 0;
}

typedef struct {
    uint8_t  type;
    uint16_t plen;
    uint8_t  payload[37];
    char     path[NC_MANIF_PATH_MAX + 1];
} manif_rec_t;

typedef enum {
    REC_OK = 0,
    REC_EOF,            // 乾淨 EOF（讀到 0 bytes 而且冇 I/O error）
    REC_BAD,            // 截斷／唔識 type／path 唔規範／CRC 唔啱
} rec_res_t;

// 由 FILE* 讀一筆 record 並驗 CRC（覆蓋 type..payload）。成功先填 rec。
// path 直接讀入 rec->path（唔另開 stack buffer：decode 任務棧緊張）。
static rec_res_t manif_rec_next(FILE *f, manif_rec_t *rec)
{
    uint8_t rh[3];
    const size_t got = fread(rh, 1, sizeof rh, f);
    if (got == 0) {
        return ferror(f) ? REC_BAD : REC_EOF;
    }
    if (got != sizeof rh) {
        return REC_BAD;
    }
    const uint8_t type = rh[0];
    const uint16_t plen = (uint16_t)(rh[1] | (uint16_t)(rh[2] << 8));
    if (plen == 0 || plen > NC_MANIF_PATH_MAX) {
        return REC_BAD;
    }
    size_t paylen = 0;
    switch (type) {
    case NC_MANIF_REC_SET:  paylen = 37; break;
    case NC_MANIF_REC_DEL:  paylen = 0;  break;
    case NC_MANIF_REC_FLAG: paylen = 1;  break;
    default:                return REC_BAD;
    }
    if (fread(rec->path, 1, plen, f) != plen) {
        return REC_BAD;
    }
    if (paylen != 0 && fread(rec->payload, 1, paylen, f) != paylen) {
        return REC_BAD;
    }
    uint8_t crc[4];
    if (fread(crc, 1, sizeof crc, f) != sizeof crc) {
        return REC_BAD;
    }
    uint32_t c = 0xFFFFFFFFu;
    c = crc32_update(c, rh, sizeof rh);
    c = crc32_update(c, rec->path, plen);
    if (paylen != 0) {
        c = crc32_update(c, rec->payload, paylen);
    }
    c = ~c;
    if (c != rd_u32(crc)) {
        return REC_BAD;
    }
    // path 規範（manifest key）：一定要 leading '/'、唔可以有 embedded NUL。
    if (rec->path[0] != '/' || memchr(rec->path, '\0', plen) != NULL) {
        return REC_BAD;
    }
    rec->path[plen] = '\0';
    rec->type = type;
    rec->plen = plen;
    return REC_OK;
}

bool nc_manif_find(const char *manifest_path, const char *path, nc_manif_entry_t *out)
{
    if (manifest_path == NULL || path == NULL || out == NULL) {
        return false;
    }
    FILE *f = fopen(manifest_path, "rb");
    if (f == NULL) {
        return false;
    }
    uint8_t hdr[NC_MANIF_HDR];
    bool found = false;
    nc_manif_entry_t cur;
    memset(&cur, 0, sizeof(cur));
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr ||
        nc_manif_hdr_ver(hdr, sizeof hdr) != NC_MANIF_VER) {
        fclose(f);
        return false;
    }
    for (;;) {
        manif_rec_t rec;
        const rec_res_t rr = manif_rec_next(f, &rec);
        if (rr != REC_OK) {
            break;              // 壞 CRC／截斷／唔識：停，之前嘅 entry 仍然有效
        }
        const bool same = (strcmp(rec.path, path) == 0);
        if (rec.type == NC_MANIF_REC_SET) {
            if (same) {
                found = true;
                snprintf(cur.path, sizeof(cur.path), "%s", path);
                cur.size = rd_u32(rec.payload);
                cur.flags = rec.payload[36];
            }
        } else if (rec.type == NC_MANIF_REC_DEL) {
            if (same) {
                found = false;
            }
        } else if (rec.type == NC_MANIF_REC_FLAG) {
            if (same && found) {
                cur.flags = rec.payload[0];
            }
        }
    }
    fclose(f);
    if (found) {
        *out = cur;
    }
    return found;
}

bool nc_manif_validate(const char *manifest_path)
{
    if (manifest_path == NULL) {
        return false;
    }
    FILE *f = fopen(manifest_path, "rb");
    if (f == NULL) {
        return false;
    }
    uint8_t hdr[NC_MANIF_HDR];
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr ||
        nc_manif_hdr_ver(hdr, sizeof hdr) != NC_MANIF_VER) {
        fclose(f);
        return false;
    }
    bool ok = true;
    for (;;) {
        manif_rec_t rec;
        const rec_res_t rr = manif_rec_next(f, &rec);
        if (rr == REC_EOF) {
            break;              // 乾淨 EOF：所有 record 都驗過
        }
        if (rr != REC_OK) {
            ok = false;
            break;
        }
    }
    fclose(f);
    return ok;
}
