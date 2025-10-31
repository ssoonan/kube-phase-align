#include "MockScheduler.h"
#include <thread>
#include <chrono>

MockScheduler::MockScheduler() : initialized_(false), current_cycle_(0) {}

bool MockScheduler::initialize(const SchedulingConfig& config) {
    config_ = config;
    initialized_ = true;
    current_cycle_ = 0;
    return true;
}

bool MockScheduler::waitNextCycle(double offset_ms) {
    if (!initialized_) {
        return false;
    }

    // Simulate periodic wait with a short sleep for testing
    std::this_thread::sleep_for(std::chrono::milliseconds(1));

    current_cycle_++;
    return true;
}

void MockScheduler::setDeadline(uint64_t deadline_ns) {
    // Mock implementation - just store the value
    deadline_ns_ = deadline_ns;
}

void MockScheduler::setPriority(int priority) {
    // Mock implementation - just store the value
    priority_ = priority;
}

void MockScheduler::setCoreAffinity(int core) {
    // Mock implementation - just store the value
    core_ = core;
}

bool MockScheduler::isRealtimeCapable() const {
    // Mock always returns false for testing
    return false;
}

uint64_t MockScheduler::getCurrentCycle() const {
    return current_cycle_;
}