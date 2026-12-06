#!/usr/bin/env python3
# QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
"""Generate and verify SHA-256 Software Bill of Materials (SBOM) manifests."""

import argparse
import datetime
import hashlib
import hmac
import json
import sys
from pathlib import Path


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def generate_sbom(root: Path, files: list[str], out_path: Path) -> int:
    entries = []
    for rel in files:
        p = (root / rel).resolve()
        if not p.is_file():
            print(f"ERROR: artifact not found: {p}", file=sys.stderr)
            return 2
        entries.append({
            "path": rel.replace("\\", "/"),
            "size_bytes": p.stat().st_size,
            "sha256": _sha256_file(p),
        })
    sbom = {
        "schema": "qnx-agent-sbom-v1",
        "generated_at_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "root": root.name,
        "artifacts": entries,
    }
    out_path.write_text(json.dumps(sbom, indent=2) + "\n", encoding="utf-8")
    print(f"SBOM WRITTEN: {out_path} ({len(entries)} artifacts)")
    return 0


def verify_sbom(root: Path, sbom_path: Path) -> int:
    if not sbom_path.is_file():
        print(f"ERROR: sbom not found: {sbom_path}", file=sys.stderr)
        return 2
    sbom = json.loads(sbom_path.read_text(encoding="utf-8"))
    if sbom.get("schema") != "qnx-agent-sbom-v1":
        print(f"ERROR: invalid schema: {sbom.get('schema')!r}", file=sys.stderr)
        return 1
    artifacts = sbom.get("artifacts", [])
    allow_restricted = bool(sbom.get("allow_restricted_licenses", False))
    for item in artifacts:
        lic = str(item.get("license", "")).strip()
        if lic and not allow_restricted and ("LFM" in lic.upper() or "PROPRIETARY" in lic.upper()):
            print(f"VERIFY FAILED: restricted SPDX license {lic!r} on {item.get('path')}", file=sys.stderr)
            return 1
        rel = str(item.get("path", ""))
        expected = str(item.get("sha256", ""))
        p = (root / rel).resolve()
        try:
            p.relative_to(root.resolve())
        except ValueError:
            print(f"VERIFY FAILED: path escapes root: {rel}", file=sys.stderr)
            return 1
        if not p.is_file():
            print(f"VERIFY FAILED: missing artifact {rel}", file=sys.stderr)
            return 1
        actual = _sha256_file(p)
        if not hmac.compare_digest(actual, expected):
            print(f"VERIFY FAILED: sha256 mismatch on {rel}", file=sys.stderr)
            return 1
    print(f"SBOM VERIFIED: {sbom_path} ({len(artifacts)} artifacts OK)")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="QNX Agent Runtime SBOM generator & verifier")
    sub = parser.add_subparsers(dest="cmd", required=True)
    gen = sub.add_parser("generate")
    gen.add_argument("--root", type=Path, default=Path("."))
    gen.add_argument("--out", type=Path, required=True)
    gen.add_argument("files", nargs="+")

    ver = sub.add_parser("verify")
    ver.add_argument("--root", type=Path, default=Path("."))
    ver.add_argument("sbom", type=Path)

    args = parser.parse_args()
    if args.cmd == "generate":
        return generate_sbom(args.root, args.files, args.out)
    return verify_sbom(args.root, args.sbom)


if __name__ == "__main__":
    sys.exit(main())
