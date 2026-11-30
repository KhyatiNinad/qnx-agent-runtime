// heartbeat.h — Heartbeat watchdog thread
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

namespace agentd {

/// Lightweight watchdog. The main loop calls beat() every iteration.
/// If miss_threshold consecutive intervals elapse without a beat, on_miss is fired.
class Heartbeat {
public:
    using MissCallback = std::function<void()>;

    Heartbeat() = default;
    ~Heartbeat();

    /// on_miss is invoked on the monitor thread (must be thread-safe).
    // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
    bool start(uint64_t interval_ms, int miss_threshold, MissCallback on_miss);

    void beat();
    void stop();

    bool is_running() const noexcept { return running_.load(); }

private:
    void monitor_loop(uint64_t interval_ms, int miss_threshold);

    mutable std::mutex mtx_;
    std::condition_variable cv_;
    std::thread      monitor_thread_;
    std::atomic<int> beat_counter_{0};
    std::atomic<bool> running_{false};
    MissCallback     on_miss_;
};

} // namespace agentd
