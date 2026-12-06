// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <string>

namespace agent_gwd {

struct DecisionBridgeResult {
    bool allow = false; // Fail-closed default
    std::string reason = "UNINITIALIZED";
};

// Queries an optional external /v1/decisions or /v1/systemone HTTP endpoint
// using zero-dependency POSIX sockets (-lsocket on QNX).
// Fails closed (allow=false) on CRLF/URL error, unreachable server, timeout,
// abstention, or unsafe ("noul": true) classification.
DecisionBridgeResult query_decision_endpoint(const std::string& endpoint_url,
                                             const std::string& tool_name,
                                             const std::string& args_summary,
                                             int timeout_ms = 2000);

} // namespace agent_gwd
