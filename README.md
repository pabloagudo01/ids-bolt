# IDS-Bolt 1.1.0 — offline buildingSMART IDS 1.0 validator

**Local, zero-dependency buildingSMART IDS 1.0 validator for IFC2X3 / IFC4 / IFC4X3_ADD2.**
One C++17 native CLI (no third-party libraries, no Python/Java) and one static web app (WebAssembly, works from `file://` with `site/idsbolt_standalone.html`). Files are processed locally and never uploaded. No account, cookie, analytics or backend.

- Official buildingSMART IDS 1.0 test suite: **334/334** native and **334/334** WebAssembly (byte-identical JSON + exit codes).
- Holdout corpus: **18/18** valid/wrong verdicts + **3/3** invalid inputs rejected.
- Browser benchmark: Schependomlaan.ifc (**49 MB**, 714,485 entities) + 38 specifications in **~181 ms** in-tab on Chrome 159 (measured 197 ms in the final 1.1.0 verification run).
- Comparison: **IDS-Bolt 334/334** vs **IfcTester 0.9.0 / IfcOpenShell 0.9.0.post1 312/334** on the public suite (21 wrong verdicts + 1 crash).

## What is new in 1.1.0

- **GlobalId (GUID) for every failure**: JSON, HTML report, SARIF and WASM API return `guid` (first STEP attribute of an `IfcRoot` entity, 22 chars; `""` when not applicable) together with `#STEP id`, IFC type, facet and exact reason.
- **Failure-return limit**: default **100** for UI/summary/JSON/SARIF; `--max-failures 0` = unlimited. Browser exports always re-run locally with limit `0`.
- **SARIF 2.1.0**: `idsbolt check model.ifc spec.ids --sarif results.sarif` emits one rule per IDS specification and one result per failed entity with `#id`, GlobalId and message, ready for GitHub/GitLab Code Scanning.
- **64-bit-safe Windows file reading** (`_fseeki64`/`_ftelli64`; `fseeko`/`ftello` on POSIX) and **file-size guard** `--max-mb N` (default 200 MB, `0` = unlimited). The browser shows an explicit warning and confirmation for `.ifc` files above 200 MB.
- **New static launch site** (`site/`): per-failure table with GlobalId / #STEP ID / IFC type / facet / reason, search filter, drag & drop, `Load sample: PASS` / `Load sample: FAIL`, local **Download CSV / HTML Report / JSON**, reproducible comparison, honest Free vs Pro table, legal footer and SEO files (`robots.txt`, `sitemap.xml`).
- **Build & CI**: minimal C++17 `CMakeLists.txt`, GitHub Actions for Windows x64 MSVC / Linux x64 GCC / macOS arm64 Clang + WASM parity, and GitHub Pages deployment.

## CLI

```sh
idsbolt check <model.ifc> <specification.ids> [--json out.json] [--html out.html]
              [--sarif out.sarif] [--max-failures N] [--max-mb N]
              [--strict-version] [--quiet]
idsbolt version
```

| Option | Meaning |
|---|---|
| `--json <path>` | Deterministic JSON: `failure_limit`, `total_failures`, `returned_failures`, `specifications[].failures[]` as `{step_id, guid, ifc_type, facet, message}`. |
| `--html <path>` | Self-contained printable HTML with executive summary, limit note and GUID failure table. |
| `--sarif <path>` | SARIF 2.1.0 with one rule per specification and results for returned failures (respects `--max-failures`). |
| `--max-failures N` | Returned failure details cap (default `100`; `0` = all). Totals and pass/fail verdicts are never truncated. |
| `--max-mb N` | Reject larger IFC files before parsing (default `200`; `0` = unlimited). |
| `--strict-version` | Drop specifications whose `ifcVersion` does not match the model schema (exit 2 if none remain). |
| `--quiet`, `-q` | Suppress the human-readable summary. |

Exit codes: `0` = all specifications pass; `1` = one or more fail (or invalid IDS); `2` = input/usage/parse error (no report written).

## Build and run

```sh
sh build.sh                                   # native CLI with any C++17 compiler
cmake -S . -B build && cmake --build build    # equivalent CMake build (MSVC / GCC / Clang)
sh build_wasm.sh                              # idsbolt.wasm + idsbolt_api.wasm (wasi-sdk 35; see script env vars)
python3 tools/build_site.py                   # rebuild site/ from site_src/ + launch.config.json + idsbolt_api.wasm
```

WASM CLI under Node: `node wasm/run_cli.mjs model.ifc spec.ids --quiet`.
Browser API (ABI version 2): `idsbolt_wasm_check(...)`, `idsbolt_abi_version()`, `idsbolt_wasm_set_max_failures(N)`, `idsbolt_wasm_set_max_file_mb(N)`.

## Static site and launch configuration

`site/` is fully static (GitHub Pages / Cloudflare Pages, €0):

| File | Purpose |
|---|---|
| `index.html` | Online app; loads same-origin `idsbolt_api.wasm` only. Inline CSS/JS, no CDN, 0 external requests. |
| `idsbolt_standalone.html` | Same app with WASM embedded as base64 for offline `file://` use. |
| `idsbolt_api.wasm` | WASM reactor (ABI 2). |
| `robots.txt`, `sitemap.xml`, `.nojekyll` | Crawling / GitHub Pages. |

The live site is configured in exactly one place: [`launch.config.json`](launch.config.json):

```json
{
  "version": "1.1.0",
  "contact_email": "",
  "repo_url": "https://github.com/pabloagudo01/ids-bolt",
  "site_url": "https://pabloagudo01.github.io/ids-bolt"
}
```

Public URLs: **https://pabloagudo01.github.io/ids-bolt/** and **https://github.com/pabloagudo01/ids-bolt**.
Because no personal email is published, the Pro/team button opens a prefilled public GitHub issue
(`https://github.com/pabloagudo01/ids-bolt/issues/new`) and no `mailto:` link is generated.

To change the configuration later and rebuild `site/`:

```sh
python3 tools/apply_config.py --email "" \
  --repo https://github.com/<user>/<repo> --site https://<user>.github.io/<repo>
```

Remaining human-only steps (Search Console + neutral OpenBIM directory listings) are in [`HUMAN_LAUNCH_CHECKLIST.md`](HUMAN_LAUNCH_CHECKLIST.md).

## Tests and verification

```sh
python3 tools/test_release.py                 # dirty corpus manifest + GUID + limits + HTML + SARIF + max-mb
python3 tools/run_official_suite.py --suite <local buildingSMART/IDS TestCases>   # 334/334 (not bundled: CC BY-ND)
node tools/wasm_parity.mjs [--suite <TestCases>]  # WASM API vs native: 49 dirty + 334 official byte-identical
python3 tools/fuzz_release.py 2000            # mutation fuzz (JSON+HTML+SARIF+limits), 0 violations
python3 tools/sanitizer_release.py            # ASan+UBSan build over suite + dirty corpus + feature paths
node tools/cdp_site_test.mjs                  # Chrome headless end-to-end on index.html + standalone file://
```

The official buildingSMART test corpus is **not bundled** (it is CC BY-ND 4.0); point `--suite` at a local checkout. Bundled fixtures and the 49-case dirty corpus allow the suite to run in CI offline.

## Honest limitations (1.1.0)

- `totalDigits`, `fractionDigits` and `whiteSpace` XSD restrictions are accepted but **not enforced** yet.
- Browser verification: stock **Chrome 159 / macOS arm64** (local HTTP, `file://` and the live GitHub Pages URL) and Node WASM. Firefox, Safari and mobile browsers are not verified.
- The 200 MB guard and warning are implemented and tested with a synthetic >200 MB file metadata test; no real model larger than the 49 MB Schependomlaan benchmark has been validated in-browser.
- Native **Windows x64 MSVC**, **Linux x64 GCC** and **macOS arm64 Clang** builds run in GitHub Actions (see the `release` workflow runs/release assets); local development was on macOS arm64.
- No third-party Solibri/xBIM audit is recorded.
- **Pro is a plan, not a product on sale.** No price is charged; the Pro/team button only opens a prefilled public GitHub issue in the user's browser and the GitHub Issues link is passive.
- Beta software provided “as is”, no SLA or legal warranty. Independent implementation of the open buildingSMART IDS 1.0 specification; not affiliated with, endorsed by or sponsored by buildingSMART International.

Historical 1.0.0 hostile red-team notes (benchmark methodology and original numbers) are archived in [`03_red_team.md`](03_red_team.md). The current release verification evidence is in [`LAUNCH_READY_REPORT.md`](LAUNCH_READY_REPORT.md).
