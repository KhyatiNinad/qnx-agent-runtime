// safe_stop.h — Global safe-stop flag and coordination
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>

namespace agentd {

/// Process-wide safe-stop signal (AR-9, SF-4).
/// Any component can call SafeStop::invoke(reason) to trigger an orderly shutdown.
/// All threads waiting in wait_for_stop() are unblocked immediately.
class SafeStop {
public:
    /// Atomically set the flag, log the reason, and wake all waiters.
    static void invoke(const std::string& reason);

    /// True if invoke() has been called.
    static bool is_triggered() noexcept;

    /// Return the reason string from the first invoke() call.
    /// Empty string if not yet triggered.
    static std::string get_reason();

    /// Block the calling thread until invoke() is called.
    static void wait_for_stop();

private:
    static std::atomic<bool> triggered_;
    static std::string       reason_;
    static std::mutex        mu_;
    static std::condition_variable cv_;
};

} // namespace agentd
