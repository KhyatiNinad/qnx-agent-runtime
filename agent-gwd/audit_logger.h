// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include "policy_engine.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace agent_gwd {

struct AuditEntry {
    std::uint64_t seq{0};
    std::int64_t timestamp_ns{0};
    std::string tool_name;
    std::string args_summary;
    int autonomy_level{0};
    DecisionKind decision{DecisionKind::DENY};
    std::string reason;
    std::string prev_hash;
    std::string hash;
};

class AuditLogger {
public:
    explicit AuditLogger(std::string log_path = "",
                         std::size_t max_file_bytes = 5 * 1024 * 1024,
                         std::size_t max_rotated_files = 3);

    void set_rotation(std::size_t max_file_bytes, std::size_t max_rotated_files);

    AuditEntry record(const std::string& tool_name,
                      const std::string& args_summary,
                      int autonomy_level,
                      const Decision& decision);

    bool verify_chain() const;
    bool last_write_ok() const noexcept { return last_write_ok_; }
    std::size_t count() const;
    std::vector<AuditEntry> entries() const;
    std::string summary() const;

private:
    static std::string compute_entry_hash(const AuditEntry& entry);
    static std::string escape_json(const std::string& s);
    void resume_chain_from_disk();
    void rotate_if_needed_unlocked(std::size_t incoming_bytes);

    static constexpr std::size_t kMaxInMemoryEntries = 10000;

    mutable std::mutex mtx_;
    std::string log_path_;
    std::size_t max_file_bytes_{5 * 1024 * 1024};
    std::size_t max_rotated_files_{3};
    std::string last_hash_;
    std::uint64_t next_seq_{1};
    bool last_write_ok_{true};
    std::vector<AuditEntry> entries_;
};

} // namespace agent_gwd
