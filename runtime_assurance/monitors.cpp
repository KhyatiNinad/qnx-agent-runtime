// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "monitors.h"

#include <cmath>

namespace runtime_assurance {

namespace {
bool valid_thresholds(const MonitorThresholds& t) noexcept {
    return std::isfinite(t.max_latency_ms) && t.max_latency_ms >= 0.0 &&
           std::isfinite(t.max_cpu_percent) && t.max_cpu_percent >= 0.0 &&
           std::isfinite(t.max_memory_mb) && t.max_memory_mb >= 0.0;
}
} // namespace

SafetyMonitors::SafetyMonitors(const MonitorThresholds& thresholds)
    : thresholds_(valid_thresholds(thresholds) ? thresholds : MonitorThresholds{}) {}

bool SafetyMonitors::set_thresholds(const MonitorThresholds& thresholds) {
    if (!valid_thresholds(thresholds)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    thresholds_ = thresholds;
    return true;
}

MonitorThresholds SafetyMonitors::thresholds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return thresholds_;
}

MonitorResult SafetyMonitors::check(const TelemetrySample& sample) const {
    MonitorThresholds t;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        t = thresholds_;
    }
    // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
    if (!std::isfinite(sample.latency_ms) || sample.latency_ms < 0.0 ||
        sample.latency_ms > t.max_latency_ms) {
        return {false, "latency_ms", sample.latency_ms};
    }
    if (!std::isfinite(sample.cpu_percent) || sample.cpu_percent < 0.0 ||
        sample.cpu_percent > t.max_cpu_percent) {
        return {false, "cpu_percent", sample.cpu_percent};
    }
    if (!std::isfinite(sample.memory_mb) || sample.memory_mb < 0.0 ||
        sample.memory_mb > t.max_memory_mb) {
        return {false, "memory_mb", sample.memory_mb};
    }
    return {true, "", 0.0};
}

} // namespace runtime_assurance
