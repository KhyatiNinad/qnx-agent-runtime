// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "checker.h"

#include <cmath>
#include <sstream>

namespace actuard {

ActuationChecker::ActuationChecker(ActuationBounds bounds)
    : bounds_(bounds) {
    bounds_valid_ = std::isfinite(bounds_.min_val) &&
                    std::isfinite(bounds_.max_val) &&
                    std::isfinite(bounds_.max_rate_per_sec) &&
                    (bounds_.min_val <= bounds_.max_val) &&
                    (bounds_.max_rate_per_sec > 0.0);
}

void ActuationChecker::reset() {
    std::lock_guard<std::mutex> lock(mtx_);
    has_prev_ = false;
    prev_value_ = 0.0;
}

ActuationBounds ActuationChecker::bounds() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return bounds_;
}

CheckResult ActuationChecker::check(double value, std::chrono::steady_clock::time_point now) {
    std::lock_guard<std::mutex> lock(mtx_);
    if (!bounds_valid_) {
        return {false, "Invalid actuation bounds configuration"};
    }
    if (!std::isfinite(value)) {
        return {false, "Non-finite actuation value"};
    }
    if (value < bounds_.min_val || value > bounds_.max_val) {
        std::ostringstream oss;
        oss << "Value " << value << " out of bounds ["
            << bounds_.min_val << ", " << bounds_.max_val << "]";
        return {false, oss.str()};
    }

    if (has_prev_) {
        // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
        const double dt_sec = std::chrono::duration<double>(now - prev_time_).count();
        if (dt_sec <= 0.0) {
            return {false, "Non-increasing actuation timestamp"};
        }
        const double rate = std::abs(value - prev_value_) / dt_sec;
        if (rate > bounds_.max_rate_per_sec) {
            std::ostringstream oss;
            oss << "Rate-of-change " << rate << "/s exceeds limit "
                << bounds_.max_rate_per_sec << "/s";
            return {false, oss.str()};
        }
    }

    has_prev_ = true;
    prev_value_ = value;
    prev_time_ = now;
    return {true, "Nominal"};
}

} // namespace actuard
