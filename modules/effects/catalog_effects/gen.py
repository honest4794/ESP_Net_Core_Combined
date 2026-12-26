from pathlib import Path
import os, re

src = Path(os.environ["N"]) / "firmware/slave/src/slave_live_colorpicker.cpp"
s = src.read_text()
import json

catalog = json.loads(
    (Path(os.environ["ROOT"]) / "example/nightingale/library/catalog.json").read_text()
)
ids = {r["source"]: r["id"] for r in catalog if "id" in r}
assert sorted(ids.values()) == list(range(1, 238))


def part(a, b):
    return "\n".join(s.splitlines()[a - 1 : b]) + "\n"


def cutblocks(t):
    while m := re.search(r"if \(privateView[^)]*\)\s*\{", t):
        i = m.end()
        depth = 1
        while depth:
            depth += (t[i] == "{") - (t[i] == "}")
            i += 1
        t = t[: m.start()] + re.sub(r"^\s*else\s*", "", t[i:])
    t = re.sub(r"if \(privateView\)\s*\w+\([^;]*;\s*else\s*", "", t)
    t = re.sub(r"auto\* motion = .*?;", "", t)
    return re.sub(r"(?:privateView|motion)\s*\?[^?:]+:\s*", "", t)


body = part(2877, 3292) + cutblocks(part(3302, 5084))
body = re.sub(r"(s_wled\w+)(?:\[idx\]|\.at\(idx, selectedSlot\))", r"\1", body)
body = re.sub(r"liveWledParams<WLED_(Extra|Matrix)Params>\([^;]+;", r"&s_\1;", body)
body = body.replace('patternParamU16(idx, "matrixWidth", n)', "width").replace(
    'patternParamU16(idx, "matrixHeight", 1)', "n/width"
)
decls = "".join(
    line + "\n"
    for line in s.splitlines()
    if (m := re.match(r"static [\w* ]+ (s_\w+)\[kStripCount\] = \{\};", line))
    and m[1] in body
)
defaults = {}
for names, fn in re.findall(
    r"((?:case PAT_WLED_\w+:\s*)+)constructLiveWledSlot\(slot, id, ([^;]+)\);", s
):
    for name in re.findall(r"PAT_\w+", names):
        defaults[name] = fn
for typ, name, var in re.findall(
    r"LiveWledParamsView<(\w+), (PAT_WLED_\w+)> (s_wled\w+) =", s
):
    decls += f"static {typ} {var}={defaults[name]};\n"
# 原版舊 Turbine 分支只寫黑，改用同一來源的四組旋轉核心。
body = body.replace(
    "case PAT_RGB_TURBINE:\n            fill_solid(leds, n, CRGB::Black);",
    """case PAT_RGB_TURBINE: {
            auto& wheel=getTurbine(0);
            wheel.hue=simulator_now_ms*(1+liveSpeed)/1024;
            wheel.ledPerGroup=4;
            applyTurbinePattern(leds,n,&wheel);
            break;
        }""",
)
out = (
    part(60, 74)
    .replace("../../shared/include/", "")
    .replace('#include "ledController.h"', "")
    + """
#include "patterns/patterns_wled/2D_Matrix.h"
#include "patterns/patterns_rgb/rhythmic.h"
#include <new>
#include <cmath>
unsigned long simulator_now_ms;
static constexpr int kStripCount=1;
static bool selected[189];
static uint8_t heat[189];
static bool* ensureSelectedLedBuffer(int){return selected;}
static uint8_t* ensureHeatBuffer(int){return heat;}
static WLED_ExtraParams s_Extra;
static WLED_MatrixParams s_Matrix;
"""
)
out += "enum PatternId {" + ",".join(f"{k}={v}" for k, v in ids.items()) + "};\n"
out += decls + part(925, 1021) + part(1666, 1699)
out += "static constexpr int kWledDirectionScratchCount=189; static CRGB s_wledDirectionScratch[189];\n"
out += part(1443, 1665)
out += '\n#include "params.h"\n'
out += (
    """
static CRGB pixels[189], logical[189];
static uint16_t seed=1337;
extern "C" int render(uint16_t pattern,uint16_t n,const uint16_t *p, uint32_t frame,volatile uint8_t *out) {
    const int idx=0;
    auto leds=pixels;
    simulator_now_ms=(frame-1)*20;
    const uint8_t liveSpeed=p[1],liveIntensity=p[8],livePalette=p[9],liveBrightness=255;
    const int liveSpeed16=liveSpeed*257,liveSpeedValue=liveSpeed;
    const uint32_t liveColorU32=(uint32_t(p[10])<<16)|p[11];
    const CRGB liveColor(liveColorU32);
    const auto liveDirectionMode=WLED_DirectionMode(p[12]);
    const bool liveDirection=liveDirectionMode!=WLED_DIR_BACKWARD;
    const uint16_t width=p[13];
    const uint8_t bMin=0;
    const uint32_t cycleMs=3000,totalMs=60000;
    auto pal=livePalette==1 ? HeatColors_p : livePalette==2 ? ForestColors_p : RainbowColors_p;
    WledRenderContext ctx(simulator_now_ms,logical,n,&seed);
    if(frame==1 || p[7]==238 && (frame-1)%500==0) {
        if(pattern==PAT_RGB_RANDOM_LIGHT_UP)
            for(unsigned i=0;i<n;i++) selected[i]=(random8()<=liveIntensity);
        if(pattern==PAT_RGB_FADE_OUT)fill_solid(leds,n,liveColor);
        if(pattern==PAT_RGB_SPECIFIC_COLOR)
            for(int i=0;i<kSpecificColorMaxIndex;i++){
                s_specificColorLedColorIndex[i]=1+i%(kSpecificColorPatternCount-1);
                resetSpecificColorIndexState(i);
            }
"""
    + part(1344, 1358)
    .replace("kStrips[idx].maxLeds", "n")
    .replace("releasePaletteWaveStoring(s_paletteWaveStoring[idx]);", "")
    + """
    }
    switch(pattern) {
"""
    + body
    + """
    default:return 2;
    }
    if(isRgbLivePattern(pattern) && !rgbPatternUsesUniversalOutputParams(pattern))
        applyRgbDirectionMode(leds,n,liveDirectionMode);
    else if(!isRgbLivePattern(pattern) && !wledPatternUsesInternalDirectionMode(pattern))
        applyWledCenterDirectionMode(leds,n,liveDirectionMode);
    if(ctx.allocationFailed()) return 3;
    for(int i=0;i<n*3;++i)out[i]=(reinterpret_cast<uint8_t*>(pixels)[i]*p[6]+127)/255;
    return 0;
}
"""
)
Path("guest.cpp").write_text(
    out.replace("patternParam", "Params::patternParam").replace(
        "n, 300)}", "n, uint16_t(300))}"
    )
)
