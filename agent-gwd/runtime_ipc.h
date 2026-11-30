// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#ifdef __QNXNTO__
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/procmgr.h>
#include <time.h>
#include <unistd.h>
#elif defined(__unix__)
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace runtime_ipc {

constexpr std::uint32_t kIpcVersion = 2;

constexpr std::uint16_t kGwCmdExecute    = 1;
constexpr std::uint16_t kGwCmdStatus     = 2;
constexpr std::uint16_t kGwCmdKillSwitch = 3;

struct GwIpcReq {
    std::uint32_t version{kIpcVersion};
    std::uint16_t cmd{kGwCmdExecute};
    std::uint16_t reserved{0};
    std::int32_t autonomy_level{1};
    char tool_name[64]{};
    char args_summary[256]{};
    char approval_token[512]{};
};

struct GwIpcReply {
    std::uint32_t version{kIpcVersion};
    std::uint8_t executed{0};
    std::uint8_t decision_kind{1}; // 0=ALLOW, 1=DENY, 2=REQUIRE_APPROVAL
    std::uint8_t kill_engaged{0};
    std::uint8_t reserved{0};
    std::uint64_t audit_count{0};
    std::uint64_t rule_count{0};
    char output[512]{};
    char audit_hash[96]{};
};

constexpr std::uint16_t kActCmdCheck      = 1;
constexpr std::uint16_t kActCmdStatus     = 2;
constexpr std::uint16_t kActCmdKillSwitch = 3;

struct ActuardIpcReq {
    std::uint32_t version{kIpcVersion};
    std::uint16_t cmd{kActCmdCheck};
    std::uint16_t reserved{0};
    double value{0.0};
    char reason[96]{};
};

struct ActuardIpcReply {
    std::uint32_t version{kIpcVersion};
    std::uint8_t ok{0};
    char mode[24]{};
    char reason[96]{};
};

inline std::string host_socket_path(const std::string& channel) {
    return "/tmp/qnx_" + channel + ".sock";
}

#ifdef __QNXNTO__
inline bool is_client_authorized(const struct _client_info& cinfo) noexcept {
    if (cinfo.pid <= 0) return false;
    const uid_t self_uid = ::geteuid();
    if (cinfo.cred.euid == self_uid || cinfo.cred.euid == 0) {
        return true;
    }
    const char* allow_env = std::getenv("QNX_IPC_ALLOWED_UID");
    if (allow_env && *allow_env) {
        char* end = nullptr;
        const long allowed = std::strtol(allow_env, &end, 10);
        if (end != allow_env && *end == '\0' && allowed >= 0 &&
            static_cast<uid_t>(allowed) == cinfo.cred.euid) {
            return true;
        }
    }
    return false;
}
#endif

inline bool drop_privileges_if_configured(bool force_drop = false) noexcept {
#if defined(__QNXNTO__) || defined(__unix__)
    const char* uid_env = std::getenv("QNX_DROP_UID");
    const char* gid_env = std::getenv("QNX_DROP_GID");
    const bool env_req = (uid_env && *uid_env) || (gid_env && *gid_env);
    if (!force_drop && !env_req) {
        return true;
    }
    if (::geteuid() != 0) {
        return true; // Already running unprivileged
    }
    gid_t target_gid = 65534;
    uid_t target_uid = 65534;
    if (gid_env && *gid_env) target_gid = static_cast<gid_t>(std::strtoul(gid_env, nullptr, 10));
    if (uid_env && *uid_env) target_uid = static_cast<uid_t>(std::strtoul(uid_env, nullptr, 10));
    if (target_uid == 0 || target_gid == 0) return false;
#ifdef __QNXNTO__
    (void)::procmgr_ability(0,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AID_SPAWN_SETUID,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AID_SETUID,
        PROCMGR_AID_EOL);
#endif
    if (::setgid(target_gid) != 0) return false;
    if (::setuid(target_uid) != 0) return false;
    return ::geteuid() == target_uid;
#else
    (void)force_drop;
    return true;
#endif
}

template <typename ReqT, typename ReplyT>
bool send_request_versioned(const std::string& channel,
                            const ReqT& req,
                            ReplyT& reply,
                            std::uint32_t expected_version,
                            std::uint64_t timeout_ms = 2000) {
#ifdef __QNXNTO__
    const int coid = name_open(channel.c_str(), 0);
    if (coid == -1) return false;
    const std::uint64_t timeout_ns = timeout_ms * 1000000ULL;
    (void)TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, nullptr, &timeout_ns, nullptr);
    const int rc = MsgSend(coid, &req, sizeof(req), &reply, sizeof(reply));
    (void)name_close(coid);
    return rc != -1 && reply.version == expected_version;
#elif defined(__unix__)
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;
    struct timeval tv{};
    tv.tv_sec = static_cast<long>(timeout_ms / 1000);
    tv.tv_usec = static_cast<long>((timeout_ms % 1000) * 1000);
    (void)::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    (void)::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const std::string path = host_socket_path(channel);
    if (path.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        return false;
    }
    std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return false;
    }

    auto write_all = [&](const void* buf, std::size_t n) -> bool {
        const char* p = static_cast<const char*>(buf);
        std::size_t off = 0;
        while (off < n) {
            const ssize_t w = ::write(fd, p + off, n - off);
            if (w <= 0) {
                if (w < 0 && errno == EINTR) continue;
                return false;
            }
            off += static_cast<std::size_t>(w);
        }
        return true;
    };
    auto read_all = [&](void* buf, std::size_t n) -> bool {
        char* p = static_cast<char*>(buf);
        std::size_t off = 0;
        while (off < n) {
            const ssize_t r = ::read(fd, p + off, n - off);
            if (r <= 0) {
                if (r < 0 && errno == EINTR) continue;
                return false;
            }
            off += static_cast<std::size_t>(r);
        }
        return true;
    };

    const bool ok = write_all(&req, sizeof(req)) && read_all(&reply, sizeof(reply)) &&
                    reply.version == expected_version;
    ::close(fd);
    return ok;
#else
    (void)channel; (void)req; (void)reply; (void)expected_version; (void)timeout_ms;
    return false;
#endif
}

template <typename ReqT, typename ReplyT>
bool send_request(const std::string& channel, const ReqT& req, ReplyT& reply, std::uint64_t timeout_ms = 2000) {
    return send_request_versioned(channel, req, reply, kIpcVersion, timeout_ms);
}

} // namespace runtime_ipc
