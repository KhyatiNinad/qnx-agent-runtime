// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "mode_ladder.h"

namespace runtime_assurance {

std::string to_string(AssuranceMode mode) {
    switch (mode) {
        case AssuranceMode::NOMINAL:
            return "NOMINAL";
        case AssuranceMode::GUARDED:
            return "GUARDED";
        case AssuranceMode::DEGRADED:
            return "DEGRADED";
        case AssuranceMode::SAFE_STOP:
            return "SAFE_STOP";
    }
    return "UNKNOWN";
}

AssuranceMode ModeLadder::current() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return mode_;
}

std::string ModeLadder::last_reason() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_reason_;
}

std::string ModeLadder::last_operator() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_operator_;
}

std::uint64_t ModeLadder::transition_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return transition_count_;
}

bool ModeLadder::escalate(AssuranceMode target, const std::string& reason) {
    if (reason.empty()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (static_cast<int>(target) <= static_cast<int>(mode_)) {
        return false;
    }
    mode_ = target;
    last_reason_ = reason;
    last_operator_ = "system";
    ++transition_count_;
    return true;
}

bool ModeLadder::operator_reset(const std::string& operator_id,
                                const std::string& reason,
                                AssuranceMode target) {
    if (operator_id.empty() || reason.empty()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (static_cast<int>(target) >= static_cast<int>(mode_)) {
        return false;
    }
    mode_ = target;
    last_reason_ = reason;
    last_operator_ = operator_id;
    ++transition_count_;
    return true;
}

} // namespace runtime_assurance
