// 夜鶯 highlight_v1/v2，RGB1。全域抽選先計入其他 RGB、PCA，再截出本板。
// 模組只用 ABI v2 線性記憶體，唔依賴 Arduino 時鐘或本機 random()。
#define FIELD_COUNT 3
#include "../show_frame.h"

static const Field fields[] = {
    {"role_id",1,6,1}, {"profile",1,2,2}, {"brightness",0,255,60}
};

static u32 mix(u32 x)
{
    x ^= x << 13;
    x ^= x >> 17;
    return x ^ (x << 5);
}

static void pixel(volatile byte *out, u32 i, byte level, u32 gain)
{
    byte value = (level * gain + 127) / 255;
    out[3*i] = value;
    out[3*i+1] = value;
    out[3*i+2] = value;
}

static u32 swipe(u32 ms, u32 pos)
{
    // 三次掃光用同一虛擬座標。每次直接重建拖尾，跳轉唔會帶入舊幀。
    for (u32 age = 0; age <= 12 && age * 20 <= ms; ++age) {
        u32 t = ms - age * 20;
        if (t >= 2600) continue;
        u32 duration = 1130;
        if (t >= 1980) { t -= 1980; duration = 620; }
        else if (t >= 1130) { t -= 1130; duration = 850; }
        u32 head = t * 184 / duration;
        u32 prev = t < 20 ? 0 : (t - 20) * 184 / duration;
        if (pos > head || (pos < prev && head - pos >= 2)) continue;
        u32 value = pos >= prev ? 4080 : 16 * 138;
        for (u32 j = age; j; --j)
            value = value * (ms - (j-1)*20 >= 2600 ? 216 : 56) >> 8;
        return value >> 4;
    }
    return 0;
}

int nc_tick(u32 seq, u32 time_us)
{
    (void)seq;
    (void)time_us;
    static const uint16_t offsets[] = {0,189,299,419,602,794};
    static const byte counts[] = {189,70,44,33,120,82};
    static const byte starts[] = {0,44,0,44,44,102};
    volatile byte *out = DATA(0);
    const volatile uint16_t *slots = (volatile uint16_t *)(DATA(1)+2);
    u32 gain = slots[8];
    u32 role = slots[6], profile = slots[7], frame = *(volatile u32 *)DATA(3);
    if (!frame || role < 1 || role > 6 || profile < 1 || profile > 2) return 1;
    u32 n = counts[role-1], first = offsets[role-1];
    if (slots[0] != n * 3) return 2;
    u32 ms = (frame-1) * 20;
    u32 begin = profile == 1 ? 4660 : 2000;
    u32 change = profile == 1 ? 19000 : 14000;
    u32 finish = profile == 1 ? 31900 : 27300;
    if (ms < begin || ms >= (profile == 1 ? 36000u : 32000u)) {
        for (u32 i = 0; i < n; ++i)
            pixel(out, i, ms >= 2000 && ms < begin && role != 1
                  ? swipe(ms - 2000, starts[role-1]+i) : 0, gain);
        return 0;
    }
    if (ms >= finish) {
        u32 t = ms - finish;
        u32 threshold = t < 300 ? 1 : t < 500 ? 2 : t < 600 ? 3 : 4;
        byte level = t < 300 ? 80 : t < 500 ? 120 : t < 600 ? 150 : 200;
        for (u32 i = 0; i < n; ++i)
            pixel(out, i, (mix(0x9e3779b9u ^ role * 65537 ^ i) & 3) < threshold ? level : 0, gain);
        return 0;
    }
    u32 second = ms >= change;
    u32 elapsed = ms - (second ? change : begin);
    u32 duration = second ? finish - change : change - begin;
    u32 ramp = elapsed < 12000 ? elapsed : 12000;
    u32 speed = second ? 12000 : 7000 + 5000 * ramp / 12000;
    // layer 50 的 step 喺 layer 40/41 之後先加，第二段重新初始化。
    byte level = second ? 40 + (elapsed ? (elapsed-1)/2000 : 0)
                        : profile == 1 ? 10 + (elapsed ? 1 + (elapsed-1)/2000 : 0)
                                       : 40 + (elapsed > 0);
    u32 interval = 60000 / speed, slot = elapsed / interval;
    u32 end = duration - interval;
    u32 progress = slot * interval < end ? slot * interval : end;
    u32 left = second ? 20 + 30 * progress / end : 1 + 19 * progress / end;
    u32 total = 946 + (second ? (profile == 1 ? 174 : 175) : 0);
    u32 state = profile ^ (slot * 0x9e3779b9u);
    if (!state) state = 0xa341316cu;
    for (u32 i = 0; i < first + n; ++i) {
        state = mix(state);
        u32 chosen = state % (total-i) < left;
        left -= chosen;
        if (i >= first) pixel(out, i-first, chosen ? level : 0, gain);
    }
    return 0;
}
