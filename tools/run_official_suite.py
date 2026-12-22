#!/usr/bin/env python3
"""Run IDS-Bolt over the official buildingSMART IDS 1.0 test suite.

The suite itself is not bundled (CC BY-ND 4.0, external reference checkout).
Point --suite at a local checkout of buildingSMART/IDS:
  <repo>/Documentation/ImplementersDocumentation/TestCases
Oracle: pass-* must exit 0; every other case must exit 1 (invalid-* included).
Exit code 0 iff all cases match. Single-threaded, sequential.
"""
import argparse
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_SUITE = os.path.abspath(
    os.path.join(HERE, "..", "..", "discovery_track_j_shock", "reference", "ids_repo",
                 "Documentation", "ImplementersDocumentation", "TestCases")
)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", default=os.path.join(HERE, "idsbolt"))
    ap.add_argument("--suite", default=DEFAULT_SUITE)
    ap.add_argument("--out", default="")
    args = ap.parse_args()
    if not os.path.isdir(args.suite):
        print("suite directory not found: " + args.suite, file=sys.stderr)
        return 2
    cases = []
    for d in sorted(os.listdir(args.suite)):
        dd = os.path.join(args.suite, d)
        if not os.path.isdir(dd):
            continue
        for f in sorted(os.listdir(dd)):
            if f.endswith(".ids"):
                base = f[:-4]
                if os.path.exists(os.path.join(dd, base + ".ifc")):
                    cases.append((dd, base))
    results = []
    t0 = time.perf_counter()
    for dd, base in cases:
        ifc = os.path.join(dd, base + ".ifc")
        ids = os.path.join(dd, base + ".ids")
        try:
            p = subprocess.run([args.bin, "check", ifc, ids, "--quiet"], capture_output=True,
                               text=True, timeout=30)
            rc = p.returncode
            err = p.stderr.strip()[:200]
        except subprocess.TimeoutExpired:
            rc, err = 124, "timeout"
        expect_pass = base.startswith("pass-")
        matched = (rc == 0) == expect_pass and rc in (0, 1)
        results.append({"case": base, "dir": os.path.basename(dd), "expected_pass": expect_pass,
                        "exit_code": rc, "matched": matched, "error": err})
    matched = sum(r["matched"] for r in results)
    summary = {
        "suite": "buildingSMART IDS 1.0 official test cases",
        "binary": args.bin,
        "cases": len(results),
        "matched": matched,
        "match_rate": round(matched / len(results), 4) if results else 0,
        "positive": sum(r["expected_pass"] for r in results),
        "positive_matched": sum(r["matched"] and r["expected_pass"] for r in results),
        "negative": sum(not r["expected_pass"] for r in results),
        "negative_matched": sum(r["matched"] and not r["expected_pass"] for r in results),
        "mismatches": [r for r in results if not r["matched"]],
        "errors": [r for r in results if r["exit_code"] not in (0, 1)],
        "total_seconds": round(time.perf_counter() - t0, 3),
    }
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            json.dump({"summary": summary, "results": results}, f, indent=1)
    print(json.dumps(summary, indent=1))
    return 0 if matched == len(results) and results else 1


if __name__ == "__main__":
    raise SystemExit(main())
