struct Params {
#define GET(type,method,fn) type method(const char*,type x)const{return x;} static type fn(int,const char*,type x){return x;}
GET(uint8_t,u8,patternParamU8)
GET(uint16_t,u16,patternParamU16)
GET(int,integer,patternParamInt)
GET(uint32_t,duration,patternParamUL)
GET(uint32_t,colorU32,patternParamColorU32)
GET(float,floating,patternParamFloat)
GET(CRGB,color,patternParamColor)
GET(bool,boolean,patternParamBool)
} parameters;
