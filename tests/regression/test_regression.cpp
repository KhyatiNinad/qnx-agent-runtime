// Regression suite for telemetry anomaly detector & policy rule invariants.
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.

#include "decision_bridge.h"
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

    // Decision endpoint bridge must fail-closed on unreachable / CRLF endpoints
    const auto dbr_unreach = agent_gwd::query_decision_endpoint("http://127.0.0.1:1/v1/decisions", "shell_exec", "rm -rf /", 200);
    CHECK(!dbr_unreach.allow);
    const auto dbr_crlf = agent_gwd::query_decision_endpoint("http://127.0.0.1:8081/v1\r\nX-Bad: 1", "telemetry_read", "{}", 200);
    CHECK(!dbr_crlf.allow && dbr_crlf.reason == "DECISION_ENDPOINT_INVALID_URL");

    std::cout << "[test_regression] PASSED\n";
    return 0;
}
