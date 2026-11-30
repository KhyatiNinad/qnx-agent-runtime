// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace agent_gwd {

namespace detail {

inline std::vector<std::uint8_t> sha256_bytes(const std::vector<std::uint8_t>& data) {
    static constexpr std::array<std::uint32_t, 64> K = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
    };
    auto rotr = [](std::uint32_t x, std::uint32_t n) -> std::uint32_t {
        return (x >> n) | (x << (32u - n));
    };

    std::vector<std::uint8_t> msg = data;
    const std::uint64_t bit_len = static_cast<std::uint64_t>(msg.size()) * 8ULL;
    msg.push_back(0x80u);
    while ((msg.size() % 64u) != 56u) {
        msg.push_back(0x00u);
    }
    for (int i = 7; i >= 0; --i) {
        msg.push_back(static_cast<std::uint8_t>((bit_len >> (i * 8)) & 0xFFu));
    }

    std::array<std::uint32_t, 8> H = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    for (std::size_t off = 0; off < msg.size(); off += 64) {
        std::array<std::uint32_t, 64> w{};
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(msg[off + i * 4]) << 24) |
                   (static_cast<std::uint32_t>(msg[off + i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(msg[off + i * 4 + 2]) << 8) |
                   (static_cast<std::uint32_t>(msg[off + i * 4 + 3]));
        }
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        auto [a, b, c, d, e, f, g, h] = H;
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t temp1 = h + S1 + ch + K[i] + w[i];
            const std::uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = S0 + maj;
            h = g; g = f; f = e; e = d + temp1;
            d = c; c = b; b = a; a = temp1 + temp2;
        }
        H[0] += a; H[1] += b; H[2] += c; H[3] += d;
        H[4] += e; H[5] += f; H[6] += g; H[7] += h;
    }

    std::vector<std::uint8_t> out(32);
    for (std::size_t i = 0; i < 8; ++i) {
        out[i * 4 + 0] = static_cast<std::uint8_t>((H[i] >> 24) & 0xFFu);
        out[i * 4 + 1] = static_cast<std::uint8_t>((H[i] >> 16) & 0xFFu);
        out[i * 4 + 2] = static_cast<std::uint8_t>((H[i] >> 8) & 0xFFu);
        out[i * 4 + 3] = static_cast<std::uint8_t>(H[i] & 0xFFu);
    }
    return out;
}

inline std::string to_hex(const std::vector<std::uint8_t>& bytes) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (std::uint8_t b : bytes) {
        oss << std::setw(2) << static_cast<unsigned int>(b);
    }
    return oss.str();
}

inline std::string hmac_sha256_hex(const std::string& key_str, const std::string& msg_str) {
    std::vector<std::uint8_t> key(key_str.begin(), key_str.end());
    if (key.size() > 64) {
        key = sha256_bytes(key);
    }
    key.resize(64, 0);
    std::vector<std::uint8_t> ipad(64), opad(64);
    for (std::size_t i = 0; i < 64; ++i) {
        ipad[i] = key[i] ^ 0x36u;
        opad[i] = key[i] ^ 0x5cu;
    }
    ipad.insert(ipad.end(), msg_str.begin(), msg_str.end());
    const auto inner = sha256_bytes(ipad);
    opad.insert(opad.end(), inner.begin(), inner.end());
    return to_hex(sha256_bytes(opad));
}

inline bool ct_equal(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

inline bool b64url_decode(const std::string& in, std::string& out) {
    out.clear();
    static const int T[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,62,-1,63,52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,63,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };
    int val = 0;
    int valb = -8;
    for (unsigned char c : in) {
        if (c == '=') break;
        const int d = T[c];
        if (d == -1) return false;
        val = (val << 6) + d;
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<char>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return true;
}

inline std::string json_str(const std::string& json_text, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    auto pos = json_text.find(needle);
    if (pos == std::string::npos) return "";
    pos = json_text.find(':', pos + needle.size());
    if (pos == std::string::npos) return "";
    pos = json_text.find('"', pos + 1);
    if (pos == std::string::npos) return "";
    const auto end = json_text.find('"', pos + 1);
    if (end == std::string::npos) return "";
    return json_text.substr(pos + 1, end - pos - 1);
}

inline bool json_i64(const std::string& json_text, const std::string& key, std::int64_t& out) {
    const std::string needle = "\"" + key + "\"";
    auto pos = json_text.find(needle);
    if (pos == std::string::npos) return false;
    pos = json_text.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json_text.size() && std::isspace(static_cast<unsigned char>(json_text[pos]))) ++pos;
    if (pos >= json_text.size() || !std::isdigit(static_cast<unsigned char>(json_text[pos]))) return false;
    char* end = nullptr;
    const long long v = std::strtoll(json_text.c_str() + pos, &end, 10);
    if (end == json_text.c_str() + pos) return false;
    out = static_cast<std::int64_t>(v);
    return true;
}

} // namespace detail

class ApprovalVerifier {
public:
    static std::string resolve_key() {
        for (const char* env_name : {"QNX_APPROVAL_HMAC_KEY", "QNX_KIT_APPROVAL_KEY", "QNX_POLICY_HMAC_KEY"}) {
            const char* v = std::getenv(env_name);
            if (v && *v) {
                return std::string(v);
            }
        }
        const char* key_path = std::getenv("QNX_KIT_APPROVAL_KEY_PATH");
        std::string path_str = (key_path && *key_path) ? std::string(key_path) : "";
        if (path_str.empty()) {
            const char* home = std::getenv("HOME");
            if (home && *home) {
                path_str = std::string(home) + "/.qnx_kit/approval_key";
            }
        }
        if (!path_str.empty()) {
            std::ifstream ifs(path_str);
            if (ifs.is_open()) {
                std::string k;
                std::getline(ifs, k);
                while (!k.empty() && (k.back() == '\r' || k.back() == '\n' || k.back() == ' ')) {
                    k.pop_back();
                }
                if (!k.empty()) return k;
            }
        }
        return "";
    }

    static std::string mint_compact_token(const std::string& key,
                                          const std::string& action,
                                          const std::string& nonce,
                                          std::int64_t ttl_seconds = 300) {
        if (key.empty() || action.empty() || nonce.empty() || ttl_seconds <= 0) {
            return "";
        }
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                             std::chrono::system_clock::now().time_since_epoch())
                             .count();
        const std::string body = "v1|" + action + "|" + nonce + "|" + std::to_string(now + ttl_seconds);
        const std::string mac = detail::hmac_sha256_hex(key, body);
        return body + "|" + mac;
    }

    bool verify_and_consume(const std::string& token,
                            const std::string& required_action,
                            std::string& reason_out) {
        if (token.empty()) {
            reason_out = "APPROVAL_TOKEN_MISSING";
            return false;
        }
        const std::string key = resolve_key();
        if (key.empty()) {
            reason_out = "APPROVAL_KEY_UNCONFIGURED";
            return false;
        }

        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                             std::chrono::system_clock::now().time_since_epoch())
                             .count();

        std::string action;
        std::string nonce;
        std::int64_t exp = 0;

        if (token.rfind("qak-l3-", 0) == 0) {
            const std::string rest = token.substr(7);
            const auto dot = rest.find('.');
            if (dot == std::string::npos) {
                reason_out = "APPROVAL_TOKEN_MALFORMED";
                return false;
            }
            const std::string b64 = rest.substr(0, dot);
            const std::string sig = rest.substr(dot + 1);
            const std::string expected_sig = detail::hmac_sha256_hex(key, b64);
            if (!detail::ct_equal(sig, expected_sig)) {
                reason_out = "APPROVAL_TOKEN_INVALID_HMAC";
                return false;
            }
            std::string json_payload;
            if (!detail::b64url_decode(b64, json_payload)) {
                reason_out = "APPROVAL_TOKEN_BAD_B64";
                return false;
            }
            action = detail::json_str(json_payload, "action");
            nonce = detail::json_str(json_payload, "nonce");
            std::int64_t iat = 0;
            if (!detail::json_i64(json_payload, "exp", exp) || nonce.empty()) {
                reason_out = "APPROVAL_TOKEN_MISSING_FIELDS";
                return false;
            }
            if (detail::json_i64(json_payload, "iat", iat) && iat > now + 60) {
                reason_out = "APPROVAL_TOKEN_FUTURE_IAT";
                return false;
            }
        } else if (token.rfind("v1|", 0) == 0) {
            const auto last_bar = token.rfind('|');
            if (last_bar == std::string::npos || last_bar < 3) {
                reason_out = "APPROVAL_TOKEN_MALFORMED";
                return false;
            }
            const std::string body = token.substr(0, last_bar);
            const std::string sig = token.substr(last_bar + 1);
            const std::string expected_sig = detail::hmac_sha256_hex(key, body);
            if (!detail::ct_equal(sig, expected_sig)) {
                reason_out = "APPROVAL_TOKEN_INVALID_HMAC";
                return false;
            }
            std::vector<std::string> parts;
            std::stringstream ss(body);
            std::string item;
            while (std::getline(ss, item, '|')) {
                parts.push_back(item);
            }
            if (parts.size() != 4 || parts[0] != "v1" || parts[2].empty()) {
                reason_out = "APPROVAL_TOKEN_MALFORMED";
                return false;
            }
            action = parts[1];
            nonce = parts[2];
            char* end = nullptr;
            exp = static_cast<std::int64_t>(std::strtoll(parts[3].c_str(), &end, 10));
            if (end == parts[3].c_str() || *end != '\0') {
                reason_out = "APPROVAL_TOKEN_BAD_EXP";
                return false;
            }
        } else {
            reason_out = "APPROVAL_TOKEN_UNSUPPORTED_FORMAT";
            return false;
        }

        if (exp <= now) {
            reason_out = "APPROVAL_TOKEN_EXPIRED";
            return false;
        }
        if (action != "*" && action != required_action) {
            reason_out = "APPROVAL_TOKEN_SCOPE_MISMATCH";
            return false;
        }

        {
            std::lock_guard<std::mutex> lk(nonce_mtx_);
            if (used_nonces_.count(nonce) != 0) {
                reason_out = "APPROVAL_TOKEN_NONCE_REPLAYED";
                return false;
            }
            used_nonces_.insert(nonce);
        }
        reason_out = "APPROVAL_TOKEN_VERIFIED";
        return true;
    }

private:
    std::mutex nonce_mtx_;
    std::unordered_set<std::string> used_nonces_;
};

} // namespace agent_gwd
