// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include "approval_token.h"
#include "audit_logger.h"
#include "policy_engine.h"

#include <functional>
#include <string>
#include <unordered_map>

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

    ToolBroker(PolicyEngine& policy, AuditLogger& audit);

    void register_tool(const std::string& name, ToolHandler handler);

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

} // namespace agent_gwd
