from pathlib import Path
import os, re

w = Path(os.environ["N"]) / "tools/effect_preview/wasm/shims"
Path("Arduino.h").write_text(
    re.sub(
        r"std::(min|max)\(a, b\)",
        r"std::\1<std::common_type_t<A,B>>(a, b)",
        (w / "Arduino.h").read_text(),
    )
)
s = (
    (w / "FastLED.h")
    .read_text()
    .replace(
        "(static_cast<uint16_t>(v) * static_cast<uint16_t>(s)) >> 8",
        "(static_cast<uint16_t>(v) * static_cast<uint16_t>(s) + 127) / 255",
    )
    .replace("LINEARBLEND = 1", "LINEARBLEND = 1, LINEARBLEND_NOWRAP = 2")
    .replace("    uint8_t s;", "    union {uint8_t s,sat;};")
    .replace("    uint8_t v;", "    union {uint8_t v,val;};")
    .replace(
        "TBlendType) {\n    return ColorFromPalette(pal, index, brightness);",
        "TBlendType type) {\n    return ColorFromPalette(pal, type==NOBLEND ? index&240 : type==LINEARBLEND_NOWRAP ? index*240/255 : index, brightness);",
    )
)
Path("FastLED.h").write_text(
    s.rsplit("#endif", 1)[0]
    + "inline uint8_t triwave8(uint8_t x){return (x>127?255-x:x)*2;}\n"
    + Path("extra.h").read_text()
    + "\n#endif\n"
)
