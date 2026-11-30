// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "watchdog.h"

namespace actuard {

Watchdog::Watchdog(std::chrono::milliseconds timeout)
    : timeout_(timeout.count() > 0 ? timeout : std::chrono::milliseconds(1)),
      last_kick_(std::chrono::steady_clock::now()) {
    // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
}

Watchdog::~Watchdog() {
    stop_monitor();
}

void Watchdog::kick(std::chrono::steady_clock::time_point now) {
    std::lock_guard<std::mutex> lock(mtx_);
    last_kick_ = now;
}

bool Watchdog::is_expired(std::chrono::steady_clock::time_point now) const {
    std::lock_guard<std::mutex> lock(mtx_);
    return (now - last_kick_) > timeout_;
}

std::int64_t Watchdog::elapsed_ms(std::chrono::steady_clock::time_point now) const {
    std::lock_guard<std::mutex> lock(mtx_);
    return std::chrono::duration_cast<std::chrono::milliseconds>(now - last_kick_).count();
}

bool Watchdog::start_monitor(ExpireCallback on_expire) {
    if (!on_expire) return false;
    std::lock_guard<std::mutex> lock(mtx_);
    if (monitor_running_.load()) return false;
    if (monitor_thread_.joinable()) monitor_thread_.join();
    on_expire_ = std::move(on_expire);
    last_kick_ = std::chrono::steady_clock::now();
    monitor_running_.store(true);
    monitor_thread_ = std::thread([this]() {
        while (monitor_running_.load(std::memory_order_acquire)) {
            std::unique_lock<std::mutex> lk(mtx_);
            const auto sleep_dur = std::max(std::chrono::milliseconds(5), timeout_ / 4);
            cv_.wait_for(lk, sleep_dur, [this] { return !monitor_running_.load(std::memory_order_acquire); });
            if (!monitor_running_.load(std::memory_order_acquire)) break;
            if ((std::chrono::steady_clock::now() - last_kick_) > timeout_) {
                auto cb = on_expire_;
                lk.unlock();
                if (cb) cb();
                break;
            }
        }
    });
    return true;
}

void Watchdog::stop_monitor() {
    {
        std::lock_guard<std::mutex> lock(mtx_);
        monitor_running_.store(false);
    }
    cv_.notify_all();
    if (monitor_thread_.joinable()) {
        monitor_thread_.join();
    }
}

} // namespace actuard
