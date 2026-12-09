// main.cpp — agentd CLI entry point
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "agent_config.h"
#include "agent_runner.h"
#include "context.h"
#include "heartbeat.h"
#include "safe_stop.h"
#include "session.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

struct Args {
    int         max_steps   = 6;
    uint64_t    deadline_ms = 0;
    std::string session_id  = "s-default";
    std::string config_path;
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
              << " --config <agent.yaml> --prompt <text> [--approval-token <tok>]\n"
              << "   or: " << prog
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
        if (std::strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
            a.config_path = argv[++i];
        } else if (std::strcmp(argv[i], "--max-steps") == 0) {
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

int main(int argc, char* argv[]) {
    std::cout << "[agentd] QNX Agent Runtime SDK Daemon v0.4.0 starting...\n";

    Args args = parse_args(argc, argv);

    if (!args.config_path.empty()) {
        if (args.prompt.empty()) {
            std::cerr << "[agentd] --config requires --prompt <text>\n";
            return 2;
        }
        agentd::AgentConfig cfg;
        std::string err;
        if (!agentd::AgentConfig::load_from_file(args.config_path, cfg, err)) {
            std::cerr << "[agentd] Fail-closed: config load error: " << err << "\n";
            return 2;
        }
        agentd::AgentRunner runner(cfg);
        const auto res = runner.run(args.prompt, args.approval_token);
        for (const auto& line : res.tool_trace) {
            std::cout << "[agentd] " << line << "\n";
        }
        if (!res.ok) {
            std::cerr << "[agentd] Agent failed: " << res.error << "\n";
            return 1;
        }
        std::cout << "[agentd] FINAL_RESPONSE: " << res.final_response << "\n";
        return 0;
    }

    if (args.live_mode) {
        if (args.server_url.empty() || args.prompt.empty()) {
            std::cerr << "[agentd] --live requires --server <http://host:port> and --prompt <text>\n";
            return 2;
        }
        agentd::AgentConfig cfg;
        cfg.agent_id = args.session_id;
        cfg.pattern = agentd::AgentPattern::REACT;
        cfg.llm.server_url = args.server_url;
        cfg.llm.grammar_file = args.gbnf_grammar;
        cfg.security.autonomy_level = args.autonomy;
        cfg.security.gateway_channel = args.gateway_ch;
        cfg.security.actuard_channel = args.actuard_ch;
        cfg.budgets.max_steps = args.max_steps;
        cfg.budgets.deadline_ms = args.deadline_ms;

        agentd::AgentRunner runner(cfg);
        const auto res = runner.run(args.prompt, args.approval_token);
        for (const auto& line : res.tool_trace) {
            std::cout << "[agentd] " << line << "\n";
        }
        if (!res.ok) {
            std::cerr << "[agentd] Agent failed: " << res.error << "\n";
            return 1;
        }
        std::cout << "[agentd] FINAL_RESPONSE: " << res.final_response << "\n";
        return 0;
    }

    std::cout << "[agentd] session_id=" << args.session_id
              << " max_steps=" << args.max_steps
              << " deadline_ms=" << args.deadline_ms << "\n";

    agentd::AgentSession session(args.session_id, args.max_steps, args.deadline_ms);
    session.start();

    // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
    agentd::Heartbeat hb;
    hb.start(500 /*ms*/, 3 /*misses*/, [&session]() {
        std::cerr << "[agentd] heartbeat miss threshold — invoking safe_stop\n";
        session.safe_stop("heartbeat_missed");
        agentd::SafeStop::invoke("heartbeat_missed");
    });

    for (int step = 1; step <= args.max_steps; ++step) {
        if (session.state() == agentd::SessionState::SAFE_STOP) {
            std::cout << "[agentd] session entered SAFE_STOP at step " << step << "\n";
            break;
        }
        hb.beat();
        if (!session.step()) {
            std::cout << "[agentd] session stopped at step " << step
                      << " reason=" << session.stop_reason() << "\n";
            break;
        }
        std::cout << "[agentd] step=" << step << " state=" << agentd::state_name(session.state()) << "\n";
    }

    hb.stop();
    std::cout << "[agentd] final_state=" << agentd::state_name(session.state())
              << " reason=" << session.stop_reason() << "\n";
    return 0;
}
