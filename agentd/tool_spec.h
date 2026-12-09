// tool_spec.h — ToolSpec: schema, context tags, and security metadata for SDK tools
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>

namespace agentd {

struct ToolContextTag {
    std::string domain{"general"};  // e.g. "telemetry", "diagnostics", "actuation"
    std::string summary;            // concise hint injected into ContextBuilder
    int         priority{50};       // 0..100: higher priority survives 4096-byte budget first
    bool        read_only{true};    // provenance/taint hint
};

struct ToolSecurityMeta {
    int    min_autonomy{0};         // L0..L3
    bool   requires_approval{false};
    bool   actuard_guarded{false};  // forward numeric arg to actuard bounds check
    double min_val{-10.0};
    double max_val{10.0};
    double max_rate_per_sec{50.0};
};

struct ToolSpec {
    std::string      name;
    std::string      description;
    std::string      parameters_json_schema{R"({"type":"object","properties":{}})"};
    ToolContextTag   context{};
    ToolSecurityMeta security{};
};

} // namespace agentd
