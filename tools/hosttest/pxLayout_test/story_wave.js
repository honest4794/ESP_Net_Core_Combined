// 同一份匯出檔逐幀核對 WebMaster 同 C layout，包含未用嘅第 4 個 channel。
const fs = require("fs");
const src = fs.readFileSync("web_tools/webmaster/static/js/95-wave.js", "utf8");
const wave = Function("document", src + "\nreturn WaveSim;")({addEventListener() {}});
const effects = JSON.parse(fs.readFileSync(0, "utf8")).effects;
const n = effects[0].pixel_n;
const streams = effects.map(e => wave.rawCompile(e.program));
const sums = [];
for (let t = 0; t <= streams[0].total; t++) {
  let hash = 2166136261;
  for (let i = 0; i < n; i++) {
    for (const stream of streams) {
      const value = wave.rawValue(stream, t, i, n);
      hash = Math.imul(hash ^ value, 16777619);
    }
    hash = Math.imul(hash ^ 0xffff, 16777619); // apply12 保留未映射通道嘅測試哨值
  }
  sums.push(hash >>> 0);
}
console.log(sums.join("\n"));
