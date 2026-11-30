// session.cpp — AgentSession implementation
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "session.h"
#include <iostream>
#include <stdexcept>

namespace agentd {

const char* state_name(SessionState s) noexcept {
    switch (s) {
        case SessionState::IDLE:         return "IDLE";
        case SessionState::PLAN:         return "PLAN";
        case SessionState::TOOL_REQUEST: return "TOOL_REQUEST";
        case SessionState::WAIT_GATEWAY: return "WAIT_GATEWAY";
        case SessionState::OBSERVE:      return "OBSERVE";
        case SessionState::SAFE_STOP:    return "SAFE_STOP";
    }
    return "UNKNOWN";
}

AgentSession::AgentSession(std::string session_id, int max_steps, uint64_t deadline_ms)
    : session_id_(std::move(session_id))
    , max_steps_(max_steps > 0 ? max_steps : 1)
    , deadline_ms_(deadline_ms)
{}

void AgentSession::start() {
    std::lock_guard<std::mutex> lock(mtx_);
    if (state_ != SessionState::IDLE) {
        throw std::logic_error("AgentSession::start() called in non-IDLE state");
    }
    // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
    start_time_ = std::chrono::steady_clock::now();
    state_ = SessionState::PLAN;
    std::cout << "[agentd][session=" << session_id_ << "] started, state=PLAN\n";
}

bool AgentSession::step() {
    std::lock_guard<std::mutex> lock(mtx_);
    if (state_ == SessionState::IDLE || state_ == SessionState::SAFE_STOP) {
        return false;
    }

    if (is_deadline_exceeded_unlocked()) {
        stop_reason_ = "deadline_exceeded";
        state_ = SessionState::SAFE_STOP;
        return false;
    }

    if (current_step_ >= max_steps_) {
        stop_reason_ = "max_steps";
        state_ = SessionState::SAFE_STOP;
        return false;
    }

    switch (state_) {
        case SessionState::PLAN:
            state_ = SessionState::TOOL_REQUEST;
            break;
        case SessionState::TOOL_REQUEST:
            state_ = SessionState::WAIT_GATEWAY;
            break;
        case SessionState::WAIT_GATEWAY:
            state_ = SessionState::OBSERVE;
            break;
        case SessionState::OBSERVE:
            ++current_step_;
            state_ = SessionState::PLAN;
            break;
        default:
            stop_reason_ = "unexpected_state";
            state_ = SessionState::SAFE_STOP;
            return false;
    }

    std::cout << "[agentd][session=" << session_id_
              << "] step=" << current_step_
              << " state=" << state_name(state_) << "\n";
    return (state_ != SessionState::SAFE_STOP);
}

void AgentSession::safe_stop(const std::string& reason) {
    std::lock_guard<std::mutex> lock(mtx_);
    if (state_ == SessionState::SAFE_STOP) {
        return; // Preserve initial safe-stop reason
    }
    stop_reason_ = reason;
    state_ = SessionState::SAFE_STOP;
    std::cout << "[agentd][session=" << session_id_
              << "] SAFE_STOP reason=" << reason << "\n";
}

bool AgentSession::is_deadline_exceeded_unlocked() const {
    if (state_ == SessionState::IDLE || deadline_ms_ == 0) {
        return false;
    }
    // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                       now - start_time_).count();
    return elapsed >= 0 && static_cast<uint64_t>(elapsed) >= deadline_ms_;
}

bool AgentSession::is_deadline_exceeded() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return is_deadline_exceeded_unlocked();
}

int AgentSession::current_step() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return current_step_;
}

SessionState AgentSession::state() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return state_;
}

std::string AgentSession::stop_reason() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return stop_reason_;
}

} // namespace agentd
