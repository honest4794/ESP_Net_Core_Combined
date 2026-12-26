/* ESP WebMaster — 波形模擬器（段落合成）
 *
 * 讀 effects.json（或單一效果／純 program 陣列），用同 firmware 一樣嘅公式
 * （nc_px_engine_program ＝ MicroPython PixelMathMethod）算波表，前端畫：
 *   上：整條燈鏈（pixel 亮度 = 曲線值 + spacing 相位）
 *   下：時間曲線（段邊界虛線、目前 step 藍線）
 * 入口：
 *   1. 左邊「波形」頁：貼 JSON／讀裝置檔案／開本機檔案 → 解析
 *   2. IDE：開檔之後按工具列「🌊 波形」直接跳過來
 */
"use strict";

const WaveSim = (function () {
  const KIND = { keep: 0, math_now: 1, square_wave_now: 2, pulse_wave: 3, pulse: 4, starter: 5, tri_now: 6, cross_breath: 8, cross_fade: 9, cross_comet: 10, cross_pulse: 11, cross_meteor: 12, cross_swipe: 13, cross_veins: 14 };
  const TOOLS = Object.keys(KIND);

  function clamp12(v) {
    v = Math.trunc(Number(v) || 0);
    return v < 0 ? 0 : (v > 4095 ? 4095 : v);
  }

  // 同 firmware 共用 256 個 Q15 錨點及整數插值。
  const sine = Array.from({length: 257}, (_, i) => {
    const f = Math.fround;
    const value = f(f(Math.sin(f(i * f(Math.PI) / 128))) * 32767);
    return Math.sign(value) * Math.round(Math.abs(value));
  });
  function wave01(phase) {
    const i = (phase >> 8) & 255;
    const v = sine[i] + (((sine[i + 1] - sine[i]) * (phase & 255)) >> 8);
    return clamp12(((v + 8) >> 4) + 2048);
  }

  const ice = [[49,194,255],[0,10,80],[0,18,122],[0,26,158],[1,35,190],[2,45,220],
    [3,56,240],[5,68,255],[7,80,255],[10,93,255],[14,108,255],[19,124,255],
    [25,142,255],[32,160,255],[40,178,255],[49,194,255]];
  const spatial = {
    cross_veins: {direction: 0, path_start: 0, path_length: 70, path_total: 184, core: 3,
      tail: 12, initial_count: 2, depth: 255, swipe: 0, unit: 40, beat_ms: 0, cycle_ms: 2000},
    cross_swipe: {direction: 0, path_start: 0, path_length: 70, path_total: 184, core: 2,
      trial1: 1130, trial2: 850, trial3: 620, decay: 200},
    cross_meteor: {direction: 0, path_start: 0, path_length: 70, path_total: 220,
      seek_ms: 0, meteor_speed: 255, intensity: 138, core: 8, channel: 2},
    cross_breath: {direction: 0, path_start: 0, path_length: 1, path_total: 1, cycle_frames: 50, swipe: 0, comet: 0},
    cross_pulse: {direction: 0, path_start: 0, path_length: 32, path_total: 32, cycle_ms: 390,
      beat_ms: 125, unit: 32, back: 3, core: 4, tail: 2, depth: 48},
    cross_comet: {direction: 0, path_start: 0, path_length: 1, path_total: 1, fade_ms: 0,
      ramp_ms: 6000, cycle_ms: 2000, final_ms: 1000, initial_count: 1, final_count: 2,
      core: 1, tail: 5, half_sine: 0},
    cross_fade: {delay_ms: 0, fade_ms: 1000, edge: 0}
  };

  function crossValue(s, t, pixel, n) {
    const a = s.params;
    if (s.kind === KIND.cross_fade) {
      const dt = t * 20 - a.delay_ms, edge = Math.min(n, 4);
      const span = a.edge ? n + edge : 1;
      const pos = dt < 0 ? 0 : dt >= a.fade_ms ? span * 4096 : Math.floor(dt * span * 4096 / a.fade_ms);
      const left = (a.edge === 2 ? n - 1 - pixel : pixel) * 4096;
      const w = a.edge ? Math.max(0, Math.min(4096, Math.floor((pos - left) / edge))) : pos;
      return (s.l_lim * (4096 - w) + s.l_max * w) >> 12;
    }
    const len = a.path_length, cycle = s.kind === KIND.cross_breath ? a.cycle_frames : 1, total = a.path_total;
    if (!(len && cycle && total && a.path_start + len <= total)) return 0;
    const pos = (t % cycle) * total, head = Math.floor(pos / cycle);
    const local = v => len === 1 ? 0 : Math.floor(v * (n - 1) / (len - 1));
    const direction = a.direction || 0, mid = Math.floor((total - 1) / 2);
    const directed = v => {
      const d = Math.ceil(v / 2);
      if (direction === 1) return total - 1 - v;
      if (direction === 2) return mid + (v % 2 ? d : -d);
      if (direction === 3) return v % 2 ? total - 1 - d : d;
      return v;
    };
    if (s.kind === KIND.cross_veins) {
      if (!(a.unit > 0 && a.unit <= 255 && a.initial_count >= 1 && a.initial_count <= 16 && a.cycle_ms)) return 0;
      const x0 = a.path_start + pixel;
      const v = direction === 1 ? total - 1 - x0 :
        direction === 2 ? (x0 <= mid ? 2 * (mid - x0) : 2 * (x0 - mid) - 1) :
        direction === 3 ? (x0 <= mid ? 2 * x0 : 2 * (total - 1 - x0) + 1) : x0;
      const group = Math.floor(v / a.unit), x = v % a.unit * 256;
      const lap = Math.min(total - group * a.unit, a.unit) * 256;
      const phase = cycle => Math.floor((t * 20 % cycle) * 65536 / cycle);
      const fall = (d, core, tail) => {
        if (d <= core) return 4096;
        if (d >= core + tail) return 0;
        const k = 4096 - Math.floor((d - core) * 4096 / tail);
        return (k * k >> 12) * (12288 - 2 * k) >> 12;
      };
      const blend = (bg, fg, w) => (bg * (4096 - w) + fg * w) >> 12;
      let base = s.l_lim, weight = 0;
      if (a.beat_ms) {
        const p = (phase(a.beat_ms) + group * 8192) & 65535;
        const pos = Math.floor(Math.min(p, 65535 - p) * 2 * (lap - 256) / 65535);
        const behind = p < 32768 ? x <= pos : x >= pos;
        base = blend(base, a.swipe, behind ? fall(Math.abs(pos - x), 256, 512) :
                     fall((x + lap - pos) % lap, 0, 256));
      }
      for (let j = 0; j < a.initial_count; j++) {
        const h = (Math.floor(phase(a.cycle_ms) * lap / 65536) + Math.floor(j * lap / a.initial_count)) % lap;
        weight = Math.max(weight, fall((h + lap - x) % lap, a.core * 256, a.tail * 256),
                          fall((x + lap - h) % lap, 0, 256));
      }
      return blend(base, s.l_max, Math.floor(weight * a.depth / 255));
    }
    if (s.kind === KIND.cross_swipe) {
      const v = a.direction ? total - 1 - a.path_start - pixel : a.path_start + pixel;
      let value = 0;
      for (let f = Math.max(0, t - 50); f <= t; f++) {
        let ms = f * 20, duration = a.trial1;
        if (ms >= duration) {
          ms -= duration; duration = a.trial2;
          if (ms >= duration) { ms -= duration; duration = a.trial3; }
        }
        if (ms >= duration) { value = value * 216 >> 8; continue; }
        value = value * (256 - a.decay) >> 8;
        const head = Math.floor(ms * total / duration);
        const prev = Math.floor(Math.max(0, ms - 20) * total / duration);
        if (v <= head && head - v < a.core)
          value = Math.floor(s.l_max * (255 - Math.floor((head - v) * 235 / a.core)) / 255);
        if (v >= prev && v <= head) value = s.l_max;
      }
      return value;
    }
    if (s.kind === KIND.cross_meteor) {
      if (n > len || total < 2 || a.meteor_speed < 112 || a.channel > 2 || a.direction > 1) return 0;
      const x = a.direction ? n - 1 - pixel : pixel;
      const last = x + 1 === n ? len - 1 : Math.floor(((x + 1) * (len - 1) - 1) / (n - 1));
      const v = last + (a.direction ? total - a.path_start - len : a.path_start);
      const frame = Math.floor((t * 20 + (a.seek_ms || 0)) * 60 / 1000);
      const at = f => Math.floor(((f * (a.meteor_speed + 1) >> 6) & 255) * (total - 1) / 255);
      let value = 0;
      // 速度下限 112，每 146 格至少掃一圈。獨立逐格重播作韌體對照。
      let prev = at(Math.max(0, frame - 148));
      for (let f = Math.max(0, frame - 147); f <= frame; f++) {
        const h = at(f);
        let z = Math.imul(f + 1, 0x9e3779b9) ^ Math.imul(v + 1, 0x85ebca6b);
        z = Math.imul(z ^ (z >>> 16), 0x7feb352d);
        z ^= z >>> 15;
        if ((z & 255) <= 255 - a.intensity) value = value * (129 + (z >>> 8) % 127) >> 8;
        const dist = (v + total - prev) % total;
        if ((v + total - h) % total < a.core || (dist && dist < (h + total - prev) % total)) value = 4080;
        prev = h;
      }
      const index = value >> 8, mix = value & 255;
      const color = ice[index][a.channel] * (256 - mix) + ice[(index+1) & 15][a.channel] * mix;
      return Math.round(Math.round(color * value / 65280) * s.l_max / 4080);
    }
    if (s.kind === KIND.cross_pulse) {
      const size = Math.min(total, a.unit), lap = size * 256, ms = t * 20;
      if (!(a.cycle_ms && a.beat_ms && size > 0 && size <= 255 && a.core && n <= len)) return 0;
      const phase = Math.floor(ms % a.cycle_ms * 65536 / a.cycle_ms);
      const peak = lap * 5 / 8, drop = Math.min(a.back * 256, peak / 2);
      let h = Math.floor(phase * size / 256);
      if (a.back && phase < 39322) h = peak - Math.floor(peak * (39322 - phase) ** 2 / 39322 ** 2);
      else if (a.back && phase < 49152) {
        const x = phase - 39322, w = 49152 - 39322;
        h = peak - Math.floor(drop * x * x * (3 * w - 2 * x) / w ** 3);
      } else if (a.back) h = peak - drop + Math.floor((lap - peak + drop) * (phase - 49152) ** 2 / 2 ** 28);
      const index = a.path_start + pixel;
      const v = direction === 1 ? total - 1 - index :
        direction === 2 ? (index <= mid ? 2 * (mid - index) : 2 * (index - mid) - 1) :
        direction === 3 ? (index <= mid ? 2 * index : 2 * (total - 1 - index) + 1) : index;
      const beat = wave01(Math.floor(ms % a.beat_ms * 65536 / a.beat_ms));
      let gain = 4096 - (a.depth * beat >> 8), weight = 0, d = (h + lap - v % size * 256) % lap;
      for (let j = 0; j <= a.tail && j * 2 < size && gain; j++) {
        const gap = Math.min(d, lap - d), width = a.core * 256;
        weight = Math.max(weight, Math.floor(gain * (width - gap) / width));
        gain = Math.floor(gain * 2 / 3);
        d = (d + lap - 512) % lap;
      }
      return (s.l_lim * (4096 - weight) + s.l_max * weight) >> 12;
    }
    if (s.kind === KIND.cross_comet) {
      const ms = t * 20, bg = s.l_lim, dt = ms - a.fade_ms, ramp = a.ramp_ms - a.fade_ms;
      if (dt < 0) return Math.floor(bg * ms / a.fade_ms);
      if (!(ramp > 0 && a.cycle_ms && a.final_ms && a.final_count <= 16 &&
            a.initial_count <= a.final_count && a.tail <= 255 && a.core <= 255)) return 0;
      const at = x => {
        const mix = Math.min(32768, Math.floor(x * 32768 / ramp));
        const phase = Math.floor(x * (65536 - mix) / a.cycle_ms) + Math.floor(x * mix / a.final_ms);
        return Math.floor((phase & 65535) * total / 65536);
      };
      const first = dt >= 20 && at(dt) < at(dt - 20) ? 0 : at(dt);
      const growth = a.initial_count * 4096 +
        Math.floor((a.final_count - a.initial_count) * 4096 * Math.min(dt, ramp) / ramp);
      const tail = Math.min(total, a.tail + (a.half_sine ? a.core : 0));
      let result = bg;
      for (let pass = 0; pass < (a.half_sine ? 1 : 2); pass++) {
        for (let j = 0; j * 4096 < growth; j++) {
          const alpha = Math.min(4096, growth - j * 4096);
          const h = (first + Math.floor(j * total / a.final_count)) % total;
          for (let k = pass ? 0 : 1; k < (pass ? a.core : tail + 1); k++) {
            const v = directed((h + total - k % total) % total) - a.path_start;
            if (v < 0 || v >= len || local(v) !== pixel) continue;
            const w = a.half_sine ? Math.max(0, wave01(Math.floor(k * 32768 / (tail + 1))) - 2048) * alpha >> 11 :
              pass ? alpha : Math.floor(alpha * (tail - k + 1) / (tail + 1));
            const value = (bg * (4096 - w) + s.l_max * w) >> 12;
            result = a.half_sine ? Math.max(result, value) : value;
          }
        }
      }
      return result;
    }
    if (t < cycle) {
      const cover = (lo, hi) => {
        const first = Math.max(lo - a.path_start, 0);
        const last = Math.min(hi - a.path_start, len - 1);
        return first <= last && pixel >= local(first) && pixel <= local(last);
      };
      if (direction === 1) return cover(total - 1 - head, total - 1) ? a.swipe : 0;
      if (direction === 2) return cover(mid - Math.floor(head / 2), mid + Math.ceil(head / 2)) ? a.swipe : 0;
      if (direction === 3) return cover(0, Math.floor(head / 2)) ||
        cover(total - 1 - Math.ceil(head / 2), total - 2) ? a.swipe : 0;
      return cover(0, head) ? a.swipe : 0;
    }
    const wave = wave01(49152 + Math.floor((t % cycle) * 65536 / cycle));
    const base = s.l_lim + ((wave * s.l_range) >> 12);
    const frac = Math.floor((pos % cycle) * 4096 / cycle);
    let w = 0;
    for (let k = 0; k < 2; k++) {
      const v = directed((head + k) % total) - a.path_start;
      if (v >= 0 && v < len && local(v) === pixel) w += k ? frac : 4096 - frac;
    }
    return (base * (4096 - w) + a.comet * w) >> 12;
  }

  function compile(program) {
    const comp = [];
    let prev = 0;
    program.forEach((sg) => {
      let end = Math.trunc(Number(sg.end_Time) || 0);
      let fs = end - prev;
      if (fs < 1) { fs = 1; }
      const lMax = clamp12(sg.l_max == null ? 4095 : sg.l_max);
      const lLim = clamp12(sg.l_lim == null ? 0 : sg.l_lim);
      let lRange = lMax - lLim;
      if (lRange < 0) { lRange = 0; }
      const F = Math.trunc(Number(sg.F ?? 0));
      const stepPhase = Math.floor((65536 * F) / 10 / fs);
      const phi4 = clamp12(sg.phi == null ? 0 : sg.phi) << 4;
      const kind = KIND[sg.type] != null ? KIND[sg.type] : 0;
      const pulse = Math.trunc(Number(sg.pulse == null ? 2047 : sg.pulse));
      let gap = F > 0 ? Math.floor(fs / F) : 1;
      if (gap < 1) { gap = 1; }
      const width = pulse % gap;
      comp.push({ params: sg, l_max: lMax, start: prev, end: end, kind: kind, l_range: lRange, l_lim: lLim,
                  phi4: phi4, step_phase: stepPhase, pulse: pulse, gap: gap, width: width });
      prev = end;
    });
    return { segs: comp, total: prev };
  }

  function valueAt(c, g, pixel = 0, n = 1) {
    const segs = c.segs, total = c.total;
    if (!segs.length || total <= 0) { return 0; }
    g = Math.trunc(g);
    if (g < 0 || g >= total) { g %= total; if (g < 0) { g += total; } }
    for (let i = 0; i < segs.length; i++) {
      const s = segs[i];
      if (g >= s.end) { continue; }
      if (s.kind === 0) { return s.l_range + s.l_lim; }
      if (s.kind === 5) { return 0; }
      const rel = g - s.start;
      if (Object.hasOwn(spatial, s.params.type)) return crossValue(s, rel, pixel, n);
      if (s.kind === 4) {
        return s.l_lim + (((rel + s.phi4) % s.gap) <= s.width ? s.l_range : 0);
      }
      const ph = (s.phi4 + s.step_phase * rel) % 65536;
      if (s.kind === KIND.tri_now) {
        const u = (ph + 16384) & 65535;
        const t = Math.min(u, 65535 - u);
        return s.l_lim + (((t >> 3) * s.l_range) >> 12);
      }
      const w = wave01(ph);
      let v;
      if (s.kind === 1) { v = (w * s.l_range) >> 12; }
      else if (s.kind === 2) { v = w >= 2048 ? s.l_range : 0; }
      else { v = w >= s.pulse ? s.l_range : 0; }
      return v + s.l_lim;
    }
    return 0;
  }

  // ── 狀態 ────────────────────────────────────────────
  const S = { effects: [], cur: null, comp: null, wave: [], step: 0, timer: null,
              doc: null, single: false, sourcePath: "" };

  function normalize(e, fallbackName) {
    const prog = Array.isArray(e.program) ? e.program
      : (Array.isArray(e) ? e : null);
    if (!prog) { return null; }
    return {
      id: e.id == null ? "" : e.id,
      name: e.name || fallbackName || "effect",
      pixel_n: Math.max(1, Math.trunc(Number(e.pixel_n) || 64)),
      step: Math.trunc(Number(e.step == null ? 1 : e.step)),
      spacing: Math.trunc(Number(e.spacing) || 0),
      offset: Math.trunc(Number(e.offset) || 0),
      speed: Math.max(1, Math.trunc(Number(e.speed) || 1)),
      reverse: !!e.reverse,
      program: prog,
    };
  }

  function parseText(text) {
    const t = String(text || "").trim();
    if (!t) { throw new Error("冇內容"); }
    let data;
    try { data = JSON.parse(t); } catch (e) { throw new Error("JSON 解析失敗：" + e.message); }
    const list = [];
    if (Array.isArray(data)) {
      const e = normalize({ program: data }, "program");
      if (e) { list.push(e); }
    } else if (data && Array.isArray(data.effects)) {
      data.effects.forEach((x) => { const e = normalize(x); if (e) { list.push(e); } });
    } else if (data && Array.isArray(data.program)) {
      const e = normalize(data);
      if (e) { list.push(e); }
    } else if (data && typeof data === "object") {
      const e = normalize(data, "effect");
      if (e) { list.push(e); }
    }
    if (!list.length) { throw new Error("搵唔到 program（要 effects[]、單一效果、或段陣列）"); }
    return list;
  }

  function compute(e) {
    const c = compile(e.program);
    const wave = [];
    for (let g = 0; g < c.total; g++) { wave.push(valueAt(c, g, 0, e.pixel_n)); }
    return { comp: c, wave: wave };
  }

  // ── 畫 ──────────────────────────────────────────────
  function drawStrip() {
    const cv = document.querySelector("#waveStrip");
    if (!cv || !S.cur) { return; }
    const ctx = cv.getContext("2d");
    const W = cv.width, H = cv.height;
    ctx.clearRect(0, 0, W, H);
    ctx.fillStyle = "#0b0d10"; ctx.fillRect(0, 0, W, H);
    if (!S.wave.length) { return; }
    const e = S.cur, n = e.pixel_n, cw = W / n;
    const base = ((Math.floor(S.step / e.speed) * e.step + e.offset) % S.comp.total
      + S.comp.total) % S.comp.total;
    for (let p = 0; p < n; p++) {
      const ph = ((base + p * e.spacing) % S.comp.total + S.comp.total) % S.comp.total;
      const t = valueAt(S.comp, ph, p, n) / 4095;
      ctx.fillStyle = "rgb(" + Math.round(255 * t) + "," + Math.round(190 * t) + "," +
        Math.round(120 * t) + ")";
      const x = e.reverse ? (n - 1 - p) : p;
      ctx.fillRect(Math.floor(x * cw) + 1, 10, Math.max(1, Math.floor(cw) - 2), H - 20);
    }
    ctx.strokeStyle = "rgba(255,255,255,.08)";
    for (let p = 8; p < n; p += 8) {
      const x = Math.floor((e.reverse ? (n - p) : p) * cw);
      ctx.beginPath(); ctx.moveTo(x, 6); ctx.lineTo(x, H - 6); ctx.stroke();
    }
  }

  function drawCurve() {
    const cv = document.querySelector("#waveCurve");
    if (!cv || !S.cur) { return; }
    const ctx = cv.getContext("2d");
    const W = cv.width, H = cv.height, pad = 30;
    ctx.clearRect(0, 0, W, H);
    ctx.fillStyle = "#0b0d10"; ctx.fillRect(0, 0, W, H);
    if (!S.wave.length) {
      ctx.fillStyle = "#8b96a5"; ctx.font = "14px ui-monospace";
      ctx.fillText("（冇 program）", pad, H / 2);
      return;
    }
    const w = S.wave, total = S.comp.total || 1;
    let vmax = 1;
    for (let i = 0; i < w.length; i++) { if (w[i] > vmax) { vmax = w[i]; } }
    ctx.font = "11px ui-monospace";
    for (let i = 0; i <= 4; i++) {
      const y = pad + (H - 2 * pad) * i / 4;
      ctx.strokeStyle = "rgba(255,255,255,.12)";
      ctx.beginPath(); ctx.moveTo(pad, y); ctx.lineTo(W - 8, y); ctx.stroke();
      ctx.fillStyle = "#8b96a5";
      ctx.fillText(String(Math.round(vmax * (4 - i) / 4)), 4, y + 4);
    }
    const xw = W - 8 - pad;
    ctx.strokeStyle = "#ffb35c"; ctx.lineWidth = 2; ctx.beginPath();
    for (let x = 0; x <= xw; x++) {
      const g = Math.min(total - 1, Math.floor(x * total / Math.max(1, xw)));
      const y = pad + (H - 2 * pad) * (1 - (w[g] || 0) / vmax);
      if (x === 0) { ctx.moveTo(pad, y); } else { ctx.lineTo(pad + x, y); }
    }
    ctx.stroke();
    ctx.setLineDash([4, 4]); ctx.strokeStyle = "rgba(255,255,255,.35)";
    S.comp.segs.forEach((sg) => {
      if (sg.end > 0 && sg.end < total) {
        const x = pad + xw * sg.end / total;
        ctx.beginPath(); ctx.moveTo(x, pad); ctx.lineTo(x, H - pad); ctx.stroke();
      }
    });
    ctx.setLineDash([]);
    const x = pad + xw * Math.min(total, S.step) / total;
    ctx.strokeStyle = "#5cc8ff"; ctx.beginPath();
    ctx.moveTo(x, pad); ctx.lineTo(x, H - pad); ctx.stroke();
  }

  function renderSegs() {
    const el = document.querySelector("#waveSegs");
    if (!el || !S.cur) { return; }
    const lines = [];
    let prev = 0;
    S.comp.segs.forEach((sg, i) => {
      lines.push((i + 1) + ". " + (S.cur.program[i].type || "keep") + "　" +
        (sg.end - prev) + " 步　" + sg.l_lim + ".." + (sg.l_range + sg.l_lim) +
        "　F=" + (S.cur.program[i].F == null ? "-" : S.cur.program[i].F));
      prev = sg.end;
    });
    el.textContent = lines.join("\n") || "（冇段）";
  }

  function renderAll() {
    const info = document.querySelector("#waveInfo");
    if (info && S.cur) {
      info.textContent = S.cur.name + " · " + S.cur.pixel_n + " px · total " +
        S.comp.total + " · spacing=" + S.cur.spacing + " speed=" + S.cur.speed;
    }
    drawStrip(); drawCurve(); renderSegs();
  }

  function recompute() {
    if (!S.cur) { return; }
    const c = compute(S.cur);
    S.comp = c.comp; S.wave = c.wave;
    if (S.step >= S.comp.total) { S.step = 0; }
  }

  function selectEffect(i) {
    if (!S.effects[i]) { return; }
    S.cur = S.effects[i];
    S.step = 0;
    recompute();
    renderAll();
    renderEditor();
  }

  // ── 段編輯器（改完即時預覽；唔重建輸入框，焦點唔會走）──
  function renderEditor() {
    const box = document.querySelector("#waveEditor");
    if (!box) { return; }
    if (!S.cur) { box.textContent = "—"; return; }
    const opts = (sel) => TOOLS.map((t) =>
      `<option value="${t}"${t === sel ? " selected" : ""}>${t}</option>`).join("");
    const rows = S.cur.program.map((sg, i) => {
      const val = (k, d) => Number.isInteger(sg[k]) ? sg[k] : d;
      const fields = Object.hasOwn(spatial, sg.type) ? spatial[sg.type] : null;
      const params = fields ? Object.entries(fields).map(([k, d]) =>
        `<label>${k}<input data-k="${k}" type="number" min="0" value="${val(k, d)}"></label>`).join("") : "";
      return `<tr data-i="${i}">
        <td>${i + 1}</td>
        <td><select data-k="type">${opts(sg.type || "keep")}</select></td>
        <td><input data-k="end_Time" type="number" value="${val("end_Time", 0)}"></td>
        <td><input data-k="l_max" type="number" value="${val("l_max", 4095)}"></td>
        <td><input data-k="l_lim" type="number" value="${val("l_lim", 0)}"></td>
        ${params ? `<td colspan="2">${params}</td>` :
          `<td><input data-k="F" type="number" value="${val("F", 1)}"></td>
           <td><input data-k="phi" type="number" value="${val("phi", 0)}"></td>`}
        <td><button class="btn sm danger" data-del="1" title="刪除段">✕</button></td>
      </tr>`;
    }).join("");
    box.innerHTML = `<table><thead><tr><th>#</th><th>type</th><th>end_Time</th>
      <th>l_max</th><th>l_lim</th><th title="tri_now 每段半周用 F=5，線性升用 phi=3072，降用 phi=1024">F</th><th>phi</th><th></th></tr></thead>
      <tbody>${rows}</tbody></table>`;
    box.querySelectorAll("tr[data-i]").forEach((tr) => {
      const i = parseInt(tr.dataset.i, 10);
      tr.querySelectorAll("[data-k]").forEach((el) => {
        el.oninput = () => {
          const k = el.dataset.k;
          const v = (k === "type") ? el.value : (parseInt(el.value, 10) || 0);
          S.cur.program[i][k] = v;
          if (k === "type") {
            Object.assign(S.cur.program[i], spatial[v] || {});
            renderEditor();
          }
          recompute(); renderAll();
        };
      });
      const del = tr.querySelector("[data-del]");
      if (del) {
        del.onclick = () => {
          S.cur.program.splice(i, 1);
          if (!S.cur.program.length) { S.cur.program.push({ type: "keep", end_Time: 20 }); }
          recompute(); renderAll(); renderEditor();
        };
      }
    });
  }

  function currentJson() {
    const e = { id: S.cur.id, name: S.cur.name, pixel_n: S.cur.pixel_n,
                program: S.cur.program, step: S.cur.step, spacing: S.cur.spacing,
                offset: S.cur.offset, speed: S.cur.speed, reverse: S.cur.reverse };
    if (S.doc && Array.isArray(S.doc.effects) && S.doc.effects.length === S.effects.length) {
      const idx = S.effects.indexOf(S.cur);
      const out = Object.assign({}, S.doc);
      out.effects = S.doc.effects.map((x, i) => (i === idx ? Object.assign({}, x, e) : x));
      return out;
    }
    return e;
  }

  function loadText(text, hintName) {
    const list = parseText(text);
    try {
      const doc = JSON.parse(text);
      S.doc = doc;
      S.single = !(doc && Array.isArray(doc.effects));
    } catch (_) { S.doc = null; S.single = true; }
    if (hintName && list.length === 1) { list[0].name = hintName; }
    S.effects = list;
    const sel = document.querySelector("#waveEffect");
    if (sel) {
      sel.innerHTML = "";
      list.forEach((e, i) => {
        const o = document.createElement("option");
        o.value = String(i);
        o.textContent = (e.id ? e.id + ". " : "") + e.name;
        sel.appendChild(o);
      });
      sel.value = "0";
      sel.onchange = () => selectEffect(parseInt(sel.value, 10));
    }
    selectEffect(0);
    return list.length;
  }

  // 由裝置路徑載入（IDE 跳轉、deep link 用）；成功會順手改 URL 方便 refresh
  async function loadFromPath(path, { updateUrl = true } = {}) {
    if (!path) { return false; }
    try {
      const r = await fetch("/api/file?path=" + encodeURIComponent(path));
      if (!r.ok) { throw new Error("HTTP " + r.status); }
      const text = await r.text();
      document.querySelector("#waveJson").value = text;
      S.sourcePath = path;
      loadText(text, path.split("/").pop());
      switchView("wave");
      if (updateUrl) {
        const want = "#wave?file=" + encodeURIComponent(path);
        if (location.hash !== want) { history.replaceState(null, "", want); }
      }
      toast("波形分析：" + path, "ok");
      return true;
    } catch (e) {
      toast("讀取失敗（未連線？）：" + e.message, "err", 6000);
      return false;
    }
  }

  function fileFromHash() {
    const h = location.hash || "";
    const q = h.indexOf("?");
    if (q < 0) { return ""; }
    const params = new URLSearchParams(h.slice(q + 1));
    return params.get("file") || "";
  }

  function tick() {
    if (!S.comp || !S.comp.total) { return; }
    S.step = (S.step + 1) % S.comp.total;
    drawStrip(); drawCurve();
  }

  function play(on) {
    if (S.timer) { clearInterval(S.timer); S.timer = null; }
    if (on) { S.timer = setInterval(tick, 20); }
    const b = document.querySelector("#btnWavePlay");
    if (b) { b.textContent = on ? "⏸ 暫停" : "▶ 播放"; }
  }

  function bindStory() {
    const byId = id => document.getElementById(id);
    const source = byId("storySource"), configs = byId("storyConfigs");
    if (!source || !configs) return;
    const summary = byId("storySummary"), colors = byId("storyColors");
    const save = byId("storySave"), output = byId("storyExport");
    let story, boards, revision = 0;
    const read = async file => JSON.parse(await file.text());
    source.onchange = configs.onchange = async () => {
      const token = ++revision;
      colors.replaceChildren();
      save.disabled = output.disabled = true;
      summary.textContent = "請選擇演出及各板設定。";
      if (!source.files.length) return;
      try {
        const [doc, list] = await Promise.all([read(source.files[0]), Promise.all(Array.from(configs.files, read))]);
        if (token !== revision) return;
        story = doc;
        boards = list.map(({slave_id, project, rgb_model, brightness, rgb}) =>
          ({slave_id, project, rgb_model, brightness, rgb: rgb.map(({slot, count}) => ({slot, count}))}));
        const labels = boards.map(b => "S" + b.slave_id + " " + b.rgb.map(lane => lane.slot + " × " + lane.count).join("、") + " · 亮度 " + b.brightness);
        const order = story.playlist?.map(entry => entry.key).join(" → ");
        const scope = story.scope === "rgb_probe" ? "局部試燈" : "";
        summary.textContent = [scope, story.storyKey, order, ...labels].filter(Boolean).join("　");
        const addColor = (name, object, key) => {
          if (!/^#[a-fA-F0-9]{6}$/.test(object[key])) return;
          const label = document.createElement("label"), input = document.createElement("input");
          input.type = "color";
          input.value = object[key];
          input.oninput = () => { object[key] = input.value; };
          label.append(name + " ", input);
          colors.append(label);
        };
        function edit(name, effect) {
          for (const [key, value] of Object.entries(effect.params || {})) {
            if (Array.isArray(value)) {
              value.forEach((v, i) => {
                if (typeof v === "string") addColor(name + " · " + key + "[" + i + "]", value, i);
              });
            } else if (typeof value === "string") addColor(name + " · " + key, effect.params, key);
          }
        }
        for (const [mode, item] of Object.entries(story.stories || {"": story})) {
          const prefix = mode ? mode + " · " : "";
          for (const [name, effect] of Object.entries(item.effects || {})) edit(prefix + name, effect);
          for (const track of item.tracks || []) {
            const lane = "S" + track.slaveId + " " + (track.output?.slot || track.output?.kind || "");
            track.clips.forEach((clip, i) => edit(prefix + lane + " · " + (i + 1), clip.effect));
          }
        }
        save.disabled = false;
        output.disabled = !boards.length;
      } catch (err) { if (token === revision) summary.textContent = err.message; }
    };
    function download(data, name) {
      const a = document.createElement("a");
      a.href = URL.createObjectURL(data);
      a.download = name;
      a.click();
      setTimeout(() => URL.revokeObjectURL(a.href), 10000);
    }
    save.onclick = () => download(new Blob([JSON.stringify(story, null, 2)], {type:"application/json"}), "story.json");
    output.onclick = async () => {
      const token = revision;
      output.disabled = true;
      try {
        const response = await fetch("/api/story/export", {method:"POST",
          headers:{"Content-Type":"application/json"}, body:JSON.stringify({story, configs:boards})});
        if (!response.ok) throw new Error((await response.json()).detail || response.statusText);
        const blob = await response.blob();
        if (token === revision) download(blob, "story.zip");
      } catch (err) { if (token === revision) summary.textContent = err.message; }
      finally { if (token === revision) output.disabled = false; }
    };
  }

  function bind() {
    bindStory();
    const parseBtn = document.querySelector("#btnWaveParse");
    if (parseBtn) {
      parseBtn.onclick = () => {
        try {
          const n = loadText(document.querySelector("#waveJson").value);
          toast("已載入 " + n + " 條效果", "ok");
          switchView("wave");
        } catch (e) { toast("解析失敗：" + e.message, "err"); }
      };
    }
    const playBtn = document.querySelector("#btnWavePlay");
    if (playBtn) { playBtn.onclick = () => play(!S.timer); }
    const zero = document.querySelector("#btnWaveZero");
    if (zero) { zero.onclick = () => { S.step = 0; drawStrip(); drawCurve(); }; }
    const openFile = document.querySelector("#btnWaveOpenFile");
    const fileInput = document.querySelector("#waveFile");
    if (openFile && fileInput) {
      openFile.onclick = () => fileInput.click();
      fileInput.onchange = () => {
        const f = fileInput.files && fileInput.files[0];
        if (!f) { return; }
        const rd = new FileReader();
        rd.onload = () => {
          document.querySelector("#waveJson").value = rd.result;
          try { loadText(rd.result, f.name); toast("已載入 " + f.name, "ok"); }
          catch (e) { toast("解析失敗：" + e.message, "err"); }
        };
        rd.readAsText(f);
      };
    }
    const readDev = document.querySelector("#btnWaveRead");
    if (readDev) {
      readDev.onclick = async () => {
        const path = (document.querySelector("#wavePath").value || "").trim();
        if (!path) { toast("請填裝置檔案路徑（例如 /pixel/effects/effects.json）", "warn"); return; }
        try {
          const r = await fetch("/api/file?path=" + encodeURIComponent(path));
          if (!r.ok) { throw new Error("HTTP " + r.status); }
          const text = await r.text();
          document.querySelector("#waveJson").value = text;
          loadText(text, path.split("/").pop());
          toast("已讀取 " + path, "ok");
        } catch (e) { toast("讀取失敗：" + e.message, "err"); }
      };
    }
    const addSeg = document.querySelector("#btnWaveAddSeg");
    if (addSeg) {
      addSeg.onclick = () => {
        if (!S.cur) { toast("先解析一條效果", "warn"); return; }
        const last = S.cur.program[S.cur.program.length - 1] || { end_Time: 0 };
        S.cur.program.push({ type: "math_now", F: 5, l_max: 4095, l_lim: 0, phi: 0,
                             end_Time: (parseInt(last.end_Time, 10) || 0) + 20 });
        recompute(); renderAll(); renderEditor();
      };
    }
    const copyBtn = document.querySelector("#btnWaveCopy");
    if (copyBtn) {
      copyBtn.onclick = async () => {
        if (!S.cur) { return; }
        const text = JSON.stringify(currentJson(), null, 2);
        try {
          await navigator.clipboard.writeText(text);
          toast("已複製 JSON（" + text.length + " B）", "ok");
        } catch (_) {
          document.querySelector("#waveJson").value = text;
          toast("剪貼簿不可用：已放返上面文字框", "warn");
        }
      };
    }
    const saveBtn = document.querySelector("#btnWaveSave");
    if (saveBtn) {
      saveBtn.onclick = async () => {
        if (!S.cur) { return; }
        const path = prompt("存到裝置哪個路徑？", S.sourcePath || "/pixel/effects/effects.json");
        if (!path) { return; }
        const body = JSON.stringify(currentJson(), null, 2);
        try {
          await api("/api/file?path=" + encodeURIComponent(path), {
            method: "PUT", headers: { "Content-Type": "application/json" }, body: body,
          });
          toast("已寫入 " + path + "（" + body.length + " B）", "ok");
          logLine("波形模擬器寫檔 " + path, "ok");
          if (typeof loadManifest === "function") { loadManifest({ quiet: true }); }
        } catch (e) { toast("寫入失敗：" + e.message, "err", 6000); }
      };
    }
    const listBtn = document.querySelector("#btnWaveListDev");
    if (listBtn) {
      listBtn.onclick = async () => {
        try {
          const j = await api("/api/manifest");
          const paths = Object.keys(j.data || {})
            .filter((p) => /\/pixel\/effects\/.*\.json$/.test(p)).sort();
          const sel = document.querySelector("#waveDevFiles");
          sel.innerHTML = paths.length ? "" :
            '<option value="">（裝置上冇 /pixel/effects/*.json）</option>';
          paths.forEach((p) => {
            const o = document.createElement("option");
            o.value = p; o.textContent = p;
            sel.appendChild(o);
          });
          sel.onchange = async () => {
            const pth = sel.value;
            if (!pth) { return; }
            try {
              const r = await fetch("/api/file?path=" + encodeURIComponent(pth));
              if (!r.ok) { throw new Error("HTTP " + r.status); }
              const text = await r.text();
              document.querySelector("#waveJson").value = text;
              S.sourcePath = pth;
              loadText(text, pth.split("/").pop());
              toast("已載入 " + pth, "ok");
            } catch (e) { toast("讀取失敗：" + e.message, "err"); }
          };
          toast("搵到 " + paths.length + " 個效果檔", "ok");
        } catch (e) { toast("列出失敗（未連線？）：" + e.message, "err"); }
      };
    }
    const devSel = document.querySelector("#waveDevFiles");
    if (devSel) { devSel.onchange = null; }

    // IDE 工具列：把目前編輯器內容送入波形模擬器
    const ideBtn = document.querySelector("#btnIdeWave");
    if (ideBtn) {
      ideBtn.onclick = async () => {
        const tab = state.ideTabs && state.ideTabs.find((t) => t.path === state.ideActive);
        if (tab && tab.path && tab.path.endsWith(".bin")) {
          toast("二進位檔唔可以模擬", "warn"); return;
        }
        // 有裝置路徑 → 直接由裝置讀（同 IDE 顯示一致，存檔亦預設返同一路徑）
        if (tab && tab.path) {
          const ok = await loadFromPath(tab.path);
          if (ok) { return; }
        }
        const cm = (typeof ideEnsureCM === "function") ? ideEnsureCM() : state.ideCM;
        const text = cm ? cm.getValue() : (tab ? tab.text : "");
        if (!text) { toast("IDE 未開啟檔案", "warn"); return; }
        document.querySelector("#waveJson").value = text;
        try { loadText(text, tab ? tab.path.split("/").pop() : "ide"); } catch (e) {
          toast("解析失敗：" + e.message, "err"); return;
        }
        switchView("wave");
      };
    }
  }

  document.addEventListener("DOMContentLoaded", () => setTimeout(() => {
    bind();
    const p = fileFromHash();
    if (p) { setTimeout(() => loadFromPath(p, { updateUrl: false }), 150); }
  }, 0));

  return { loadText: loadText, loadFromPath: loadFromPath, play: play, tick: tick,
           rawCompile: compile, rawValue: valueAt };
})();

document.addEventListener('DOMContentLoaded', () => {
  const select=document.getElementById('nce-picker');
  const link=document.getElementById('nce-picker-link');
  if(!select || !link) return;
  select.onchange=()=>{link.href='/api/story/probe/fx_'+select.value;};
  document.getElementById('nce-picker-open').parentElement.addEventListener('toggle', async e=>{
    if(!e.target.open || link.hasAttribute('href')) return;
    try {
      const response=await fetch('/api/story/picker');
      if(!response.ok) throw Error();
      const rows=await response.json();
      if(!rows.length) throw Error();
      select.replaceChildren(...rows.map(r=>new Option(r.id+' · '+r.label,r.id)));
      select.onchange();
      link.hidden=false;
    } catch {
      select.replaceChildren(new Option('載入失敗，請重新展開'));
    }
  });
});
