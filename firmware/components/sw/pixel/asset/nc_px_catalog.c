// nc_px_catalog.c — 效果目錄的文字生成＋併入＋檔案 I/O。
//
// 見 nc_px_catalog.h 的契約。三個部分：
//   ① cat_build()：由 paint 的資產表（掃描結果）＋ caller 的 `.nce` 自述生成目錄 JSON；
//   ② nc_px_catalog_merge()：純函式，把目錄 member 併入 effects.json 文字（其餘原封不動）；
//   ③ nc_px_catalog_write()：讀 effects.json → 併 → 有變才寫（.tmp → rename）。
//
// 為什麼用文字拼接而唔用 cJSON：effects.json 係使用者手改／WebMaster 編輯的檔，
// 用 DOM 重印會重排佢成個檔（包括 _comment 與排版）。呢度只換一個 member。
#include "nc_px_catalog.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

#include "nc_px_asset.h"
#include "nc_px_name_dict.h"

static const char *TAG = "px_cat";

#define CAT_FILE_MAX 16384      // 同 effects.json 掃描上限一致
#define CAT_PATH_MAX 192

// ───────────────────────── ① 生成目錄文字 ─────────────────────────

typedef struct {
    char  *p;
    size_t n;
    size_t cap;
    bool   oom;
} sb_t;

static void sb_need(sb_t *b, size_t extra)
{
    if (b->oom) {
        return;
    }
    const size_t need = b->n + extra + 1;
    if (need <= b->cap) {
        return;
    }
    size_t cap = (b->cap != 0) ? b->cap : 256;
    while (cap < need) {
        cap *= 2;
    }
    char *np = (char *)realloc(b->p, cap);
    if (np == NULL) {
        b->oom = true;
        return;
    }
    b->p = np;
    b->cap = cap;
}

static void sb_addf(sb_t *b, const char *fmt, ...)
{
    char tmp[1024];                 // 最長一段 = examples 區塊（~700 B）
    va_list ap;
    va_start(ap, fmt);
    const int k = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (k < 0 || (size_t)k >= sizeof(tmp)) {
        b->oom = true;
        return;
    }
    sb_need(b, (size_t)k);
    if (b->oom) {
        return;
    }
    memcpy(b->p + b->n, tmp, (size_t)k);
    b->n += (size_t)k;
    b->p[b->n] = '\0';
}

static const char *type_name(uint8_t type)
{
    switch (type) {
    case NC_PX_CAT_TYPE_I16:   return "i16";
    case NC_PX_CAT_TYPE_BOOL:  return "bool";
    case NC_PX_CAT_TYPE_COLOR: return "color";       // 值 = 顏色表 ID（唔係 packed RGB）
    default:                   return "u16";
    }
}

static const char *asset_name(const nc_px_asset_t *a)
{
    if (a == NULL) {
        return NULL;
    }
    return (a->name != NULL) ? a->name : nc_px_name_dict_global_str(a->name_id);
}

// program segment 嘅 type = 數值產生器名（唔係效果名）。
static const char *seg_type_name(uint8_t t)
{
    switch (t) {
    case NC_PX_SEG_KEEP:            return "keep";
    case NC_PX_SEG_MATH_NOW:        return "math_now";
    case NC_PX_SEG_SQUARE_WAVE_NOW: return "square_wave_now";
    case NC_PX_SEG_PULSE_WAVE:      return "pulse_wave";
    case NC_PX_SEG_PULSE:           return "pulse";
    case NC_PX_SEG_STARTER:         return "starter";
    case NC_PX_SEG_TRI_NOW:         return "tri_now";
    case NC_PX_SEG_CROSS_BREATH:    return "cross_breath";
    case NC_PX_SEG_CROSS_COMET:     return "cross_comet";
    case NC_PX_SEG_CROSS_PULSE:     return "cross_pulse";
    case NC_PX_SEG_CROSS_METEOR:    return "cross_meteor";
    case NC_PX_SEG_CROSS_SWIPE:     return "cross_swipe";
    case NC_PX_SEG_CROSS_VEINS:     return "cross_veins";
    case NC_PX_SEG_CROSS_FADE:      return "cross_fade";
    case NC_PX_SEG_WAVE:            return "wave";
    default:                        return "?";
    }
}

// 生成目錄 JSON 值（唔含 "catalog": 前綴）。回 NULL = 記憶體不足。
static char *cat_build(nc_px_cat_lookup_t get)
{
    const int n = nc_px_asset_count();
    sb_t b = { 0 };
    int emitted = 0;

    sb_addf(&b, "{\n"
                "    \"_comment\": \"開機掃描後自動生成；手改會被下次開機覆蓋\",\n"
                "    \"version\": 1,\n"
                "    \"n\": %d,\n"
                "    \"effects\": [", n);

    for (int i = 0; i < n; i++) {
        const nc_px_asset_t *a = nc_px_asset_at(i);
        const char *name = asset_name(a);
        if (a == NULL || name == NULL || name[0] == '\0') {
            continue;
        }
        if (a->kind == NC_PX_ASSET_NCE) {
            nc_px_cat_head_t h;
            memset(&h, 0, sizeof(h));
            const bool known = (get != NULL) && get(name, &h, NULL, 0);
            nc_px_cat_param_t *pp = NULL;
            if (known && h.nparam > 0) {
                pp = (nc_px_cat_param_t *)malloc(
                    (size_t)h.nparam * sizeof(nc_px_cat_param_t));
                if (pp != NULL && !get(name, &h, pp, h.nparam)) {
                    free(pp);
                    pp = NULL;
                }
            }
            if (emitted > 0) {
                sb_addf(&b, ",");
            }
            sb_addf(&b, "\n      {\"name\": \"%s\", \"kind\": \"nce\", \"ok\": %d",
                    name, (known && h.ok) ? 1 : 0);
            if (known && h.px != 0) {
                sb_addf(&b, ", \"px\": %u", (unsigned)h.px);
            }
            sb_addf(&b, ",\n       \"keys\": [");
            for (uint8_t k = 0; k < (known ? h.nparam : 0); k++) {
                sb_addf(&b, "%s\"%s\"", (k != 0) ? ", " : "",
                        (pp != NULL) ? pp[k].key : "");
            }
            sb_addf(&b, "],\n       \"params\": [");
            for (uint8_t k = 0; k < (known ? h.nparam : 0); k++) {
                const nc_px_cat_param_t *p = &pp[k];
                sb_addf(&b, "%s\n         {\"slot\": %u, \"key\": \"%s\", \"type\": \"%s\","
                            " \"min\": %u, \"max\": %u, \"def\": %u}",
                        (k != 0) ? "," : "", (unsigned)p->slot, p->key,
                        type_name(p->type), (unsigned)p->min, (unsigned)p->max,
                        (unsigned)p->def);
            }
            sb_addf(&b, "]}");
            free(pp);
            emitted++;
        } else {
            if (emitted > 0) {
                sb_addf(&b, ",");
            }
            sb_addf(&b, "\n      {\"name\": \"%s\", \"kind\": \"json\", \"ok\": 1"
                        ",\n       \"pixel_n\": %u,\n       \"program\": [",
                    name, (unsigned)a->pixel_hint);
            for (uint16_t s = 0; s < a->nseg; s++) {
                const nc_px_seg_t *g = nc_px_asset_seg(a, s);
                if (g == NULL) {
                    break;
                }
                if (g->type == NC_PX_SEG_CROSS_COMET) {
                    sb_addf(&b, "%s\n         {\"type\":\"cross_comet\",\"end_Time\":%u,"
                                "\"path_start\":%u,\"path_length\":%u,\"path_total\":%u,"
                                "\"direction\":%u,\"fade_ms\":%u,\"l_lim\":%u,\"l_max\":%u,"
                                "\"ramp_ms\":%u,\"cycle_ms\":%u,\"final_ms\":%u,"
                                "\"initial_count\":%u,\"final_count\":%u,"
                                "\"core\":%u,\"tail\":%u,\"half_sine\":%u}",
                            s ? "," : "", g->end_f,
                            g->path_start, g->path_length, g->path_total,
                            g->direction, g->fade_ms, g->l_lim, g->l_max,
                            g->ramp_ms, g->cycle_ms, g->final_ms,
                            g->initial_count, g->final_count,
                            g->core, g->tail, g->half_sine);
                    continue;
                }
                if (g->type == NC_PX_SEG_CROSS_PULSE) {
                    sb_addf(&b, "%s\n         {\"type\":\"cross_pulse\",\"end_Time\":%u,"
                                "\"path_start\":%u,\"path_length\":%u,\"path_total\":%u,"
                                "\"direction\":%u,\"l_lim\":%u,\"l_max\":%u,\"cycle_ms\":%u,"
                                "\"core\":%u,\"tail\":%u,"
                                "\"beat_ms\":%u,\"unit\":%u,\"back\":%u,\"depth\":%u}",
                            s ? "," : "", g->end_f,
                            g->path_start, g->path_length, g->path_total,
                            g->direction, g->l_lim, g->l_max, g->cycle_ms,
                            g->core, g->tail,
                            g->beat_ms, g->unit, g->back, g->depth);
                    continue;
                }
                if (g->type == NC_PX_SEG_CROSS_METEOR) {
                    sb_addf(&b, "%s\n         {\"type\":\"cross_meteor\",\"end_Time\":%u,"
                                "\"path_start\":%u,\"path_length\":%u,\"path_total\":%u,"
                                "\"direction\":%u,\"l_lim\":%u,\"l_max\":%u,"
                                "\"core\":%u,"
                                "\"seek_ms\":%u,\"meteor_speed\":%u,\"intensity\":%u,\"channel\":%u}",
                            s ? "," : "", g->end_f,
                            g->path_start, g->path_length, g->path_total,
                            g->direction, g->l_lim, g->l_max,
                            g->core,
                            g->seek_ms, g->meteor_speed, g->intensity, g->channel);
                    continue;
                }
                if (g->type == NC_PX_SEG_CROSS_SWIPE) {
                    sb_addf(&b, "%s\n         {\"type\":\"cross_swipe\",\"end_Time\":%u,"
                                "\"path_start\":%u,\"path_length\":%u,\"path_total\":%u,"
                                "\"direction\":%u,\"l_lim\":%u,\"l_max\":%u,"
                                "\"core\":%u,"
                                "\"trial1\":%u,\"trial2\":%u,\"trial3\":%u,\"decay\":%u}",
                            s ? "," : "", g->end_f,
                            g->path_start, g->path_length, g->path_total,
                            g->direction, g->l_lim, g->l_max,
                            g->core,
                            g->trial1, g->trial2, g->trial3, g->decay);
                    continue;
                }
                if (g->type == NC_PX_SEG_CROSS_VEINS) {
                    sb_addf(&b, "%s\n         {\"type\":\"cross_veins\",\"end_Time\":%u,"
                                "\"path_start\":%u,\"path_length\":%u,\"path_total\":%u,"
                                "\"direction\":%u,\"l_lim\":%u,\"l_max\":%u,"
                                "\"cycle_ms\":%u,"
                                "\"core\":%u,\"tail\":%u,\"unit\":%u,"
                                "\"initial_count\":%u,\"beat_ms\":%u,\"swipe\":%u,\"depth\":%u}",
                            s ? "," : "", g->end_f,
                            g->path_start, g->path_length, g->path_total,
                            g->direction, g->l_lim, g->l_max,
                            g->cycle_ms,
                            g->core, g->tail, g->unit,
                            g->initial_count, g->beat_ms, g->swipe, g->depth);
                    continue;
                }
                if (g->type == NC_PX_SEG_CROSS_FADE) {
                    sb_addf(&b, "%s\n         {\"type\":\"cross_fade\",\"end_Time\":%u,"
                                "\"delay_ms\":%u,\"fade_ms\":%u,\"edge\":%u,\"l_lim\":%u,\"l_max\":%u}",
                            s ? "," : "", g->end_f, g->delay_ms, g->fade_ms, g->edge, g->l_lim, g->l_max);
                    continue;
                }
                if (g->type == NC_PX_SEG_CROSS_BREATH) {
                    sb_addf(&b, "%s\n         {\"type\":\"cross_breath\",\"end_Time\":%u,"
                                "\"path_start\":%u,\"path_length\":%u,\"path_total\":%u,"
                                "\"direction\":%u,\"cycle_frames\":%u,\"swipe\":%u,\"comet\":%u,\"l_lim\":%u,\"l_max\":%u}",
                            s ? "," : "", g->end_f, g->path_start, g->path_length, g->path_total,
                            g->direction, g->cycle_frames, g->swipe, g->comet, g->l_lim, g->l_max);
                    continue;
                }
                sb_addf(&b, "%s\n         {\"type\": \"%s\", \"F\": %u, \"l_max\": %u,"
                            " \"l_lim\": %u, \"phi\": %u, \"end_Time\": %u,"
                            " \"pulse\": %u}",
                        (s != 0) ? "," : "", seg_type_name(g->type),
                        (unsigned)g->f, (unsigned)g->l_max, (unsigned)g->l_lim,
                        (unsigned)g->phi, (unsigned)g->end_f, (unsigned)g->pulse);
            }
            sb_addf(&b, "\n       ],\n       \"playback\": {\"step\": %u,"
                        " \"spacing\": %u, \"offset\": %u, \"speed\": %u,"
                        " \"reverse\": %s},\n       \"keys\": [],\n"
                        "       \"params\": []}",
                    (unsigned)a->step, (unsigned)a->spacing, (unsigned)a->offset,
                    (unsigned)(a->speed ? a->speed : 1),
                    a->reverse ? "true" : "false");
            emitted++;
        }
    }
    sb_addf(&b, "\n    ]\n  }");
    if (b.oom) {
        free(b.p);
        return NULL;
    }
    if (b.p == NULL) {                      // 0 個效果：仍然要交一個合法值
        static const char empty[] = "{\"version\": 1, \"effects\": []}";
        b.p = (char *)malloc(sizeof(empty));
        if (b.p != NULL) {
            memcpy(b.p, empty, sizeof(empty));
        }
    }
    return b.p;
}

char *nc_px_catalog_build(nc_px_cat_lookup_t get)
{
    return cat_build(get);
}

// ───────────────────────── ② 文字併入（純函式）─────────────────────────

static bool is_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static size_t skip_ws(const char *s, size_t n, size_t i)
{
    while (i < n && is_ws(s[i])) {
        i++;
    }
    return i;
}

// i 指向 '；回 '}' 之後的 index；錯誤回 0。
static size_t skip_str(const char *s, size_t n, size_t i)
{
    if (i >= n || s[i] != '"') {
        return 0;
    }
    for (i++; i < n; i++) {
        if (s[i] == '\\') {
            i++;
            continue;
        }
        if (s[i] == '"') {
            return i + 1;
        }
    }
    return 0;
}

// 跳過一個 JSON 值；回 index after；錯誤回 0。
static size_t skip_val(const char *s, size_t n, size_t i)
{
    if (i >= n) {
        return 0;
    }
    if (s[i] == '"') {
        return skip_str(s, n, i);
    }
    if (s[i] == '{' || s[i] == '[') {
        int depth = 0;
        while (i < n) {
            const char c = s[i];
            if (c == '"') {
                i = skip_str(s, n, i);
                if (i == 0) {
                    return 0;
                }
                continue;
            }
            if (c == '{' || c == '[') {
                depth++;
            } else if (c == '}' || c == ']') {
                depth--;
                if (depth == 0) {
                    return i + 1;
                }
            }
            i++;
        }
        return 0;
    }
    const size_t st = i;
    while (i < n && !is_ws(s[i]) && s[i] != ',' && s[i] != '}' && s[i] != ']') {
        i++;
    }
    return (i > st) ? i : 0;
}

// 搵 root object 的 top-level member：*kbeg = key 開引號、*vend = value 之後。
static bool member_span(const char *s, size_t n, const char *key,
                        size_t *kbeg, size_t *vend)
{
    size_t i = skip_ws(s, n, 0);
    if (i >= n || s[i] != '{') {
        return false;
    }
    i = skip_ws(s, n, i + 1);
    if (i >= n || s[i] == '}') {
        return false;
    }
    const size_t klen = strlen(key);
    for (;;) {
        if (i >= n || s[i] != '"') {
            return false;
        }
        const size_t kb = i;
        i = skip_str(s, n, i);
        if (i == 0) {
            return false;
        }
        const bool same = (i - kb == klen + 2) && (memcmp(s + kb + 1, key, klen) == 0);
        i = skip_ws(s, n, i);
        if (i >= n || s[i] != ':') {
            return false;
        }
        i = skip_ws(s, n, i + 1);
        i = skip_val(s, n, i);
        if (i == 0) {
            return false;
        }
        if (same) {
            *kbeg = kb;
            *vend = i;
            return true;
        }
        i = skip_ws(s, n, i);
        if (i < n && s[i] == ',') {
            i = skip_ws(s, n, i + 1);
            continue;
        }
        return false;
    }
}

esp_err_t nc_px_catalog_merge(const char *json, size_t len, const char *cat,
                              char **out, bool *changed)
{
    if (json == NULL || cat == NULL || out == NULL || changed == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;
    *changed = false;

    size_t kbeg = 0, vend = 0;
    if (member_span(json, len, "catalog", &kbeg, &vend)) {
        size_t vb = kbeg;
        while (vb < vend && json[vb] != ':') {
            vb++;
        }
        vb = skip_ws(json, vend, vb + 1);
        size_t ve = vend;
        while (ve > vb && is_ws(json[ve - 1])) {
            ve--;
        }
        const size_t clen = strlen(cat);
        if (ve - vb == clen && memcmp(json + vb, cat, clen) == 0) {
            return ESP_OK;                     // 內容一樣：唔寫
        }
        static const char k_hdr[] = "\"catalog\": ";
        const size_t hdr = sizeof(k_hdr) - 1;
        char *r = (char *)malloc(len - (vend - kbeg) + hdr + clen + 1);
        if (r == NULL) {
            return ESP_ERR_NO_MEM;
        }
        size_t off = 0;
        memcpy(r + off, json, kbeg);
        off += kbeg;
        memcpy(r + off, k_hdr, hdr);
        off += hdr;
        memcpy(r + off, cat, clen);
        off += clen;
        memcpy(r + off, json + vend, len - vend);
        off += len - vend;
        r[off] = '\0';
        *out = r;
        *changed = true;
        return ESP_OK;
    }

    // 冇 catalog：插在 root 收 '}' 之前。
    size_t end = len;
    while (end > 0 && is_ws(json[end - 1])) {
        end--;
    }
    if (end == 0 || json[end - 1] != '}') {
        return ESP_ERR_INVALID_ARG;            // 唔係單一 root object
    }
    const size_t close_at = end - 1;
    const size_t root_open = skip_ws(json, len, 0);
    if (root_open >= close_at || json[root_open] != '{') {
        return ESP_ERR_INVALID_ARG;
    }
    const bool empty_root = (skip_ws(json, len, root_open + 1) == close_at);
    const char *sep = empty_root ? "\n  \"catalog\": " : ",\n  \"catalog\": ";
    const size_t seplen = strlen(sep);
    const size_t clen = strlen(cat);
    // +1 = 額外插入嘅 '\n'，+1 = NUL（之前漏咗 '\n' 嗰 byte，ASan 捉到寫過界）。
    char *r = (char *)malloc(len + seplen + clen + 2);
    if (r == NULL) {
        return ESP_ERR_NO_MEM;
    }
    size_t off = 0;
    memcpy(r + off, json, close_at);
    off += close_at;
    memcpy(r + off, sep, seplen);
    off += seplen;
    memcpy(r + off, cat, clen);
    off += clen;
    r[off++] = '\n';
    memcpy(r + off, json + close_at, len - close_at);
    off += len - close_at;
    r[off] = '\0';
    *out = r;
    *changed = true;
    return ESP_OK;
}

// ───────────────────────── ③ 檔案 I/O ─────────────────────────

static esp_err_t read_text(const char *path, char **out, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return ESP_ERR_NOT_FOUND;
    }
    char *buf = (char *)malloc(CAT_FILE_MAX + 1);
    if (buf == NULL) {
        fclose(f);
        return ESP_ERR_NO_MEM;
    }
    const size_t got = fread(buf, 1, CAT_FILE_MAX, f);
    const bool too_big = (got == CAT_FILE_MAX) && (fgetc(f) != EOF);
    fclose(f);
    if (too_big) {
        free(buf);
        return ESP_ERR_INVALID_SIZE;
    }
    buf[got] = '\0';
    *out = buf;
    *len = got;
    return ESP_OK;
}

static esp_err_t write_text_atomic(const char *path, const char *data)
{
    char tmp[CAT_PATH_MAX];
    const int n = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (n < 0 || (size_t)n >= sizeof(tmp)) {
        return ESP_ERR_INVALID_SIZE;
    }
    FILE *f = fopen(tmp, "wb");
    if (f == NULL) {
        ESP_LOGW(TAG, "%s：開唔到（errno %d）", tmp, errno);
        return ESP_FAIL;
    }
    const size_t len = strlen(data);
    const bool wrote = (fwrite(data, 1, len, f) == len);
    const bool flushed = (fflush(f) == 0);
    const bool closed = (fclose(f) == 0);
    if (!wrote || !flushed || !closed) {
        ESP_LOGW(TAG, "%s：寫唔入（errno %d，wrote=%d flush=%d）", tmp, errno,
                 (int)wrote, (int)flushed);
        (void)remove(tmp);
        return ESP_FAIL;
    }
    // FatFs 的 f_rename 唔會覆蓋已有檔（FR_EXIST）→ 先試 rename，EEXIST 就 remove+rename。
    // 呢個窗口好短（開機一次、幾 ms），比寫半截檔好。
    if (rename(tmp, path) != 0) {
        if (errno != EEXIST) {
            ESP_LOGW(TAG, "%s → %s：rename 失敗（errno %d）", tmp, path, errno);
            (void)remove(tmp);
            return ESP_FAIL;
        }
        (void)remove(path);
        if (rename(tmp, path) != 0) {
            ESP_LOGW(TAG, "%s → %s：rename（覆蓋）失敗（errno %d）", tmp, path, errno);
            (void)remove(tmp);
            return ESP_FAIL;
        }
    }
    return ESP_OK;
}

esp_err_t nc_px_catalog_write(const char *dir, nc_px_cat_lookup_t get)
{
    if (dir == NULL || dir[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    char path[CAT_PATH_MAX];
    const int n = snprintf(path, sizeof(path), "%s/effects.json", dir);
    if (n < 0 || (size_t)n >= sizeof(path)) {
        return ESP_ERR_INVALID_SIZE;
    }
    char *orig = NULL;
    size_t olen = 0;
    esp_err_t e = read_text(path, &orig, &olen);
    if (e != ESP_OK) {
        if (e == ESP_ERR_NOT_FOUND) {
            ESP_LOGI(TAG, "冇 %s → 唔生成目錄（唔會建立新檔）", path);
        } else {
            ESP_LOGW(TAG, "%s：讀唔到（%s）", path, esp_err_to_name(e));
        }
        return e;
    }
    char *cat = cat_build(get);
    if (cat == NULL) {
        free(orig);
        return ESP_ERR_NO_MEM;
    }
    char *merged = NULL;
    bool changed = false;
    e = nc_px_catalog_merge(orig, olen, cat, &merged, &changed);
    free(orig);
    free(cat);
    if (e != ESP_OK) {
        ESP_LOGW(TAG, "%s：合併失敗（%s）→ 原檔不動", path, esp_err_to_name(e));
        return e;
    }
    if (!changed) {
        ESP_LOGI(TAG, "目錄冇變（%s）", path);
        return ESP_OK;
    }
    e = write_text_atomic(path, merged);
    if (e == ESP_OK) {
        ESP_LOGI(TAG, "目錄已更新 %s（%u B）", path, (unsigned)strlen(merged));
    } else {
        ESP_LOGW(TAG, "%s：寫入失敗（%s）", path, esp_err_to_name(e));
    }
    free(merged);
    return e;
}
