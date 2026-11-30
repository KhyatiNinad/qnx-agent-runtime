// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "kill_switch.h"

#ifdef __QNXNTO__
#include <sys/neutrino.h>
#include <sys/siginfo.h>
#endif

namespace runtime_assurance {

KillSwitch::~KillSwitch() {
    detach_hardware_irq();
}

bool KillSwitch::engage(const std::string& reason, const std::string& source) {
    if (reason.empty()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const bool already_engaged = engaged_.exchange(true, std::memory_order_acq_rel);
    if (!already_engaged) {
        reason_ = reason;
        source_ = source.empty() ? "software" : source;
    }
    return !already_engaged;
}

bool KillSwitch::reset(const std::string& operator_id, const std::string& reason) {
    if (operator_id.empty() || reason.empty()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    engaged_.store(false, std::memory_order_release);
    reason_ = "reset by " + operator_id + ": " + reason;
    source_ = "operator";
    return true;
}

std::string KillSwitch::reason() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return reason_;
}

std::string KillSwitch::source() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return source_;
}

bool KillSwitch::attach_hardware_irq(int irq, int coid, short pulse_priority, int pulse_code) {
#ifdef __QNXNTO__
    std::lock_guard<std::mutex> lock(mutex_);
    if (interrupt_id_ != -1) {
        return false; // Already attached
    }
    struct sigevent event {};
    SIGEV_PULSE_INIT(&event, coid, pulse_priority, pulse_code, 0);
    const int iid = InterruptAttachEvent(irq, &event, _NTO_INTR_FLAGS_TRK_MSK);
    if (iid == -1) {
        return false;
    }
    interrupt_id_ = iid;
    return true;
#else
    (void)irq;
    (void)coid;
    (void)pulse_priority;
    (void)pulse_code;
    return false;
#endif
}

void KillSwitch::detach_hardware_irq() {
#ifdef __QNXNTO__
    std::lock_guard<std::mutex> lock(mutex_);
    if (interrupt_id_ != -1) {
        (void)InterruptDetach(interrupt_id_);
        interrupt_id_ = -1;
    }
#endif
}

} // namespace runtime_assurance
