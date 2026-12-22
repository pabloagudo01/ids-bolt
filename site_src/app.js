"use strict";
// ---------------------- SINGLE CONFIGURATION BLOCK ----------------------
// Edit launch.config.json and run `python3 tools/build_site.py` to rebuild.
const LAUNCH_CONFIG = Object.freeze({
  contactEmail: "@@EMAIL@@",
  repoUrl: "@@REPO@@",
  siteUrl: "@@SITE@@",
  proUrl: "@@PRO_URL_JS@@",
  issuesUrl: "@@ISSUES@@",
  version: "@@VERSION@@"
});
// -----------------------------------------------------------------------

(function applyConfig() {
  const setHref = (id, url) => { const e = document.getElementById(id); if (e) e.href = url; };
  setHref("repoNav", LAUNCH_CONFIG.repoUrl);
  setHref("repoLinkFoot", LAUNCH_CONFIG.repoUrl);
  setHref("issuesLink", LAUNCH_CONFIG.issuesUrl);
  setHref("proCta", LAUNCH_CONFIG.proUrl);
  // No personal email is exposed: the Pro/team CTA is a prefilled public GitHub issue.
  if (typeof window.IDSBOLT_WASM_B64 === "string") {
    const offline = document.getElementById("offlineLink");
    if (offline) offline.hidden = true;
  }
})();

const OVER_LIMIT_MB = 200;
const OVER_LIMIT_BYTES = OVER_LIMIT_MB * 1024 * 1024;

function b64ToBytes(b64) {
  const bin = atob(b64);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

// Minimal WASI shim: the engine is stdlib C++ compiled for wasm32-wasip1. It never opens
// files here (inputs are passed as buffers), only stdio and process init are needed.
function makeWasiImports(getMem) {
  const dv = () => new DataView(getMem().buffer);
  return {
    wasi_snapshot_preview1: {
      args_sizes_get: (a, b) => { dv().setUint32(a, 0, true); dv().setUint32(b, 0, true); return 0; },
      args_get: () => 0,
      environ_sizes_get: (a, b) => { dv().setUint32(a, 0, true); dv().setUint32(b, 0, true); return 0; },
      environ_get: () => 0,
      fd_close: () => 0,
      fd_prestat_get: () => 8,
      fd_prestat_dir_name: () => 8,
      fd_seek: () => 8,
      fd_write: (fd, iovs, n, nwritten) => {
        const m = new Uint8Array(getMem().buffer);
        const d = new DataView(getMem().buffer);
        let total = 0;
        for (let i = 0; i < n; i++) {
          const p = d.getUint32(iovs + i * 8, true), l = d.getUint32(iovs + i * 8 + 4, true);
          if (fd === 2 && total < 4096) {
            const take = Math.min(l, 4096 - total);
            lastStderr += new TextDecoder().decode(m.subarray(p, p + take));
          }
          total += l;
        }
        d.setUint32(nwritten, total, true);
        return 0;
      },
      poll_oneoff: () => 52,
      proc_exit: (code) => { throw new Error("WASI proc_exit(" + code + ")"); }
    }
  };
}
let lastStderr = "";
let enginePromise = null;

async function loadEngine() {
  if (enginePromise) return enginePromise;
  enginePromise = (async () => {
    let bytes;
    if (typeof window.IDSBOLT_WASM_B64 === "string") {
      bytes = b64ToBytes(window.IDSBOLT_WASM_B64);
    } else {
      const res = await fetch("idsbolt_api.wasm", { cache: "force-cache" });
      if (!res.ok) throw new Error("Could not load idsbolt_api.wasm (HTTP " + res.status + ")");
      bytes = new Uint8Array(await res.arrayBuffer());
    }
    const module = await WebAssembly.compile(bytes);
    let memory = null;
    const instance = await WebAssembly.instantiate(module, makeWasiImports(() => memory));
    memory = instance.exports.memory;
    instance.exports._initialize();
    if (instance.exports.idsbolt_abi_version() !== 2) throw new Error("Unexpected IDS-Bolt WASM ABI (expected 2)");
    return { exports: instance.exports, memory: instance.exports.memory, wasmBytes: bytes.length };
  })();
  return enginePromise;
}

// Runs the engine on in-memory buffers. `maxFailures`: 0 = unlimited. `allowOversize`
// disables the 200 MB in-memory guard only after the browser warning is confirmed.
async function runCheck(ifcBytes, idsBytes, ifcLabel, idsLabel, maxFailures, allowOversize) {
  const eng = await loadEngine();
  const x = eng.exports;
  const mem = () => new DataView(x.memory.buffer);
  const enc = new TextEncoder();
  x.idsbolt_wasm_set_max_failures(maxFailures >>> 0);
  x.idsbolt_wasm_set_max_file_mb(allowOversize ? 0 : OVER_LIMIT_MB);
  const ifcPtr = x.malloc(Math.max(1, ifcBytes.length));
  const idsPtr = x.malloc(Math.max(1, idsBytes.length));
  new Uint8Array(x.memory.buffer).set(ifcBytes, ifcPtr);
  new Uint8Array(x.memory.buffer).set(idsBytes, idsPtr);
  const lab1 = enc.encode(ifcLabel + "\0"), lab2 = enc.encode(idsLabel + "\0");
  const l1 = x.malloc(lab1.length), l2 = x.malloc(lab2.length);
  new Uint8Array(x.memory.buffer).set(lab1, l1);
  new Uint8Array(x.memory.buffer).set(lab2, l2);
  const stats = x.malloc(16), outLenPtr = x.malloc(4);
  let outCap = 4 * 1024 * 1024;
  let outPtr = x.malloc(outCap);
  lastStderr = "";
  const t0 = performance.now();
  let rc = x.idsbolt_wasm_check(l1, ifcPtr, ifcBytes.length, l2, idsPtr, idsBytes.length, outPtr, outCap, outLenPtr, stats, stats + 4, stats + 8, stats + 12);
  let outLen = mem().getUint32(outLenPtr, true);
  if (outLen > outCap) {  // large full export: retry once with an exact-size buffer
    x.free(outPtr);
    outCap = outLen;
    outPtr = x.malloc(outCap);
    rc = x.idsbolt_wasm_check(l1, ifcPtr, ifcBytes.length, l2, idsPtr, idsBytes.length, outPtr, outCap, outLenPtr, stats, stats + 4, stats + 8, stats + 12);
    outLen = mem().getUint32(outLenPtr, true);
  }
  const ms = performance.now() - t0;
  const text = new TextDecoder().decode(new Uint8Array(x.memory.buffer, outPtr, outLen));
  const res = {
    rc, ms, text,
    entities: mem().getUint32(stats, true), specsTotal: mem().getUint32(stats + 4, true),
    specsPassed: mem().getUint32(stats + 8, true), specsFailed: mem().getUint32(stats + 12, true)
  };
  x.free(ifcPtr); x.free(idsPtr); x.free(l1); x.free(l2); x.free(stats); x.free(outLenPtr); x.free(outPtr);
  return res;
}

// ------------------------------- UI -------------------------------
const $ = (id) => document.getElementById(id);
let ifcFile = null, idsFile = null, lastRun = null;

function fmtBytes(n) {
  if (n >= 1048576) return (n / 1048576).toFixed(2) + " MB";
  if (n >= 1024) return (n / 1024).toFixed(1) + " KB";
  return n + " B";
}
function setStatus(msg, isErr) { const s = $("status"); s.textContent = msg || ""; s.className = isErr ? "err" : ""; }
function updateSizeWarn() {
  const w = $("sizeWarn");
  if (ifcFile && ifcFile.size > OVER_LIMIT_BYTES) {
    w.textContent = "Warning: this IFC file is " + fmtBytes(ifcFile.size) + ", above the " + OVER_LIMIT_MB +
      " MB safety limit. Validation runs entirely in memory with no file-size guard and may crash or exhaust this tab's memory. Click “Validate locally” to confirm, or choose a smaller file.";
    w.hidden = false;
  } else {
    w.textContent = ""; w.hidden = true;
  }
}
function updateButtons() { $("runBtn").disabled = !(ifcFile && idsFile); }
function setFiles(ifc, ids) {
  ifcFile = ifc; idsFile = ids;
  $("ifcName").textContent = ifc ? ifc.name : "Drop a .ifc file here or click";
  $("ifcMeta").textContent = ifc ? fmtBytes(ifc.size) : "STEP / ISO 10303-21 · IFC2X3 / IFC4 / IFC4X3";
  $("idsName").textContent = ids ? ids.name : "Drop a .ids file here or click";
  $("idsMeta").textContent = ids ? fmtBytes(ids.size) : "buildingSMART IDS 1.0 XML";
  $("dropIfc").classList.toggle("filled", !!ifc);
  $("dropIds").classList.toggle("filled", !!ids);
  updateSizeWarn();
  updateButtons();
}
function wireDrop(zoneId, inputId, which) {
  const zone = $(zoneId), input = $(inputId);
  zone.addEventListener("click", () => input.click());
  zone.addEventListener("keydown", (e) => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); input.click(); } });
  input.addEventListener("change", () => { if (input.files[0]) acceptFile(which, input.files[0]); });
  zone.addEventListener("dragover", (e) => { e.preventDefault(); zone.classList.add("over"); });
  zone.addEventListener("dragleave", () => zone.classList.remove("over"));
  zone.addEventListener("drop", (e) => {
    e.preventDefault(); zone.classList.remove("over");
    const f = e.dataTransfer && e.dataTransfer.files && e.dataTransfer.files[0];
    if (f) acceptFile(which, f);
  });
}
function acceptFile(which, file) {
  if (which === "ifc") setFiles(file, idsFile); else setFiles(ifcFile, file);
  setStatus("Ready: " + file.name + " — click “Validate locally”.", false);
}
function blobFile(name, b64, type) { return new File([b64ToBytes(b64)], name, { type: type }); }

wireDrop("dropIfc", "ifcInput", "ifc");
wireDrop("dropIds", "idsInput", "ids");

$("samplePass").addEventListener("click", async () => {
  setFiles(blobFile(SAMPLES.pass.ifcName, SAMPLES.pass.ifc, "application/octet-stream"),
           blobFile(SAMPLES.pass.idsName, SAMPLES.pass.ids, "application/xml"));
  await runValidation();
});
$("sampleFail").addEventListener("click", async () => {
  setFiles(blobFile(SAMPLES.fail.ifcName, SAMPLES.fail.ifc, "application/octet-stream"),
           blobFile(SAMPLES.fail.idsName, SAMPLES.fail.ids, "application/xml"));
  await runValidation();
});
$("resetBtn").addEventListener("click", () => {
  setFiles(null, null); $("results").textContent = ""; setStatus("", false);
  $("ifcInput").value = ""; $("idsInput").value = "";
  lastRun = null;
});

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined && text !== null) e.textContent = text;
  return e;
}

function baseName(name) { return (name || "model").replace(/\.[^.]+$/, "") || "model"; }

function exportButtonsHtmlDisabled() { return true; }

function renderResult(res, ifcName, idsName) {
  const root = $("results");
  root.textContent = "";
  if (res.rc === 2) {
    lastRun = null;
    const box = el("div", "summary");
    box.appendChild(el("span", "badge fail", "INPUT ERROR"));
    const d = el("div");
    d.appendChild(el("div", "", res.text || lastStderr || "Unknown error"));
    box.appendChild(d);
    root.appendChild(box);
    return;
  }
  let doc;
  try { doc = JSON.parse(res.text); } catch (e) {
    setStatus("Internal error: engine produced invalid JSON (" + e.message + ")", true);
    return;
  }
  lastRun.displayDoc = doc;
  lastRun.displayRes = res;

  const sum = el("div", "summary");
  sum.appendChild(el("span", "badge " + (doc.passed ? "pass" : "fail"), doc.passed ? "PASS" : "FAIL"));
  const stats = el("div", "stats");
  const addStat = (k, v) => { const s = el("div", "stat"); s.appendChild(el("div", "k", k)); s.appendChild(el("div", "v", v)); stats.appendChild(s); };
  addStat("Validated in", res.ms.toFixed(1) + " ms");
  addStat("IFC schema", doc.schema || "?");
  addStat("Entities", Number(doc.entities).toLocaleString("en-US"));
  addStat("Specifications", doc.summary.passed + " / " + doc.summary.specifications + " passed");
  addStat("Total failures", Number(doc.total_failures).toLocaleString("en-US"));
  sum.appendChild(stats);
  root.appendChild(sum);

  const exports = el("div", "exports");
  const mkBtn = (id, text) => { const b = el("button", "", text); b.id = id; b.type = "button"; return b; };
  const csvBtn = mkBtn("csvBtn", "Download CSV");
  const htmlBtn = mkBtn("htmlBtn", "Download HTML Report");
  const jsonBtn = mkBtn("jsonBtn", "Download JSON");
  exports.appendChild(csvBtn); exports.appendChild(htmlBtn); exports.appendChild(jsonBtn);
  exports.appendChild(el("span", "hint", "Exports re-run locally with limit 0 (all failures) and keep GUID, #STEP id, IFC type, facet and reason."));
  root.appendChild(exports);
  csvBtn.addEventListener("click", () => downloadExport("csv"));
  htmlBtn.addEventListener("click", () => downloadExport("html"));
  jsonBtn.addEventListener("click", () => downloadExport("json"));

  if (doc.returned_failures < doc.total_failures) {
    root.appendChild(el("div", "notice",
      "Display limited to the first " + doc.returned_failures + " of " + doc.total_failures +
      " failures (limit " + doc.failure_limit + "). Downloads always include all failures; choose “All (0)” in the failure detail limit to see them all on screen too."));
  }

  root.appendChild(el("h3", "", "Specifications"));
  const tw = el("div", "tablewrap");
  const table = el("table");
  const thead = el("thead"); const hr = el("tr");
  ["#", "Specification", "Result", "Applicable", "Failed entities", "Failures recorded"].forEach((h, i) => {
    hr.appendChild(el("th", i >= 3 ? "num" : "", h));
  });
  thead.appendChild(hr); table.appendChild(thead);
  const tb = el("tbody");
  (doc.specifications || []).forEach((s, i) => {
    const tr = el("tr");
    tr.appendChild(el("td", "num", String(i + 1)));
    const tdName = el("td");
    tdName.appendChild(el("div", "", s.name || "(unnamed specification)"));
    if (s.identifier) tdName.appendChild(el("div", "small muted", "id: " + s.identifier));
    if (s.invalid) tdName.appendChild(el("div", "small", "invalid IDS"));
    tr.appendChild(tdName);
    const tdRes = el("td"); tdRes.appendChild(el("span", "chip " + (s.passed ? "pass" : "fail"), s.passed ? "PASS" : "FAIL")); tr.appendChild(tdRes);
    tr.appendChild(el("td", "num", String(s.applicable)));
    tr.appendChild(el("td", "num", String(s.failed)));
    tr.appendChild(el("td", "num", String(s.total_failures)));
    tb.appendChild(tr);
  });
  table.appendChild(tb); tw.appendChild(table); root.appendChild(tw);

  const head = el("div", "tablehead");
  head.appendChild(el("h3", "", "Failures (" + doc.returned_failures + " shown)"));
  const searchWrap = el("label", "search", "Filter ");
  const search = document.createElement("input");
  search.id = "failSearch"; search.type = "search"; search.placeholder = "GUID, #STEP id, IFC type, spec, reason…";
  searchWrap.appendChild(search);
  head.appendChild(searchWrap);
  root.appendChild(head);

  const ftw = el("div", "tablewrap"); ftw.id = "failTableWrap";
  const ftable = el("table"); ftable.id = "failTable";
  const fthead = el("thead"); const fhr = el("tr");
  ["Specification", "GlobalId", "#STEP ID", "IFC type", "Facet", "Reason"].forEach((h) => fhr.appendChild(el("th", "", h)));
  fthead.appendChild(fhr); ftable.appendChild(fthead);
  const ftb = el("tbody"); ftb.id = "failTableBody";
  let rowCount = 0;
  (doc.specifications || []).forEach((s) => {
    (s.failures || []).forEach((f) => {
      rowCount++;
      const tr = el("tr"); tr.className = "fail-row";
      const guid = f.guid || "";
      const stepId = f.step_id ? "#" + f.step_id : "";
      const ifcType = f.ifc_type || "";
      const facet = f.facet || "";
      const reason = f.message || "";
      const specName = s.name || "(unnamed specification)";
      tr.dataset.search = [specName, guid, stepId, ifcType, facet, reason].join(" ").toLowerCase();
      tr.appendChild(el("td", "", specName));
      const tdGuid = el("td"); const codeGuid = el("code", "guid", guid || "—"); tdGuid.appendChild(codeGuid); tr.appendChild(tdGuid);
      tr.appendChild(el("td", "num mono", stepId || "—"));
      tr.appendChild(el("td", "", ifcType || "—"));
      tr.appendChild(el("td", "", facet || "—"));
      tr.appendChild(el("td", "", reason));
      ftb.appendChild(tr);
    });
  });
  ftable.appendChild(ftb); ftw.appendChild(ftable); root.appendChild(ftw);
  if (rowCount === 0) root.appendChild(el("p", "muted small", "No failures returned."));
  const count = el("div", "small muted", "Showing " + rowCount + " of " + doc.returned_failures + " returned failures (search filters the table).");
  count.id = "failCount";
  root.appendChild(count);
  search.addEventListener("input", () => {
    const q = search.value.trim().toLowerCase();
    let visible = 0;
    ftb.querySelectorAll("tr.fail-row").forEach((tr) => {
      const hit = !q || tr.dataset.search.includes(q);
      tr.hidden = !hit;
      if (hit) visible++;
    });
    count.textContent = "Showing " + visible + " of " + rowCount + " rows (search filter active).";
  });
  root.appendChild(el("div", "foot",
    "Files: " + ifcName + " + " + idsName + " · processed locally in this tab · " + fmtBytes(res.text.length) + " JSON report received from the engine."));
}

$("runBtn").addEventListener("click", runValidation);

async function runValidation() {
  if (!ifcFile || !idsFile) return;
  let allowOversize = false;
  if (ifcFile.size > OVER_LIMIT_BYTES) {
    updateSizeWarn();
    const ok = window.confirm("This IFC file is " + fmtBytes(ifcFile.size) + ", above the " + OVER_LIMIT_MB +
      " MB safety limit. Validation runs entirely in memory and may crash or exhaust the tab. Continue anyway?");
    if (!ok) {
      setStatus("Validation cancelled: file exceeds the " + OVER_LIMIT_MB + " MB browser safety limit.", true);
      return;
    }
    allowOversize = true;
  }
  const btn = $("runBtn");
  btn.disabled = true;
  $("results").textContent = "";
  lastRun = null;
  setStatus("Loading WebAssembly engine…", false);
  try {
    const eng = await loadEngine();
    $("wasmSize").textContent = fmtBytes(eng.wasmBytes);
    setStatus("Reading files into memory…", false);
    const [ifcBuf, idsBuf] = await Promise.all([ifcFile.arrayBuffer(), idsFile.arrayBuffer()]);
    const ifcBytes = new Uint8Array(ifcBuf), idsBytes = new Uint8Array(idsBuf);
    const displayLimit = parseInt($("limitSel").value, 10) || 0;
    lastRun = {
      ifcBytes, idsBytes, ifcName: ifcFile.name, idsName: idsFile.name,
      allowOversize, displayLimit, displayDoc: null, displayRes: null, fullDoc: null, fullRes: null
    };
    setStatus("Validating locally — " + fmtBytes(ifcBuf.byteLength) + " IFC against " + idsFile.name + "…", false);
    await new Promise((r) => requestAnimationFrame(() => setTimeout(r, 0)));
    const res = await runCheck(ifcBytes, idsBytes, ifcFile.name, idsFile.name, displayLimit, allowOversize);
    if (res.rc === 2) {
      renderResult(res, ifcFile.name, idsFile.name);
      setStatus("Input rejected: " + (res.text || lastStderr), true);
    } else {
      renderResult(res, ifcFile.name, idsFile.name);
      setStatus("Done — validated locally in " + res.ms.toFixed(1) + " ms. Nothing was uploaded.", false);
    }
  } catch (err) {
    lastRun = null;
    setStatus("Error: " + (err && err.message ? err.message : String(err)), true);
  } finally {
    btn.disabled = false;
  }
}

async function ensureFullDoc() {
  if (!lastRun) throw new Error("Run a validation first.");
  if (lastRun.fullDoc) return lastRun.fullDoc;
  setStatus("Preparing complete export (limit 0 — all failures) locally…", false);
  await new Promise((r) => requestAnimationFrame(() => setTimeout(r, 0)));
  const res = await runCheck(lastRun.ifcBytes, lastRun.idsBytes, lastRun.ifcName, lastRun.idsName, 0, lastRun.allowOversize);
  if (res.rc === 2) throw new Error(res.text || lastStderr || "Export failed");
  const doc = JSON.parse(res.text);
  lastRun.fullDoc = doc;
  lastRun.fullRes = res;
  setStatus("Complete export ready — all " + doc.returned_failures + " failures included. Nothing was uploaded.", false);
  return doc;
}

function csvCell(value) {
  const s = value === null || value === undefined ? "" : String(value);
  return /[",\r\n]/.test(s) ? '"' + s.replace(/"/g, '""') + '"' : s;
}
function makeCsv(doc) {
  const lines = ["spec_name,status,guid,step_id,ifc_type,facet,message"];
  (doc.specifications || []).forEach((s) => {
    const name = s.name || "(unnamed specification)";
    if (s.passed) {
      lines.push([name, "PASS", "", "", "", "", ""].map(csvCell).join(","));
    } else if (s.failures && s.failures.length) {
      s.failures.forEach((f) => {
        lines.push([name, "FAIL", f.guid || "", f.step_id || "", f.ifc_type || "", f.facet || "", f.message || ""].map(csvCell).join(","));
      });
    } else {
      lines.push([name, "FAIL", "", "", "", "", ""].map(csvCell).join(","));
    }
  });
  return lines.join("\r\n") + "\r\n";
}

function escHtml(value) {
  return String(value === null || value === undefined ? "" : value)
    .replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;").replace(/'/g, "&#39;");
}

function makeHtmlReport(doc, run, generatedAt) {
  const passed = doc.summary.passed, total = doc.summary.specifications;
  const badgeCls = doc.passed ? "pass" : "fail";
  let specs = "";
  (doc.specifications || []).forEach((s, i) => {
    specs += '<div class="card"><h2>' + (i + 1) + ". " + escHtml(s.name || "(unnamed specification)") +
      ' <span class="' + (s.passed ? "ok" : "bad") + '">' + (s.passed ? "PASS" : "FAIL") + "</span></h2>" +
      '<div class="tag">applicable: ' + s.applicable + " &middot; failed entities: " + s.failed +
      " &middot; failures recorded: " + s.total_failures +
      (s.identifier ? " &middot; id: " + escHtml(s.identifier) : "") +
      (s.invalid ? " &middot; <b>invalid IDS</b>" : "") + "</div>";
    if (s.failures && s.failures.length) {
      specs += '<table><thead><tr><th>GlobalId</th><th class="num">#STEP ID</th><th>IFC type</th><th>Facet</th><th>Reason</th></tr></thead><tbody>';
      s.failures.forEach((f) => {
        specs += "<tr><td><code>" + escHtml(f.guid || "—") + '</code></td><td class="num">' +
          (f.step_id ? "#" + escHtml(f.step_id) : "—") + "</td><td>" + escHtml(f.ifc_type || "—") +
          "</td><td>" + escHtml(f.facet || "—") + "</td><td>" + escHtml(f.message || "") + "</td></tr>";
      });
      specs += "</tbody></table>";
    }
    specs += "</div>";
  });
  return '<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">' +
    "<title>IDS-Bolt report — " + escHtml(run.ifcName) + "</title><style>" +
    "body{font:15px/1.5 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;margin:0;background:#0f172a;color:#e2e8f0}" +
    ".wrap{max-width:1180px;margin:0 auto;padding:28px 20px}header{border-bottom:1px solid #334155;padding-bottom:16px;margin-bottom:20px}" +
    "h1{margin:0 0 6px;font-size:24px}h2{font-size:16px;margin:22px 0 8px}.muted{color:#94a3b8;font-size:13px}" +
    ".badge{display:inline-block;padding:8px 16px;border-radius:999px;font-weight:700;margin:14px 0}" +
    ".pass{background:#064e3b;color:#6ee7b7;border:1px solid #10b981}.fail{background:#7f1d1d;color:#fecaca;border:1px solid #ef4444}" +
    ".card{background:#1e293b;border:1px solid #334155;border-radius:10px;padding:14px 16px;margin:10px 0}" +
    ".card h2{font-size:15px;margin:0 0 6px}.ok{color:#34d399}.bad{color:#f87171}.tag{font-size:12px;color:#94a3b8}" +
    "table{width:100%;border-collapse:collapse;font-size:13px;margin-top:8px}th,td{text-align:left;padding:7px 8px;border-bottom:1px solid #334155;vertical-align:top}" +
    "th{color:#94a3b8;font-size:11px;text-transform:uppercase;letter-spacing:.04em}td.num,th.num{text-align:right}" +
    "code{background:#0b1220;padding:1px 5px;border-radius:4px;font-size:12px;word-break:break-all}" +
    ".toolbar{display:flex;gap:10px;flex-wrap:wrap;margin:12px 0}.toolbar button{font:inherit;font-weight:600;border-radius:8px;padding:8px 14px;border:1px solid #2563eb;background:#1d4ed8;color:#fff;cursor:pointer}" +
    "@media print{body{background:#fff;color:#111}.toolbar{display:none}.card{background:#fff;border-color:#ccc}.muted,.tag,th{color:#444}.bad{color:#b91c1c}.ok{color:#047857}code{background:#f3f4f6}.pass{background:#dcfce7;color:#166534}.fail{background:#fee2e2;color:#991b1b}th,td{border-color:#ddd}}" +
    "</style></head><body><div class=\"wrap\">" +
    '<div class="toolbar"><button type="button" onclick="window.print()">Print / Save as PDF</button></div>' +
    "<header><h1>IDS-Bolt — IDS 1.0 validation report</h1>" +
    '<div class="muted">Generated: <b>' + escHtml(generatedAt) + "</b> &middot; IDS-Bolt <b>v" + escHtml(LAUNCH_CONFIG.version) + "</b></div>" +
    '<div class="muted">IFC model: <code>' + escHtml(run.ifcName) + "</code> &middot; schema <b>" + escHtml(doc.schema || "?") +
    "</b> &middot; " + Number(doc.entities || 0).toLocaleString("en-US") + " entities &middot; IDS: <code>" + escHtml(run.idsName) + "</code></div>" +
    '<span class="badge ' + badgeCls + '">' + (doc.passed ? "PASS" : "FAIL") + "</span>" +
    '<div class="muted">' + passed + " / " + total + " specifications passed &middot; " + Number(doc.total_failures || 0) +
    " total failures &middot; complete export (failure_limit=" + doc.failure_limit + ") &middot; 100% local, no upload</div></header>" +
    '<div class="card"><h2>Executive summary</h2><div class="tag">' + passed + " of " + total +
    " IDS specifications passed. " + Number(doc.total_failures || 0) +
    " failure(s) are listed below with GlobalId, #STEP id, IFC type, facet and exact reason. Model: " + escHtml(run.ifcName) +
    "; specification: " + escHtml(run.idsName) + ".</div></div>" + specs +
    '<div class="muted">Generated locally in the browser by IDS-Bolt ' + escHtml(LAUNCH_CONFIG.version) +
    ". No files were uploaded. Independent implementation of IDS 1.0; not affiliated with or endorsed by buildingSMART International.</div>" +
    "</div></body></html>\n";
}

function downloadText(filename, text, mime) {
  const blob = new Blob([text], { type: mime });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url; a.download = filename;
  document.body.appendChild(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 4000);
}

async function downloadExport(kind) {
  if (!lastRun) return;
  try {
    const doc = await ensureFullDoc();
    const base = baseName(lastRun.ifcName);
    if (kind === "csv") {
      downloadText(base + ".idsbolt.csv", makeCsv(doc), "text/csv;charset=utf-8");
    } else if (kind === "html") {
      downloadText(base + ".idsbolt.html", makeHtmlReport(doc, lastRun, new Date().toISOString()), "text/html;charset=utf-8");
    } else {
      downloadText(base + ".idsbolt.json", JSON.stringify(doc, null, 2) + "\n", "application/json;charset=utf-8");
    }
  } catch (err) {
    setStatus("Export error: " + (err && err.message ? err.message : String(err)), true);
  }
}
