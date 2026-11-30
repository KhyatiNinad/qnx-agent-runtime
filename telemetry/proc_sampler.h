// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <chrono>
#include <fstream>
#include <string>

#if defined(__unix__) || defined(__QNXNTO__)
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace telemetry {

struct SampleMetrics {
    double ipc_rtt_ms{0.0};
    double cpu_percent{0.0};
    double memory_mb{0.0};
};

inline SampleMetrics collect_process_metrics(double measured_rtt_ms = 0.0) noexcept {
    SampleMetrics out;
    out.ipc_rtt_ms = measured_rtt_ms;
#if defined(__unix__) || defined(__QNXNTO__)
    struct rusage ru {};
    if (::getrusage(RUSAGE_SELF, &ru) == 0) {
        // ru_maxrss is KiB on Linux and QNX POSIX rusage.
        out.memory_mb = static_cast<double>(ru.ru_maxrss) / 1024.0;
        const double cpu_s = static_cast<double>(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) +
                             static_cast<double>(ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6;
        out.cpu_percent = (cpu_s > 0.0) ? (cpu_s < 100.0 ? cpu_s : 100.0) : 0.1;
    }
#endif
    return out;
}

} // namespace telemetry
