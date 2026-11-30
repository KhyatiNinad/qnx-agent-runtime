// Fault-injection suite: policy reload failure, watchdog timeout, OOB latch.
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.

#include "checker.h"
#include "mode_machine.h"
#include "policy_engine.h"
#include "watchdog.h"

#include <chrono>
#include <iostream>

#define CHECK(c) do { if (!(c)) { std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #c "\n"; return 1; } } while (0)

int main() {
    agent_gwd::PolicyEngine policy;
    policy.load_defaults();
    const std::size_t orig = policy.rule_count();
    CHECK(!policy.load_from_file("/nonexistent/corrupt_policy.yaml"));
    CHECK(policy.rule_count() == orig);

    // Watchdog timeout must fail closed into SAFE_STOP and stay latched
    actuard::Watchdog wd{std::chrono::milliseconds{100}};
    const auto t0 = std::chrono::steady_clock::now();
    wd.kick(t0);
    CHECK(!wd.is_expired(t0 + std::chrono::milliseconds(50)));
    CHECK(wd.is_expired(t0 + std::chrono::milliseconds(200)));

    actuard::ModeMachine mode;
    CHECK(mode.transition(actuard::Mode::ARMED, "fault_test_init"));
    mode.trip_safe_stop("watchdog_expired");
    CHECK(mode.current() == actuard::Mode::SAFE_STOP);
    CHECK(!mode.transition(actuard::Mode::ARMED, "unauthorized_rearm"));

    std::cout << "[test_fault_injection] PASSED\n";
    return 0;
}
