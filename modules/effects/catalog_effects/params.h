// 固定資料區由離線匯出器寫入，保留原本模式的八個欄位。
struct Setting { uint32_t key, bits; };
static const volatile struct {
    char tag[16];
    uint32_t id, count;
    Setting entries[32];
    uint32_t end;
} profile={"NC_COLOR_CFG_V1",0,0,{},0x21444e45};
static uint32_t used;
static uint32_t lookup(uint32_t key,uint32_t fallback){
    for(unsigned i=0;i<profile.count;i++)
        if(profile.entries[i].key==key){
            used|=1u<<i;
            return profile.entries[i].bits;
        }
    return fallback;
}
struct Params {
#define GET(type,method,fn) type method(uint32_t k,type x)const{return fn(0,k,x);} static type fn(int,uint32_t k,type x){return lookup(k,x);}
GET(uint8_t,u8,patternParamU8)
GET(uint16_t,u16,patternParamU16)
GET(int,integer,patternParamInt)
GET(uint32_t,duration,patternParamUL)
GET(uint32_t,colorU32,patternParamColorU32)
GET(bool,boolean,patternParamBool)
#undef GET
static float patternParamFloat(int,uint32_t k,float x){
    uint32_t bits;
    __builtin_memcpy(&bits,&x,4);
    bits=lookup(k,bits);
    __builtin_memcpy(&x,&bits,4);
    return x;
}
float floating(uint32_t k,float x)const{return patternParamFloat(0,k,x);}
static CRGB patternParamColor(int,uint32_t k,CRGB x){
    return CRGB(lookup(k,(uint32_t(x.r)<<16)|(x.g<<8)|x.b));
}
CRGB color(uint32_t k,CRGB x)const{return patternParamColor(0,k,x);}
} parameters;
