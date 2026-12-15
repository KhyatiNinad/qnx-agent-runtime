id: qnx-agent-runtime-codelab
title: Build & Run a Safety-Gated Multi-Agent App with QNX Agent Runtime SDK
summary: Install the qnx-agent-runtime C++17 SDK, build an external app with context-tagged tools, compose a supervisor YAML agent with an L0 sub-agent, sign a policy, and verify fail-closed execution on QNX OS 8.0.
categories: AI & Safety, Embedded & RTOS
tags: qnx8, agent-runtime, cpp17, safety, codelab
platforms: QNX SDP 8.0, QEMU x86_64, Ubuntu, WSL2
status: published
authors: QNX Harness Adapter Team
feedback_link: https://github.com/KhyatiNinad/qnx-agent-runtime/issues

# Build & Run a Safety-Gated Multi-Agent App with QNX Agent Runtime SDK

> **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.  
> **Timing Caveat:** All QNX QEMU timing measurements are **Grade C — QEMU Emulated** (`TIMING_CAVEAT: QEMU timing is relative only`).

---

## 1. Overview & Architecture
Duration: 03:00

In this codelab, you will build a safety-gated, multi-agent C++17 application using **`qnx-agent-runtime`** (`qnx_agent_runtime::sdk`) and deploy it onto **QNX OS 8.0 (`x86_64` QEMU)** against QNX's official `llama.cpp` APK (`llama-server :8080`).

![Three-Zone Trust and QNX IPC Isolation Architecture](img/trust-zones-architecture.svg)

**What you will accomplish:**
1. Build, test, and install `qnx-agent-runtime` as a reusable CMake package (`find_package(qnx_agent_runtime)`).
2. Inspect an external C++17 consumer app (`examples/external_sdk_app/`) with `ToolSpec` context priority tags (`4096`-byte ceiling).
3. Compose a `supervisor` YAML agent delegating read-only telemetry to a separate-YAML `L0` sub-agent.
4. Sign `policy.yaml` with HMAC-SHA256 and run host sanitizer tests (`host-asan-ubsan`).
5. Cross-compile for QNX OS 8.0 and verify fail-closed `APPROVAL_REJECTED` / `SAFE_STOP` execution live against `llama-server`.

![Gated ReAct Loop and Fail-Closed Escalation Flow](img/gated-react-loop.svg)

---

## 2. Build, Test, and Install the SDK
Duration: 05:00

Clone the repository on Ubuntu / WSL2 and build the host SDK:

```bash
git clone https://github.com/KhyatiNinad/qnx-agent-runtime.git
cd qnx-agent-runtime
cmake --preset host-release
cmake --build build/host-release -j
ctest --test-dir build/host-release --output-on-failure
cmake --install build/host-release --prefix /tmp/qnx_sdk_install
```

Verify `/tmp/qnx_sdk_install/lib/cmake/qnx_agent_runtime/qnx_agent_runtimeConfig.cmake` and headers under `/tmp/qnx_sdk_install/include/qnx_agent_runtime/` exist.

---

## 3. Inspect & Build the External Consumer C++ App
Duration: 05:00

![YAML and C++17 SDK Composition](img/yaml-sdk-composition.svg)

The standalone consumer project at `examples/external_sdk_app/` lives completely outside the SDK's build tree:
- `examples/external_sdk_app/CMakeLists.txt` uses `find_package(qnx_agent_runtime REQUIRED)` and links `qnx_agent_runtime::sdk`.
- `examples/external_sdk_app/main.cpp` wires:
  1. `PolicyEngine` + `AuditLogger` + `ToolBroker`
  2. `AgentRunner` attached to the in-process `ToolBroker`
  3. Two context-tagged external tools via `agentd::ToolSpec`:
     - `valve_sensor` (`domain: "telemetry"`, `priority: 95`, `L0`)
     - `valve_actuate` (`domain: "actuation"`, `priority: 100`, `L2`, `requires_approval: true`, `actuard_guarded: true`)

Build it against your installed SDK:

```bash
cmake -S examples/external_sdk_app -B /tmp/ext_sdk_build \
  -DCMAKE_PREFIX_PATH=/tmp/qnx_sdk_install
cmake --build /tmp/ext_sdk_build -j
```

---

## 4. Review Separate-YAML Sub-Agent & Supervisor Configs
Duration: 04:00

1. **Sub-Agent (`examples/external_sdk_app/agents/sensor_diag.yaml`):**
   - `pattern: "tool_calling"`, `autonomy_level: "L0"`, `max_steps: 2`, only exposes `valve_sensor`.
   - Test standalone with `agentd --config examples/external_sdk_app/agents/sensor_diag.yaml --prompt "Read channel ch0"`.
2. **Parent Supervisor (`examples/external_sdk_app/agents/plant_supervisor.yaml`):**
   - `pattern: "supervisor"`, `autonomy_level: "L2"`, exposes `valve_actuate` and references `./sensor_diag.yaml` under `sub_agents`.

> aside positive
> **Fail-Closed Composition:** `AgentConfig::load_from_file()` enforces cycle detection, privilege attenuation (`min(parent, child)`), and budget inheritance automatically so a sub-agent can never escalate above its parent.

---

## 5. Sign the Policy YAML & Verify Under Sanitizers
Duration: 05:00

Sign the policy bundle with HMAC-SHA256:

```bash
export QNX_POLICY_HMAC_KEY="demo-32-byte-hmac-key-for-qnx-rt"
python3 policy/policy_signer.py validate examples/external_sdk_app/policy/plant_policy.yaml
python3 policy/policy_signer.py sign examples/external_sdk_app/policy/plant_policy.yaml
```

Run the host ASan/UBSan suite (including `sdk_yaml_agent_tests`, `test_adversarial`, `test_fault_injection`, and `test_fuzz_faults`):

```bash
cmake --preset host-asan-ubsan
cmake --build build/host-asan -j
ctest --test-dir build/host-asan --output-on-failure
```

---

## 6. Cross-Compile & Run on QNX OS 8.0 QEMU
Duration: 08:00

![QNX Agent Runtime Deployment Topology](img/deployment-topology.svg)

1. **Cross-compile and install the SDK into a QNX staging prefix:**
   ```bash
   source ~/qnx800/qnxsdp-env.sh
   cmake -S . -B build-qnx \
     -DCMAKE_TOOLCHAIN_FILE=cmake/qnx-toolchain.cmake \
     -DQNX_ARCH=x86_64 -DCMAKE_BUILD_TYPE=Release
   cmake --build build-qnx -j
   cmake --install build-qnx --prefix /tmp/qnx_sdk_qnx800
   ```
2. **Cross-compile `examples/external_sdk_app` for QNX 8.0:**
   ```bash
   cmake -S examples/external_sdk_app -B /tmp/ext_sdk_qnx \
     -DCMAKE_TOOLCHAIN_FILE=cmake/qnx-toolchain.cmake \
     -DQNX_ARCH=x86_64 -DCMAKE_PREFIX_PATH=/tmp/qnx_sdk_qnx800
   cmake --build /tmp/ext_sdk_qnx -j
   ```
3. **Ensure `llama-server` (`llama.cpp` APK `0.0.9006-r1`) is running on the QNX VM** (see [QNX Environment Setup](qnx-environment-setup.md)):
   ```sh
   # On QNX VM:
   llama-server -m /data/models/Qwen3.5-2B-UD-Q4_K_XL.gguf --host 127.0.0.1 --port 8080 -t 4 -c 4096 &
   curl -s http://127.0.0.1:8080/health
   ```
4. **Deploy `/tmp/ext_sdk_qnx/external_sdk_app`, YAML configs, and signed policy to QNX `/tmp/` and run:**
   ```sh
   # On QNX VM:
   export QNX_POLICY_HMAC_KEY="demo-32-byte-hmac-key-for-qnx-rt"
   /tmp/external_sdk_app /tmp/plant_supervisor.yaml /tmp/plant_policy.yaml \
     "Inspect valve ch0 and set valve_actuate to 25%"
   ```
   - `valve-diag` (`L0` sub-agent) reads `valve_sensor` and returns pressure/temperature.
   - Without a single-use HMAC token, `valve_actuate` fails closed with `APPROVAL_REJECTED`.
   - Every decision is recorded in `/tmp/external_sdk_audit.jsonl` with a SHA-256 hash chain.

> aside negative
> **ABI & Safety Isolation:** Never link QNX's Clang-21 `libllama.so` directly into `q++` binaries. Keep LLM reasoning in `llama-server` over localhost HTTP while `agent-gwd` and `actuard` enforce policy and physical bounds across QNX IPC (`name_attach` / `MsgSend`).
