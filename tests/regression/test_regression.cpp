// Regression suite for telemetry anomaly detector & policy rule invariants.
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.

#include "flag_anomaly.h"
#include "policy_engine.h"

#include <iostream>
#include <limits>

#define CHECK(c) do { if (!(c)) { std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #c "\n"; return 1; } } while (0)

int main() {
    const auto nominal = agent_tools::evaluate_telemetry_anomaly(42.0, 0.2, 1.5);
    CHECK(!nominal.anomaly);

    const auto thermal = agent_tools::evaluate_telemetry_anomaly(92.5, 0.2, 1.5);
    CHECK(thermal.anomaly && thermal.reason == "THERMAL_OVER_TEMP");

    const auto nan_case = agent_tools::evaluate_telemetry_anomaly(
        std::numeric_limits<double>::quiet_NaN(), 0.1, 1.0);
    CHECK(nan_case.anomaly && nan_case.reason == "NON_FINITE_SENSOR_SAMPLE");

    agent_gwd::PolicyEngine policy;
    CHECK(policy.evaluate("telemetry_read", "{}", 3).kind == agent_gwd::DecisionKind::DENY);
    policy.load_defaults();
    CHECK(policy.evaluate("telemetry_read", "{}", 0).kind == agent_gwd::DecisionKind::ALLOW);

    std::cout << "[test_regression] PASSED\n";
    return 0;
}
