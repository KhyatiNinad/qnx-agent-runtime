// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "checker.h"
#include "mode_machine.h"
#include "runtime_ipc.h"
#include "watchdog.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <iostream>
#include <string>

#ifdef __QNXNTO__
#include <sys/dispatch.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#elif defined(__unix__)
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
    std::cerr << "Usage: " << prog << " [--demo] [--channel <name>] [--watchdog-ms <ms>] [--drop-privs]\n";
}

runtime_ipc::ActuardIpcReply handle_actuard_req(runtime_ipc::ActuardIpcReq& req,
                                                actuard::ActuationChecker& checker,
                                                actuard::ModeMachine& mode,
                                                actuard::Watchdog& watchdog) {
    runtime_ipc::ActuardIpcReply reply{};
    reply.version = runtime_ipc::kIpcVersion;

    if (req.version != runtime_ipc::kIpcVersion) {
        reply.ok = 0;
        std::strncpy(reply.mode, actuard::to_string(mode.current()).c_str(), sizeof(reply.mode) - 1);
        std::strncpy(reply.reason, "INVALID_IPC_VERSION", sizeof(reply.reason) - 1);
        return reply;
    }

    const auto now = std::chrono::steady_clock::now();
    watchdog.kick(now);

    if (req.cmd == runtime_ipc::kActCmdStatus) {
        reply.ok = (mode.current() != actuard::Mode::SAFE_STOP) ? 1 : 0;
        std::strncpy(reply.mode, actuard::to_string(mode.current()).c_str(), sizeof(reply.mode) - 1);
        std::strncpy(reply.reason, mode.last_reason().c_str(), sizeof(reply.reason) - 1);
        return reply;
    }

    if (req.cmd == runtime_ipc::kActCmdKillSwitch) {
        req.reason[sizeof(req.reason) - 1] = '\0';
        const std::string why = req.reason[0] ? std::string(req.reason) : "operator_kill_switch";
        mode.trip_safe_stop(why);
        reply.ok = 0;
        std::strncpy(reply.mode, "SAFE_STOP", sizeof(reply.mode) - 1);
        std::strncpy(reply.reason, mode.last_reason().c_str(), sizeof(reply.reason) - 1);
        return reply;
    }

    if (req.cmd != runtime_ipc::kActCmdCheck) {
        reply.ok = 0;
        std::strncpy(reply.mode, actuard::to_string(mode.current()).c_str(), sizeof(reply.mode) - 1);
        std::strncpy(reply.reason, "UNKNOWN_IPC_CMD", sizeof(reply.reason) - 1);
        return reply;
    }

    if (mode.current() == actuard::Mode::SAFE_STOP) {
        reply.ok = 0;
        std::strncpy(reply.mode, "SAFE_STOP", sizeof(reply.mode) - 1);
        std::strncpy(reply.reason, mode.last_reason().c_str(), sizeof(reply.reason) - 1);
        return reply;
    }

    const auto res = checker.check(req.value, now);
    if (!res.ok) {
        mode.trip_safe_stop(res.reason);
    }
    reply.ok = res.ok ? 1 : 0;
    std::strncpy(reply.mode, actuard::to_string(mode.current()).c_str(), sizeof(reply.mode) - 1);
    std::strncpy(reply.reason, res.reason.c_str(), sizeof(reply.reason) - 1);
    return reply;
}

} // namespace

int main(int argc, char* argv[]) {
    bool run_demo = false;
    bool drop_privs = false;
    std::string channel_name = "actuard";
    long watchdog_ms = 5000;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--demo") {
            run_demo = true;
        } else if (arg == "--drop-privs") {
            drop_privs = true;
        } else if (arg == "--channel") {
            if (i + 1 >= argc) { print_usage(argv[0]); return 2; }
            channel_name = argv[++i];
        } else if (arg == "--watchdog-ms") {
            if (i + 1 >= argc) { print_usage(argv[0]); return 2; }
            watchdog_ms = std::atol(argv[++i]);
            if (watchdog_ms < 100) {
                std::cerr << "[actuard] --watchdog-ms must be >= 100\n";
                return 2;
            }
        } else if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else {
            std::cerr << "[actuard] Unknown argument: " << arg << "\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    std::cout << "[actuard] Action Gatekeeper starting...\n";

    actuard::ModeMachine mode;
    actuard::ActuationChecker checker({-5.0, 5.0, 20.0});
    actuard::Watchdog watchdog{std::chrono::milliseconds{watchdog_ms}};

    if (!mode.transition(actuard::Mode::ARMED, "preflight_passed")) {
        std::cerr << "[actuard] Failed to arm mode machine\n";
        return 1;
    }
    std::cout << "[actuard] Mode=" << actuard::to_string(mode.current())
              << " (" << mode.last_reason() << ")\n";

    if (run_demo) {
        // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
        const auto t0 = std::chrono::steady_clock::now();
        watchdog.kick(t0);

        const auto t1 = t0 + std::chrono::milliseconds(50);
        auto r1 = checker.check(1.0, t1);
        watchdog.kick(t1);
        std::cout << "[actuard] Check #1 (val=1.0, dt=50ms): ok="
                  << (r1.ok ? "true" : "false") << " reason=\"" << r1.reason
                  << "\" wd_expired=" << (watchdog.is_expired(t1) ? "true" : "false") << "\n";

        const auto t2 = t1 + std::chrono::milliseconds(50);
        auto r2 = checker.check(1.5, t2);
        watchdog.kick(t2);
        std::cout << "[actuard] Check #2 (val=1.5, dt=50ms): ok="
                  << (r2.ok ? "true" : "false") << " reason=\"" << r2.reason << "\"\n";

        const auto t3 = t2 + std::chrono::milliseconds(50);
        auto r3 = checker.check(9.5, t3);
        std::cout << "[actuard] Check #3 (val=9.5, dt=50ms): ok="
                  << (r3.ok ? "true" : "false") << " reason=\"" << r3.reason << "\"\n";
        if (!r3.ok) {
            mode.trip_safe_stop(r3.reason);
        }

        const bool rearm_allowed = mode.transition(actuard::Mode::ARMED, "attempt_rearm");
        std::cout << "[actuard] Final Mode=" << actuard::to_string(mode.current())
                  << " rearm_allowed=" << (rearm_allowed ? "true" : "false")
                  << " reason=\"" << mode.last_reason() << "\"\n";

        return (mode.current() == actuard::Mode::SAFE_STOP && !rearm_allowed) ? 0 : 1;
    }

    watchdog.start_monitor([&mode]() {
        mode.trip_safe_stop("gateway_heartbeat_timeout");
    });

    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    (void)::sigaction(SIGINT, &sa, nullptr);
    (void)::sigaction(SIGTERM, &sa, nullptr);

#ifdef __QNXNTO__
    if (::mlockall(MCL_CURRENT | MCL_FUTURE) != 0) {
        std::cerr << "[actuard] Warning: mlockall failed (errno=" << errno << ")\n";
    }
    if (!runtime_ipc::drop_privileges_if_configured(drop_privs)) {
        std::cerr << "[actuard] Fail-closed: privilege drop failed.\n";
        watchdog.stop_monitor();
        return 1;
    }
    name_attach_t* attach = name_attach(nullptr, channel_name.c_str(), 0);
    if (!attach) {
        std::cerr << "[actuard] name_attach(" << channel_name << ") failed: "
                  << std::strerror(errno) << "\n";
        watchdog.stop_monitor();
        return 1;
    }

    std::cout << "[actuard] Listening on /dev/name/local/" << channel_name << "\n";
    union {
        struct _pulse pulse;
        runtime_ipc::ActuardIpcReq req;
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
            runtime_ipc::ActuardIpcReply err{};
            err.version = runtime_ipc::kIpcVersion;
            err.ok = 0;
            std::strncpy(err.mode, actuard::to_string(mode.current()).c_str(), sizeof(err.mode) - 1);
            std::strncpy(err.reason, "CLIENT_IDENTITY_UNVERIFIED", sizeof(err.reason) - 1);
            (void)MsgReply(rcvid, EOK, &err, sizeof(err));
            continue;
        }

        const auto reply = handle_actuard_req(buf.req, checker, mode, watchdog);
        (void)MsgReply(rcvid, EOK, &reply, sizeof(reply));
    }

    watchdog.stop_monitor();
    (void)name_detach(attach, 0);
    std::cout << "[actuard] Shutdown complete.\n";
    return 0;
#elif defined(__unix__)
    const std::string sock_path = runtime_ipc::host_socket_path(channel_name);
    (void)::unlink(sock_path.c_str());
    const int sfd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (sfd < 0) { watchdog.stop_monitor(); return 1; }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (sock_path.size() >= sizeof(addr.sun_path)) { ::close(sfd); watchdog.stop_monitor(); return 1; }
    std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
    if (::bind(sfd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(sfd, 16) != 0) {
        ::close(sfd);
        watchdog.stop_monitor();
        return 1;
    }

    std::cout << "[actuard] Listening on UNIX socket " << sock_path << "\n";
    while (!g_stop) {
        struct pollfd pfd{sfd, POLLIN, 0};
        const int pr = ::poll(&pfd, 1, 250);
        if (pr <= 0) continue;
        const int cfd = ::accept(sfd, nullptr, nullptr);
        if (cfd < 0) continue;

        runtime_ipc::ActuardIpcReq req{};
        std::size_t got = 0;
        char* rp = reinterpret_cast<char*>(&req);
        while (got < sizeof(req)) {
            const ssize_t r = ::read(cfd, rp + got, sizeof(req) - got);
            if (r <= 0) break;
            got += static_cast<std::size_t>(r);
        }
        if (got == sizeof(req)) {
            const auto reply = handle_actuard_req(req, checker, mode, watchdog);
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

    watchdog.stop_monitor();
    ::close(sfd);
    (void)::unlink(sock_path.c_str());
    std::cout << "[actuard] Shutdown complete.\n";
    return 0;
#else
    watchdog.stop_monitor();
    return 0;
#endif
}
