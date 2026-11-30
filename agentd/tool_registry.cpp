// tool_registry.cpp — ToolRegistry implementation
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "tool_registry.h"

namespace agentd {

void ToolRegistry::register_tool(const std::string& name,
                                 const std::string& description) {
    tools_[name] = description;
}

std::vector<std::string> ToolRegistry::get_allowed_tools(
    const std::vector<std::string>& policy_names) const
{
    std::vector<std::string> result;
    result.reserve(policy_names.size());
    for (const auto& name : policy_names) {
        auto it = tools_.find(name);
        if (it != tools_.end()) {
            result.push_back(it->first + ": " + it->second);
        }
    }
    return result;
}

std::vector<std::string> ToolRegistry::all_names() const {
    std::vector<std::string> names;
    names.reserve(tools_.size());
    for (const auto& kv : tools_) {
        names.push_back(kv.first);
    }
    return names;
}

} // namespace agentd
