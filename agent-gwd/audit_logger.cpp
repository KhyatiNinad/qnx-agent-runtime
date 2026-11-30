// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "audit_logger.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace agent_gwd {

namespace {

// Self-contained FIPS 180-4 SHA-256 (stdlib only, no OpenSSL dependency).
std::string sha256_hex(const std::string& input) {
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

    std::vector<std::uint8_t> msg(input.begin(), input.end());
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

    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (std::uint32_t v : H) {
        oss << std::setw(8) << v;
    }
    return oss.str();
}

const std::string& genesis_hash() {
    static const std::string kGen(64, '0');
    return kGen;
}

} // namespace

AuditLogger::AuditLogger(std::string log_path,
                         std::size_t max_file_bytes,
                         std::size_t max_rotated_files)
    : log_path_(std::move(log_path)),
      max_file_bytes_(max_file_bytes),
      max_rotated_files_(max_rotated_files),
      last_hash_(genesis_hash()) {
    resume_chain_from_disk();
}

void AuditLogger::set_rotation(std::size_t max_file_bytes, std::size_t max_rotated_files) {
    std::lock_guard<std::mutex> lock(mtx_);
    max_file_bytes_ = max_file_bytes;
    max_rotated_files_ = max_rotated_files;
}

void AuditLogger::rotate_if_needed_unlocked(std::size_t incoming_bytes) {
    if (log_path_.empty() || max_file_bytes_ == 0 || max_rotated_files_ == 0) {
        return;
    }
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto cur_sz = fs::file_size(log_path_, ec);
    if (ec || cur_sz + incoming_bytes <= max_file_bytes_) {
        return;
    }
    for (std::size_t i = max_rotated_files_; i >= 1; --i) {
        const std::string src = (i == 1) ? log_path_ : (log_path_ + "." + std::to_string(i - 1));
        const std::string dst = log_path_ + "." + std::to_string(i);
        if (fs::exists(src, ec)) {
            fs::rename(src, dst, ec);
        }
    }
}

void AuditLogger::resume_chain_from_disk() {
    if (log_path_.empty()) {
        return;
    }
    std::ifstream in(log_path_);
    if (!in.is_open()) {
        return;
    }
    std::string last_line;
    std::string line;
    std::uint64_t line_count = 0;
    while (std::getline(in, line)) {
        if (!line.empty()) {
            last_line = line;
            ++line_count;
        }
    }
    if (last_line.empty()) {
        return;
    }

    const auto seq_pos = last_line.find("\"seq\":");
    if (seq_pos != std::string::npos) {
        const std::uint64_t parsed_seq = std::strtoull(last_line.c_str() + seq_pos + 6, nullptr, 10);
        next_seq_ = (parsed_seq > 0) ? (parsed_seq + 1) : (line_count + 1);
    } else {
        next_seq_ = line_count + 1;
    }

    const auto hash_pos = last_line.rfind("\"hash\":\"");
    if (hash_pos != std::string::npos) {
        const std::size_t val_start = hash_pos + 8;
        const auto val_end = last_line.find('"', val_start);
        if (val_end != std::string::npos && val_end > val_start) {
            last_hash_ = last_line.substr(val_start, val_end - val_start);
        }
    }
}

std::string AuditLogger::escape_json(const std::string& s) {
    std::ostringstream oss;
    for (unsigned char uc : s) {
        switch (uc) {
            case '"': oss << "\\\""; break;
            case '\\': oss << "\\\\"; break;
            case '\b': oss << "\\b"; break;
            case '\f': oss << "\\f"; break;
            case '\n': oss << "\\n"; break;
            case '\r': oss << "\\r"; break;
            case '\t': oss << "\\t"; break;
            default:
                if (uc < 0x20 || uc == 0x7F) {
                    char hex[7];
                    std::snprintf(hex, sizeof(hex), "\\u%04x", static_cast<unsigned int>(uc));
                    oss << hex;
                } else {
                    oss << static_cast<char>(uc);
                }
                break;
        }
    }
    return oss.str();
}

std::string AuditLogger::compute_entry_hash(const AuditEntry& entry) {
    std::ostringstream payload;
    payload << entry.seq << '|'
            << entry.timestamp_ns << '|'
            << entry.tool_name << '|'
            << entry.args_summary << '|'
            << entry.autonomy_level << '|'
            << to_string(entry.decision) << '|'
            << entry.reason << '|'
            << entry.prev_hash;
    return sha256_hex(payload.str());
}

AuditEntry AuditLogger::record(const std::string& tool_name,
                               const std::string& args_summary,
                               int autonomy_level,
                               const Decision& decision) {
    std::lock_guard<std::mutex> lock(mtx_);
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const auto ts_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();

    AuditEntry entry;
    entry.seq = next_seq_++;
    entry.timestamp_ns = ts_ns;
    entry.tool_name = tool_name;
    entry.args_summary = args_summary;
    entry.autonomy_level = autonomy_level;
    entry.decision = decision.kind;
    entry.reason = decision.reason;
    entry.prev_hash = last_hash_;
    entry.hash = compute_entry_hash(entry);

    if (!log_path_.empty()) {
        std::ostringstream line;
        line << "{\"seq\":" << entry.seq
             << ",\"timestamp_ns\":" << entry.timestamp_ns
             << ",\"tool\":\"" << escape_json(entry.tool_name) << "\""
             << ",\"args\":\"" << escape_json(entry.args_summary) << "\""
             << ",\"autonomy\":" << entry.autonomy_level
             << ",\"decision\":\"" << to_string(entry.decision) << "\""
             << ",\"reason\":\"" << escape_json(entry.reason) << "\""
             << ",\"prev_hash\":\"" << entry.prev_hash << "\""
             << ",\"hash\":\"" << entry.hash << "\"}\n";
        const std::string payload = line.str();
        rotate_if_needed_unlocked(payload.size());
        std::ofstream out(log_path_, std::ios::app);
        if (!out.is_open()) {
            last_write_ok_ = false;
            return entry;
        }
        out << payload;
        out.flush();
        if (!out.good()) {
            last_write_ok_ = false;
            return entry;
        }
        last_write_ok_ = true;
    }

    last_hash_ = entry.hash;
    if (entries_.size() >= kMaxInMemoryEntries) {
        entries_.erase(entries_.begin());
    }
    entries_.push_back(entry);
    return entry;
}

bool AuditLogger::verify_chain() const {
    std::lock_guard<std::mutex> lock(mtx_);
    if (entries_.empty()) {
        return true;
    }
    std::string expected_prev = entries_.front().prev_hash;
    if (entries_.front().seq == 1 && expected_prev != genesis_hash()) {
        return false;
    }
    for (const auto& entry : entries_) {
        if (entry.prev_hash != expected_prev) {
            return false;
        }
        if (compute_entry_hash(entry) != entry.hash) {
            return false;
        }
        expected_prev = entry.hash;
    }
    return true;
}

std::size_t AuditLogger::count() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return entries_.size();
}

std::vector<AuditEntry> AuditLogger::entries() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return entries_;
}

std::string AuditLogger::summary() const {
    std::lock_guard<std::mutex> lock(mtx_);
    std::size_t allow_cnt = 0;
    std::size_t deny_cnt = 0;
    std::size_t approval_cnt = 0;
    for (const auto& e : entries_) {
        switch (e.decision) {
            case DecisionKind::ALLOW: ++allow_cnt; break;
            case DecisionKind::DENY: ++deny_cnt; break;
            case DecisionKind::REQUIRE_APPROVAL: ++approval_cnt; break;
        }
    }

    std::string expected_prev = entries_.empty() ? genesis_hash() : entries_.front().prev_hash;
    bool valid = true;
    for (const auto& entry : entries_) {
        if (entry.prev_hash != expected_prev || compute_entry_hash(entry) != entry.hash) {
            valid = false;
            break;
        }
        expected_prev = entry.hash;
    }

    std::ostringstream oss;
    oss << "total=" << entries_.size()
        << " allow=" << allow_cnt
        << " deny=" << deny_cnt
        << " require_approval=" << approval_cnt
        << " chain_valid=" << (valid ? "true" : "false")
        << " write_ok=" << (last_write_ok_ ? "true" : "false")
        << " head_hash=" << last_hash_;
    return oss.str();
}

} // namespace agent_gwd
