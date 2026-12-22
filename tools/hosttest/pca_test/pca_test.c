#include <stdio.h>
#include <string.h>

#include "nc_pca9685.h"

static int ok_n, fail_n;

static void ok(const char *name, int cond)
{
    if (cond) {
        ok_n++;
    } else {
        fail_n++;
        printf("  FAIL %s\n", name);
    }
}

int main(void)
{
    uint8_t b[4];
    nc_pca9685_put_duty(b, 0);
    ok("duty 0 = full OFF", b[0] == 0 && b[1] == 0 && b[2] == 0 && b[3] == 0x10);
    nc_pca9685_put_duty(b, 4095);
    ok("duty 4095 = full ON", b[0] == 0 && b[1] == 0x10 && b[2] == 0 && b[3] == 0);
    nc_pca9685_put_duty(b, 2048);
    ok("duty 2048 = ON0 OFF 0x0800", b[0] == 0 && b[1] == 0 && b[2] == 0 && b[3] == 8);
    nc_pca9685_put_duty(b, 0x1234);
    ok("duty >4095 clamp → full ON", b[1] == 0x10 && b[2] == 0 && b[3] == 0);
    ok("prescale 1000Hz = 5", nc_pca9685_prescale(1000) == 5);
    ok("prescale 50Hz = 121", nc_pca9685_prescale(50) == 121);
    ok("prescale clamp high Hz = 1", nc_pca9685_prescale(65535) == 1);

    uint16_t d[16];
    for (int i = 0; i < 16; i++) {
        d[i] = (uint16_t)(i * 273);
    }
    uint8_t out[64];
    for (int i = 0; i < 16; i++) {
        nc_pca9685_put_duty(&out[i * 4], d[i]);
    }
    ok("16ch 64 bytes: ch15 full ON", out[60] == 0 && out[61] == 0x10 &&
       out[62] == 0 && out[63] == 0);
    ok("16ch 64 bytes: ch14 0xEEE", out[56] == 0 && out[57] == 0 &&
       out[58] == 0xEE && out[59] == 0x0E);
    uint8_t blk[1 + 16 * 4];
    size_t blen = nc_pca9685_build_block(blk, sizeof(blk), d, 16);
    ok("build_block: len=65、reg=0x06、ch15 同 put_duty 一致",
       blen == 65 && blk[0] == 0x06 && blk[61] == 0 && blk[62] == 0x10 &&
       blk[63] == 0 && blk[64] == 0);
    ok("build_block: cap 太細 → 0", nc_pca9685_build_block(blk, 4, d, 16) == 0);
    printf("pca_test: %d/%d pass\n", ok_n, ok_n + fail_n);
    return fail_n ? 1 : 0;
}
