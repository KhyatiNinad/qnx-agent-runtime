// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include <iomanip>
#include <sstream>
#include <string>

namespace operator_cli {

namespace {
std::string sanitize_terminal(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char uc : s) {
        if (uc >= 0x20 && uc != 0x7F) {
            out.push_back(static_cast<char>(uc));
        }
    }
    return out;
}
} // namespace

std::string render_status_tui(const std::string& mode,
                              bool kill_engaged,
                              const std::string& kill_reason,
                              double latency_ms,
                              double cpu_percent,
                              double memory_mb,
                              const std::string& breaker_state,
                              bool ood_detected) {
    constexpr const char* kReset = "\033[0m";
    constexpr const char* kBold = "\033[1m";
    constexpr const char* kGreen = "\033[32m";
    constexpr const char* kYellow = "\033[33m";
    constexpr const char* kRed = "\033[31m";
    constexpr const char* kCyan = "\033[36m";

    const std::string safe_mode = sanitize_terminal(mode);
    const std::string safe_reason = sanitize_terminal(kill_reason);
    const std::string safe_breaker = sanitize_terminal(breaker_state);

    const char* mode_color = kGreen;
    if (safe_mode == "GUARDED" || safe_mode == "DEGRADED") {
        mode_color = kYellow;
    } else if (safe_mode == "SAFE_STOP") {
        mode_color = kRed;
    }

    const char* kill_color = kill_engaged ? kRed : kGreen;
    const char* ood_color = ood_detected ? kRed : kGreen;

    std::ostringstream out;
    out << kBold << kCyan
        << "+----------------------------------------------------------+\n"
        << "|        qnx-agent-runtime :: Runtime Assurance TUI        |\n"
        << "+----------------------------------------------------------+"
        << kReset << "\n";
    out << "  Assurance Mode : " << mode_color << kBold << safe_mode << kReset << "\n";
    out << "  Kill Switch    : " << kill_color << (kill_engaged ? "ENGAGED" : "DISENGAGED")
        << kReset << " (" << safe_reason << ")\n";
    out << "  Circuit Breaker: " << safe_breaker << "\n";
    out << "  OOD Detector   : " << ood_color << (ood_detected ? "ANOMALY" : "IN_DISTRIBUTION")
        << kReset << "\n";
    out << std::fixed << std::setprecision(1);
    out << "  Telemetry      : latency=" << latency_ms << "ms  cpu=" << cpu_percent
        << "%  mem=" << memory_mb << "MB\n";
    out << kCyan
        << "+----------------------------------------------------------+"
        << kReset << "\n";
    return out.str();
}

} // namespace operator_cli
