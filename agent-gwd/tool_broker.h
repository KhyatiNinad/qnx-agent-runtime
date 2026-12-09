// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include "approval_token.h"
#include "audit_logger.h"
#include "policy_engine.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace agent_gwd {

struct ToolResult {
    bool executed{false};
    Decision decision;
    std::string output;
    AuditEntry audit;
};

class ToolBroker {
public:
    using ToolHandler = std::function<std::string(const std::string& args_summary)>;

    /// Clean SDK constructor: starts with zero registered tools (fail-closed).
    ToolBroker(PolicyEngine& policy, AuditLogger& audit);

    void register_tool(const std::string& name, ToolHandler handler);
    bool has_tool(const std::string& name) const;
    std::vector<std::string> registered_tools() const;

    ToolResult execute(const std::string& tool_name,
                       const std::string& args_summary,
                       int autonomy_level,
                       const std::string& approval_token = "");

private:
    PolicyEngine& policy_;
    AuditLogger& audit_;
    ApprovalVerifier approval_verifier_;
    std::unordered_map<std::string, ToolHandler> handlers_;
};

/// Registers the 4 built-in plant demo tools (used by agent-gwd CLI daemon).
void register_demo_plant_tools(ToolBroker& broker);

} // namespace agent_gwd
