#!/usr/bin/env node
// LIVE production verification of https://pabloagudo01.github.io/ids-bolt/ using headless Chrome (CDP).
// HTTP 200/header/content checks for root, robots.txt, sitemap.xml, idsbolt_api.wasm, standalone HTML;
// Chrome flows: PASS sample, FAIL sample + GUID table + search, 150-failure limit, drag&drop,
// >200 MB warning, 49 MB Schependomlaan + 38 specs, CSV/HTML/JSON downloads, 0 console errors,
// 0 requests to external domains (same-origin pabloagudo01.github.io only).
// Writes logs/evidence/live_launch_verification.json and a screenshot in tests/artifacts/.
import fs from "node:fs";
import path from "node:path";
import os from "node:os";
import net from "node:net";
import { spawn } from "node:child_process";
import { fileURLToPath } from "node:url";
import crypto from "node:crypto";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, "..");
const SITE = path.join(ROOT, "site");
const SHOCK = path.resolve(ROOT, "..", "..", "discovery_track_j_shock");
const SCHEP = path.join(SHOCK, "downloads/real_ifc/Schependomlaan.ifc");
const MERGED = path.join(SHOCK, "benchmarks/ids/merged_examples_suite.ids");
const CHROME = process.env.CHROME_BIN || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome";
const LIVE_ORIGIN = "https://pabloagudo01.github.io";
const LIVE_BASE = "https://pabloagudo01.github.io/ids-bolt";
const LIVE_HOME = LIVE_BASE + "/";
const repoUrl = "https://github.com/pabloagudo01/ids-bolt";
const ARTIFACTS = path.join(ROOT, "tests", "artifacts");
const EVIDENCE_DIR = path.join(ROOT, "logs", "evidence");
fs.mkdirSync(EVIDENCE_DIR, { recursive: true });
fs.mkdirSync(ARTIFACTS, { recursive: true });
const DOWNLOADS = fs.mkdtempSync(path.join(os.tmpdir(), "idsbolt_dl_"));
const PROFILE = fs.mkdtempSync(path.join(os.tmpdir(), "idsbolt_chrome_"));
const failures = [];
const check = (cond, msg) => { if (!cond) { failures.push(msg); console.error("FAIL:", msg); } };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function freePort() {
  return new Promise((res, rej) => {
    const s = net.createServer();
    s.on("error", rej);
    s.listen(0, "127.0.0.1", () => { const p = s.address().port; s.close(() => res(p)); });
  });
}
const CDP_PORT = await freePort();
const chrome = spawn(CHROME, [
  "--headless=new", "--disable-gpu", "--no-first-run", "--no-default-browser-check", "--disable-extensions",
  "--disable-background-networking", "--disable-component-update", "--disable-sync", "--metrics-recording-only",
  `--user-data-dir=${PROFILE}`, `--remote-debugging-port=${CDP_PORT}`, "about:blank",
], { stdio: ["ignore", "pipe", "pipe"] });
let chromeStderr = "";
chrome.stderr.on("data", (d) => { chromeStderr += d.toString(); });

async function waitForEndpoint() {
  const t0 = Date.now();
  while (Date.now() - t0 < 20000) {
    try {
      const r = await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`);
      if (r.ok) return await r.json();
    } catch {}
    await sleep(100);
  }
  throw new Error("Chrome DevTools endpoint did not start: " + chromeStderr.slice(-500));
}
const version = await waitForEndpoint();
const browserWs = new WebSocket(version.webSocketDebuggerUrl);
await new Promise((res, rej) => { browserWs.onopen = res; browserWs.onerror = rej; });
let bNextId = 1; const bPending = new Map();
browserWs.onmessage = (m) => {
  const d = JSON.parse(m.data);
  if (d.id && bPending.has(d.id)) { const { res, rej } = bPending.get(d.id); bPending.delete(d.id); if (d.error) rej(new Error(JSON.stringify(d.error))); else res(d.result); }
};
function bSend(method, params = {}) {
  const id = bNextId++;
  return new Promise((res, rej) => { bPending.set(id, { res, rej }); browserWs.send(JSON.stringify({ id, method, params })); });
}

class PageSession {
  constructor(wsUrl) {
    this.ws = new WebSocket(wsUrl);
    this.ready = new Promise((res, rej) => { this.ws.onopen = res; this.ws.onerror = rej; });
    this.nextId = 1; this.pending = new Map(); this.events = [];
    this.ws.onmessage = (m) => {
      const d = JSON.parse(m.data);
      if (d.id && this.pending.has(d.id)) { const { res, rej } = this.pending.get(d.id); this.pending.delete(d.id); if (d.error) rej(new Error(JSON.stringify(d.error))); else res(d.result); }
      else if (d.method) this.events.push(d);
    };
  }
  async send(method, params = {}) {
    await this.ready;
    const id = this.nextId++;
    return await new Promise((res, rej) => { this.pending.set(id, { res, rej }); this.ws.send(JSON.stringify({ id, method, params })); });
  }
  async evalJs(expression) {
    const r = await this.send("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true });
    if (r.exceptionDetails) throw new Error("JS exception: " + JSON.stringify(r.exceptionDetails.exception || r.exceptionDetails));
    return r.result.value;
  }
  async waitFor(expr, timeoutMs = 90000) {
    const t0 = Date.now();
    while (Date.now() - t0 < timeoutMs) {
      try { if (await this.evalJs(expr)) return Date.now() - t0; } catch {}
      await sleep(50);
    }
    throw new Error("timeout waiting for " + expr);
  }
  close() { try { this.ws.close(); } catch {} }
}

async function waitForDownload(dir, name, timeoutMs = 120000) {
  const t0 = Date.now();
  while (Date.now() - t0 < timeoutMs) {
    const files = fs.readdirSync(dir).filter((f) => f === name && !f.endsWith(".crdownload"));
    if (files.length) {
      const fp = path.join(dir, name);
      const s1 = fs.statSync(fp).size;
      await sleep(120);
      if (s1 > 0 && fs.statSync(fp).size === s1) return fp;
    }
    await sleep(80);
  }
  throw new Error(`download timeout for ${name}; files=${JSON.stringify(fs.readdirSync(dir))}`);
}

async function setFiles(session, pairs) {
  const doc = await session.send("DOM.getDocument", { depth: 1 });
  for (const [sel, fp] of pairs) {
    const node = await session.send("DOM.querySelector", { nodeId: doc.root.nodeId, selector: sel });
    await session.send("DOM.setFileInputFiles", { nodeId: node.nodeId, files: [fp] });
  }
  await sleep(120);
}

async function downloadAndCheck(session, dir, buttonId, expectedFile, kind, expected, opts) {
  const fp = path.join(dir, expectedFile);
  if (fs.existsSync(fp)) fs.unlinkSync(fp);
  const beforeSet = new Set(fs.readdirSync(dir));
  console.log(`  -> downloading ${expectedFile} via #${buttonId}`);
  const t0 = Date.now();
  await session.evalJs(`document.getElementById(${JSON.stringify(buttonId)}).click()`);
  let got = null;
  while (Date.now() - t0 < 25000) {
    const files = fs.readdirSync(dir).filter((f) => !f.endsWith(".crdownload") && !beforeSet.has(f));
    if (files.some((f) => f.startsWith(expectedFile))) {
      const f = files.find((x) => x.startsWith(expectedFile));
      const cand = path.join(dir, f);
      const s1 = fs.statSync(cand).size;
      await sleep(150);
      if (s1 > 0 && fs.statSync(cand).size === s1) { got = cand; break; }
    }
    await sleep(80);
  }
  if (!got && fs.existsSync(fp)) got = fp;
  if (!got) console.log("  !! download timeout; dir files:", fs.readdirSync(dir));
  check(!!got, `${kind}: download ${expectedFile} did not appear`);
  if (!got) return null;
  console.log(`     got ${path.basename(got)} (${fs.statSync(got).size} bytes)`);
  const text = fs.readFileSync(got, "utf8");
  if (kind === "csv") {
    const lines = text.replace(/\r\n/g, "\n").trimEnd().split("\n");
    check(lines[0] === "spec_name,status,guid,step_id,ifc_type,facet,message", "CSV header mismatch: " + lines[0]);
    if (expected.failureRows !== undefined) check(lines.length - 1 === expected.failureRows, `CSV failure row count ${lines.length - 1}, expected ${expected.failureRows}`);
    if (expected.totalRows !== undefined) check(lines.length - 1 === expected.totalRows, `CSV total row count ${lines.length - 1}, expected ${expected.totalRows}`);
    if (expected.failRows !== undefined) {
      const failRows = lines.slice(1).filter((l) => l.includes(",FAIL,")).length;
      check(failRows === expected.failRows, `CSV FAIL row count ${failRows}, expected ${expected.failRows}`);
    }
    if (expected.containsGuid) check(text.includes(expected.containsGuid), "CSV missing GUID " + expected.containsGuid);
    if (expected.containsSpec) check(text.includes(expected.containsSpec), "CSV missing spec " + expected.containsSpec);
    opts.csvBytes = text.length; opts.csvLines = lines.length;
  } else if (kind === "html") {
    check(text.startsWith("<!doctype html>"), "HTML export missing doctype");
    for (const needle of ["IDS-Bolt", "v1.1.0", "Generated:", "Executive summary", "GlobalId", "#STEP ID", "IFC type", "Facet", "Reason", "<th>GlobalId</th>", "Print / Save as PDF", "window.print()"]) {
      check(text.includes(needle), "HTML export missing " + needle);
    }
    if (expected.ifcName) check(text.includes(expected.ifcName), "HTML export missing IFC filename");
    if (expected.idsName) check(text.includes(expected.idsName), "HTML export missing IDS filename");
    if (expected.containsGuid) check(text.includes(expected.containsGuid), "HTML export missing GUID " + expected.containsGuid);
    if (expected.totalFailures !== undefined) check(text.includes(`${expected.totalFailures} total failures`), "HTML export total failures wrong");
    if (expected.dateRegex) check(expected.dateRegex.test(text), "HTML export missing generated date");
    opts.htmlBytes = text.length;
  } else if (kind === "json") {
    const doc = JSON.parse(text);
    check(doc.version === "1.1.0" && doc.failure_limit === 0 && doc.returned_failures === doc.total_failures, "JSON export not full limit=0");
    if (expected.totalFailures !== undefined) check(doc.total_failures === expected.totalFailures, `JSON export total_failures ${doc.total_failures}, expected ${expected.totalFailures}`);
    if (expected.containsGuid) check(JSON.stringify(doc.specifications).includes(expected.containsGuid), "JSON export missing GUID " + expected.containsGuid);
    const allF = doc.specifications.flatMap((s) => s.failures || []);
    check(allF.every((f) => typeof f.guid === "string" && typeof f.step_id === "number" && typeof f.ifc_type === "string" && typeof f.facet === "string" && typeof f.message === "string"), "JSON failure object schema invalid");
    opts.jsonBytes = text.length; opts.jsonTotal = doc.total_failures;
  }
  return got;
}

async function testPage(label, url, isHttp) {
  const dl = fs.mkdtempSync(path.join(DOWNLOADS, label + "_"));
  const target = await bSend("Target.createTarget", { url: "about:blank" });
  await bSend("Browser.setDownloadBehavior", { behavior: "allow", downloadPath: dl, eventsEnabled: true });
  const list = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json();
  const pageInfo = list.find((t) => t.id === target.targetId);
  const s = new PageSession(pageInfo.webSocketDebuggerUrl);
  await s.ready;
  await Promise.all(["Runtime.enable", "Log.enable", "Page.enable", "Network.enable", "DOM.enable"].map((m) => s.send(m)));
  await s.send("Emulation.setDeviceMetricsOverride", { width: 1180, height: 1400, deviceScaleFactor: 1, mobile: false });
  const navT0 = Date.now();
  await s.send("Page.navigate", { url });
  await s.waitFor("document.readyState === 'complete' && !!document.getElementById('samplePass')", 30000);
  await sleep(300);
  const out = { label, url, steps: {}, chrome: version.Browser };

  const runMarker = () => s.evalJs("document.getElementById('status').innerText");
  async function waitDoneAfter(marker, timeoutMs = 120000) {
    const t0 = Date.now();
    while (Date.now() - t0 < timeoutMs) {
      const st = await s.evalJs("document.getElementById('status').innerText");
      const cls = await s.evalJs("document.getElementById('status').className");
      if (st.startsWith("Done") && st !== marker && cls !== "err") return Date.now() - t0;
      if (cls === "err") throw new Error("app error status: " + st);
      await sleep(40);
    }
    throw new Error("timeout waiting for run completion after: " + marker);
  }

  // ---- 1. PASS sample ----
  console.log(`[${label}] PASS sample`);
  await s.evalJs("document.getElementById('samplePass').click()");
  await s.waitFor("document.getElementById('results').querySelector('.badge') !== null");
  await s.waitFor("document.getElementById('status').innerText.startsWith('Done')", 30000);
  out.steps.samplePass = await s.evalJs("({badge: document.querySelector('#results .badge').innerText, status: document.getElementById('status').innerText, body: document.getElementById('results').innerText.slice(0, 400)})");
  check(out.steps.samplePass.badge === "PASS", label + ": PASS sample badge is " + out.steps.samplePass.badge);
  check(out.steps.samplePass.status.includes("Nothing was uploaded"), label + ": PASS status missing local note");

  // ---- 2. FAIL sample + GUID table + search + 3 exports ----
  console.log(`[${label}] FAIL sample + exports`);
  await s.evalJs("document.getElementById('sampleFail').click()");
  await s.waitFor("document.querySelector('#results .badge.fail') !== null", 30000);
  await s.waitFor("document.getElementById('status').innerText.startsWith('Done')", 30000);
  out.steps.sampleFail = await s.evalJs(`(() => {
    const rows = [...document.querySelectorAll('#failTableBody tr.fail-row')].map(tr => [...tr.cells].map(td => td.innerText));
    return {badge: document.querySelector('#results .badge').innerText, status: document.getElementById('status').innerText,
      rows, headers: [...document.querySelectorAll('#failTable thead th')].map(th => th.innerText),
      csvBtn: !!document.getElementById('csvBtn'), htmlBtn: !!document.getElementById('htmlBtn'), jsonBtn: !!document.getElementById('jsonBtn')};
  })()`);
  check(out.steps.sampleFail.badge === "FAIL", label + ": FAIL sample badge wrong");
  check(out.steps.sampleFail.rows.length === 2, label + ": FAIL sample rows != 2");
  const rowsJoined = JSON.stringify(out.steps.sampleFail.rows);
  check(rowsJoined.includes("G000000000000000000010") && rowsJoined.includes("G000000000000000000011"), label + ": GUID not visible in table");
  check(rowsJoined.includes("#10") && rowsJoined.includes("IfcWall") && rowsJoined.includes("property requirement failed"), label + ": #STEP/type/reason not visible");
  check(out.steps.sampleFail.headers.join("|").toLowerCase() === "specification|globalid|#step id|ifc type|facet|reason", label + ": failure table headers wrong: " + out.steps.sampleFail.headers.join("|"));
  // search filter
  await s.evalJs("(() => { const i = document.getElementById('failSearch'); i.value = 'G000000000000000000011'; i.dispatchEvent(new Event('input', {bubbles:true})); })()");
  const visible1 = await s.evalJs("[...document.querySelectorAll('#failTableBody tr.fail-row')].filter(tr => !tr.hidden).length");
  await s.evalJs("(() => { const i = document.getElementById('failSearch'); i.value = 'IfcWall'; i.dispatchEvent(new Event('input', {bubbles:true})); })()");
  const visible2 = await s.evalJs("[...document.querySelectorAll('#failTableBody tr.fail-row')].filter(tr => !tr.hidden).length");
  await s.evalJs("(() => { const i = document.getElementById('failSearch'); i.value = 'zzz-no-match'; i.dispatchEvent(new Event('input', {bubbles:true})); })()");
  const visible0 = await s.evalJs("[...document.querySelectorAll('#failTableBody tr.fail-row')].filter(tr => !tr.hidden).length");
  check(visible1 === 1 && visible2 === 2 && visible0 === 0, label + `: search filter wrong (${visible1},${visible2},${visible0})`);
  await s.evalJs("(() => { const i = document.getElementById('failSearch'); i.value = ''; i.dispatchEvent(new Event('input', {bubbles:true})); })()");
  out.steps.sampleFail.searchVisible = { guid: visible1, type: visible2, none: visible0 };
  const sampleExp = { failureRows: 2, containsGuid: "G000000000000000000010", containsSpec: "Wall LoadBearing", ifcName: "sample_wall_fail.ifc", idsName: "sample_wall_loadbearing.ids", totalFailures: 2, dateRegex: /Generated:\s*<b>\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}/ };
  // read actual names from UI to know expected export filenames
  out.steps.sampleFail.ifcName = await s.evalJs("document.getElementById('ifcName').innerText");
  out.steps.sampleFail.idsName = await s.evalJs("document.getElementById('idsName').innerText");
  sampleExp.ifcName = out.steps.sampleFail.ifcName; sampleExp.idsName = out.steps.sampleFail.idsName;
  const base = sampleExp.ifcName.replace(/\.[^.]+$/, "");
  out.steps.exports = {};
  await downloadAndCheck(s, dl, "csvBtn", `${base}.idsbolt.csv`, "csv", sampleExp, out.steps.exports);
  await downloadAndCheck(s, dl, "htmlBtn", `${base}.idsbolt.html`, "html", sampleExp, out.steps.exports);
  await downloadAndCheck(s, dl, "jsonBtn", `${base}.idsbolt.json`, "json", sampleExp, out.steps.exports);

  // ---- 3. 150-failure fixture: UI default limit 100 vs exports unlimited ----
  console.log(`[${label}] limit fixture`);
  const limDir = path.join(ROOT, "tests/fixtures/limit");
  await setFiles(s, [["#ifcInput", path.join(limDir, "model.ifc")], ["#idsInput", path.join(limDir, "spec.ids")]]);
  const m1 = await runMarker();
  await s.evalJs("document.getElementById('runBtn').click()");
  await waitDoneAfter(m1, 60000);
  out.steps.limit = await s.evalJs(`(() => ({
    badge: document.querySelector('#results .badge').innerText,
    notice: (document.querySelector('#results .notice') || {}).innerText || '',
    rows: document.querySelectorAll('#failTableBody tr.fail-row').length,
    count: (document.getElementById('failCount') || {}).innerText || ''
  }))()`);
  check(out.steps.limit.badge === "FAIL" && out.steps.limit.rows === 100 && /first 100 of 150 failures/.test(out.steps.limit.notice),
    label + ": default UI limit 100/150 not shown: " + JSON.stringify(out.steps.limit));
  await downloadAndCheck(s, dl, "csvBtn", "model.idsbolt.csv", "csv", { failureRows: 150, containsGuid: "G000000000000000000150", containsSpec: "Wall LoadBearing" }, out.steps.exports);
  await downloadAndCheck(s, dl, "jsonBtn", "model.idsbolt.json", "json", { totalFailures: 150, containsGuid: "G000000000000000000150" }, out.steps.exports);
  out.steps.limit.exportCsvLines = out.steps.exports.csvLines;

  // ---- 4. Select "All (0)" to display all 150 on screen ----
  await s.evalJs("(() => { const sel = document.getElementById('limitSel'); sel.value = '0'; })()");
  const m2 = await runMarker();
  await s.evalJs("document.getElementById('runBtn').click()");
  await waitDoneAfter(m2, 60000);
  out.steps.limitAllRows = await s.evalJs("document.querySelectorAll('#failTableBody tr.fail-row').length");
  check(out.steps.limitAllRows === 150, label + ": 'All (0)' did not show 150 rows: " + out.steps.limitAllRows);
  await s.evalJs("(() => { const sel = document.getElementById('limitSel'); sel.value = '100'; })()");

  // ---- 4b. drag & drop wiring + >200 MB warning ----
  const dnd = await s.evalJs(`(() => {
    const dt = new DataTransfer();
    dt.items.add(new File(["ISO-10303-21;\\nENDSEC;\\n"], "dropped.ifc", {type:"application/octet-stream"}));
    document.getElementById("dropIfc").dispatchEvent(new DragEvent("drop", {dataTransfer: dt, bubbles:true, cancelable:true}));
    return document.getElementById("ifcName").innerText;
  })()`);
  check(dnd === "dropped.ifc", label + ": drag & drop did not update IFC filename: " + dnd);
  const bigWarn = await s.evalJs(`(() => {
    const orig = ifcFile, ids = idsFile;
    setFiles({name:"huge.ifc", size:201*1024*1024}, ids);
    const w = document.getElementById("sizeWarn");
    const r = {hidden: w.hidden, text: w.textContent, runDisabled: document.getElementById("runBtn").disabled};
    setFiles(orig, ids);
    return r;
  })()`);
  check(bigWarn.hidden === false && bigWarn.text.includes("above the 200 MB safety limit") && bigWarn.text.includes("201.00 MB"),
    label + ": >200 MB browser warning wrong: " + JSON.stringify(bigWarn));
  out.steps.dragDrop = { droppedName: dnd };
  out.steps.over200Warning = bigWarn;

  // ---- 5. 49 MB Schependomlaan + 38-spec IDS ----
  if (fs.existsSync(SCHEP) && fs.existsSync(MERGED)) {
    console.log(`[${label}] Schependomlaan 49 MB + exports`);
    await setFiles(s, [["#ifcInput", SCHEP], ["#idsInput", MERGED]]);
    const warn = await s.evalJs("({hidden: document.getElementById('sizeWarn').hidden, text: document.getElementById('sizeWarn').innerText})");
    check(warn.hidden === true, label + ": 200 MB warning wrongly shown for 49 MB file");
    const m3 = await runMarker();
    const t0 = Date.now();
    await s.evalJs("document.getElementById('runBtn').click()");
    const waitMs = await waitDoneAfter(m3, 180000);
    const wallMs = Date.now() - t0;
    const info = await s.evalJs(`(() => {
      const stats = {};
      document.querySelectorAll('#results .stat').forEach(st => { stats[st.querySelector('.k').textContent] = st.querySelector('.v').textContent; });
      const firstRow = document.querySelector('#failTableBody tr.fail-row');
      const cells = firstRow ? [...firstRow.cells].map(td => td.innerText) : [];
      const rows = document.querySelectorAll('#failTableBody tr.fail-row').length;
      return {badge: document.querySelector('#results .badge').innerText, stats, rows, firstRow: cells,
        notice: (document.querySelector('#results .notice') || {}).innerText || '',
        status: document.getElementById('status').innerText,
        wasmSize: document.getElementById('wasmSize').innerText,
        specPassed: [...document.querySelectorAll('#results table')[0].querySelectorAll('tbody tr')].filter(tr => tr.innerText.includes('PASS')).length,
        specRows: document.querySelectorAll('#results table')[0].querySelectorAll('tbody tr').length};
    })()`);
    const msShown = parseFloat((info.stats["Validated in"] || "0").replace(/[^0-9.]/g, ""));
    out.steps.schependomlaan = { ...info, wallMsIncludingFileRead: wallMs, waitMs, inTabMs: msShown };
    check(info.badge === "FAIL", label + ": Schependomlaan FAIL badge missing");
    check(info.specRows === 38 && info.specPassed === 18, label + `: Schependomlaan specs ${info.specPassed}/${info.specRows}, expected 18/38`);
    check(info.stats["Entities"] === "714,485", label + ": entities stat " + info.stats["Entities"]);
    check(/first 100 of 7832 failures/.test(info.notice), label + ": Schependomlaan limit notice wrong: " + info.notice);
    check(info.rows === 100, label + ": Schependomlaan visible rows != 100");
    check(info.firstRow.length === 6 && /^[A-Za-z0-9_$]{22}$/.test(info.firstRow[1]), label + ": first failure row GUID not visible: " + JSON.stringify(info.firstRow));
    check(info.firstRow[2].startsWith("#") && info.firstRow[3].startsWith("Ifc"), label + ": first failure row #STEP/IFC type invalid");
    // exports for 49 MB: all 7832 failures via limit 0 re-run
    const schepExp = { totalRows: 7850, failRows: 7832, containsGuid: info.firstRow[1], totalFailures: 7832, ifcName: "Schependomlaan.ifc", idsName: "merged_examples_suite.ids", dateRegex: /Generated:\s*<b>\d{4}-\d{2}-\d{2}T/ };
    await downloadAndCheck(s, dl, "csvBtn", "Schependomlaan.idsbolt.csv", "csv", schepExp, out.steps.exports);
    await downloadAndCheck(s, dl, "htmlBtn", "Schependomlaan.idsbolt.html", "html", schepExp, out.steps.exports);
    await downloadAndCheck(s, dl, "jsonBtn", "Schependomlaan.idsbolt.json", "json", schepExp, out.steps.exports);
    out.steps.exports.schependomlaan = { csvBytes: out.steps.exports.csvBytes, csvLines: out.steps.exports.csvLines, htmlBytes: out.steps.exports.htmlBytes, jsonBytes: out.steps.exports.jsonBytes, jsonTotal: out.steps.exports.jsonTotal };
  } else {
    console.log("Schependomlaan/Schependomlaan IDS fixtures absent: skipping 49 MB browser check");
  }

  // screenshot final state
  await s.evalJs("document.getElementById('results').scrollIntoView({block:'start'})");
  await sleep(200);
  const shot = await s.send("Page.captureScreenshot", { format: "png", captureBeyondViewport: false });
  const shotName = `live_${label}.png`;
  fs.writeFileSync(path.join(ARTIFACTS, shotName), Buffer.from(shot.data, "base64"));
  out.screenshot = `tests/artifacts/${shotName}`;

  // ---- 6. network + console audit ----
  const netReqs = s.events.filter((e) => e.method === "Network.requestWillBeSent").map((e) => e.params.request.url);
  out.network_requests = netReqs;
  out.external_requests = netReqs.filter((u) => {
    if (u.startsWith("data:") || u.startsWith("blob:") || u.startsWith("about:")) return false;
    const pu = new URL(u);
    return !(pu.origin === LIVE_ORIGIN && pu.pathname.startsWith("/ids-bolt/"));
  });
  out.console_errors = s.events.filter((e) => e.method === "Runtime.exceptionThrown" || (e.method === "Runtime.consoleAPICalled" && e.params.type === "error") || (e.method === "Log.entryAdded" && e.params.entry.level === "error")).map((e) => e.method + ":" + JSON.stringify(e.params).slice(0, 400));
  check(out.external_requests.length === 0, label + ": external requests found: " + JSON.stringify(out.external_requests));
  check(out.console_errors.length === 0, label + ": console errors: " + JSON.stringify(out.console_errors).slice(0, 600));
  if (isHttp) {
    check(netReqs.some((u) => u.endsWith("/idsbolt_api.wasm")), label + ": index.html did not fetch idsbolt_api.wasm");
  } else {
    check(netReqs.length === 1 && netReqs[0].includes("idsbolt_standalone.html"), label + ": standalone made more than one request: " + JSON.stringify(netReqs));
  }
  out.ok = out.steps.samplePass.badge === "PASS" && out.steps.sampleFail.badge === "FAIL";
  out.failures = failures.slice();
  s.close();
  await bSend("Target.closeTarget", { targetId: target.targetId });
  return out;
}

// ---------- HTTP checks on the live production URL ----------
const httpChecks = {};
const targets = [
  ["root", ""],
  ["robots.txt", "robots.txt"],
  ["sitemap.xml", "sitemap.xml"],
  ["idsbolt_api.wasm", "idsbolt_api.wasm"],
  ["idsbolt_standalone.html", "idsbolt_standalone.html"],
];
for (const [name, rel] of targets) {
  const url = LIVE_BASE + "/" + rel;
  const r = await fetch(url, { redirect: "follow" });
  const buf = Buffer.from(await r.arrayBuffer());
  const sha256 = crypto.createHash("sha256").update(buf).digest("hex");
  const h = {};
  for (const [k, v] of r.headers.entries()) h[k.toLowerCase()] = v;
  const entry = { url, finalUrl: r.url, status: r.status, ok: r.ok, contentType: h["content-type"] || "", contentLengthHeader: h["content-length"] || "", bytes: buf.length, sha256 };
  if (name === "root") {
    const text = buf.toString("utf8");
    entry.title = (text.match(/<title>([^<]*)<\/title>/) || [])[1] || "";
    entry.hasPassSample = text.includes("samplePass");
    entry.hasFailSample = text.includes("sampleFail");
    const forbiddenTokens = [["CONTACT","EMAIL"].join("_"), ["REPO","URL"].join("_"), ["SITE","URL"].join("_"), ["example","com"].join(".")];
    entry.noPlaceholders = !forbiddenTokens.some((tok) => text.includes(tok)) && !/@@[A-Z_]+@@|mailto:/.test(text);
    entry.hasProIssueCta = text.includes(repoUrl + "/issues/new");
    entry.externalScriptOrLink = [...text.matchAll(/<(?:script|link|img|iframe)[^>]+(?:src|href)=["'](https?:)?\/\/[^"']+/gi)].map((m) => m[0]);
    check(r.status === 200 && entry.contentType.includes("text/html") && entry.title.includes("Offline buildingSMART IDS 1.0 validator"), "live root HTTP/title check failed");
    check(entry.hasPassSample && entry.hasFailSample && entry.noPlaceholders && entry.hasProIssueCta, "live root content checks failed");
  } else if (name === "robots.txt") {
    const text = buf.toString("utf8");
    entry.text = text;
    check(r.status === 200 && text.includes("Sitemap: " + LIVE_BASE + "/sitemap.xml"), "live robots.txt check failed");
  } else if (name === "sitemap.xml") {
    const text = buf.toString("utf8");
    entry.text = text;
    check(r.status === 200 && text.includes("<loc>" + LIVE_HOME + "</loc>"), "live sitemap.xml check failed");
  } else if (name === "idsbolt_api.wasm") {
    const localSha = crypto.createHash("sha256").update(fs.readFileSync(path.join(SITE, "idsbolt_api.wasm"))).digest("hex");
    entry.matchesLocalSite = sha256 === localSha;
    check(r.status === 200 && entry.contentType.includes("application/wasm") && entry.matchesLocalSite, "live WASM check failed");
  } else if (name === "idsbolt_standalone.html") {
    const localSha = crypto.createHash("sha256").update(fs.readFileSync(path.join(SITE, "idsbolt_standalone.html"))).digest("hex");
    entry.matchesLocalSite = sha256 === localSha;
    check(r.status === 200 && entry.contentType.includes("text/html") && entry.matchesLocalSite, "live standalone HTML check failed");
  }
  check(r.status === 200, `live ${name} did not return HTTP 200 (got ${r.status})`);
  httpChecks[name] = entry;
  console.log(`[http] ${name}: ${r.status} ${entry.contentType} ${entry.bytes} B sha256=${sha256.slice(0, 16)}`);
}

const report = { liveUrl: LIVE_HOME, repoUrl, chrome: version.Browser, startedAt: new Date().toISOString(), http: httpChecks, pages: {} };
try {
  report.pages.live = await testPage("live", LIVE_HOME, true);
} finally {
  try { await bSend("Browser.close"); } catch {}
  try { chrome.kill("SIGTERM"); } catch {}
  await sleep(300);
  try { if (!chrome.killed) chrome.kill("SIGKILL"); } catch {}
  try { browserWs.close(); } catch {}
  try { fs.rmSync(PROFILE, { recursive: true, force: true }); } catch {}
  try { fs.rmSync(DOWNLOADS, { recursive: true, force: true }); } catch {}
}
report.failures = failures;
report.ok = failures.length === 0;
report.finishedAt = new Date().toISOString();
fs.writeFileSync(path.join(EVIDENCE_DIR, "live_launch_verification.json"), JSON.stringify(report, null, 2) + "\n");
for (const [k, p] of Object.entries(report.pages)) {
  console.log(`[${k}] PASS=${p.steps.samplePass.badge} FAIL=${p.steps.sampleFail.badge} rows=${p.steps.sampleFail.rows.length} search=${JSON.stringify(p.steps.sampleFail.searchVisible)} limitRows=${p.steps.limit.rows} allRows=${p.steps.limitAllRows}`);
  if (p.steps.schependomlaan) console.log(`[${k}] Schependomlaan: inTab=${p.steps.schependomlaan.inTabMs} ms wall=${p.steps.schependomlaan.wallMsIncludingFileRead} ms specs=${p.steps.schependomlaan.specPassed}/${p.steps.schependomlaan.specRows} entities=${p.steps.schependomlaan.stats.Entities} firstRow=${JSON.stringify(p.steps.schependomlaan.firstRow)} exports=${JSON.stringify(p.steps.exports.schependomlaan)}`);
  console.log(`[${k}] exports=${JSON.stringify({ csvBytes: p.steps.exports.csvBytes, csvLines: p.steps.exports.csvLines, htmlBytes: p.steps.exports.htmlBytes, jsonBytes: p.steps.exports.jsonBytes })}`);
  console.log(`[${k}] requests=${JSON.stringify(p.network_requests)} external=${p.external_requests.length} consoleErrors=${p.console_errors.length}`);
}
console.log("LIVE SITE TEST:", report.ok ? "PASS" : `FAIL (${failures.length})`);
process.exit(report.ok ? 0 : 1);
