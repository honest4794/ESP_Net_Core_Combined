/* ESP WebMaster — NC 機器檔檢視器（.ncst／.ncc）
 *
 * 為什麼要另一個檢視器：`state.ncst`／`names.ncc` 係二進位，IDE 的 `decodeText()`
 * 見到二進位就改成「下載」。但呢啲檔正是最需要「睇一眼」的東西（cache 對唔對、
 * 邊個 key 有值、CRC 過唔過）。所以照 `85-container.js` 同一個模式做一個檢視器：
 * 唔下載、直接列表。
 *
 * 身份由檔頭 magic 決定（NCSTATE／NCSTORE／NCNAMES／NCLAYOUT），唔靠檔名 ——
 * 同 firmware loader 同一條規矩；所以同一個 `.ncst` 可能係快取亦可能係 DB。
 *
 * 依賴：`_el()`／`_kvTable()` 由 `85-container.js` 提供（同一頁、傳統 script）。
 */
"use strict";

// ── NC 機器檔（.ncst / .ncc）檢視 ─────────────────────────────
function isNcBinPath(path) {
  return /\.(ncst|ncc)$/i.test(String(path || ""));
}

async function fetchNcbin(path) {
  // no-store：呢個 viewer 係診斷用，唔好俾瀏覽器 HTTP cache 留住舊 parse 結果
  // （例如之前 effect_registry.ncst 被當 UI page records 嘅回應）。
  const r = await fetch(
    `/api/ncbin?path=${encodeURIComponent(path)}&_=${Date.now()}`,
    { cache: "no-store" });
  if (!r.ok) {
    let msg = `${r.status}`;
    try { const j = await r.json(); msg = JSON.stringify(j.detail ?? j); } catch (_) { /* */ }
    throw new Error(msg);
  }
  const j = await r.json();
  if (!j.ok) throw new Error(JSON.stringify(j));
  return j.data;
}

function _ncBinBadge(text, cls) {
  return _el("span", "ncm-badge" + (cls ? " " + cls : ""), text);
}

function _ncBinIssues(list, cls) {
  const ul = _el("ul", "ncm-issues");
  for (const it of list) {
    const li = _el("li", cls, it);
    ul.appendChild(li);
  }
  return ul;
}

// ── Effect capability registry：types＋參數 schema 專用版面 ─────────────
// c.registry = NCRED payload 解出嚟嘅 JSON；唔用通用 records 表（records 嘅
// value_text 太長、混在一起睇唔清楚）。
function _ncBinParamTable(params) {
  const wrap = _el("div", "ncm-tablewrap");
  const t = _el("table", "ncm-kv ncm-records");
  const hr = _el("tr");
  for (const h of ["參數 key", "type", "min", "max", "default", "必須"]) {
    hr.appendChild(_el("th", "", h));
  }
  t.appendChild(hr);
  for (const p of params || []) {
    const tr = _el("tr");
    tr.appendChild(_el("td", "mono", p.key ?? "—"));
    tr.appendChild(_el("td", "", p.type ?? "—"));
    tr.appendChild(_el("td", "mono", p.min ?? "—"));
    tr.appendChild(_el("td", "mono", p.max ?? "—"));
    tr.appendChild(_el("td", "mono",
      p.default === undefined
        ? (p.def === undefined ? "—" : String(p.def))
        : String(p.default)));
    tr.appendChild(_el("td", "", p.required ? "是" : "否"));
    t.appendChild(tr);
  }
  wrap.appendChild(t);
  return wrap;
}

function _ncBinRegistryCard(item, kind) {
  const card = _el("details");                 // 預設摺起：清單先睇得晒
  const tail = kind === "effect"
    ? `內建效果 type · ${item.source || "?"}`   // internal implementation tag only
    : `演算法／數值產生器 · ${item.result || "u12"}`;
  card.appendChild(_el("summary", "mono", `[${kind === "effect" ? "效果" : "算法"}] ${item.name || "?"} · ${tail}`));
  if (item.description) {
    card.appendChild(_el("p", "ncm-desc", item.description));
  }
  const ps = item.params || [];
  if (ps.length) {
    card.appendChild(_ncBinParamTable(ps));
  } else {
    card.appendChild(_el("p", "ncm-desc", "冇參數"));
  }
  return card;
}

function _ncBinRenderEffectRegistry(box, c) {
  const doc = c.registry || {};
  const effects = doc.effects || [];
  const gens = doc.value_generators || [];
  const assetsObj = doc.assets && typeof doc.assets === "object" ? doc.assets : {};
  const assets = Array.isArray(assetsObj.effects) ? assetsObj.effects : [];
  box.appendChild(_el("p", "ncm-desc",
    "開機掃描後更新嘅簡易說明書／cache。三類要分開睇：「已掃描效果 assets」＝你放喺 /pixel/effects 嘅 JSON／.nce 效果（實際可用）；" +
    "「內建效果 type」＝builtin_c 引擎實作；「演算法／數值產生器」＝program[] 用嘅 12-bit 值生成器（唔係效果）。"));
  const counts = _el("div", "ncm-head");
  counts.appendChild(_ncBinBadge(`已掃描效果 assets：${assets.length}`, "ok"));
  counts.appendChild(_ncBinBadge(`內建效果 types：${effects.length}`, "ok"));
  counts.appendChild(_ncBinBadge(`演算法／數值產生器：${gens.length}`, "ok"));
  counts.appendChild(_ncBinBadge(
    `NCRED ver ${c.header?.ver ?? "?"}・payload ${c.header?.payload_len ?? c.file?.size ?? "?"} B`));
  box.appendChild(counts);

  // ① 最先顯示已掃描 assets（用家最常搵嘅新效果）
  box.appendChild(_el("div", "ncm-label", `已掃描效果 assets（實際可用）· ${assets.length} 個`));
  box.appendChild(_el("p", "ncm-desc",
    "你上傳嘅效果就喺呢度：summary「[效果] 名稱 · 格式」；預設摺起，撳一下先展開 keys／params 表。"));
  for (const a of assets) {
    const card = _el("details");               // 預設摺起
    const px = a.pixel_n !== undefined ? a.pixel_n : a.px;
    const kind = String(a.kind || "?").toLowerCase();
    const kindLabel = kind === "nce" ? ".nce 外掛" : (kind === "json" ? "JSON effect" : a.kind || "?");
    const nps = Array.isArray(a.params) ? a.params.length : (Array.isArray(a.keys) ? a.keys.length : 0);
    const head = `[效果] ${a.name || "?"} · ${kindLabel}${a.ok === false ? " · 未就緒" : ""}` +
      (px !== undefined ? ` · ${px} values` : "") + (nps ? ` · ${nps} params` : "");
    card.appendChild(_el("summary", "mono", head));
    card.appendChild(_el("p", "ncm-desc",
      `效果名稱：${a.name || "?"}（.nce／JSON asset 名稱）`));
    const keys = Array.isArray(a.keys) ? a.keys : [];
    if (keys.length) {
      card.appendChild(_el("p", "ncm-desc", "keys: " + keys.join(", ")));
    }
    if (Array.isArray(a.program) && a.program.length) {
      card.appendChild(_el("pre", "ncm-desc", JSON.stringify(a.program, null, 2)));
    }
    const ps = a.params || [];
    if (ps.length) {
      card.appendChild(_ncBinParamTable(ps));
    } else {
      card.appendChild(_el("p", "ncm-desc", "（冇 params／未取得 .nce 自述）"));
    }
    box.appendChild(card);
  }

  // ② 內建 effect types（唔係掃描到嘅 asset）
  box.appendChild(_el("div", "ncm-label", `內建效果 types（builtin_c 引擎實作）· ${effects.length} 個`));
  box.appendChild(_el("p", "ncm-desc",
    "⚠ 呢啲唔係你掃描到嘅效果，係 firmware 內建 C engine descriptor（builtin_c）。" +
    "你嘅 .nce／JSON 效果請睇上面「已掃描效果 assets」。"));
  for (const e of effects) {
    box.appendChild(_ncBinRegistryCard(e, "effect"));
  }

  // ③ algorithms／value generators
  box.appendChild(_el("div", "ncm-label", `演算法／數值產生器（Value generators）· ${gens.length} 個`));
  box.appendChild(_el("p", "ncm-desc",
    "⚠ 演算法唔係效果：佢只係 program[].type 用嘅數值產生器，輸出一個 12-bit 值，唔會直接輸出燈效。"));
  for (const g of gens) {
    box.appendChild(_ncBinRegistryCard(g, "generator"));
  }
}

function ideRenderNcbin(c) {
  const box = $("#ideContainer");
  if (!box) return;
  box.innerHTML = "";
  if (!c) { box.appendChild(_el("p", "muted", "冇資料")); return; }

  // ── 頂部狀態 ──
  const head = _el("div", "ncm-head");
  head.appendChild(_ncBinBadge(c.valid ? "✓ 全部驗證通過" : "✗ 有問題",
                               c.valid ? "ok" : "bad"));
  head.appendChild(_ncBinBadge("magic: " + (c.magic || "?")));
  if (c.identity) head.appendChild(_ncBinBadge(c.identity));
  if (c.rebuildable === true) {
    head.appendChild(_ncBinBadge("可重建（cache）", ""));
  } else if (c.rebuildable === false) {
    head.appendChild(_ncBinBadge("權威（唔可重建）", "warn"));
  } else {
    head.appendChild(_ncBinBadge("重建性未知（未登記格式）", "warn"));
  }
  if (c.payload_crc_ok !== undefined) {
    head.appendChild(_ncBinBadge(c.payload_crc_ok ? "payload CRC ✓" : "payload CRC ✗",
                                 c.payload_crc_ok ? "ok" : "bad"));
  }
  if (c.hdr_crc_ok !== undefined) {
    head.appendChild(_ncBinBadge(c.hdr_crc_ok ? "header CRC ✓" : "header CRC ✗",
                                 c.hdr_crc_ok ? "ok" : "bad"));
  }
  head.appendChild(_el("span", "grow"));
  box.appendChild(head);

  const f = c.file || {};
  box.appendChild(_el("h2", "ncm-title", f.name || "（未知檔名）"));
  box.appendChild(_el("p", "ncm-desc",
    `${f.path || ""}　·　${fmtBytes(f.size || 0)}　·　sha256 ${String(f.sha256 || "").slice(0, 16)}…`));
  if (c.kind === "nccfg") {
    box.appendChild(_el("p", "ncm-desc",
      "cfg 開機快照：由 /config/*.json parse 後嘅 base struct snapshot；key／size／CRC 夾就開機直接讀。係派生 cache（唔係權威資料），改 config 或 state 後會重建。"));
  } else if (c.kind === "ncdict") {
    box.appendChild(_el("p", "ncm-desc",
      "統一 cache key 字典：keys.ncst；entry 指向 /cache/<payload> 嘅 .ncst 檔。字典自己唔入 manifest。"));
  } else if (c.kind === "ncred") {
    box.appendChild(_el("p", "ncm-desc",
      "UI registry 表示快取：page metadata（id／title／category／order…）嘅 compiled representation；來源係 /ui/pages 嘅 JSON。"));
  } else if (c.kind === "ncsched") {
    box.appendChild(_el("p", "ncm-desc",
      "schedule 排程快取：/schedule.json 嘅二進位版本（item 表＋已 pack 嘅完整 NC4 幀）；來源 JSON 改咗就重建。"));
  }

  const errs = c.errors || [];
  const warns = c.warnings || [];
  if (errs.length) {
    box.appendChild(_el("div", "ncm-label", `錯誤（${errs.length}）`));
    box.appendChild(_ncBinIssues(errs, "bad"));
  }
  if (warns.length) {
    box.appendChild(_el("div", "ncm-label", `注意（${warns.length}）`));
    box.appendChild(_ncBinIssues(warns, "warn"));
  }

  if (c.kind === "effect_registry") {
    _ncBinRenderEffectRegistry(box, c);
    return;
  }

  // ── 信封 ──
  const h = c.header || {};
  const isStore = c.kind === "ncstore";
  box.appendChild(_el("div", "ncm-label", "信封（header）"));
  const envRows = [
    ["ver", h.ver],
    ["header 長度", h.hdr_len ? `${h.hdr_len} B` : undefined],
    ["flags", h.flags],
  ];
  if (isStore) {
    // NCSTORE 借用 flags 做 generation：每次真正寫入 +1（用嚟睇有冇新寫過）。
    envRows.push(["generation（世代：flags = 每次寫入 +1）", h.generation]);
  } else if (h.n_files !== undefined) {
    envRows.push(["config 檔數（flags 低 8 bit）", h.n_files]);
  }
  if (h.key_all !== undefined) {
    envRows.push(["key_all（config 內容 hash）", h.key_all]);
    envRows.push(["key_hw_drv（hardware／driver hash）", h.key_hw_drv]);
    envRows.push(["payload_bytes", h.payload_bytes], ["total_bytes", h.total_bytes]);
  }
  if (h.n_items !== undefined) {
    envRows.push(["n_items", h.n_items]);
    envRows.push(["repeat（0=一次／-1=無限）", h.repeat]);
    envRows.push(["frames_len", h.frames_len]);
    envRows.push(["src_size", h.src_size], ["src_mtime", h.src_mtime]);
  } else if (h.src_size !== undefined) {
    envRows.push(["src_size（fingerprint）", h.src_size]);
    envRows.push(["src_mtime（count／mtime）", h.src_mtime]);
  }
  if (h.generation !== undefined && !isStore) {
    envRows.push(["generation（世代）", h.generation]);
  }
  if (h.hdr_crc !== undefined) envRows.push(["hdr_crc", h.hdr_crc]);
  if (h.records_crc !== undefined) envRows.push(["records_crc（records CRC）", h.records_crc]);
  if (h.updated_ms !== undefined && c.kind === "ncdict") {
    envRows.push(["updated_ms（uptime ms）", h.updated_ms]);
  }
  envRows.push(["count", h.count]);
  if (h.steps_sum !== undefined) {
    // NCMODES ver 2：每個 mode 一輪幾多步（時間 = 步數 × frame_interval_ms）
    envRows.push(["steps_sum（所有模式步數合計）", h.steps_sum]);
  }
  if (h.file_fp !== undefined) {
    envRows.push(["file_fp（檔案指紋：快路徑守門）", h.file_fp]);
  }
  if (h.src_hash !== undefined) {
    envRows.push(["src_hash（值集 CRC）", h.src_hash]);
  }
  envRows.push(["payload_len", h.payload_len]);
  if (h.records_crc === undefined) envRows.push(["payload_crc", h.payload_crc]);
  if (h.key !== undefined) envRows.push(["key（mode/map hash）", h.key]);
  if (h.naprog !== undefined) {
    envRows.push(["naprog / njobs / nruns / nvals",
                  `${h.naprog} / ${h.njobs} / ${h.nruns} / ${h.nvals}`]);
    envRows.push(["px", h.px]);
  }
  if (c.value_crc !== undefined) {
    // src_hash_ok === null：呢個格式冇 src_hash 可以對（例：NCSTORE）
    const verdict = c.src_hash_ok === null || c.src_hash_ok === undefined
      ? "（呢個格式冇 src_hash 可對）"
      : c.src_hash_ok ? "✓ 對得上" : "✗ 對唔上";
    envRows.push(["value_crc（重算）", `${c.value_crc}　${verdict}`]);
  }
  box.appendChild(_kvTable(envRows));

  // ── 統計 ──
  const st = c.stats || {};
  if (st.n) {
    box.appendChild(_el("div", "ncm-label", `記錄（${st.n} 筆）`));
    const parts = [];
    for (const [k, v] of Object.entries(st.by_type || {})) parts.push(`${k}×${v}`);
    if (parts.length) box.appendChild(_el("p", "ncm-desc", "型別：" + parts.join("　")));
    const up = [];
    for (const [k, v] of Object.entries(st.by_unit || {})) up.push(`${k}×${v}`);
    if (up.length) box.appendChild(_el("p", "ncm-desc", "unit：" + up.join("　")));
  }

  // ── 記錄表 ──
  const recs = c.records || [];
  if (recs.length) {
    const wrap = _el("div", "ncm-tablewrap");
    const t = _el("table", "ncm-kv ncm-records");
    // NCMODES ver 3 的 record 有 `maxF`（每次播放上限）＋ver 2 的 `steps`（一輪幾多步）。
    const hasMaxF = recs.some((r) => r.maxF !== undefined);
    const hasSteps = recs.some((r) => r.steps !== undefined);
    const cols = ["#", "type", "key", "名"];
    if (hasMaxF) cols.push("maxF");
    if (hasSteps) cols.push("步數");
    cols.push("unit", "值", "len");
    const thead = _el("tr");
    for (const col of cols) {
      thead.appendChild(_el("th", "", col));
    }
    t.appendChild(thead);
    for (const r of recs) {
      const tr = _el("tr");
      tr.appendChild(_el("td", "", r.n));
      tr.appendChild(_el("td", "", r.type_name));
      tr.appendChild(_el("td", "mono", r.key));
      tr.appendChild(_el("td", "mono", r.name || r.id_dec || "—"));
      if (hasMaxF) tr.appendChild(_el("td", "mono", r.maxF ?? "—"));
      if (hasSteps) tr.appendChild(_el("td", "mono", r.steps ?? "—"));
      tr.appendChild(_el("td", "", r.unit || "—"));
      const vtd = _el("td", "mono", r.value_text);
      if (r.value_note) vtd.title = r.value_note;
      tr.appendChild(vtd);
      tr.appendChild(_el("td", "", r.len));
      t.appendChild(tr);
    }
    wrap.appendChild(t);
    box.appendChild(wrap);
  } else if (c.kind === "nclayout") {
    box.appendChild(_el("p", "ncm-desc",
      "layout 係大 binary 表（aprog／job／runs），只解 header；payload 唔逐筆解。"));
  } else if (!errs.length) {
    box.appendChild(_el("p", "ncm-desc", "呢個檔有 0 筆記錄。"));
  }
}
