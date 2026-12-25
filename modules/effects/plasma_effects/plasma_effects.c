// 夜鶯 lightning 獨立片段。固定共享 seed 0 嘅變奏順序，唔使用本機時鐘。
#define FIELD_COUNT 2
#include "../show_frame.h"
#include "rhythm.h"
static const Field fields[] = {{"role_id",1,6,1},{"brightness",0,255,60}};
typedef struct { byte role, path; uint16_t start, length, total; } Branch;
static const Branch branches[] = {
    {1,1,0,134,191},{1,2,0,134,191},{1,3,0,134,414},{1,4,0,134,414},{1,0,0,134,458},
    {3,1,36,55,191},{4,1,91,100,191},{6,2,91,100,191},{5,3,354,60,414}
};

static u32 hash(u32 x)
{
    x += 0x9e3779b9u;
    x = (x ^ (x>>16))*0x21f0aaadu;
    x = (x ^ (x>>15))*0x735a2d97u;
    return x ^ (x>>15);
}

static u32 limit(u32 v, u32 low, u32 high)
{
    return v<low ? low : v>high ? high : v;
}

int nc_tick(u32 seq, u32 time_us)
{
    (void)seq;
    (void)time_us;
    static const uint16_t periods[][4] = {
        {2500,7500,4000,6000},{5200,5200,5200,5200},{6000,6000,6000,6000},
        {7000,7000,7000,7000},{6500,6500,6500,6500},{3000,3000,3000,3000}
    };
    static const byte count[] = {6,6,6,10,8,4}, sizes[] = {189,0,44,33,120,82};
    const volatile uint16_t *p = (volatile uint16_t *)(DATA(1)+2);
    u32 role=p[6], gain=p[7], frame=*(volatile u32 *)DATA(3);
    if (!frame || frame>3765 || role<1 || role>6 || role==2 || p[0]!=sizes[role-1]*3 || gain>255) return 1;
    u32 n=sizes[role-1], t=(frame-1)*20;
    u32 body=t>=1500, block=body ? (t-1500)/14760 : 0;
    u32 v=body ? order[block] : 5;
    u32 scale=t<1200 || body ? 255 : 48+207*(1500-t)/300;
    u32 speed=body ? 100 : 130;
    u32 elapsed=body ? (t-1500)%14760 : t, cycle=0;
    while (cycle<3 && elapsed>=periods[v][cycle]) {
        elapsed-=periods[v][cycle];
        ++cycle;
    }
    // 只保留每粒燈最強的貢獻，虛擬座標重疊時沿用原版 max 混合。
    volatile byte *out=DATA(0);
    for (u32 i=0; i<n; ++i) out[3*i+1]=0;
    for (u32 j=0; j<count[v]; ++j) {
        const Strike *s=&rhythm[v][j];
        u32 at=periods[v][cycle]*s->at/100;
        if (elapsed<at || elapsed-at>570u+s->hold+s->fade) continue;
        u32 age=elapsed-at, seed=hash(cycle*count[v]+j);
        u32 speed_seed=((seed+53*s->speed)*2053+13849)&65535;
        u32 rate=speed/6+((speed-speed/6)*speed_seed>>16);
        u32 great=s->peak>=240, low=great ? 75 : 45;
        u32 intensity=limit(s->peak*(low+(seed>>16)%(101-low))/100,80,255);
        u32 mask=(t<1200 || (body && !block)) && !cycle && !j ? 31 : s->mask[cycle];
        for (u32 k=0;k<sizeof(branches)/sizeof(Branch);++k) {
            const Branch *b=&branches[k];
            if (b->role!=role || !(mask & (1u<<b->path))) continue;
            u32 base=limit(b->total*100/speed,60,95);
            u32 travel=limit(b->total*100/rate,base,base*6);
            u32 fade=travel+s->hold;
            if (age>fade+s->fade) continue;
            for (u32 i=0;i<b->length;++i) {
                u32 arrival=(b->start+i)*travel/(b->total-1);
                if (age<arrival) break;
                u32 value=intensity;
                if (!great) {
                    u32 tail=limit(travel/5,16,s->fade);
                    if (age-arrival>tail) continue;
                    value=value*(tail-(age-arrival))/tail;
                } else if (age>fade) value=value*(fade+s->fade-age)/s->fade;
                u32 dest=i*(n-1)/(b->length-1);
                if (value>out[3*dest+1]) out[3*dest+1]=value;
            }
        }
    }
    for (u32 i=0;i<n;++i) {
        u32 raw=out[3*i+1], bright=230*scale/255*raw/255;
        out[3*i]=0;
        for (u32 c=1;c<=2;++c) {
            u32 base=body ? (c==1 ? 6 : 2) : 0;
            u32 electric=(((c==1 ? 255 : 80)*scale >> 8)+1)*bright/255;
            u32 value=limit((base*(255-raw)+electric*raw)/255,base,255);
            out[3*i+c]=(value*gain+127)/255;
        }
    }
    return 0;
}
