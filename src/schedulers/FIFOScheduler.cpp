#include "schedulers/FIFOScheduler.h"
#include "core/DebugLog.h"
#include <iostream>
#include <iomanip>
#include <cstring>
#include <cerrno>
#include <sched.h>
#include <unistd.h>

FIFOScheduler::FIFOScheduler()
    : period_ns_(0), current_cycle_(0), initialized_(false) {
    memset(&first_job_arrival_time_, 0, sizeof(first_job_arrival_time_));
}

bool FIFOScheduler::initialize(const SchedulingConfig& config) {
    config_ = config;

    // Convert period to nanoseconds
    period_ns_ = periodToNanoseconds(config_.period_ms);

    // Setup SCHED_FIFO scheduling policy
    if (!setupRealtimeScheduling()) {
        DEBUG_LOG_CERR << "[FIFOScheduler] Failed to setup real-time scheduling" << std::endl;
        return false;
    }

    DEBUG_LOG_COUT << "[FIFOScheduler] Initialized: period=" << config_.period_ms
              << "ms, priority=" << config_.priority
              << ", offset=" << config_.offset_for_phase_ms << "ms" << std::endl;

    return true;
}

uint64_t FIFOScheduler::waitNextCycle(double offset_ms) {
    if (!initialized_) {
        // First cycle: Set current time as T0 (no sleep)
        clock_gettime(CLOCK_MONOTONIC, &first_job_arrival_time_);

        DEBUG_LOG_COUT << "[FIFOScheduler] T0 (immediate start): "
                  << first_job_arrival_time_.tv_sec << "."
                  << std::setfill('0') << std::setw(3)
                  << first_job_arrival_time_.tv_nsec / 1000000 << " sec" << std::endl;

        initialized_ = true;
        current_cycle_ = 1;

        // Convert T0 to microseconds and return
        uint64_t arrival_time_us = static_cast<uint64_t>(first_job_arrival_time_.tv_sec) * 1000000ULL +
                                   static_cast<uint64_t>(first_job_arrival_time_.tv_nsec) / 1000ULL;
        return arrival_time_us;
    }

    // Subsequent cycles: Calculate target time and sleep
    struct timespec target_time = calculateNextCycleTime(0.0);

    // Check for deadline miss
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    uint64_t now_ns = (uint64_t)now.tv_sec * 1000000000ULL + now.tv_nsec;
    uint64_t target_ns = (uint64_t)target_time.tv_sec * 1000000000ULL + target_time.tv_nsec;

    if (now_ns >= target_ns) {
        // Deadline missed - skip to next appropriate cycle
        uint64_t base_ns = (uint64_t)first_job_arrival_time_.tv_sec * 1000000000ULL +
                          first_job_arrival_time_.tv_nsec;
        uint64_t new_cycle = (now_ns - base_ns) / period_ns_ + 1;

        DEBUG_LOG_CERR << "[FIFOScheduler] Deadline miss: cycle " << current_cycle_
                  << " -> " << new_cycle << std::endl;

        current_cycle_ = new_cycle;
        target_time = calculateNextCycleTime(0.0);
    }

    // Sleep until target time (absolute)
    // 이 부분이 남은 주기까지의 sleep 구현 핵심
    int ret = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target_time, nullptr);
    if (ret != 0) {
        DEBUG_LOG_CERR << "[FIFOScheduler] clock_nanosleep failed: " << strerror(ret) << std::endl;
        return 0;  // Return 0 on error
    }

    current_cycle_++;

    // Convert target_time (the actual arrival time) to microseconds
    uint64_t arrival_time_us = static_cast<uint64_t>(target_time.tv_sec) * 1000000ULL +
                               static_cast<uint64_t>(target_time.tv_nsec) / 1000ULL;
    return arrival_time_us;
}

void FIFOScheduler::setDeadline(uint64_t deadline_ns) {
    // FIFO mode doesn't use explicit deadlines
    // Deadline is implicitly period in periodic tasks
}

void FIFOScheduler::setPriority(int priority) {
    config_.priority = priority;
    setupRealtimeScheduling();
}

void FIFOScheduler::setCoreAffinity(int core) {
    // User requested no core pinning, so this is a no-op
    // Left here for interface compatibility
}

bool FIFOScheduler::isRealtimeCapable() const {
    return (geteuid() == 0);  // Need root for SCHED_FIFO
}

uint64_t FIFOScheduler::getCurrentCycle() const {
    return current_cycle_;
}

bool FIFOScheduler::setupRealtimeScheduling() {
    struct sched_param param;
    param.sched_priority = config_.priority;

    if (sched_setscheduler(0, SCHED_FIFO, &param) == -1) {
        DEBUG_LOG_CERR << "[FIFOScheduler] sched_setscheduler failed: " << strerror(errno) << std::endl;
        DEBUG_LOG_CERR << "[FIFOScheduler] Note: SCHED_FIFO requires root privileges" << std::endl;
        return false;
    }

    return true;
}

struct timespec FIFOScheduler::calculateNextCycleTime(double offset_ms) {
    // Calculate target_time = first_job_arrival_time + current_cycle * period_ns
    uint64_t base_ns = (uint64_t)first_job_arrival_time_.tv_sec * 1000000000ULL +
                      first_job_arrival_time_.tv_nsec;
    uint64_t target_ns = base_ns + current_cycle_ * period_ns_;

    struct timespec result;
    result.tv_sec = target_ns / 1000000000ULL;
    result.tv_nsec = target_ns % 1000000000ULL;

    return result;
}

struct timespec FIFOScheduler::alignToHyperPeriod(const struct timespec& current_time,
                                                    double offset_ms) {
    // Convert current time to nanoseconds
    uint64_t now_ns = (uint64_t)current_time.tv_sec * 1000000000ULL +
                     current_time.tv_nsec;

    // Ceiling division to next hyper-period boundary
    uint64_t hyper_period_ns = (uint64_t)config_.hyper_period_ms * 1000000ULL;
    uint64_t T0_ns = ((now_ns + hyper_period_ns - 1) / hyper_period_ns) * hyper_period_ns;

    // Apply phase offset (convert ms to ns)
    T0_ns += (uint64_t)(offset_ms * 1000000.0);

    // Convert back to timespec
    struct timespec result;
    result.tv_sec = T0_ns / 1000000000ULL;
    result.tv_nsec = T0_ns % 1000000000ULL;

    return result;
}

uint64_t FIFOScheduler::periodToNanoseconds(int period_ms) const {
    return (uint64_t)period_ms * 1000000ULL;
}

