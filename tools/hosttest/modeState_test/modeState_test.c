// modeState_test — mode schedule publisher／subscriber mirror host tests。
#include <stdio.h>
#include <string.h>

#include "nc_mode_state.h"

static int g_fail;
static int g_pass;

#define CHECK(c)                                                             \
    do {                                                                     \
        if (c) {                                                             \
            g_pass++;                                                        \
        } else {                                                             \
            g_fail++;                                                        \
            printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);            \
        }                                                                    \
    } while (0)

static nc_mode_state_t snap(uint32_t token, uint16_t mode, uint32_t total,
                            uint8_t play_state, uint32_t next_token,
                            uint16_t next_mode, uint32_t next_total,
                            uint8_t flags)
{
    nc_mode_state_t s;
    memset(&s, 0, sizeof s);
    s.token = token;
    s.mode = mode;
    s.step = 0;
    s.steps_total = total;
    s.play_state = play_state;
    s.next_token = next_token;
    s.next_mode = next_mode;
    s.next_steps_total = next_total;
    s.flags = flags;
    return s;
}

static void test_publisher(void)
{
    nc_mode_state_t get;
    nc_mode_state_reset();
    CHECK(nc_mode_state_get(&get));
    CHECK(get.seq == 0u);
    CHECK(get.mode == 0u);

    nc_mode_state_t s = snap(7, 0x0203, 256, NC_MODE_PLAY_PLAYING,
                             8, 0x0204, 128, NC_MODE_STATE_NEXT_VALID);
    s.step = 40;
    s.frame_ms = 20;
    s.on_end = 1;
    nc_mode_state_publish(&s);
    CHECK(nc_mode_state_get(&get));
    CHECK(get.seq == 2u);
    CHECK(get.token == 7u);
    CHECK(get.mode == 0x0203u);
    CHECK(get.step == 40u);
    CHECK(get.steps_total == 256u);
    CHECK(get.next_mode == 0x0204u);
    CHECK(get.next_steps_total == 128u);
    CHECK(get.next_token == 8u);
    CHECK(get.play_state == NC_MODE_PLAY_PLAYING);
    CHECK(get.on_end == 1u);
    CHECK(get.frame_ms == 20u);

    nc_mode_state_publish(&s);
    CHECK(nc_mode_state_get(&get));
    CHECK(get.seq == 4u);
}

static void test_init_and_self_count(void)
{
    nc_mode_mirror_t m;
    nc_mode_state_t s = snap(1, 0x0101, 10, NC_MODE_PLAY_PLAYING,
                             2, 0x0102, 18, NC_MODE_STATE_NEXT_VALID);
    s.seq = 1;
    nc_mode_mirror_init(&m);
    CHECK((nc_mode_mirror_sync(&m, &s) & NC_MODE_MIRROR_EV_INIT) != 0);
    CHECK(m.token == 1u && m.mode == 0x0101u && m.step == 0u);
    CHECK(m.next_valid && m.next_token == 2u && m.next_mode == 0x0102u);

    uint32_t ev = 0;
    for (int i = 0; i < 10; i++) {
        ev |= nc_mode_mirror_step(&m, 1);
    }
    CHECK((ev & NC_MODE_MIRROR_EV_ADVANCE) != 0);
    CHECK(m.token == 2u);
    CHECK(m.mode == 0x0102u);
    CHECK(m.step == 0u);
    CHECK(m.steps_total == 18u);
    CHECK(m.next_valid == 0u);
    CHECK(m.end_reported == 0u);

    // local 自己跑前一格，manager 仍 token 1：唔可以被舊 snapshot 拉返轉頭。
    ev = nc_mode_mirror_sync(&m, &s);
    CHECK((ev & NC_MODE_MIRROR_EV_RESYNC) == 0);
    CHECK(m.token == 2u && m.mode == 0x0102u && m.step == 0u);

    // manager 追上 token 2：唔可以再 reset 一次；只更新 next-next。
    s.seq = 2;
    s.token = 2;
    s.mode = 0x0102;
    s.steps_total = 18;
    s.next_token = 3;
    s.next_mode = 0x0101;
    s.next_steps_total = 10;
    s.flags = NC_MODE_STATE_NEXT_VALID;
    ev = nc_mode_mirror_sync(&m, &s);
    CHECK((ev & NC_MODE_MIRROR_EV_RESYNC) == 0);
    CHECK((ev & NC_MODE_MIRROR_EV_NEXT) != 0);
    CHECK(m.token == 2u && m.step == 0u);
    CHECK(m.next_valid && m.next_token == 3u);
}

static void test_duplicate_token_and_mode_change(void)
{
    nc_mode_mirror_t m;
    nc_mode_state_t s = snap(10, 0x0101, 20, NC_MODE_PLAY_PLAYING,
                             11, 0x0102, 20, NC_MODE_STATE_NEXT_VALID);
    s.seq = 1;
    nc_mode_mirror_init(&m);
    (void)nc_mode_mirror_sync(&m, &s);
    (void)nc_mode_mirror_step(&m, 5);
    CHECK(m.step == 5u);

    // 同 token／同 mode 的 step 更新（manager 自己數）唔改 local step。
    s.seq = 2;
    s.step = 9;
    (void)nc_mode_mirror_sync(&m, &s);
    CHECK(m.step == 5u);

    // 同 token 但 manager 換了 mode：以 manager 為準（避免 token 重用時嘅歧義）。
    s.seq = 3;
    s.mode = 0x0103;
    s.step = 2;
    s.steps_total = 30;
    uint32_t ev = nc_mode_mirror_sync(&m, &s);
    CHECK((ev & NC_MODE_MIRROR_EV_RESYNC) != 0);
    CHECK(m.mode == 0x0103u && m.step == 2u && m.steps_total == 30u);
}

static void test_same_mode_new_token_is_new_instance(void)
{
    nc_mode_mirror_t m;
    nc_mode_state_t s = snap(4, 0x0101, 7, NC_MODE_PLAY_PLAYING,
                             5, 0x0101, 7, NC_MODE_STATE_NEXT_VALID);
    s.seq = 1;
    nc_mode_mirror_init(&m);
    (void)nc_mode_mirror_sync(&m, &s);
    (void)nc_mode_mirror_step(&m, 7);
    CHECK(m.token == 5u && m.mode == 0x0101u && m.step == 0u);

    // manager 真正進入 token 5（同一個 mode）：只更新 next，唔 reset local token 5。
    s.seq = 2;
    s.token = 5;
    s.mode = 0x0101;
    s.next_token = 6;
    s.next_mode = 0x0101;
    s.steps_total = 7;
    s.next_steps_total = 7;
    uint32_t ev = nc_mode_mirror_sync(&m, &s);
    CHECK((ev & NC_MODE_MIRROR_EV_RESYNC) == 0);
    CHECK(m.token == 5u && m.mode == 0x0101u && m.step == 0u);

    // 再播一輪：完成後 local 自己入 token 6，仍然係同一個 mode id。
    ev = nc_mode_mirror_step(&m, 7);
    CHECK((ev & NC_MODE_MIRROR_EV_ADVANCE) != 0);
    CHECK(m.token == 6u && m.mode == 0x0101u && m.step == 0u);
}

static void test_manager_ahead_and_next_late(void)
{
    nc_mode_mirror_t m;
    nc_mode_state_t s = snap(1, 0x0101, 10, NC_MODE_PLAY_PLAYING,
                             2, 0x0102, 5, NC_MODE_STATE_NEXT_VALID);
    s.seq = 1;
    nc_mode_mirror_init(&m);
    (void)nc_mode_mirror_sync(&m, &s);
    (void)nc_mode_mirror_step(&m, 3);
    // manager 跑前到 token 2（external switch/manager count）：
    s.seq = 2;
    s.token = 2;
    s.mode = 0x0102;
    s.step = 4;
    s.steps_total = 5;
    s.next_token = 3;
    s.next_mode = 0x0104;
    s.next_steps_total = 9;
    uint32_t ev = nc_mode_mirror_sync(&m, &s);
    CHECK((ev & NC_MODE_MIRROR_EV_RESYNC) != 0);
    CHECK(m.token == 2u && m.mode == 0x0102u && m.step == 4u);

    // next 冇到就用完：END；之後 next 資料到（同 token）自然 advance。
    s.seq = 3;
    s.flags = 0;
    (void)nc_mode_mirror_sync(&m, &s);
    ev = nc_mode_mirror_step(&m, 1);
    CHECK((ev & NC_MODE_MIRROR_EV_END) != 0);
    CHECK(m.step == 5u && m.token == 2u);
    s.seq = 4;
    s.flags = NC_MODE_STATE_NEXT_VALID;
    ev = nc_mode_mirror_sync(&m, &s);
    CHECK((ev & NC_MODE_MIRROR_EV_NEXT) != 0);
    CHECK((ev & NC_MODE_MIRROR_EV_ADVANCE) != 0);
    CHECK(m.token == 3u && m.mode == 0x0104u && m.step == 0u);
}

static void test_pause_stop_and_off(void)
{
    nc_mode_mirror_t m;
    nc_mode_state_t s = snap(1, 0x0101, 5, NC_MODE_PLAY_PAUSED,
                             0, 0, 0, 0);
    s.seq = 1;
    nc_mode_mirror_init(&m);
    (void)nc_mode_mirror_sync(&m, &s);
    CHECK(m.play_state == NC_MODE_PLAY_PAUSED);
    CHECK(nc_mode_mirror_step(&m, 1) == 0u);
    CHECK(m.step == 0u);

    s.seq = 2;
    s.play_state = NC_MODE_PLAY_PLAYING;
    uint32_t ev = nc_mode_mirror_sync(&m, &s);
    CHECK((ev & NC_MODE_MIRROR_EV_STATE) != 0);
    (void)nc_mode_mirror_step(&m, 1);
    CHECK(m.step == 1u);

    // off / fallback: mode 0 → STOP（subscriber 自己停）
    s.seq = 3;
    s.mode = 0;
    s.token = 2;
    s.step = 0;
    s.steps_total = 0;
    s.play_state = NC_MODE_PLAY_STOPPED;
    s.flags = 0;
    ev = nc_mode_mirror_sync(&m, &s);
    CHECK((ev & NC_MODE_MIRROR_EV_STOP) != 0);
    CHECK(m.mode == 0u && m.step == 0u && m.next_valid == 0u);
    CHECK(nc_mode_mirror_step(&m, 1) == 0u);

    // manager 每 tick publish zero state：唔可以每次都再發 STOP（log flood）。
    s.seq = 4;
    ev = nc_mode_mirror_sync(&m, &s);
    CHECK(ev == 0u);
}

static void test_init_mid_mode_and_unknown_total(void)
{
    nc_mode_mirror_t m;
    nc_mode_state_t s = snap(9, 0x0101, 100, NC_MODE_PLAY_PLAYING,
                             10, 0x0102, 50, NC_MODE_STATE_NEXT_VALID);
    s.seq = 1;
    s.step = 40;
    nc_mode_mirror_init(&m);
    (void)nc_mode_mirror_sync(&m, &s);
    CHECK(m.step == 40u);
    (void)nc_mode_mirror_step(&m, 60);
    CHECK(m.token == 10u && m.mode == 0x0102u && m.step == 0u);

    // total=0（未知）唔可以自行 switch、唔好 clamp。
    nc_mode_state_t u = snap(20, 0x0105, 0, NC_MODE_PLAY_PLAYING,
                             0, 0, 0, 0);
    u.seq = 1;
    nc_mode_mirror_init(&m);
    (void)nc_mode_mirror_sync(&m, &u);
    uint32_t ev = nc_mode_mirror_step(&m, 123);
    CHECK(ev == 0u);
    CHECK(m.step == 123u && m.token == 20u && m.mode == 0x0105u);
}

static void test_follow_observed_lvgl_mode(void)
{
    nc_mode_mirror_t m;
    nc_mode_state_t s = snap(1, 0x0101, 10, NC_MODE_PLAY_PLAYING,
                             2, 0x0102, 18, NC_MODE_STATE_NEXT_VALID);
    s.seq = 1;
    nc_mode_mirror_init(&m);
    m.follow_observed = 1u;          // LVGL：唔用 elapsed 自己 advance
    (void)nc_mode_mirror_sync(&m, &s);
    CHECK(nc_mode_mirror_step(&m, 5u) == 0u);
    CHECK(m.step == 0u && m.token == 1u);

    s.seq = 2;
    s.step = 4;
    CHECK(nc_mode_mirror_reconcile_step(&m, &s));
    CHECK(m.step == 4u);
    s.seq = 3;
    s.step = 10;
    (void)nc_mode_mirror_sync(&m, &s);
    CHECK(nc_mode_mirror_reconcile_step(&m, &s));
    CHECK(m.step == 10u && m.token == 1u);
    // 再 sync（同一 token／mode、total 已到）唔可以自己 advance（follow mode）。
    s.seq = 4;
    uint32_t ev = nc_mode_mirror_sync(&m, &s);
    CHECK((ev & NC_MODE_MIRROR_EV_ADVANCE) == 0u);
    CHECK(m.token == 1u);
    CHECK(nc_mode_mirror_step(&m, 1u) == 0u);
    CHECK(m.token == 1u);

    // manager 真正 apply 新 token 2 → sync RESYNC，step 跟 manager。
    s.seq = 5;
    s.token = 2;
    s.mode = 0x0102;
    s.step = 3;
    s.steps_total = 18;
    s.next_token = 3;
    s.next_mode = 0x0101;
    s.next_steps_total = 10;
    ev = nc_mode_mirror_sync(&m, &s);
    CHECK((ev & NC_MODE_MIRROR_EV_RESYNC) != 0u);
    CHECK(m.token == 2u && m.mode == 0x0102u && m.step == 3u);
    CHECK(nc_mode_mirror_reconcile_step(&m, &s));
    CHECK(m.step == 3u);
    s.mode = 0x0199;
    CHECK(!nc_mode_mirror_reconcile_step(&m, &s));   // 唔同 mode 唔准校
    s.mode = 0;
    CHECK(!nc_mode_mirror_reconcile_step(&m, &s));   // mode 0 唔准校
}

int main(void)
{
    test_publisher();
    test_init_and_self_count();
    test_duplicate_token_and_mode_change();
    test_same_mode_new_token_is_new_instance();
    test_manager_ahead_and_next_late();
    test_pause_stop_and_off();
    test_init_mid_mode_and_unknown_total();
    test_follow_observed_lvgl_mode();
    printf("modeState_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
