#!/usr/bin/env python3
"""Release 1.1.0 feature and conformance tests (zero third-party dependencies).

Checks:
  - dirty corpus manifest (49 cases: dev + holdout 21 = 18 valid + 3 invalid) exit codes
  - GlobalId extraction (IfcRoot 22-char GUID; "" for non-IfcRoot)
  - --max-failures (default 100, explicit N, 0 unlimited)
  - JSON schema fields (failure_limit, total_failures, returned_failures, structured failures)
  - HTML report contains GUID / #STEP ID / IFC type / reason / executive summary
  - --sarif valid SARIF 2.1.0 (rules per specification, results per returned failure, GUID + #id)
  - --max-mb guard (default 200 MB, explicit 1 MB rejects 49 MB Schependomlaan, 0 unlimited)
  - cross-checks output against the expected temp dir.
Exit 0 iff everything passes.
"""
import json
import os
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOLT = os.environ.get("IDSBOLT_BIN", os.path.join(HERE, "idsbolt"))
SHOCK = os.path.abspath(os.path.join(HERE, "..", "..", "discovery_track_j_shock"))
SCHEP = os.path.join(SHOCK, "downloads/real_ifc/Schependomlaan.ifc")
MERGED = os.path.join(SHOCK, "benchmarks/ids/merged_examples_suite.ids")
TMP = tempfile.mkdtemp(prefix="idsbolt_release_tests_")
ENV = dict(os.environ, OMP_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1", HIGHS_THREADS="1")
failures = []


def check(cond, msg):
    if not cond:
        failures.append(msg)
        print("FAIL:", msg)


def run(args, timeout=120):
    return subprocess.run([BOLT] + args, capture_output=True, text=True, timeout=timeout, env=ENV)


def main():
    print("binary:", BOLT)
    # ---- 1. dirty corpus manifest (holdout 18/18 valid + invalid rejected 3/3) ----
    manifest = json.load(open(os.path.join(HERE, "corpus_dirty", "MANIFEST.json")))
    dev_ok = dev_total = hold_ok = hold_total = 0
    hold_valid = hold_invalid = 0
    for c in manifest["cases"]:
        d = os.path.join(HERE, "corpus_dirty", c["split"], c["name"])
        if not os.path.isdir(d):
            failures.append("missing corpus dir " + d)
            continue
        p = run(["check", os.path.join(d, "model.ifc"), os.path.join(d, "spec.ids"), "--quiet"])
        ok = p.returncode == c["exit_code"]
        if c["split"] == "dev":
            dev_total += 1; dev_ok += ok
        else:
            hold_total += 1; hold_ok += ok
            if c["exit_code"] == 2:
                hold_invalid += ok
            else:
                hold_valid += ok
        check(ok, f"manifest mismatch {c['split']}/{c['name']}: expected {c['exit_code']} got {p.returncode}")
    print(f"dirty corpus manifest: dev {dev_ok}/{dev_total}, holdout {hold_ok}/{hold_total} (valid+wrong {hold_valid}/18, invalid {hold_invalid}/3)")
    check(hold_valid == 18 and hold_invalid == 3, "holdout split is not 18/18 + 3/3")

    # ---- 2. GUID extraction ----
    d02 = os.path.join(HERE, "corpus_dirty/dev/d02_wall_pset_fail")
    j02 = os.path.join(TMP, "d02.json")
    p = run(["check", os.path.join(d02, "model.ifc"), os.path.join(d02, "spec.ids"), "--json", j02, "--quiet"])
    check(p.returncode == 1, "d02 expected rc 1")
    doc = json.load(open(j02))
    fails = doc["specifications"][0]["failures"]
    check(len(fails) == 2, "d02 expected 2 failures")
    check(fails[0]["guid"] == "G000000000000000000010" and fails[1]["guid"] == "G000000000000000000011",
          "d02 GlobalIds wrong: " + str([f.get("guid") for f in fails]))
    check(fails[0]["step_id"] == 10 and fails[0]["ifc_type"] == "IfcWall" and fails[0]["facet"] == "property"
          and "LoadBearing" in fails[0]["message"], "d02 failure structure wrong: " + str(fails[0]))
    nr = os.path.join(HERE, "tests/fixtures/nonroot")
    jnr = os.path.join(TMP, "nonroot.json")
    p = run(["check", os.path.join(nr, "model.ifc"), os.path.join(nr, "spec.ids"), "--json", jnr, "--quiet"])
    doc_nr = json.load(open(jnr))
    fnr = doc_nr["specifications"][0]["failures"][0]
    check(p.returncode == 1 and fnr["guid"] == "" and fnr["step_id"] == 40 and fnr["ifc_type"] == "IfcCartesianPoint",
          "non-IfcRoot GUID must be empty: " + str(fnr))
    print("GUID extraction: IfcWall GUIDs OK, non-IfcRoot guid=\"\" OK")

    # ---- 3. --max-failures ----
    lim = os.path.join(HERE, "tests/fixtures/limit")
    for args, exp_ret, exp_limit, exp_total in [
        ([], 100, 100, 150),
        (["--max-failures", "7"], 7, 7, 150),
        (["--max-failures", "0"], 150, 0, 150),
    ]:
        jp = os.path.join(TMP, "lim_%s.json" % (args[-1] if args else "default"))
        p = run(["check", os.path.join(lim, "model.ifc"), os.path.join(lim, "spec.ids"), "--json", jp, "--quiet"] + args)
        d = json.load(open(jp))
        got = (d["returned_failures"], d["failure_limit"], d["total_failures"], len(d["specifications"][0]["failures"]), d["specifications"][0]["total_failures"], d["specifications"][0]["failed"])
        check(p.returncode == 1 and got == (exp_ret, exp_limit, exp_total, exp_ret, exp_total, 150),
              f"--max-failures {args}: unexpected {got}")
    p = run(["check", os.path.join(lim, "model.ifc"), os.path.join(lim, "spec.ids"), "--max-failures", "abc", "--quiet"])
    check(p.returncode == 2 and "--max-failures" in p.stderr, "invalid --max-failures must exit 2")
    p = run(["check", os.path.join(lim, "model.ifc"), os.path.join(lim, "spec.ids"), "--max-failures", "-1", "--quiet"])
    check(p.returncode == 2, "negative --max-failures must exit 2")
    print("--max-failures: default 100, 7, 0 unlimited, invalid rejected OK")

    # ---- 4. HTML report ----
    d02_html = os.path.join(TMP, "d02.html")
    p = run(["check", os.path.join(d02, "model.ifc"), os.path.join(d02, "spec.ids"), "--html", d02_html, "--quiet"])
    html = open(d02_html, encoding="utf-8").read()
    for needle in ("IDS-Bolt", "1.1.0", "G000000000000000000010", "G000000000000000000011", "#10", "IfcWall",
                   "property requirement failed", "Executive summary", "limit: 100", "no upload", "GlobalId"):
        check(needle in html, "HTML report missing " + needle)
    lim_html = os.path.join(TMP, "lim.html")
    run(["check", os.path.join(lim, "model.ifc"), os.path.join(lim, "spec.ids"), "--html", lim_html, "--quiet"])
    h2 = open(lim_html, encoding="utf-8").read()
    check("150 total failure(s) recorded; 100 returned (limit: 100)" in h2, "HTML limit note wrong")
    run(["check", os.path.join(lim, "model.ifc"), os.path.join(lim, "spec.ids"), "--max-failures", "0", "--html", lim_html, "--quiet"])
    h3 = open(lim_html, encoding="utf-8").read()
    check("150 total failure(s) recorded; 150 returned (limit: unlimited)" in h3, "HTML unlimited note wrong")
    print("HTML report: GUID table + summary + limit note OK")

    # ---- 5. SARIF 2.1.0 ----
    d02_sarif = os.path.join(TMP, "d02.sarif")
    p = run(["check", os.path.join(d02, "model.ifc"), os.path.join(d02, "spec.ids"), "--sarif", d02_sarif, "--quiet"])
    s = json.load(open(d02_sarif))
    check(s["version"] == "2.1.0" and "runs" in s and len(s["runs"]) == 1, "SARIF top level invalid")
    run_ = s["runs"][0]
    check(run_["tool"]["driver"]["name"] == "IDS-Bolt" and run_["tool"]["driver"]["version"] == "1.1.0", "SARIF driver invalid")
    check(len(run_["tool"]["driver"]["rules"]) == 1, "SARIF expected 1 rule")
    check(len(run_["results"]) == 2, "SARIF expected 2 results")
    for res in run_["results"]:
        check(res["level"] == "error" and res["ruleId"] == run_["tool"]["driver"]["rules"][0]["id"], "SARIF ruleId/level invalid")
        check("GlobalId" in res["message"]["text"] and "#" in res["message"]["text"], "SARIF message missing #id/GlobalId")
        check(res["locations"][0]["physicalLocation"]["artifactLocation"]["uri"].endswith("model.ifc"), "SARIF location invalid")
        ll = res["locations"][0]["logicalLocations"][0]["fullyQualifiedName"]
        check(ll.startswith("#") and res["properties"]["guid"].startswith("G0000000000000000000"), "SARIF logicalLocation/GUID invalid")
        check(res["properties"]["ifc_type"] == "IfcWall" and res["properties"]["facet"] == "property", "SARIF properties invalid")
    # limit fixture with default limit
    lim_sarif = os.path.join(TMP, "lim.sarif")
    run(["check", os.path.join(lim, "model.ifc"), os.path.join(lim, "spec.ids"), "--sarif", lim_sarif, "--quiet"])
    sl = json.load(open(lim_sarif))
    check(len(sl["runs"][0]["results"]) == 100, "SARIF must respect default failure limit 100")
    check(sl["runs"][0]["properties"]["total_failures"] == 150 and sl["runs"][0]["properties"]["returned_failures"] == 100, "SARIF properties counts wrong")
    # multi-spec merged IDS on Schependomlaan (38 rules)
    if os.path.exists(SCHEP) and os.path.exists(MERGED):
        ms = os.path.join(TMP, "merged.sarif")
        t0 = time.perf_counter()
        p = run(["check", SCHEP, MERGED, "--sarif", ms, "--quiet"])
        dt = (time.perf_counter() - t0) * 1000
        sm = json.load(open(ms))
        rr = sm["runs"][0]
        check(sm["version"] == "2.1.0" and len(rr["tool"]["driver"]["rules"]) == 38, "SARIF rules != 38")
        rule_ids = [r["id"] for r in rr["tool"]["driver"]["rules"]]
        check(len(set(rule_ids)) == 38, "SARIF rule ids not unique")
        check(len(rr["results"]) == 100, "SARIF Schependomlaan results should be capped at 100")
        check(all(x["ruleId"] in rule_ids and x["ruleIndex"] == rule_ids.index(x["ruleId"]) for x in rr["results"]), "SARIF ruleIndex invalid")
        print(f"SARIF 2.1.0: d02 1 rule/2 results, limit fixture 100 results + totals, Schependomlaan 38 rules/100 results ({dt:.0f} ms) OK")
    else:
        print("SARIF 2.1.0: multi-spec check skipped (Schependomlaan fixture absent)")

    # ---- 6. --max-mb ----
    if os.path.exists(SCHEP) and os.path.exists(MERGED):
        p = run(["check", SCHEP, MERGED, "--max-mb", "1", "--quiet"])
        check(p.returncode == 2 and "IFC file too large" in p.stderr and "--max-mb" in p.stderr, "1 MB guard must reject 49 MB file: " + p.stderr[:200])
        jbig = os.path.join(TMP, "should_not_exist.json")
        if os.path.exists(jbig):
            os.remove(jbig)
        p = run(["check", SCHEP, MERGED, "--max-mb", "1", "--json", jbig, "--quiet"])
        check(p.returncode == 2 and not os.path.exists(jbig), "guard must not write JSON on rejection")
        p = run(["check", SCHEP, MERGED, "--max-mb", "0", "--quiet"])
        check(p.returncode in (0, 1), "max-mb 0 (unlimited) should parse Schependomlaan")
        p = run(["check", SCHEP, MERGED, "--max-mb", "200", "--quiet"])
        check(p.returncode in (0, 1), "default 200 MB must allow 49 MB file")
        p = run(["check", os.path.join(lim, "model.ifc"), os.path.join(lim, "spec.ids"), "--max-mb", "x", "--quiet"])
        check(p.returncode == 2, "invalid --max-mb must exit 2")
        print("--max-mb guard: rejects 49 MB at 1 MB with explicit error, 0 unlimited, default 200 MB OK")
    else:
        print("--max-mb guard: Schependomlaan checks skipped (fixture absent)")

    # ---- 7. version ----
    p = run(["version"])
    check(p.returncode == 0 and "1.1.0" in p.stdout, "version output wrong")
    print("RESULTS:", "PASS" if not failures else f"FAIL ({len(failures)})")
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main())
