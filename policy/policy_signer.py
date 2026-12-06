#!/usr/bin/env python3
# QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
"""SHA-256 and HMAC-SHA256 policy bundle signer and verifier (stdlib only)."""

import argparse
import base64
import datetime
import hashlib
import hmac
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

DEFAULT_DEV_KEY = "qnx-dev-insecure-default-key"
EXPECTED_SCHEMA = "qnx-agent-policy-sig-v1"


def _resolve_key(cli_key: str | None, allow_insecure_dev_key: bool = False) -> bytes | None:
    if cli_key:
        return cli_key.encode("utf-8")
    env_key = os.environ.get("QNX_POLICY_HMAC_KEY")
    if env_key:
        return env_key.encode("utf-8")
    if allow_insecure_dev_key:
        print("WARNING: using insecure dev HMAC key (--allow-insecure-dev-key)", file=sys.stderr)
        return DEFAULT_DEV_KEY.encode("utf-8")
    return None


def _compute_digests(policy_bytes: bytes, key: bytes) -> tuple[str, str]:
    sha256_hex = hashlib.sha256(policy_bytes).hexdigest()
    hmac_hex = hmac.new(key, policy_bytes, hashlib.sha256).hexdigest()
    return sha256_hex, hmac_hex


def sign_policy(policy_path: Path, sig_path: Path, key: bytes, ed25519_key: Path | None = None) -> int:
    if not policy_path.is_file():
        print(f"ERROR: policy file not found: {policy_path}", file=sys.stderr)
        return 2

    data = policy_path.read_bytes()
    sha256_hex, hmac_hex = _compute_digests(data, key)

    bundle = {
        "schema": EXPECTED_SCHEMA,
        "policy_file": policy_path.name,
        "sha256": sha256_hex,
        "hmac_sha256": hmac_hex,
        "signed_at_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
    }
    if ed25519_key is not None and shutil.which("openssl"):
        proc = subprocess.run(
            ["openssl", "pkeyutl", "-sign", "-inkey", str(ed25519_key), "-rawin"],
            input=data,
            capture_output=True,
        )
        if proc.returncode != 0:
            print(f"ERROR: openssl Ed25519 sign failed: {proc.stderr.decode('utf-8', 'ignore')}", file=sys.stderr)
            return 2
        bundle["ed25519_sig_b64"] = base64.b64encode(proc.stdout).decode("ascii")

    sig_path.write_text(json.dumps(bundle, indent=2) + "\n", encoding="utf-8")
    print(f"SIGNED: {policy_path} -> {sig_path} (sha256={sha256_hex[:16]}...)")
    return 0


def validate_policy_structure(policy_path: Path) -> int:
    """Validate sample_policy.yaml rule fields cleanly without external PyYAML dependency."""
    if not policy_path.is_file():
        print(f"ERROR: policy file not found: {policy_path}", file=sys.stderr)
        return 2
    lines = [ln.strip() for ln in policy_path.read_text(encoding="utf-8").splitlines()]
    rules = 0
    seen_rules_key = False
    restricted_licenses = {"LFM-OPEN-1.0", "LFM-OPEN", "PROPRIETARY", "NON-COMMERCIAL"}
    for ln in lines:
        if not ln or ln.startswith("#"):
            continue
        if ln == "rules:":
            seen_rules_key = True
        elif ln.startswith("- tool:") or ln.startswith("- tool_name:"):
            rules += 1
        elif ln.startswith("action:") or ln.startswith("decision:"):
            val = ln.split(":", 1)[1].strip().strip("\"'").upper()
            if val not in {"ALLOW", "DENY", "REQUIRE_APPROVAL"}:
                print(f"SCHEMA FAILED: invalid action '{val}'", file=sys.stderr)
                return 1
        elif ln.startswith("license:") or ln.startswith("- license:"):
            lic = ln.split(":", 1)[1].strip().strip("\"'").upper()
            if lic in restricted_licenses or "LFM" in lic:
                print(f"LICENSE POLICY FAILED: restricted model license {lic!r} blocked", file=sys.stderr)
                return 1
    if not seen_rules_key or rules == 0:
        print("SCHEMA FAILED: missing 'rules:' or zero rules", file=sys.stderr)
        return 1
    print(f"SCHEMA VALID: {policy_path} ({rules} rules)")
    return 0


def verify_policy(policy_path: Path, sig_path: Path, key: bytes, ed25519_pub: Path | None = None) -> int:
    if not policy_path.is_file():
        print(f"ERROR: policy file not found: {policy_path}", file=sys.stderr)
        return 2
    if not sig_path.is_file():
        print(f"ERROR: signature file not found: {sig_path}", file=sys.stderr)
        return 2

    try:
        bundle = json.loads(sig_path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        print(f"ERROR: invalid signature JSON: {exc}", file=sys.stderr)
        return 2

    if not isinstance(bundle, dict):
        print("ERROR: signature bundle must be a JSON object", file=sys.stderr)
        return 2
    if bundle.get("schema") != EXPECTED_SCHEMA:
        print(f"VERIFY FAILED: unexpected schema {bundle.get('schema')!r}", file=sys.stderr)
        return 1
    if bundle.get("policy_file") != policy_path.name:
        print(
            f"VERIFY FAILED: bundle policy_file {bundle.get('policy_file')!r} != {policy_path.name!r}",
            file=sys.stderr,
        )
        return 1

    data = policy_path.read_bytes()
    expected_sha256, expected_hmac = _compute_digests(data, key)

    actual_sha256 = str(bundle.get("sha256", ""))
    actual_hmac = str(bundle.get("hmac_sha256", ""))

    if not hmac.compare_digest(actual_sha256, expected_sha256):
        print("VERIFY FAILED: SHA-256 mismatch (policy modified)", file=sys.stderr)
        return 1
    if not hmac.compare_digest(actual_hmac, expected_hmac):
        print("VERIFY FAILED: HMAC-SHA256 mismatch (invalid key or signature)", file=sys.stderr)
        return 1

    if ed25519_pub is not None:
        sig_b64 = bundle.get("ed25519_sig_b64")
        if not sig_b64 or not shutil.which("openssl"):
            print("VERIFY FAILED: ed25519 signature or openssl unavailable", file=sys.stderr)
            return 1
        import tempfile
        with tempfile.NamedTemporaryFile(delete=False) as tf:
            tf.write(base64.b64decode(sig_b64))
            sig_tmp = tf.name
        try:
            proc = subprocess.run(
                ["openssl", "pkeyutl", "-verify", "-pubin", "-inkey", str(ed25519_pub), "-rawin", "-sigfile", sig_tmp],
                input=data,
                capture_output=True,
            )
            if proc.returncode != 0:
                print("VERIFY FAILED: Ed25519 signature invalid", file=sys.stderr)
                return 1
        finally:
            os.unlink(sig_tmp)

    print(f"VERIFIED: {policy_path} (sha256={expected_sha256[:16]}...)")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Sign, verify, or schema-validate a policy YAML file."
    )
    subparsers = parser.add_subparsers(dest="command", required=True)

    val_p = subparsers.add_parser("validate", help="Validate policy rules against schema")
    val_p.add_argument("policy", type=Path, help="Path to policy YAML file")

    sign_p = subparsers.add_parser("sign", help="Sign a policy file")
    sign_p.add_argument("policy", type=Path, help="Path to policy YAML file")
    sign_p.add_argument("--out", type=Path, default=None, help="Output signature JSON path")
    sign_p.add_argument("--key", type=str, default=None, help="HMAC secret key")
    sign_p.add_argument("--ed25519-key", type=Path, default=None, help="Optional Ed25519 PEM private key")
    sign_p.add_argument("--allow-insecure-dev-key", action="store_true", help="Opt-in to dev test key")

    verify_p = subparsers.add_parser("verify", help="Verify a policy file against its signature")
    verify_p.add_argument("policy", type=Path, help="Path to policy YAML file")
    verify_p.add_argument("--sig", type=Path, default=None, help="Signature JSON path")
    verify_p.add_argument("--key", type=str, default=None, help="HMAC secret key")
    verify_p.add_argument("--ed25519-pub", type=Path, default=None, help="Optional Ed25519 PEM public key")
    verify_p.add_argument("--allow-insecure-dev-key", action="store_true", help="Opt-in to dev test key")

    args = parser.parse_args()
    if args.command == "validate":
        return validate_policy_structure(args.policy)

    key = _resolve_key(args.key, allow_insecure_dev_key=args.allow_insecure_dev_key)
    if key is None:
        print(
            "ERROR: HMAC key required via --key or QNX_POLICY_HMAC_KEY (or --allow-insecure-dev-key for dev).",
            file=sys.stderr,
        )
        return 2

    if args.command == "sign":
        sig_path = args.out if args.out else Path(str(args.policy) + ".sig.json")
        return sign_policy(args.policy, sig_path, key, ed25519_key=args.ed25519_key)
    if args.command == "verify":
        sig_path = args.sig if args.sig else Path(str(args.policy) + ".sig.json")
        return verify_policy(args.policy, sig_path, key, ed25519_pub=args.ed25519_pub)
    return 2


if __name__ == "__main__":
    sys.exit(main())
