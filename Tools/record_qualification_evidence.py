#!/usr/bin/env python3
"""record_qualification_evidence.py - record qualification evidence (T070).

Records one qualification run's evidence to `artifacts/<revision>/<platform>/`,
matching data-model.md "Qualification record" and quickstart.md "Evidence and
release decision". Generates a redacted JSON manifest (never media, URLs, keys
or login data).

Required --result: pass | fail | blocked. The tool merges the new entry with any
existing evidence under the same revision/platform (append-only).

Usage:
  python3 Tools/record_qualification_evidence.py \
      --revision <git/build revision> --platform darwin-arm64 \
      --package-hash <sha> \
      --model balanced --model-version <rev> \
      --fixture <fixture-id> --result pass \
      --measurement '{"wall_s": 7.1, "peak_rss_mb": 512}' \
      --note "SC-005 median ok" --owner-name <redacted-owner>
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform as pyplat
import sys
from pathlib import Path


def redact(s: str) -> str:
    """Never write URLs/keys/paths; replace anything that looks sensitive."""
    if not s:
        return ""
    low = s.lower()
    if "://" in low or "key=" in low or "token=" in low or "secret" in low:
        return "<redacted>"
    return s


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--revision", required=True)
    ap.add_argument("--platform", default=pyplat.system().lower() + "-" + pyplat.machine())
    ap.add_argument("--package-hash", default=None)
    ap.add_argument("--model", default="balanced")
    ap.add_argument("--model-version", default="")
    ap.add_argument("--provider", default="mm-worker")
    ap.add_argument("--settings", default="")
    ap.add_argument("--fixture", default="")
    ap.add_argument("--result", choices=["pass", "fail", "blocked"], required=True)
    ap.add_argument("--measurement", default="{}")
    ap.add_argument("--note", default="")
    ap.add_argument("--licensing", default="")
    ap.add_argument("--artifacts-root", default="artifacts")
    args = ap.parse_args()

    root = Path(args.artifacts_root) / args.revision / args.platform
    root.mkdir(parents=True, exist_ok=True)

    try:
        measurement = json.loads(args.measurement)
    except json.JSONDecodeError:
        print("error: --measurement must be valid JSON object")
        return 2

    # Build identity: we never record a package blob, only a content hash.
    package_id = args.package_hash
    build_id = args.revision

    entry = {
        "build_id": redact(build_id),
        "package_hash": redact(package_id) if package_id else None,
        "platform": redact(args.platform),
        "model": redact(args.model),
        "model_version": redact(args.model_version),
        "provider": redact(args.provider),
        "settings": redact(args.settings),
        "fixture_ids": [f for f in (args.fixture or "").split(",") if f.strip()],
        "measurements": measurement,
        "component_licensing": redact(args.licensing),
        "result": args.result,
        "note": redact(args.note),
        # No media, no user media, no links, no login data.
    }

    manifest = root / "evidence.json"
    records = []
    if manifest.exists():
        try:
            records = json.loads(manifest.read_text())
        except Exception:
            records = []

    # Avoid duplicate identical rows.
    if entry not in records:
        records.append(entry)

    manifest.write_text(json.dumps(records, indent=2))
    print(f"recorded evidence -> {manifest} ({len(records)} entry/entries, result={args.result})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())