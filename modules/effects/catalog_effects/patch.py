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

# 節奏曲線只取決於速度上下限。每個 NCE 實例保留一份前綴和，跳幀仍依絕對時間取樣。
p = Path("local/src/patterns/patterns_rgb/rhythmic.cpp")
s = p.read_text()
a = s.index("    uint32_t cycleTempoSum = 0;")
b = s.index("    const uint64_t completeCycleArea", a)
c = s.index("    uint32_t partialTempoSum = 0;", b)
d = s.index("    uint64_t weightedTempo", c)
p.write_text(
    s[:a]
    + """
    static uint16_t prefix[256]; // 255 × 255 = 65025
    static uint32_t cached = 65536;
    const uint32_t key = (uint32_t(speedMin) << 8) | speedMax;
    if (cached != key) {
        for (uint16_t i = 0; i < 255; ++i)
            prefix[i+1] = prefix[i] + boundedLegacyTempoEnvelope(
                static_cast<uint8_t>(i), speedMin, speedMax);
        cached = key;
    }
    const uint32_t cycleTempoSum = prefix[255];
"""
    + s[b:c]
    + "    const uint32_t partialTempoSum = prefix[completePhases];\n"
    + s[d:]
)
