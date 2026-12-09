// agent_runner.h — SDK AgentRunner: executes react, tool_calling, and supervisor (sub-agent) loops
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "agent_config.h"
#include "llm_client.h"
#include "tool_broker.h"
#include "tool_registry.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace agentd {

struct AgentRunResult {
    bool        ok{false};
    int         steps_executed{0};
    std::string final_response;
    std::string error;
    std::vector<std::string> tool_trace;
};

class AgentRunner {
public:
    using LlmTurnFn = std::function<LlmTurnResult(
        const std::vector<ChatMessage>& history,
        const std::string& tools_json_array,
        int max_tokens,
        const std::string& gbnf_grammar)>;

    explicit AgentRunner(AgentConfig config);

    /// Register an external tool spec + in-process C++ handler (for embedded SDK usage).
    void register_tool(ToolSpec spec, agent_gwd::ToolBroker::ToolHandler handler);

    /// Attach an external in-process ToolBroker (when null, tool calls route over QNX/host IPC).
    void attach_in_process_broker(agent_gwd::ToolBroker* broker);

    /// Override the LLM backend (useful for custom inference or deterministic unit tests).
    void set_llm_handler(LlmTurnFn fn);

    /// Execute the configured agent (react, tool_calling, or supervisor with separate-YAML sub-agents).
    AgentRunResult run(const std::string& user_prompt,
                       const std::string& approval_token = "");

    const AgentConfig& config() const noexcept { return config_; }
    const ToolRegistry& registry() const noexcept { return registry_; }

private:
    AgentConfig config_;
    ToolRegistry registry_;
    agent_gwd::ToolBroker* in_process_broker_{nullptr};
    std::unordered_map<std::string, agent_gwd::ToolBroker::ToolHandler> local_handlers_;
    LlmTurnFn llm_fn_;

    std::string dispatch_tool(const ToolCall& tc,
                              int effective_autonomy,
                              const std::string& approval_token);
};

} // namespace agentd
