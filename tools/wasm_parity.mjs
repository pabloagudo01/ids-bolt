#!/usr/bin/env node
// Browser-WASM API parity test under Node (idsbolt_api.wasm reactor, ABI 2).
// - official IDS 1.0 suite (334 cases): WASM rc matches naming oracle AND JSON is byte-identical to native CLI
// - dirty corpus (49 cases, dev + holdout): byte-identical JSON/rc
// - ABI 2 setters: max-failures limit + max-file-mb guard
// - Schependomlaan 49 MB + 38 specs in-memory timing
// Usage: node tools/wasm_parity.mjs [--suite <TestCases dir>] [--skip-suite]
import { readFileSync, existsSync, unlinkSync, readdirSync, statSync } from "node:fs";
import { resolve, dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { execFileSync } from "node:child_process";

const HERE = dirname(fileURLToPath(import.meta.url));
const ROOT = resolve(HERE, "..");
const WASM = resolve(ROOT, "idsbolt_api.wasm");
const BOLT = resolve(ROOT, "idsbolt");
const SHOCK = resolve(ROOT, "..", "..", "discovery_track_j_shock");

const argv = process.argv.slice(2);
let suiteDir = resolve(SHOCK, "reference/ids_repo/Documentation/ImplementersDocumentation/TestCases");
let skipSuite = false;
for (let i = 0; i < argv.length; i++) {
  if (argv[i] === "--suite" && argv[i + 1]) suiteDir = resolve(argv[++i]);
  if (argv[i] === "--skip-suite") skipSuite = true;
}

function makeImports(memoryRef) {
  const te = new TextEncoder();
  const td = new TextDecoder();
  let logs = "";
  const imports = {
    wasi_snapshot_preview1: {
      args_sizes_get: (a, b) => { memoryRef.mem().u32(a, 0); memoryRef.mem().u32(b, 0); return 0; },
      args_get: () => 0,
      environ_sizes_get: (a, b) => { memoryRef.mem().u32(a, 0); memoryRef.mem().u32(b, 0); return 0; },
      environ_get: () => 0,
      fd_close: () => 0,
      fd_prestat_get: () => 8,
      fd_prestat_dir_name: () => 8,
      fd_seek: () => 8,
      fd_write: (fd, iovs, n, nwritten) => {
        const m = memoryRef.mem();
        let total = 0;
        for (let i = 0; i < n; i++) {
          const p = m.u32(iovs + i * 8), l = m.u32(iovs + i * 8 + 4);
          const bytes = m.u8.subarray(p, p + l);
          if (fd === 2) logs += td.decode(bytes);
          total += l;
        }
        m.u32(nwritten, total);
        return 0;
      },
      poll_oneoff: () => 52,
      proc_exit: (code) => { throw new Error("proc_exit " + code); },
    },
  };
  return { imports, getLogs: () => logs, resetLogs: () => { logs = ""; } };
}

class Mem {
  constructor(instance) { this.e = instance.exports; }
  u8() { return new Uint8Array(this.e.memory.buffer); }
  u32(ptr, v) {
    if (v !== undefined) new DataView(this.e.memory.buffer).setUint32(ptr, v >>> 0, true);
    return new DataView(this.e.memory.buffer).getUint32(ptr, true);
  }
  bytes(ptr, len) { return new Uint8Array(this.e.memory.buffer, ptr, len); }
}

const module = await WebAssembly.compile(readFileSync(WASM));
const memRef = { mem: () => mem };
const shim = makeImports(memRef);
const instance = await WebAssembly.instantiate(module, shim.imports);
const mem = new Mem(instance);
instance.exports._initialize();
shim.resetLogs();
const te = new TextEncoder();

function runCheck(ifcBytes, idsBytes, ifcLabel, idsLabel) {
  const x = instance.exports;
  const ifcPtr = x.malloc(Math.max(1, ifcBytes.length));
  const idsPtr = x.malloc(Math.max(1, idsBytes.length));
  mem.bytes(ifcPtr, ifcBytes.length).set(ifcBytes);
  mem.bytes(idsPtr, idsBytes.length).set(idsBytes);
  const lab1 = te.encode(ifcLabel + "\0"), lab2 = te.encode(idsLabel + "\0");
  const l1 = x.malloc(lab1.length), l2 = x.malloc(lab2.length);
  mem.bytes(l1, lab1.length).set(lab1); mem.bytes(l2, lab2.length).set(lab2);
  const stats = x.malloc(16), outLenPtr = x.malloc(4);
  let outCap = 4 * 1024 * 1024;
  let outPtr = x.malloc(outCap);
  const t0 = performance.now();
  let rc = x.idsbolt_wasm_check(l1, ifcPtr, ifcBytes.length, l2, idsPtr, idsBytes.length, outPtr, outCap, outLenPtr, stats, stats + 4, stats + 8, stats + 12);
  let outLen = mem.u32(outLenPtr);
  if (outLen > outCap) {
    x.free(outPtr);
    outCap = outLen;
    outPtr = x.malloc(outCap);
    rc = x.idsbolt_wasm_check(l1, ifcPtr, ifcBytes.length, l2, idsPtr, idsBytes.length, outPtr, outCap, outLenPtr, stats, stats + 4, stats + 8, stats + 12);
    outLen = mem.u32(outLenPtr);
  }
  const ms = performance.now() - t0;
  const out = Buffer.from(mem.bytes(outPtr, outLen)).toString("utf8");
  const res = { rc, out, ms, entities: mem.u32(stats), total: mem.u32(stats + 4), passed: mem.u32(stats + 8), failed: mem.u32(stats + 12) };
  x.free(ifcPtr); x.free(idsPtr); x.free(l1); x.free(l2); x.free(stats); x.free(outLenPtr); x.free(outPtr);
  return res;
}

const failures = [];
function check(cond, msg) { if (!cond) { failures.push(msg); console.error("FAIL:", msg); } }

check(instance.exports.idsbolt_abi_version() === 2, "ABI version is not 2");
check(typeof instance.exports.idsbolt_wasm_set_max_failures === "function", "missing set_max_failures export");
check(typeof instance.exports.idsbolt_wasm_set_max_file_mb === "function", "missing set_max_file_mb export");
console.log("ABI version:", instance.exports.idsbolt_abi_version(), "| wasm bytes:", statSync(WASM).size);

const tmp = `/tmp/_wasm_parity_${process.pid}.json`;
function nativeCheck(cwd, ifcRel, idsRel) {
  if (existsSync(tmp)) unlinkSync(tmp);
  let rc = 0;
  try {
    execFileSync(BOLT, ["check", ifcRel, idsRel, "--json", tmp, "--quiet"], { cwd, stdio: "pipe" });
    rc = 0;
  } catch (e) { rc = e.status; }
  const out = rc === 2 ? "" : readFileSync(tmp, "utf8");
  return { rc, out };
}

// --- dirty corpus byte-identical check (in-process WASM vs native) ---
let identical = 0, cases = 0;
const diffs = [];
for (const split of ["dev", "holdout"]) {
  const dir = join(ROOT, "corpus_dirty", split);
  for (const name of readdirSync(dir).sort()) {
    const cd = join(dir, name);
    if (!statSync(cd).isDirectory()) continue;
    cases++;
    const ifc = readFileSync(join(cd, "model.ifc")), ids = readFileSync(join(cd, "spec.ids"));
    const ifcRel = `corpus_dirty/${split}/${name}/model.ifc`;
    const idsRel = `corpus_dirty/${split}/${name}/spec.ids`;
    const r = runCheck(ifc, ids, ifcRel, idsRel);
    const n = nativeCheck(ROOT, ifcRel, idsRel);
    if (n.rc === 2) {
      if (r.rc === 2 && r.out.startsWith("error: ")) identical++;
      else diffs.push({ case: name, nativeRc: n.rc, wasmRc: r.rc, wasmOut: r.out.slice(0, 120) });
      continue;
    }
    if (n.rc === r.rc && n.out === r.out) identical++;
    else diffs.push({ case: name, nativeRc: n.rc, wasmRc: r.rc, nativeLen: n.out.length, wasmLen: r.out.length });
  }
}
console.log(`dirty corpus: ${identical}/${cases} byte-identical JSON/rc`);
check(identical === cases && diffs.length === 0, "dirty corpus diffs: " + JSON.stringify(diffs.slice(0, 3)));

// --- official suite: WASM in-process vs native CLI (rc + JSON byte-identical) ---
if (!skipSuite && existsSync(suiteDir)) {
  let total = 0, matched = 0, byteSame = 0;
  const suiteDiffs = [];
  for (const d of readdirSync(suiteDir).sort()) {
    const dd = join(suiteDir, d);
    if (!statSync(dd).isDirectory()) continue;
    for (const f of readdirSync(dd).sort()) {
      if (!f.endsWith(".ids")) continue;
      const base = f.slice(0, -4);
      const ifc = join(dd, base + ".ifc"), ids = join(dd, base + ".ids");
      if (!existsSync(ifc)) continue;
      total++;
      const r = runCheck(readFileSync(ifc), readFileSync(ids), base + ".ifc", base + ".ids");
      const expectPass = base.startsWith("pass-");
      const oracleOk = (r.rc === 0) === expectPass && (r.rc === 0 || r.rc === 1);
      const n = nativeCheck(dd, base + ".ifc", base + ".ids");
      const same = n.rc === r.rc && (r.rc === 2 || n.out === r.out);
      if (oracleOk) matched++;
      if (same) byteSame++;
      if (!oracleOk || !same) suiteDiffs.push({ case: base, dir: d, expectPass, wasmRc: r.rc, nativeRc: n.rc, byteSame: same });
    }
  }
  console.log(`official suite (WASM API vs native): ${matched}/${total} oracle matched, ${byteSame}/${total} rc+JSON byte-identical`);
  check(matched === total && total === 334, "official suite WASM oracle mismatch: " + JSON.stringify(suiteDiffs.slice(0, 5)));
  check(byteSame === total, "official suite WASM/native parity mismatch: " + JSON.stringify(suiteDiffs.slice(0, 5)));
} else if (!skipSuite) {
  console.log("official suite directory not found, skipped:", suiteDir);
}

// --- ABI 2 features: limits ---
instance.exports.idsbolt_wasm_set_max_failures(100);
instance.exports.idsbolt_wasm_set_max_file_mb(200);
const limIfc = readFileSync(join(ROOT, "tests/fixtures/limit/model.ifc"));
const limIds = readFileSync(join(ROOT, "tests/fixtures/limit/spec.ids"));
let r = runCheck(limIfc, limIds, "limit.ifc", "limit.ids");
let d = JSON.parse(r.out);
check(r.rc === 1 && d.total_failures === 150 && d.returned_failures === 100 && d.failure_limit === 100 && d.specifications[0].failures.length === 100, "WASM default failure limit 100 failed");
check(d.specifications[0].failures[0].guid === "G000000000000000000001" && d.specifications[0].failures[0].step_id === 1, "WASM GUID extraction failed");
instance.exports.idsbolt_wasm_set_max_failures(0);
r = runCheck(limIfc, limIds, "limit.ifc", "limit.ids");
d = JSON.parse(r.out);
check(r.rc === 1 && d.failure_limit === 0 && d.total_failures === 150 && d.returned_failures === 150 && d.specifications[0].failures.length === 150, "WASM unlimited failures (0) failed");
instance.exports.idsbolt_wasm_set_max_failures(100);
// max file MB guard: 1 MB limit rejects the ~500 KB limit fixture? Use 0 MB -> rejects any non-empty file? 0 = unlimited, so test a file > cap by temporarily using 1 MB and a 1.5 MB buffer.
const bigIfc = Buffer.concat([limIfc, Buffer.alloc(1024 * 1024 + 100, 0x20)]);
instance.exports.idsbolt_wasm_set_max_file_mb(1);
r = runCheck(bigIfc, limIds, "big.ifc", "limit.ids");
check(r.rc === 2 && r.out.includes("IFC file too large"), "WASM max file MB guard did not reject oversize input: rc=" + r.rc + " out=" + r.out.slice(0, 120));
instance.exports.idsbolt_wasm_set_max_file_mb(200);
console.log("WASM ABI v2 tests: max-failures (100 / 0 unlimited), GUID, max-file-mb guard done");

// --- real model timing, in-memory ---
const modelPath = join(SHOCK, "downloads/real_ifc/Schependomlaan.ifc");
const idsPath = join(SHOCK, "benchmarks/ids/merged_examples_suite.ids");
if (existsSync(modelPath) && existsSync(idsPath)) {
  const model = readFileSync(modelPath);
  const ids = readFileSync(idsPath);
  runCheck(model, ids, "Schependomlaan.ifc", "merged_examples_suite.ids");
  const times = [];
  let last;
  for (let i = 0; i < 5; i++) { last = runCheck(model, ids, "Schependomlaan.ifc", "merged_examples_suite.ids"); times.push(last.ms); }
  times.sort((a, b) => a - b);
  const doc = JSON.parse(last.out);
  console.log(`WASM API in-memory Schependomlaan (${(model.length / 1048576).toFixed(1)} MB) + 38 specs: median ${times[2].toFixed(1)} ms (min ${times[0].toFixed(1)}, max ${times[4].toFixed(1)}) | entities ${doc.entities} | ${doc.summary.passed}/${doc.summary.specifications} pass | total_failures ${doc.total_failures} returned ${doc.returned_failures} | rc ${last.rc}`);
  check(last.rc === 1 && doc.entities === 714485 && doc.summary.specifications === 38 && doc.total_failures >= doc.returned_failures, "Schependomlaan WASM check failed");
} else {
  console.log("Schependomlaan fixture not found, timing skipped");
}

console.log("WASM PARITY TEST:", failures.length === 0 ? "PASS" : "FAIL");
process.exit(failures.length === 0 ? 0 : 1);
