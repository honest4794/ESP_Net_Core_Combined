from pathlib import Path

p = Path("local/include/storymode/storyMode_struct.h")
p.write_text(
    p.read_text()
    .replace("uint8_t Size = arraySize", "uint8_t Size = 1")
    .replace("kVentEffectContextCount = 200;", "kVentEffectContextCount = 1;")
    .replace("kVentEffectContextCount = 17;", "kVentEffectContextCount = 1;")
)
# Rain 已取得 WLED 邏輯幀，內層 Fireworks 直接使用同一列，避免再次借用。
p = Path("local/src/patterns/patterns_wled/1D_strip.cpp")
s = p.read_text()
a = s.index("bool mode_wled_fireworks(")
b = s.index("    if (params == nullptr", a)
decl = s[a:b].split("    WledOutputFrame")[0]
inner = decl.replace("bool mode_wled_fireworks(", "static bool drawFireworks(")
s = (
    s[:a]
    + inner.rstrip()[:-1]
    + ";\n"
    + s[a:b]
    + """
    return drawFireworks(leds, NUM_LEDS, params, palette, brightness, speed, directionMode);
}
"""
    + inner
    + s[b:]
)
p.write_text(
    s.replace(
        "mode_wled_fireworks(leds, NUM_LEDS, &fw", "drawFireworks(leds, NUM_LEDS, &fw"
    )
)
