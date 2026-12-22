/* host test 用的 sdkconfig.h 樁。
 *
 * bus_i80.c 直接 include "sdkconfig.h"（IDF 建置時由 CMake 生成）；host test 冇 IDF。
 * 2026-12-22 起 I80 只剩自家直驅（I80_DIRECT／esp_lcd 路已刪），
 * 呢個樁只需要令 include "sdkconfig.h" 過得。
 */
#ifndef HOSTTEST_SDKCONFIG_STUB_H
#define HOSTTEST_SDKCONFIG_STUB_H
#endif
