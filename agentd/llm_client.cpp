// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "llm_client.h"

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

#if defined(__unix__) || defined(__QNXNTO__)
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace agentd {

namespace {

bool parse_endpoint(const std::string& raw, std::string& host, std::string& port, std::string& base) {
    if (raw.empty() || raw.find_first_of("\r\n") != std::string::npos) return false;
    std::string s = raw;
    if (s.rfind("http://", 0) == 0) {
        s = s.substr(7);
    } else if (s.rfind("https://", 0) == 0) {
        return false; // Plain HTTP endpoint expected for local llama-server
    }
    const auto slash = s.find('/');
    if (slash != std::string::npos) {
        base = s.substr(slash);
        s = s.substr(0, slash);
        while (!base.empty() && base.back() == '/') base.pop_back();
    } else {
        base.clear();
    }
    if (s.empty()) return false;
    if (s.front() == '[') {
        const auto close_br = s.find(']');
        if (close_br == std::string::npos) return false;
        host = s.substr(1, close_br - 1);
        if (close_br + 1 < s.size() && s[close_br + 1] == ':') {
            port = s.substr(close_br + 2);
        } else {
            port = "8080";
        }
    } else {
        const auto colon = s.rfind(':');
        if (colon != std::string::npos) {
            host = s.substr(0, colon);
            port = s.substr(colon + 1);
        } else {
            host = s;
            port = "8080";
        }
    }
    if (host.empty() || port.empty()) return false;
    for (unsigned char c : port) {
        if (!std::isdigit(c)) return false;
    }
    return true;
}

std::string json_escape(const std::string& s) {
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
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

bool decode_json_string_at(const std::string& s, std::size_t quote_pos, std::string& out, std::size_t& next_pos) {
    if (quote_pos >= s.size() || s[quote_pos] != '"') return false;
    out.clear();
    std::size_t i = quote_pos + 1;
    while (i < s.size()) {
        const char ch = s[i];
        if (ch == '"') {
            next_pos = i + 1;
            return true;
        }
        if (ch == '\\' && i + 1 < s.size()) {
            const char esc = s[i + 1];
            switch (esc) {
                case '"': out.push_back('"'); i += 2; break;
                case '\\': out.push_back('\\'); i += 2; break;
                case '/': out.push_back('/'); i += 2; break;
                case 'n': out.push_back('\n'); i += 2; break;
                case 'r': out.push_back('\r'); i += 2; break;
                case 't': out.push_back('\t'); i += 2; break;
                default: out.push_back(esc); i += 2; break;
            }
            continue;
        }
        out.push_back(ch);
        ++i;
    }
    return false;
}

std::size_t skip_ws(const std::string& s, std::size_t i) {
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return i;
}

bool find_json_field_str(const std::string& obj, const std::string& key, std::string& out, std::size_t start_pos = 0) {
    const std::string needle = "\"" + key + "\"";
    auto pos = obj.find(needle, start_pos);
    while (pos != std::string::npos) {
        auto colon = skip_ws(obj, pos + needle.size());
        if (colon < obj.size() && obj[colon] == ':') {
            auto val_pos = skip_ws(obj, colon + 1);
            if (val_pos < obj.size() && obj[val_pos] == '"') {
                std::size_t next_p = 0;
                return decode_json_string_at(obj, val_pos, out, next_p);
            }
            if (obj.compare(val_pos, 4, "null") == 0) {
                out.clear();
                return false;
            }
        }
        pos = obj.find(needle, pos + needle.size());
    }
    return false;
}

bool decode_chunked(const std::string& body, std::string& out) {
    out.clear();
    std::size_t pos = 0;
    while (pos < body.size()) {
        const auto line_end = body.find("\r\n", pos);
        if (line_end == std::string::npos) break;
        std::string hex_len = body.substr(pos, line_end - pos);
        const auto semi = hex_len.find(';');
        if (semi != std::string::npos) hex_len.resize(semi);
        char* end = nullptr;
        const unsigned long chunk_sz = std::strtoul(hex_len.c_str(), &end, 16);
        if (end == hex_len.c_str()) return false;
        pos = line_end + 2;
        if (chunk_sz == 0) return true;
        if (pos + chunk_sz > body.size()) return false;
        out.append(body, pos, chunk_sz);
        pos += chunk_sz + 2;
    }
    return !out.empty();
}

} // namespace

LlmClient::LlmClient(std::string endpoint) {
    valid_ = parse_endpoint(endpoint, host_, port_, base_path_);
}

LlmTurnResult LlmClient::chat_with_tools(const std::vector<ChatMessage>& history,
                                         const std::string& tools_json_array,
                                         int max_tokens,
                                         const std::string& gbnf_grammar) const {
    LlmTurnResult result;
    if (!valid_) {
        result.error = "INVALID_ENDPOINT";
        return result;
    }

#if !(defined(__unix__) || defined(__QNXNTO__))
    (void)history; (void)tools_json_array; (void)max_tokens; (void)gbnf_grammar;
    result.error = "UNSUPPORTED_HOST_PLATFORM";
    return result;
#else
    const auto t0 = std::chrono::steady_clock::now();

    std::ostringstream body;
    body << "{\"model\":\"qnx-local\",\"max_tokens\":" << max_tokens
         << ",\"temperature\":0.0,\"messages\":[";
    for (std::size_t i = 0; i < history.size(); ++i) {
        if (i > 0) body << ",";
        const auto& m = history[i];
        body << "{\"role\":\"" << json_escape(m.role) << "\"";
        if (m.role == "assistant" && !m.tool_name.empty()) {
            const std::string call_id = m.tool_call_id.empty() ? "call_0" : m.tool_call_id;
            const std::string args_str = m.tool_arguments_json.empty() ? "{}" : m.tool_arguments_json;
            body << ",\"content\":" << (m.content.empty() ? "null" : ("\"" + json_escape(m.content) + "\""))
                 << ",\"tool_calls\":[{\"id\":\"" << json_escape(call_id)
                 << "\",\"type\":\"function\",\"function\":{\"name\":\"" << json_escape(m.tool_name)
                 << "\",\"arguments\":\"" << json_escape(args_str) << "\"}}]";
        } else {
            body << ",\"content\":\"" << json_escape(m.content) << "\"";
        }
        if (!m.tool_call_id.empty()) {
            body << ",\"tool_call_id\":\"" << json_escape(m.tool_call_id) << "\"";
        }
        if (m.role == "tool" && !m.tool_name.empty()) {
            body << ",\"name\":\"" << json_escape(m.tool_name) << "\"";
        }
        body << "}";
    }
    body << "]";
    if (!tools_json_array.empty()) {
        body << ",\"tools\":" << tools_json_array << ",\"tool_choice\":\"auto\"";
    }
    if (!gbnf_grammar.empty()) {
        body << ",\"grammar\":\"" << json_escape(gbnf_grammar) << "\"";
    }
    body << "}";
    const std::string body_str = body.str();

    struct addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res_info = nullptr;
    const int gai = ::getaddrinfo(host_.c_str(), port_.c_str(), &hints, &res_info);
    if (gai != 0 || !res_info) {
        result.error = "DNS_FAILED";
        return result;
    }

    int fd = -1;
    for (struct addrinfo* p = res_info; p != nullptr; p = p->ai_next) {
        fd = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) continue;
        struct timeval tv{};
        tv.tv_sec = 120;
        (void)::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        (void)::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (::connect(fd, p->ai_addr, p->ai_addrlen) == 0) break;
        ::close(fd);
        fd = -1;
    }
    ::freeaddrinfo(res_info);
    if (fd < 0) {
        result.error = "CONNECT_FAILED";
        return result;
    }

    const std::string path = base_path_ + "/v1/chat/completions";
    std::ostringstream http_req;
    http_req << "POST " << path << " HTTP/1.1\r\n"
             << "Host: " << host_ << ":" << port_ << "\r\n"
             << "Content-Type: application/json\r\n"
             << "Content-Length: " << body_str.size() << "\r\n"
             << "Connection: close\r\n\r\n"
             << body_str;
    const std::string req_wire = http_req.str();

    std::size_t off = 0;
    while (off < req_wire.size()) {
#ifdef MSG_NOSIGNAL
        const ssize_t w = ::send(fd, req_wire.data() + off, req_wire.size() - off, MSG_NOSIGNAL);
#else
        const ssize_t w = ::send(fd, req_wire.data() + off, req_wire.size() - off, 0);
#endif
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            ::close(fd);
            result.error = "SEND_FAILED";
            return result;
        }
        off += static_cast<std::size_t>(w);
    }

    std::string raw;
    char buf[4096];
    std::size_t expected_total = 0;
    bool headers_parsed = false;
    for (;;) {
        const ssize_t r = ::recv(fd, buf, sizeof(buf), 0);
        if (r < 0) {
            if (errno == EINTR) continue;
            result.error = std::string("RECV_FAILED(") + std::strerror(errno) + ")";
            ::close(fd);
            return result;
        }
        if (r == 0) break;
        raw.append(buf, static_cast<std::size_t>(r));
        if (!headers_parsed) {
            const auto h_end = raw.find("\r\n\r\n");
            if (h_end != std::string::npos) {
                headers_parsed = true;
                const std::string hdrs = raw.substr(0, h_end);
                const auto cl_pos = hdrs.find("Content-Length:");
                const auto cl_pos2 = (cl_pos != std::string::npos) ? cl_pos : hdrs.find("content-length:");
                if (cl_pos2 != std::string::npos) {
                    const char* p = hdrs.c_str() + cl_pos2 + 15;
                    const unsigned long cl = std::strtoul(p, nullptr, 10);
                    expected_total = h_end + 4 + static_cast<std::size_t>(cl);
                }
            }
        }
        if (expected_total > 0 && raw.size() >= expected_total) break;
        if (raw.size() > 1024 * 1024) break;
    }
    ::close(fd);

    const auto hdr_end = raw.find("\r\n\r\n");
    if (hdr_end == std::string::npos) {
        result.error = "MALFORMED_HTTP_RESPONSE";
        return result;
    }
    const std::string hdrs = raw.substr(0, hdr_end);
    std::string resp_body = raw.substr(hdr_end + 4);
    const auto crlf = hdrs.find("\r\n");
    const std::string status_line = (crlf == std::string::npos) ? hdrs : hdrs.substr(0, crlf);
    if (status_line.find(" 200 ") == std::string::npos) {
        result.error = "HTTP_STATUS: " + status_line;
        result.raw_response = resp_body;
        return result;
    }
    if (hdrs.find("chunked") != std::string::npos || hdrs.find("Chunked") != std::string::npos) {
        std::string decoded;
        if (decode_chunked(resp_body, decoded)) {
            resp_body = std::move(decoded);
        }
    }
    result.raw_response = resp_body;
    result.latency_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - t0)
                            .count();

    const auto msg_pos = resp_body.find("\"message\"");
    if (msg_pos == std::string::npos) {
        result.error = "MISSING_MESSAGE_OBJECT";
        return result;
    }

    // Parse tool_calls inside message if present
    const auto tc_pos = resp_body.find("\"tool_calls\"", msg_pos);
    if (tc_pos != std::string::npos) {
        auto arr_start = resp_body.find('[', tc_pos);
        if (arr_start != std::string::npos) {
            int depth = 0;
            bool in_str = false;
            bool esc = false;
            std::size_t arr_end = std::string::npos;
            for (std::size_t i = arr_start; i < resp_body.size(); ++i) {
                const char c = resp_body[i];
                if (esc) { esc = false; continue; }
                if (c == '\\' && in_str) { esc = true; continue; }
                if (c == '"') { in_str = !in_str; continue; }
                if (!in_str) {
                    if (c == '[') ++depth;
                    else if (c == ']' && --depth == 0) { arr_end = i; break; }
                }
            }
            if (arr_end != std::string::npos) {
                const std::string tc_block = resp_body.substr(arr_start, arr_end - arr_start + 1);
                std::size_t scan = 0;
                while (true) {
                    const auto fn_pos = tc_block.find("\"function\"", scan);
                    if (fn_pos == std::string::npos) break;
                    const auto colon = skip_ws(tc_block, fn_pos + 10);
                    if (colon >= tc_block.size() || tc_block[colon] != ':') {
                        scan = fn_pos + 10;
                        continue;
                    }
                    ToolCall tc;
                    (void)find_json_field_str(tc_block, "id", tc.id, (fn_pos > 120) ? fn_pos - 120 : 0);
                    (void)find_json_field_str(tc_block, "name", tc.name, fn_pos);
                    (void)find_json_field_str(tc_block, "arguments", tc.arguments_json, fn_pos);
                    if (!tc.name.empty()) {
                        result.tool_calls.push_back(std::move(tc));
                    }
                    scan = fn_pos + 10;
                }
            }
        }
    }

    (void)find_json_field_str(resp_body, "content", result.content, msg_pos);
    result.ok = true;
    return result;
#endif
}

} // namespace agentd
