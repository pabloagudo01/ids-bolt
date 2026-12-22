# HUMAN_LAUNCH_CHECKLIST — IDS-Bolt 1.1.0 (remaining manual steps, ~6 min)

The repo, GitHub Pages site, `v1.1.0` release assets and live smoke checks were executed from the terminal.
Only the steps below require a human account/browser. No outreach, no social posts, no backend, no paid services.

- **Live site:** https://pabloagudo01.github.io/ids-bolt/
- **Source / Issues:** https://github.com/pabloagudo01/ids-bolt
- **Release:** https://github.com/pabloagudo01/ids-bolt/releases/tag/v1.1.0

## 1. Google Search Console (~3 min)

1. Open https://search.google.com/search-console → **Add property** → **URL prefix** → `https://pabloagudo01.github.io/ids-bolt/`.
2. Verify ownership. Easiest for Pages: choose **HTML tag**, copy the `google-site-verification` meta tag, add it inside `<head>` of `site_src/index.template.html`, run `python3 tools/build_site.py`, commit and push `site/` (Pages redeploys automatically). Alternative: DNS TXT only if you use a custom domain.
3. **Sitemaps** → submit `https://pabloagudo01.github.io/ids-bolt/sitemap.xml`.
4. Use **URL inspection** → request indexing for `https://pabloagudo01.github.io/ids-bolt/`. No paid SEO, backlinks or outreach.

## 2. One neutral listing in 2–3 OpenBIM directories (~3 min)

Post the same factual, non-promotional text (adjust only the site format if a wiki uses markdown):

```text
IDS-Bolt 1.1.0 — offline buildingSMART IDS 1.0 validator
https://pabloagudo01.github.io/ids-bolt/
Local browser validator (WebAssembly, no upload) + zero-dependency C++17 CLI for IFC2X3/IFC4/IFC4X3.
Exports failures with GlobalId/#STEP ID to local CSV, printable HTML, JSON and SARIF 2.1.0.
334/334 official buildingSMART IDS 1.0 test suite (native and WASM); source: https://github.com/pabloagudo01/ids-bolt
```

Where to place it:
- **OSArch Wiki** — relevant software / IDS tools page: create an account and add a neutral entry with the live URL.
- **awesome-bim** (GitHub) — one pull request adding the project under the validation / IDS section.
- Optional third: GitHub Topics (`ids`, `ifc`, `bim`, `buildingsmart`, `openbim`) are already set; add the entry to an obvious OSArch wiki/forum resources page only if one exists.

Rules: stay neutral (no hype, no comparisons in the listing beyond the factual test result), no DMs/emails to individuals, no social posts, no paid promotion.

## 3. Optional 60-second sanity check

- [ ] https://pabloagudo01.github.io/ids-bolt/ loads over HTTPS; **Load sample: PASS** and **FAIL** work; CSV/HTML/JSON download once.
- [ ] https://pabloagudo01.github.io/ids-bolt/idsbolt_standalone.html downloads and works by double-click (`file://`).
- [ ] Pro/team button opens a prefilled GitHub issue (no `mailto:` link, no personal email).
- [ ] Release `v1.1.0` has Windows `.zip`, Linux `.tar.gz`, macOS `.tar.gz`, `idsbolt_standalone.html` and `SHA256SUMS`.
