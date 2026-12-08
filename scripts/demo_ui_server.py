#!/usr/bin/env python3
"""
Zero-dependency local UI + QNX SSH telemetry bridge for the QNX Agent Runtime
Demo Console (`scripts/demo_console.html`).

Serves the dark glassmorphic UI on http://127.0.0.1:<port>/ and bridges
/api/status, /api/run_loop, and /api/kill_switch to the live QNX OS 8.0 target
over SSH (default: qnxuser@127.0.0.1:2222).

Usage:
  python3 scripts/demo_ui_server.py --port 3005 --ssh-port 2222
"""

import argparse
import hashlib
import hmac
import http.server
import json
import os
import re
import shlex
import socketserver
import subprocess
import time
import uuid
from pathlib import Path

UI_HTML_PATH = Path(__file__).resolve().parent / "demo_console.html"


class ReusableTCPServer(socketserver.ThreadingMixIn, http.server.HTTPServer):
    allow_reuse_address = True
    daemon_threads = True


def _ssh_cmd(host: str, port: int, key_path: str, remote_cmd: str, timeout: int = 8) -> tuple[int, str]:
    cmd = [
        "ssh",
        "-p",
        str(port),
        "-o",
        "BatchMode=yes",
        "-o",
        "StrictHostKeyChecking=no",
        "-o",
        "UserKnownHostsFile=/dev/null",
        "-o",
        "ConnectTimeout=2",
    ]
    if key_path and Path(key_path).expanduser().is_file():
        cmd.extend(["-i", str(Path(key_path).expanduser())])
    cmd.extend([host, remote_cmd])
    try:
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        return res.returncode, (res.stdout + "\n" + res.stderr).strip()
    except subprocess.TimeoutExpired:
        return 124, "SSH command timed out"
    except Exception as exc:
        return 1, str(exc)


def _mint_approval_token(action: str, key: str, ttl_seconds: int = 300) -> str:
    nonce = uuid.uuid4().hex[:12]
    exp = int(time.time()) + ttl_seconds
    body = f"v1|{action}|{nonce}|{exp}"
    mac = hmac.new(key.encode("utf-8"), body.encode("utf-8"), hashlib.sha256).hexdigest()
    return f"{body}|{mac}"


def _parse_agentctl_status(raw: str) -> dict:
    mode = "UNKNOWN"
    rules = 0
    audits = 0
    ipc_rtt = "--"
    cpu = "--"
    mem = "--"
    reason = ""

    m_mode = re.search(r"Mode:\s*([A-Z_]+)", raw)
    if m_mode:
        mode = m_mode.group(1)
    m_rules = re.search(r"RULES=(\d+)", raw)
    if m_rules:
        rules = int(m_rules.group(1))
    m_audits = re.search(r"AUDITS=(\d+)", raw)
    if m_audits:
        audits = int(m_audits.group(1))
    m_rtt = re.search(r"latency=([0-9.]+ms)", raw)
    if m_rtt:
        ipc_rtt = m_rtt.group(1)
    m_cpu = re.search(r"cpu=([0-9.]+%)", raw)
    if m_cpu:
        cpu = m_cpu.group(1)
    m_mem = re.search(r"mem=([0-9.]+MB)", raw)
    if m_mem:
        mem = m_mem.group(1)
    m_reason = re.search(r"Reason:\s*(.+)", raw)
    if m_reason:
        reason = m_reason.group(1).strip()

    return {
        "mode": mode,
        "rules": rules,
        "audits": audits,
        "ipc_rtt": ipc_rtt,
        "cpu": cpu,
        "mem": mem,
        "reason": reason,
    }


def make_handler(host: str, ssh_port: int, ssh_key: str, approval_key: str):
    class DemoHandler(http.server.BaseHTTPRequestHandler):
        def log_message(self, fmt: str, *args) -> None:
            pass

        def _send_json(self, code: int, obj: dict) -> None:
            payload = json.dumps(obj).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)

        def do_GET(self) -> None:
            if self.path in ("/", "/index.html"):
                html = UI_HTML_PATH.read_bytes()
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Cache-Control", "no-store")
                self.send_header("Content-Length", str(len(html)))
                self.end_headers()
                self.wfile.write(html)
                return

            if self.path == "/api/status":
                rc, out = _ssh_cmd(
                    host,
                    ssh_port,
                    ssh_key,
                    "/tmp/agentctl status --channel agent_gwd --actuard actuard 2>&1; "
                    "echo '---AUDIT_SPLIT---'; "
                    "tail -n 8 /tmp/agent_audit.jsonl 2>/dev/null || true",
                    timeout=5,
                )
                parts = out.split("---AUDIT_SPLIT---", 1)
                status_raw = parts[0].strip()
                audit_raw = parts[1].strip() if len(parts) > 1 else ""
                parsed = _parse_agentctl_status(status_raw)
                entries = []
                for line in audit_raw.splitlines():
                    line = line.strip()
                    if not line:
                        continue
                    try:
                        entries.append(json.loads(line))
                    except json.JSONDecodeError:
                        pass
                self._send_json(
                    200,
                    {
                        "ok": rc == 0 or parsed["mode"] != "UNKNOWN",
                        "timing_grade": "Grade C — QEMU Emulated",
                        "status": parsed,
                        "status_raw": status_raw,
                        "audit_entries": entries,
                    },
                )
                return

            self._send_json(404, {"ok": False, "error": "NOT_FOUND"})

        def do_POST(self) -> None:
            length = int(self.headers.get("Content-Length", "0") or "0")
            body_raw = self.rfile.read(length) if length > 0 else b"{}"
            try:
                req = json.loads(body_raw.decode("utf-8"))
            except Exception:
                req = {}

            if self.path == "/api/kill_switch":
                reason = str(req.get("reason", "console_demo_stop"))
                cmd = (
                    f"/tmp/agentctl kill-switch --reason {shlex.quote(reason)} "
                    "--channel agent_gwd --actuard actuard"
                )
                rc, out = _ssh_cmd(host, ssh_port, ssh_key, cmd, timeout=8)
                self._send_json(200 if rc == 0 else 500, {"ok": rc == 0, "output": out})
                return

            if self.path == "/api/run_loop":
                autonomy = int(req.get("autonomy", 1))
                prompt = str(req.get("prompt", "Read system telemetry from imu0."))
                mint_token = bool(req.get("mint_token", False))
                token_arg = ""
                if mint_token:
                    tok = _mint_approval_token("actuator_cmd", approval_key)
                    token_arg = f"--approval-token {shlex.quote(tok)} "
                cmd = (
                    "/tmp/agentd --live --server http://127.0.0.1:8080 "
                    "--gateway agent_gwd --actuard actuard "
                    f"--autonomy {autonomy} {token_arg}"
                    f"--prompt {shlex.quote(prompt)}"
                )
                rc, out = _ssh_cmd(host, ssh_port, ssh_key, cmd, timeout=90)
                self._send_json(200, {"ok": rc == 0, "output": out, "command": cmd})
                return

            self._send_json(404, {"ok": False, "error": "NOT_FOUND"})

    return DemoHandler


def main() -> int:
    parser = argparse.ArgumentParser(description="QNX Agent Runtime Demo Console Server")
    parser.add_argument("--port", type=int, default=3005, help="Local UI port (default: 3005)")
    parser.add_argument("--ssh-host", default="qnxuser@127.0.0.1", help="QNX SSH target")
    parser.add_argument("--ssh-port", type=int, default=2222, help="QNX SSH port (default: 2222)")
    parser.add_argument("--ssh-key", default="~/.ssh/qnx-target", help="Optional SSH private key")
    args = parser.parse_args()

    approval_key = os.environ.get("QNX_APPROVAL_HMAC_KEY", "qnx-demo-approval-key-32bytes!!")
    handler = make_handler(args.ssh_host, args.ssh_port, args.ssh_key, approval_key)
    with ReusableTCPServer(("127.0.0.1", args.port), handler) as httpd:
        print(f"[demo_ui_server] Serving QNX Agent Runtime Console at http://127.0.0.1:{args.port}")
        httpd.serve_forever()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
