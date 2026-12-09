// tool_registry.cpp — ToolRegistry implementation
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "tool_registry.h"

#include <algorithm>
#include <sstream>
#include <unordered_set>

namespace agentd {

namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string format_context_line(const ToolSpec& spec) {
    const std::string& summary = spec.context.summary.empty() ? spec.description : spec.context.summary;
    if (spec.context.domain.empty() || spec.context.domain == "general") {
        return spec.name + ": " + summary;
    }
    return "[" + spec.context.domain + "] " + spec.name + ": " + summary;
}

} // namespace

void ToolRegistry::register_tool(ToolSpec spec) {
    const std::string key = spec.name;
    if (!key.empty()) {
        tools_[key] = std::move(spec);
    }
}

void ToolRegistry::register_tool(const std::string& name,
                                 const std::string& description) {
    ToolSpec spec;
    spec.name = name;
    spec.description = description;
    spec.context.summary = description;
    register_tool(std::move(spec));
}

std::optional<ToolSpec> ToolRegistry::find(const std::string& name) const {
    auto it = tools_.find(name);
    if (it == tools_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::vector<std::string> ToolRegistry::get_allowed_tools(
    const std::vector<std::string>& policy_names) const
{
    std::vector<ToolSpec> matched;
    matched.reserve(policy_names.size());
    for (const auto& name : policy_names) {
        auto it = tools_.find(name);
        if (it != tools_.end()) {
            matched.push_back(it->second);
        }
    }
    std::stable_sort(matched.begin(), matched.end(), [](const ToolSpec& a, const ToolSpec& b) {
        return a.context.priority > b.context.priority;
    });
    std::vector<std::string> result;
    result.reserve(matched.size());
    for (const auto& spec : matched) {
        result.push_back(format_context_line(spec));
    }
    return result;
}

std::vector<std::string> ToolRegistry::get_context_lines(int max_autonomy) const {
    std::vector<ToolSpec> matched;
    for (const auto& kv : tools_) {
        if (kv.second.security.min_autonomy <= max_autonomy) {
            matched.push_back(kv.second);
        }
    }
    std::stable_sort(matched.begin(), matched.end(), [](const ToolSpec& a, const ToolSpec& b) {
        return a.context.priority > b.context.priority;
    });
    std::vector<std::string> result;
    result.reserve(matched.size());
    for (const auto& spec : matched) {
        result.push_back(format_context_line(spec));
    }
    return result;
}

std::string ToolRegistry::build_tools_json(int max_autonomy,
                                           const std::vector<std::string>& allowed_names) const {
    std::unordered_set<std::string> filter(allowed_names.begin(), allowed_names.end());
    const bool use_filter = !filter.empty();

    std::vector<ToolSpec> selected;
    for (const auto& kv : tools_) {
        if (kv.second.security.min_autonomy > max_autonomy) {
            continue;
        }
        if (use_filter && filter.find(kv.first) == filter.end()) {
            continue;
        }
        selected.push_back(kv.second);
    }
    std::stable_sort(selected.begin(), selected.end(), [](const ToolSpec& a, const ToolSpec& b) {
        return a.context.priority > b.context.priority;
    });

    std::ostringstream oss;
    oss << "[";
    for (std::size_t i = 0; i < selected.size(); ++i) {
        if (i > 0) oss << ",";
        const auto& t = selected[i];
        const std::string& params = t.parameters_json_schema.empty()
            ? R"({"type":"object","properties":{}})"
            : t.parameters_json_schema;
        oss << R"({"type":"function","function":{"name":")" << json_escape(t.name)
            << R"(","description":")" << json_escape(t.description)
            << R"(","parameters":)" << params << "}}";
    }
    oss << "]";
    return oss.str();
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
