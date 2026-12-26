#define FIELD_COUNT 8
#include "show_frame.h"
#include <string.h>
static const Field fields[]={
    {"brightness",0,255,60},{"pattern",1,238,1},{"intensity",0,255,128},
    {"palette",0,2,0},{"red",0,255,255},{"gb",0,65535,32768},
    {"direction",0,3,0},{"width",1,189,1}
};
extern int render(unsigned short,unsigned short,const uint16_t*,u32,volatile byte*);
extern void __wasm_call_ctors(void);
extern byte __data_end, __heap_base;
// 低位留給 ABI 與向下生長的 stack。新模式重設靜態狀態及 heap 游標，避免沿用上一幕。
#define BASE 12288u
#define SNAP 80000u
static u32 last, previous, len, top;
void *sbrk(intptr_t n) {
    if (!top) top=(u32)&__heap_base;
    if(n<0 || (u32)n>SNAP-top) return (void*)-1;
    top+=n;
    return (void*)(top-n);
}
int nc_tick(u32 seq,u32 us) {
    u32 f=*(volatile u32*)DATA(3);
    const uint16_t *p=(const uint16_t*)(DATA(1)+2);
    u32 n=p[0]/3,id=p[7];
    // 238 是三個等長時窗，使用標準 step、spacing、offset 傳入各自原始 ID。
    if (id==238 && f) id=p[3+((f-1)/500)%3];
    if(p[1]>255 || !f || !n || n>MAX_RGB || p[0]%3 || !id || id>237 || (id>=40 && id<=59) || (id>=190 && id<=196)) return 1;
    for(int i=0;i<FIELD_COUNT;++i)
        if(p[6+i]<fields[i].min||p[6+i]>fields[i].max) return 1;
    if(n%p[13] || (((id>=179 && id<=189) || id==233 || id==234) && (p[13]<2 || n/p[13]<2)))return 1;
    if(!last || f!=last+1 || previous!=id || len!=n){
        u32 bytes=(u32)&__data_end-BASE;
        // memory.size 同時阻止 WAMR 將記憶體縮到 __heap_base。
        if(__builtin_wasm_memory_size(0)!=2 || bytes>131072-SNAP || (u32)&__heap_base>=SNAP)return 4;
        if(!last)memcpy((void*)SNAP,(void*)BASE,bytes);
        else memcpy((void*)BASE,(void*)SNAP,bytes);
        __wasm_call_ctors();
    }
    last=f;previous=id;len=n;
    return render(id,n,p,f,DATA(0));
}
