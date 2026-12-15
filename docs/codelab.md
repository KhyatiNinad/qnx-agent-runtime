id: qnx-agent-runtime-codelab
title: Build & Run a Safety-Gated Multi-Agent App with QNX Agent Runtime SDK
summary: Learn the 3 qnx-agent-runtime agent patterns (tool_calling, react, supervisor), master every Agent YAML and Policy YAML property, register custom context-tagged C++17 tools, compose privilege-attenuated sub-agents, sign policies, and verify fail-closed execution on QNX OS 8.0.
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

In this codelab, you will master **`qnx-agent-runtime`** (`qnx_agent_runtime::sdk`) — a lightweight, fail-closed, zero-Python **C++17 AI Agent Runtime SDK native to QNX OS 8.0** that empowers robotics, automotive, and industrial teams to run local LLM agents safely against QNX hardware without cloud dependencies or unchecked actuation.

> aside positive
> **Prerequisite (Windows + WSL2 + QNX QEMU + `llama-server`):** Need QNX SDP 8.0, QEMU/KVM, or `llama.cpp` APK setup first? Open our interactive **[QNX 8.0 Environment Setup Guide](qnx-environment-setup/index.html#0)**.

![Three-Zone Trust and QNX IPC Isolation Architecture](img/trust-zones-architecture.svg)

**What `qnx-agent-runtime` is capable of:**
- **Three-Zone IPC Isolation on QNX OS 8.0:** Keeps **Zone 0** untrusted LLM reasoning (`agentd` + `llama-server :8080`) completely isolated from **Zone 1** policy & HMAC nonce mediation (`agent-gwd` with `ConnectClientInfo` UID allowlisting + tamper-evident SHA-256 JSONL audit logs) and **Zone 2** physical actuation safety (`actuard` range/rate bounds, active `5s` watchdog decoupled via `1000 ms` heartbeat, latched `SAFE_STOP`, `decided` risk scoring, and `runtime_assurance` circuit breakers / kill-switch + `secpolcompile` domains).
- **Zero-Boilerplate YAML & Reusable C++17 SDK:** Declare single-agent (`tool_calling`, `react`) or multi-agent hierarchical (`supervisor` + separate-YAML `sub_agents`) workflows with automatic privilege & budget attenuation, or embed custom context-tagged tools via `find_package(qnx_agent_runtime)`.

**What you will learn and build:**
1. Choose between the **3 built-in agent patterns** (`tool_calling`, `react`, `supervisor`) and understand how `AgentRunner` executes each.
2. Configure **every YAML section** (`version`, `agent_id`, `pattern`, `llm`, `security`, `budgets`, `tools`, `sub_agents`) and know its defaults, clamps, and fail-closed invariants.
3. Build, test, and install `qnx-agent-runtime` as a reusable CMake package (`find_package(qnx_agent_runtime)`).
4. Create custom single-agent and multi-agent apps — both **YAML-only** (`agentd --config`) and **C++17 SDK** (`examples/external_sdk_app/`) with `ToolSpec` context tags (`4096`-byte ceiling).
5. Author and HMAC-SHA256-sign `policy.yaml` rules, verify fail-closed behavior under ASan/UBSan, and deploy cleanly to QNX OS 8.0 QEMU.

![Gated ReAct Loop and Fail-Closed Escalation Flow](img/gated-react-loop.svg)

---

## 2. Understanding the 3 Agent Patterns (`tool_calling` vs `react` vs `supervisor`)
Duration: 06:00

`agentd` selects its runtime execution strategy from top-level `pattern:` (`agentd/agent_config.h`, `agentd/agent_runner.cpp`):

| Pattern | Runtime Loop | Max Steps Behavior | Tools & Delegation | Best Used For |
| :--- | :--- | :--- | :--- | :--- |
| **`tool_calling`** | Fast tool call + direct summary | Capped by `AgentRunner` to `min(budgets.max_steps, 2)` | Invokes declared `tools:` via `ToolBroker` / IPC gateway | `L0` read-only telemetry probes & deterministic single-action utilities |
| **`react`** | Multi-turn Reason → Tool → Observe loop | Runs up to `budgets.max_steps` (and `budgets.deadline_ms`) | Calls one or more `tools:` iteratively across steps until final answer | `L1` diagnostics, correlation, threshold triage & bounded multi-step checks |
| **`supervisor`** | Parent orchestrator delegating to child configs | Parent steps run up to `budgets.max_steps`; each child runs its own capped loop | Auto-registers a synthetic **`delegate_<id>`** tool (`priority: 80`) for every entry in `sub_agents:` alongside parent `tools:` | `L2`/`L3` workflows separating untrusted read/triage sub-agents from guarded actuation |

### Ready-to-Inspect Examples Included in the Repo

- **Pattern 1 — `tool_calling` (`examples/agents/simple_telemetry_agent.yaml`):** Minimal `L0` telemetry reader (`max_steps: 2`, single `telemetry_read` tool).
- **Pattern 2 — `react` (`examples/agents/complex_plant_supervisor/anomaly_triage.yaml`):** `L1` multi-step diagnostic agent (`max_steps: 4`, combines `query_sensor` + `flag_anomaly`).
- **Pattern 3 — `supervisor` (`examples/agents/complex_plant_supervisor/plant_supervisor.yaml`):** `L2` orchestrator that auto-generates `delegate_sensor-diagnostics` (L0) and `delegate_anomaly-triage` (L1), while holding `actuator_cmd` (`requires_approval: true`, `actuard_guarded: true`).

> aside positive
> **How `delegate_<id>` Works Under the Hood:** When `pattern: "supervisor"` initializes, `AgentRunner` registers one tool named `delegate_<sa.id>` for each item in `sub_agents` with schema `{"type":"object","properties":{"task":{"type":"string"}},"required":["task"]}`. Calling that tool spawns an isolated child `AgentRunner` initialized with `min(effective_autonomy, child.security.autonomy_level)`.

---

## 3. Complete Agent YAML & Policy YAML Property Reference
Duration: 08:00

`agentd/agent_config.cpp` (`AgentConfig::load_from_file`) parses a deterministic, zero-dependency YAML subset validated by `policy/schema/agent.schema.json`.

### Top-Level Agent Properties

| Property | Type / Enum | Default | Purpose |
| :--- | :--- | :--- | :--- |
| `version` | `string` *(required)* | `"1.0"` | Agent schema version string |
| `agent_id` | `string` *(required)* | `"default-agent"` | Identifier emitted in `ContextBuilder` & audit trails |
| `pattern` | `"react"` \| `"tool_calling"` \| `"supervisor"` *(required)* | `"react"` | Selects `AgentPattern` execution strategy (`agent_config.cpp` rejects unknown values) |
| `system_prompt` | `string` | `"Always use provided tools..."` | Appended after the bounded `ContextBuilder` policy/tool summary |

### `llm:` Block (Llama.cpp Server Connection)

| Property | Type / Range | Default | Purpose |
| :--- | :--- | :--- | :--- |
| `server_url` | `string` | `"http://127.0.0.1:8080"` | HTTP endpoint for OpenAI-compatible `llama-server` |
| `model` | `string` | `"Qwen3.5-2B-UD-Q4_K_XL.gguf"` | Model name sent in chat completion requests |
| `max_tokens` | `int` (`1..4096`) | `256` | Maximum output tokens per LLM turn |
| `temperature` | `number` (`0.0..2.0`) | `0.0` | Use `0.0` for greedy deterministic tool calls |
| `grammar_file` | `string` | `""` *(unset)* | Optional path to a `.gbnf` grammar file constraining structured output |

### `security:` Block (Trust Zone, Autonomy & Guards)

| Property | Type / Values | Default | Purpose |
| :--- | :--- | :--- | :--- |
| `trust_zone` | `string` | `"zone0"` | Logical isolation zone metadata |
| `autonomy_level` | `"L0"` \| `"L1"` \| `"L2"` \| `"L3"` (or `0..3`) | `"L1"` | Max privilege tier; tools requiring higher `min_autonomy` are filtered out of LLM context and blocked |
| `policy_file` | `string` | `""` | Path to companion YAML policy rules |
| `require_signed_policy` | `bool` | `false` | Require verified `.sig.json` HMAC-SHA256 policy signature before running |
| `approval_mode` | `"none"` \| `"hmac_nonce"` \| `"deny"` | `"hmac_nonce"` | Controls how `requires_approval: true` tools are authorized |
| `gateway_channel` | `string` | `"agent_gwd"` | QNX IPC / host channel for `ToolBroker` policy mediation |
| `actuard_channel` | `string` | `"actuard"` | QNX IPC channel for physical actuation range & rate-of-change guard |
| `decision_endpoint` | `string` | `""` | Optional `http://.../v1/systemone` fail-closed decision service (`qnx-decision-inference`) |
| `drop_privs` | `bool` | `false` | Drop OS privileges after initialization on target |

### `budgets:` Block (Bounded Time, Steps & Context)

| Property | Type / Constraint | Default | Purpose |
| :--- | :--- | :--- | :--- |
| `max_steps` | `int` (`1..64`) | `6` | Max ReAct turns (`std::max(1, val)`); overridden to `min(max_steps, 2)` for `tool_calling` |
| `deadline_ms` | `uint64` (`>= 0`) | `0` *(no cap)* | Wall-clock run deadline in ms; returns `DEADLINE_EXCEEDED` when elapsed |
| `context_bytes` | `int` (clamped `256..4096`) | `4096` | Strict byte ceiling enforced by `ContextBuilder` before sending system context |

### `tools:` Array Items & `sub_agents:` Array Items

Each object under **`tools:`** registers a `ToolSpec` (`agentd/tool_spec.h`):

| Property | Type / Default | Purpose |
| :--- | :--- | :--- |
| `name` | `string` *(required)* | Tool identifier exposed to the LLM and matched against `policy.yaml` |
| `domain` | `string` (`"general"`) | Context grouping tag (`"telemetry"`, `"diagnostics"`, `"actuation"`) |
| `summary` | `string` | Concise context hint used by `ContextBuilder` |
| `priority` | `int` (`0..100`, default `50`) | **Eviction priority:** higher priority tools stay in the prompt when `context_bytes` (`4096`) fills up |
| `read_only` | `bool` (`true`) | Taint/provenance hint separating observers from state-mutating tools |
| `min_autonomy` | `"L0".."L3"` (`"L0"`) | Minimum autonomy level needed to see or call the tool |
| `requires_approval` | `bool` (`false`) | Requires single-use HMAC approval token at execution time |
| `actuard_guarded` | `bool` (`false`) | Sends extracted numeric setpoint to `actuard` before completion |
| `min_val` / `max_val` | `double` (`-10.0` / `10.0`) | Physical lower/upper safety envelope |
| `max_rate_per_sec` | `double` (`50.0`) | Physical slew-rate limit per second |
| `description` | `string` | Natural-language tool docstring passed to the LLM |
| `parameters_schema` | JSON string | JSON Schema string defining tool arguments |

Each object under **`sub_agents:`** (used when `pattern: "supervisor"`) declares:
- `id`: Child slug — automatically becomes `delegate_<id>`.
- `config`: Relative or absolute YAML path (resolved relative to parent YAML; circular references fail closed via `visiting`).
- `description`: Instruction telling the supervisor LLM *when* to invoke `delegate_<id>`.

> aside negative
> **Automatic Privilege & Budget Attenuation (`agentd/agent_config.cpp`):** When loading `sub_agents`, the runtime automatically clamps every child config so a sub-agent can **never** escalate above its parent:
> - `child.security.autonomy_level = min(parent, child)`
> - `child.budgets.max_steps = min(parent, child)`
> - `child.budgets.deadline_ms <= parent.budgets.deadline_ms` (when parent sets `deadline_ms > 0`)

---

## 4. Build, Test, and Install the C++17 SDK
Duration: 05:00

Clone the repository on Ubuntu / WSL2, build and test the host SDK, and install the CMake package into `/tmp/qnx_sdk_install`:

```bash
git clone https://github.com/KhyatiNinad/qnx-agent-runtime.git
cd qnx-agent-runtime
cmake --preset host-release
cmake --build build/host-release -j
ctest --test-dir build/host-release --output-on-failure
cmake --install build/host-release --prefix /tmp/qnx_sdk_install
```

Verify that `/tmp/qnx_sdk_install/lib/cmake/qnx_agent_runtime/qnx_agent_runtimeConfig.cmake` and `/tmp/qnx_sdk_install/include/qnx_agent_runtime/` exist.

---

## 5. Create Custom Agents: Author YAML + Custom C++17 Tools
Duration: 08:00

![YAML and C++17 SDK Composition](img/yaml-sdk-composition.svg)

### Part A — Create a New YAML Agent from Scratch (No C++ Needed)

To create a new `L1` multi-step diagnostic agent that stays strictly bounded within `2048` context bytes and a `30s` deadline, save `my_thermal_agent.yaml`:

```yaml
version: "1.0"
agent_id: "thermal-watch"
pattern: "react"

llm:
  server_url: "http://127.0.0.1:8080"
  model: "Qwen3.5-2B-UD-Q4_K_XL.gguf"
  max_tokens: 192
  temperature: 0.0

security:
  trust_zone: "zone0"
  autonomy_level: "L1"
  approval_mode: "hmac_nonce"
  gateway_channel: "agent_gwd"

budgets:
  max_steps: 4
  deadline_ms: 30000
  context_bytes: 2048

system_prompt: "Inspect CPU and motor temperatures iteratively, then summarize risk concisely."

tools:
  - name: "telemetry_read"
    domain: "telemetry"
    priority: 95
    read_only: true
    min_autonomy: "L0"
    description: "Read QNX system telemetry channel"
    parameters_schema: '{"type":"object","properties":{"channel":{"type":"string"}},"required":["channel"]}'

  - name: "flag_anomaly"
    domain: "diagnostics"
    priority: 90
    read_only: false
    min_autonomy: "L1"
    description: "Raise an L1 anomaly alert"
    parameters_schema: '{"type":"object","properties":{"summary":{"type":"string"}},"required":["summary"]}'
```

Validate any agent YAML against `policy/schema/agent.schema.json` using Python (`jsonschema`) or run it directly with `agentd --config my_thermal_agent.yaml --prompt "Check motor_temp"` when `agent_gwd` and `llama-server` are running.

### Part B — Build an External C++17 App with Custom Tools & Sub-Agents

The standalone consumer project in `examples/external_sdk_app/` lives completely outside the SDK's build tree:
- `examples/external_sdk_app/CMakeLists.txt` calls `find_package(qnx_agent_runtime REQUIRED)` and links `qnx_agent_runtime::sdk`.
- `examples/external_sdk_app/main.cpp` loads separate-YAML configs (`agents/plant_supervisor.yaml` → `./sensor_diag.yaml`), attaches `PolicyEngine` + `AuditLogger` + `ToolBroker`, and registers custom C++ lambda handlers via `AgentRunner::register_tool(...)`:
  - `valve_sensor` (`domain: "telemetry"`, `priority: 95`, `read_only: true`, `min_autonomy: L0`)
  - `valve_actuate` (`domain: "actuation"`, `priority: 100`, `read_only: false`, `min_autonomy: L2`, `requires_approval: true`, `actuard_guarded: true`)

Compile the standalone consumer app against your installed SDK:

```bash
cmake -S examples/external_sdk_app -B /tmp/ext_sdk_build \
  -DCMAKE_PREFIX_PATH=/tmp/qnx_sdk_install
cmake --build /tmp/ext_sdk_build -j
```

Also inspect the ready-made multi-agent tree under `examples/agents/complex_plant_supervisor/`:
1. **Child L0 (`tool_calling`)** — `sensor_diagnostics.yaml` (`max_steps: 2`, read-only sensors)
2. **Child L1 (`react`)** — `anomaly_triage.yaml` (`max_steps: 4`, anomaly flagging)
3. **Parent L2 (`supervisor`)** — `plant_supervisor.yaml` (`sub_agents:` delegates to both children + owns guarded `actuator_cmd`)

---

## 6. Author & Sign Policy Rules + Run Sanitizer Suites
Duration: 05:00

Each tool used by an agent must be explicitly authorized in your policy YAML (default-deny when absent). Rules in `examples/agents/complex_plant_supervisor/plant_policy.yaml` follow:

```yaml
version: "1.0"
policy_id: "complex-plant-supervisor-policy-v1"

rules:
  - tool: "telemetry_read"
    min_level: "L0"
    decision: "ALLOW"
    reason: "Read-only system telemetry permitted at L0+."

  - tool: "actuator_cmd"
    min_level: "L2"
    decision: "REQUIRE_APPROVAL"
    reason: "Actuator commands require single-use HMAC approval token at L2+."
```

Key policy fields (`policy/schema/policy.schema.json` & runtime rule parser):
- `tool`: Exact tool name (or `delegate_<id>` if delegating under strict gateway policies).
- `min_level` / `min_autonomy`: Required `L0..L3` tier before execution is permitted.
- `decision` / `action`: `ALLOW`, `DENY`, or `REQUIRE_APPROVAL` (requires single-use HMAC-SHA256 token).
- Optional SLA metadata: `tier` (`L0_READ`..`L3_TARGET_ACTUATE`), `max_deadline_us`, `fallback_verdict` (`ALLOW` | `FALLBACK` | `DENY`).

Validate and sign your policy bundle with HMAC-SHA256, and mint a single-use `L2`/`L3` actuation approval token (`$TOK`):

```bash
export QNX_POLICY_HMAC_KEY="qnx-demo-policy-key-32bytes12345"
export QNX_APPROVAL_HMAC_KEY="qnx-demo-approval-key-32bytes12"

python3 policy/policy_signer.py validate examples/external_sdk_app/policy/plant_policy.yaml
python3 policy/policy_signer.py sign examples/external_sdk_app/policy/plant_policy.yaml

# Mint a single-use HMAC-SHA256 token for actuator_cmd:
TOK=$(python3 -c 'import os,time,hmac,hashlib; k=os.environ["QNX_APPROVAL_HMAC_KEY"].encode(); b=f"v1|actuator_cmd|n1|{int(time.time())+300}"; print(b+"|"+hmac.new(k,b.encode(),hashlib.sha256).hexdigest())')
echo "$TOK"
```

Run the host ASan/UBSan suite (including `sdk_yaml_agent_tests`, `adversarial_tests`, `fault_injection_tests`, and `fuzz_and_faults_tests`):

```bash
cmake --preset host-asan-ubsan
cmake --build build/host-asan -j
ctest --test-dir build/host-asan --output-on-failure
```

---

## 7. Cross-Compile & Deploy to QNX OS 8.0 QEMU
Duration: 07:00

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
3. **Stage GGUF model & start `llama-server --jinja` on QNX `:8080`** (see our interactive **[QNX 8.0 Environment Setup Guide](qnx-environment-setup/index.html#0)** for `apk add llama.cpp` + model download):
   ```sh
   # On QNX VM (using /data/home/qnxuser/models/ for Qwen2.5-1.5B or Qwen3.5-2B):
   export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=4 OMP_STACKSIZE=512K
   slay -f llama-server 2>/dev/null || true
   nohup llama-server -m /data/home/qnxuser/models/Qwen2.5-1.5B-Instruct-Q4_K_M.gguf \
     -c 4096 --port 8080 --host 127.0.0.1 --jinja -ngl 0 --no-mmap --cache-ram 0 -t 4 \
     >/tmp/llama.log 2>&1 </dev/null &
   sleep 8 && curl -sS http://127.0.0.1:8080/health
   # Expected: {"status":"ok"}
   ```
   *(If using `Qwen3.5-2B-UD-Q4_K_XL.gguf`, also pass `--chat-template-kwargs '{"enable_thinking":false}'`.)*

4. **Launch Zone 2 (`actuard`) & Zone 1 (`agent-gwd`), then test YAML agents + `external_sdk_app` on QNX `/tmp/`:**
   ```sh
   # On WSL2 host — stage binaries, signed policy & agent YAMLs:
   scp -i ~/.ssh/qnx-target -P 2222 \
     build-qnx/actuard/actuard build-qnx/agent-gwd/agent-gwd build-qnx/agentd/agentd build-qnx/operator/agentctl \
     /tmp/ext_sdk_qnx/external_sdk_app \
     policy/sample_policy.yaml policy/sample_policy.yaml.sig.json \
     examples/agents/simple_telemetry_agent.yaml examples/agents/complex_plant_supervisor/*.yaml \
     examples/external_sdk_app/agents/*.yaml examples/external_sdk_app/policy/plant_policy.yaml \
     qnxuser@127.0.0.1:/tmp/
   ```
   ```sh
   # On QNX VM:
   export QNX_POLICY_HMAC_KEY="qnx-demo-policy-key-32bytes12345"
   export QNX_APPROVAL_HMAC_KEY="qnx-demo-approval-key-32bytes12"
   rm -f /tmp/agent_audit.jsonl

   /tmp/actuard --channel actuard --watchdog-ms 5000 &
   /tmp/agent-gwd --policy /tmp/sample_policy.yaml --audit /tmp/agent_audit.jsonl --actuard actuard --heartbeat-ms 1000 --channel agent_gwd &
   /tmp/agentctl status --channel agent_gwd --actuard actuard

   # Loop 1 — Simple L0 tool_calling YAML agent (ALLOW):
   /tmp/agentd --config /tmp/simple_telemetry_agent.yaml --prompt "Read telemetry from imu0."

   # Loop 2 — Supervisor L2 YAML agent without token (L0/L1 sub-agents pass, L2 fails closed):
   /tmp/agentd --config /tmp/plant_supervisor.yaml \
     --prompt "Inspect imu0 via sensor-diagnostics, flag any anomaly via anomaly-triage, and command actuator_cmd with torque 2.0."

   # Loop 3 — External C++17 SDK app & signed OOB bounds check:
   /tmp/external_sdk_app /tmp/plant_supervisor.yaml /tmp/plant_policy.yaml \
     "Inspect valve ch0 and set valve_actuate to 25%"
   ```
   - `sensor-diagnostics` (`L0` sub-agent) reads telemetry cleanly while `agent-gwd`'s 1 s background heartbeat keeps `actuard` nominal.
   - Without a single-use HMAC token, `L2` actuation fails closed with `APPROVAL_REJECTED`.
   - With a valid `$TOK` and an out-of-bounds setpoint (outside `[-5, 5]`), Zone 2 `actuard` triggers `BLOCKED_BY_ACTUARD` and latches `SAFE_STOP`.
   - Every decision and argument hash is appended to `/tmp/agent_audit.jsonl` (or `/tmp/external_sdk_audit.jsonl`) with a SHA-256 hash chain.

> aside negative
> **ABI & Safety Isolation:** Never link QNX's Clang-21 `libllama.so` directly into `q++` binaries. Keep LLM reasoning in `llama-server` over localhost HTTP while `agent-gwd` and `actuard` enforce policy and physical bounds across QNX IPC (`name_attach` / `MsgSend`).

---

## 8. Inspect Audit Logs, Telemetry & Next Steps
Duration: 03:00

Verify the SHA-256 audit log chain, test the operator kill-switch, and clean up daemons and temporary build staging directories:

```sh
# On QNX VM:
/tmp/agentctl kill-switch --reason "demo_stop" --channel agent_gwd --actuard actuard
tail -n 5 /tmp/agent_audit.jsonl
slay -f agent-gwd actuard llama-server
```

```bash
# On WSL2 host:
rm -rf /tmp/qnx_sdk_install /tmp/ext_sdk_build /tmp/qnx_sdk_qnx800 /tmp/ext_sdk_qnx
```

**Continue Exploring:**
- [QNX 8.0 Environment Setup Guide](qnx-environment-setup/index.html#0) — Interactive setup walkthrough (WSL2 + nested KVM + QEMU + `llama-server --jinja`)
- [ARCHITECTURE.md](https://github.com/KhyatiNinad/qnx-agent-runtime/blob/main/docs/ARCHITECTURE.md) — Deep dive into Trust Zones 0/1/2, `secpol_runtime.secpol`, and QNX `/proc` telemetry sampling
- [DEVELOPER_GUIDE.md](https://github.com/KhyatiNinad/qnx-agent-runtime/blob/main/docs/DEVELOPER_GUIDE.md) — Adding custom C++17 tools, `ToolSpec` priority tuning, and gateway integration
- [policy/schema/agent.schema.json](https://github.com/KhyatiNinad/qnx-agent-runtime/blob/main/policy/schema/agent.schema.json) — Machine-readable JSON Schema for agent YAMLs
- [examples/agents/](https://github.com/KhyatiNinad/qnx-agent-runtime/tree/main/examples/agents) — Reference `tool_calling`, `react`, and `supervisor` configs
