#!/usr/bin/env python3
"""AddressSanitizer + UndefinedBehaviorSanitizer run for IDS-Bolt 1.1.0.

Builds src/main.cpp with -fsanitize=address,undefined and runs:
  - official suite (334 cases): no sanitizer diagnostic, rc == production binary;
  - dirty corpus (49 cases): clean + byte-identical JSON (or identical rc 2);
  - 60 extra feature mutations (limit fixture + SARIF/HTML paths).
Usage: python3 tools/sanitizer_release.py [--asan-bin prebuilt]
"""
import argparse
import json
import os
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOLT = os.path.join(HERE, "idsbolt")
SUITE = os.path.abspath(os.path.join(HERE, "..", "..", "discovery_track_j_shock", "reference", "ids_repo",
                                     "Documentation", "ImplementersDocumentation", "TestCases"))
CORPUS = os.path.join(HERE, "corpus_dirty")
TMP = tempfile.mkdtemp(prefix="idsbolt_asan_")
ENV = dict(os.environ, OMP_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1", HIGHS_NUM_THREADS="1", HIGHS_THREADS="1",
           ASAN_OPTIONS="detect_leaks=0:abort_on_error=0:halt_on_error=1:print_summary=1",
           UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1")


def build_asan():
    out = os.path.join(TMP, "idsbolt_asan")
    compilers = []
    if os.path.exists("/opt/homebrew/opt/llvm/bin/clang++"):
        compilers.append(["/opt/homebrew/opt/llvm/bin/clang++", "-isysroot",
                          "/Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk"])
    compilers += [["clang++"], ["/usr/bin/clang++"], ["g++"]]
    for cxx in compilers:
        cmd = cxx + ["-O1", "-g", "-std=c++17", "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                     "-o", out, os.path.join(HERE, "src", "main.cpp")]
        p = subprocess.run(cmd, capture_output=True, text=True)
        if p.returncode == 0:
            print("ASan binary built with:", " ".join(cxx))
            return out
    raise RuntimeError("could not build sanitizer binary")


def bad_stderr(s):
    return any(m in s for m in ("AddressSanitizer", "UndefinedBehaviorSanitizer", "runtime error:", "SUMMARY: ", "Sanitizer"))


def run(binary, args, cwd=HERE, timeout=180):
    return subprocess.run([binary, *args], cwd=cwd, capture_output=True, text=True, timeout=timeout, env=ENV)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--asan-bin", default="")
    ap.add_argument("--out", default=os.path.join(HERE, "tests", "sanitizer_report.json"))
    args = ap.parse_args()
    asan = args.asan_bin or build_asan()
    rep = {"suite": {}, "dirty": {}, "features": {}, "issues": []}

    # official suite: rc parity + clean stderr
    cases = []
    if os.path.isdir(SUITE):
        for d in sorted(os.listdir(SUITE)):
            dd = os.path.join(SUITE, d)
            if not os.path.isdir(dd):
                continue
            for f in sorted(os.listdir(dd)):
                if f.endswith(".ifc"):
                    base = f[:-4]
                    if os.path.exists(os.path.join(dd, base + ".ids")):
                        cases.append((dd, base))
    t0 = time.perf_counter()
    ok = 0
    for dd, base in cases:
        ra = run(asan, ["check", os.path.join(dd, base + ".ifc"), os.path.join(dd, base + ".ids"), "--quiet"])
        rn = run(BOLT, ["check", os.path.join(dd, base + ".ifc"), os.path.join(dd, base + ".ids"), "--quiet"])
        if bad_stderr(ra.stderr) or ra.returncode not in (0, 1, 2) or ra.returncode != rn.returncode:
            rep["issues"].append({"kind": "suite", "case": base, "asan_rc": ra.returncode, "native_rc": rn.returncode,
                                  "stderr": ra.stderr[-500:]})
        else:
            ok += 1
    rep["suite"] = {"cases": len(cases), "clean_and_same_rc": ok, "issues": len(cases) - ok,
                    "seconds": round(time.perf_counter() - t0, 2)}
    print("suite: %d/%d clean + same rc, %.1fs" % (ok, len(cases), rep["suite"]["seconds"]), flush=True)

    # dirty corpus: clean + byte-identical JSON
    d_total = d_ok = 0
    t1 = time.perf_counter()
    for split in ("dev", "holdout"):
        d = os.path.join(CORPUS, split)
        for name in sorted(os.listdir(d)):
            cd = os.path.join(d, name)
            if not os.path.isdir(cd):
                continue
            d_total += 1
            ja = os.path.join(TMP, "a.json"); jn = os.path.join(TMP, "n.json")
            for p in (ja, jn):
                if os.path.exists(p):
                    os.remove(p)
            ra = run(asan, ["check", os.path.join(cd, "model.ifc"), os.path.join(cd, "spec.ids"), "--json", ja, "--quiet"])
            rn = run(BOLT, ["check", os.path.join(cd, "model.ifc"), os.path.join(cd, "spec.ids"), "--json", jn, "--quiet"])
            problem = None
            if bad_stderr(ra.stderr) or ra.returncode not in (0, 1, 2) or ra.returncode != rn.returncode:
                problem = {"case": name, "asan_rc": ra.returncode, "native_rc": rn.returncode, "stderr": ra.stderr[-500:]}
            elif ra.returncode in (0, 1):
                if open(ja, "rb").read() != open(jn, "rb").read():
                    problem = {"case": name, "reason": "json differs"}
            if problem:
                rep["issues"].append({"kind": "dirty", **problem})
            else:
                d_ok += 1
    rep["dirty"] = {"cases": d_total, "clean_and_identical": d_ok, "issues": d_total - d_ok,
                    "seconds": round(time.perf_counter() - t1, 2)}
    print("dirty corpus: %d/%d clean + byte-identical, %.1fs" % (d_ok, d_total, rep["dirty"]["seconds"]), flush=True)

    # feature paths: limit fixture via ASan with JSON+HTML+SARIF and --max-failures 0/7
    lim = os.path.join(HERE, "tests/fixtures/limit")
    f_ok = 0
    f_total = 0
    for extra in ([], ["--max-failures", "0"], ["--max-failures", "7"]):
        for tag, ifc, ids in (("limit", os.path.join(lim, "model.ifc"), os.path.join(lim, "spec.ids")),
                              ("fail", os.path.join(HERE, "tests/fixtures/fail/model.ifc"), os.path.join(HERE, "tests/fixtures/fail/spec.ids"))):
            f_total += 1
            jp, hp, sp = os.path.join(TMP, "f.json"), os.path.join(TMP, "f.html"), os.path.join(TMP, "f.sarif")
            ra = run(asan, ["check", ifc, ids, "--json", jp, "--html", hp, "--sarif", sp, "--quiet"] + extra)
            rn = run(BOLT, ["check", ifc, ids, "--json", os.path.join(TMP, "fn.json"), "--quiet"] + extra)
            if bad_stderr(ra.stderr) or ra.returncode != rn.returncode or ra.returncode not in (0, 1):
                rep["issues"].append({"kind": "feature", "case": tag + " " + " ".join(extra), "rc": ra.returncode, "stderr": ra.stderr[-400:]})
            else:
                try:
                    json.load(open(jp)); json.load(open(sp))
                    assert open(hp, "rb").read().lstrip().lower().startswith(b"<!doctype html>")
                    f_ok += 1
                except Exception as e:
                    rep["issues"].append({"kind": "feature", "case": tag + " " + " ".join(extra), "reason": str(e)})
    rep["features"] = {"cases": f_total, "ok": f_ok}
    print("feature paths: %d/%d clean, %.1fs" % (f_ok, f_total, time.perf_counter() - t1), flush=True)

    rep["ok"] = not rep["issues"]
    rep["sanitizer_binary"] = asan
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "w") as f:
        json.dump(rep, f, indent=1); f.write("\n")
    if rep["issues"]:
        print("ISSUES:", json.dumps(rep["issues"][:5], indent=1))
    print("SANITIZER RUN:", "PASS" if rep["ok"] else "FAIL")
    return 0 if rep["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
