// Fault-injection & adversarial fuzz tests for qnx-agent-runtime.
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.

#include "audit_logger.h"
#include "approval_token.h"
#include "policy_engine.h"
#include "tool_broker.h"
#include "checker.h"
#include "mode_machine.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>

int main() {
    std::cout << "[test_fuzz_faults] Running fault-injection & adversarial fuzz suite...\n";

    // 1. Malformed YAML policy must fail closed cleanly with 0 crash and 0 rules
    {
        const std::string bad_yaml = "/tmp/test_bad_policy.yaml";
        {
            std::ofstream ofs(bad_yaml);
            ofs << "rules:\n  - tool: \"\";;\n    min_level: INVALID_LEVEL\n    decision: ALLOW_ALL\n";
        }
        agent_gwd::PolicyEngine eng;
        assert(!eng.load_from_file(bad_yaml));
        assert(eng.rule_count() == 0);
        std::remove(bad_yaml.c_str());
    }

    // 2. Bounded audit log rotation across .1/.2/.3 while preserving contiguous sequence numbers
    {
        namespace fs = std::filesystem;
        const std::string base = "/tmp/test_rot_audit.jsonl";
        for (const char* suf : {"", ".1", ".2", ".3"}) {
            std::error_code ec;
            fs::remove(std::string(base) + suf, ec);
        }
        {
            agent_gwd::AuditLogger logger(base, /*max_file_bytes=*/512, /*max_rotated_files=*/3);
            for (int i = 0; i < 20; ++i) {
                const auto e = logger.record("telemetry_read", "step=" + std::to_string(i), 1,
                                             {agent_gwd::DecisionKind::ALLOW, "OK"});
                assert(e.seq == static_cast<std::uint64_t>(i + 1));
            }
            assert(logger.verify_chain());
        }
        assert(fs::exists(base));
        assert(fs::exists(base + ".1"));
        assert(!fs::exists(base + ".4"));
        // Verify disk resume picks up seq 21 seamlessly after rotation
        {
            agent_gwd::AuditLogger resumed(base, 512, 3);
            const auto next = resumed.record("telemetry_read", "resumed", 1,
                                             {agent_gwd::DecisionKind::ALLOW, "OK"});
            assert(next.seq == 21);
        }
        for (const char* suf : {"", ".1", ".2", ".3"}) {
            std::error_code ec;
            fs::remove(std::string(base) + suf, ec);
        }
    }

    // 3. Adversarial malformed HMAC approval tokens & NaN actuation bounds
    {
        agent_gwd::ApprovalVerifier v;
        std::string reason;
        for (const char* bad : {"", "v1|", "v1|a|n|badexp|00", "qak-l3-!@#$.deadbeef", "v1|*|nonce|9999999999|00"}) {
            assert(!v.verify_and_consume(bad, "actuator_cmd", reason));
        }
        actuard::ActuationChecker chk({-5.0, 5.0, 20.0});
        const auto now = std::chrono::steady_clock::now();
        assert(!chk.check(std::numeric_limits<double>::quiet_NaN(), now).ok);
        assert(!chk.check(std::numeric_limits<double>::infinity(), now).ok);
    }

    std::cout << "[test_fuzz_faults] ALL FAULT-INJECTION & FUZZ CHECKS PASSED\n";
    return 0;
}
