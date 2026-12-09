// tool_registry.h — ToolRegistry: stores ToolSpec metadata, context tags, and OpenAI schema builder
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "tool_spec.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace agentd {

/// Registry of ToolSpecs (schema, context tags, security metadata).
class ToolRegistry {
public:
    /// Register a full ToolSpec. Overwrites if name already exists.
    void register_tool(ToolSpec spec);

    /// Convenience overload: register a simple name -> description tool.
    void register_tool(const std::string& name, const std::string& description);

    /// Lookup a ToolSpec by name.
    std::optional<ToolSpec> find(const std::string& name) const;

    /// Return priority-sorted context lines ("[domain] name: summary") for tools in policy_names.
    /// Tools not found in the registry are silently skipped.
    std::vector<std::string> get_allowed_tools(
        const std::vector<std::string>& policy_names) const;

    /// Return priority-sorted context lines for all tools permitted at <= max_autonomy.
    std::vector<std::string> get_context_lines(int max_autonomy) const;

    /// Build OpenAI-compatible JSON tools array for tools permitted at <= max_autonomy
    /// (and optionally restricted to allowed_names when non-empty).
    std::string build_tools_json(int max_autonomy,
                                 const std::vector<std::string>& allowed_names = {}) const;

    /// Return all registered tool names.
    std::vector<std::string> all_names() const;

    std::size_t size() const noexcept { return tools_.size(); }

private:
    std::map<std::string, ToolSpec> tools_;
};

} // namespace agentd
