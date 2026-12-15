# `qnx-agent-runtime` Architecture & SDK Notes

> **Target:** QNX OS 8.0 (`x86_64` & `aarch64le`)  
> **Prerequisites:** See [`qnx-environment-setup.md`](qnx-environment-setup.md) for QNX QEMU setup + `llama.cpp` APK and [`../installation-guide.md`](../installation-guide.md) for full build/deploy steps.  
> **Timing Caveat:** All QNX QEMU measurements are **Grade C — QEMU Emulated** (`TIMING_CAVEAT: QEMU timing is relative only`).

---

## 1. Trust Zones & IPC Topology

`qnx-agent-runtime` isolates untrusted LLM inference (`agentd`) from deterministic policy mediation (`agent-gwd`) and safety-critical actuator enforcement (`actuard`) across native QNX OS 8.0 IPC channels:

![Three-Zone Trust and QNX IPC Isolation Architecture](img/trust-zones-architecture.svg)

- **Trust Zone 0 (`agentd` / `qnx_agent_runtime::agentd`):** Runs a bounded ReAct loop (`--live --max-steps 6`, hard 4096-byte `ContextBuilder` cap) and talks OpenAI `/v1/chat/completions` HTTP (optional `--grammar <gbnf>`) to QNX's official `llama.cpp` APK (`llama-server :8080`). Has zero direct hardware access.
- **Trust Zone 1 (`agent-gwd` / `qnx_agent_runtime::agent_gwd`):** Mediates every tool call over QNX `name_attach` / `MsgSend` + `TimerTimeout` (`runtime_ipc.h`) or in-process `ToolBroker`. Enforces `ConnectClientInfo` UID allowlisting, `PolicyEngine` (`DENY > ALLOW`, empty by default), single-use HMAC-SHA256 nonces (`ApprovalVerifier`), rotating SHA-256 hash-chained JSONL audit logs (`.1`/`.2`/`.3`), and runs an independent background `kActCmdStatus` heartbeat thread (`--actuard <ch> --heartbeat-ms <ms>`).
- **Trust Zone 2 (`actuard`, `decided`, `runtime_assurance`):** Enforces finite bounds/rate-of-change checks, latched `SAFE_STOP` state machine, watchdog expiry (`--watchdog-ms`), and self-contained Platt-calibrated risk scoring (`decided_lib`, zero ORT dependency).

![QNX Agent Runtime Deployment Topology](img/deployment-topology.svg)

---

## 2. Gated ReAct Loop & Fail-Closed Escalation

![Gated ReAct Loop and Fail-Closed Escalation Flow](img/gated-react-loop.svg)

1. **`L0` Read-Only Telemetry:** Allowed immediately by Zone 1 while `agent-gwd`'s background heartbeat thread keeps `actuard`'s 5-second watchdog alive during long CPU LLM turns.
2. **Unsigned `L2+` Actuation:** Blocked fail-closed in Zone 1 (`APPROVAL_REJECTED`) before `actuard` is ever touched.
3. **Out-of-Range `L2+` Actuation:** Even with a valid single-use HMAC nonce, Zone 2 `actuard` rejects out-of-bounds (`[-5, 5]`), `NaN`, or regressed-`dt` commands and latches `SAFE_STOP` until explicit operator reset.

---

## 3. SDK & Composable YAML Agent Model

![YAML and C++17 SDK Composition](img/yaml-sdk-composition.svg)

- **Library Targets:** `qnx_agent_runtime::sdk` bundles `agentd_lib`, `agent_gwd_lib`, `actuard_lib`, `decided_lib`, and `runtime_assurance` via `find_package(qnx_agent_runtime)` or `pkg-config`.
- **`ToolSpec` & `ContextBuilder`:** Tools carry `ToolContextTag` (`domain`, `summary`, `priority`) and `ToolSecurityMeta` (`min_autonomy`, `requires_approval`, `actuard_guarded`). `ToolRegistry` dynamically builds OpenAI `tools_json` filtered by autonomy level, and `ContextBuilder` packs `[domain] name: summary` by descending priority within the 4096-byte cap.
- **`AgentConfig` & `AgentRunner`:** Supports `react`, `tool_calling`, and `supervisor` patterns from standalone `*.yaml` files (`policy/schema/agent.schema.json`). Separate-YAML `sub_agents` are exposed as `delegate_<id>` tools with fail-closed cycle detection, privilege attenuation (`min(parent, child)`), and budget inheritance.

---

## 4. Privilege Drop, Secpol & Telemetry

- Pass `--drop-privs` (with `QNX_DROP_UID` / `QNX_DROP_GID`) to invoke `procmgr_ability(PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | ...)` + `setgid`/`setuid` on QNX 8.0.
- Starter `secpolcompile` type definitions live in [sandbox/secpol_runtime.secpol](../sandbox/secpol_runtime.secpol).
- Live RSS/CPU/IPC RTT metrics are collected via [telemetry/proc_sampler.h](../telemetry/proc_sampler.h) for `agentctl status`.

---

> **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.
