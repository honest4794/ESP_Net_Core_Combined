// 獨立 8×8 RGB。相位以視覺幀推算，切換、跳轉或重播無須讀取上一幅畫。
#define FIELD_COUNT 4
#define MAX_RGB 64u
#include "../show_frame.h"
#include "../dev_palette.h"

static const Field fields[] = {
    {"variant",0,6,0},{"brightness",0,255,60},{"size",2,8,4},{"zigzag",0,1,0}
};

static byte drop(u32 x, u32 y, u32 tick)
{
    // 共用可重播的下雨序列。最多回看 20 次衰減，之後尾光已經為零。
    if (tick<=y) return 0;
    for (u32 age=0; age<=20 && age<tick-y; ++age) {
        u32 r=(tick-y-age)*0x9e3779b9u;
        r=(r^(r>>16))*0x85ebca6bu;
        if ((r>>28)!=x) continue;
        if (!age) return 255;
        u32 tail=128;
        for (u32 a=0; a<age; ++a) tail=tail*192>>8;
        return tail;
    }
    return 0;
}

static int gradient(u32 v, u32 x, u32 y, u32 tick, u32 speed, u32 size, u32 reverse, u32 *level)
{
    u32 phase=tick*speed&255;
    if (v==2) {
        int dx=(int)x-3, dy=(int)y-3;
        u32 d=(u32)__builtin_sqrtf((float)(dx*dx+dy*dy));
        u32 age=(tick+6-d)%6;
        if (age>=tick) return -1;
        *level=200;
        for (u32 j=0;j<age;++j) *level=*level*223/255;
        return d*51+(tick-age)*speed;
    }
    if (v==3) {
        if (!((x+1)%size) || !(x%size) || !((y+1)%size) || !(y%size)) return -1;
        return phase+(x/size*2+(y/size)%2)*3+(y/size)*5;
    }
    if (v==4) {
        u32 c=(phase+((x+y)%8)*16)&255;
        return reverse ? 255-c : c;
    }
    if (v==5) {
        u32 a=((x+y+phase)*size)&255;
        u32 b=a&127;
        float f=(b>64 ? 128-b : b)*0.02454369260617f;
        float z=f*f;
        float w=f*(1-z/6*(1-z/20*(1-z/42*(1-z/72*(1-z/110)))));
        if (b==64) w=1;
        if (a>=128) w=-w;
        return w<-.7f ? -1 : (int)(w*127+128);
    }
    u32 line=phase%8, distance=y>line ? y-line : line-y;
    u32 base=((tick-1)*2)&255;
    return distance>=size ? -1 : (int)(base+distance*(255-base)/(size-1));
}

int nc_tick(u32 seq, u32 us)
{
    (void)seq;
    (void)us;
    const volatile uint16_t *p=(volatile uint16_t *)(DATA(1)+2);
    u32 frame=*(volatile u32 *)DATA(3);
    u32 v=p[6],gain=p[7],size=p[8],zigzag=p[9];
    if (!frame || p[0]!=192 || p[1]>255 || p[2]>1 || !p[3] || v>6 || gain>255 ||
        size<2 || size>8 || zigzag>1) return 1;
    u32 tick=(frame-1)/p[3]+1;
    volatile byte *out=DATA(0);
    for (u32 y=0;y<8;++y) for (u32 x=0;x<8;++x) {
        u32 pos=(y*8+(zigzag && (y&1) ? 7-x : x))*3;
        u32 level=255;
        int index=v>=2 ? gradient(v,x,y,tick,p[1],size,p[2],&level) : -1;
        for (u32 c=0;c<3;++c) {
            u32 value=index<0 ? 0 : colour(index,c)*level/255;
            if (v==1 && c==1) value=drop(x,y,tick);
            out[pos+c]=(value*gain+127)/255;
        }
    }
    return 0;
}
