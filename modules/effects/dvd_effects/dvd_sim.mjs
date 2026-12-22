// dvd_sim.mjs — host-side NCE ABI v2 simulation for dvd_effects.
//
//   node modules/effects/dvd_effects/dvd_sim.mjs
//
// Uses only Node's built-in WebAssembly (Node >= 18; tested on 24).  It mimics the
// host's nc_declare → nc_bind → nc_init → (write params) → nc_tick sequence and
// compares every tick with an independent reference model of the documented rules:
//   · exactly ONE lit pixel per frame, everything else black (no background)
//   · pixel = round(x16/16), round(y16/16) · palette[colour]
//   · vx = ±16 (1 px/step); vy = ±{4,8,12} (0.25–0.75 px/step)
//   · wall contact → colour +1 (mod 8), both axes at a corner count once
//   · non-corner contact → 50% chance to nudge |vy| by ±jitter (clamp 4..12)
//   · width/height (W*H ≤ 256), ball_speed, jitter, brightness read every tick;
//     W/H change resets ball; brightness scales RGB by brightness/255 (0 = black)
//   · default 8×8 roams the whole grid (not a fixed diagonal); 16×16 supported
"use strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, "../../..");
const WASM = process.argv[2] || path.join(ROOT, "modules/build/dvd_effects.wasm");

const PALETTE = [
  [255, 48, 48], [255, 140, 24], [255, 232, 48], [64, 255, 96],
  [48, 228, 255], [64, 112, 255], [168, 84, 255], [255, 72, 200],
];
const OUT_BYTES = 256 * 3;   // 768
const TICK = 20000;          // 20 ms tick cadence (50 fps)

let pass = 0, fail = 0;
function ok(cond, msg) {
  if (cond) { pass++; } else { fail++; console.error("FAIL:", msg); }
}
function eq(a, b, msg) { ok(a === b, `${msg}: got ${a}, want ${b}`); }

const wasmBytes = fs.readFileSync(WASM);
const u16 = (mem, o) => mem[o] | (mem[o + 1] << 8);
const u32 = (mem, o) => (mem[o] | (mem[o + 1] << 8) | (mem[o + 2] << 16) | (mem[o + 3] << 24)) >>> 0;
const w16 = (mem, o, v) => { mem[o] = v & 0xff; mem[o + 1] = (v >> 8) & 0xff; };
const w32 = (mem, o, v) => { mem[o] = v & 0xff; mem[o + 1] = (v >>> 8) & 0xff; mem[o + 2] = (v >>> 16) & 0xff; mem[o + 3] = (v >>> 24) & 0xff; };

async function newGuest() {
  const { instance } = await WebAssembly.instantiate(wasmBytes, {});
  const ex = instance.exports;
  const mem = new Uint8Array(ex.memory.buffer);
  const nreg = ex.nc_declare();
  eq(nreg, 3, "nc_declare region count");
  const regions = [];
  for (let i = 0; i < nreg; i++) {
    const o = 32 + i * 16;
    regions.push({ dir: mem[o], align: mem[o + 1], name: u16(mem, o + 2), bytes: u32(mem, o + 4) });
  }
  eq(regions[0].dir, 1, "region0 dir OUT");
  eq(regions[0].bytes, 768, "OUT region = 256 px * 3 B");
  eq(regions[1].dir, 0, "region1 dir IN");
  eq(regions[1].name, 0xffff, "region1 name = params");
  eq(regions[1].bytes, 24, "params region = 2 + 2*11");
  eq(regions[2].dir, 1, "region2 dir OUT");
  eq(regions[2].name, 0xfffe, "region2 name = extras schema");
  eq(regions[2].bytes, 91, "schema region = 4 + 5*9 + 42");

  let cursor = 160;
  for (let i = 0; i < nreg; i++) {
    cursor = (cursor + 15) & ~15;
    w32(mem, 32 + i * 16 + 8, cursor);
    regions[i].offset = cursor;
    cursor += regions[i].bytes;
  }
  const OUT = regions[0].offset, PAR = regions[1].offset, SCH = regions[2].offset;
  eq(ex.nc_bind(), 0, "nc_bind");
  eq(ex.nc_init(), 0, "nc_init");

  // extras schema written by nc_init
  eq(u16(mem, SCH), 5, "extras count");
  eq(u16(mem, SCH + 2), 1, "schema version");
  const want = [
    { name: "width", nameOff: 49, min: 2, max: 64, def: 8 },
    { name: "height", nameOff: 55, min: 2, max: 64, def: 8 },
    { name: "ball_speed", nameOff: 62, min: 1, max: 8, def: 3 },
    { name: "jitter", nameOff: 73, min: 0, max: 8, def: 4 },
    { name: "brightness", nameOff: 80, min: 0, max: 255, def: 85 },
  ];
  for (let i = 0; i < 5; i++) {
    const e = SCH + 4 + i * 9;
    eq(u16(mem, e), want[i].nameOff, `extras[${i}] name_off`);
    eq(u16(mem, e + 2), want[i].min, `extras[${i}] min`);
    eq(u16(mem, e + 4), want[i].max, `extras[${i}] max`);
    eq(u16(mem, e + 6), want[i].def, `extras[${i}] def`);
    eq(mem[e + 8], 0, `extras[${i}] type u16`);
    let name = "";
    for (let k = SCH + want[i].nameOff; k < SCH + regions[2].bytes && mem[k] !== 0; k++) name += String.fromCharCode(mem[k]);
    eq(name, want[i].name, `extras[${i}] name`);
  }
  eq(SCH + 80 + 11, SCH + regions[2].bytes, "schema ends at brightness NUL");

  function setParams({ pixelN = 192, width = 8, height = 8, speed = 3, jitter = 4, brightness = 85 } = {}) {
    mem.fill(0, PAR, PAR + regions[1].bytes);
    mem[PAR + 0] = 11;         // count
    mem[PAR + 1] = 0;          // version
    const slots = [pixelN, 1, 0, 1, 0, 0, width, height, speed, jitter, brightness];
    for (let i = 0; i < slots.length; i++) w16(mem, PAR + 2 + i * 2, slots[i]);
  }
  return { ex, mem, OUT, PAR, SCH, regions, setParams };
}

// ── independent reference model ──────────────────────────────────────────────
function makeModel(W, H, speed, jitter, brightness = 85) {
  return {
    W, H, speed, jitter, brightness,
    x16: (W >> 1) * 16, y16: (H >> 1) * 16,
    vx: 16, vy: 8, color: 0, last: 0,
    interval: Math.floor(120000 / speed),
    rng: 0x12345678, steps: 0, bounces: 0, corners: 0,
  };
}
function resetBall(m) {
  m.x16 = (m.W >> 1) * 16; m.y16 = (m.H >> 1) * 16;
  m.vx = 16; m.vy = 8; m.color = 0; m.rng = 0x12345678;
  m.steps = 0; m.bounces = 0;
}
function applyModelParams(m, { width, height, speed, jitter, brightness }) {
  let w = width, h = height;
  if (w < 2) w = 2; if (w > 64) w = 64;
  if (h < 2) h = 2; if (h > 64) h = 64;
  if (w * h > 256) h = Math.floor(256 / w);
  const oldw = m.W, oldh = m.H;
  m.W = w; m.H = h;
  if (oldw !== w || oldh !== h) resetBall(m);
  m.speed = Math.max(1, Math.min(8, speed));
  m.interval = Math.floor(120000 / m.speed);
  m.jitter = Math.max(0, Math.min(8, jitter));
  if (brightness !== undefined) m.brightness = Math.max(0, Math.min(255, brightness));
}
function modelStep(m) {
  let nx = m.x16 + m.vx, ny = m.y16 + m.vy;
  let hx = false, hy = false;
  const maxx = (m.W - 1) * 16, maxy = (m.H - 1) * 16;
  if (nx < 0) { nx = -nx; hx = true; } else if (nx > maxx) { nx = 2 * maxx - nx; hx = true; }
  if (ny < 0) { ny = -ny; hy = true; } else if (ny > maxy) { ny = 2 * maxy - ny; hy = true; }
  if (hx) m.vx = -m.vx;
  if (hy) m.vy = -m.vy;
  if (hx || hy) {
    m.color = (m.color + 1) & 7;
    m.bounces++;
    if (hx && hy) {
      m.corners++;
    } else {
      m.rng = (Math.imul(m.rng, 1664525) + 1013904223) >>> 0;
      if (m.rng & 0x10000) {
        let a = Math.abs(m.vy);
        a = (m.rng & 0x20000) ? a + m.jitter : a - m.jitter;
        if (a < 4) a = 4;
        if (a > 12) a = 12;
        m.vy = m.vy < 0 ? -a : a;
      }
    }
  }
  m.x16 = nx; m.y16 = ny; m.steps++;
}
function modelCell(m) {
  return { x: (m.x16 + 8) >> 4, y: (m.y16 + 8) >> 4 };
}
function modelTick(m, t) {
  t = t >>> 0;
  if (((t - m.last) >>> 0) >= m.interval) { m.last = t; modelStep(m); }
}

// ── per-tick frame check ─────────────────────────────────────────────────────
function checkFrame(g, m, seq, t) {
  const { mem, OUT } = g;
  let lit = 0, lx = -1, ly = -1, rgb = null;
  for (let p = 0; p < 256; p++) {
    const o = OUT + p * 3;
    if (mem[o] | mem[o + 1] | mem[o + 2]) {
      lit++;
      lx = p % m.W; ly = Math.floor(p / m.W);
      rgb = [mem[o], mem[o + 1], mem[o + 2]];
    }
  }
  ok(lit === 1, `seq=${seq} t=${t}: exactly one lit px (got ${lit})`);
  const c = modelCell(m);
  ok(lx === c.x && ly === c.y, `seq=${seq} t=${t}: pixel (${lx},${ly}) != model (${c.x},${c.y})`);
  const full = PALETTE[m.color];
  const want = full.map((c) => Math.floor((c * m.brightness) / 255));
  ok(!!rgb && rgb[0] === want[0] && rgb[1] === want[1] && rgb[2] === want[2],
    `seq=${seq} t=${t}: rgb ${rgb} != palette[${m.color}]×${m.brightness}/255=${want}`);
  ok(c.x >= 0 && c.x < m.W && c.y >= 0 && c.y < m.H, `model cell in bounds (${c.x},${c.y})`);
}

// ── scenario 1: default 8×8, 64 s at 50 fps ─────────────────────────────────
async function scenarioDefault() {
  const g = await newGuest();
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 4 });
  const m = makeModel(8, 8, 3, 4);
  const seen = new Set();
  let seq = 0;
  for (let t = 0; t <= 64000000; t += TICK) {
    modelTick(m, t);
    eq(g.ex.nc_tick(seq, t), 0, "nc_tick 8x8");
    checkFrame(g, m, seq, t);
    seen.add(modelCell(m).x + "," + modelCell(m).y);
    seq++;
  }
  ok(seen.size === 64, `8x8 visits all 64 cells in 64 s (got ${seen.size})`);
  ok(m.bounces > 200, `8x8 many boundary contacts (${m.bounces})`);
  ok(m.corners > 0 && m.corners < 40, `8x8 corner contacts rare (${m.corners})`);
  console.log(`  [8x8  ] steps=${m.steps} bounces=${m.bounces} corners=${m.corners} cells=${seen.size}/64`);
  return { g, m, seq };
}

// ── scenario 2: 16×16 (width/height params), 64 s ───────────────────────────
async function scenario16() {
  const g = await newGuest();
  g.setParams({ pixelN: 768, width: 16, height: 16, speed: 3, jitter: 4 });
  const m = makeModel(16, 16, 3, 4);
  const seen = new Set();
  let seq = 0;
  for (let t = 0; t <= 64000000; t += TICK) {
    modelTick(m, t);
    eq(g.ex.nc_tick(seq, t), 0, "nc_tick 16x16");
    checkFrame(g, m, seq, t);
    seen.add(modelCell(m).x + "," + modelCell(m).y);
    seq++;
  }
  ok(seen.size >= 220, `16x16 roams widely (got ${seen.size}/256 cells)`);
  ok(m.bounces > 80, `16x16 boundary contacts (${m.bounces})`);
  console.log(`  [16x16] steps=${m.steps} bounces=${m.bounces} corners=${m.corners} cells=${seen.size}/256`);
}

// ── scenario 3: non-square 10×16; 32×32 clamps to 32×8 ──────────────────────
async function scenarioNonSquareAndClamp() {
  {
    const g = await newGuest();
    g.setParams({ pixelN: 480, width: 10, height: 16, speed: 3, jitter: 4 });
    const m = makeModel(10, 16, 3, 4);
    const seen = new Set();
    let seq = 0;
    for (let t = 0; t <= 32000000; t += TICK) {
      modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "nc_tick 10x16");
      checkFrame(g, m, seq, t); seen.add(modelCell(m).x + "," + modelCell(m).y); seq++;
    }
    ok(seen.size >= 100, `10x16 roams widely (${seen.size}/160)`);
    console.log(`  [10x16] steps=${m.steps} bounces=${m.bounces} corners=${m.corners} cells=${seen.size}/160`);
  }
  {
    const g = await newGuest();
    g.setParams({ pixelN: 768, width: 32, height: 32, speed: 3, jitter: 4 });
    // guest's clamped state must be W=32,H=8 (256/W)
    let seq = 0, t = 0, m = makeModel(32, 32, 3, 4);
    applyModelParams(m, { width: 32, height: 32, speed: 3, jitter: 4 });
    eq(m.W, 32, "clamp W=32"); eq(m.H, 8, "clamp H=256/32=8");
    for (; t <= 16000000; t += TICK) {
      modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "nc_tick 32x8 clamp");
      checkFrame(g, m, seq, t);
      ok(modelCell(m).x < 32 && modelCell(m).y < 8, "clamped cell in 32x8");
      seq++;
    }
    eq(u32(g.mem, 32804), 32, "guest W==32");
    eq(u32(g.mem, 32808), 8, "guest H==8");
    console.log(`  [clamp] 32x32→32x8 OK, steps=${m.steps}, bounces=${m.bounces}`);
  }
}

// ── scenario 4: jitter=0 gives the deterministic 2:1 diagonal; jitter=4 roams ─
async function scenarioJitter() {
  const g = await newGuest();
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 0 });
  const m = makeModel(8, 8, 3, 0);
  const seen = new Set();
  let seq = 0;
  for (let t = 0; t <= 32000000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "nc_tick jitter=0");
    checkFrame(g, m, seq, t); seen.add(modelCell(m).x + "," + modelCell(m).y); seq++;
  }
  ok(seen.size < 40, `jitter=0 keeps a fixed 2:1 diagonal band (cells=${seen.size})`);
  // add jitter live → later state must wander (model applies immediately)
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 4 });
  applyModelParams(m, { width: 8, height: 8, speed: 3, jitter: 4 });
  for (let k = 0; k < 1200; k++, seq++) {
    const t = 32000000 + (k + 1) * TICK;
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "nc_tick jitter live");
    checkFrame(g, m, seq, t); seen.add(modelCell(m).x + "," + modelCell(m).y);
  }
  ok(seen.size === 64, `jitter turned on → wanders over all 64 cells (got ${seen.size}/64)`);
  console.log(`  [jitter] jitter=0 band + jitter=4 → cells=${seen.size}/64`);
}

// ── scenario 5: dynamic W/H change resets ball & re-centres ─────────────────
async function scenarioResize() {
  const g = await newGuest();
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 4 });
  const m = makeModel(8, 8, 3, 4);
  let seq = 0, t = 0;
  for (; t <= 8000000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "nc_tick pre-resize");
    checkFrame(g, m, seq, t); seq++;
  }
  // 8×8 → 16×16 at the next tick
  g.setParams({ pixelN: 768, width: 16, height: 16, speed: 3, jitter: 4 });
  applyModelParams(m, { width: 16, height: 16, speed: 3, jitter: 4 });
  const seen16 = new Set();
  for (; t <= 24000000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "nc_tick post-resize");
    checkFrame(g, m, seq, t); seen16.add(modelCell(m).x + "," + modelCell(m).y); seq++;
  }
  ok(seen16.size > 30, `after resize to 16x16 moves within new grid (${seen16.size})`);
  // back to 8×8
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 4 });
  applyModelParams(m, { width: 8, height: 8, speed: 3, jitter: 4 });
  for (; t <= 32000000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "nc_tick post-resize back");
    checkFrame(g, m, seq, t); seq++;
  }
  console.log(`  [resize] 8x8→16x16→8x8 OK (16x16 cells=${seen16.size})`);
}

// ── scenario 6: ball_speed retimes without resetting; clamps 1..8 ───────────
async function scenarioSpeed() {
  const g = await newGuest();
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 4 });
  const m = makeModel(8, 8, 3, 4);
  let seq = 0, t = 0;
  for (; t <= 4000000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "speed baseline"); checkFrame(g, m, seq, t); seq++;
  }
  const s0 = m.steps;
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 1, jitter: 4 });
  applyModelParams(m, { width: 8, height: 8, speed: 1, jitter: 4 });
  for (; t <= 7000000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "speed=1"); checkFrame(g, m, seq, t); seq++;
  }
  const steps1 = m.steps - s0;
  ok(steps1 >= 22 && steps1 <= 26, `speed=1 → ~25 steps/s? 3s → 25 (got ${steps1})`);
  // same state continued (no reset): compare with model state (already does)
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 0, jitter: 4 });   // clamp → 1
  applyModelParams(m, { width: 8, height: 8, speed: 0, jitter: 4 });
  eq(m.interval, 120000, "speed=0 clamps to 1");
  for (; t <= 7600000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "speed clamp 0"); checkFrame(g, m, seq, t); seq++;
  }
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 99, jitter: 4 }); // clamp → 8
  applyModelParams(m, { width: 8, height: 8, speed: 99, jitter: 4 });
  eq(m.interval, 15000, "speed=99 clamps to 8");
  const s1 = m.steps;
  for (; t <= 8260000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "speed clamp 99"); checkFrame(g, m, seq, t); seq++;
  }
  ok(m.steps - s1 >= 30, `speed=99 → 15 ms interval → step every 20 ms tick (got ${m.steps - s1} in 0.66 s)`);
  console.log(`  [speed] speed1 3s steps=${steps1}, speed99 0.66s steps=${m.steps - s1}`);
}

// ── scenario 7: t crosses the 32-bit µs wrap ────────────────────────────────
async function scenarioWrap() {
  const g = await newGuest();
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 4 });
  const m = makeModel(8, 8, 3, 4);
  let seq = 0;
  for (let t = 0; t <= 2000000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "pre-wrap"); checkFrame(g, m, seq, t); seq++;
  }
  const tw = 0xFFFFFF00;
  modelTick(m, tw); eq(g.ex.nc_tick(seq, tw | 0), 0, "at pre-wrap"); checkFrame(g, m, seq, tw); seq++;
  for (let i = 1; i <= 12; i++) {
    const t = (tw + i * TICK) >>> 0;
    modelTick(m, t); eq(g.ex.nc_tick(seq, t | 0), 0, "across wrap"); checkFrame(g, m, seq, t); seq++;
  }
  console.log("  [wrap ] u32 µs wrap OK");
}

// ── scenario 8: brightness scales RGB (255 full; 85 ≈ 1/3; 0 = black; >255 clamp) ──
async function scenarioBrightness() {
  const g = await newGuest();
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 4, brightness: 255 });
  const m = makeModel(8, 8, 3, 4, 255);
  let seq = 0, t = 0;
  for (; t <= 800000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "brightness 255");
    checkFrame(g, m, seq, t); seq++;
  }
  // 85 ≈ 1/3：max channel 應該係 85（255→85）
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 4, brightness: 85 });
  applyModelParams(m, { width: 8, height: 8, speed: 3, jitter: 4, brightness: 85 });
  let maxc = 0;
  for (; t <= 1600000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "brightness 85");
    checkFrame(g, m, seq, t); seq++;
    for (let i = 0; i < 768; i++) if (g.mem[g.OUT + i] > maxc) maxc = g.mem[g.OUT + i];
  }
  ok(maxc === 85, `brightness=85 → max RGB channel = 85 (got ${maxc})`);
  // 0 → 全部黑
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 4, brightness: 0 });
  applyModelParams(m, { width: 8, height: 8, speed: 3, jitter: 4, brightness: 0 });
  for (; t <= 1800000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "brightness 0"); seq++;
    let any = 0;
    for (let i = 0; i < 768; i++) any |= g.mem[g.OUT + i];
    ok(any === 0, `brightness=0 → all black (seq=${seq})`);
  }
  // 300 → clamp 255（full）
  g.setParams({ pixelN: 192, width: 8, height: 8, speed: 3, jitter: 4, brightness: 300 });
  applyModelParams(m, { width: 8, height: 8, speed: 3, jitter: 4, brightness: 300 });
  eq(m.brightness, 255, "brightness 300 clamps to 255");
  for (; t <= 2400000; t += TICK) {
    modelTick(m, t); eq(g.ex.nc_tick(seq, t), 0, "brightness clamp 300");
    checkFrame(g, m, seq, t); seq++;
  }
  console.log(`  [bright] 255 full, 85 → max ${maxc}, 0 → black, 300 → 255`);
}

const r = await scenarioDefault();
await scenario16();
await scenarioNonSquareAndClamp();
await scenarioJitter();
await scenarioResize();
await scenarioSpeed();
await scenarioBrightness();
await scenarioWrap();

console.log(JSON.stringify({ pass, fail, default8: { steps: r.m.steps, bounces: r.m.bounces, corners: r.m.corners } }));
if (fail) process.exit(1);
console.log(`dvd_sim: ALL PASS (${pass} assertions)`);
