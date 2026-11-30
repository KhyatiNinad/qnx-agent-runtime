// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <mutex>
#include <string>

namespace runtime_assurance {

// TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
struct MonitorThresholds {
    double max_latency_ms{50.0};
    double max_cpu_percent{85.0};
    double max_memory_mb{512.0};
};

struct TelemetrySample {
    double latency_ms{0.0};
    double cpu_percent{0.0};
    double memory_mb{0.0};
};

struct MonitorResult {
    bool ok{true};
    std::string breached_metric;
    double value{0.0};
};

class SafetyMonitors {
public:
    SafetyMonitors() = default;
    explicit SafetyMonitors(const MonitorThresholds& thresholds);

    bool set_thresholds(const MonitorThresholds& thresholds);
    MonitorThresholds thresholds() const;

    MonitorResult check(const TelemetrySample& sample) const;

private:
    mutable std::mutex mutex_;
    MonitorThresholds thresholds_{};
};

} // namespace runtime_assurance
