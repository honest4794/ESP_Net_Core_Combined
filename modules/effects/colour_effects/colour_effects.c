// 夜鶯 dev 的 16 色表。色相用來源預覽的六段光譜，整數運算，無 gamma。
#define FIELD_COUNT 2
#include "../show_frame.h"
static const Field fields[] = {{"variant",1,5,1}, {"brightness",0,255,60}};
#include "../dev_palette.h"

static byte spectrum(byte hue, u32 c)
{
    // 每色通道依次保持、下降、熄滅、上升。
    u32 x = (hue*6 + (3-c)*512) % 1536;
    if (x < 256 || x >= 1280) return 255;
    if (x < 512) return (512-x)*255 >> 8;
    if (x < 1024) return 0;
    return (x-1024)*255 >> 8;
}

int nc_tick(u32 seq, u32 time_us)
{
    (void)seq;
    (void)time_us;
    const volatile uint16_t *p = (volatile uint16_t *)(DATA(1)+2);
    u32 frame = *(volatile u32 *)DATA(3);
    u32 n=p[0]/3, speed=p[1], reverse=p[2], step=p[3], spacing=p[4], start=p[5];
    u32 variant=p[6], gain=p[7];
    if (!frame || !n || n>MAX_RGB || p[0]%3 || variant<1 || variant>5 ||
        reverse>1 || speed>255 || step>255 || spacing>255 || start>255 || gain>255) return 1;
    --frame;
    volatile byte *out = DATA(0);
    for (u32 i=0; i<n; ++i) {
        u32 denom = n>1 ? n-1 : 1;
        byte index = start;
        switch (variant) {
        case 1: index += frame*speed + i*spacing/denom; break;
        case 2: index += frame*(step ? step : speed<32 ? 1 : speed>>5) + i*255/denom; break;
        case 3: index += frame*(1+(speed>>5)); break;
        case 4: index += frame*step; break;
        case 5: index += frame*4 + i*step; break;
        }
        u32 pos = (reverse ? n-1-i : i)*3;
        for (u32 c=0; c<3; ++c) {
            byte value = variant<4 ? colour(index,c) : spectrum(index,c);
            out[pos+c] = (value*gain+127)/255;
        }
    }
    return 0;
}
