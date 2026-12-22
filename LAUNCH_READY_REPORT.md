# LAUNCH_READY_REPORT — IDS-Bolt 1.1.0 static launch package

## Verdict

**`READY_FOR_STATIC_LAUNCH`**

The static launch package in `discovery_track_j/release_launch_v1/` is ready for a €0 GitHub + GitHub Pages / Cloudflare Pages launch. Every check runnable on this macOS arm64 host passed: 334/334 official suite (native and WASM, byte-identical), holdout 18/18 (+3/3 invalid rejected), 2,000-input fuzz with 0 violations, ASan/UBSan clean, Chrome headless end-to-end on both `site/index.html` (local HTTP) and `site/idsbolt_standalone.html` (`file://`) with 0 external requests and 0 console errors, CSV/HTML/JSON local downloads, and the original `mvp_shock_01_ids_bolt/` verified untouched (252/252 checksums).

Before going live, the human steps in [`HUMAN_LAUNCH_CHECKLIST.md`](HUMAN_LAUNCH_CHECKLIST.md) are still required: replace the three placeholders in `launch.config.json`, push to a public GitHub repo, enable Pages, trigger tag `v1.1.0`, submit `sitemap.xml`, and add 2–3 neutral directory listings. Windows/Linux native builds and the GitHub Actions run itself cannot be executed on this host and are explicitly listed as pending CI in “Not tested on this host”.

## 1. Exact site sizes (raw and gzip)

`site/` is deterministic (rebuilt twice, identical SHA-256; gzip `mtime=0`, level 9). All files:

| File in `site/` | Raw bytes | Gzip bytes | SHA-256 (16-hex prefix) |
|---|---:|---:|---|
| `index.html` | 51,076 | 16,220 | `5c56ca717e6c4f85` |
| `idsbolt_standalone.html` | 1,094,780 | 304,620 | `8f40f2f025b27415` |
| `idsbolt_api.wasm` | 782,743 | 191,786 | `ac743fd55d56604a` |
| `robots.txt` | 53 | 69 | `1898455e49373e8d` |
| `sitemap.xml` | 200 | 174 | `a27528e5f94286ad` |
| `.nojekyll` | 0 | 20 | `e3b0c44298fc1c14` |
| **Total** | **1,928,852** | **512,889** | |

`index.html` + `idsbolt_api.wasm` = 833,819 B raw / 208,006 B gzip for the online app; the standalone file is 1,094,780 B raw / 304,620 B gzip and needs no server or second request.

## 2. Conformance and engine verification

All runs used `nice -n 15` with `OMP_NUM_THREADS=1`, `OPENBLAS_NUM_THREADS=1`, `HIGHS_THREADS=1`.

| Check | Result | Evidence |
|---|---|---|
| Official buildingSMART IDS 1.0 suite, native CLI | **334/334** (187/187 `pass-*`, 147/147 expected fail; 0 errors; 0.999 s) | `python3 tools/run_official_suite.py` |
| Official suite, browser WASM API vs native | **334/334** oracle matched AND **334/334** exit code + JSON **byte-identical** | `node tools/wasm_parity.mjs` |
| Dirty corpus (dev + holdout), native | **49/49** manifest exit codes match | `python3 tools/test_release.py` |
| Holdout split | **18/18** valid/wrong verdicts + **3/3** invalid inputs rejected | `corpus_dirty/MANIFEST.json` |
| Dirty corpus, WASM API vs native | **49/49** byte-identical JSON/exit code | `node tools/wasm_parity.mjs` |
| WASM ABI v2 setters | `idsbolt_abi_version()==2`; max-failures 100 then 0 (150/150); max-file-mb=1 rejects 1.05 MB buffer with explicit error | `node tools/wasm_parity.mjs` |
| Mutation fuzz (≥2,000) | **2,000 inputs / 0 violations** (exit 0/1/2 = 420/208/1372; max 0.041 s; JSON+HTML+SARIF+`--max-failures 25`+`--max-mb 50`) | `tests/fuzz_report.json` |
| ASan + UBSan native build | **334/334** suite clean + same rc; **49/49** dirty clean + byte-identical; **6/6** feature paths clean | `tests/sanitizer_report.json` |
| Native CI build (`cmake`) | configured + built (`build-cmake/idsbolt`), `ctest` 1/1 passed | local CMake 4.5.1 + Homebrew clang |
| WASM build (`build_wasm.sh`) | `idsbolt.wasm` 869,029 B + `idsbolt_api.wasm` 782,743 B | wasi-sdk 35, wasm32-wasip1 |

### New 1.1.0 features verified (`python3 tools/test_release.py` → `RESULTS: PASS`)

- **GlobalId extraction**: `IfcWall` failures carry `guid=G000000000000000000010/…011`, `step_id=10/11`, `ifc_type=IfcWall`, `facet=property`, full reason; non-`IfcRoot` failure (`#40 IfcCartesianPoint`) returns `guid=""`; present in JSON, HTML report, SARIF and WASM API.
- **`--max-failures`**: 150-failure fixture returns 100 by default (`total_failures=150`, `returned_failures=100`, `failure_limit=100`), 7 with `--max-failures 7`, 150 with `--max-failures 0` (`failure_limit=0`); invalid/negative values exit 2. HTML/SARIF respect the same limit and show totals.
- **JSON schema**: top-level `failure_limit`, `total_failures`, `returned_failures`; failures are objects `{step_id, guid, ifc_type, facet, message}`.
- **HTML native report**: executive summary, limit note, GUID / `#STEP ID` / IFC type / Facet / Reason table, version 1.1.0, no-upload note.
- **SARIF 2.1.0 (`--sarif`)**: `$schema` `https://json.schemastore.org/sarif-2.1.0.json`, `version: "2.1.0"`, 1 run, driver `IDS-Bolt 1.1.0`; 1 rule per specification; 2 results for FAIL sample, 100 results for 150-failure fixture (respects limit), **38 unique rules / 100 results on Schependomlaan + 38-spec IDS**; every result has `ruleId`/`ruleIndex`, message containing `#id` + GlobalId, physical location, logical location `#<id>`, and `properties` with `guid`, `step_id`, `ifc_type`, `facet`.
- **`--max-mb`**: `--max-mb 1` rejects the 49 MB Schependomlaan file (exit 2, explicit “IFC file too large” error mentioning `--max-mb`, no JSON written); `--max-mb 0` parses it; default 200 MB allows it; invalid value exits 2.
- **64-bit file I/O**: `_fseeki64`/`_ftelli64` under `_WIN32`; `fseeko`/`ftello` on POSIX/WASI; no 32-bit `fseek`/`ftell` remains in `src/step.hpp`.

## 3. Browser verification — Chrome headless 159.0.8154.113 (macOS arm64)

Driver: `node tools/cdp_site_test.mjs` (starts local HTTP server for `site/` and stock headless Chrome; full machine report in `tests/chrome_site_report.json`, both pages `ok: true`).

| Flow | `site/index.html` over local HTTP | `site/idsbolt_standalone.html` via `file://` |
|---|---|---|
| `Load sample: PASS` | badge **PASS**, "Nothing was uploaded" | badge **PASS** |
| `Load sample: FAIL` | badge **FAIL**, 2 failure rows, GlobalId `G000000000000000000010` / `…011`, `#10/#11`, `IfcWall`, exact reason visible; headers Specification / GlobalId / #STEP ID / IFC type / Facet / Reason | identical |
| Search filter | GUID → 1 row, `IfcWall` → 2 rows, no match → 0 rows | identical |
| Drag & drop `.ifc` | synthetic drop updates filename to `dropped.ifc` | identical |
| 150-failure fixture | UI default shows first 100 of 150 (limit notice); selecting "All (0)" shows 150; CSV export has 150 failure rows (re-run at limit 0) | identical |
| 49 MB Schependomlaan + 38 specs | **FAIL**, **18 / 38** specs pass, 714,485 entities, in-tab **197.3 ms**, 660 ms wall including file read, 7,832 total failures, UI first 100 with notice, first row GUID `344O7vICcwH8qAEnwJDjSU` + `#56` + `IfcProject` + facet/reason | **18 / 38**, in-tab **196.6 ms**, 239 ms wall, same first row, 7,832 failures |
| Download CSV | header `spec_name,status,guid,step_id,ifc_type,facet,message`; Schependomlaan export 1,188,507 B, 7,851 lines = 7,832 FAIL rows + 18 PASS spec rows + header (full limit 0) | byte-identical size/content |
| Download HTML Report | self-contained, printable (`Print / Save as PDF` + `window.print()`), executive summary, UTC generation date, filenames, IDS-Bolt v1.1.0, GUID table; Schependomlaan export 1,653,185 B | same |
| Download JSON | `guid` in failures, `failure_limit=0`, `total_failures=returned_failures=7,832`; Schependomlaan export 2,054,532 B | same |
| >200 MB warning | synthetic 201 MB file metadata shows explicit amber warning “201.00 MB, above the 200 MB safety limit…”; 49 MB file shows no warning | same |
| Network requests | only `http://127.0.0.1:<port>/index.html` and `/idsbolt_api.wasm`; **external = 0** | only `file:///…/site/idsbolt_standalone.html`; **external = 0** |
| Console errors | **0** | **0** |
| Screenshots | `tests/artifacts/chrome_index.png` | `tests/artifacts/chrome_standalone.png` |

Node WASM API in-memory timing on the same 49 MB model + 38 specs (5 runs): **median 166.2 ms** (min 162.7, max 167.4), entities 714,485, 18/38 pass. The site's reproducible comparison section keeps the previously recorded **~181 ms** figure and labels the current run; the 6.55× in-process comparison and the `totalDigits`/`fractionDigits`/`whiteSpace` limitation are stated honestly.

## 4. SEO, privacy and launch copy

- `<title>`, meta description, keywords, canonical, OpenGraph, Twitter card, JSON-LD `SoftwareApplication` (free offer, EUR 0). Literal phrases present in `site/index.html`: *“offline buildingSMART IDS 1.0 validator”* (7 occurrences), *“private IFC IDS checker in browser”* (7), *“no upload IFC validation”* (6).
- `site/robots.txt` (allows all + sitemap) and `site/sitemap.xml` generated from `https://pabloagudo01.github.io/ids-bolt`; `.nojekyll` included.
- All CSS/JS inline, no fonts/CDN/analytics; page fetches only same-origin `idsbolt_api.wasm`; standalone embeds WASM as base64. All untrusted strings are rendered with `textContent` / `escHtml`; no `innerHTML` with file or IDS content.
- Free vs Pro table is honest: Pro is labelled “a plan, not a product on sale yet”; SARIF is included in the free beta CLI. The Pro/team CTA opens a prefilled public GitHub issue (`https://github.com/pabloagudo01/ids-bolt/issues/new`) and the GitHub Issues link is present; no email/card is required and no personal email is published.
- Legal footer: independent implementation of the open IDS 1.0 specification, no affiliation/endorsement by buildingSMART International, local-use beta, no SLA/legal warranty.
- `tools/apply_config.py` tested end-to-end with temporary values (`test@test address`, sample repo/site URLs), then restored to placeholders; `launch.config.json` currently still has `the email field`, `https://github.com/pabloagudo01/ids-bolt`, `https://pabloagudo01.github.io/ids-bolt` as intended for the human launch step.

## 5. Build, CI and repository hygiene

- `CMakeLists.txt`: C++17, zero external deps, MSVC (`/O2 /W3 /EHsc`, `NOMINMAX`, `_CRT_SECURE_NO_WARNINGS`) and GCC/Clang (`-O3 -Wall -Wextra`) branches; `ctest` smoke test.
- `.github/workflows/release.yml`: triggers on tags `v*` and `workflow_dispatch`; jobs: `native` matrix (Windows x64 MSVC zip, Linux x64 GCC tar.gz, macOS arm64 Clang tar.gz) with CMake build, smoke tests, `test_release.py` bundled basic suite; `wasm` job (wasi-sdk 35, `build_wasm.sh`, Node parity, site rebuild + SEO grep); `publish` job on tags collects archives + `SHA256SUMS` and creates/updates the GitHub Release.
- `.github/workflows/deploy_pages.yml`: publishes `site/` via GitHub Pages (`configure-pages`, `upload-pages-artifact`, `deploy-pages`) on `main` changes to site/config or manual dispatch, €0.
- YAML syntax: both workflows parsed successfully with Python `yaml.safe_load` (top-level keys and job lists valid).
- `HUMAN_LAUNCH_CHECKLIST.md`: one page, ~15 minutes, placeholders → public repo → push/tag `v1.1.0` (Actions builds/Pages) → Search Console sitemap → one neutral listing in 2–3 OpenBIM directories (OSArch Wiki, awesome-bim, optional third).
- `.gitignore`: ignores `build/`, `build-cmake/`, `dist/`, root native binaries and root WASM build outputs, smoke outputs, logs, local test artifacts/reports, OS/editor/Python caches; `site/` and `corpus_dirty/` remain tracked.
- Removed obsolete 1.0 artifacts from the copy only: `web/`, `verify.py`, `verify_logs/` (the original `mvp_shock_01_ids_bolt/` was never touched).

## 6. Original integrity and orphan processes

- Original `discovery_track_j_shock/mvp_shock_01_ids_bolt/` checked against the pre-copy baseline `orig_before.sha256`: **252/252 files OK, 0 mismatches**, file count still 252.
- No `idsbolt`, Chrome test, Node test, fuzz, sanitizer or local HTTP server processes remain (`orphan_count = 0` verified before closing).
- No `git push`, deploy, email, or external network call was performed during this work.

## 7. Not tested on this host (explicit declarations)

1. **Windows x64 MSVC and Linux x64 GCC native builds** — only verifiable in GitHub Actions on the first push/tag. The code paths (64-bit `_fseeki64`/`_ftelli64`, MSVC flags, CMake) are implemented but not executed here. GitHub Actions YAML is syntax-validated only.
2. **GitHub Actions execution and Pages deployment** — not run (would require a real repo push/external network, explicitly out of scope). In particular, the wasi-sdk 35 Linux asset URL in `release.yml` is unverified locally and may need updating to the current asset filename.
3. **Browsers other than stock Chrome 159** (Firefox, Safari, Edge, mobile) — not verified. Node WASM API and Chrome `file://`/HTTP are verified.
4. **A real `.ifc` larger than 200 MB in the browser** — the explicit warning/confirmation path was verified with a synthetic 201 MB file metadata test; no real >200 MB model was parsed in-browser. Models larger than the 49 MB Schependomlaan benchmark are unmeasured.
5. **Third-party Solibri/xBIM/IfcTester re-audit of 1.1.0** — not run; the public suite comparison (334/334 vs 312/334) and dirty corpus are the recorded evidence.
6. **Placeholders** `the email field`, `https://github.com/pabloagudo01/ids-bolt`, `https://pabloagudo01.github.io/ids-bolt` remain active in `launch.config.json` and generated `site/` by design until the human checklist step 1.

## Reproduce

```sh
cd discovery_track_j/release_launch_v1
python3 tools/test_release.py
python3 tools/run_official_suite.py --suite ../../discovery_track_j_shock/reference/ids_repo/Documentation/ImplementersDocumentation/TestCases
node tools/wasm_parity.mjs
python3 tools/fuzz_release.py 2000 20261221 tests/fuzz_report.json
python3 tools/sanitizer_release.py
node tools/cdp_site_test.mjs
python3 tools/build_site.py
```
