// session.h — AgentSession state machine for agentd
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>

namespace agentd {

enum class SessionState {
    IDLE,
    PLAN,
    TOOL_REQUEST,
    WAIT_GATEWAY,
    OBSERVE,
    SAFE_STOP,
};

const char* state_name(SessionState s) noexcept;

class AgentSession {
public:
    explicit AgentSession(std::string session_id,
                          int        max_steps   = 20,
                          uint64_t   deadline_ms = 0);

    void start();
    bool step();
    void safe_stop(const std::string& reason);
    bool is_deadline_exceeded() const;

    const std::string& session_id()   const noexcept { return session_id_; }
    int                current_step() const;
    int                max_steps()    const noexcept { return max_steps_; }
    SessionState       state()        const;
    std::string        stop_reason()  const;

private:
    bool is_deadline_exceeded_unlocked() const;

    mutable std::mutex mtx_;
    std::string  session_id_;
    int          max_steps_;
    int          current_step_{0};
    SessionState state_{SessionState::IDLE};
    uint64_t     deadline_ms_{0};
    std::string  stop_reason_;
    std::chrono::steady_clock::time_point start_time_;
};

} // namespace agentd
