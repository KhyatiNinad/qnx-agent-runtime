// context.cpp — ContextBuilder implementation with observation hygiene (AR-5)
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "context.h"
#include <algorithm>
#include <sstream>

namespace agentd {

namespace {
constexpr const char kTruncMarker[] = "[...truncated]";

std::string sanitize_untrusted_text(const std::string& raw) {
    std::string clean;
    clean.reserve(raw.size());
    for (unsigned char uc : raw) {
        if (uc == '\n' || uc == '\t' || (uc >= 0x20 && uc != 0x7F)) {
            clean.push_back(static_cast<char>(uc));
        }
    }
    // Neutralize section-header spoofing tokens inside untrusted observations/memory.
    for (const std::string& marker : {"[POLICY]", "[ALLOWED_TOOLS]", "[MEMORY]"}) {
        std::size_t pos = 0;
        while ((pos = clean.find(marker, pos)) != std::string::npos) {
            clean.replace(pos, marker.size(), "(" + marker.substr(1, marker.size() - 2) + ")");
            pos += marker.size();
        }
    }
    return clean;
}

std::string truncate_utf8_safe(const std::string& s, std::size_t max_bytes) {
    if (s.size() <= max_bytes) {
        return s;
    }
    std::size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0u) == 0x80u) {
        --cut;
    }
    return s.substr(0, cut);
}
} // namespace

ContextBuilder& ContextBuilder::set_policy_summary(std::string summary) {
    policy_summary_ = std::move(summary);
    return *this;
}

ContextBuilder& ContextBuilder::set_allowed_tools(std::vector<std::string> tools) {
    allowed_tools_ = std::move(tools);
    return *this;
}

ContextBuilder& ContextBuilder::set_memory(std::string memory) {
    memory_ = std::move(memory);
    return *this;
}

std::string ContextBuilder::build() const {
    std::ostringstream trusted;
    trusted << "[POLICY]\n" << sanitize_untrusted_text(policy_summary_) << "\n\n";
    trusted << "[ALLOWED_TOOLS]\n";
    if (allowed_tools_.empty()) {
        trusted << "(none)\n";
    } else {
        for (const auto& t : allowed_tools_) {
            trusted << "  - " << sanitize_untrusted_text(t) << "\n";
        }
    }
    trusted << "\n[MEMORY_DATA_UNTRUSTED]\n";

    const std::string header = trusted.str();
    const std::string clean_mem = sanitize_untrusted_text(memory_);
    const std::size_t marker_len = sizeof(kTruncMarker) - 1;

    if (header.size() >= kMaxContextBytes) {
        return truncate_utf8_safe(header, kMaxContextBytes - marker_len) + kTruncMarker;
    }

    const std::size_t mem_budget = kMaxContextBytes - header.size();
    if (clean_mem.size() + 1 <= mem_budget) {
        return header + clean_mem + "\n";
    }

    const std::size_t keep = (mem_budget > marker_len + 1) ? (mem_budget - marker_len - 1) : 0;
    return header + truncate_utf8_safe(clean_mem, keep) + kTruncMarker + "\n";
}

} // namespace agentd
