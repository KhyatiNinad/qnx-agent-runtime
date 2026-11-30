// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>

namespace runtime_assurance {

enum class AssuranceMode {
    NOMINAL = 0,
    GUARDED = 1,
    DEGRADED = 2,
    SAFE_STOP = 3
};

std::string to_string(AssuranceMode mode);

class ModeLadder {
public:
    ModeLadder() = default;

    AssuranceMode current() const;
    std::string last_reason() const;
    std::string last_operator() const;
    std::uint64_t transition_count() const;

    // Monotonic escalation: only succeeds when target > current().
    bool escalate(AssuranceMode target, const std::string& reason);

    // Explicit operator reset: requires non-empty operator_id and reason,
    // and target <= current().
    bool operator_reset(const std::string& operator_id,
                        const std::string& reason,
                        AssuranceMode target = AssuranceMode::NOMINAL);

private:
    mutable std::mutex mutex_;
    AssuranceMode mode_{AssuranceMode::NOMINAL};
    std::string last_reason_{"startup"};
    std::string last_operator_{"system"};
    std::uint64_t transition_count_{0};
};

} // namespace runtime_assurance
