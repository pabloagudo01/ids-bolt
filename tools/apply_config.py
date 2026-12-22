#!/usr/bin/env python3
"""Update launch.config.json (single source of truth) and rebuild site/ via tools/build_site.py.

Usage:
  python3 tools/apply_config.py --email "" --repo https://github.com/<user>/<repo> \
      --site https://<user>.github.io/<repo>

--email may be empty: the Pro/team CTA then points to a prefilled public GitHub issue
(REPO/issues/new) and no mailto link is generated.
--dry-run prints the resulting config without writing.
"""
import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CONFIG = ROOT / "launch.config.json"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--email", default="")
    ap.add_argument("--repo", required=True)
    ap.add_argument("--site", required=True)
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()
    email = args.email.strip()
    if email and not re.fullmatch(r"[^@\s]+@[^@\s]+\.[^@\s]+", email):
        print("error: --email is not a valid email address (or pass an empty string)", file=sys.stderr)
        return 2
    for name, val in (("--repo", args.repo), ("--site", args.site)):
        if not re.match(r"^https?://[^\s]+$", val):
            print(f"error: {name} must start with http:// or https://", file=sys.stderr)
            return 2
    cfg = json.loads(CONFIG.read_text(encoding="utf-8"))
    cfg["contact_email"] = email
    cfg["repo_url"] = args.repo.strip().rstrip("/")
    cfg["site_url"] = args.site.strip().rstrip("/")
    print(json.dumps({k: v for k, v in cfg.items() if k != "pro_issue_body"}, indent=2))
    if args.dry_run:
        print("dry-run: launch.config.json not modified")
        return 0
    CONFIG.write_text(json.dumps(cfg, indent=2) + "\n", encoding="utf-8")
    return subprocess.call([sys.executable, str(ROOT / "tools" / "build_site.py")])


if __name__ == "__main__":
    raise SystemExit(main())
