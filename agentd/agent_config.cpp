// agent_config.cpp — Zero-dependency YAML subset parser for AgentConfig
// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "agent_config.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace agentd {

namespace {

std::string trim(const std::string& s) {
    std::size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    std::size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string strip_inline_comment(const std::string& line) {
    bool in_sq = false;
    bool in_dq = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '\'' && !in_dq) in_sq = !in_sq;
        else if (c == '"' && !in_sq) in_dq = !in_dq;
        else if (c == '#' && !in_sq && !in_dq) {
            if (i == 0 || std::isspace(static_cast<unsigned char>(line[i - 1]))) {
                return line.substr(0, i);
            }
        }
    }
    return line;
}

std::string unquote(std::string v) {
    v = trim(v);
    if (v.size() >= 2 &&
        ((v.front() == '"' && v.back() == '"') ||
         (v.front() == '\'' && v.back() == '\''))) {
        return v.substr(1, v.size() - 2);
    }
    return v;
}

bool parse_bool(const std::string& v, bool def_val = false) {
    const std::string s = unquote(v);
    if (s == "true" || s == "True" || s == "1" || s == "yes") return true;
    if (s == "false" || s == "False" || s == "0" || s == "no") return false;
    return def_val;
}

bool parse_autonomy(const std::string& v, int& out) {
    const std::string s = unquote(v);
    if (s == "L0" || s == "0") { out = 0; return true; }
    if (s == "L1" || s == "1") { out = 1; return true; }
    if (s == "L2" || s == "2") { out = 2; return true; }
    if (s == "L3" || s == "3") { out = 3; return true; }
    return false;
}

bool parse_pattern(const std::string& v, AgentPattern& out) {
    const std::string s = unquote(v);
    if (s == "react")        { out = AgentPattern::REACT; return true; }
    if (s == "tool_calling") { out = AgentPattern::TOOL_CALLING; return true; }
    if (s == "supervisor")   { out = AgentPattern::SUPERVISOR; return true; }
    return false;
}

bool split_kv(const std::string& s, std::string& key, std::string& val) {
    const std::size_t pos = s.find(':');
    if (pos == std::string::npos) return false;
    key = trim(s.substr(0, pos));
    val = trim(s.substr(pos + 1));
    return !key.empty();
}

std::string canonical_key(const std::string& p) {
    std::error_code ec;
    auto c = std::filesystem::weakly_canonical(std::filesystem::path(p), ec);
    return ec ? p : c.string();
}

bool load_recursive(const std::string& yaml_text,
                    const std::string& base_dir,
                    std::unordered_set<std::string>& visiting,
                    AgentConfig& out,
                    std::string& error_out) {
    out = AgentConfig{};
    std::istringstream iss(yaml_text);
    std::string raw_line;

    enum class Section { NONE, LLM, SECURITY, BUDGETS, TOOLS, SUB_AGENTS };
    Section sec = Section::NONE;
    bool in_tool_item = false;
    bool in_sub_item = false;

    auto apply_tool_kv = [&](const std::string& k, const std::string& v) {
        if (out.tools.empty()) return;
        auto& t = out.tools.back();
        if (k == "name") t.name = unquote(v);
        else if (k == "domain") t.context.domain = unquote(v);
        else if (k == "summary") t.context.summary = unquote(v);
        else if (k == "priority") t.context.priority = std::atoi(unquote(v).c_str());
        else if (k == "read_only") t.context.read_only = parse_bool(v, true);
        else if (k == "min_autonomy") { (void)parse_autonomy(v, t.security.min_autonomy); }
        else if (k == "requires_approval") t.security.requires_approval = parse_bool(v, false);
        else if (k == "actuard_guarded") t.security.actuard_guarded = parse_bool(v, false);
        else if (k == "min_val") t.security.min_val = std::strtod(unquote(v).c_str(), nullptr);
        else if (k == "max_val") t.security.max_val = std::strtod(unquote(v).c_str(), nullptr);
        else if (k == "max_rate_per_sec") t.security.max_rate_per_sec = std::strtod(unquote(v).c_str(), nullptr);
        else if (k == "description") t.description = unquote(v);
        else if (k == "parameters_schema") t.parameters_json_schema = unquote(v);
    };

    auto apply_sub_kv = [&](const std::string& k, const std::string& v) {
        if (out.sub_agents.empty()) return;
        auto& sa = out.sub_agents.back();
        if (k == "id") sa.id = unquote(v);
        else if (k == "config") sa.config_path = unquote(v);
        else if (k == "description") sa.description = unquote(v);
    };

    int line_no = 0;
    while (std::getline(iss, raw_line)) {
        ++line_no;
        const std::string cleaned = strip_inline_comment(raw_line);
        const std::string t = trim(cleaned);
        if (t.empty()) continue;

        std::size_t indent = 0;
        while (indent < cleaned.size() && cleaned[indent] == ' ') ++indent;

        if (indent == 0) {
            in_tool_item = false;
            in_sub_item = false;
            std::string k, v;
            if (!split_kv(t, k, v)) {
                error_out = "Invalid YAML line " + std::to_string(line_no);
                return false;
            }
            if (v.empty()) {
                if (k == "llm") sec = Section::LLM;
                else if (k == "security") sec = Section::SECURITY;
                else if (k == "budgets") sec = Section::BUDGETS;
                else if (k == "tools") sec = Section::TOOLS;
                else if (k == "sub_agents") sec = Section::SUB_AGENTS;
                else sec = Section::NONE;
                continue;
            }
            sec = Section::NONE;
            if (k == "version") out.version = unquote(v);
            else if (k == "agent_id") out.agent_id = unquote(v);
            else if (k == "pattern") {
                if (!parse_pattern(v, out.pattern)) {
                    error_out = "Unknown agent pattern: " + unquote(v);
                    return false;
                }
            } else if (k == "system_prompt") {
                out.system_prompt = unquote(v);
            }
            continue;
        }

        if (sec == Section::LLM) {
            std::string k, v;
            if (split_kv(t, k, v)) {
                if (k == "server_url") out.llm.server_url = unquote(v);
                else if (k == "model") out.llm.model = unquote(v);
                else if (k == "max_tokens") out.llm.max_tokens = std::atoi(unquote(v).c_str());
                else if (k == "temperature") out.llm.temperature = std::strtod(unquote(v).c_str(), nullptr);
                else if (k == "grammar_file") out.llm.grammar_file = unquote(v);
            }
        } else if (sec == Section::SECURITY) {
            std::string k, v;
            if (split_kv(t, k, v)) {
                if (k == "trust_zone") out.security.trust_zone = unquote(v);
                else if (k == "autonomy_level") {
                    if (!parse_autonomy(v, out.security.autonomy_level)) {
                        error_out = "Invalid autonomy_level: " + unquote(v);
                        return false;
                    }
                } else if (k == "policy_file") out.security.policy_file = unquote(v);
                else if (k == "require_signed_policy") out.security.require_signed_policy = parse_bool(v, false);
                else if (k == "approval_mode") out.security.approval_mode = unquote(v);
                else if (k == "gateway_channel") out.security.gateway_channel = unquote(v);
                else if (k == "actuard_channel") out.security.actuard_channel = unquote(v);
                else if (k == "decision_endpoint") out.security.decision_endpoint = unquote(v);
                else if (k == "drop_privs") out.security.drop_privs = parse_bool(v, false);
            }
        } else if (sec == Section::BUDGETS) {
            std::string k, v;
            if (split_kv(t, k, v)) {
                if (k == "max_steps") out.budgets.max_steps = std::max(1, std::atoi(unquote(v).c_str()));
                else if (k == "deadline_ms") out.budgets.deadline_ms = std::strtoull(unquote(v).c_str(), nullptr, 10);
                else if (k == "context_bytes") {
                    std::size_t cb = static_cast<std::size_t>(std::strtoull(unquote(v).c_str(), nullptr, 10));
                    out.budgets.context_bytes = std::min<std::size_t>(4096, std::max<std::size_t>(256, cb));
                }
            }
        } else if (sec == Section::TOOLS) {
            if (t.rfind("- ", 0) == 0 || t == "-") {
                out.tools.emplace_back();
                in_tool_item = true;
                std::string rest = trim(t.substr(1));
                std::string k, v;
                if (!rest.empty() && split_kv(rest, k, v)) {
                    apply_tool_kv(k, v);
                }
            } else if (in_tool_item) {
                std::string k, v;
                if (split_kv(t, k, v)) {
                    apply_tool_kv(k, v);
                }
            }
        } else if (sec == Section::SUB_AGENTS) {
            if (t.rfind("- ", 0) == 0 || t == "-") {
                out.sub_agents.emplace_back();
                in_sub_item = true;
                std::string rest = trim(t.substr(1));
                std::string k, v;
                if (!rest.empty() && split_kv(rest, k, v)) {
                    apply_sub_kv(k, v);
                }
            } else if (in_sub_item) {
                std::string k, v;
                if (split_kv(t, k, v)) {
                    apply_sub_kv(k, v);
                }
            }
        }
    }

    // Load separate-YAML sub-agents and enforce privilege + budget attenuation
    for (auto& sa : out.sub_agents) {
        if (sa.id.empty() || sa.config_path.empty()) {
            error_out = "sub_agents entry requires both id and config";
            return false;
        }
        std::filesystem::path p(sa.config_path);
        if (p.is_relative() && !base_dir.empty()) {
            p = std::filesystem::path(base_dir) / p;
        }
        const std::string resolved = p.string();
        const std::string ckey = canonical_key(resolved);
        if (visiting.find(ckey) != visiting.end()) {
            error_out = "Circular sub_agent reference detected: " + resolved;
            return false;
        }

        std::ifstream ifs(resolved);
        if (!ifs.is_open()) {
            error_out = "Failed to open sub_agent config: " + resolved;
            return false;
        }
        std::ostringstream buf;
        buf << ifs.rdbuf();

        auto child = std::make_shared<AgentConfig>();
        visiting.insert(ckey);
        const std::string child_base = p.parent_path().string();
        const bool ok = load_recursive(buf.str(), child_base, visiting, *child, error_out);
        visiting.erase(ckey);
        if (!ok) {
            return false;
        }

        // Fail-closed attenuation: child can never exceed parent autonomy or budgets
        child->security.autonomy_level = std::min(out.security.autonomy_level,
                                                  child->security.autonomy_level);
        child->budgets.max_steps = std::min(out.budgets.max_steps, child->budgets.max_steps);
        if (out.budgets.deadline_ms > 0) {
            if (child->budgets.deadline_ms == 0 || child->budgets.deadline_ms > out.budgets.deadline_ms) {
                child->budgets.deadline_ms = out.budgets.deadline_ms;
            }
        }
        sa.config_path = resolved;
        sa.loaded = std::move(child);
    }

    return true;
}

} // namespace

std::string to_string(AgentPattern p) {
    switch (p) {
        case AgentPattern::REACT: return "react";
        case AgentPattern::TOOL_CALLING: return "tool_calling";
        case AgentPattern::SUPERVISOR: return "supervisor";
    }
    return "react";
}

bool AgentConfig::load_from_file(const std::string& path, AgentConfig& out, std::string& error_out) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        error_out = "Cannot open agent config: " + path;
        return false;
    }
    std::ostringstream buf;
    buf << ifs.rdbuf();
    std::filesystem::path p(path);
    std::unordered_set<std::string> visiting;
    visiting.insert(canonical_key(path));
    return load_recursive(buf.str(), p.parent_path().string(), visiting, out, error_out);
}

bool AgentConfig::load_from_string(const std::string& yaml_text,
                                   const std::string& base_dir,
                                   AgentConfig& out,
                                   std::string& error_out) {
    std::unordered_set<std::string> visiting;
    return load_recursive(yaml_text, base_dir, visiting, out, error_out);
}

} // namespace agentd
