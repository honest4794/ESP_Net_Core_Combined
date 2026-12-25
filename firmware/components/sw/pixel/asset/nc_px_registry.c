// nc_px_registry.c — 效果／數值產生器 capability registry。
//
// 用家要求：一個「註冊表」而唔係實際運行內容；列出有幾多 effect／value generator，
// 每個自己講清楚要輸入乜參數。呢份 JSON 只描述 implemented types（唔包 loaded assets）。
// 改 effect descriptor 或 generator 時要同步呢度（catalog_test 會 assert 數目／名字）。
#include "nc_px_registry.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "nc_px_asset.h"
#include "nc_cache.h"          // NCRED：32 B header（magic/version/len/CRC）＋payload buffer

static const char *TAG = "px_reg";

// 注意：effects = 內建 C effect implementation（nc_px_engine_desc_t：wave／solid／ramp），
// 唔係 JSON 資產（breathe…）或 .nce 插件。Value generators = program[].type。
// 所有 param 都有 default；required=true 代表「正常運作要明寫」（parser 可能有 fallback）。
static const char k_registry_json[] =
    "{\n"
    "  \"version\": 1,\n"
    "  \"type\": \"effect_capability_registry\",\n"
    "  \"_comment\": \"Boot-scan manual/cache: implemented types + current scanned assets with input parameter schemas. Rebuilt when scan completes; not live values.\",\n"
    "  \"counts\": {\"effects\": 3, \"value_generators\": 14},\n"
    "  \"effects\": [\n"
    "    {\n"
    "      \"name\": \"wave\",\n"
    "      \"source\": \"builtin_c\",\n"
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
    "      \"name\": \"cross_comet\", \"result\": \"u12\",\n"
    "      \"description\": \"Accelerating comets on a shared virtual path.\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_start\", \"type\": \"u16\", \"min\": 0, \"max\": 65534, \"required\": true},\n"
    "        {\"key\": \"path_length\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_total\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"direction\", \"type\": \"u16\", \"min\": 0, \"max\": 3, \"required\": true},\n"
    "        {\"key\": \"fade_ms\", \"type\": \"u16\", \"min\": 0, \"max\": 65534, \"required\": true},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"ramp_ms\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"cycle_ms\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"final_ms\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"initial_count\", \"type\": \"u16\", \"min\": 1, \"max\": 16, \"required\": true},\n"
    "        {\"key\": \"final_count\", \"type\": \"u16\", \"min\": 1, \"max\": 16, \"required\": true},\n"
    "        {\"key\": \"core\", \"type\": \"u16\", \"min\": 1, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"tail\", \"type\": \"u16\", \"min\": 0, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"half_sine\", \"type\": \"u16\", \"min\": 0, \"max\": 1, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"cross_pulse\", \"result\": \"u12\",\n"
    "      \"description\": \"Rebounding core pulse on a shared path.\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_start\", \"type\": \"u16\", \"min\": 0, \"max\": 65534, \"required\": true},\n"
    "        {\"key\": \"path_length\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_total\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"direction\", \"type\": \"u16\", \"min\": 0, \"max\": 3, \"required\": true},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"cycle_ms\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"core\", \"type\": \"u16\", \"min\": 1, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"tail\", \"type\": \"u16\", \"min\": 0, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"beat_ms\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"unit\", \"type\": \"u16\", \"min\": 1, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"back\", \"type\": \"u16\", \"min\": 0, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"depth\", \"type\": \"u16\", \"min\": 0, \"max\": 255, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"cross_meteor\", \"result\": \"u12\",\n"
    "      \"description\": \"Synchronized ice-blue meteor.\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_start\", \"type\": \"u16\", \"min\": 0, \"max\": 65534, \"required\": true},\n"
    "        {\"key\": \"path_length\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_total\", \"type\": \"u16\", \"min\": 2, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"direction\", \"type\": \"u16\", \"min\": 0, \"max\": 1, \"required\": true},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 0, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"core\", \"type\": \"u16\", \"min\": 1, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"seek_ms\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"meteor_speed\", \"type\": \"u16\", \"min\": 112, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"intensity\", \"type\": \"u16\", \"min\": 0, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"channel\", \"type\": \"u16\", \"min\": 0, \"max\": 2, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"cross_swipe\", \"result\": \"u12\",\n"
    "      \"description\": \"Timed comet passes on a shared path.\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_start\", \"type\": \"u16\", \"min\": 0, \"max\": 65534, \"required\": true},\n"
    "        {\"key\": \"path_length\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_total\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"direction\", \"type\": \"u16\", \"min\": 0, \"max\": 1, \"required\": true},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 0, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"core\", \"type\": \"u16\", \"min\": 1, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"trial1\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"trial2\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"trial3\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"decay\", \"type\": \"u16\", \"min\": 40, \"max\": 255, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"cross_veins\", \"result\": \"u12\",\n"
    "      \"description\": \"Flowing energy with optional pulse underlay.\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_start\", \"type\": \"u16\", \"min\": 0, \"max\": 65534, \"required\": true},\n"
    "        {\"key\": \"path_length\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_total\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"direction\", \"type\": \"u16\", \"min\": 0, \"max\": 3, \"required\": true},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"cycle_ms\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"core\", \"type\": \"u16\", \"min\": 1, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"tail\", \"type\": \"u16\", \"min\": 1, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"unit\", \"type\": \"u16\", \"min\": 1, \"max\": 255, \"required\": true},\n"
    "        {\"key\": \"initial_count\", \"type\": \"u16\", \"min\": 1, \"max\": 16, \"required\": true},\n"
    "        {\"key\": \"beat_ms\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"swipe\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"depth\", \"type\": \"u16\", \"min\": 0, \"max\": 255, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"cross_fade\", \"result\": \"u12\",\n"
    "      \"description\": \"Timed fade from l_lim to l_max, optionally with a moving edge.\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"delay_ms\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"fade_ms\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"edge\", \"type\": \"u16\", \"min\": 0, \"max\": 2, \"required\": true},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"cross_breath\", \"result\": \"u12\",\n"
    "      \"description\": \"Cross-board swipe, sine breath and comet per channel.\",\n"
    "      \"params\": [\n"
    "        {\"key\": \"direction\", \"type\": \"u16\", \"min\": 0, \"max\": 3, \"required\": false},\n"
    "        {\"key\": \"path_start\", \"type\": \"u16\", \"min\": 0, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_length\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"path_total\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"cycle_frames\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true},\n"
    "        {\"key\": \"swipe\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"comet\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"l_lim\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"l_max\", \"type\": \"u16\", \"min\": 0, \"max\": 4095, \"required\": true},\n"
    "        {\"key\": \"end_Time\", \"type\": \"u16\", \"min\": 1, \"max\": 65535, \"required\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"name\": \"tri_now\", \"result\": \"u12\",\n"
    "      \"description\": \"Triangle wave generator (linear rise/fall; same phase as math_now).\",\n"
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

static esp_err_t nc_px_registry_write_payload(const char *path, const char *json, size_t len);

esp_err_t nc_px_registry_write(const char *path)
{
    return nc_px_registry_write_payload(path, k_registry_json, strlen(k_registry_json));
}

static esp_err_t nc_px_registry_write_payload(const char *path, const char *json, size_t len)
{
    if (path == NULL || path[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    // 用 cache subsystem 的 NCRED buffer 格式：32 B header（magic/version/codec/
    // payload_len/payload_crc/hdr_crc）＋ JSON UTF-8 payload。唔再係 raw .json 檔。
    uint8_t *old = NULL;
    size_t old_len = 0;
    if (nc_cache_load(path, NULL, false, &old, &old_len, NULL) == ESP_OK) {
        const bool same = (old_len == len && memcmp(old, json, len) == 0);
        free(old);
        if (same) {
            return ESP_OK;
        }
    }
    const esp_err_t e = nc_cache_save(path, NULL, json, len);
    if (e == ESP_OK) {
        ESP_LOGI(TAG, "effect registry NCRED 已更新 %s（header %u B + payload %u B）",
                 path, (unsigned)NC_CACHE_HDR_BYTES, (unsigned)len);
    } else {
        ESP_LOGW(TAG, "effect registry NCRED 寫入失敗 %s（%s）", path,
                 esp_err_to_name(e));
    }
    return e;
}

char *nc_px_registry_json_with_assets(const char *assets_json, uint32_t assets_n)
{
    if (assets_json == NULL) {
        return NULL;
    }
    static const char k_counts[] =
        "\"counts\": {\"effects\": 3, \"value_generators\": 14}";
    const char *counts_at = strstr(k_registry_json, k_counts);
    if (counts_at == NULL) {
        return NULL;
    }
    const size_t base_len = strlen(k_registry_json);
    size_t close = base_len;
    while (close > 0 &&
           (k_registry_json[close - 1] == '\n' || k_registry_json[close - 1] == '\r' ||
            k_registry_json[close - 1] == ' ' || k_registry_json[close - 1] == '\t')) {
        close--;
    }
    if (close == 0 || k_registry_json[close - 1] != '}') {
        return NULL;
    }
    close--;
    size_t insert_at = close;
    while (insert_at > 0 &&
           (k_registry_json[insert_at - 1] == '\n' || k_registry_json[insert_at - 1] == '\r' ||
            k_registry_json[insert_at - 1] == ' ' || k_registry_json[insert_at - 1] == '\t')) {
        insert_at--;
    }
    char counts[128];
    const int counts_len = snprintf(
        counts, sizeof(counts),
        "\"counts\": {\"effects\": 3, \"value_generators\": 14, \"assets\": %u}",
        (unsigned)assets_n);
    if (counts_len <= 0 || (size_t)counts_len >= sizeof(counts)) {
        return NULL;
    }
    const size_t prefix = (size_t)(counts_at - k_registry_json);
    const size_t old_counts_len = strlen(k_counts);
    static const char k_assets_head[] = ",\n  \"assets\": ";
    const size_t assets_len = strlen(assets_json);
    const size_t out_len = base_len - old_counts_len + (size_t)counts_len +
                           sizeof(k_assets_head) - 1 + assets_len;
    char *out = (char *)malloc(out_len + 1);
    if (out == NULL) {
        return NULL;
    }
    size_t off = 0;
    memcpy(out + off, k_registry_json, prefix);
    off += prefix;
    memcpy(out + off, counts, (size_t)counts_len);
    off += (size_t)counts_len;
    memcpy(out + off, k_registry_json + prefix + old_counts_len,
           insert_at - (prefix + old_counts_len));
    off += insert_at - (prefix + old_counts_len);
    memcpy(out + off, k_assets_head, sizeof(k_assets_head) - 1);
    off += sizeof(k_assets_head) - 1;
    memcpy(out + off, assets_json, assets_len);
    off += assets_len;
    memcpy(out + off, k_registry_json + insert_at, base_len - insert_at);
    off += base_len - insert_at;
    out[off] = '\0';
    return out;
}

esp_err_t nc_px_registry_write_scan(const char *path, nc_px_cat_lookup_t get)
{
    if (path == NULL || path[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    char *assets = nc_px_catalog_build(get);
    if (assets == NULL) {
        return ESP_ERR_NO_MEM;
    }
    char *json = nc_px_registry_json_with_assets(assets, (uint32_t)nc_px_asset_count());
    free(assets);
    if (json == NULL) {
        return ESP_ERR_NO_MEM;
    }
    const esp_err_t e = nc_px_registry_write_payload(path, json, strlen(json));
    free(json);
    return e;
}
