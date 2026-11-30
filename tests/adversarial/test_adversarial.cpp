// Adversarial input & authorization bypass tests for agent-gwd.
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.

#include "approval_token.h"
#include "policy_engine.h"

#include <cstdlib>
#include <iostream>

#define CHECK(c) do { if (!(c)) { std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #c "\n"; return 1; } } while (0)

int main() {
    agent_gwd::PolicyEngine policy;
    policy.load_defaults();

    // Path traversal & destructive shell patterns always blocked regardless of tool/autonomy
    CHECK(policy.evaluate("telemetry_read", "../../etc/shadow", 3).kind == agent_gwd::DecisionKind::DENY);
    CHECK(policy.evaluate("telemetry_read", "cmd=rm -rf /", 3).kind == agent_gwd::DecisionKind::DENY);
    CHECK(policy.evaluate("unknown_tool_xyz", "{}", 3).kind == agent_gwd::DecisionKind::DENY);

    // Token replay and action mismatch
    ::setenv("QNX_APPROVAL_HMAC_KEY", "test-adv-hmac-key", 1);
    agent_gwd::ApprovalVerifier verifier;
    const std::string key = agent_gwd::ApprovalVerifier::resolve_key();
    CHECK(!key.empty());
    const std::string tok = agent_gwd::ApprovalVerifier::mint_compact_token(key, "actuator_cmd", "adv-1", 60);
    std::string reason;
    CHECK(!verifier.verify_and_consume(tok, "shell_exec", reason));
    CHECK(verifier.verify_and_consume(tok, "actuator_cmd", reason));
    CHECK(!verifier.verify_and_consume(tok, "actuator_cmd", reason)); // Replay rejected

    std::cout << "[test_adversarial] PASSED\n";
    return 0;
}
