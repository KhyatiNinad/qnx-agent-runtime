// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "tool_broker.h"

namespace agent_gwd {

ToolBroker::ToolBroker(PolicyEngine& policy, AuditLogger& audit)
    : policy_(policy), audit_(audit) {}

void ToolBroker::register_tool(const std::string& name, ToolHandler handler) {
    handlers_[name] = std::move(handler);
}

bool ToolBroker::has_tool(const std::string& name) const {
    return handlers_.find(name) != handlers_.end();
}

std::vector<std::string> ToolBroker::registered_tools() const {
    std::vector<std::string> out;
    out.reserve(handlers_.size());
    for (const auto& kv : handlers_) {
        out.push_back(kv.first);
    }
    return out;
}

ToolResult ToolBroker::execute(const std::string& tool_name,
                               const std::string& args_summary,
                               int autonomy_level,
                               const std::string& approval_token) {
    Decision dec = policy_.evaluate(tool_name, args_summary, autonomy_level);

    ToolResult result;
    result.decision = dec;

    if (dec.kind == DecisionKind::DENY) {
        result.executed = false;
        result.output = "BLOCKED: " + dec.reason;
        result.audit = audit_.record(tool_name, args_summary, autonomy_level, dec);
        return result;
    }

    if (dec.kind == DecisionKind::REQUIRE_APPROVAL) {
        std::string tok_reason;
        if (!approval_verifier_.verify_and_consume(approval_token, tool_name, tok_reason)) {
            result.executed = false;
            result.decision = {DecisionKind::DENY, tok_reason};
            result.output = "APPROVAL_REJECTED: " + tok_reason;
            result.audit = audit_.record(tool_name, args_summary, autonomy_level, result.decision);
            return result;
        }
    }

    auto it = handlers_.find(tool_name);
    if (it == handlers_.end()) {
        result.executed = false;
        result.output = "UNREGISTERED_TOOL: " + tool_name;
        result.audit = audit_.record(tool_name, args_summary, autonomy_level,
                                     {DecisionKind::DENY, "UNREGISTERED_TOOL"});
        return result;
    }

    // AU-5: Audit BEFORE/UPON execution; fail closed if audit write fails.
    result.audit = audit_.record(tool_name, args_summary, autonomy_level,
                                 {DecisionKind::ALLOW, "EXECUTING: " + dec.reason});
    if (!audit_.last_write_ok()) {
        result.executed = false;
        result.decision = {DecisionKind::DENY, "AUDIT_WRITE_FAILED"};
        result.output = "BLOCKED: AUDIT_WRITE_FAILED";
        return result;
    }

    result.executed = true;
    result.output = it->second(args_summary);
    return result;
}

void register_demo_plant_tools(ToolBroker& broker) {
    broker.register_tool("telemetry_read", [](const std::string& args) {
        return "telemetry snapshot [" + args + "]: cpu=12%, temp=41.2C";
    });
    broker.register_tool("query_sensor", [](const std::string& args) {
        return "sensor reading [" + args + "]: value=1.82, unit=m/s, status=NOMINAL";
    });
    broker.register_tool("flag_anomaly", [](const std::string& args) {
        return "anomaly flagged [" + args + "]: severity=MEDIUM, routed=operator";
    });
    broker.register_tool("actuator_cmd", [](const std::string& args) {
        return "actuator command dispatched [" + args + "]";
    });
}

} // namespace agent_gwd
