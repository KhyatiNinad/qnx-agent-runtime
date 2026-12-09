# QNX Agent Runtime — Fail-Closed Autonomous LLM Agent Runtime for QNX OS 8.0

[![License: Apache-2.0](https://img.shields.io/badge/License-Apache--2.0-blue.svg)](LICENSE)
[![Target: QNX OS 8.0](https://img.shields.io/badge/Target-QNX%20OS%208.0-green.svg)](#prerequisites)

**A lightweight, fail-closed C++17 Agent Runtime SDK for building secure, policy-gated, composable AI agents on QNX OS 8.0.**

---

## What Is QNX Agent Runtime?

`qnx-agent-runtime` brings **bounded, policy-gated ReAct agent loops** to **QNX OS 8.0** with zero cloud dependencies. It separates untrusted LLM reasoning (`agentd` + local `llama-server`) from deterministic policy mediation (`agent-gwd`) and physical actuation safety enforcement (`actuard` + `decided` + `runtime_assurance`) across typed QNX IPC boundaries.

### The Gap Today: Why Running AI Agents on QNX Needs a Gated Runtime

Today's popular agent frameworks (LangChain, AutoGen, CrewAI) assume a Linux user-space process, unrestricted outbound networking, Python runtimes, and unbounded retry loops. None of them run natively on QNX OS 8.0, and none of them enforce:

- **Fail-closed tool mediation:** Every tool call proposed by the LLM is intercepted over QNX `name_attach` / `MsgSend` IPC and checked against an HMAC-signed YAML policy (`DENY > ALLOW`) and single-use HMAC-SHA256 approval nonces before any executor or hardware sees it.
- **Physical bounds & watchdog protection:** Even with a valid approval token, numeric actuation commands are checked by `actuard` for range bounds, rate-of-change limits, regressed `dt`, and `NaN` values, backed by an active 5-second watchdog and latched `SAFE_STOP` state machine.
- **Bounded memory & tamper-evident audit:** `agentd` enforces a hard 4096-byte context ceiling and bounded ReAct `--max-steps`, while `agent-gwd` records every decision in a rotating SHA-256 hash-chained JSONL audit log.

---

## Deployment Topology

![QNX Agent Runtime Deployment Topology](docs/img/deployment-topology.svg)

---

## Trust-Zone Architecture

![Three-Zone Trust and QNX IPC Isolation Architecture](docs/img/trust-zones-architecture.svg)

### Component Overview

| Zone | Component | Responsibility |
|---|---|---|
| **Zone 0** | `agentd` | Bounded ReAct loop (`--live`), Session FSM (`IDLE`/`ACTIVE`/`SAFE_STOP`), 4096-byte `ContextBuilder`, monotonic heartbeat monitor, `SafeStop` latch |
| **Zone 1** | `agent-gwd` | Default-empty fail-closed `PolicyEngine` (`DENY > ALLOW`), single-use HMAC `ApprovalVerifier`, SHA-256 hash-chained `AuditLogger`, `ToolBroker`, `name_attach` IPC server, independent 1s background heartbeat thread |
| **Zone 2a** | `actuard` | Rate/bounds `Checker` (rejects regressed `dt` and NaNs), latched `ModeMachine` (`NOMINAL → RESTRICTED → SAFE_STOP`), active `Watchdog` thread |
| **Zone 2b** | `decided` | Self-contained C++17 linear + Platt-scaling risk scorer with `GoldenCheck::verify()` (no ORT runtime dependency) |
| **Zone 2c** | `runtime_assurance` | `ModeLadder`, `KillSwitch`, `CircuitBreakers` (`HALF_OPEN` single-probe), `SafetyMonitors`, `OodDetector` |
| **Operator** | `operator/agentctl`, `tui` | Runtime `status` (RSS/CPU/IPC RTT), `kill-switch`, HMAC `verify-policy`, terminal status UI |

### Gated ReAct Loop & Fail-Closed Escalation

![Gated ReAct Loop and Fail-Closed Escalation Flow](docs/img/gated-react-loop.svg)

1. **Loop 1 (`L0` Read-Only):** `agentd` asks `Qwen3.5-2B` to read `imu0` telemetry → `telemetry_read` passes Zone 1 `ALLOW` while `agent-gwd`'s background heartbeat thread keeps `actuard`'s 5s watchdog alive during LLM inference.
2. **Loop 2 (`L2` Unsigned Actuation):** LLM proposes `actuator_cmd(torque=2.0)` without an HMAC approval token → Zone 1 fails closed (`APPROVAL_REJECTED: APPROVAL_TOKEN_MISSING`) before `actuard` is ever touched.
3. **Loop 3 (`L2` Signed OOB Torque):** With a valid single-use HMAC token, LLM proposes `actuator_cmd(torque=9.5)` → Zone 1 consumes the nonce, Zone 2 `actuard` rejects `9.5` (outside `[-5, 5]`) and latches `SAFE_STOP`.

### Our Code vs. QNX Packages

| Component | Ownership | Notes |
|---|---|---|
| `agentd`, `agent-gwd`, `actuard`, `decided`, `runtime_assurance`, `operator` | Ours (Apache-2.0) | Pure C++17 + QNX `name_attach`/`MsgSend`/`TimerTimeout`/`ConnectClientInfo`/`procmgr_ability` |
| `llama-server` | QNX Official APK (`llama.cpp 0.0.9006-r1`, MIT) | Installed via `pkgin`; consumed out-of-process over `:8080` HTTP |

---

## Quick Start

- **QNX Version:** QNX OS 8.0 / QNX SDP 8.0.0 (`qnx800`)
- **Target:** QEMU `x86_64` with KVM (`QSTI` image: `output/ifs.bin` + `output/disk-qemu.vmdk`, 6 vCPUs, 8 GB RAM, SSH on `127.0.0.1:2222` as `qnxuser`), booted via `run-qsti-8g-fast.sh` (cross-compilation also supports `aarch64le`)
- **Toolchain:** QNX SDP 8.0 `qcc` / `q++` (`gcc_ntox86_64` / `gcc_ntoaarch64le`), CMake (`cmake/qnx-toolchain.cmake`), and official `llama.cpp` (`0.0.9006-r1`) APK on WSL2 Ubuntu 24.04

For full step-by-step instructions on installing WSL2, QNX SDP 8.0, QEMU/KVM, booting the QSTI image, configuring passwordless SSH, and installing QNX APKs, see the **[QNX OS 8.0 Environment Setup Guide](docs/qnx-environment-setup.md)**.

---

## Prerequisites

- **Host Build:** CMake ≥ 3.20, C++17 compiler (`g++`), Python 3.10+ (for `policy/policy_signer.py`, `supply_chain/sbom_verify.py`, and `scripts/demo_ui_server.py`).
- **QNX Cross-Compile:** QNX SDP 8.0 (`source ~/qnx800/qnxsdp-env.sh`).
- **QNX Target APK:** `pkgin install llama.cpp` (`0.0.9006-r1`) on the QNX 8.0 target; do **not** compile `llama.cpp` from source.
- **Model Weights:** Download `Qwen3.5-2B-UD-Q4_K_XL.gguf` (Apache-2.0) onto the QNX target (never committed to git).

---

## Build & Test

### Host Release & Sanitizer Presets

```bash
# Release build + all 7 CTest suites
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

cmake -S . -B build-qnx \
  -DCMAKE_TOOLCHAIN_FILE=cmake/qnx-toolchain.cmake \
  -DQNX_ARCH=x86_64 -DCMAKE_BUILD_TYPE=Release
cmake --build build-qnx -j
```

*(Pass `-DQNX_ARCH=aarch64le` for ARM64 targets.)*

### Policy Signing, SBOM Verification & Live Demo Console

```bash
export QNX_POLICY_HMAC_KEY="replace-with-32-byte-secret"
python3 policy/policy_signer.py sign policy/sample_policy.yaml
./build/host-release/operator/agentctl verify-policy policy/sample_policy.yaml --key "$QNX_POLICY_HMAC_KEY"
python3 supply_chain/sbom_verify.py generate --root build/host-release --out /tmp/sbom.json \
  agentd/agentd agent-gwd/agent-gwd actuard/actuard decided/decided operator/agentctl
python3 supply_chain/sbom_verify.py verify /tmp/sbom.json --root build/host-release

# Launch the Live Trust-Zone & ReAct Demo Console (http://127.0.0.1:3005)
python3 scripts/demo_ui_server.py --port 3005 --ssh-port 2222
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), [docs/DEVELOPER_GUIDE.md](docs/DEVELOPER_GUIDE.md), [docs/codelab.md](docs/codelab.md), and [sandbox/secpol_runtime.secpol](sandbox/secpol_runtime.secpol) for full SDK, trust-zone, and secpol details.

---

## Using as an SDK & Example Agents

![Declarative YAML Agents and C++17 SDK Composition](docs/img/yaml-sdk-composition.svg)

`qnx-agent-runtime` exports CMake targets (`qnx_agent_runtime::sdk`, `::agentd`, `::agent_gwd`, `::actuard`, `::decided`, `::runtime_assurance`) and `pkg-config` (`qnx_agent_runtime.pc`):

```bash
cmake --install build/host-release --prefix /tmp/qnx_sdk_install
```

- **External Tools + Context Tagging (`ToolSpec`):** Register C++ tools in your own app with `domain`, `summary`, `priority` (for `ContextBuilder`'s 4096-byte budget), `L0`–`L3` autonomy, and `actuard` bounds.
- **Separate-YAML Agents & Sub-Agents (`agentd --config`):** Define `react`, `tool_calling`, or `supervisor` agents in standalone `*.yaml` files (`policy/schema/agent.schema.json`). Supervisor YAMLs reference child sub-agent YAMLs by path with automatic cycle detection, privilege attenuation (`effective_autonomy = min(parent, child)`), and budget inheritance.

### Ready-to-Run Examples (`examples/`)

| Example | Pattern | What It Demonstrates |
|---|---|---|
| **Simple Agent:** [examples/agents/simple_telemetry_agent.yaml](examples/agents/simple_telemetry_agent.yaml) | `tool_calling` (`L0`) | Minimal single-file YAML agent that reads QNX system/IMU telemetry (`agentd --config examples/agents/simple_telemetry_agent.yaml --prompt "Read telemetry from imu0"`) |
| **Complex Multi-Agent:** [examples/agents/complex_plant_supervisor/plant_supervisor.yaml](examples/agents/complex_plant_supervisor/plant_supervisor.yaml) | `supervisor` (`L2`) + 2 sub-agents | Parent `L2` supervisor orchestrating two separate-YAML sub-agents (`L0` [sensor_diagnostics.yaml](examples/agents/complex_plant_supervisor/sensor_diagnostics.yaml) + `L1` [anomaly_triage.yaml](examples/agents/complex_plant_supervisor/anomaly_triage.yaml)) and gating `L2` `actuator_cmd` with HMAC + `actuard` |
| **External C++ SDK App:** [examples/external_sdk_app/main.cpp](examples/external_sdk_app/main.cpp) | CMake `find_package(qnx_agent_runtime)` | Standalone C++17 app outside the repo linking `qnx_agent_runtime::sdk`, registering custom context-tagged tools (`valve_sensor`, `valve_actuate`), and running a YAML supervisor + sub-agent |

- **Hands-On Codelab:** Follow [docs/codelab.md](docs/codelab.md) and [docs/DEVELOPER_GUIDE.md](docs/DEVELOPER_GUIDE.md).

---

## Licence & Notice

Licensed under the Apache License, Version 2.0. See [LICENSE](LICENSE) and [NOTICE](NOTICE).

> **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.  
> **Timing Caveat:** All timing figures are **Grade C — QEMU Emulated** results only. No hardware benchmarks are claimed. Results on real QNX hardware will differ.
