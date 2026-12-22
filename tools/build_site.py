#!/usr/bin/env python3
"""Build the static launch site from site_src/, launch.config.json and idsbolt_api.wasm.

Outputs (all under site/):
  index.html              online static app (loads same-origin idsbolt_api.wasm)
  idsbolt_standalone.html exact same app with the WASM embedded as base64 for file:// offline use
  idsbolt_api.wasm        WASM reactor used by index.html
  robots.txt, sitemap.xml, .nojekyll

Configuration lives only in launch.config.json. After editing it (or running
tools/apply_config.py), rebuild with:  python3 tools/build_site.py
"""
import base64
import gzip
import hashlib
import html
import json
from pathlib import Path
import re
import shutil
import sys
from urllib.parse import quote

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "site_src"
SITE = ROOT / "site"
WASM = ROOT / "idsbolt_api.wasm"


def clean_url(value: str) -> str:
    return value.rstrip("/")


def main() -> int:
    cfg = json.loads((ROOT / "launch.config.json").read_text(encoding="utf-8"))
    template = (SRC / "index.template.html").read_text(encoding="utf-8")
    samples = (SRC / "samples.js").read_text(encoding="utf-8")
    app = (SRC / "app.js").read_text(encoding="utf-8")
    if not WASM.exists():
        print(f"missing {WASM}; build it first with build_wasm.sh", file=sys.stderr)
        return 1
    wasm_bytes = WASM.read_bytes()

    repo = clean_url(str(cfg["repo_url"]))
    site = clean_url(str(cfg["site_url"]))
    issues = repo + "/issues"
    pro_title = str(cfg.get("pro_issue_title", "IDS-Bolt Pro / team interest"))
    pro_body = str(cfg.get(
        "pro_issue_body",
        "Hi! I am interested in IDS-Bolt for my team.\n\n"
        "- Use case (rule packs / corporate reports / support / Windows-CI licensing / other):\n"
        "- Team size:\n"
        "- Current IDS/IFC workflow:\n\n"
        "Please do not include confidential model data or personal details you do not want public on GitHub.",
    ))
    pro_url = repo + "/issues/new?title=" + quote(pro_title, safe="") + "&body=" + quote(pro_body, safe="")

    values = {
        "VERSION": str(cfg["version"]),
        "EMAIL": str(cfg.get("contact_email", "")),
        "REPO": repo,
        "SITE": site,
        "ISSUES": issues,
        "PRO_URL_JS": pro_url,
        "PRO_URL": html.escape(pro_url, quote=True),
    }

    def render(text: str) -> str:
        for key, value in values.items():
            text = text.replace("@@" + key + "@@", value)
        return text

    script = render(samples.rstrip() + "\n\n" + app)
    SITE.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(WASM, SITE / "idsbolt_api.wasm")

    standalone = render(template).replace("/*__SITE_SCRIPT__*/", script)
    standalone = standalone.replace(
        "<!-- WASM_INLINE_START -->\n<!-- WASM_INLINE_END -->",
        '<script>window.IDSBOLT_WASM_B64="' + base64.b64encode(wasm_bytes).decode("ascii") + '";</script>',
    )
    index = render(template).replace("/*__SITE_SCRIPT__*/", script)
    index = index.replace("<!-- WASM_INLINE_START -->\n<!-- WASM_INLINE_END -->", "")

    (SITE / "index.html").write_text(index, encoding="utf-8")
    (SITE / "idsbolt_standalone.html").write_text(standalone, encoding="utf-8")
    (SITE / "robots.txt").write_text(
        "User-agent: *\nAllow: /\nSitemap: " + site + "/sitemap.xml\n", encoding="utf-8"
    )
    (SITE / "sitemap.xml").write_text(
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'
        "  <url><loc>" + site + "/</loc><changefreq>monthly</changefreq><priority>1.0</priority></url>\n"
        "</urlset>\n",
        encoding="utf-8",
    )
    (SITE / ".nojekyll").write_text("", encoding="utf-8")

    for name in ("index.html", "idsbolt_standalone.html", "idsbolt_api.wasm", "robots.txt", "sitemap.xml"):
        p = SITE / name
        raw = p.read_bytes()
        gz = gzip.compress(raw, compresslevel=9, mtime=0)
        print(f"{name:26s} raw={len(raw):>9d} B  gzip={len(gz):>9d} B  sha256={hashlib.sha256(raw).hexdigest()[:16]}")
    leftover = sorted(set(re.findall(r"@@[A-Z0-9_]+@@", index + standalone)))
    if leftover:
        print("unresolved template markers:", leftover, file=sys.stderr)
        return 1
    if "mailto:" in index or "mailto:" in standalone:
        print("unexpected mailto: link in generated site", file=sys.stderr)
        return 1
    print("config: repo=" + repo + " site=" + site + " contact_email=" + ("set" if values["EMAIL"] else "empty (GitHub Issues CTA)"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
