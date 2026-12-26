inline uint8_t cubicwave8(uint8_t x){
    uint32_t a=triwave8(x);
    return a*a*(765-2*a)/65025;
}
inline bool operator==(const CRGBPalette16&a,const CRGBPalette16&b){return !memcmp(&a,&b,sizeof(a));}
inline void nscale8_video(CRGB* p,int n,uint8_t v){nscale8(p,n,v);}
inline void fill_gradient_RGB(CRGB* p,int n,CRGB a,CRGB b){
    for (int i=0;i<n;i++) p[i]=blend(a,b,n==1?0:i*255/(n-1));
}
inline const CRGBPalette16 CloudColors_p(0x0000ff,0x87ceeb,0xffffff,0x000080);
inline const CRGBPalette16 LavaColors_p(0x000000,0x8b0000,0xff4500,0xffffff);
inline const CRGBPalette16 OceanColors_p(0x000080,0x008080,0x00ffff,0x0000ff);
inline uint16_t ease16InOutQuad(uint16_t x){
    uint32_t a=x>32767?65535-x:x;
    a=a*a>>15;
    return x>32767?65535-a:a;
}
