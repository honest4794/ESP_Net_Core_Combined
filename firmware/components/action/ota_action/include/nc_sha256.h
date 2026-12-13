// nc_sha256.h — 軟件 SHA-256（streaming）；唔用 PSA／mbedtls／DMA／heap。
// 用途：OTA image 驗證（device 端 memory 緊張時 PSA 硬件 SHA 會失敗）。
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t h[8];
    uint64_t len;      // 已餵入的 byte 數
    uint8_t  buf[64];
    size_t   n;        // buf 內未滿一個 block 的 byte 數
} nc_sha256_t;

void nc_sha256_init(nc_sha256_t *s);
void nc_sha256_update(nc_sha256_t *s, const void *data, size_t len);
void nc_sha256_final(nc_sha256_t *s, uint8_t out[32]);
void nc_sha256(const void *data, size_t len, uint8_t out[32]);

#ifdef __cplusplus
}
#endif
