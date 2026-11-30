// heartbeat.cpp — Heartbeat implementation
// Part of qnx-agentic-kit / SP-2 Agent Runtime
// QNX is a registered trademark of BlackBerry Limited. This project is not affiliated with or endorsed by BlackBerry/QNX.
// SPDX-License-Identifier: Apache-2.0

#include "heartbeat.h"
#include <iostream>

namespace agentd {

Heartbeat::~Heartbeat() {
    stop();
}

bool Heartbeat::start(uint64_t interval_ms, int miss_threshold, MissCallback on_miss) {
    if (interval_ms == 0 || miss_threshold <= 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mtx_);
    if (running_.load()) {
        return false;
    }
    if (monitor_thread_.joinable()) {
        monitor_thread_.join();
    }
    on_miss_ = std::move(on_miss);
    running_.store(true);
    beat_counter_.store(0);
    monitor_thread_ = std::thread(&Heartbeat::monitor_loop, this, interval_ms, miss_threshold);
    return true;
}

void Heartbeat::beat() {
    beat_counter_.fetch_add(1, std::memory_order_relaxed);
}

void Heartbeat::stop() {
    {
        std::lock_guard<std::mutex> lock(mtx_);
        running_.store(false);
    }
    cv_.notify_all();
    if (monitor_thread_.joinable()) {
        monitor_thread_.join();
    }
}

void Heartbeat::monitor_loop(uint64_t interval_ms, int miss_threshold) {
    int last_seen = beat_counter_.load(std::memory_order_relaxed);
    int missed    = 0;

    while (running_.load(std::memory_order_acquire)) {
        std::unique_lock<std::mutex> lock(mtx_);
        cv_.wait_for(lock, std::chrono::milliseconds(interval_ms),
                     [this] { return !running_.load(std::memory_order_acquire); });
        if (!running_.load(std::memory_order_acquire)) {
            break;
        }
        lock.unlock();

        int current = beat_counter_.load(std::memory_order_relaxed);
        if (current == last_seen) {
            ++missed;
            std::cerr << "[heartbeat] missed beat #" << missed
                      << " (threshold=" << miss_threshold << ")\n";
            if (missed >= miss_threshold) {
                std::cerr << "[heartbeat] miss threshold reached — firing callback\n";
                if (on_miss_) on_miss_();
                missed = 0;
            }
        } else {
            missed    = 0;
            last_seen = current;
        }
    }
}

} // namespace agentd
