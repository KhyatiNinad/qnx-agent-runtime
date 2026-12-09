// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "audit_logger.h"
#include "decision_bridge.h"
#include "policy_engine.h"
#include "runtime_ipc.h"
#include "tool_broker.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifdef __QNXNTO__
#include <sys/dispatch.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#elif defined(__unix__)
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace {

volatile std::sig_atomic_t g_stop = 0;

void on_signal(int) {
    g_stop = 1;
}

void print_usage(const char* prog) {
    std::cerr << "Usage: " << prog
              << " --policy <path> [--audit <path>] [--audit-max-bytes <N>]"
              << " [--actuard <ch>] [--heartbeat-ms <ms>] [--decision-endpoint <url>] [--drop-privs] [--demo] [--channel <name>]\n"
              << "   or: " << prog << " --demo [--policy <path>] [--audit <path>]\n";
}

runtime_ipc::GwIpcReply handle_gw_request(runtime_ipc::GwIpcReq& req,
                                          agent_gwd::ToolBroker& broker,
                                          const agent_gwd::PolicyEngine& policy,
                                          agent_gwd::AuditLogger& audit,
                                          std::atomic<bool>& kill_engaged,
                                          const std::string& decision_endpoint) {
    runtime_ipc::GwIpcReply reply{};
    reply.version = runtime_ipc::kIpcVersion;
    reply.rule_count = static_cast<std::uint64_t>(policy.rule_count());
    reply.audit_count = static_cast<std::uint64_t>(audit.count());
    reply.kill_engaged = kill_engaged.load() ? 1 : 0;

    if (req.version != runtime_ipc::kIpcVersion) {
        reply.executed = 0;
        reply.decision_kind = static_cast<std::uint8_t>(agent_gwd::DecisionKind::DENY);
        std::strncpy(reply.output, "BLOCKED: INVALID_IPC_VERSION", sizeof(reply.output) - 1);
        return reply;
    }

    if (req.cmd == runtime_ipc::kGwCmdStatus) {
        reply.executed = 1;
        reply.decision_kind = static_cast<std::uint8_t>(
            kill_engaged.load() ? agent_gwd::DecisionKind::DENY : agent_gwd::DecisionKind::ALLOW);
        std::strncpy(reply.output, kill_engaged.load() ? "SAFE_STOP" : "NOMINAL", sizeof(reply.output) - 1);
        return reply;
    }

    if (req.cmd == runtime_ipc::kGwCmdKillSwitch) {
        req.args_summary[sizeof(req.args_summary) - 1] = '\0';
        kill_engaged.store(true);
        reply.kill_engaged = 1;
        reply.executed = 0;
        reply.decision_kind = static_cast<std::uint8_t>(agent_gwd::DecisionKind::DENY);
        const auto ae = audit.record("kill_switch", req.args_summary, 3,
                                     {agent_gwd::DecisionKind::DENY, "OPERATOR_KILL_SWITCH"});
        reply.audit_count = static_cast<std::uint64_t>(audit.count());
        std::strncpy(reply.output, "KILL_SWITCH_ENGAGED", sizeof(reply.output) - 1);
        std::strncpy(reply.audit_hash, ae.hash.c_str(), sizeof(reply.audit_hash) - 1);
        return reply;
    }

    if (req.cmd != runtime_ipc::kGwCmdExecute) {
        reply.executed = 0;
        reply.decision_kind = static_cast<std::uint8_t>(agent_gwd::DecisionKind::DENY);
        std::strncpy(reply.output, "BLOCKED: UNKNOWN_IPC_CMD", sizeof(reply.output) - 1);
        return reply;
    }

    if (kill_engaged.load()) {
        req.tool_name[sizeof(req.tool_name) - 1] = '\0';
        req.args_summary[sizeof(req.args_summary) - 1] = '\0';
        const auto ae = audit.record(req.tool_name, req.args_summary, req.autonomy_level,
                                     {agent_gwd::DecisionKind::DENY, "KILL_SWITCH_ACTIVE"});
        reply.executed = 0;
        reply.decision_kind = static_cast<std::uint8_t>(agent_gwd::DecisionKind::DENY);
        reply.audit_count = static_cast<std::uint64_t>(audit.count());
        std::strncpy(reply.output, "BLOCKED: KILL_SWITCH_ACTIVE", sizeof(reply.output) - 1);
        std::strncpy(reply.audit_hash, ae.hash.c_str(), sizeof(reply.audit_hash) - 1);
        return reply;
    }

    req.tool_name[sizeof(req.tool_name) - 1] = '\0';
    req.args_summary[sizeof(req.args_summary) - 1] = '\0';
    req.approval_token[sizeof(req.approval_token) - 1] = '\0';
    if (!decision_endpoint.empty()) {
        const auto dbr = agent_gwd::query_decision_endpoint(decision_endpoint, req.tool_name, req.args_summary, 2000);
        if (!dbr.allow) {
            const auto ae = audit.record(req.tool_name, req.args_summary, req.autonomy_level,
                                         {agent_gwd::DecisionKind::DENY, dbr.reason});
            reply.executed = 0;
            reply.decision_kind = static_cast<std::uint8_t>(agent_gwd::DecisionKind::DENY);
            reply.audit_count = static_cast<std::uint64_t>(audit.count());
            std::strncpy(reply.output, ("BLOCKED: " + dbr.reason).c_str(), sizeof(reply.output) - 1);
            std::strncpy(reply.audit_hash, ae.hash.c_str(), sizeof(reply.audit_hash) - 1);
            return reply;
        }
    }
    const auto res = broker.execute(req.tool_name, req.args_summary, req.autonomy_level, req.approval_token);
    reply.executed = res.executed ? 1 : 0;
    reply.decision_kind = static_cast<std::uint8_t>(res.decision.kind);
    reply.audit_count = static_cast<std::uint64_t>(audit.count());
    std::strncpy(reply.output, res.output.c_str(), sizeof(reply.output) - 1);
    std::strncpy(reply.audit_hash, res.audit.hash.c_str(), sizeof(reply.audit_hash) - 1);
    return reply;
}

} // namespace

int main(int argc, char* argv[]) {
    std::string policy_path;
    std::string audit_path = "agent_gwd_audit.jsonl";
    std::string channel_name = "agent_gwd";
    std::string actuard_channel;
    std::string decision_endpoint;
    long heartbeat_ms = 1500;
    std::size_t audit_max_bytes = 5 * 1024 * 1024;
    bool drop_privs = false;
    bool run_demo = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--policy") {
            if (i + 1 >= argc) { print_usage(argv[0]); return 2; }
            policy_path = argv[++i];
        } else if (arg == "--audit") {
            if (i + 1 >= argc) { print_usage(argv[0]); return 2; }
            audit_path = argv[++i];
        } else if (arg == "--audit-max-bytes") {
            if (i + 1 >= argc) { print_usage(argv[0]); return 2; }
            audit_max_bytes = static_cast<std::size_t>(std::strtoull(argv[++i], nullptr, 10));
        } else if (arg == "--channel") {
            if (i + 1 >= argc) { print_usage(argv[0]); return 2; }
            channel_name = argv[++i];
        } else if (arg == "--actuard") {
            if (i + 1 >= argc) { print_usage(argv[0]); return 2; }
            actuard_channel = argv[++i];
        } else if (arg == "--decision-endpoint") {
            if (i + 1 >= argc) { print_usage(argv[0]); return 2; }
            decision_endpoint = argv[++i];
        } else if (arg == "--heartbeat-ms") {
            if (i + 1 >= argc) { print_usage(argv[0]); return 2; }
            heartbeat_ms = std::atol(argv[++i]);
            if (heartbeat_ms < 100) heartbeat_ms = 100;
        } else if (arg == "--drop-privs") {
            drop_privs = true;
        } else if (arg == "--demo") {
            run_demo = true;
        } else if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else {
            std::cerr << "[agent-gwd] Unknown argument: " << arg << "\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    std::cout << "[agent-gwd] Policy Security Gateway starting...\n";

    // GW-3: Starts empty (deny-all) until explicit policy loads.
    agent_gwd::PolicyEngine policy;
    if (!policy_path.empty()) {
        if (!policy.load_from_file(policy_path)) {
            std::cerr << "[agent-gwd] Fail-closed: failed to load policy from " << policy_path << "\n";
            return 1;
        }
        std::cout << "[agent-gwd] Loaded policy from " << policy_path
                  << " (" << policy.rule_count() << " rules)\n";
    } else if (run_demo) {
        policy.load_defaults();
        std::cout << "[agent-gwd] --demo mode: loaded explicit demo policy ("
                  << policy.rule_count() << " rules)\n";
    } else {
        std::cerr << "[agent-gwd] Fail-closed: --policy <path> is required in gateway mode (or pass --demo).\n";
        return 2;
    }

    agent_gwd::AuditLogger audit(audit_path, audit_max_bytes, 3);
    agent_gwd::ToolBroker broker(policy, audit);
    agent_gwd::register_demo_plant_tools(broker);
    std::atomic<bool> kill_engaged{false};

    if (run_demo) {
        struct DemoReq {
            std::string tool;
            std::string args;
            int autonomy;
        };

        const std::vector<DemoReq> requests = {
            {"telemetry_read", "channel=imu0", 1},
            {"shell_exec", "cmd=cat /etc/shadow", 3},
            {"actuator_cmd", "torque=1.2Nm", 2}
        };

        for (const auto& req : requests) {
            auto res = broker.execute(req.tool, req.args, req.autonomy);
            std::cout << "[agent-gwd] tool=" << req.tool
                      << " decision=" << agent_gwd::to_string(res.decision.kind)
                      << " executed=" << (res.executed ? "true" : "false")
                      << " output=\"" << res.output << "\""
                      << " hash=" << res.audit.hash << "\n";
        }

        std::cout << "[agent-gwd] Audit Summary: " << audit.summary() << "\n";
        return 0;
    }

    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    (void)::sigaction(SIGINT, &sa, nullptr);
    (void)::sigaction(SIGTERM, &sa, nullptr);

    if (!runtime_ipc::drop_privileges_if_configured(drop_privs)) {
        std::cerr << "[agent-gwd] Fail-closed: privilege drop failed.\n";
        return 1;
    }

    std::atomic<bool> stop_hb{false};
    std::thread hb_thread;
    if (!actuard_channel.empty()) {
        hb_thread = std::thread([&]() {
            while (!stop_hb.load() && !g_stop) {
                if (!kill_engaged.load()) {
                    runtime_ipc::ActuardIpcReq req{};
                    req.cmd = runtime_ipc::kActCmdStatus;
                    runtime_ipc::ActuardIpcReply reply{};
                    (void)runtime_ipc::send_request(actuard_channel, req, reply, 500);
                }
                for (long ms = 0; ms < heartbeat_ms && !stop_hb.load() && !g_stop; ms += 100) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
            }
        });
    }
    auto stop_heartbeat = [&]() {
        stop_hb.store(true);
        if (hb_thread.joinable()) hb_thread.join();
    };

#ifdef __QNXNTO__
    if (::mlockall(MCL_CURRENT | MCL_FUTURE) != 0) {
        std::cerr << "[agent-gwd] Warning: mlockall failed (errno=" << errno << ")\n";
    }
    name_attach_t* attach = name_attach(nullptr, channel_name.c_str(), 0);
    if (!attach) {
        std::cerr << "[agent-gwd] name_attach(" << channel_name << ") failed: "
                  << std::strerror(errno) << "\n";
        return 1;
    }

    std::cout << "[agent-gwd] Listening on /dev/name/local/" << channel_name << "\n";
    union {
        struct _pulse pulse;
        runtime_ipc::GwIpcReq req;
    } buf{};

    while (!g_stop) {
        struct _msg_info msg_info{};
        const int rcvid = MsgReceive(attach->chid, &buf, sizeof(buf), &msg_info);
        if (rcvid == -1) {
            if (errno == EINTR) continue;
            break;
        }
        if (rcvid == 0) {
            if (buf.pulse.code == _PULSE_CODE_DISCONNECT) {
                (void)ConnectDetach(buf.pulse.scoid);
            } else if (buf.pulse.code == _PULSE_CODE_UNBLOCK) {
                (void)MsgError(buf.pulse.value.sival_int, EINTR);
            }
            continue;
        }

        struct _client_info cinfo{};
        if (ConnectClientInfo(msg_info.scoid, &cinfo, 0) != 0 ||
            !runtime_ipc::is_client_authorized(cinfo)) {
            runtime_ipc::GwIpcReply err{};
            err.version = runtime_ipc::kIpcVersion;
            err.decision_kind = static_cast<std::uint8_t>(agent_gwd::DecisionKind::DENY);
            std::strncpy(err.output, "BLOCKED: CLIENT_IDENTITY_UNVERIFIED", sizeof(err.output) - 1);
            (void)MsgReply(rcvid, EOK, &err, sizeof(err));
            continue;
        }

        const auto reply = handle_gw_request(buf.req, broker, policy, audit, kill_engaged, decision_endpoint);
        (void)MsgReply(rcvid, EOK, &reply, sizeof(reply));
    }

    stop_heartbeat();
    (void)name_detach(attach, 0);
    std::cout << "[agent-gwd] Shutdown complete. " << audit.summary() << "\n";
    return 0;
#elif defined(__unix__)
    const std::string sock_path = runtime_ipc::host_socket_path(channel_name);
    (void)::unlink(sock_path.c_str());
    const int sfd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (sfd < 0) return 1;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (sock_path.size() >= sizeof(addr.sun_path)) { ::close(sfd); return 1; }
    std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
    if (::bind(sfd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(sfd, 16) != 0) {
        ::close(sfd);
        return 1;
    }

    std::cout << "[agent-gwd] Listening on UNIX socket " << sock_path << "\n";
    while (!g_stop) {
        struct pollfd pfd{sfd, POLLIN, 0};
        const int pr = ::poll(&pfd, 1, 250);
        if (pr <= 0) continue;
        const int cfd = ::accept(sfd, nullptr, nullptr);
        if (cfd < 0) continue;

        runtime_ipc::GwIpcReq req{};
        std::size_t got = 0;
        char* rp = reinterpret_cast<char*>(&req);
        while (got < sizeof(req)) {
            const ssize_t r = ::read(cfd, rp + got, sizeof(req) - got);
            if (r <= 0) break;
            got += static_cast<std::size_t>(r);
        }
        if (got == sizeof(req)) {
            const auto reply = handle_gw_request(req, broker, policy, audit, kill_engaged, decision_endpoint);
            const char* wp = reinterpret_cast<const char*>(&reply);
            std::size_t sent = 0;
            while (sent < sizeof(reply)) {
                const ssize_t w = ::write(cfd, wp + sent, sizeof(reply) - sent);
                if (w <= 0) break;
                sent += static_cast<std::size_t>(w);
            }
        }
        ::close(cfd);
    }

    stop_heartbeat();
    ::close(sfd);
    (void)::unlink(sock_path.c_str());
    std::cout << "[agent-gwd] Shutdown complete. " << audit.summary() << "\n";
    return 0;
#else
    stop_heartbeat();
    (void)channel_name;
    (void)broker;
    return 0;
#endif
}
