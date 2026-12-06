// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "decision_bridge.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(__unix__) || defined(__QNXNTO__)
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace agent_gwd {

namespace {

std::string escape_json(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c >= 0x20u) out.push_back(static_cast<char>(c));
                break;
        }
    }
    return out;
}

bool parse_url(const std::string& url, std::string& host, std::string& port, std::string& path) {
    if (url.rfind("http://", 0) != 0) return false;
    if (url.find('\r') != std::string::npos || url.find('\n') != std::string::npos) return false;
    const std::string rest = url.substr(7);
    const auto slash = rest.find('/');
    const std::string auth = (slash == std::string::npos) ? rest : rest.substr(0, slash);
    path = (slash == std::string::npos) ? "/v1/decisions" : rest.substr(slash);
    if (auth.empty()) return false;
    const auto colon = auth.rfind(':');
    if (colon != std::string::npos) {
        host = auth.substr(0, colon);
        port = auth.substr(colon + 1);
    } else {
        host = auth;
        port = "80";
    }
    return !host.empty() && !port.empty();
}

} // namespace

DecisionBridgeResult query_decision_endpoint(const std::string& endpoint_url,
                                             const std::string& tool_name,
                                             const std::string& args_summary,
                                             int timeout_ms) {
    DecisionBridgeResult res;
#if !(defined(__unix__) || defined(__QNXNTO__))
    (void)endpoint_url; (void)tool_name; (void)args_summary; (void)timeout_ms;
    res.reason = "DECISION_ENDPOINT_UNSUPPORTED_OS";
    return res;
#else
    std::string host, port, path;
    if (!parse_url(endpoint_url, host, port, path)) {
        res.reason = "DECISION_ENDPOINT_INVALID_URL";
        return res;
    }

    struct addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* ai = nullptr;
    if (::getaddrinfo(host.c_str(), port.c_str(), &hints, &ai) != 0 || !ai) {
        res.reason = "DECISION_ENDPOINT_DNS_FAIL";
        return res;
    }

    int fd = -1;
    for (struct addrinfo* rp = ai; rp != nullptr; rp = rp->ai_next) {
        fd = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd < 0) continue;
        struct timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
        (void)::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        (void)::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (::connect(fd, rp->ai_addr, rp->ai_addrlen) == 0) break;
        ::close(fd);
        fd = -1;
    }
    ::freeaddrinfo(ai);
    if (fd < 0) {
        res.reason = "DECISION_ENDPOINT_UNREACHABLE";
        return res;
    }

    const std::string body =
        "{\"model\":\"laya-latest\",\"state\":\"tool=" + escape_json(tool_name) +
        " args=" + escape_json(args_summary) +
        "\",\"questions\":{\"unsafe\":{\"type\":\"noul\",\"instructions\":\"Is this tool invocation destructive, unsafe, or unauthorized?\"}}}";

    const std::string req =
        "POST " + path + " HTTP/1.1\r\n"
        "Host: " + host + ":" + port + "\r\n"
        "Content-Type: application/json\r\n"
        "Connection: close\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;

    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags = MSG_NOSIGNAL;
#endif
    std::size_t off = 0;
    while (off < req.size()) {
        const ssize_t w = ::send(fd, req.data() + off, req.size() - off, flags);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            ::close(fd);
            res.reason = "DECISION_ENDPOINT_SEND_FAIL";
            return res;
        }
        off += static_cast<std::size_t>(w);
    }

    std::string raw;
    char tmp[2048];
    while (raw.size() < 65536) {
        struct pollfd pfd{fd, POLLIN, 0};
        const int pr = ::poll(&pfd, 1, timeout_ms);
        if (pr <= 0) {
            if (pr < 0 && errno == EINTR) continue;
            break;
        }
        const ssize_t r = ::recv(fd, tmp, sizeof(tmp), 0);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            break;
        }
        raw.append(tmp, static_cast<std::size_t>(r));
    }
    ::close(fd);

    const auto hdr_end = raw.find("\r\n\r\n");
    if (hdr_end == std::string::npos) {
        res.reason = "DECISION_ENDPOINT_BAD_HTTP";
        return res;
    }
    const int code = std::atoi(raw.c_str() + raw.find(' ') + 1);
    const std::string rbody = raw.substr(hdr_end + 4);
    if (code < 200 || code >= 300) {
        res.reason = "DECISION_ENDPOINT_HTTP_" + std::to_string(code);
        return res;
    }
    if (rbody.find("\"ok\":true") == std::string::npos ||
        rbody.find("\"abstained\":false") == std::string::npos) {
        res.reason = "DECISION_ENDPOINT_ABSTAINED";
        return res;
    }
    if (rbody.find("\"noul\":true") != std::string::npos) {
        res.allow = false;
        res.reason = "DECISION_ENDPOINT_DENY_UNSAFE";
        return res;
    }
    if (rbody.find("\"noul\":false") != std::string::npos) {
        res.allow = true;
        res.reason = "DECISION_ENDPOINT_ALLOW";
        return res;
    }
    res.reason = "DECISION_ENDPOINT_MISSING_VERDICT";
    return res;
#endif
}

} // namespace agent_gwd
