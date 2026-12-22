#!/usr/bin/env python3
"""Deterministic mutation fuzz regression for IDS-Bolt 1.1.0 (>= 2000 inputs, default 2000).

Exercises the new exports on every run: --json, --html, --sarif, --max-failures 25, --max-mb 50.
Invariants per run (timeout 10 s, fresh process, no network):
  - exit code in {0, 1, 2}; never a signal/timeout; no ASan/UBSan diagnostics in stderr;
  - rc 2 => stderr starts with "error:" and no JSON/HTML/SARIF output files exist;
  - rc 0/1 => JSON is valid with passed/specifications/structured failures, SARIF parses with
    version 2.1.0 and results <= 25, HTML starts with <!doctype html>.
Usage: python3 tools/fuzz_release.py [N] [SEED] [OUT_JSON]
"""
import hashlib
import json
import os
import random
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOLT = os.environ.get("IDSBOLT_BIN", os.path.join(HERE, "idsbolt"))
CORPUS = os.path.join(HERE, "corpus_dirty")
ENV = dict(os.environ, OMP_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1", HIGHS_NUM_THREADS="1", HIGHS_THREADS="1")
SEED = 20261221
N = 2000


def seeds():
    out = []
    for split in ("dev", "holdout"):
        d = os.path.join(CORPUS, split)
        for name in sorted(os.listdir(d)):
            c = os.path.join(d, name)
            if os.path.isdir(c):
                m = open(os.path.join(c, "model.ifc"), "rb").read()
                s = open(os.path.join(c, "spec.ids"), "rb").read()
                if 20 <= len(m) <= 5000:
                    out.append((name, m, s))
    return out


def mutate(rng, data, is_xml):
    data = bytearray(data)
    op = rng.randrange(8)
    if op == 0 and len(data) > 4:
        data = data[:rng.randrange(1, len(data))]
    elif op == 1 and data:
        for _ in range(rng.randint(1, 4)):
            i = rng.randrange(len(data))
            data[i] = rng.randrange(256)
    elif op == 2 and len(data) > 8:
        i = rng.randrange(len(data) - 2)
        j = min(len(data), i + rng.randint(1, max(1, len(data) // 8)))
        del data[i:j]
    elif op == 3:
        tok = rng.choice([b"#", b";", b"'", b'"', b"(", b")", b"<", b">", b"&", b"\x00", b"\xff", b"/*", b"*/",
                          b"(", b"<bogus/>", b"</", b"<a>", b"99" * 20, b"IFCWALL(", b"GUIDGUIDGUIDGUIDGUIDGU"])
        i = rng.randrange(len(data) + 1)
        data[i:i] = tok
    elif op == 4 and len(data) > 8:
        i = rng.randrange(len(data) - 2)
        j = min(len(data), i + rng.randint(1, min(40, len(data) // 4)))
        chunk = bytes(data[i:j])
        k = rng.randrange(len(data) + 1)
        data[k:k] = chunk
    elif op == 5 and len(data) > 8:
        i = rng.randrange(len(data) - 2)
        j = min(len(data), i + rng.randint(1, min(20, len(data) // 4)))
        data[i:j] = bytes(rng.randrange(256) for _ in range(j - i))
    elif op == 6 and data:
        i = rng.randrange(len(data))
        j = min(len(data), i + rng.randint(1, 20))
        data[i:j] = bytes(data[i:j]).upper() if rng.random() < 0.5 else bytes(data[i:j]).lower()
    elif is_xml:
        for _ in range(rng.randint(1, 3)):
            tok = rng.choice([b"<", b">", b"/", b"=", b'"', b"&", b"]]>"])
            i = rng.randrange(len(data) + 1)
            data[i:i] = tok
    else:
        for _ in range(rng.randint(1, 3)):
            tok = rng.choice([b"(", b")", b",", b"'", b";", b"#", b"$", b"*", b"."])
            i = rng.randrange(len(data) + 1)
            data[i:i] = tok
    return bytes(data)


def main():
    global N, SEED
    if len(sys.argv) > 1:
        N = int(sys.argv[1])
    if len(sys.argv) > 2:
        SEED = int(sys.argv[2])
    outpath = sys.argv[3] if len(sys.argv) > 3 else os.path.join(HERE, "tests", "fuzz_report.json")
    rng = random.Random(SEED)
    base = seeds()
    tmp = tempfile.mkdtemp(prefix="idsbolt_fuzz_")
    violations = []
    counts = {"0": 0, "1": 0, "2": 0}
    t0 = time.perf_counter()
    max_s = 0.0
    for i in range(N):
        _, m, s = rng.choice(base)
        kind = rng.randrange(10)
        if kind < 5:
            mm, ss = mutate(rng, m, False), s
            target = "ifc"
        elif kind < 9:
            mm, ss = m, mutate(rng, s, True)
            target = "ids"
        else:
            mm, ss = mutate(rng, m, False), mutate(rng, s, True)
            target = "both"
        mp = os.path.join(tmp, "m.ifc")
        sp = os.path.join(tmp, "s.ids")
        jp = os.path.join(tmp, "o.json")
        hp = os.path.join(tmp, "o.html")
        sap = os.path.join(tmp, "o.sarif")
        for p in (jp, hp, sap):
            if os.path.exists(p):
                os.remove(p)
        open(mp, "wb").write(mm)
        open(sp, "wb").write(ss)
        t = time.perf_counter()
        try:
            r = subprocess.run(["nice", "-n", "15", BOLT, "check", "m.ifc", "s.ids", "--json", "o.json", "--html", "o.html",
                                "--sarif", "o.sarif", "--max-failures", "25", "--max-mb", "50", "--quiet"],
                               cwd=tmp, capture_output=True, timeout=10, env=ENV)
            dt = time.perf_counter() - t
            max_s = max(max_s, dt)
            rc = r.returncode
            err = r.stderr.decode("utf-8", "replace")
        except subprocess.TimeoutExpired:
            violations.append({"i": i, "target": target, "reason": "timeout > 10s"})
            continue
        if any(m in err for m in ("AddressSanitizer", "UndefinedBehaviorSanitizer", "runtime error:")):
            violations.append({"i": i, "target": target, "reason": "sanitizer diagnostic", "stderr": err[-300:]})
            continue
        if rc not in (0, 1, 2):
            violations.append({"i": i, "target": target, "reason": "bad exit code %r" % rc, "stderr": err[:160]})
            continue
        counts[str(rc)] += 1
        if rc == 2:
            if not err.startswith("error:"):
                violations.append({"i": i, "target": target, "reason": "exit 2 without error: prefix", "stderr": err[:160]})
            if any(os.path.exists(p) for p in (jp, hp, sap)):
                violations.append({"i": i, "target": target, "reason": "exit 2 wrote an output file"})
        else:
            if not (os.path.exists(jp) and os.path.exists(hp) and os.path.exists(sap)):
                violations.append({"i": i, "target": target, "reason": "rc %d missing output files" % rc})
                continue
            try:
                doc = json.load(open(jp))
                if not isinstance(doc.get("passed"), bool) or not isinstance(doc.get("specifications"), list):
                    violations.append({"i": i, "target": target, "reason": "JSON missing passed/specifications"})
                if doc.get("returned_failures") != sum(len(sp.get("failures", [])) for sp in doc["specifications"]):
                    violations.append({"i": i, "target": target, "reason": "JSON returned_failures inconsistent"})
                if doc.get("returned_failures", 0) > 25:
                    violations.append({"i": i, "target": target, "reason": "JSON exceeded max-failures 25"})
                sarif = json.load(open(sap))
                if sarif.get("version") != "2.1.0" or len(sarif.get("runs", [])) != 1:
                    violations.append({"i": i, "target": target, "reason": "SARIF top-level invalid"})
                elif len(sarif["runs"][0].get("results", [])) > 25:
                    violations.append({"i": i, "target": target, "reason": "SARIF exceeded max-failures 25"})
                html = open(hp, "rb").read()
                if not html.lstrip().lower().startswith(b"<!doctype html>"):
                    violations.append({"i": i, "target": target, "reason": "HTML report malformed"})
            except Exception as e:
                violations.append({"i": i, "target": target, "reason": "invalid output: %s" % e})
    total_s = time.perf_counter() - t0
    rep = {"seed": SEED, "cases": N, "seed_files": len(base), "exit_counts": counts,
           "max_run_s": round(max_s, 4), "total_s": round(total_s, 3), "violations": violations[:20],
           "violation_count": len(violations), "ok": not violations,
           "sha256_of_report_recipe": hashlib.sha256(("%d:%d" % (SEED, N)).encode()).hexdigest()}
    os.makedirs(os.path.dirname(outpath), exist_ok=True)
    with open(outpath, "w", encoding="utf-8") as f:
        json.dump(rep, f, indent=1)
        f.write("\n")
    print(json.dumps({k: v for k, v in rep.items() if k != "violations"}, indent=1))
    if violations:
        print("VIOLATIONS:", json.dumps(violations[:5], indent=1))
    return 0 if not violations else 1


if __name__ == "__main__":
    sys.exit(main())
