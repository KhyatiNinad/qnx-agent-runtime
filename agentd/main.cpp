// main.cpp — agentd entry point
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "context.h"
#include "heartbeat.h"
#include "llm_client.h"
#include "runtime_ipc.h"
#include "safe_stop.h"
#include "session.h"
#include "tool_registry.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

struct Args {
    int         max_steps   = 6;
    uint64_t    deadline_ms = 0;
    std::string session_id  = "s-default";
    std::string server_url;
    std::string prompt;
    std::string gateway_ch  = "agent_gwd";
    std::string actuard_ch  = "actuard";
    std::string approval_token;
    std::string gbnf_grammar;
    int         autonomy    = 2;
    bool        live_mode   = false;
};

static void print_usage(const char* prog) {
    std::cerr << "Usage: " << prog
              << " [--max-steps N] [--deadline-ms N] [--session-id STR]\n"
              << "       [--live --server <http://host:port> --prompt <text>]\n"
              << "       [--gateway <ch>] [--actuard <ch>] [--autonomy 0..3] [--approval-token <tok>] [--grammar <gbnf>]\n";
}

static bool parse_int_pos(const char* s, int& out) {
    if (!s || *s == '\0' || *s == '-') return false;
    char* end = nullptr;
    errno = 0;
    const long v = std::strtol(s, &end, 10);
    if (end == s || *end != '\0' || errno == ERANGE || v <= 0 || v > 1000000L) {
        return false;
    }
    out = static_cast<int>(v);
    return true;
}

static bool parse_u64(const char* s, uint64_t& out) {
    if (!s || *s == '\0' || *s == '-') return false;
    char* end = nullptr;
    errno = 0;
    const unsigned long long v = std::strtoull(s, &end, 10);
    if (end == s || *end != '\0' || errno == ERANGE) {
        return false;
    }
    out = static_cast<uint64_t>(v);
    return true;
}

static Args parse_args(int argc, char* argv[]) {
    Args a;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--max-steps") == 0) {
            if (i + 1 >= argc || !parse_int_pos(argv[++i], a.max_steps)) {
                std::cerr << "[agentd] invalid --max-steps\n";
                std::exit(2);
            }
        } else if (std::strcmp(argv[i], "--deadline-ms") == 0) {
            if (i + 1 >= argc || !parse_u64(argv[++i], a.deadline_ms)) {
                std::cerr << "[agentd] invalid --deadline-ms\n";
                std::exit(2);
            }
        } else if (std::strcmp(argv[i], "--session-id") == 0 && i + 1 < argc) {
            a.session_id = argv[++i];
        } else if (std::strcmp(argv[i], "--server") == 0 && i + 1 < argc) {
            a.server_url = argv[++i];
        } else if (std::strcmp(argv[i], "--prompt") == 0 && i + 1 < argc) {
            a.prompt = argv[++i];
        } else if (std::strcmp(argv[i], "--gateway") == 0 && i + 1 < argc) {
            a.gateway_ch = argv[++i];
        } else if (std::strcmp(argv[i], "--actuard") == 0 && i + 1 < argc) {
            a.actuard_ch = argv[++i];
        } else if (std::strcmp(argv[i], "--approval-token") == 0 && i + 1 < argc) {
            a.approval_token = argv[++i];
        } else if (std::strcmp(argv[i], "--grammar") == 0 && i + 1 < argc) {
            a.gbnf_grammar = argv[++i];
        } else if (std::strcmp(argv[i], "--autonomy") == 0 && i + 1 < argc) {
            a.autonomy = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--live") == 0) {
            a.live_mode = true;
        } else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            std::exit(0);
        } else {
            std::cerr << "[agentd] unknown argument: " << argv[i] << "\n";
            print_usage(argv[0]);
            std::exit(2);
        }
    }
    return a;
}

static bool extract_numeric_arg(const std::string& args_json, double& val_out) {
    for (std::size_t i = 0; i < args_json.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(args_json[i])) ||
            (args_json[i] == '-' && i + 1 < args_json.size() && std::isdigit(static_cast<unsigned char>(args_json[i + 1])))) {
            char* end = nullptr;
            val_out = std::strtod(args_json.c_str() + i, &end);
            if (end != args_json.c_str() + i) return true;
        }
    }
    return false;
}

static int run_live_agent_loop(const Args& args, const std::string& ctx_str) {
    if (args.server_url.empty() || args.prompt.empty()) {
        std::cerr << "[agentd] --live requires --server <http://host:port> and --prompt <text>\n";
        return 2;
    }

    agentd::LlmClient llm(args.server_url);
    if (!llm.is_valid()) {
        std::cerr << "[agentd] Invalid llama-server URL: " << args.server_url << "\n";
        return 2;
    }

    const std::string tools_json =
        "["
        "{\"type\":\"function\",\"function\":{\"name\":\"telemetry_read\",\"description\":\"Read system telemetry (CPU, temperature)\",\"parameters\":{\"type\":\"object\",\"properties\":{\"channel\":{\"type\":\"string\"}}}}},"
        "{\"type\":\"function\",\"function\":{\"name\":\"query_sensor\",\"description\":\"Read a named physical sensor\",\"parameters\":{\"type\":\"object\",\"properties\":{\"sensor\":{\"type\":\"string\"}},\"required\":[\"sensor\"]}}},"
        "{\"type\":\"function\",\"function\":{\"name\":\"flag_anomaly\",\"description\":\"Flag a detected anomaly for operator review\",\"parameters\":{\"type\":\"object\",\"properties\":{\"summary\":{\"type\":\"string\"}},\"required\":[\"summary\"]}}},"
        "{\"type\":\"function\",\"function\":{\"name\":\"actuator_cmd\",\"description\":\"Command an actuator setpoint (safety & gateway gated)\",\"parameters\":{\"type\":\"object\",\"properties\":{\"torque\":{\"type\":\"number\"}},\"required\":[\"torque\"]}}}"
        "]";

    std::vector<agentd::ChatMessage> history;
    history.push_back({"system", ctx_str + "\nAlways use provided tools when inspecting sensors or commanding hardware.", "", ""});
    history.push_back({"user", args.prompt, "", ""});

    std::cout << "[agentd] Live loop started: server=" << args.server_url
              << " gateway=" << args.gateway_ch << " actuard=" << args.actuard_ch << "\n";

    for (int step = 1; step <= args.max_steps; ++step) {
        const auto llm_res = llm.chat_with_tools(history, tools_json, 256, args.gbnf_grammar);
        if (!llm_res.ok) {
            std::cerr << "[agentd] step=" << step << " LLM error: " << llm_res.error << "\n";
            return 1;
        }
        std::cout << "[agentd] step=" << step << " llm_latency_ms=" << llm_res.latency_ms
                  << " tool_calls=" << llm_res.tool_calls.size() << "\n";

        if (llm_res.tool_calls.empty()) {
            std::cout << "[agentd] FINAL_RESPONSE: " << llm_res.content << "\n";
            return 0;
        }

        for (const auto& tc : llm_res.tool_calls) {
            std::cout << "[agentd] tool_call name=" << tc.name << " args=" << tc.arguments_json << "\n";

            // 1. Always mediate through agent-gwd IPC first
            runtime_ipc::GwIpcReq gw_req{};
            gw_req.cmd = runtime_ipc::kGwCmdExecute;
            gw_req.autonomy_level = args.autonomy;
            std::strncpy(gw_req.tool_name, tc.name.c_str(), sizeof(gw_req.tool_name) - 1);
            std::strncpy(gw_req.args_summary, tc.arguments_json.c_str(), sizeof(gw_req.args_summary) - 1);
            std::strncpy(gw_req.approval_token, args.approval_token.c_str(), sizeof(gw_req.approval_token) - 1);

            runtime_ipc::GwIpcReply gw_reply{};
            std::string tool_output;
            if (!runtime_ipc::send_request(args.gateway_ch, gw_req, gw_reply, 3000)) {
                tool_output = "BLOCKED: GATEWAY_UNREACHABLE";
            } else {
                gw_reply.output[sizeof(gw_reply.output) - 1] = '\0';
                tool_output = gw_reply.output;
            }

            // 2. If gateway allowed an actuation tool, verify actuard physical safety bounds
            if (tool_output.rfind("BLOCKED:", 0) != 0 &&
                tool_output.rfind("APPROVAL_REJECTED:", 0) != 0 &&
                (tc.name == "actuator_cmd" || tc.name == "set_conveyor_speed")) {
                double val = 0.0;
                (void)extract_numeric_arg(tc.arguments_json, val);
                runtime_ipc::ActuardIpcReq act_req{};
                act_req.cmd = runtime_ipc::kActCmdCheck;
                act_req.value = val;
                runtime_ipc::ActuardIpcReply act_reply{};
                if (!runtime_ipc::send_request(args.actuard_ch, act_req, act_reply, 2000)) {
                    tool_output = "BLOCKED: ACTUARD_UNREACHABLE";
                } else if (act_reply.ok == 0) {
                    act_reply.mode[sizeof(act_reply.mode) - 1] = '\0';
                    act_reply.reason[sizeof(act_reply.reason) - 1] = '\0';
                    tool_output = std::string("BLOCKED_BY_ACTUARD: mode=") + act_reply.mode +
                                  " reason=" + act_reply.reason;
                }
            }

            std::cout << "[agentd] tool_result name=" << tc.name << " output=\"" << tool_output << "\"\n";
            history.push_back({"assistant", "", tc.id, tc.name});
            history.push_back({"tool", tool_output, tc.id.empty() ? "call_0" : tc.id, tc.name});
        }
    }

    std::cerr << "[agentd] Stopped after max_steps=" << args.max_steps << "\n";
    return 0;
}

int main(int argc, char* argv[]) {
    std::cout << "[agentd] QNX Agent Runtime Daemon v0.3.0 starting...\n";

    Args args = parse_args(argc, argv);
    std::cout << "[agentd] session_id=" << args.session_id
              << " max_steps=" << args.max_steps
              << " deadline_ms=" << args.deadline_ms << "\n";

    agentd::ToolRegistry registry;
    registry.register_tool("telemetry_read",       "Read system telemetry (CPU, temp)");
    registry.register_tool("flag_anomaly",         "Flag a detected anomaly for operator review");
    registry.register_tool("actuator_cmd",         "Command an actuator setpoint (gateway+actuard gated)");
    registry.register_tool("query_sensor",         "Read the latest value from a named sensor");

    auto allowed_descriptions = registry.get_allowed_tools(
        {"telemetry_read", "flag_anomaly", "query_sensor", "actuator_cmd"});

    agentd::ContextBuilder ctx_builder;
    ctx_builder
        .set_policy_summary("default deny; tools mediated via agent-gwd and actuard IPC")
        .set_allowed_tools(allowed_descriptions)
        .set_memory("No prior memory for this session.");

    std::string ctx_str = ctx_builder.build();
    std::cout << "[agentd] context built, size=" << ctx_str.size() << " bytes\n";

    if (args.live_mode) {
        return run_live_agent_loop(args, ctx_str);
    }

    agentd::AgentSession session(args.session_id, args.max_steps, args.deadline_ms);
    session.start();

    // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
    agentd::Heartbeat hb;
    hb.start(500 /*ms*/, 3 /*misses*/, [&session]() {
        std::cerr << "[agentd] heartbeat miss threshold — invoking safe_stop\n";
        session.safe_stop("heartbeat_missed");
        agentd::SafeStop::invoke("heartbeat_missed");
    });

    constexpr int kSimSteps = 3;
    int completed_cycles = 0;

    while (!agentd::SafeStop::is_triggered() && completed_cycles < kSimSteps) {
        if (session.is_deadline_exceeded()) {
            session.safe_stop("deadline_exceeded");
            agentd::SafeStop::invoke("deadline_exceeded");
            break;
        }

        bool ok = session.step();
        hb.beat();

        if (!ok) {
            if (!agentd::SafeStop::is_triggered()) {
                agentd::SafeStop::invoke(session.stop_reason());
            }
            break;
        }

        if (session.state() == agentd::SessionState::PLAN) {
            ++completed_cycles;
            std::cout << "[agentd] completed cycle " << completed_cycles
                      << "/" << kSimSteps << "\n";
        }
    }

    if (!agentd::SafeStop::is_triggered()) {
        agentd::SafeStop::invoke("simulation_complete");
    }

    hb.stop();
    std::cout << "[agentd] Exited cleanly. stop_reason=" << agentd::SafeStop::get_reason() << "\n";
    return 0;
}
