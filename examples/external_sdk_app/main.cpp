// External SDK consumer example: registers custom tools with context tags,
// loads separate-YAML supervisor + sub-agent configs, and runs with PolicyEngine + AuditLogger.
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include <agentd/agent_config.h>
#include <agentd/agent_runner.h>
#include <agent-gwd/approval_token.h>
#include <agent-gwd/audit_logger.h>
#include <agent-gwd/policy_engine.h>
#include <agent-gwd/tool_broker.h>

#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    if (argc < 4) {
        std::cerr << "Usage: " << argv[0] << " <supervisor.yaml> <policy.yaml> <prompt> [approval_token]\n";
        return 2;
    }
    const std::string agent_yaml = argv[1];
    const std::string policy_yaml = argv[2];
    const std::string prompt = argv[3];
    const std::string token = (argc >= 5) ? argv[4] : "";

    agentd::AgentConfig cfg;
    std::string err;
    if (!agentd::AgentConfig::load_from_file(agent_yaml, cfg, err)) {
        std::cerr << "[external_sdk_app] Config error: " << err << "\n";
        return 1;
    }

    agent_gwd::PolicyEngine policy;
    if (!policy.load_from_file(policy_yaml)) {
        std::cerr << "[external_sdk_app] Policy load failed: " << policy_yaml << "\n";
        return 1;
    }

    agent_gwd::AuditLogger audit("/tmp/external_sdk_audit.jsonl");
    agent_gwd::ToolBroker broker(policy, audit);

    agentd::AgentRunner runner(cfg);
    runner.attach_in_process_broker(&broker);

    // Register external C++ tools with context tags and security metadata
    agentd::ToolSpec sensor_spec;
    sensor_spec.name = "valve_sensor";
    sensor_spec.description = "Read external hydraulic valve pressure and temperature";
    sensor_spec.parameters_json_schema = R"({"type":"object","properties":{"channel":{"type":"string"}},"required":["channel"]})";
    sensor_spec.context = {"telemetry", "Read valve pressure (bar) & temp (C)", 95, true};
    sensor_spec.security.min_autonomy = 0;
    runner.register_tool(sensor_spec, [](const std::string& args) {
        return "valve_sensor[" + args + "]: pressure=3.4bar, temp=44.1C";
    });

    agentd::ToolSpec actuate_spec;
    actuate_spec.name = "valve_actuate";
    actuate_spec.description = "Command hydraulic valve opening [0..100%]";
    actuate_spec.parameters_json_schema = R"({"type":"object","properties":{"percent":{"type":"number"}},"required":["percent"]})";
    actuate_spec.context = {"actuation", "Set valve opening (HMAC + bounds gated)", 100, false};
    actuate_spec.security.min_autonomy = 2;
    actuate_spec.security.requires_approval = true;
    actuate_spec.security.actuard_guarded = true;
    runner.register_tool(actuate_spec, [](const std::string& args) {
        return "valve_actuate_ok[" + args + "]";
    });

    const auto res = runner.run(prompt, token);
    for (const auto& step : res.tool_trace) {
        std::cout << "[trace] " << step << "\n";
    }
    if (!res.ok) {
        std::cerr << "[external_sdk_app] Error: " << res.error << "\n";
        return 1;
    }
    std::cout << "[final] " << res.final_response << "\n";
    return 0;
}
