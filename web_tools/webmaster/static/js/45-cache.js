/* ESP WebMaster — 快取：NCDICT 字典（keys.ncst）＋ .ncst payload 管理
 *
 * 為什麼要一頁：Option A 之後所有 cache 檔都係 ID-addressed `.ncst`，由
 * `/cache/keys.ncst`（NCDICT v1）統一講「(kind, id) → payload＋屬性」。
 * 呢頁直接讀字典（唔經 manifest；keys.ncst 本身唔入 NCMANIF），做：
 *   · summary（by kind／state）＋ filter／search 表格（age 用 device uptime 計）；
 *   · entry 詳情（MODE attr[0..3] = name_id／mapping_id／assets_hash／layout_key）；
 *   · Refresh（GET）、Scan／Reconcile（0xF06F＋0x200B）、Verify（存在／大小／檔頭）、
 *     Delete（只准 LAYOUT dynamic payload；MODE 跟來源 JSON；刪 payload 後送 0xF06F）。
 *
 * 依賴：`api`／`$`／`state`／`toast`／`fmtBytes`／`fmtUptime`／`logLine`（00-core 等）。
 * 冇 build step；所有 selector 對應 index.html 的靜態 DOM。
 */
"use strict";

const CachePage = (function () {
  const S = {
    loaded: false,      // 有冇成功讀過（包括 ok:false 的字典缺失／損壞）
    loading: false,     // GET /api/cache 進行中
    busy: false,        // Scan／Verify／Delete 進行中
    data: null,         // GET /api/cache 原樣結果
    entries: [],
    dictionary: null,
    summary: null,
    issues: [],
    selected: null,     // {kind, id}
    uptimeMs: null,     // device uptime（由 /api/status?keys=sys 拿；age 用）
    verify: null,       // POST /api/cache/verify 結果
    error: null,        // 最近一次 GET /api/cache 的錯誤（非 null = 顯示讀取失敗）
  };

  const MODE_ATTR_LABELS = ["name_id", "mapping_id", "assets_hash", "layout_key"];
  const FLAG_CLASS = {
    predeclared: "warn", pinned: "warn", dynamic: "dyn", evictable: "dyn",
    authoritative: "led", index: "", derived: "",
  };

  // ── 小工具 ─────────────────────────────────────────────
  function el(tag, cls, text) {
    const n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text !== undefined && text !== null) n.textContent = String(text);
    return n;
  }

  function hex32(v) {
    const n = Number(v);
    if (!isFinite(n)) return "0x00000000";
    return "0x" + (n >>> 0).toString(16).padStart(8, "0");
  }

  function fmtAge(updatedMs) {
    if (updatedMs === null || updatedMs === undefined ||
        S.uptimeMs === null || S.uptimeMs === undefined) return "—";
    const age = Number(S.uptimeMs) - Number(updatedMs);
    if (!isFinite(age)) return "—";
    if (age < 0) return "reboot?";
    if (age < 1000) return Math.round(age) + " ms";
    const s = age / 1000;
    if (s < 60) return s.toFixed(1) + " s";
    const m = s / 60;
    if (m < 60) return m.toFixed(1) + " min";
    const h = m / 60;
    if (h < 24) return h.toFixed(1) + " h";
    return (h / 24).toFixed(1) + " d";
  }

  function chip(text, cls) {
    return el("span", "chip" + (cls ? " " + cls : ""), text);
  }

  function flagChips(entry) {
    const frag = document.createDocumentFragment();
    const names = entry.flag_names || [];
    if (!names.length) {
      frag.appendChild(el("span", "dim", "—"));
      return frag;
    }
    for (const name of names) {
      frag.appendChild(el("span", "cache-flag " + (FLAG_CLASS[name] || ""), name));
    }
    if (entry.unknown_flags) {
      frag.appendChild(el("span", "cache-flag warn", "0x" + Number(entry.unknown_flags).toString(16)));
    }
    return frag;
  }

  function stateChip(name) {
    const cls = name === "valid" ? "led" : (name === "stale" || name === "default") ? "amber" : "";
    return chip(name || "?", cls);
  }

  function kvTable(rows) {
    const t = el("table", "ncm-kv");
    for (const [k, v] of rows) {
      const tr = el("tr");
      tr.appendChild(el("th", "", k));
      const td = el("td", "", v === undefined || v === null || v === "" ? "—" : String(v));
      tr.appendChild(td);
      t.appendChild(tr);
    }
    return t;
  }

  function renderIssues(issues, container, emptyText) {
    container.innerHTML = "";
    if (!issues || !issues.length) {
      if (emptyText) {
        container.classList.remove("hidden");
        container.appendChild(el("p", "muted", emptyText));
      } else {
        container.classList.add("hidden");
      }
      return;
    }
    container.classList.remove("hidden");
    container.appendChild(el("div", "label", `Issues（${issues.length}）`));
    const ul = el("ul", "cache-issues");
    for (const it of issues) {
      const cls = it.level === "error" ? "bad" : it.level === "warn" ? "warn" : "info";
      ul.appendChild(el("li", cls, `${it.code || "issue"}：${it.msg || ""}`));
    }
    container.appendChild(ul);
  }

  // ── 標頭／summary ──────────────────────────────────────
  function setChip(text, cls) {
    const st = $("#cacheState");
    st.textContent = text;
    st.className = "chip" + (cls ? " " + cls : "");
  }

  function renderHeaderStatus() {
    if (!state.connected) { setChip("未連線"); return; }
    if (S.loading) { setChip("讀取中…", "amber"); return; }
    if (S.error) { setChip("讀取失敗", "amber"); return; }
    if (!S.loaded || !S.data) { setChip("未載入"); return; }
    if (S.data.ok) { setChip(`${S.entries.length} 項`, "led"); return; }
    setChip(S.data.detail && S.data.detail.kind === "not_found" ? "字典缺失" : "字典損壞", "amber");
  }

  function renderHint() {
    const hint = $("#cacheHint");
    hint.classList.remove("hidden");
    if (!state.connected) {
      hint.textContent = "未連線：先連裝置，再按 Refresh。";
      return;
    }
    if (!S.loaded || !S.data) {
      hint.textContent = "未載入：按 Refresh 讀 /cache/keys.ncst。";
      return;
    }
    const d = S.data;
    if (d.ok) {
      const dict = S.dictionary || {};
      hint.textContent =
        `NCDICT v${dict.ver} · count=${dict.count} · generation=${dict.generation} · ` +
        `CRC ${dict.crc_ok ? "✓" : "✗"} · updated_ms=${dict.updated_ms} · ` +
        `payload ${S.summary ? fmtBytes(S.summary.payload_bytes || 0) : "—"}；` +
        `刪除只准 dynamic／非 pinned（fixed 由 firmware 管）。`;
      return;
    }
    const msg = (d.detail && d.detail.msg) || "字典驗證失敗";
    hint.textContent = `${msg}${d.hint ? "　" + d.hint : ""}`;
  }

  function renderSummary() {
    const sum = S.summary || {};
    const dict = S.dictionary || {};
    $("#cacheTotal").textContent = S.summary ? String(sum.total ?? "—") : "—";
    $("#cachePayloadCount").textContent = S.summary ? String(sum.payload_count ?? "—") : "—";
    $("#cacheBytes").textContent = S.summary ? fmtBytes(sum.payload_bytes || 0) : "—";
    $("#cacheGen").textContent = dict.generation !== undefined && dict.generation !== null
      ? String(dict.generation) : "—";
    $("#cacheUpdated").textContent = dict.updated_ms !== undefined && dict.updated_ms !== null
      ? String(dict.updated_ms) : "—";
    $("#cacheUptime").textContent = (S.uptimeMs === null || S.uptimeMs === undefined)
      ? "—" : fmtUptime(S.uptimeMs / 1000);

    const kinds = $("#cacheKindSummary");
    kinds.innerHTML = "";
    const byKind = (sum && sum.by_kind) || {};
    const kindRows = Object.entries(byKind).filter(([, n]) => Number(n) > 0);
    if (!kindRows.length) {
      kinds.appendChild(el("span", "muted", S.loaded ? "（冇 entry）" : "—"));
    } else {
      for (const [name, count] of kindRows) {
        const item = el("div", "cfg-item");
        item.style.cursor = "pointer";
        item.title = `按此篩選 kind = ${name}`;
        item.appendChild(el("div", "k", name));
        item.appendChild(el("div", "v on", String(count)));
        item.onclick = () => {
          const sel = $("#cacheKindFilter");
          if (sel) { sel.value = name; renderRows(); }
        };
        kinds.appendChild(item);
      }
    }

    const states = $("#cacheStateSummary");
    states.innerHTML = "";
    const byState = (sum && sum.by_state) || {};
    const stateRows = Object.entries(byState);
    if (!stateRows.length) {
      states.appendChild(el("span", "muted", "—"));
    } else {
      for (const [name, count] of stateRows) {
        const item = el("div", "cfg-item");
        item.appendChild(el("div", "k", name));
        item.appendChild(el("div", "v" + (Number(count) > 0 ? " on" : " off"), String(count)));
        states.appendChild(item);
      }
    }
  }

  // ── filter ─────────────────────────────────────────────
  function fillSelect(sel, allLabel, values, current) {
    sel.innerHTML = "";
    const optAll = el("option", "", allLabel);
    optAll.value = "";
    sel.appendChild(optAll);
    for (const v of values) {
      const o = el("option", "", v);
      o.value = v;
      sel.appendChild(o);
    }
    sel.value = values.includes(current) ? current : "";
  }

  function buildFilterOptions() {
    const sum = S.summary || {};
    const byKind = sum.by_kind || {};
    const byOwner = sum.by_owner || {};
    const byState = sum.by_state || {};
    const kinds = Object.keys(byKind).filter((k) => Number(byKind[k]) > 0);
    const owners = Object.keys(byOwner).filter((k) => Number(byOwner[k]) > 0);
    const states = Object.keys(byState);
    fillSelect($("#cacheKindFilter"), "全部 kind", kinds, $("#cacheKindFilter").value);
    fillSelect($("#cacheStateFilter"), "全部 state", states, $("#cacheStateFilter").value);
    fillSelect($("#cacheOwnerFilter"), "全部 owner", owners, $("#cacheOwnerFilter").value);
  }

  function filteredEntries() {
    const kf = $("#cacheKindFilter").value;
    const sf = $("#cacheStateFilter").value;
    const of = $("#cacheOwnerFilter").value;
    const q = ($("#cacheSearch").value || "").trim().toLowerCase();
    return S.entries.filter((e) => {
      if (kf && e.kind_name !== kf) return false;
      if (sf && e.state_name !== sf) return false;
      if (of && e.owner_name !== of) return false;
      if (!q) return true;
      const hay = [
        e.kind_name, String(e.kind), String(e.id), "0x" + (Number(e.id) >>> 0).toString(16),
        e.payload, e.owner_name, e.state_name, (e.flag_names || []).join(" "),
        e.source_fp_hex, String(e.source_fp), e.payload_crc_hex,
        String(e.payload_size), String(e.payload_ver), String(e.gen),
        e.attrs_named ? JSON.stringify(e.attrs_named) : (e.attr || []).join(" "),
      ].join(" ").toLowerCase();
      return hay.includes(q);
    });
  }

  function selectedEntry() {
    if (!S.selected) return null;
    return S.entries.find((e) => e.kind === S.selected.kind && e.id === S.selected.id) || null;
  }

  function renderRows() {
    const body = $("#cacheRows");
    body.innerHTML = "";
    const rows = filteredEntries();
    $("#cacheFilterCount").textContent = S.loaded ? `${rows.length} / ${S.entries.length}` : "—";
    if (!S.entries.length) {
      const tr = el("tr");
      const td = el("td", "muted");
      td.colSpan = 11;
      let msg = "未載入";
      if (S.loaded) {
        if (S.data && S.data.detail && S.data.detail.kind === "not_found") {
          msg = "（字典唔存在：舊 firmware／cache 未 init — 可以試 Scan／Reconcile，或等 firmware 寫 keys.ncst）";
        } else if (S.data && S.data.ok === false) {
          msg = "（字典損壞 — 睇上面 issues）";
        } else {
          msg = "（冇 entries）";
        }
      }
      td.textContent = msg;
      tr.appendChild(td);
      body.appendChild(tr);
      return;
    }
    if (!rows.length) {
      const tr = el("tr");
      const td = el("td", "muted");
      td.colSpan = 11;
      td.textContent = "（冇符合篩選）";
      tr.appendChild(td);
      body.appendChild(tr);
      return;
    }
    for (const e of rows) {
      const tr = el("tr");
      if (S.selected && S.selected.kind === e.kind && S.selected.id === e.id) {
        tr.classList.add("selected");
      }
      tr.onclick = () => {
        S.selected = { kind: e.kind, id: e.id };
        renderRows();
        renderDetail();
      };
      tr.appendChild(el("td", "", e.kind_name));
      tr.appendChild(el("td", "num", String(e.id)));
      tr.appendChild(el("td", "", e.payload || "—"));
      tr.appendChild(el("td", "", e.owner_name));
      const tdFlags = el("td");
      tdFlags.appendChild(flagChips(e));
      tr.appendChild(tdFlags);
      const tdState = el("td");
      tdState.appendChild(stateChip(e.state_name));
      tr.appendChild(tdState);
      const tdSize = el("td", "num", fmtBytes(e.payload_size || 0));
      tdSize.title = `payload_size = ${e.payload_size ?? "—"} B`;
      tr.appendChild(tdSize);
      tr.appendChild(el("td", "mono", e.source_fp_hex || "—"));
      tr.appendChild(el("td", "num", String(e.payload_ver ?? "—")));
      tr.appendChild(el("td", "num", String(e.gen ?? "—")));
      const tdAge = el("td", "num", fmtAge(e.updated_ms));
      tdAge.title = `updated_ms=${e.updated_ms ?? "—"}（device uptime − updated_ms）`;
      tr.appendChild(tdAge);
      body.appendChild(tr);
    }
  }

  // ── detail ─────────────────────────────────────────────
  function relatedEntry(e) {
    if (e.kind_name === "mode" && e.attrs_named) {
      const key = Number(e.attrs_named.layout_key || 0);
      const layouts = S.entries.filter((x) => x.kind_name === "layout");
      return layouts.find((x) => key && Number(x.source_fp) === key)
        || layouts.find((x) => x.id === e.id) || null;
    }
    if (e.kind_name === "layout") {
      return S.entries.find((x) => x.kind_name === "mode" && x.id === e.id) || null;
    }
    return null;
  }

  function renderDetail() {
    const e = selectedEntry();
    const title = $("#cacheDetailTitle");
    const body = $("#cacheDetailBody");
    const dl = $("#cacheDownloadLink");
    const del = $("#btnCacheDelete");
    body.innerHTML = "";
    if (!e) {
      title.textContent = "未選擇";
      title.className = "chip";
      dl.classList.add("hidden");
      dl.removeAttribute("href");
      del.disabled = true;
      del.title = "只准 dynamic／非 pinned entry";
      body.appendChild(el("p", "muted", "揀上面一行睇 attrs／flags／payload。"));
      return;
    }
    title.textContent = `${e.kind_name} / ${e.id}`;
    title.className = "chip" + (e.deletable ? " led" : "");
    if (e.path && e.payload) {
      dl.href = `/api/file?path=${encodeURIComponent(e.path)}`;
      dl.download = e.payload;
      dl.title = `下載 ${e.path}`;
      dl.classList.remove("hidden");
    } else {
      dl.classList.add("hidden");
      dl.removeAttribute("href");
    }
    const dictOk = !S.data || S.data.ok !== false;
    const canDelete = !!e.deletable && dictOk;
    del.disabled = !canDelete;
    del.title = canDelete
      ? `刪除 ${e.kind_name}/${e.id}：刪 payload → 送 0xF06F 令 owner reconcile`
      : (e.removable ? "字典損壞／未驗證通過：唔可以喺呢度刪"
        : (e.kind_name === "mode" ? "MODE 跟來源 JSON，唔可以只刪字典 entry"
          : "fixed／pinned／非 dynamic 項唔可以喺呢度刪"));

    const rows = [
      ["kind", `${e.kind_name}（${e.kind}）`],
      ["id", `${e.id}（${hex32(e.id)}）`],
      ["state", `${e.state_name}（${e.state}）`],
      ["owner", `${e.owner_name}（${e.owner}）`],
      ["flags", `${(e.flag_names || []).join(", ") || "—"}（0x${Number(e.flags || 0).toString(16)}）`],
      ["payload", e.payload ? `${e.payload}　→　${e.path || "（路徑不安全！）"}` : "（冇 payload）"],
      ["payload_size", `${e.payload_size ?? 0} B`],
      ["payload_ver", e.payload_ver],
      ["payload_crc", e.payload_crc ? `${e.payload_crc_hex}（${e.payload_crc}）` : `${e.payload_crc_hex}（0＝未計）`],
      ["source_fp", `${e.source_fp_hex}（${e.source_fp}）`],
      ["gen", e.gen],
      ["built_us", e.built_us ? `${e.built_us} µs` : "—"],
      ["updated_ms", `${e.updated_ms}（age ${fmtAge(e.updated_ms)}）`],
    ];
    if (e.attrs_named) {
      for (const label of MODE_ATTR_LABELS) {
        const v = e.attrs_named[label];
        const text = (label === "assets_hash" || label === "layout_key")
          ? `${hex32(v)}（${v}）` : String(v);
        rows.push([`attr · ${label}`, text]);
      }
      rows.push(["註", "MODE：attr[0..3] = name_id／mapping_id／assets_hash／layout_key；source_fp = mode hash"]);
    } else {
      for (let i = 0; i < 4; i += 1) {
        const v = (e.attr || [])[i] ?? 0;
        rows.push([`attr[${i}]`, v ? `${v}（${hex32(v)}）` : "0"]);
      }
      if (e.kind_name === "layout") {
        rows.push(["註", "LAYOUT：id = mode_id；source_fp = layout content key；payload = layout_<mode_id:04x>.ncst"]);
      }
    }
    body.appendChild(kvTable(rows));

    const rel = relatedEntry(e);
    if (rel) {
      const row = el("div", "btn-row");
      row.style.marginTop = "8px";
      const btn = el("button", "btn sm ghost", `睇相關 ${rel.kind_name} / id=${rel.id}`);
      btn.onclick = () => {
        S.selected = { kind: rel.kind, id: rel.id };
        renderRows();
        renderDetail();
      };
      row.appendChild(btn);
      body.appendChild(row);
    }
    if (!e.removable) {
      body.appendChild(el("p", "muted",
        "呢個 entry 係 fixed／pinned／非 dynamic：唔可以喺 WebMaster 刪（firmware 自己管）。"));
    } else if (!dictOk) {
      body.appendChild(el("p", "muted",
        "字典損壞（CRC／格式唔對）：唔可以喺 WebMaster 刪，等 firmware 重建 keys.ncst 先。"));
    } else if (e.kind_name === "mode") {
      body.appendChild(el("p", "muted",
        "MODE entry 跟來源 /pixel/modes/<mode>.json；要移除請刪來源 mode JSON 再 reload（cleanup 會清 MODE／LAYOUT）。"));
    } else if (!e.payload) {
      body.appendChild(el("p", "muted", "呢個 entry 冇 payload，唔可以喺 WebMaster 刪。"));
    }
  }

  // ── verify 結果 ────────────────────────────────────────
  function clearVerify() {
    S.verify = null;
    const card = $("#cacheVerifyCard");
    if (card) card.classList.add("hidden");
    const sum = $("#cacheVerifySummary");
    if (sum) sum.innerHTML = "";
    const iss = $("#cacheVerifyIssues");
    if (iss) { iss.innerHTML = ""; iss.classList.add("hidden"); }
  }

  function renderVerify(res) {
    S.verify = res;
    const card = $("#cacheVerifyCard");
    card.classList.remove("hidden");
    const st = $("#cacheVerifyState");
    if (res.ok) {
      st.textContent = "✓ 冇 error";
      st.className = "chip led";
    } else {
      st.textContent = `✗ ${res.summary && res.summary.errors !== undefined ? res.summary.errors : "?"} error`;
      st.className = "chip amber";
    }
    const s = res.summary || {};
    const box = $("#cacheVerifySummary");
    box.innerHTML = "";
    const chips = [
      `entries ${s.entries ?? "—"}`,
      `payloads ${s.payloads ?? "—"}`,
      `missing ${s.missing ?? 0}`,
      `size mismatch ${s.size_mismatch ?? 0}`,
      `header ${s.header_issues ?? 0}`,
      `manifest ${s.manifest_issues ?? 0}`,
      `orphans ${s.orphans ?? 0}`,
      `legacy ${s.legacy ?? 0}`,
      `warnings ${s.warnings ?? 0}`,
      `manifest ${res.manifest && res.manifest.available ? `✓ ${res.manifest.count} 項` : "✗ 讀唔到"}`,
    ];
    for (const text of chips) box.appendChild(chip(text));
    if (res.detail && res.detail.msg) {
      box.appendChild(el("span", "muted", res.detail.msg));
    }
    renderIssues(res.issues || [], $("#cacheVerifyIssues"), "（冇問題）");
  }

  // ── 讀取 ───────────────────────────────────────────────
  async function fetchUptimeMs() {
    try {
      const j = await api("/api/status?keys=sys");
      const sys = (j.data && j.data.sys) || {};
      const sec = sys.up_s ?? sys.uptime ?? sys.up;
      if (sec === undefined || sec === null) return null;
      const n = Number(sec);
      return isFinite(n) ? n * 1000 : null;
    } catch (_) {
      return null;
    }
  }

  function renderAll() {
    S.entries = (S.data && S.data.entries) || [];
    S.dictionary = (S.data && S.data.dictionary) || null;
    S.summary = (S.data && S.data.summary) || null;
    S.issues = (S.data && S.data.issues) || [];
    if (S.selected && !S.entries.some((e) => e.kind === S.selected.kind && e.id === S.selected.id)) {
      S.selected = null;
    }
    renderHeaderStatus();
    renderHint();
    renderIssues(S.issues, $("#cacheIssues"));
    renderSummary();
    buildFilterOptions();
    renderRows();
    renderDetail();
  }

  function renderDisconnected() {
    S.loaded = false;
    S.loading = false;
    S.data = null;
    S.entries = [];
    S.dictionary = null;
    S.summary = null;
    S.issues = [];
    S.selected = null;
    S.uptimeMs = null;
    S.error = null;
    clearVerify();
    renderHeaderStatus();
    renderHint();
    renderIssues([], $("#cacheIssues"));
    renderSummary();
    buildFilterOptions();
    renderRows();
    renderDetail();
  }

  async function refresh(opts) {
    const quiet = !!(opts && opts.quiet);
    if (S.loading) return;
    if (!state.connected) {
      renderDisconnected();
      if (!quiet) {
        toast("未連線", "warn");
        logLine("Cache：未連線，唔讀字典", "warn");
      }
      return;
    }
    S.loading = true;
    S.error = null;
    setChip("讀取中…", "amber");
    try {
      const res = await api("/api/cache");
      S.data = res;
      S.loaded = true;
      S.uptimeMs = res.ok ? await fetchUptimeMs() : null;
      clearVerify();
      renderAll();
      if (!quiet) {
        if (res.ok) {
          toast(`字典已更新（${(res.entries || []).length} 項）`, "ok", 2500);
        } else {
          toast((res.detail && res.detail.msg) || "字典缺失／損壞", "warn", 5000);
        }
      }
    } catch (e) {
      S.loaded = true;
      S.error = String(e.message || e);
      S.issues = [{ level: "error", code: "fetch_failed", msg: `GET /api/cache 失敗：${e.message}` }];
      setChip("讀取失敗", "amber");
      const hint = $("#cacheHint");
      hint.textContent = `GET /api/cache 失敗：${e.message}`;
      hint.classList.remove("hidden");
      renderIssues(S.issues, $("#cacheIssues"));
      if (!quiet) toast(`讀取 cache 失敗：${e.message}`, "err", 6000);
      logLine(`Cache 讀取失敗：${e.message}`, "err");
    } finally {
      S.loading = false;
      if (!S.busy) renderHeaderStatus();
    }
  }

  // ── Scan／Reconcile ────────────────────────────────────
  async function scan() {
    if (S.busy || S.loading) return;
    if (!state.connected) { toast("未連線", "warn"); return; }
    S.busy = true;
    setChip("Scan 中…", "amber");
    try {
      const res = await api("/api/cache/scan", { method: "POST" });
      if (res.ok) {
        toast("已送 0xF06F＋0x200B；owner 背景 reconcile，稍後 Refresh", "ok", 5000);
        logLine(`Cache scan：reload=${res.reload && res.reload.reply_cmd || "?"} scan=${res.scan && res.scan.cmd || "?"}`, "ok");
      } else {
        toast(`Scan 部分失敗：${(res.detail && res.detail.msg) || "睇 log"}`, "warn", 7000);
        logLine(`Cache scan：ok=${res.ok} partial=${res.partial} sent=${JSON.stringify(res.sent || {})}`, "warn");
      }
      await new Promise((r) => setTimeout(r, 900));
    } catch (e) {
      toast(`Scan 失敗：${e.message}`, "err", 7000);
      logLine(`Cache scan 失敗：${e.message}`, "err");
    } finally {
      S.busy = false;
    }
    await refresh({ quiet: true });
  }

  // ── Verify ─────────────────────────────────────────────
  async function verify() {
    if (S.busy || S.loading) return;
    if (!state.connected) { toast("未連線", "warn"); return; }
    S.busy = true;
    setChip("驗證中…", "amber");
    try {
      const res = await api("/api/cache/verify", { method: "POST" });
      renderVerify(res);
      const s = res.summary || {};
      if (res.ok) {
        toast(`Verify 完成：冇 error（${s.warnings || 0} warning）`, "ok", 4000);
      } else {
        toast(`Verify 發現問題：${(res.detail && res.detail.msg) || "睇結果"}`, "warn", 7000);
      }
      logLine(`Cache verify：ok=${res.ok} errors=${s.errors ?? "?"} warnings=${s.warnings ?? "?"}`, res.ok ? "ok" : "warn");
    } catch (e) {
      toast(`Verify 失敗：${e.message}`, "err", 7000);
      logLine(`Cache verify 失敗：${e.message}`, "err");
    } finally {
      S.busy = false;
      renderHeaderStatus();
    }
  }

  // ── Delete ─────────────────────────────────────────────
  async function del() {
    if (S.busy || S.loading) return;
    if (!state.connected) { toast("未連線", "warn"); return; }
    const e = selectedEntry();
    if (!e) return;
    if (!e.deletable) {
      toast(e.kind_name === "mode"
        ? "MODE 跟來源 JSON，唔可以只刪字典 entry；請刪 /pixel/modes/<mode>.json"
        : "呢個 entry 唔可以刪（fixed／pinned／非 dynamic）", "warn");
      return;
    }
    const what = `payload /cache/${e.payload}`;
    const extra = "\n\nLAYOUT 係可重建 cache：paint 下次需要時會重新 build。";
    if (!confirm(`刪除 ${e.kind_name} / id=${e.id}？\n\n會刪 ${what}，再送 0xF06F（pixel reload）令 owner reconcile 字典 entry。${extra}`)) {
      return;
    }
    S.busy = true;
    setChip("刪除中…", "amber");
    try {
      const res = await api("/api/cache/delete", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ kind: e.kind, id: e.id }),
      });
      if (res.ok) {
        toast(`已刪除 ${e.kind_name}/${e.id}${res.payload && res.payload.deleted ? "（payload 已刪）" : ""}`, "ok", 4000);
        logLine(`Cache delete：${e.kind_name}/${e.id} payload=${(res.payload && res.payload.path) || "（冇）"} deleted=${!!(res.payload && res.payload.deleted)}`, "ok");
      } else {
        toast(`已處理 payload，但 0xF06F 未確認：${(res.detail && res.detail.msg) || ""}`, "warn", 7000);
        logLine(`Cache delete partial：${e.kind_name}/${e.id} ok=${res.ok}`, "warn");
      }
      S.selected = null;
      await new Promise((r) => setTimeout(r, 900));
    } catch (err) {
      toast(`刪除失敗：${err.message}`, "err", 7000);
      logLine(`Cache delete 失敗：${err.message}`, "err");
    } finally {
      S.busy = false;
    }
    await refresh({ quiet: true });
  }

  // ── bind ───────────────────────────────────────────────
  function bind() {
    const btn = (sel, fn) => { const n = $(sel); if (n) n.onclick = fn; };
    btn("#btnCacheRefresh", () => refresh());
    btn("#btnCacheScan", scan);
    btn("#btnCacheVerify", verify);
    btn("#btnCacheDelete", del);
    btn("#btnCacheVerifyClose", clearVerify);
    btn("#btnCacheClearFilter", () => {
      $("#cacheKindFilter").value = "";
      $("#cacheStateFilter").value = "";
      $("#cacheOwnerFilter").value = "";
      $("#cacheSearch").value = "";
      renderRows();
    });
    for (const sel of ["#cacheKindFilter", "#cacheStateFilter", "#cacheOwnerFilter"]) {
      const n = $(sel);
      if (n) n.onchange = renderRows;
    }
    const search = $("#cacheSearch");
    if (search) search.oninput = renderRows;
  }

  function onShow() {
    if (!state.connected) {
      renderDisconnected();
      return;
    }
    refresh({ quiet: true });
  }

  function onConn(ok) {
    if (!ok) { renderDisconnected(); return; }
    if (state.view === "cache") onShow();
  }

  document.addEventListener("DOMContentLoaded", () => setTimeout(bind, 0));

  return { onShow: onShow, onConn: onConn, refresh: refresh, scan: scan, verify: verify };
})();
