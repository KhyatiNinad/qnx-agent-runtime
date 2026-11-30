// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "circuit_breakers.h"
#include "kill_switch.h"
#include "mode_ladder.h"
#include "monitors.h"
#include "ood_detector.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <thread>

namespace {

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::cerr << "FAIL [" << __FILE__ << ":" << __LINE__ << "]: " #cond "\n";    \
            std::exit(1);                                                                \
        }                                                                                \
    } while (0)

void test_mode_ladder() {
    runtime_assurance::ModeLadder ladder;
    CHECK(ladder.current() == runtime_assurance::AssuranceMode::NOMINAL);
    CHECK(ladder.transition_count() == 0);

    // Monotonic escalation
    CHECK(ladder.escalate(runtime_assurance::AssuranceMode::GUARDED, "latency warning"));
    CHECK(ladder.current() == runtime_assurance::AssuranceMode::GUARDED);

    // Cannot de-escalate or repeat same level via escalate()
    CHECK(!ladder.escalate(runtime_assurance::AssuranceMode::GUARDED, "same"));
    CHECK(!ladder.escalate(runtime_assurance::AssuranceMode::NOMINAL, "down"));
    CHECK(ladder.current() == runtime_assurance::AssuranceMode::GUARDED);

    CHECK(ladder.escalate(runtime_assurance::AssuranceMode::DEGRADED, "ood spike"));
    CHECK(ladder.escalate(runtime_assurance::AssuranceMode::SAFE_STOP, "kill switch"));
    CHECK(ladder.current() == runtime_assurance::AssuranceMode::SAFE_STOP);
    CHECK(ladder.transition_count() == 3);

    // Operator reset validation
    CHECK(!ladder.operator_reset("", "cleared"));
    CHECK(!ladder.operator_reset("op-1", ""));
    CHECK(ladder.operator_reset("op-1", "verified safe"));
    CHECK(ladder.current() == runtime_assurance::AssuranceMode::NOMINAL);
    CHECK(ladder.last_operator() == "op-1");

    std::cout << "[PASS] test_mode_ladder\n";
}

void test_safety_monitors() {
    runtime_assurance::SafetyMonitors monitors({50.0, 80.0, 256.0});

    auto ok_res = monitors.check({12.0, 40.0, 128.0});
    CHECK(ok_res.ok);
    CHECK(ok_res.breached_metric.empty());

    auto lat_res = monitors.check({55.5, 40.0, 128.0});
    CHECK(!lat_res.ok);
    CHECK(lat_res.breached_metric == "latency_ms");
    CHECK(lat_res.value == 55.5);

    auto cpu_res = monitors.check({10.0, 91.2, 128.0});
    CHECK(!cpu_res.ok);
    CHECK(cpu_res.breached_metric == "cpu_percent");

    auto mem_res = monitors.check({10.0, 40.0, 300.0});
    CHECK(!mem_res.ok);
    CHECK(mem_res.breached_metric == "memory_mb");

    std::cout << "[PASS] test_safety_monitors\n";
}

void test_ood_detector() {
    runtime_assurance::OodDetector detector({10.0, 50.0, 100.0}, {2.0, 5.0, 10.0}, 3.5, 3.0);

    // In-distribution sample (z = {0.5, 0.4, 0.5}, l2 ~ 0.81)
    auto in_res = detector.evaluate({11.0, 52.0, 105.0});
    CHECK(!in_res.is_ood);
    CHECK(in_res.max_z_score < 1.0);

    // Out-of-distribution sample (z0 = 5.0 > 3.0)
    auto ood_res = detector.evaluate({20.0, 50.0, 100.0});
    CHECK(ood_res.is_ood);
    CHECK(ood_res.max_z_score >= 4.9);

    // Dimension mismatch should flag OOD
    auto mismatch_res = detector.evaluate({10.0, 50.0});
    CHECK(mismatch_res.is_ood);

    std::cout << "[PASS] test_ood_detector\n";
}

void test_kill_switch() {
    runtime_assurance::KillSwitch ks;
    CHECK(!ks.is_engaged());

    CHECK(!ks.engage(""));
    CHECK(ks.engage("emergency stop", "software"));
    CHECK(ks.is_engaged());
    CHECK(ks.reason() == "emergency stop");
    CHECK(ks.source() == "software");

    // Second engage returns false (already engaged) and preserves first reason
    CHECK(!ks.engage("second reason", "hardware"));
    CHECK(ks.reason() == "emergency stop");

    // Reset requires operator_id and reason
    CHECK(!ks.reset("", "cleared"));
    CHECK(!ks.reset("op-1", ""));
    CHECK(ks.reset("op-1", "inspected hardware"));
    CHECK(!ks.is_engaged());

    std::cout << "[PASS] test_kill_switch\n";
}

void test_circuit_breakers() {
    // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
    runtime_assurance::CircuitBreakers breakers({2, std::chrono::milliseconds(40)});

    CHECK(breakers.state("tool_a") == runtime_assurance::BreakerState::CLOSED);
    CHECK(breakers.allow_request("tool_a"));

    breakers.record_failure("tool_a");
    CHECK(breakers.state("tool_a") == runtime_assurance::BreakerState::CLOSED);

    breakers.record_failure("tool_a");
    CHECK(breakers.state("tool_a") == runtime_assurance::BreakerState::OPEN);
    CHECK(!breakers.allow_request("tool_a"));

    // Wait past cooldown to transition to HALF_OPEN (single probe only!)
    std::this_thread::sleep_for(std::chrono::milliseconds(55));
    CHECK(breakers.allow_request("tool_a"));
    CHECK(breakers.state("tool_a") == runtime_assurance::BreakerState::HALF_OPEN);
    CHECK(!breakers.allow_request("tool_a")); // Concurrent second probe blocked while first in flight

    // Failure in HALF_OPEN re-opens
    breakers.record_failure("tool_a");
    CHECK(breakers.state("tool_a") == runtime_assurance::BreakerState::OPEN);

    // Wait again and succeed to close
    std::this_thread::sleep_for(std::chrono::milliseconds(55));
    CHECK(breakers.allow_request("tool_a"));
    breakers.record_success("tool_a");
    CHECK(breakers.state("tool_a") == runtime_assurance::BreakerState::CLOSED);

    // Non-existent breaker query does not mutate state map
    CHECK(breakers.state("never_seen") == runtime_assurance::BreakerState::CLOSED);

    std::cout << "[PASS] test_circuit_breakers\n";
}

} // namespace

int main() {
    test_mode_ladder();
    test_safety_monitors();
    test_ood_detector();
    test_kill_switch();
    test_circuit_breakers();
    std::cout << "ALL runtime_assurance UNIT TESTS PASSED\n";
    return 0;
}
