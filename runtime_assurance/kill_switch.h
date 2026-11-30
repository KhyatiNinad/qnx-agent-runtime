// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <atomic>
#include <mutex>
#include <string>

namespace runtime_assurance {

class KillSwitch {
public:
    KillSwitch() = default;
    ~KillSwitch();

    // Engage the kill switch atomically. Source is typically "software" or "hardware".
    bool engage(const std::string& reason, const std::string& source = "software");

    // Explicit operator reset. Requires non-empty operator_id and reason.
    bool reset(const std::string& operator_id, const std::string& reason);

    bool is_engaged() const noexcept {
        return engaged_.load(std::memory_order_acquire);
    }

    std::string reason() const;
    std::string source() const;

    // Hardware interrupt attachment hook.
    // On QNX Neutrino (__QNXNTO__), uses InterruptAttachEvent + SIGEV_PULSE_INIT
    // to deliver a high-priority pulse when a physical E-stop IRQ fires.
    // On non-QNX hosts, returns false (software-only mode).
    bool attach_hardware_irq(int irq, int coid, short pulse_priority, int pulse_code);
    void detach_hardware_irq();

private:
    std::atomic<bool> engaged_{false};
    mutable std::mutex mutex_;
    std::string reason_{"none"};
    std::string source_{"none"};
    int interrupt_id_{-1};
};

} // namespace runtime_assurance
