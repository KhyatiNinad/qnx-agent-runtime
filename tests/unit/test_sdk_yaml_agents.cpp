// test_sdk_yaml_agents.cpp — Unit & integration tests for ToolSpec, AgentConfig (separate-YAML sub-agents), and AgentRunner
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "agent_config.h"
#include "agent_runner.h"
#include "approval_token.h"
#include "audit_logger.h"
#include "context.h"
#include "policy_engine.h"
#include "tool_broker.h"
#include "tool_registry.h"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#ifdef _WIN32
#include <stdlib.h>
static void set_env(const char* k, const char* v) { _putenv_s(k, v); }
#else
static void set_env(const char* k, const char* v) { ::setenv(k, v, 1); }
#endif

namespace {

void write_text(const std::filesystem::path& p, const std::string& body) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream ofs(p);
    assert(ofs.is_open());
    ofs << body;
}

void test_tool_spec_and_context_priority() {
    agentd::ToolRegistry reg;

    agentd::ToolSpec low_pri;
    low_pri.name = "low_diag";
    low_pri.description = "Low priority diagnostic";
    low_pri.context = {"diagnostics", "low summary", 10, true};
    low_pri.security.min_autonomy = 0;

    agentd::ToolSpec high_pri;
    high_pri.name = "high_sensor";
    high_pri.description = "High priority sensor";
    high_pri.context = {"telemetry", "critical sensor", 95, true};
    high_pri.security.min_autonomy = 0;

    agentd::ToolSpec l2_act;
    l2_act.name = "l2_valve";
    l2_act.description = "L2 valve actuation";
    l2_act.context = {"actuation", "valve control", 100, false};
    l2_act.security.min_autonomy = 2;

    reg.register_tool(low_pri);
    reg.register_tool(high_pri);
    reg.register_tool(l2_act);

    // At L0, l2_valve must be excluded
    const auto l0_ctx = reg.get_context_lines(0);
    assert(l0_ctx.size() == 2);
    assert(l0_ctx[0].find("[telemetry] high_sensor") != std::string::npos);
    assert(l0_ctx[1].find("[diagnostics] low_diag") != std::string::npos);

    const std::string l0_json = reg.build_tools_json(0);
    assert(l0_json.find("high_sensor") != std::string::npos);
    assert(l0_json.find("l2_valve") == std::string::npos);

    const std::string l2_json = reg.build_tools_json(2);
    assert(l2_json.find("l2_valve") != std::string::npos);
    std::cout << "[PASS] test_tool_spec_and_context_priority\n";
}

void test_separate_yaml_sub_agents_and_cycle_detection() {
    const auto tmp = std::filesystem::temp_directory_path() / "qnx_sdk_yaml_test";
    std::filesystem::remove_all(tmp);

    write_text(tmp / "child_diag.yaml", R"(
version: "1.0"
agent_id: "child-diag"
pattern: "tool_calling"
security:
  autonomy_level: "L3"
budgets:
  max_steps: 10
  deadline_ms: 20000
tools:
  - name: "sensor_read"
    domain: "telemetry"
    priority: 90
    description: "Read sensor"
)");

    write_text(tmp / "supervisor.yaml", R"(
version: "1.0"
agent_id: "parent-sup"
pattern: "supervisor"
security:
  autonomy_level: "L1"
budgets:
  max_steps: 4
  deadline_ms: 5000
sub_agents:
  - id: "diag"
    config: "./child_diag.yaml"
    description: "Run sensor diagnostics"
)");

    agentd::AgentConfig cfg;
    std::string err;
    const bool ok = agentd::AgentConfig::load_from_file((tmp / "supervisor.yaml").string(), cfg, err);
    assert(ok && err.empty());
    assert(cfg.pattern == agentd::AgentPattern::SUPERVISOR);
    assert(cfg.sub_agents.size() == 1);
    assert(cfg.sub_agents[0].loaded != nullptr);
    // Privilege & budget attenuation: child declared L3/10 steps/20000ms, clamped to L1/4 steps/5000ms
    assert(cfg.sub_agents[0].loaded->security.autonomy_level == 1);
    assert(cfg.sub_agents[0].loaded->budgets.max_steps == 4);
    assert(cfg.sub_agents[0].loaded->budgets.deadline_ms == 5000);

    // Cycle detection test: a.yaml -> b.yaml -> a.yaml
    write_text(tmp / "a.yaml", R"(
version: "1.0"
agent_id: "a"
pattern: "supervisor"
sub_agents:
  - id: "b"
    config: "./b.yaml"
)");
    write_text(tmp / "b.yaml", R"(
version: "1.0"
agent_id: "b"
pattern: "supervisor"
sub_agents:
  - id: "a"
    config: "./a.yaml"
)");
    agentd::AgentConfig cyc;
    const bool cyc_ok = agentd::AgentConfig::load_from_file((tmp / "a.yaml").string(), cyc, err);
    assert(!cyc_ok);
    assert(err.find("Circular") != std::string::npos);

    std::filesystem::remove_all(tmp);
    std::cout << "[PASS] test_separate_yaml_sub_agents_and_cycle_detection\n";
}

void test_supervisor_runner_and_security_gates() {
    const auto tmp = std::filesystem::temp_directory_path() / "qnx_sdk_runner_test";
    std::filesystem::remove_all(tmp);
    set_env("QNX_POLICY_HMAC_KEY", "unit-test-hmac-key-32bytes-minimum");

    write_text(tmp / "diag.yaml", R"(
version: "1.0"
agent_id: "diag-sub"
pattern: "tool_calling"
security:
  autonomy_level: "L0"
budgets:
  max_steps: 2
tools:
  - name: "sensor_read"
    domain: "telemetry"
    priority: 90
    description: "Read sensor"
)");

    write_text(tmp / "sup.yaml", R"(
version: "1.0"
agent_id: "plant-sup"
pattern: "supervisor"
security:
  autonomy_level: "L2"
budgets:
  max_steps: 6
tools:
  - name: "valve_cmd"
    domain: "actuation"
    priority: 100
    actuard_guarded: true
    description: "Set valve"
sub_agents:
  - id: "diag"
    config: "./diag.yaml"
    description: "Read-only sensor diagnostics"
)");

    agentd::AgentConfig cfg;
    std::string err;
    assert(agentd::AgentConfig::load_from_file((tmp / "sup.yaml").string(), cfg, err));

    agent_gwd::PolicyEngine policy;
    policy.add_rule({"sensor_read", agent_gwd::DecisionKind::ALLOW, 0, "L0 read ok"});
    policy.add_rule({"valve_cmd", agent_gwd::DecisionKind::REQUIRE_APPROVAL, 2, "L2 needs HMAC"});

    agent_gwd::AuditLogger audit((tmp / "audit.jsonl").string());
    agent_gwd::ToolBroker broker(policy, audit);

    agentd::AgentRunner runner(cfg);
    runner.attach_in_process_broker(&broker);

    agentd::ToolSpec sensor_spec;
    sensor_spec.name = "sensor_read";
    sensor_spec.description = "Read sensor";
    runner.register_tool(sensor_spec, [](const std::string& args) {
        return "temp=42.0C [" + args + "]";
    });

    agentd::ToolSpec valve_spec;
    valve_spec.name = "valve_cmd";
    valve_spec.description = "Set valve";
    valve_spec.security.min_autonomy = 2;
    valve_spec.security.requires_approval = true;
    runner.register_tool(valve_spec, [](const std::string& args) {
        return "valve_set_ok [" + args + "]";
    });

    // Mock LLM:
    // 1) Parent calls delegate_diag
    // 2) Child calls sensor_read
    // 3) Child returns final summary
    // 4) Parent calls valve_cmd
    // 5) Parent returns final response
    int turn = 0;
    runner.set_llm_handler([&](const std::vector<agentd::ChatMessage>& history,
                               const std::string& tools_json,
                               int,
                               const std::string&) -> agentd::LlmTurnResult {
        ++turn;
        agentd::LlmTurnResult r;
        r.ok = true;
        if (turn == 1) {
            assert(tools_json.find("delegate_diag") != std::string::npos);
            r.tool_calls.push_back({"c1", "delegate_diag", R"({"task":"check pump"})"});
        } else if (turn == 2) {
            // Inside L0 child: valve_cmd must NOT be exposed in tools_json
            assert(tools_json.find("sensor_read") != std::string::npos);
            assert(tools_json.find("valve_cmd") == std::string::npos);
            r.tool_calls.push_back({"c2", "sensor_read", R"({"channel":"pump0"})"});
        } else if (turn == 3) {
            assert(history.back().content.find("temp=42.0C") != std::string::npos);
            r.content = "Sensor nominal at 42.0C";
        } else if (turn == 4) {
            assert(history.back().content.find("SUB_AGENT_RESULT[diag]") != std::string::npos);
            r.tool_calls.push_back({"c3", "valve_cmd", R"({"flow":1.5})"});
        } else {
            r.content = "Done: " + history.back().content;
        }
        return r;
    });

    // Run 1: Without approval token -> valve_cmd must be APPROVAL_REJECTED
    const auto res_no_tok = runner.run("Check pump and set valve to 1.5");
    assert(res_no_tok.ok);
    assert(res_no_tok.final_response.find("APPROVAL_REJECTED") != std::string::npos);

    // Run 2: With valid HMAC approval token -> valve_cmd executes
    turn = 0;
    const std::string tok = agent_gwd::ApprovalVerifier::mint_compact_token(
        "unit-test-hmac-key-32bytes-minimum", "valve_cmd", "n-sdk-01", 60);
    const auto res_with_tok = runner.run("Check pump and set valve to 1.5", tok);
    assert(res_with_tok.ok);
    assert(res_with_tok.final_response.find("valve_set_ok") != std::string::npos);

    std::filesystem::remove_all(tmp);
    std::cout << "[PASS] test_supervisor_runner_and_security_gates\n";
}

} // namespace

int main() {
    test_tool_spec_and_context_priority();
    test_separate_yaml_sub_agents_and_cycle_detection();
    test_supervisor_runner_and_security_gates();
    std::cout << "ALL SDK YAML AGENT TESTS PASSED\n";
    return 0;
}
