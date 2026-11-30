# `qnx-agent-runtime` Architecture & Assurance Notes

> *"QNX" is a descriptive term only. Not affiliated with BlackBerry Limited or QNX Software Systems.*

## 1. Trust Zones & IPC Topology

`qnx-agent-runtime` isolates LLM inference (`agentd`) from deterministic policy mediation (`agent-gwd`) and safety-critical actuator enforcement (`actuard`):

- **Trust Zone 0 (`agentd`):** Talks OpenAI `/v1/chat/completions` HTTP (optional `--grammar <gbnf>`) to QNX `apk` `llama-server`. Has zero direct hardware access.
- **Trust Zone 1 (`agent-gwd`):** Mediates every tool call over QNX `name_attach` / `MsgSend` + `TimerTimeout` (`runtime_ipc.h`). Enforces `ConnectClientInfo` UID allowlisting, `PolicyEngine` (`DENY > ALLOW`), single-use HMAC-SHA256 nonces (`ApprovalVerifier`), rotating SHA-256 hash-chained JSONL audit logs (`.1`/`.2`/`.3`), and runs an independent background `kActCmdStatus` heartbeat thread (`--actuard <ch> --heartbeat-ms <ms>`) so long LLM turns never starve `actuard`'s watchdog.
- **Trust Zone 2 (`actuard` & `decided`):** Enforces finite bounds/rate-of-change checks, latched `SAFE_STOP` state machine, watchdog expiry (`--watchdog-ms`), and Platt-calibrated ONNX risk scoring (`decided`).

## 2. Privilege Drop, Secpol & Telemetry

- Pass `--drop-privs` (with `QNX_DROP_UID` / `QNX_DROP_GID`) to invoke `procmgr_ability(PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | ...)` + `setgid`/`setuid` on QNX 8.0.
- Starter `secpolcompile` type definitions live in [sandbox/secpol_runtime.secpol](../sandbox/secpol_runtime.secpol).
- Live RSS/CPU/IPC RTT metrics are collected via [telemetry/proc_sampler.h](../telemetry/proc_sampler.h) for `agentctl status`.
