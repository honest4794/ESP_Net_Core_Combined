// enc_test — 旋轉編碼器解碼純函式（唔需要 IDF／GPIO／PCNT 硬件）。
//
// 驗兩層：
//   1. 軟件 fallback 的 4-state 正交表（nc_enc_decode_step）＋ invert／steps（乘法版）。
//   2. 硬件 PCNT 路的「count → 邏輯步」除數（nc_enc_steps_div）：餘數唔丟、
//      正反抵銷唔漂移。PCNT phases=4 時一格 = 4 個 count，steps=4 → 每格一步。
#include <stdio.h>

#include "nc_enc_drv.h"

static int checks, fails;
static void ok(const char *name, int cond)
{
    checks++;
    if (cond) {
        printf("  PASS %s\n", name);
    } else {
        printf("  FAIL %s\n", name);
        fails++;
    }
}

int main(void)
{
    printf("enc_test — 正交解碼表 ＋ invert/steps\n");
    // 正轉（sequence 0→1→3→2→0）每步 -1 → 合共 -4
    int fwd = 0;
    const int fs[5] = { 0, 1, 3, 2, 0 };
    for (int i = 0; i < 4; i++) {
        fwd += nc_enc_decode_step(fs[i], fs[i + 1]);
    }
    ok("正轉 4 步 = -4", fwd == -4);
    // 反轉（0→2→3→1→0）每步 +1 → 合共 +4
    int rev = 0;
    const int rs[5] = { 0, 2, 3, 1, 0 };
    for (int i = 0; i < 4; i++) {
        rev += nc_enc_decode_step(rs[i], rs[i + 1]);
    }
    ok("反轉 4 步 = +4", rev == 4);
    ok("同一 state = 0", nc_enc_decode_step(2, 2) == 0);
    ok("跳 step（00→11）= 0（唔會亂加）", nc_enc_decode_step(0, 3) == 0);
    ok("跳 step（01→10）= 0", nc_enc_decode_step(1, 2) == 0);
    ok("decode 對稱：正→反抵銷",
       nc_enc_decode_step(0, 1) + nc_enc_decode_step(1, 0) == 0);

    ok("apply 原值", nc_enc_apply(-4, false, 1) == -4);
    ok("apply invert", nc_enc_apply(-4, true, 1) == 4);
    ok("apply steps=2", nc_enc_apply(-4, false, 2) == -8);
    ok("apply steps=0 當 1", nc_enc_apply(-4, false, 0) == -4);
    ok("apply invert+steps", nc_enc_apply(2, true, 3) == -6);

    printf("—— PCNT count → 邏輯步（除數＋餘數）\n");
    {
        int acc = 0;
        ok("steps=4：3 個 count 未夠一步", nc_enc_steps_div(3, &acc, 4) == 0 && acc == 3);
        ok("steps=4：補 1 個 count 出一步", nc_enc_steps_div(1, &acc, 4) == 1 && acc == 0);
        ok("steps=4：-4 個 count = -1 步", nc_enc_steps_div(-4, &acc, 4) == -1 && acc == 0);
        ok("steps=4：+4 個 count = +1 步", nc_enc_steps_div(4, &acc, 4) == 1 && acc == 0);
        ok("steps=1：count 直通", nc_enc_steps_div(3, &acc, 1) == 3 && acc == 0);
        ok("steps=0 當 1（同 apply 一致）", nc_enc_steps_div(-2, &acc, 0) == -2);
        ok("正反抵銷：+3 再 -3 回到 0 步、冇餘數",
           (acc = 0, nc_enc_steps_div(3, &acc, 4) == 0 &&
                     nc_enc_steps_div(-3, &acc, 4) == 0 && acc == 0));
        // 機械抖動：同一個 detent 內來回，累計唔可以漂出一步。
        acc = 0;
        int steps_out = 0;
        for (int i = 0; i < 100; i++) {
            steps_out += nc_enc_steps_div((i % 2) ? 3 : -3, &acc, 4);
        }
        ok("抖動 100 次唔漂移", steps_out == 0 && acc == 0);
        // 不變量：sum(out)*steps + acc == sum(counts)
        acc = 0;
        int sum_in = 0, sum_out = 0;
        const int seq[] = { 1, 3, -2, 4, 0, -5, 7, -1, 2, -6 };
        for (unsigned i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
            sum_in += seq[i];
            sum_out += nc_enc_steps_div(seq[i], &acc, 4);
        }
        ok("不變量：output×4＋餘數 == 輸入總和",
           sum_out * 4 + acc == sum_in);
        // 方向反轉：快速轉完剩 3 count 餘數，反轉第一個 detent 要即刻 -1，
        // 唔可以食咗成格先去到 -1（2026-12-20 用家：「要轉大格才突然轉向」）。
        int dir = 1; acc = 3;
        ok("反轉：+3 餘數後 -4 即 -1（唔食格）",
           nc_enc_steps_div_dir(-4, &acc, 4, &dir) == -1 && acc == 0 && dir == -1);
        ok("反轉後同方向繼續：再 -3 → 0（餘數 -3）",
           nc_enc_steps_div_dir(-3, &acc, 4, &dir) == 0 && acc == -3);
        ok("反轉後補 -1 → -1", nc_enc_steps_div_dir(-1, &acc, 4, &dir) == -1 && acc == 0);
        dir = -1; acc = -3;
        ok("反向同理：-3 餘數後 +4 即 +1",
           nc_enc_steps_div_dir(4, &acc, 4, &dir) == 1 && acc == 0 && dir == 1);
    }

    printf("—— %d/%d\n", checks - fails, checks);
    return fails == 0 ? 0 : 1;
}
