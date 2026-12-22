// 測試用 sdkconfig.h shim：spi 後端在 host 上關掉；I80 adapter 有 driver 樁，
// 可以行 acquire → encode → submit → reclaim 嘅 ring release 回歸。
#pragma once
#define CONFIG_NETCORE_PIXEL_I80 1
#define CONFIG_NETCORE_PIXEL_SPI 0
