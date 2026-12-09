// agent_runner.cpp — AgentRunner implementation
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "agent_runner.h"
#include "context.h"
#include "runtime_ipc.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace agentd {

namespace {

bool extract_numeric_arg(const std::string& args_json, double& val_out) {
    for (std::size_t i = 0; i < args_json.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(args_json[i])) ||
            (args_json[i] == '-' && i + 1 < args_json.size() &&
             std::isdigit(static_cast<unsigned char>(args_json[i + 1])))) {
            char* end = nullptr;
            val_out = std::strtod(args_json.c_str() + i, &end);
            if (end != args_json.c_str() + i) return true;
        }
    }
    return false;
}

std::string extract_task_arg(const std::string& args_json) {
    const std::string key = "\"task\"";
    const auto pos = args_json.find(key);
    if (pos == std::string::npos) return args_json;
    const auto colon = args_json.find(':', pos + key.size());
    if (colon == std::string::npos) return args_json;
    const auto q1 = args_json.find('"', colon + 1);
    if (q1 == std::string::npos) return args_json;
    const auto q2 = args_json.find('"', q1 + 1);
    if (q2 == std::string::npos) return args_json;
    return args_json.substr(q1 + 1, q2 - q1 - 1);
}

std::string read_file_if_set(const std::string& path) {
    if (path.empty()) return "";
    std::ifstream ifs(path);
    if (!ifs.is_open()) return "";
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

} // namespace

AgentRunner::AgentRunner(AgentConfig config) : config_(std::move(config)) {
    for (const auto& t : config_.tools) {
        registry_.register_tool(t);
    }
    if (config_.pattern == AgentPattern::SUPERVISOR) {
        for (const auto& sa : config_.sub_agents) {
            ToolSpec delegate_spec;
            delegate_spec.name = "delegate_" + sa.id;
            delegate_spec.description = sa.description.empty()
                ? ("Delegate a task to sub-agent " + sa.id)
                : sa.description;
            delegate_spec.parameters_json_schema =
                R"({"type":"object","properties":{"task":{"type":"string"}},"required":["task"]})";
            delegate_spec.context.domain = "sub_agent";
            delegate_spec.context.summary = delegate_spec.description;
            delegate_spec.context.priority = 80;
            delegate_spec.security.min_autonomy = 0;
            registry_.register_tool(std::move(delegate_spec));
        }
    }
}

void AgentRunner::register_tool(ToolSpec spec, agent_gwd::ToolBroker::ToolHandler handler) {
    if (handler) {
        local_handlers_[spec.name] = std::move(handler);
    }
    if (in_process_broker_ && local_handlers_.count(spec.name)) {
        in_process_broker_->register_tool(spec.name, local_handlers_[spec.name]);
    }
    registry_.register_tool(std::move(spec));
}

void AgentRunner::attach_in_process_broker(agent_gwd::ToolBroker* broker) {
    in_process_broker_ = broker;
    if (in_process_broker_) {
        for (const auto& kv : local_handlers_) {
            in_process_broker_->register_tool(kv.first, kv.second);
        }
    }
}

void AgentRunner::set_llm_handler(LlmTurnFn fn) {
    llm_fn_ = std::move(fn);
}

std::string AgentRunner::dispatch_tool(const ToolCall& tc,
                                       int effective_autonomy,
                                       const std::string& approval_token) {
    // 1. Check if this is a sub-agent delegation call
    if (config_.pattern == AgentPattern::SUPERVISOR && tc.name.rfind("delegate_", 0) == 0) {
        const std::string sub_id = tc.name.substr(9);
        for (const auto& sa : config_.sub_agents) {
            if (sa.id == sub_id && sa.loaded) {
                AgentConfig child_cfg = *sa.loaded;
                child_cfg.security.autonomy_level =
                    std::min(effective_autonomy, child_cfg.security.autonomy_level);
                AgentRunner child_runner(child_cfg);
                if (in_process_broker_) {
                    child_runner.attach_in_process_broker(in_process_broker_);
                    for (const auto& kv : local_handlers_) {
                        auto spec_opt = registry_.find(kv.first);
                        if (spec_opt) {
                            child_runner.register_tool(*spec_opt, kv.second);
                        }
                    }
                }
                if (llm_fn_) {
                    child_runner.set_llm_handler(llm_fn_);
                }
                const std::string task = extract_task_arg(tc.arguments_json);
                const auto sub_res = child_runner.run(task, approval_token);
                if (!sub_res.ok) {
                    return "SUB_AGENT_ERROR[" + sub_id + "]: " + sub_res.error;
                }
                return "SUB_AGENT_RESULT[" + sub_id + "]: " + sub_res.final_response;
            }
        }
        return "BLOCKED: UNKNOWN_SUB_AGENT";
    }

    // 2. Mediate through in-process ToolBroker or QNX/host IPC gateway
    std::string tool_output;
    if (in_process_broker_) {
        const auto res = in_process_broker_->execute(
            tc.name, tc.arguments_json, effective_autonomy, approval_token);
        tool_output = res.output;
    } else {
        runtime_ipc::GwIpcReq gw_req{};
        gw_req.cmd = runtime_ipc::kGwCmdExecute;
        gw_req.autonomy_level = effective_autonomy;
        std::strncpy(gw_req.tool_name, tc.name.c_str(), sizeof(gw_req.tool_name) - 1);
        std::strncpy(gw_req.args_summary, tc.arguments_json.c_str(), sizeof(gw_req.args_summary) - 1);
        std::strncpy(gw_req.approval_token, approval_token.c_str(), sizeof(gw_req.approval_token) - 1);

        runtime_ipc::GwIpcReply gw_reply{};
        if (!runtime_ipc::send_request(config_.security.gateway_channel, gw_req, gw_reply, 3000)) {
            return "BLOCKED: GATEWAY_UNREACHABLE";
        }
        gw_reply.output[sizeof(gw_reply.output) - 1] = '\0';
        tool_output = gw_reply.output;
    }

    // 3. If allowed and actuard_guarded, verify actuard physical bounds
    const auto spec_opt = registry_.find(tc.name);
    const bool actuard_guarded = spec_opt ? spec_opt->security.actuard_guarded : false;
    if (actuard_guarded &&
        tool_output.rfind("BLOCKED:", 0) != 0 &&
        tool_output.rfind("APPROVAL_REJECTED:", 0) != 0 &&
        tool_output.rfind("UNREGISTERED_TOOL:", 0) != 0) {
        double val = 0.0;
        (void)extract_numeric_arg(tc.arguments_json, val);
        if (!in_process_broker_) {
            runtime_ipc::ActuardIpcReq act_req{};
            act_req.cmd = runtime_ipc::kActCmdCheck;
            act_req.value = val;
            runtime_ipc::ActuardIpcReply act_reply{};
            if (!runtime_ipc::send_request(config_.security.actuard_channel, act_req, act_reply, 2000)) {
                return "BLOCKED: ACTUARD_UNREACHABLE";
            }
            if (act_reply.ok == 0) {
                act_reply.mode[sizeof(act_reply.mode) - 1] = '\0';
                act_reply.reason[sizeof(act_reply.reason) - 1] = '\0';
                return std::string("BLOCKED_BY_ACTUARD: mode=") + act_reply.mode +
                       " reason=" + act_reply.reason;
            }
        }
    }

    return tool_output;
}

AgentRunResult AgentRunner::run(const std::string& user_prompt,
                                const std::string& approval_token) {
    AgentRunResult res;
    const auto t_start = std::chrono::steady_clock::now();

    const int eff_autonomy = config_.security.autonomy_level;
    const std::string tools_json = registry_.build_tools_json(eff_autonomy);
    const std::string gbnf = read_file_if_set(config_.llm.grammar_file);

    ContextBuilder ctx_builder;
    ctx_builder
        .set_policy_summary("agent_id=" + config_.agent_id +
                            " pattern=" + to_string(config_.pattern) +
                            " autonomy=L" + std::to_string(eff_autonomy) +
                            " gateway=" + config_.security.gateway_channel)
        .set_allowed_tools(registry_.get_context_lines(eff_autonomy))
        .set_memory("No prior memory for this session.");
    const std::string ctx_str = ctx_builder.build();

    std::vector<ChatMessage> history;
    history.push_back({"system", ctx_str + "\n" + config_.system_prompt, "", "", ""});
    history.push_back({"user", user_prompt, "", "", ""});

    LlmTurnFn active_llm = llm_fn_;
    if (!active_llm) {
        LlmClient client(config_.llm.server_url);
        if (!client.is_valid()) {
            res.ok = false;
            res.error = "Invalid LLM server URL: " + config_.llm.server_url;
            return res;
        }
        active_llm = [client](const std::vector<ChatMessage>& h,
                              const std::string& tj,
                              int mt,
                              const std::string& gr) {
            return client.chat_with_tools(h, tj, mt, gr);
        };
    }

    const int max_steps = (config_.pattern == AgentPattern::TOOL_CALLING)
        ? std::min(config_.budgets.max_steps, 2)
        : config_.budgets.max_steps;

    for (int step = 1; step <= max_steps; ++step) {
        if (config_.budgets.deadline_ms > 0) {
            const auto elapsed_ms = static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - t_start).count());
            if (elapsed_ms >= config_.budgets.deadline_ms) {
                res.ok = false;
                res.error = "DEADLINE_EXCEEDED";
                return res;
            }
        }

        const LlmTurnResult turn = active_llm(history, tools_json, config_.llm.max_tokens, gbnf);
        res.steps_executed = step;
        if (!turn.ok) {
            res.ok = false;
            res.error = turn.error;
            return res;
        }

        if (turn.tool_calls.empty()) {
            res.ok = true;
            res.final_response = turn.content;
            return res;
        }

        for (const auto& tc : turn.tool_calls) {
            const std::string tool_output = dispatch_tool(tc, eff_autonomy, approval_token);
            res.tool_trace.push_back(tc.name + "(" + tc.arguments_json + ") -> " + tool_output);
            history.push_back({"assistant", "", tc.id, tc.name, tc.arguments_json});
            history.push_back({"tool", tool_output, tc.id.empty() ? "call_0" : tc.id, tc.name, ""});
        }
    }

    res.ok = true;
    res.final_response = "Stopped after max_steps=" + std::to_string(max_steps);
    return res;
}

} // namespace agentd
