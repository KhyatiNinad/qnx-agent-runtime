// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "mode_machine.h"

namespace actuard {

std::string to_string(Mode mode) {
    switch (mode) {
        case Mode::INIT:
            return "INIT";
        case Mode::ARMED:
            return "ARMED";
        case Mode::DEGRADED:
            return "DEGRADED";
        case Mode::SAFE_STOP:
            return "SAFE_STOP";
    }
    return "SAFE_STOP";
}

Mode ModeMachine::current() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return mode_;
}

std::string ModeMachine::last_reason() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return last_reason_;
}

bool ModeMachine::is_valid_transition(Mode from, Mode to) {
    if (from == Mode::SAFE_STOP) {
        // SAFE_STOP is permanently latched; disallow overwriting or leaving it.
        return false;
    }
    if (from == to) {
        return true;
    }
    switch (from) {
        case Mode::INIT:
            return to == Mode::ARMED || to == Mode::SAFE_STOP;
        case Mode::ARMED:
            return to == Mode::DEGRADED || to == Mode::SAFE_STOP;
        case Mode::DEGRADED:
            return to == Mode::ARMED || to == Mode::SAFE_STOP;
        case Mode::SAFE_STOP:
            return false;
    }
    return false;
}

bool ModeMachine::transition(Mode target, const std::string& reason) {
    if (reason.empty()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mtx_);
    if (!is_valid_transition(mode_, target)) {
        return false;
    }
    mode_ = target;
    last_reason_ = reason;
    return true;
}

void ModeMachine::trip_safe_stop(const std::string& reason) {
    std::lock_guard<std::mutex> lock(mtx_);
    if (mode_ == Mode::SAFE_STOP) {
        return; // Preserve initial trip reason
    }
    mode_ = Mode::SAFE_STOP;
    last_reason_ = reason.empty() ? "safe_stop_tripped" : reason;
}

} // namespace actuard
