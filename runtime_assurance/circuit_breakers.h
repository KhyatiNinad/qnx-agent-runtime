// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <chrono>
#include <cstddef>
#include <mutex>
#include <string>
#include <unordered_map>

namespace runtime_assurance {

enum class BreakerState {
    CLOSED,
    OPEN,
    HALF_OPEN
};

std::string to_string(BreakerState state);

// TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
struct BreakerConfig {
    std::size_t failure_threshold{3};
    std::chrono::milliseconds cooldown{5000};
};

class CircuitBreaker {
public:
    using Clock = std::chrono::steady_clock;

    CircuitBreaker() = default;
    explicit CircuitBreaker(BreakerConfig config);

    bool allow_request();
    void record_success();
    void record_failure();

    BreakerState state() const;
    std::size_t failure_count() const;

private:
    BreakerConfig config_{};
    mutable std::mutex mutex_;
    BreakerState state_{BreakerState::CLOSED};
    std::size_t failure_count_{0};
    bool half_open_probe_in_flight_{false};
    Clock::time_point opened_at_{};
};

class CircuitBreakers {
public:
    explicit CircuitBreakers(BreakerConfig default_config = {});

    bool allow_request(const std::string& name);
    void record_success(const std::string& name);
    void record_failure(const std::string& name);
    BreakerState state(const std::string& name) const;

private:
    CircuitBreaker& get_or_create(const std::string& name);

    BreakerConfig default_config_;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, CircuitBreaker> breakers_;
};

} // namespace runtime_assurance
