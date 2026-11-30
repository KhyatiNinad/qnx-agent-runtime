# qnx-agent-runtime

[![License: Apache-2.0](https://img.shields.io/badge/License-Apache--2.0-blue.svg)](LICENSE)
[![Target: QNX 8.0](https://img.shields.io/badge/Target-QNX%20Neutrino%208.0-green.svg)](#prerequisites)

**A layered, fail-closed C++17 runtime architecture for hosting autonomous LLM agents safely on QNX Neutrino RTOS 8.0.**

> **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.  
> **Timing Caveat:** All timing figures are QEMU/software-emulation results only. No hardware benchmarks are claimed. Results on real QNX hardware will differ.

---

## Trust-Zone Architecture

`qnx-agent-runtime` separates untrusted LLM reasoning from fail-closed tool mediation and deterministic actuation enforcement:

```mermaid
flowchart LR
  subgraph TZ0["Zone 0: Untrusted Reasoning"]
    AGENT["agentd (Context + Session FSM + SafeStop)"]
    LLM["llama-server (Official QNX apk v0.0.9006-r1, :8080)"]
    AGENT -->|"OpenAI Chat / Tool Calls"| LLM
  end

  subgraph TZ1["Zone 1: Policy & Audit Mediation"]
    GWD["agent-gwd (PolicyEngine DENY>ALLOW + ToolBroker + SHA-256 AuditLogger)"]
    OP["operator/agentctl (HMAC verify-policy + kill-switch)"]
  end

  subgraph TZ2["Zone 2: Risk & Safety Enforcement"]
    DEC["decided (C++17 Linear+Platt Scorer + GoldenCheck)"]
    ACT["actuard (Bounds Checker + Watchdog + ModeMachine)"]
    RA["runtime_assurance (CircuitBreakers + OodDetector + KillSwitch)"]
  end

  AGENT -->|"QNX IPC (name_open / MsgSend)"| GWD
  GWD -->|"Risk Check"| DEC
  GWD -->|"Validated Actuation"| ACT
  ACT --> RA
  OP -->|"Signed Policy / Emergency Stop"| GWD
  OP --> ACT
```

### Component Overview

| Zone | Component | Responsibility |
|---|---|---|
| **Zone 0** | `agentd` | Session FSM (`IDLE`/`ACTIVE`/`SAFE_STOP`), 4096-byte `ContextBuilder`, monotonic heartbeat monitor, `SafeStop` latch |
| **Zone 1** | `agent-gwd` | Default-empty fail-closed `PolicyEngine` (`DENY > ALLOW`), SHA-256 hash-chained `AuditLogger`, `ToolBroker`, `name_attach` IPC server |
| **Zone 2a** | `actuard` | Rate/bounds `Checker` (rejects regressed `dt` and NaNs), latched `ModeMachine` (`NOMINAL → RESTRICTED → SAFE_STOP`), active `Watchdog` thread |
| **Zone 2b** | `decided` | Self-contained C++17 linear + Platt-scaling risk scorer with `GoldenCheck::verify()` (no ORT runtime dependency) |
| **Zone 2c** | `runtime_assurance` | `ModeLadder`, `KillSwitch`, `CircuitBreakers` (`HALF_OPEN` single-probe), `SafetyMonitors`, `OodDetector` |
| **Operator** | `operator/agentctl`, `tui` | Runtime `status`, `kill-switch`, HMAC `verify-policy`, terminal status UI |

### Our Code vs. QNX Packages

| Component | Ownership | Notes |
|---|---|---|
| `agentd`, `agent-gwd`, `actuard`, `decided`, `runtime_assurance`, `operator` | Ours (Apache 2.0) | Pure C++17 + QNX `name_attach`/`MsgSend`/`mlockall`/`SCHED_FIFO` |
| `llama-server` | QNX Official APK (`llama.cpp 0.0.9006-r1`, MIT) | Installed via `pkgin`; consumed out-of-process over `:8080` HTTP |

---

## Prerequisites

- **Host Build:** CMake ≥ 3.20, C++17 compiler (`g++`), Python 3.10+ (for `policy/policy_signer.py` and `supply_chain/sbom_verify.py`).
- **QNX Cross-Compile:** QNX SDP 8.0 (`source ~/qnx800/qnxsdp-env.sh`).
- **QNX Target APK:** `pkgin install llama.cpp` (`0.0.9006-r1`) on the QNX 8.0 target; do **not** compile `llama.cpp` from source.
- **Model Weights:** Download `Qwen3.5-2B-UD-Q4_K_XL.gguf` (Apache 2.0) onto the QNX target (never committed to git).

---

## Build & Test

### Host Release & Sanitizer Presets

```bash
# Release build + all 6 CTest suites
cmake --preset host-release
cmake --build build/host-release -j
ctest --test-dir build/host-release --output-on-failure

# ASan + UBSan build + tests
cmake --preset host-asan-ubsan
cmake --build build/host-asan -j
ctest --test-dir build/host-asan --output-on-failure
```

### QNX 8.0 Cross-Compile (`x86_64` & `aarch64le`)

```bash
source ~/qnx800/qnxsdp-env.sh

cmake -S . -B build-qnx-x86_64 \
  -DCMAKE_TOOLCHAIN_FILE=cmake/qnx-toolchain.cmake \
  -DQNX_ARCH=x86_64 -DCMAKE_BUILD_TYPE=Release
cmake --build build-qnx-x86_64 -j
```

*(Pass `-DQNX_ARCH=aarch64le` for ARM64 targets.)*

### Policy Signing & SBOM Verification

```bash
export QNX_POLICY_HMAC_KEY="replace-with-32-byte-secret"
python3 policy/policy_signer.py sign policy/sample_policy.yaml
./build/host-release/operator/agentctl verify-policy policy/sample_policy.yaml --key "$QNX_POLICY_HMAC_KEY"
python3 supply_chain/sbom_verify.py generate --root build/host-release --out /tmp/sbom.json \
  agentd/agentd agent-gwd/agent-gwd actuard/actuard decided/decided operator/agentctl
python3 supply_chain/sbom_verify.py verify /tmp/sbom.json --root build/host-release
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and [sandbox/secpol_runtime.secpol](sandbox/secpol_runtime.secpol) for full trust-zone and secpol design.

---

## Licence & Notice

Licensed under the Apache License, Version 2.0. See [LICENSE](LICENSE) and [NOTICE](NOTICE).
