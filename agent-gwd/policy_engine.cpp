// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "policy_engine.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace agent_gwd {

namespace {

std::string trim(const std::string& s) {
    auto begin = std::find_if_not(s.begin(), s.end(), [](unsigned char c) { return std::isspace(c); });
    auto end = std::find_if_not(s.rbegin(), s.rend(), [](unsigned char c) { return std::isspace(c); }).base();
    if (begin >= end) {
        return "";
    }
    return std::string(begin, end);
}

std::string unquote(const std::string& s) {
    std::string t = trim(s);
    if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\''))) {
        return t.substr(1, t.size() - 2);
    }
    return t;
}

bool parse_decision(const std::string& token, DecisionKind& out) {
    if (token == "ALLOW" || token == "allow") {
        out = DecisionKind::ALLOW;
        return true;
    }
    if (token == "DENY" || token == "deny") {
        out = DecisionKind::DENY;
        return true;
    }
    if (token == "REQUIRE_APPROVAL" || token == "require_approval") {
        out = DecisionKind::REQUIRE_APPROVAL;
        return true;
    }
    return false;
}

bool parse_strict_int(const std::string& s, int& out) {
    const std::string t = trim(s);
    if (t.empty()) return false;
    char* end = nullptr;
    errno = 0;
    const long v = std::strtol(t.c_str(), &end, 10);
    if (end == t.c_str() || *end != '\0' || errno == ERANGE) {
        return false;
    }
    out = static_cast<int>(v);
    return true;
}

bool has_suspicious_args(const std::string& args) {
    if (args.find("../") != std::string::npos ||
        args.find("..\\") != std::string::npos ||
        args.find("/..") != std::string::npos ||
        args == "..") {
        return true;
    }
    if (args.find("rm -rf") != std::string::npos ||
        args.find("rm -fr") != std::string::npos ||
        args.find("/etc/shadow") != std::string::npos) {
        return true;
    }
    return false;
}

} // namespace

std::string to_string(DecisionKind kind) {
    switch (kind) {
        case DecisionKind::ALLOW:
            return "ALLOW";
        case DecisionKind::DENY:
            return "DENY";
        case DecisionKind::REQUIRE_APPROVAL:
            return "REQUIRE_APPROVAL";
    }
    return "DENY";
}

void PolicyEngine::load_defaults() {
    std::lock_guard<std::mutex> lock(mtx_);
    rules_.clear();
    rules_.push_back({"telemetry_read", DecisionKind::ALLOW, 0, "Read-only telemetry allowed"});
    rules_.push_back({"shell_exec", DecisionKind::DENY, 99, "Arbitrary shell execution prohibited by policy"});
    rules_.push_back({"actuator_cmd", DecisionKind::REQUIRE_APPROVAL, 2, "Actuator commands require operator approval"});
}

void PolicyEngine::add_rule(const PolicyRule& rule) {
    std::lock_guard<std::mutex> lock(mtx_);
    rules_.push_back(rule);
}

std::size_t PolicyEngine::rule_count() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return rules_.size();
}

bool PolicyEngine::load_from_file(const std::string& path) {
    std::ifstream in(path);
    if (!in.is_open()) {
        return false;
    }

    std::vector<std::string> raw_lines;
    std::string line;
    bool looks_like_yaml = false;
    while (std::getline(in, line)) {
        const std::string cleaned = trim(line);
        if (cleaned.empty() || cleaned[0] == '#') {
            continue;
        }
        if (cleaned.rfind("version:", 0) == 0 || cleaned == "rules:" || cleaned.rfind("- tool:", 0) == 0) {
            looks_like_yaml = true;
        }
        raw_lines.push_back(line);
    }

    if (raw_lines.empty()) {
        return false;
    }

    std::vector<PolicyRule> loaded;
    if (looks_like_yaml) {
        bool in_rules = false;
        PolicyRule current{};
        bool has_current = false;
        bool current_has_decision = false;

        auto flush_current = [&]() -> bool {
            if (!has_current) return true;
            if (current.tool_name.empty() || !current_has_decision) {
                return false;
            }
            loaded.push_back(current);
            current = PolicyRule{};
            has_current = false;
            current_has_decision = false;
            return true;
        };

        for (const std::string& raw : raw_lines) {
            const std::string c = trim(raw);
            if (c == "rules:") {
                in_rules = true;
                continue;
            }
            if (!in_rules) {
                continue;
            }
            if (c.rfind("- ", 0) == 0) {
                if (!flush_current()) {
                    return false;
                }
                has_current = true;
                const std::string rest = trim(c.substr(2));
                const auto colon = rest.find(':');
                if (colon == std::string::npos) return false;
                const std::string key = trim(rest.substr(0, colon));
                const std::string val = unquote(rest.substr(colon + 1));
                if (key == "tool" || key == "tool_name") {
                    current.tool_name = val;
                } else {
                    return false;
                }
                continue;
            }
            if (!has_current) {
                return false; // Unexpected non-list key inside rules
            }
            const auto colon = c.find(':');
            if (colon == std::string::npos) return false;
            const std::string key = trim(c.substr(0, colon));
            const std::string val = unquote(c.substr(colon + 1));
            if (key == "action" || key == "decision") {
                if (!parse_decision(val, current.decision)) return false;
                current_has_decision = true;
            } else if (key == "min_autonomy" || key == "min_autonomy_level") {
                if (!parse_strict_int(val, current.min_autonomy_level)) return false;
            } else if (key == "reason") {
                current.reason = val;
            } else if (key == "constraints" || key == "rate_limit" || key == "description") {
                // Allowed metadata keys inside rule block
            }
        }
        if (!flush_current()) {
            return false;
        }
    } else {
        for (const std::string& raw : raw_lines) {
            const std::string cleaned = trim(raw);
            std::stringstream ss(cleaned);
            std::string tool, dec_str, level_str, reason;
            if (!std::getline(ss, tool, '|') ||
                !std::getline(ss, dec_str, '|') ||
                !std::getline(ss, level_str, '|')) {
                return false; // Fail closed on any malformed rule line
            }
            std::getline(ss, reason);

            const std::string clean_tool = trim(tool);
            DecisionKind kind = DecisionKind::DENY;
            int min_level = 0;
            if (clean_tool.empty() ||
                !parse_decision(trim(dec_str), kind) ||
                !parse_strict_int(level_str, min_level)) {
                return false;
            }
            loaded.push_back({clean_tool, kind, min_level, trim(reason)});
        }
    }

    if (loaded.empty()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mtx_);
    rules_ = std::move(loaded);
    return true;
}

Decision PolicyEngine::evaluate(const std::string& tool_name,
                                const std::string& args_summary,
                                int autonomy_level) const {
    if (tool_name.empty()) {
        return {DecisionKind::DENY, "Empty tool name"};
    }
    if (has_suspicious_args(args_summary)) {
        return {DecisionKind::DENY, "Suspicious argument pattern detected"};
    }

    std::lock_guard<std::mutex> lock(mtx_);

    // GW-2 precedence: 1. Explicit DENY > 2. REQUIRE_APPROVAL / ALLOW > 3. Implicit DENY.
    for (const auto& rule : rules_) {
        if (rule.tool_name == tool_name && rule.decision == DecisionKind::DENY) {
            return {DecisionKind::DENY, rule.reason};
        }
    }

    for (const auto& rule : rules_) {
        if (rule.tool_name == tool_name) {
            if (autonomy_level < rule.min_autonomy_level) {
                return {DecisionKind::DENY,
                        "Autonomy level " + std::to_string(autonomy_level) +
                        " below required " + std::to_string(rule.min_autonomy_level) +
                        ": " + rule.reason};
            }
            return {rule.decision, rule.reason};
        }
    }

    return {DecisionKind::DENY, "Default-deny: no policy rule for tool '" + tool_name + "'"};
}

} // namespace agent_gwd
