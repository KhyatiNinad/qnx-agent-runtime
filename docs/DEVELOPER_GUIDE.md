# Developer Guide — QNX Agent Runtime SDK

> **Target:** QNX OS 8.0 (`qcc`/`q++`, C++17) & Linux/WSL2 Host (`g++`)  
> **Prerequisites:** See [`qnx-environment-setup.md`](qnx-environment-setup.md) for QNX QEMU + `llama.cpp` APK setup and [`../installation-guide.md`](../installation-guide.md) for full build and demo launch commands.

---

## 1. SDK Overview: C++17 Runtime vs. Host Tooling

`qnx-agent-runtime` is a **C++17 SDK** for QNX OS 8.0 and Linux/WSL2 hosts. Python is used **only** for host-side policy signing (`policy/policy_signer.py`), SBOM generation (`supply_chain/sbom_verify.py`), and integration test harnesses—target binaries have zero Python dependency.

### Exported CMake Targets

| Target | Purpose |
|---|---|
| `qnx_agent_runtime::sdk` | Umbrella interface target linking all 5 libraries below |
| `qnx_agent_runtime::agentd` | `AgentConfig`, `AgentRunner` (`react`, `tool_calling`, `supervisor`), `ToolRegistry`, `ToolSpec`, `ContextBuilder`, `LlmClient` |
| `qnx_agent_runtime::agent_gwd` | `PolicyEngine`, `ToolBroker`, `AuditLogger`, `ApprovalVerifier`, `DecisionBridge`, `runtime_ipc.h` |
| `qnx_agent_runtime::actuard` | `ActuationChecker`, `ModeMachine`, `Watchdog` |
| `qnx_agent_runtime::decided` | `Scorer`, `Calibration`, `GoldenCheck` |
| `qnx_agent_runtime::runtime_assurance` | `ModeLadder`, `KillSwitch`, `CircuitBreakers`, `SafetyMonitors`, `OodDetector` |

---

## 2. Installing & Linking the SDK

### Option A: `find_package(qnx_agent_runtime)` (Recommended)
```bash
cmake --preset host-release
cmake --build build/host-release -j
cmake --install build/host-release --prefix /opt/qnx-agent-sdk
```
In your external project's `CMakeLists.txt`:
```cmake
find_package(qnx_agent_runtime REQUIRED)
add_executable(my_agent main.cpp)
target_link_libraries(my_agent PRIVATE qnx_agent_runtime::sdk)
```
Configure with `-DCMAKE_PREFIX_PATH=/opt/qnx-agent-sdk`.

### Option B: `add_subdirectory`
```cmake
add_subdirectory(path/to/qnx-agent-runtime qnx_agent_runtime_build)
target_link_libraries(my_agent PRIVATE qnx_agent_runtime::sdk)
```

---

## 3. Registering & Tagging External Tools (`ToolSpec`)

Use `agentd::ToolSpec` to attach OpenAI parameter schemas, context tags (`domain`, `summary`, `priority` for `ContextBuilder`'s 4096-byte budget), and security metadata (`min_autonomy`, `requires_approval`, `actuard_guarded`):

```cpp
agentd::ToolSpec sensor_spec;
sensor_spec.name = "valve_sensor";
sensor_spec.description = "Read external hydraulic valve pressure and temperature";
sensor_spec.parameters_json_schema =
    R"({"type":"object","properties":{"channel":{"type":"string"}},"required":["channel"]})";
sensor_spec.context = {"telemetry", "Read valve pressure (bar) & temp (C)", 95, true};
sensor_spec.security.min_autonomy = 0; // L0

runner.register_tool(sensor_spec, [](const std::string& args) {
    return "valve_sensor[" + args + "]: pressure=3.4bar, temp=44.1C";
});
```

- **Priority Packing:** `ContextBuilder` sorts tools by `context.priority` (0–100) so critical tools survive truncation within the hard 4096-byte context cap.
- **Fail-Closed Broker:** `ToolBroker` starts empty. Unregistered tools return `UNREGISTERED_TOOL` and are denied and logged.

---

## 4. Authoring Composable YAML Agents (`agent.yaml`)

![YAML and C++17 SDK Composition](img/yaml-sdk-composition.svg)

Every agent—including sub-agents—is defined in its own standalone YAML file validated against `policy/schema/agent.schema.json`.

### Patterns (`pattern`)
- `tool_calling`: Bounded 1-turn / 2-step deterministic tool dispatch.
- `react`: Multi-step Thought → Tool Call → Observation loop bounded by `budgets.max_steps` and `budgets.deadline_ms`.
- `supervisor`: Parent agent that exposes entries in `sub_agents:` as `delegate_<id>(task)` tools.

### Separate-YAML Sub-Agents & Security Invariants
A supervisor YAML references child agent YAMLs by relative or absolute path:
```yaml
sub_agents:
  - id: "valve-diag"
    config: "./sensor_diag.yaml"
    description: "Delegate read-only hydraulic valve inspection to L0 sub-agent."
```
`AgentConfig::load_from_file()` enforces:
1. **Cycle Detection:** Circular `sub_agents` graphs fail closed at load time.
2. **Privilege Attenuation:** `effective_autonomy = min(parent.autonomy, child.autonomy)` — a sub-agent can never escalate above its parent.
3. **Budget Inheritance:** Child `max_steps` and `deadline_ms` are capped by the parent's budgets.

---

## 5. Security, Policy Signing & Approvals

- **Policy (`policy.yaml`):** Evaluated by `PolicyEngine` (`DENY > ALLOW`). Sign with:
  ```bash
  export QNX_POLICY_HMAC_KEY="replace-with-32-byte-secret"
  python3 policy/policy_signer.py sign my_policy.yaml
  ```
- **Single-Use HMAC Tokens (`L2`/`L3`):** Tools marked `REQUIRE_APPROVAL` require a compact HMAC-SHA256 token minted via `agent_gwd::ApprovalVerifier::mint_compact_token(key, tool_name, nonce, ttl_sec)`. Replayed tokens are rejected (`APPROVAL_TOKEN_NONCE_REPLAYED`).
- **External Risk Endpoint (`--decision-endpoint`):** `agent-gwd` can query an external HTTP endpoint (`DecisionBridge`) before executing any tool and fails closed on timeout or unsafe classification.

See [examples/external_sdk_app](../examples/external_sdk_app/main.cpp) for a complete working reference, or follow [docs/codelab.md](codelab.md).

---

## 6. Running Against QNX `llama-server` (`:8080`)

`agentd` connects out-of-process to QNX's official `llama.cpp` APK (`0.0.9006-r1`) over localhost HTTP so Clang-21 `libllama.so` never shares an address space with QNX SDP `q++` binaries:

```sh
# Inside QNX OS 8.0 QEMU (after pkgin install llama.cpp)
llama-server -m /data/models/Qwen3.5-2B-UD-Q4_K_XL.gguf --host 127.0.0.1 --port 8080 -t 4 -c 4096
curl -s http://127.0.0.1:8080/health
```

Point `agentd` to `--llm-url http://127.0.0.1:8080` (with optional `--grammar policy/gbnf/tool_call.gbnf`). Note that `decided` uses pure C++17 linear + Platt scoring and requires **no** `onnxruntime` APK.

---

> **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.  
> **Timing Caveat:** All QNX QEMU measurements are **Grade C — QEMU Emulated** (`TIMING_CAVEAT: QEMU timing is relative only`).
