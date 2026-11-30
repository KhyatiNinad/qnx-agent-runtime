// safe_stop.cpp — SafeStop implementation
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "safe_stop.h"
#include <iostream>

namespace agentd {

// Static member definitions
std::atomic<bool>      SafeStop::triggered_{false};
std::string            SafeStop::reason_;
std::mutex             SafeStop::mu_;
std::condition_variable SafeStop::cv_;

void SafeStop::invoke(const std::string& reason) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (triggered_.load(std::memory_order_relaxed)) {
            return; // already triggered
        }
        reason_ = reason;
        triggered_.store(true, std::memory_order_release);
    }

    std::cout << "[safe_stop] INVOKED reason=\"" << reason << "\"\n";
    cv_.notify_all();
}

bool SafeStop::is_triggered() noexcept {
    return triggered_.load(std::memory_order_acquire);
}

std::string SafeStop::get_reason() {
    std::lock_guard<std::mutex> lk(mu_);
    return reason_;
}

void SafeStop::wait_for_stop() {
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait(lk, [] { return triggered_.load(std::memory_order_acquire); });
}

} // namespace agentd
