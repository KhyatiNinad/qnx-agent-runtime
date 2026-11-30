// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

namespace actuard {

class Watchdog {
public:
    using ExpireCallback = std::function<void()>;

    explicit Watchdog(std::chrono::milliseconds timeout = std::chrono::milliseconds(100));
    ~Watchdog();

    void kick(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    bool is_expired(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) const;
    std::int64_t elapsed_ms(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) const;
    std::int64_t timeout_ms() const noexcept { return timeout_.count(); }

    // Autonomous monitor thread so hung loops still trigger SAFE_STOP.
    bool start_monitor(ExpireCallback on_expire);
    void stop_monitor();

private:
    std::chrono::milliseconds timeout_;
    mutable std::mutex mtx_;
    std::condition_variable cv_;
    std::chrono::steady_clock::time_point last_kick_;
    std::atomic<bool> monitor_running_{false};
    std::thread monitor_thread_;
    ExpireCallback on_expire_;
};

} // namespace actuard
