// agent_config.h — YAML-based AgentConfig & separate-YAML SubAgentRef loader
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "tool_spec.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace agentd {

enum class AgentPattern {
    REACT,
    TOOL_CALLING,
    SUPERVISOR
};

std::string to_string(AgentPattern p);

struct LlmConfig {
    std::string server_url{"http://127.0.0.1:8080"};
    std::string model{"Qwen3.5-2B-UD-Q4_K_XL.gguf"};
    int         max_tokens{256};
    double      temperature{0.0};
    std::string grammar_file;
};

struct SecurityConfig {
    std::string trust_zone{"zone0"};
    int         autonomy_level{1}; // 0=L0 .. 3=L3
    std::string policy_file;
    bool        require_signed_policy{false};
    std::string approval_mode{"hmac_nonce"}; // "none" | "hmac_nonce" | "deny"
    std::string gateway_channel{"agent_gwd"};
    std::string actuard_channel{"actuard"};
    std::string decision_endpoint;
    bool        drop_privs{false};
};

struct BudgetConfig {
    int           max_steps{6};
    std::uint64_t deadline_ms{0};
    std::size_t   context_bytes{4096};
};

struct AgentConfig;

struct SubAgentRef {
    std::string                  id;
    std::string                  config_path; // Path as declared in YAML (or resolved)
    std::string                  description;
    std::shared_ptr<AgentConfig> loaded;      // Loaded & privilege-attenuated child config
};

struct AgentConfig {
    std::string              version{"1.0"};
    std::string              agent_id{"default-agent"};
    AgentPattern             pattern{AgentPattern::REACT};
    std::string              system_prompt{"Always use provided tools when inspecting sensors or commanding hardware."};
    LlmConfig                llm{};
    SecurityConfig           security{};
    BudgetConfig             budgets{};
    std::vector<ToolSpec>    tools;
    std::vector<SubAgentRef> sub_agents;

    /// Load an AgentConfig from a YAML file (recursively loading separate-YAML sub_agents).
    /// Enforces cycle detection and privilege/budget attenuation on all sub_agents.
    static bool load_from_file(const std::string& path, AgentConfig& out, std::string& error_out);

    /// Parse an AgentConfig from a YAML string (base_dir used to resolve relative sub_agent paths).
    static bool load_from_string(const std::string& yaml_text,
                                 const std::string& base_dir,
                                 AgentConfig& out,
                                 std::string& error_out);
};

} // namespace agentd
