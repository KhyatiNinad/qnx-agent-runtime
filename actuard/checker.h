// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <chrono>
#include <mutex>
#include <string>

namespace actuard {

struct ActuationBounds {
    double min_val{-10.0};
    double max_val{10.0};
    double max_rate_per_sec{50.0};
};

struct CheckResult {
    bool ok{false};
    std::string reason;
};

class ActuationChecker {
public:
    explicit ActuationChecker(ActuationBounds bounds = {});

    CheckResult check(double value, std::chrono::steady_clock::time_point now);
    void reset();

    ActuationBounds bounds() const;

private:
    mutable std::mutex mtx_;
    ActuationBounds bounds_;
    bool bounds_valid_{true};
    bool has_prev_{false};
    double prev_value_{0.0};
    std::chrono::steady_clock::time_point prev_time_{};
};

} // namespace actuard
