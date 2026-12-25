#pragma once
static const byte palette[16][3] = {
    {200,200,200},{160,196,211},{120,193,222},{80,190,233},
    {40,187,244},{0,184,255},{0,184,255},{0,145,255},
    {0,107,255},{0,68,255},{0,30,255},{0,30,255},
    {53,22,255},{107,15,255},{160,7,255},{214,0,255}
};

static byte colour(byte index, u32 c)
{
    int a = palette[index >> 4][c], b = palette[((index >> 4)+1)&15][c];
    return a + (b-a)*(index & 15)/16;
}

static byte spectrum(byte hue, u32 c)
{
    // 每色通道依次保持、下降、熄滅、上升。
    u32 x = (hue*6 + (3-c)*512) % 1536;
    if (x < 256 || x >= 1280) return 255;
    if (x < 512) return (512-x)*255 >> 8;
    if (x < 1024) return 0;
    return (x-1024)*255 >> 8;
}
