// nc_px_registry.c — 效果／數值產生器 capability registry。
//
// 用家要求：一個「註冊表」而唔係實際運行內容；列出有幾多 effect／value generator，
// 每個自己講清楚要輸入乜參數。呢份 JSON 只描述 implemented types（唔包 loaded assets）。
// 改 effect descriptor 或 generator 時要同步呢度（catalog_test 會 assert 數目／名字）。
#include "nc_px_registry.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

static const char *TAG = "px_reg";

// 注意：effects = 內建 C effect implementation（nc_px_engine_desc_t：wave／solid／ramp），
// 唔係 JSON 資產（breathe…）或 .nce 插件。Value generators = program[].type。
// 所有 param 都有 default；required=true 代表「正常運作要明寫」（parser 可能有 fallback）。
static const char k_registry_json[] =
    "{\n"
    "  \"version\": 1,\n"
    "  \"type\": \"effect_capability_registry\",\n"
    "  \"_comment\": \"Static catalogue of implemented effect types and value generators with parameter schemas. NOT loaded assets or live values.\",\n"
    "  \"counts\": {\"effects\": 3, \"value_generators\": 6},\n"
    "  \"effects\": [\n"
    "    {\n"
    "      \"name\": \"wave\",\n"
    "      \"source\": \"builtin_c\",\n"
    "      \"output\": \"buffer\",\n"
    "      \"description\": \"Built-in C effect: pure-colour wave + breathing (R,G,B in turn).\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"gain\", \"type\": \"u8\", \"min\": 0, \"max\": 255, \"default\": 60, \"required\": false},\n"
    "        {\"key\": \"breath_ms\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"default\": 4000, \"required\": false},\n"
    "        {\"key\": \"wave_ms\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"default\": 3000, \"required\": false}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"solid\",\n"
    "      \"source\": \"builtin_c\",\n"
    "      \"output\": \"buffer\",\n"
    "      \"description\": \"Built-in C effect: single colour (r,g,b + frac sub-level).\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"r\", \"type\": \"u8\", \"min\": 0, \"max\": 255, \"default\": 24, \"required\": false},\n"
    "        {\"key\": \"g\", \"type\": \"u8\", \"min\": 0, \"max\": 255, \"default\": 24, \"required\": false},\n"
    "        {\"key\": \"b\", \"type\": \"u8\", \"min\": 0, \"max\": 255, \"default\": 24, \"required\": false},\n"
    "        {\"key\": \"frac\", \"type\": \"u8\", \"min\": 0, \"max\": 255, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"gain\", \"type\": \"u8\", \"min\": 0, \"max\": 255, \"default\": 60, \"required\": false}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"ramp\",\n"
    "      \"source\": \"builtin_c\",\n"
    "      \"output\": \"buffer\",\n"
    "      \"description\": \"Built-in C effect: linear ramp across the whole chain.\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"gain\", \"type\": \"u8\", \"min\": 0, \"max\": 255, \"default\": 60, \"required\": false}\n"
    "      ]\n"
    "    }\n"
    "  ],\n"
    "  \"value_generators\": [\n"
    "    {\n"
    "      \"name\": \"keep\", \"result\": \"u12\",\n"
    "      \"description\": \"Keep the previous segment's end value.\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"math_now\", \"result\": \"u12\",\n"
    "      \"description\": \"Sine value generator.\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"F\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"default\": 0, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"phi\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"square_wave_now\", \"result\": \"u12\",\n"
    "      \"description\": \"Square-wave value generator (fixed 50% duty).\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"F\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"default\": 0, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"phi\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"pulse_wave\", \"result\": \"u12\",\n"
    "      \"description\": \"Pulse threshold generator (pulse = sine threshold).\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"F\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"default\": 0, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"phi\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"pulse\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 2047, \"required\": true},\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"pulse\", \"result\": \"u12\",\n"
    "      \"description\": \"Sparse pulse generator (pulse = width within gap).\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"F\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"default\": 0, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"phi\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 0, \"required\": false},\n"
    "        {\"key\": \"pulse\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"default\": 2047, \"required\": true},\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"starter\", \"result\": \"u12\",\n"
    "      \"description\": \"Leading black segment (value 0).\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true}\n"
    "      ]\n"
    "    }\n"
    "  ]\n"
    "}\n";

const char *nc_px_registry_json(void)
{
    return k_registry_json;
}

esp_err_t nc_px_registry_write(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    const size_t len = strlen(k_registry_json);
    FILE *old = fopen(path, "rb");
    if (old != NULL) {
        char *buf = (char *)malloc(len + 1);
        bool same = false;
        if (buf != NULL) {
            const size_t got = fread(buf, 1, len + 1, old);
            same = (got == len && memcmp(buf, k_registry_json, len) == 0);
            free(buf);
        }
        fclose(old);
        if (same) {
            return ESP_OK;
        }
    }
    char tmp[192];
    const int n = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (n < 0 || (size_t)n >= sizeof(tmp)) {
        return ESP_ERR_INVALID_SIZE;
    }
    FILE *f = fopen(tmp, "wb");
    if (f == NULL) {
        return ESP_FAIL;
    }
    const bool wrote = (fwrite(k_registry_json, 1, len, f) == len);
    const bool flushed = (fflush(f) == 0);
    const bool closed = (fclose(f) == 0);
    if (!wrote || !flushed || !closed) {
        (void)remove(tmp);
        return ESP_FAIL;
    }
    if (rename(tmp, path) != 0) {
        if (errno != EEXIST) {
            (void)remove(tmp);
            return ESP_FAIL;
        }
        (void)remove(path);
        if (rename(tmp, path) != 0) {
            (void)remove(tmp);
            return ESP_FAIL;
        }
    }
    ESP_LOGI(TAG, "effect registry 已更新 %s（%u B）", path,
             (unsigned)len);
    return ESP_OK;
}
