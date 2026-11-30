// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <string>
#include <vector>

namespace agentd {

struct ChatMessage {
    std::string role;
    std::string content;
    std::string tool_call_id;
    std::string tool_name;
    std::string tool_arguments_json;
};

struct ToolCall {
    std::string id;
    std::string name;
    std::string arguments_json;
};

struct LlmTurnResult {
    bool ok{false};
    long latency_ms{0};
    std::string content;
    std::vector<ToolCall> tool_calls;
    std::string error;
    std::string raw_response;
};

class LlmClient {
public:
    explicit LlmClient(std::string endpoint);

    bool is_valid() const noexcept { return valid_; }

    LlmTurnResult chat_with_tools(const std::vector<ChatMessage>& history,
                                  const std::string& tools_json_array,
                                  int max_tokens = 256,
                                  const std::string& gbnf_grammar = "") const;

private:
    std::string host_;
    std::string port_;
    std::string base_path_;
    bool valid_{false};
};

} // namespace agentd
