// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "circuit_breakers.h"

namespace runtime_assurance {

std::string to_string(BreakerState state) {
    switch (state) {
        case BreakerState::CLOSED:
            return "CLOSED";
        case BreakerState::OPEN:
            return "OPEN";
        case BreakerState::HALF_OPEN:
            return "HALF_OPEN";
    }
    return "UNKNOWN";
}

CircuitBreaker::CircuitBreaker(BreakerConfig config) : config_(config) {
    if (config_.failure_threshold == 0) {
        config_.failure_threshold = 1;
    }
}

bool CircuitBreaker::allow_request() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ == BreakerState::CLOSED) {
        return true;
    }
    if (state_ == BreakerState::OPEN) {
        // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            Clock::now() - opened_at_);
        if (elapsed >= config_.cooldown) {
            state_ = BreakerState::HALF_OPEN;
            failure_count_ = 0;
            half_open_probe_in_flight_ = true;
            return true;
        }
        return false;
    }
    // HALF_OPEN permits only one single probe in flight at a time.
    if (!half_open_probe_in_flight_) {
        half_open_probe_in_flight_ = true;
        return true;
    }
    return false;
}

void CircuitBreaker::record_success() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ == BreakerState::OPEN) {
        return; // Cannot silently close an OPEN breaker without cooldown + probe
    }
    failure_count_ = 0;
    half_open_probe_in_flight_ = false;
    state_ = BreakerState::CLOSED;
}

void CircuitBreaker::record_failure() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ == BreakerState::HALF_OPEN) {
        state_ = BreakerState::OPEN;
        failure_count_ = 0;
        half_open_probe_in_flight_ = false;
        opened_at_ = Clock::now();
        return;
    }
    if (state_ == BreakerState::OPEN) {
        return;
    }
    ++failure_count_;
    if (failure_count_ >= config_.failure_threshold) {
        state_ = BreakerState::OPEN;
        failure_count_ = 0;
        half_open_probe_in_flight_ = false;
        opened_at_ = Clock::now();
    }
}

BreakerState CircuitBreaker::state() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

std::size_t CircuitBreaker::failure_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return failure_count_;
}

CircuitBreakers::CircuitBreakers(BreakerConfig default_config)
    : default_config_(default_config) {}

CircuitBreaker& CircuitBreakers::get_or_create(const std::string& name) {
    auto it = breakers_.find(name);
    if (it == breakers_.end()) {
        it = breakers_.emplace(name, default_config_).first;
    }
    return it->second;
}

bool CircuitBreakers::allow_request(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    return get_or_create(name).allow_request();
}

void CircuitBreakers::record_success(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    get_or_create(name).record_success();
}

void CircuitBreakers::record_failure(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    get_or_create(name).record_failure();
}

BreakerState CircuitBreakers::state(const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = breakers_.find(name);
    if (it == breakers_.end()) {
        return BreakerState::CLOSED;
    }
    return it->second.state();
}

} // namespace runtime_assurance
