// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "approval_token.h"
#include "circuit_breakers.h"
#include "kill_switch.h"
#include "mode_ladder.h"
#include "monitors.h"
#include "ood_detector.h"
#include "proc_sampler.h"
#include "runtime_ipc.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace operator_cli {

std::string render_status_tui(const std::string& mode,
                              bool kill_engaged,
                              const std::string& kill_reason,
                              double latency_ms,
                              double cpu_percent,
                              double memory_mb,
                              const std::string& breaker_state,
                              bool ood_detected);

} // namespace operator_cli

namespace {

using agent_gwd::detail::ct_equal;
using agent_gwd::detail::hmac_sha256_hex;
using agent_gwd::detail::sha256_bytes;
using agent_gwd::detail::to_hex;

std::string extract_json_str_field(const std::string& json_text, const std::string& key) {
    return agent_gwd::detail::json_str(json_text, key);
}

void print_usage() {
    std::cout << "Usage: agentctl <command> [options]\n"
              << "Commands:\n"
              << "  status [--channel <gw>] [--actuard <ch>] [--local]\n"
              << "                              Query live agent-gwd/actuard IPC status\n"
              << "  kill-switch --reason <text> [--channel <gw>] [--actuard <ch>] [--local]\n"
              << "                              Engage kill switch across live daemons\n"
              << "  verify-policy <path> [--key <hmac_key>] [--allow-unsigned]\n"
              << "                              Verify policy YAML/rules and cryptographic .sig.json\n"
              << "  --demo                      Run interactive assurance pipeline demo\n"
              << "  --help                      Show this help message\n";
}

int cmd_status(const std::string& gw_channel, const std::string& act_channel, bool local_mode) {
    if (!local_mode) {
        const auto probe_t0 = std::chrono::steady_clock::now();
        runtime_ipc::GwIpcReq gw_req{};
        gw_req.cmd = runtime_ipc::kGwCmdStatus;
        runtime_ipc::GwIpcReply gw_reply{};
        const bool gw_ok = runtime_ipc::send_request(gw_channel, gw_req, gw_reply);

        runtime_ipc::ActuardIpcReq act_req{};
        act_req.cmd = runtime_ipc::kActCmdStatus;
        runtime_ipc::ActuardIpcReply act_reply{};
        const bool act_ok = runtime_ipc::send_request(act_channel, act_req, act_reply);
        const double probe_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - probe_t0).count();

        if (!gw_ok && !act_ok) {
            std::cerr << "[agentctl] ERROR: agent-gwd ('" << gw_channel
                      << "') and actuard ('" << act_channel
                      << "') unreachable over IPC (pass --local for offline status).\n";
            return 1;
        }
        gw_reply.output[sizeof(gw_reply.output) - 1] = '\0';
        act_reply.mode[sizeof(act_reply.mode) - 1] = '\0';
        act_reply.reason[sizeof(act_reply.reason) - 1] = '\0';

        const auto metrics = telemetry::collect_process_metrics(probe_ms);
        const bool killed = (gw_ok && gw_reply.kill_engaged != 0) ||
                            (act_ok && std::string(act_reply.mode) == "SAFE_STOP");
        const std::string mode_str = act_ok ? std::string(act_reply.mode) : (gw_reply.output[0] ? std::string(gw_reply.output) : "UNKNOWN");
        const std::string reason_str = act_ok ? std::string(act_reply.reason) : std::string(gw_reply.output);
        std::cout << operator_cli::render_status_tui(
            mode_str,
            killed,
            reason_str,
            metrics.ipc_rtt_ms,
            metrics.cpu_percent,
            metrics.memory_mb,
            gw_ok ? ("RULES=" + std::to_string(gw_reply.rule_count) + ",AUDITS=" + std::to_string(gw_reply.audit_count)) : "GW_UNREACHABLE",
            false);
        return 0;
    }

    runtime_assurance::ModeLadder ladder;
    runtime_assurance::KillSwitch ks;
    runtime_assurance::SafetyMonitors monitors;
    runtime_assurance::TelemetrySample sample{12.4, 34.2, 128.0};
    const auto mon = monitors.check(sample);

    std::cout << operator_cli::render_status_tui(
        runtime_assurance::to_string(ladder.current()),
        ks.is_engaged(),
        ks.reason(),
        sample.latency_ms,
        sample.cpu_percent,
        sample.memory_mb,
        "CLOSED",
        !mon.ok);
    return 0;
}

int cmd_kill_switch(const std::string& reason,
                    const std::string& gw_channel,
                    const std::string& act_channel,
                    bool local_mode) {
    if (reason.empty()) {
        std::cerr << "ERROR: --reason <text> is required\n";
        return 2;
    }
    if (!local_mode) {
        runtime_ipc::GwIpcReq gw_req{};
        gw_req.cmd = runtime_ipc::kGwCmdKillSwitch;
        std::strncpy(gw_req.args_summary, reason.c_str(), sizeof(gw_req.args_summary) - 1);
        runtime_ipc::GwIpcReply gw_reply{};
        const bool gw_ok = runtime_ipc::send_request(gw_channel, gw_req, gw_reply);

        runtime_ipc::ActuardIpcReq act_req{};
        act_req.cmd = runtime_ipc::kActCmdKillSwitch;
        std::strncpy(act_req.reason, reason.c_str(), sizeof(act_req.reason) - 1);
        runtime_ipc::ActuardIpcReply act_reply{};
        const bool act_ok = runtime_ipc::send_request(act_channel, act_req, act_reply);

        if (!gw_ok && !act_ok) {
            std::cerr << "[agentctl] ERROR: failed to deliver kill-switch over IPC to '"
                      << gw_channel << "' or '" << act_channel << "'.\n";
            return 1;
        }
        std::cout << operator_cli::render_status_tui(
            "SAFE_STOP", true, reason, 0.0, 0.0, 0.0, "KILL_SWITCH_IPC_DELIVERED", false);
        return 0;
    }

    runtime_assurance::KillSwitch ks;
    runtime_assurance::ModeLadder ladder;
    ks.engage(reason, "operator_cli");
    ladder.escalate(runtime_assurance::AssuranceMode::SAFE_STOP, reason);

    std::cout << operator_cli::render_status_tui(
        runtime_assurance::to_string(ladder.current()),
        ks.is_engaged(),
        ks.reason(),
        0.0,
        0.0,
        0.0,
        "OPEN",
        false);
    return 0;
}

int cmd_verify_policy(const std::string& path, const std::string& cli_key, bool allow_unsigned) {
    std::ifstream policy_file(path, std::ios::binary);
    if (!policy_file.is_open()) {
        std::cerr << "ERROR: cannot open policy file: " << path << "\n";
        return 2;
    }
    std::vector<std::uint8_t> bytes(
        (std::istreambuf_iterator<char>(policy_file)),
        std::istreambuf_iterator<char>());
    const std::string text(bytes.begin(), bytes.end());

    // Validate top-level structural keys (non-comment lines)
    bool has_version = false;
    bool has_rules = false;
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        const auto first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos || line[first] == '#') continue;
        if (line.compare(first, 8, "version:") == 0) has_version = true;
        if (line.compare(first, 6, "rules:") == 0) has_rules = true;
    }
    if (!has_version || !has_rules) {
        std::cerr << "VERIFY FAILED: policy missing required 'version:' or 'rules:' sections\n";
        return 1;
    }

    const std::string sig_path = path + ".sig.json";
    std::ifstream sig_file(sig_path);
    if (!sig_file.is_open()) {
        if (allow_unsigned) {
            std::cout << "Policy structure OK (unsigned allowed via --allow-unsigned)\n";
            return 0;
        }
        std::cerr << "VERIFY FAILED: missing required cryptographic signature file: " << sig_path << "\n";
        return 1;
    }

    const std::string sig_json(
        (std::istreambuf_iterator<char>(sig_file)),
        std::istreambuf_iterator<char>());

    const std::string schema = extract_json_str_field(sig_json, "schema");
    const std::string actual_sha = extract_json_str_field(sig_json, "sha256");
    const std::string actual_hmac = extract_json_str_field(sig_json, "hmac_sha256");
    if (schema != "qnx-agent-policy-sig-v1" || actual_sha.size() != 64) {
        std::cerr << "VERIFY FAILED: invalid signature bundle schema or sha256\n";
        return 1;
    }

    const std::string expected_sha = to_hex(sha256_bytes(bytes));
    if (!ct_equal(actual_sha, expected_sha)) {
        std::cerr << "VERIFY FAILED: SHA-256 mismatch (policy tampered)\n";
        return 1;
    }

    std::string key = cli_key;
    if (key.empty()) {
        const char* env_k = std::getenv("QNX_POLICY_HMAC_KEY");
        if (env_k) key = env_k;
    }
    if (key.empty()) {
        std::cerr << "VERIFY FAILED: --key or QNX_POLICY_HMAC_KEY required to verify HMAC-SHA256\n";
        return 1;
    }
    const std::string expected_hmac = hmac_sha256_hex(key, text);
    if (!ct_equal(actual_hmac, expected_hmac)) {
        std::cerr << "VERIFY FAILED: HMAC-SHA256 mismatch\n";
        return 1;
    }

    std::cout << "VERIFIED: " << path << " (sha256=" << expected_sha.substr(0, 16) << "...)\n";
    return 0;
}

int cmd_demo() {
    runtime_assurance::ModeLadder ladder;
    runtime_assurance::SafetyMonitors monitors({50.0, 85.0, 512.0});
    runtime_assurance::OodDetector ood({10.0, 30.0, 120.0}, {5.0, 10.0, 40.0}, 3.5, 3.0);
    runtime_assurance::KillSwitch ks;
    runtime_assurance::CircuitBreakers breakers({2, std::chrono::milliseconds(50)});

    std::cout << "[demo] 1. Initial nominal state\n";
    std::cout << operator_cli::render_status_tui(
        runtime_assurance::to_string(ladder.current()),
        ks.is_engaged(),
        ks.reason(),
        10.5,
        28.0,
        118.0,
        runtime_assurance::to_string(breakers.state("actuator")),
        false);

    std::cout << "[demo] 2. Simulating latency spike + OOD telemetry + breaker trip\n";
    const runtime_assurance::TelemetrySample bad_sample{72.0, 45.0, 140.0};
    const auto mon_res = monitors.check(bad_sample);
    const auto ood_res = ood.evaluate({72.0, 45.0, 140.0});
    if (!mon_res.ok) {
        ladder.escalate(runtime_assurance::AssuranceMode::GUARDED,
                        "monitor breach: " + mon_res.breached_metric);
    }
    if (ood_res.is_ood) {
        ladder.escalate(runtime_assurance::AssuranceMode::DEGRADED, "OOD telemetry detected");
    }
    breakers.record_failure("actuator");
    breakers.record_failure("actuator");

    std::cout << operator_cli::render_status_tui(
        runtime_assurance::to_string(ladder.current()),
        ks.is_engaged(),
        ks.reason(),
        bad_sample.latency_ms,
        bad_sample.cpu_percent,
        bad_sample.memory_mb,
        runtime_assurance::to_string(breakers.state("actuator")),
        ood_res.is_ood);

    std::cout << "[demo] 3. Engaging kill switch -> SAFE_STOP\n";
    ks.engage("demo emergency stop", "software");
    ladder.escalate(runtime_assurance::AssuranceMode::SAFE_STOP, "kill switch engaged");
    std::cout << operator_cli::render_status_tui(
        runtime_assurance::to_string(ladder.current()),
        ks.is_engaged(),
        ks.reason(),
        bad_sample.latency_ms,
        bad_sample.cpu_percent,
        bad_sample.memory_mb,
        runtime_assurance::to_string(breakers.state("actuator")),
        ood_res.is_ood);

    // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    if (breakers.allow_request("actuator")) {
        breakers.record_success("actuator");
    }
    ks.reset("op-1", "demo complete");
    ladder.operator_reset("op-1", "demo complete", runtime_assurance::AssuranceMode::NOMINAL);

    std::cout << "[demo] 4. Operator reset -> NOMINAL\n";
    std::cout << operator_cli::render_status_tui(
        runtime_assurance::to_string(ladder.current()),
        ks.is_engaged(),
        ks.reason(),
        10.0,
        25.0,
        115.0,
        runtime_assurance::to_string(breakers.state("actuator")),
        false);
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        print_usage();
        return 1;
    }

    std::string gw_ch = "agent_gwd";
    std::string act_ch = "actuard";
    bool local_mode = false;
    for (int i = 2; i < argc; ++i) {
        const std::string opt = argv[i];
        if (opt == "--channel" && i + 1 < argc) gw_ch = argv[++i];
        else if (opt == "--actuard" && i + 1 < argc) act_ch = argv[++i];
        else if (opt == "--local") local_mode = true;
    }

    const std::string cmd = argv[1];
    if (cmd == "--help" || cmd == "-h") {
        print_usage();
        return 0;
    }
    if (cmd == "status") {
        return cmd_status(gw_ch, act_ch, local_mode);
    }
    if (cmd == "--demo") {
        return cmd_demo();
    }
    if (cmd == "kill-switch") {
        std::string reason;
        for (int i = 2; i < argc; ++i) {
            if (std::string(argv[i]) == "--reason" && i + 1 < argc) {
                reason = argv[i + 1];
                break;
            }
        }
        return cmd_kill_switch(reason, gw_ch, act_ch, local_mode);
    }
    if (cmd == "verify-policy") {
        if (argc < 3) {
            std::cerr << "ERROR: verify-policy requires <path>\n";
            return 2;
        }
        std::string key;
        bool allow_unsigned = false;
        for (int i = 3; i < argc; ++i) {
            const std::string opt = argv[i];
            if (opt == "--key" && i + 1 < argc) {
                key = argv[++i];
            } else if (opt == "--allow-unsigned") {
                allow_unsigned = true;
            } else {
                std::cerr << "ERROR: unknown option '" << opt << "'\n";
                return 2;
            }
        }
        return cmd_verify_policy(argv[2], key, allow_unsigned);
    }

    std::cerr << "ERROR: unknown command '" << cmd << "'\n";
    print_usage();
    return 1;
}
