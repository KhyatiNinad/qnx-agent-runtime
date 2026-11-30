// context.h — ContextBuilder: bounded runtime context assembly
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <vector>

namespace agentd {

/// Builds the per-turn context string injected into the model prompt.
/// Enforces a hard 4096-character ceiling; excess is replaced with
/// "[...truncated]" so the context always fits within the gateway's
/// configured max_context limit (AR-6).
class ContextBuilder {
public:
    static constexpr std::size_t kMaxContextBytes = 4096;

    ContextBuilder& set_policy_summary(std::string summary);
    ContextBuilder& set_allowed_tools(std::vector<std::string> tools);
    ContextBuilder& set_memory(std::string memory);

    /// Assemble and return the bounded context string.
    std::string build() const;

private:
    std::string              policy_summary_;
    std::vector<std::string> allowed_tools_;
    std::string              memory_;
};

} // namespace agentd
