/* host test 用的 sdkconfig.h 樁。
 *
 * bus_i80.c 直接 include "sdkconfig.h"（IDF 建置時由 CMake 生成）；host test 冇 IDF，
 * 以前這支測試就係因為「sdkconfig.h: No such file or directory」而紅
 * （2026-12-07 Windows/WSL 實測：38 支之中只有 i80_backend_test 掛）。
 * 2026-12-22：CONFIG_NETCORE_PIXEL_I80_DIRECT 已刪（esp_lcd 路移除、只剩直驅版），
 * bus_i80.c 唔再 #if 呢個 macro；樁留空只為 include "sdkconfig.h" 過得。
 */
#ifndef HOSTTEST_SDKCONFIG_STUB_H
#define HOSTTEST_SDKCONFIG_STUB_H
#endif
