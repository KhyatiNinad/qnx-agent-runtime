// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <cmath>
#include <string>

namespace agent_tools {

struct AnomalyVerdict {
    bool anomaly{false};
    double score{0.0};
    std::string reason{"NOMINAL"};
};

inline AnomalyVerdict evaluate_telemetry_anomaly(double temp_c, double vib_g, double latency_ms) noexcept {
    if (!std::isfinite(temp_c) || !std::isfinite(vib_g) || !std::isfinite(latency_ms)) {
        return {true, 1.0, "NON_FINITE_SENSOR_SAMPLE"};
    }
    if (temp_c > 85.0) {
        return {true, 0.95, "THERMAL_OVER_TEMP"};
    }
    if (vib_g > 3.5) {
        return {true, 0.92, "VIBRATION_THRESHOLD_EXCEEDED"};
    }
    if (latency_ms > 50.0) {
        return {true, 0.85, "DEADLINE_LATENCY_SPIKE"};
    }
    const double s = std::fmin(0.74, (temp_c / 150.0) + (vib_g / 10.0));
    return {false, s, "NOMINAL"};
}

} // namespace agent_tools
