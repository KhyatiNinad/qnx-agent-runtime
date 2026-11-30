// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <mutex>
#include <string>
#include <vector>

namespace agent_gwd {

enum class DecisionKind {
    ALLOW,
    DENY,
    REQUIRE_APPROVAL
};

std::string to_string(DecisionKind kind);

struct Decision {
    DecisionKind kind;
    std::string reason;
};

struct PolicyRule {
    std::string tool_name;
    DecisionKind decision;
    int min_autonomy_level{0};
    std::string reason;
};

class PolicyEngine {
public:
    // GW-3: Default-empty (deny-all) until a valid policy bundle is loaded.
    PolicyEngine() = default;

    bool load_from_file(const std::string& path);
    void load_defaults(); // Explicit demo helper only
    void add_rule(const PolicyRule& rule);

    Decision evaluate(const std::string& tool_name,
                      const std::string& args_summary,
                      int autonomy_level) const;

    std::size_t rule_count() const;

private:
    mutable std::mutex mtx_;
    std::vector<PolicyRule> rules_;
};

} // namespace agent_gwd
