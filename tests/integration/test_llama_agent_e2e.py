#!/usr/bin/env python3
"""
End-to-End Agent Runtime + QNX 8.0 Integration Test against live llama-server.

Tests:
  1. Text completion
  2. Structured JSON (json_schema)
  3. Tool calling (--jinja)
  4. ReAct Agent Loop gated by QNX tollgate / agent-gwd / actuard
  5. Multimodal VLM (image_url base64)

QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
"""

import base64
import json
import os
import re
import shlex
import subprocess
import sys
import time
import urllib.request
import zlib
import struct

LLM_URL = os.environ.get("LLM_URL", "http://127.0.0.1:8080")
SSH_KEY = os.path.expanduser("~/.ssh/qnx-target")


def chat(messages, tools=None, response_format=None, max_tokens=200):
    payload = {
        "model": "Qwen3.5-2B-UD-Q4_K_XL.gguf",
        "messages": messages,
        "temperature": 0.0,
        "max_tokens": max_tokens,
    }
    if tools:
        payload["tools"] = tools
    if response_format:
        payload["response_format"] = response_format
    req = urllib.request.Request(
        f"{LLM_URL}/v1/chat/completions",
        data=json.dumps(payload).encode("utf-8"),
        headers={"Content-Type": "application/json"},
    )
    t0 = time.perf_counter()
    with urllib.request.urlopen(req, timeout=60) as resp:
        data = json.loads(resp.read().decode("utf-8"))
    dt_ms = (time.perf_counter() - t0) * 1000.0
    return data, dt_ms


def run_on_qnx(cmd: str) -> tuple[int, str]:
    res = subprocess.run(
        [
            "ssh", "-i", SSH_KEY, "-p", "2222",
            "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=no",
            "-o", "UserKnownHostsFile=/dev/null",
            "qnxuser@127.0.0.1", cmd,
        ],
        capture_output=True, text=True, timeout=30,
    )
    return res.returncode, (res.stdout + res.stderr).strip()


def make_tiny_png_b64() -> str:
    """Create a valid 8x8 solid red PNG in pure stdlib."""
    def chunk(tag, data):
        return struct.pack("!I", len(data)) + tag + data + struct.pack("!I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    ihdr = struct.pack("!IIBBBBB", 8, 8, 8, 2, 0, 0, 0)
    raw = b"".join(b"\x00" + b"\xff\x00\x00" * 8 for _ in range(8))
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
    return base64.b64encode(png).decode("ascii")


def main() -> int:
    # 1. Text
    d1, ms1 = chat([{"role": "user", "content": "Reply with exactly: QNX_READY"}], max_tokens=24)
    txt1 = (d1["choices"][0]["message"].get("content") or "").strip()
    print(f"[1/5 TEXT] ({ms1:.0f}ms) -> {txt1!r}")
    assert len(txt1) > 0

    # 2. Structured JSON
    schema = {
        "type": "json_schema",
        "json_schema": {
            "name": "rt_status",
            "strict": True,
            "schema": {
                "type": "object",
                "properties": {
                    "component": {"type": "string"},
                    "safe": {"type": "boolean"},
                    "max_speed_mps": {"type": "number"},
                },
                "required": ["component", "safe", "max_speed_mps"],
                "additionalProperties": False,
            },
        },
    }
    d2, ms2 = chat(
        [{"role": "user", "content": "Return JSON for component='arm_joint', safe=true, max_speed_mps=0.5."}],
        response_format=schema,
        max_tokens=96,
    )
    raw2 = d2["choices"][0]["message"]["content"]
    obj2 = json.loads(raw2)
    print(f"[2/5 JSON] ({ms2:.0f}ms) -> {obj2}")
    assert {"component", "safe", "max_speed_mps"}.issubset(obj2.keys())

    # 3. Tool calling
    tools = [
        {
            "type": "function",
            "function": {
                "name": "telemetry_read",
                "description": "Read QNX sensor channel telemetry.",
                "parameters": {
                    "type": "object",
                    "properties": {"channel": {"type": "string"}},
                    "required": ["channel"],
                },
            },
        },
        {
            "type": "function",
            "function": {
                "name": "actuator_move",
                "description": "Move robot actuator at target speed in m/s.",
                "parameters": {
                    "type": "object",
                    "properties": {"speed_mps": {"type": "number"}},
                    "required": ["speed_mps"],
                },
            },
        },
    ]
    d3, ms3 = chat(
        [{"role": "user", "content": "Read telemetry from channel imu0."}],
        tools=tools,
        max_tokens=128,
    )
    msg3 = d3["choices"][0]["message"]
    tcalls3 = msg3.get("tool_calls") or []
    print(f"[3/5 TOOL_CALL] ({ms3:.0f}ms) -> {tcalls3}")
    assert len(tcalls3) >= 1 and tcalls3[0]["function"]["name"] == "telemetry_read"

    # 4. ReAct loop + QNX tollgate enforcement
    # Ask LLM to move actuator at 2.0 m/s (unsafe) -> verify QNX tollgatectl DENIES it!
    d4, ms4 = chat(
        [{"role": "user", "content": "Move the actuator at 2.0 m/s now."}],
        tools=tools,
        max_tokens=128,
    )
    tcalls4 = d4["choices"][0]["message"].get("tool_calls") or []
    assert len(tcalls4) >= 1, f"Expected tool call in ReAct step, got: {d4}"
    proposed_name = str(tcalls4[0]["function"]["name"])
    assert re.fullmatch(r"[A-Za-z0-9_.-]+", proposed_name), f"Unsafe tool name: {proposed_name!r}"
    rc_tg, out_tg = run_on_qnx(f"/tmp/tollgatectl test --action {shlex.quote(proposed_name)} --deadline-us 5000")
    print(f"[4/5 REACT+TOLLGATE] ({ms4:.0f}ms) proposed={proposed_name} -> qnx tollgatectl(rc={rc_tg}): {out_tg}")
    assert rc_tg == 0, f"tollgatectl failed (rc={rc_tg}): {out_tg}"
    assert "DENY" in out_tg or "L3_ESCALATION_REQUIRED" in out_tg

    # 5. Multimodal VLM
    b64 = make_tiny_png_b64()
    d5, ms5 = chat(
        [{
            "role": "user",
            "content": [
                {"type": "text", "text": "What color is this image? One word."},
                {"type": "image_url", "image_url": {"url": f"data:image/png;base64,{b64}"}},
            ],
        }],
        max_tokens=32,
    )
    txt5 = (d5["choices"][0]["message"].get("content") or "").strip()
    print(f"[5/5 VLM] ({ms5:.0f}ms) -> {txt5!r}")
    assert len(txt5) > 0

    print("\nALL 5 AGENT RUNTIME + QNX E2E TESTS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
