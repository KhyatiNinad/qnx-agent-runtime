// tool_registry.h — ToolRegistry: maps tool names to descriptions
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <map>
#include <string>
#include <vector>

namespace agentd {

/// Simple name→description registry (AR-4).
/// The gateway generates the definitive allowed-tool list from active policy;
/// this registry is the agentd-side view — it only sees tools the gateway has
/// already declared allowable for this session.
class ToolRegistry {
public:
    /// Register a tool. Overwrites if name already exists.
    void register_tool(const std::string& name, const std::string& description);

    /// Return descriptions for every tool whose name appears in policy_names.
    /// Tools not found in the registry are silently skipped.
    std::vector<std::string> get_allowed_tools(
        const std::vector<std::string>& policy_names) const;

    /// Return all registered tool names.
    std::vector<std::string> all_names() const;

    std::size_t size() const noexcept { return tools_.size(); }

private:
    std::map<std::string, std::string> tools_; // name → description
};

} // namespace agentd
