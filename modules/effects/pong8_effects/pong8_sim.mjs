// pong8_sim.mjs — host-side NCE ABI v2 simulation for pong8_effects.
//
//   node modules/effects/pong8_effects/pong8_sim.mjs
//
// Uses only Node's built-in WebAssembly (Node >= 18; tested on 24). It mimics the
// host's nc_declare → nc_bind → nc_init → (write params) → nc_tick sequence,
// then checks every tick against an independent reference model:
//   · exactly ONE non-black pixel per frame (all other 63 are 0,0,0)
//   · that pixel is at the model's (x,y) and has the model's palette colour
//   · colour changes only on a boundary contact (and exactly once per contact)
//   · no corner (two-wall) contact
//   · ball_speed changes the step interval without resetting the ball
"use strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, "../../..");
const WASM = process.argv[2] || path.join(ROOT, "modules/build/pong8_effects.wasm");

const PALETTE = [
  [255, 48, 48], [255, 140, 24], [255, 232, 48], [64, 255, 96],
  [48, 228, 255], [64, 112, 255], [168, 84, 255], [255, 72, 200],
];
const W = 8, H = 8, N = W * H;

let pass = 0, fail = 0;
function ok(cond, msg) {
  if (cond) { pass++; }
  else { fail++; console.error("FAIL:", msg); }
}
function eq(a, b, msg) { ok(a === b, `${msg}: got ${a}, want ${b}`); }

const bytes = fs.readFileSync(WASM);
const { instance } = await WebAssembly.instantiate(bytes, {});
const ex = instance.exports;
const mem = new Uint8Array(ex.memory.buffer);
const u16 = (o) => mem[o] | (mem[o + 1] << 8);
const u32 = (o) => (mem[o] | (mem[o + 1] << 8) | (mem[o + 2] << 16) | (mem[o + 3] << 24)) >>> 0;
const w16 = (o, v) => { mem[o] = v & 0xff; mem[o + 1] = (v >> 8) & 0xff; };
const w32 = (o, v) => { mem[o] = v & 0xff; mem[o + 1] = (v >>> 8) & 0xff; mem[o + 2] = (v >>> 16) & 0xff; mem[o + 3] = (v >>> 24) & 0xff; };

// ── 1. declare: region table @ 32, 16 B each ──
const nreg = ex.nc_declare();
eq(nreg, 3, "nc_declare region count");
const regions = [];
for (let i = 0; i < nreg; i++) {
  const o = 32 + i * 16;
  regions.push({ dir: mem[o], align: mem[o + 1], name: u16(o + 2), bytes: u32(o + 4) });
}
eq(regions[0].dir, 1, "region0 is OUT");
eq(regions[0].bytes, 192, "OUT region = 64 px * 3 B");
eq(regions[1].dir, 0, "region1 is IN");
eq(regions[1].name, 0xffff, "region1 is params");
eq(regions[1].bytes, 16, "params region = 2 + 2*7");
eq(regions[2].dir, 1, "region2 is OUT");
eq(regions[2].name, 0xfffe, "region2 is extras schema");
eq(regions[2].bytes, 24, "schema region = 4 + 9 + 11");

// ── 2. bind: host allocates data regions from 160 (16-byte aligned) ──
let cursor = 160;
for (let i = 0; i < nreg; i++) {
  cursor = (cursor + 15) & ~15;
  w32(32 + i * 16 + 8, cursor);
  regions[i].offset = cursor;
  cursor += regions[i].bytes;
}
const OUT = regions[0].offset;
const PAR = regions[1].offset;
const SCH = regions[2].offset;
eq(ex.nc_bind(), 0, "nc_bind");

// ── 3. init happens BEFORE host writes params (as in nc_plugin_open_v2) ──
eq(ex.nc_init(), 0, "nc_init");

// ── 4. read + validate extras schema written by nc_init ──
const n_extra = u16(SCH + 0), sver = u16(SCH + 2);
eq(n_extra, 1, "extras count");
eq(sver, 1, "extras schema version");
const e = SCH + 4;
eq(u16(e + 0), 13, "name_off");
eq(u16(e + 2), 1, "min");
eq(u16(e + 4), 8, "max");
eq(u16(e + 6), 3, "default");
eq(mem[e + 8], 0, "type u16");
let name = "";
for (let i = SCH + u16(e); i < SCH + regions[2].bytes && mem[i] !== 0; i++) name += String.fromCharCode(mem[i]);
eq(name, "ball_speed", "extras name");
eq(u16(e) + name.length + 1, regions[2].bytes, "schema has no trailing bytes");

// ── 5. host writes the params block: count=7, version=0, slots u16 ──
function setParams(pixelN, speed, reverse, step, spacing, offset, ballSpeed) {
  mem.fill(0, PAR, PAR + regions[1].bytes);
  mem[PAR + 0] = 7;
  mem[PAR + 1] = 0;
  const s = [pixelN, speed, reverse, step, spacing, offset, ballSpeed];
  for (let i = 0; i < s.length; i++) w16(PAR + 2 + i * 2, s[i]);
}
setParams(192, 1, 0, 1, 0, 0, 3);

// ── reference model (independent of the WAT; derived from the spec) ──
function makeModel(speed) {
  return { x: 0, y: 1, vx: 1, vy: 1, color: 0, last: 0, interval: Math.floor(120000 / speed), bounces: 0, steps: 0 };
}
function modelTick(m, t) {
  let bounced = false;
  if (((t - m.last) >>> 0) >= m.interval) {
    m.last = t;
    let nx = m.x + m.vx, ny = m.y + m.vy;
    let hx = false, hy = false;
    if (nx < 0) { nx = 0; hx = true; } else if (nx > 7) { nx = 7; hx = true; }
    if (ny < 0) { ny = 0; hy = true; } else if (ny > 7) { ny = 7; hy = true; }
    if (hx) m.vx = -m.vx;
    if (hy) m.vy = -m.vy;
    m.x = nx; m.y = ny;
    if (hx || hy) {
      ok(!(hx && hy), `corner contact at t=${t}`);
      m.color = (m.color + 1) & 7;
      m.bounces++;
      bounced = true;
    }
    m.steps++;
  }
  return bounced;
}
function checkFrame(seq, t, m, bounced) {
  let lit = 0, lx = -1, ly = -1, rgb = null;
  for (let p = 0; p < N; p++) {
    const o = OUT + p * 3;
    const r = mem[o], g = mem[o + 1], b = mem[o + 2];
    if (r | g | b) { lit++; lx = p % 8; ly = (p / 8) | 0; rgb = [r, g, b]; }
  }
  ok(lit === 1, `seq=${seq} t=${t}: exactly one lit px (got ${lit})`);
  ok(lx === m.x && ly === m.y, `seq=${seq} t=${t}: ball at (${lx},${ly}), model (${m.x},${m.y})`);
  if (rgb) {
    const want = PALETTE[m.color];
    ok(rgb[0] === want[0] && rgb[1] === want[1] && rgb[2] === want[2],
      `seq=${seq} t=${t}: colour ${rgb} != palette[${m.color}]=${want}`);
  }
  return { lx, ly, rgb, color: m.color, bounced };
}

// ── 6. run 50 fps-equivalent tick cadence: t = 0,20ms,40ms... for 60 s ──
const m = makeModel(3);
let seq = 0;
let firstBounceAt = -1, bounceTicks = [], seenColors = new Set(), transitions = 0;
let prevColor = m.color, prevPos = "0,1";
const trace = [];
const TICK = 20000;
const DURATION = 64000000;  // 64 s（µs）：1600 steps = 100 × 16-step loop → 狀態返到起點
for (let t = 0; t <= DURATION; t += TICK) {
  const bounced = modelTick(m, t);
  eq(ex.nc_tick(seq, t), 0, `nc_tick seq=${seq}`);
  const f = checkFrame(seq, t, m, bounced);
  if (bounced) {
    if (firstBounceAt < 0) firstBounceAt = t;
    bounceTicks.push(t);
    transitions++;
    ok(m.color !== prevColor, "colour changed on bounce");
  } else {
    ok(m.color === prevColor, "colour stable without bounce");
  }
  if (m.color !== prevColor) seenColors.add(m.color);
  prevColor = m.color;
  if (seq < 60 && (seq % 5 === 0 || bounced)) trace.push({ seq, t, x: f.lx, y: f.ly, c: f.color, rgb: f.rgb, bounced });
  seq++;
}
ok(firstBounceAt === 280000, `first bounce at t=280ms (got ${firstBounceAt})`);
ok(transitions >= 40, `many colour transitions (got ${transitions})`);
ok(seenColors.size === 8, `all 8 palette colours visited (got ${seenColors.size})`);
// 32-step cycle (16-step path × 2, 8 hits): after 64 s the state is exactly back.
ok(m.x === 0 && m.y === 1 && m.color === 0, `64 s state returns to start (${m.x},${m.y},c${m.color})`);
ok(trace.every((p) => p.y === 0 || p.x === 0 || p.y === 7 || p.x === 7 || (p.x + p.y) % 2 === 1),
  "path stays on diagonal band");

// ── 7. dynamic ball_speed: must retime without resetting position ──
const t0 = DURATION + TICK;
setParams(192, 1, 0, 1, 0, 0, 1);        // speed 1 -> interval 120 ms
m.interval = 120000;
let lastSteps = m.steps;
for (let t = t0; t < t0 + 500000; t += TICK) {
  modelTick(m, t);
  eq(ex.nc_tick(seq, t), 0, "nc_tick after speed change");
  checkFrame(seq, t, m, false);
  seq++;
}
const nextSteps = m.steps - lastSteps;
ok(nextSteps >= 4 && nextSteps <= 5, `speed=1 → ~4 steps in 500 ms (got ${nextSteps})`);

// clamp: speed=0 → treated as 1 (120 ms); speed=99 → treated as 8 (15 ms)
setParams(192, 1, 0, 1, 0, 0, 0); m.interval = 120000;
setParams(192, 1, 0, 1, 0, 0, 99); m.interval = 15000;
let sBefore = m.steps;
let tAfter = t0 + 500000;
for (let t = tAfter; t < tAfter + 150000; t += TICK) {
  modelTick(m, t); eq(ex.nc_tick(seq, t), 0, "nc_tick after clamp"); checkFrame(seq, t, m, false); seq++;
}
ok(m.steps - sBefore >= 8, `speed=99 clamps to 8 (got ${m.steps - sBefore} steps in 150 ms)`);

// ── 8. unsigned wrap: t crosses the 32-bit µs wrap (71.58 min) ──
// Jump last_step_us to 256 µs before the wrap (a big forward jump just = one step),
// then keep ticking across 0xFFFFFFFF → 0 and compare with the model's
// `((t - last) >>> 0)` arithmetic.
{
  const tw = 0xFFFFFF00;
  const s0 = m.steps;
  modelTick(m, tw);
  eq(ex.nc_tick(seq, tw | 0), 0, "nc_tick at pre-wrap t");
  checkFrame(seq, tw, m, false); seq++;
  for (let i = 1; i <= 8; i++) {
    const t = (tw + i * TICK) >>> 0;
    modelTick(m, t);
    eq(ex.nc_tick(seq, t | 0), 0, "nc_tick across u32 wrap");
    checkFrame(seq, t, m, false); seq++;
  }
  ok(m.steps - s0 >= 8, `steps continue across u32 wrap (got ${m.steps - s0})`);
}
ok(pass > 0, "assertions ran");

console.log(JSON.stringify({ pass, fail, firstBounceAt, transitions, palette_cycles: m.steps, sample: trace.slice(0, 14) }, null, 1));
if (fail) process.exit(1);
console.log(`pong8_sim: ALL PASS (${pass} assertions)`);
