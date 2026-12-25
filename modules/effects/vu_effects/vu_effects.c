// patterns_vu.cpp 的 20 個 VU。level 0..4095 為輸入強度，4096 只供試播。
#define FIELD_COUNT 5
#include "../show_frame.h"
#include "../dev_palette.h"

static const Field fields[] = {
    {"pattern",0,19,0},{"level",0,4096,0},{"brightness",0,255,60},
    {"threshold",0,4095,0},{"sensitivity",5,10000,100}
};

static u32 last, previous, length, peak, dropped, origin, ripple, bg;
static byte trail[MAX_RGB*3];  // 只有累積混色及推流需要保留上一幀
static u32 random_state;

static u32 random16(void)
{
    random_state=(random_state*2053+13849)&65535;
    return random_state;
}

static byte wheel(byte hue, u32 c)
{
    u32 x=255-hue, a=(x%85)*3;
    if (x<85) return c==0 ? 255-a : c==2 ? a : 0;
    if (x<170) return c==1 ? a : c==2 ? 255-a : 0;
    return c==0 ? (x-170)*3 : c==1 ? 255-(x-170)*3 : 0;
}

static void add(u32 i, byte hue, u32 value, u32 white)
{
    for (u32 c=0;c<3;++c) {
        u32 pos=3*i+c;
        u32 v=trail[pos]+(white ? 255 : spectrum(hue,c)*value/255);
        trail[pos]=v<255 ? v : 255;
    }
}

static void moving(u32 kind, u32 n, u32 t, u32 hue, u32 lit)
{
    for (u32 i=0;i<3*n;++i) trail[i]=trail[i]*223/255;
    if (kind==14) {
        u32 center=n/2;
        for (u32 c=0;c<3;++c) trail[center*3+c]=spectrum(hue,c);
        for (u32 i=n*3;i>(center+1)*3;--i) trail[i-1]=trail[i-4];
        for (u32 i=0;i<center*3;++i) trail[i]=trail[i+3];
    } else {
        for (u32 i=0;i<4;++i) {
            u32 phase=(t*(i+5))%3000;
            u32 a=phase%1500;
            float x=(a>750 ? 1500-a : a)*0.00209439510239f, z=x*x;
            float s=x*(1-z/6*(1-z/20*(1-z/42*(1-z/72*(1-z/110)))));
            if (s>1) s=1;
            u32 pos=(u32)((1+(phase<1500 ? s : -s))*(n-1)*0.5f);
            add(pos,i*64+t,192,0);
        }
    }
    if (kind!=12 && (random16()>>8)<(kind==13 ? 30 : 5+lit*45/n))
        add(random16()*n>>16,0,255,1);
}

int nc_tick(u32 seq, u32 us)
{
    (void)seq;
    (void)us;
    const volatile uint16_t *p=(volatile uint16_t *)(DATA(1)+2);
    u32 frame=*(volatile u32 *)DATA(3);
    u32 n=p[0]/3,speed=p[1],kind=p[6],input=p[7],gain=p[8],threshold=p[9],sensitivity=p[10];
    if (!frame || p[0]%3 || !n || n>MAX_RGB || speed>255 || kind>19 || input>4096 ||
        gain>255 || threshold>4095 || sensitivity<5 || sensitivity>10000) return 1;
    u32 t=frame-1, now=t*20;
    // 跳轉後唔知道之前嘅音量，重新起算峰值，避免帶入上一幕。
    if (frame==1 || frame!=last+1 || previous!=kind || length!=n) {
        peak=bg=0;
        ripple=16;
        dropped=now;
        random_state=1337;
        if (kind>=12 && kind<=14) for (u32 i=0;i<3*n;++i) trail[i]=0;
    }
    last=frame;
    previous=kind;
    length=n;
    if (input==4096) {
        u32 a=t%100;
        input=(a<=50 ? a : 100-a)*4095/50;
    }
    if (kind==10 && input<205) input=205;
    if (threshold>3890) threshold=3890;
    u32 level=input<=threshold ? 0 : (uint64_t)(input-threshold)*sensitivity*4095/((4095-threshold)*100);
    if (level>4095) level=4095;
    u32 center=kind==2 || kind==4 || kind==6 || kind==15 || kind==18;
    u32 width=center ? n/2 : n;
    u32 lit=(width*level+2047)/4095;
    u32 period=kind==8 ? 70 : 180-speed*135/255;
    if (lit>peak) {peak=lit; dropped=now;}
    if (!dropped) dropped=now;
    while (peak>lit && now-dropped>=period) {--peak; dropped+=period;}
    u32 step=speed<64 ? 1 : speed>>6;
    u32 hue=t*step, background=bg;
    if ((kind==9 || kind==10) && lit && ripple==16) {
        origin=random16()*n>>16;
        ripple=0;
        bg+=8;
    }
    if (kind>=12 && kind<=14) moving(kind,n,t,hue,lit);
    volatile byte *out=DATA(0);
    for (u32 i=0;i<n;++i) {
        u32 j=i;
        if (kind==17) j=n-1-i;
        else if (kind==18) j=i<n/2 ? i : n-1-i;
        else if (center) j=i<width ? width-1-i : i-width;
        u32 denom=width>1 ? width-1 : 1;
        for (u32 c=0;c<3;++c) {
            u32 v=0;
            if (kind==9 || kind==10) {
                v=spectrum(background,c)*(lit*255/n)/255;
                if (!ripple && i==origin) v=c==0 ? 255 : 0;
                else if (ripple && ripple<16 && !c) {
                    if (i==(origin+ripple)%n) v+=255/ripple;
                    if (i==(origin+n-ripple%n)%n) v+=255/ripple;
                    if (v>255) v=255;
                }
            } else if (kind==11) {
                u32 pos=(hue&255)*n/255;
                u32 d=i>pos ? i-pos : pos-i;
                if (d>n-d) d=n-d;
                if (d<=(lit<2 ? 1 : lit/2)) v=wheel(t/11,c);
            } else if (kind>=12 && kind<=14) v=trail[i*3+c];
            else if (kind==19) v=colour((hue&255)*255/254,c)*level/4095;
            else if (j<width) {
                if (j+1==peak) v=(kind==5 ? c==1 : kind==6 ? c==2 : kind==7 ? c==0 : 1)*255;
                else if (j<lit) {
                    switch (kind) {
                    case 0: v=spectrum(j*255/denom,c); break;
                    case 1: case 2: case 8: v=wheel(30+j*120/denom,c); break;
                    case 3: case 4: v=wheel(30+hue+step+j*120/denom,c); break;
                    case 5: v=c==2 ? 255 : 0; break;
                    case 6: v=c==0 ? 255 : 0; break;
                    case 7: break;
                    case 15: v=spectrum(96-j*96/denom,c); break;
                    case 16: case 17: case 18: v=colour(hue+j*255/denom,c); break;
                    }
                }
            }
            out[3*i+c]=(v*gain+127)/255;
        }
    }
    if (ripple<16 && ++ripple==16 && kind==9) ripple=17;
    return 0;
}
