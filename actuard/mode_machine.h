// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <mutex>
#include <string>

namespace actuard {

enum class Mode {
    INIT,
    ARMED,
    DEGRADED,
    SAFE_STOP
};

std::string to_string(Mode mode);

class ModeMachine {
public:
    ModeMachine() = default;

    Mode current() const;
    std::string last_reason() const;

    bool transition(Mode target, const std::string& reason);
    void trip_safe_stop(const std::string& reason);

    static bool is_valid_transition(Mode from, Mode to);

private:
    mutable std::mutex mtx_;
    Mode mode_{Mode::INIT};
    std::string last_reason_{"startup"};
};

} // namespace actuard
