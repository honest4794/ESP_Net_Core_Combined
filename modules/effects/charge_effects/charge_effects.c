// 夜鶯 cross.storing_energy，五板八路共用 72 次撞擊，按實際燈數鎖定。
#define FIELD_COUNT 2
#include "../show_frame.h"
static const Field fields[] = {{"role_id",2,6,2}, {"brightness",0,255,60}};

static u32 wave(double phase, u32 level)
{
    phase -= (u32)phase;
    // storing_energy_gp 嘅綠色控制點。只算半個正弦，避免 WASM 引入 libm。
    u32 index = phase * 255;
    if (index <= 32 || index >= 216) return 0;
    u32 green = index <= 128 ? (index-32)*80/96 : (216-index)*80/88;
    double x = (phase < 0.5 ? phase : 1.0-phase) * 3.141592653589793;
    double z = x*x;
    double s = x*(1-z/6*(1-z/20*(1-z/42*(1-z/72*(1-z/110*(1-z/156))))));
    u32 amount = (u32)(255*s);
    return green * (amount * level / 255) / 255;
}

static void strip(volatile byte *out, u32 count, u32 start, u32 length,
                  double phase, u32 level, u32 gain)
{
    u32 hits = (u32)(phase+0.000001);
    u32 locked = hits/3*5, partial = hits%3;
    u32 fill = (136*level >> 8)+1;
    for (u32 i=0; i<count; ++i) {
        u32 green;
        if (i < locked) green = fill;
        else if (partial && i < locked+5) green = (fill*(partial*85) >> 8)+1;
        else {
            u32 pos = start + i*(length-1)/(count-1);
            green = wave((pos+phase*20)/20, level);
        }
        out[3*i] = out[3*i+2] = 0;
        out[3*i+1] = (green*gain+127)/255;
    }
}

int nc_tick(u32 seq, u32 time_us)
{
    (void)seq;
    (void)time_us;
    static const byte lengths[] = {70,100,33,120,82};
    static const byte counts[] = {70,59,66,120,82};
    const volatile uint16_t *p = (volatile uint16_t *)(DATA(1)+2);
    u32 role=p[6], gain=p[7], frame=*(volatile u32 *)DATA(3);
    if (!frame || role<2 || role>6 || p[0]!=3*counts[role-2] || gain>255) return 1;
    u32 elapsed = frame>1000 ? 20000 : (frame-1)*20;
    u32 level = 20 + 235*(elapsed*255/20000)/255;
    double progress = elapsed/20000.0;
    double phase = (2*progress + 9*progress*progress)/11*72;
    volatile byte *out = DATA(0);
    if (role==3) {
        strip(out,44,0,100,phase,level,gain);
        strip(out+44*3,4,0,100,phase,level,gain);
        strip(out+48*3,11,0,100,phase,level,gain);
    } else {
        u32 n=lengths[role-2];
        strip(out,n,100,n,phase,level,gain);
        if (role==4) strip(out+n*3,n,100,n,phase,level,gain);
    }
    return 0;
}
