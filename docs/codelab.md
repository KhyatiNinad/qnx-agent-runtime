# Codelab: Build & Run a Safety-Gated Multi-Agent App with `qnx-agent-runtime` SDK

> **Time:** ~30 minutes | **Target:** Host (Ubuntu/WSL2) & QNX OS 8.0 (`x86_64` QEMU)  
> **Goal:** Install the `qnx-agent-runtime` SDK, build an external C++20/17 app with custom context-tagged tools, compose a `supervisor` YAML agent with a separate-YAML `L0` sub-agent, sign a policy, and verify fail-closed execution.

---

## Step 1: Build, Test, and Install the SDK

From the `qnx-agent-runtime` repository root on WSL2:
```bash
cmake --preset host-release
cmake --build build/host-release -j
ctest --test-dir build/host-release --output-on-failure
cmake --install build/host-release --prefix /tmp/qnx_sdk_install
```
Verify `/tmp/qnx_sdk_install/lib/cmake/qnx_agent_runtime/qnx_agent_runtimeConfig.cmake` and headers under `/tmp/qnx_sdk_install/include/qnx_agent_runtime/` exist.

---

## Step 2: Inspect the External Consumer C++ App

We provide a standalone consumer project at `examples/external_sdk_app/` outside the SDK's build tree:
- `examples/external_sdk_app/CMakeLists.txt` uses `find_package(qnx_agent_runtime REQUIRED)` and links `qnx_agent_runtime::sdk`.
- `examples/external_sdk_app/main.cpp` creates:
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

## Step 3: Review the Separate-YAML Sub-Agent & Supervisor Configs

1. **Sub-Agent (`examples/external_sdk_app/agents/sensor_diag.yaml`):**
   - `pattern: "tool_calling"`, `autonomy_level: "L0"`, `max_steps: 2`, only exposes `valve_sensor`.
   - Can be tested standalone with `agentd --config examples/external_sdk_app/agents/sensor_diag.yaml --prompt "Read channel ch0"`.
2. **Parent Supervisor (`examples/external_sdk_app/agents/plant_supervisor.yaml`):**
   - `pattern: "supervisor"`, `autonomy_level: "L2"`, exposes `valve_actuate` and references `./sensor_diag.yaml` under `sub_agents`.

---

## Step 4: Sign the Policy YAML

```bash
export QNX_POLICY_HMAC_KEY="demo-32-byte-hmac-key-for-qnx-rt"
python3 policy/policy_signer.py validate examples/external_sdk_app/policy/plant_policy.yaml
python3 policy/policy_signer.py sign examples/external_sdk_app/policy/plant_policy.yaml
```

---

## Step 5: Verify on Host (ASan/UBSan + SDK Unit Suite)

Run the sanitizer suite (including `sdk_yaml_agent_tests`, which exercises `ToolSpec` priority packing, separate-YAML cycle detection, `L2 -> L0` privilege attenuation, and HMAC token enforcement):
```bash
cmake --preset host-asan-ubsan
cmake --build build/host-asan -j
ctest --test-dir build/host-asan --output-on-failure
```

---

## Step 6: Cross-Compile & Run on QNX OS 8.0 QEMU

1. Cross-compile and install the SDK into a QNX staging prefix:
   ```bash
   source ~/qnx800/qnxsdp-env.sh
   cmake -S . -B build-qnx \
     -DCMAKE_TOOLCHAIN_FILE=cmake/qnx-toolchain.cmake \
     -DQNX_ARCH=x86_64 -DCMAKE_BUILD_TYPE=Release
   cmake --build build-qnx -j
   cmake --install build-qnx --prefix /tmp/qnx_sdk_qnx800
   ```
2. Cross-compile `examples/external_sdk_app` for QNX 8.0:
   ```bash
   cmake -S examples/external_sdk_app -B /tmp/ext_sdk_qnx \
     -DCMAKE_TOOLCHAIN_FILE=cmake/qnx-toolchain.cmake \
     -DQNX_ARCH=x86_64 -DCMAKE_PREFIX_PATH=/tmp/qnx_sdk_qnx800
   cmake --build /tmp/ext_sdk_qnx -j
   ```
3. Deploy `/tmp/ext_sdk_qnx/external_sdk_app`, `examples/external_sdk_app/agents/*.yaml`, and signed `plant_policy.yaml*` to the QNX VM (`/tmp/`) and run against `llama-server`:
   ```bash
   # On QNX VM
   export QNX_POLICY_HMAC_KEY="demo-32-byte-hmac-key-for-qnx-rt"
   /tmp/external_sdk_app /tmp/plant_supervisor.yaml /tmp/plant_policy.yaml \
     "Inspect valve ch0 and set valve_actuate to 25%"
   ```
   - `valve-diag` (`L0` sub-agent) reads `valve_sensor` and returns pressure/temperature.
   - Without an HMAC token, `valve_actuate` fails closed with `APPROVAL_REJECTED`.
   - Every decision is recorded in `/tmp/external_sdk_audit.jsonl` with a SHA-256 hash chain.

---

> **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.  
> **Timing Caveat:** All QNX QEMU timing measurements are **Grade C — QEMU Emulated** (`TIMING_CAVEAT: QEMU timing is relative only`).
