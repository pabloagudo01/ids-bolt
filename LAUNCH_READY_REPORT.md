# LAUNCH_READY_REPORT — IDS-Bolt 1.1.0 static launch package

## Verdict

**`READY_FOR_STATIC_LAUNCH`**

IDS-Bolt 1.1.0 is live as a €0 static site on GitHub Pages and released on GitHub. Every job runnable from this environment is green: official buildingSMART IDS 1.0 suite **334/334** native and **334/334** WASM (byte-identical JSON + exit codes), holdout **18/18** (+3/3 invalid rejected), 2,000-input fuzz with 0 violations, ASan/UBSan clean, Chrome headless end-to-end on the live production URL with **0 external requests** and **0 console errors**, and GitHub Actions native builds on Windows x64 MSVC, Linux x64 GCC, macOS arm64 Clang plus WASM parity.

- **Live site:** https://pabloagudo01.github.io/ids-bolt/
- **Repository:** https://github.com/pabloagudo01/ids-bolt
- **Release v1.1.0:** https://github.com/pabloagudo01/ids-bolt/releases/tag/v1.1.0
- **Offline standalone:** https://pabloagudo01.github.io/ids-bolt/idsbolt_standalone.html
- **Live evidence JSON:** [`logs/evidence/live_launch_verification.json`](logs/evidence/live_launch_verification.json)

Remaining human-only steps (Google Search Console + 2–3 neutral OpenBIM directory listings) are in [`HUMAN_LAUNCH_CHECKLIST.md`](HUMAN_LAUNCH_CHECKLIST.md). No outreach, social posts, backend, paid services or personal email were used.

## 1. Exact site sizes (raw and gzip)

`site/` is deterministic (rebuilt twice, identical SHA-256). Sizes below are for the live configuration and match the bytes served by GitHub Pages (SHA-256 verified in the live HTTP checks):

| File in `site/` | Raw bytes | Gzip bytes | SHA-256 (16-hex prefix) |
|---|---:|---:|---|
| `index.html` | 52,231 | 16,415 | `fac5ec48f635ad68` |
| `idsbolt_standalone.html` | 1,095,935 | 305,013 | `453ae5dae6d697ef` |
| `idsbolt_api.wasm` | 782,743 | 191,760 | `1c219dc2f1f9d96d` |
| `robots.txt` | 84 | 99 | `31ce60a2c8d45e1d` |
| `sitemap.xml` | 231 | 189 | `fced87e05ad533de` |
| `.nojekyll` | 0 | 20 | `e3b0c44298fc1c14` |
| **Total** | **1,931,224** | **513,496** | |

Online app (`index.html` + `idsbolt_api.wasm`): 834,974 B raw / 208,175 B gzip. The standalone file is 1,095,935 B raw / 305,013 B gzip and needs no server or second request.

## 2. Configuration, SEO, privacy and launch copy

- `launch.config.json` contains the real public values: `repo_url = https://github.com/pabloagudo01/ids-bolt`, `site_url = https://pabloagudo01.github.io/ids-bolt`, empty `contact_email`.
- Because no personal email is published, the Pro/team CTA (`#proCta`) opens a **prefilled public GitHub issue** (`https://github.com/pabloagudo01/ids-bolt/issues/new?title=…&body=…`) and no `mailto:` link is generated. The secondary CTA opens the GitHub Issues list.
- Grep audit on every tracked file and all of `site/`: **0 occurrences** of the old placeholder tokens, the sample domain, `mailto:`, local absolute user paths, e-mail addresses or tokens/private keys. Public repo tree audited with `git grep --cached` (including binary scan for absolute home paths).
- `tools/patch_wasm_paths.py` (called from `build_wasm.sh`) removes an upstream wasi-sdk libcxxabi assertion filename containing a build-host home path from the WASM binaries in place (same byte length, zero-padded; WASM compiles and passes full parity after patching).
- SEO in `site/index.html`: `<title>`, meta description, keywords, canonical, OpenGraph, Twitter card, JSON-LD `SoftwareApplication` (free offer, EUR 0). Literal phrases: *“offline buildingSMART IDS 1.0 validator”* (7×), *“private IFC IDS checker in browser”* (7×), *“no upload IFC validation”* (6×).
- `site/robots.txt` (Allow all + real sitemap URL) and `site/sitemap.xml` (real live URL) verified live; `.nojekyll` present.
- Comparison/proof section: **IDS-Bolt 334/334** vs **IfcTester 0.9.0 / IfcOpenShell 0.9.0.post1 312/334** (21 wrong + 1 crash), 49 MB Schependomlaan in ~200 ms in-tab in Chrome, 6.55× conservative in-process speedup, and honest limits (`totalDigits`, `fractionDigits`, `whiteSpace` not enforced).
- Free vs Pro table is honest: Pro is “a plan, not a product on sale”; SARIF is included in the free beta CLI. Legal footer: independent implementation of the open buildingSMART IDS 1.0 specification, not affiliated with/endorsed by buildingSMART International, beta “as is”, no SLA.
- All untrusted strings are rendered with `textContent`/`escHtml`; `innerHTML` occurrences in `site_src/app.js` and `site_src/index.template.html`: **0**. All CSS/JS inline, no CDN/fonts/analytics; online page fetches only same-origin `idsbolt_api.wasm`; standalone embeds WASM as base64.

## 3. Local engine, conformance and robustness verification

All runs used `nice -n 15`, `OMP_NUM_THREADS=1`, `OPENBLAS_NUM_THREADS=1` (and `HIGHS_THREADS=1` in test scripts).

| Check | Result | Evidence |
|---|---|---|
| Official buildingSMART IDS 1.0 suite, native CLI | **334/334** (187/187 positive, 147/147 negative; 0 errors) | `python3 tools/run_official_suite.py` |
| Official suite, WASM API vs native | **334/334** oracle matched AND **334/334** exit code + JSON **byte-identical** | `node tools/wasm_parity.mjs` |
| Dirty corpus (dev + holdout), native | **49/49** manifest exit codes match | `python3 tools/test_release.py` → `RESULTS: PASS` |
| Holdout split | **18/18** valid/wrong verdicts + **3/3** invalid inputs rejected | `corpus_dirty/MANIFEST.json` |
| Dirty corpus, WASM API vs native | **49/49** byte-identical JSON/exit code | `node tools/wasm_parity.mjs` |
| WASM ABI v2 setters | `idsbolt_abi_version()==2`; max-failures 100 then 0 (150/150); max-file-mb=1 rejects oversize buffer with explicit error | `node tools/wasm_parity.mjs` |
| Mutation fuzz (≥2,000) | **2,000 inputs / 0 violations** (JSON+HTML+SARIF+limits) | `tests/fuzz_report.json` |
| ASan + UBSan native build | **334/334** suite clean + same rc; **49/49** dirty clean + byte-identical; **6/6** feature paths clean | `tests/sanitizer_release.py` → PASS |
| CMake native build | configured + built, `ctest` 1/1 `idsbolt_version` passed | `build-cmake/idsbolt`, `CMakeLists.txt` |
| WASM build | `idsbolt.wasm` 869,029 B + `idsbolt_api.wasm` 782,743 B (wasi-sdk 35, wasm32-wasip1) | `build_wasm.sh` |
| Node WASM API on 49 MB Schependomlaan + 38 specs | median **~166–182 ms** in-memory, 714,485 entities, 18/38 pass, 7,832 total failures | `node tools/wasm_parity.mjs` |

### 1.1.0 features verified (`tools/test_release.py`)

- **GlobalId extraction**: `IfcWall` failures carry `guid=G000000000000000000010/…011`, `step_id=10/11`, `ifc_type=IfcWall`, facet + full reason; non-`IfcRoot` (`IfcCartesianPoint`) returns `guid=""`; present in JSON, HTML report, SARIF and WASM API.
- **`--max-failures`**: 150-failure fixture returns 100 by default (`total_failures=150`, `returned_failures=100`, `failure_limit=100`), 7 with `--max-failures 7`, 150 with `--max-failures 0`; invalid/negative exit 2. HTML/SARIF respect the same limit and show totals.
- **JSON schema**: top-level `failure_limit`, `total_failures`, `returned_failures`; failures are objects `{step_id, guid, ifc_type, facet, message}`; spec-level failures use `facet="specification"`, `step_id=0`, `guid=""`.
- **HTML native report**: executive summary, limit note, GUID / `#STEP ID` / IFC type / Facet / Reason table, version 1.1.0, no-upload note.
- **SARIF 2.1.0 (`--sarif`)**: 1 rule per specification, results for returned failures with `#id` + GlobalId, physical/logical location and `properties`; 2 results on FAIL sample, 100 on 150-failure fixture, 38 rules / 100 results on Schependomlaan.
- **`--max-mb`**: `--max-mb 1` rejects 49 MB file (exit 2, explicit error mentioning `--max-mb`, no JSON written); `--max-mb 0` parses it; default 200 MB allows it; invalid exits 2.
- **64-bit file I/O**: `_fseeki64`/`_ftelli64` under `_WIN32`; `fseeko`/`ftello` on POSIX/WASI; no 32-bit `fseek`/`ftell` remains in `src/step.hpp`.

## 4. Live production verification (https://pabloagudo01.github.io/ids-bolt/)

Driver: `node tools/live_site_test.mjs` (stock Chrome headless 159.0.8154.113 + HTTP checks). Full machine-readable results: [`logs/evidence/live_launch_verification.json`](logs/evidence/live_launch_verification.json) → `ok: true`, `failures: []`.

### HTTP checks (GitHub Pages)

| URL | HTTP | Content-Type | Bytes | Notes |
|---|---|---:|---:|---|
| `/` | **200** | `text/html; charset=utf-8` | 52,231 | title/meta/JSON-LD present, samples + GitHub Issue CTA, no placeholders/mailto |
| `/robots.txt` | **200** | `text/plain; charset=utf-8` | 84 | `Sitemap: https://pabloagudo01.github.io/ids-bolt/sitemap.xml` |
| `/sitemap.xml` | **200** | `application/xml` | 231 | `<loc>https://pabloagudo01.github.io/ids-bolt/</loc>` |
| `/idsbolt_api.wasm` | **200** | `application/wasm` | 782,743 | SHA-256 `1c219dc2…` matches local `site/` byte-for-byte |
| `/idsbolt_standalone.html` | **200** | `text/html; charset=utf-8` | 1,095,935 | SHA-256 `453ae5da…` matches local `site/` byte-for-byte |

### Chrome headless flows on the live URL

| Flow | Result |
|---|---|
| `Load sample: PASS` | badge **PASS**, “Nothing was uploaded” local note |
| `Load sample: FAIL` | badge **FAIL**, 2 failure rows with GlobalId `G000000000000000000010/…011`, `#10/#11`, `IfcWall`, facet + exact reason; headers Specification / GlobalId / #STEP ID / IFC type / Facet / Reason |
| Search filter | GUID → 1 row, `IfcWall` → 2 rows, no match → 0 rows |
| 150-failure fixture | UI default limit shows 100/150 + notice; selecting “All (0)” shows 150; CSV/JSON exports re-run at limit 0 with all 150 failures |
| Drag & drop `.ifc` | synthetic drop updates filename to `dropped.ifc` |
| >200 MB warning | synthetic 201 MB metadata shows explicit amber warning; 49 MB file shows no warning |
| **49 MB Schependomlaan.ifc + 38 specs** | **FAIL**, **18 / 38** specs pass, 714,485 entities, **201.4 ms in-tab**, 666 ms wall incl. file read, 7,832 total failures, UI first 100 with notice; first row GUID `344O7vICcwH8qAEnwJDjSU` / `#56` / `IfcProject` / `attribute` / exact reason |
| Download CSV (Schependomlaan, limit 0 re-run) | 1,188,507 B, 7,851 lines = header + 7,832 FAIL rows + 18 PASS spec rows; header `spec_name,status,guid,step_id,ifc_type,facet,message` |
| Download HTML Report | self-contained printable HTML, executive summary, UTC date, filenames, IDS-Bolt **v1.1.0**, GUID table; 1,653,185 B |
| Download JSON | 2,054,532 B; `failure_limit=0`, `total_failures=returned_failures=7,832`, structured `{step_id,guid,ifc_type,facet,message}` failures |
| Network requests | only `https://pabloagudo01.github.io/ids-bolt/` and `https://pabloagudo01.github.io/ids-bolt/idsbolt_api.wasm` → **external = 0** |
| Console errors | **0** |

Local pre-deploy Chrome headless also passed on both `site/index.html` (local HTTP) and `site/idsbolt_standalone.html` (`file://`): **0 external requests, 0 console errors**, same Schependomlaan results (in-tab 198–202 ms, 18/38 specs, 7,832 failures). Machine report: `tests/chrome_site_report.json` (ignored in git).

## 5. GitHub Actions and release assets

- **Pages:** `deploy-pages` run [`51005563438`](https://github.com/pabloagudo01/ids-bolt/actions/runs/51005563438) — **success** (first attempt failed because Pages workflow build type was activated after the push started; re-run succeeded).
- **Release tag `v1.1.0`:** [`51034145163`](https://github.com/pabloagudo01/ids-bolt/actions/runs/51034145163) — **success** (final conclusion; all 5 jobs success):
  - `native (windows-x64-msvc)` — **success** (CMake/MSVC build, smoke tests, 49-case dirty corpus + fixtures, packaged `.zip`)
  - `native (linux-x64-gcc)` — **success** (CMake/GCC build, smoke tests, bundled suite, packaged `.tar.gz`)
  - `native (macOS-arm64-clang)` — **success** (CMake/Clang on `macos-26` arm64, smoke tests, bundled suite, packaged `.tar.gz`; first attempt sat queued 15 min and was cancelled by GitHub arm64 capacity constraints, then a rerun of just this job acquired a runner at 11:06:20 UTC and passed in 22 s; publish then ran automatically)
  - `wasm (wasi-sdk 35 + Node parity)` — **success** (WASM build, dirty corpus parity + ABI v2 setters, site rebuild + SEO greps)
  - `publish GitHub Release` — **success**
- **Release assets at https://github.com/pabloagudo01/ids-bolt/releases/tag/v1.1.0** (verified via GitHub API, downloaded, `shasum -a 256 -c SHA256SUMS` all OK):
  - `idsbolt-1.1.0-windows-x64-msvc.zip` (197,822 B) — contains `idsbolt.exe`, `README.md`, `launch.config.json`
  - `idsbolt-1.1.0-linux-x64-gcc.tar.gz` (249,783 B) — contains `idsbolt`, `README.md`, `launch.config.json`
  - `idsbolt-1.1.0-macOS-arm64-clang.tar.gz` (194,484 B) — extracted locally: Mach-O 64-bit executable **arm64**, `idsbolt version` OK, PASS fixture rc 0, FAIL fixture rc 1
  - `idsbolt_standalone.html` (1,095,863 B) — CI-built offline standalone
  - `SHA256SUMS` (397 B) — `9241298c…` linux, `0b14bd4d…` macOS arm64, `e7dca586…` windows, `b6557bca…` standalone
- **Workflow debugging history (real fixes made during launch):** (1) smoke step exported `IDSBOLT_BIN` via `$GITHUB_ENV` but ran `test_release.py` in the same step, so the script fell back to missing `./idsbolt`; fixed by passing `IDSBOLT_BIN="$BIN"` inline. (2) `macos-14` was retired by GitHub (`configuration 'macos-14-arm64-us-default' is not supported`); switched to the current arm64 label `macos-26`. (3) publish job updated to also include `idsbolt_standalone.html` in release assets + `SHA256SUMS`.
- Both workflow files parsed successfully with Python `yaml.safe_load`.

## 6. Original integrity, cleanup and secrets audit

- Original `discovery_track_j_shock/mvp_shock_01_ids_bolt/` verified against pre-work baseline `orig_before.sha256`: **252/252 files OK, 0 mismatches**, file count 252 (untouched).
- Public tree audit (`git grep --cached`): 0 tokens/private keys, 0 e-mail addresses, 0 local absolute user paths (text and binary), 0 leftover placeholder tokens, 0 sample-domain strings, 0 `mailto:`. `tests/artifacts/`, build dirs, native binaries and local test reports are ignored in `.gitignore`.
- Public repository metadata: **public**, description “Offline buildingSMART IDS 1.0 validator: zero-dependency C++17 CLI + local browser WASM app (GlobalId failures, SARIF 2.1.0, CSV/HTML/JSON exports)”, topics `bim`, `ifc`, `ids`, `buildingsmart`, `openbim`, `wasm`, `cpp17`, `validator`, `sarif`.
- `orphan_count = 0` checked before closing (no Chrome/Node/Python test processes left).

## 7. Not tested / honest limitations

1. **Browsers other than stock Chrome 159** (Firefox, Safari, Edge, mobile) — not verified. Chrome HTTP, `file://` and live GitHub Pages are verified; Node WASM API is verified.
2. **A real `.ifc` larger than 200 MB in the browser** — the warning/confirmation path was verified with a synthetic 201 MB metadata test; no real >200 MB model was parsed. Models larger than 49 MB Schependomlaan are unmeasured.
3. **Third-party Solibri/xBIM/IfcTester re-audit of 1.1.0** — not run; recorded comparison evidence remains IDS-Bolt 334/334 vs IfcTester 0.9.0/IfcOpenShell 0.9.0.post1 312/334 on the public suite.
4. `totalDigits`, `fractionDigits` and `whiteSpace` XSD restrictions are accepted but not enforced.
5. **Pro is a plan, not a product on sale** — no price is charged; GitHub Issues CTA only.

## Reproduce locally

```sh
cd discovery_track_j/release_launch_v1
python3 tools/test_release.py
python3 tools/run_official_suite.py --suite ../../discovery_track_j_shock/reference/ids_repo/Documentation/ImplementersDocumentation/TestCases
node tools/wasm_parity.mjs
python3 tools/fuzz_release.py 2000 20261221 tests/fuzz_report.json
python3 tools/sanitizer_release.py
node tools/cdp_site_test.mjs
node tools/live_site_test.mjs
python3 tools/build_site.py
```
