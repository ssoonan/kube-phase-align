#include "schedulers/FIFOScheduler.h"
#include "core/DebugLog.h"
#include <iostream>
#include <iomanip>
#include <cstring>
#include <cerrno>
#include <cmath>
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

uint64_t FIFOScheduler::waitNextCycle() {
    if (!initialized_) {
        // First cycle:
        // - offset < 0: immediate start
        // - offset >= 0: align to absolute grid n*period + offset
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);

        if (config_.offset_for_phase_ms < 0.0) {
            first_job_arrival_time_ = now;

            DEBUG_LOG_COUT << "[FIFOScheduler] T0 (immediate start, offset<0): "
                      << first_job_arrival_time_.tv_sec << "."
                      << std::setfill('0') << std::setw(3)
                      << first_job_arrival_time_.tv_nsec / 1000000 << " sec" << std::endl;
        } else {
            const uint64_t now_ns = static_cast<uint64_t>(now.tv_sec) * 1000000000ULL +
                                    static_cast<uint64_t>(now.tv_nsec);
            const int64_t raw_offset_ns = static_cast<int64_t>(
                std::llround(config_.offset_for_phase_ms * 1000000.0)
            );
            int64_t normalized_offset_ns = raw_offset_ns % static_cast<int64_t>(period_ns_);
            if (normalized_offset_ns < 0) {
                normalized_offset_ns += static_cast<int64_t>(period_ns_);
            }

            const uint64_t phase_ns = static_cast<uint64_t>(normalized_offset_ns);
            uint64_t target_ns = phase_ns;

            if (now_ns > phase_ns) {
                const uint64_t delta = now_ns - phase_ns;
                const uint64_t n = (delta + period_ns_ - 1) / period_ns_;
                target_ns = phase_ns + n * period_ns_;
            }

            struct timespec target_time;
            target_time.tv_sec = target_ns / 1000000000ULL;
            target_time.tv_nsec = target_ns % 1000000000ULL;

            int ret = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target_time, nullptr);
            if (ret != 0) {
                DEBUG_LOG_CERR << "[FIFOScheduler] first-cycle clock_nanosleep failed: "
                          << strerror(ret) << std::endl;
                return 0;
            }

            // Keep periodic base pinned to target to avoid drift accumulation.
            first_job_arrival_time_ = target_time;

            DEBUG_LOG_COUT << "[FIFOScheduler] T0 aligned to n*T+phase: "
                      << first_job_arrival_time_.tv_sec << "."
                      << std::setfill('0') << std::setw(3)
                      << first_job_arrival_time_.tv_nsec / 1000000
                      << " sec (offset=" << config_.offset_for_phase_ms << "ms)" << std::endl;
        }

        initialized_ = true;
        current_cycle_ = 1;

        // Return actual wakeup time for accurate timing analysis.
        struct timespec actual_wakeup;
        clock_gettime(CLOCK_MONOTONIC, &actual_wakeup);
        uint64_t arrival_time_us = static_cast<uint64_t>(actual_wakeup.tv_sec) * 1000000ULL +
                                   static_cast<uint64_t>(actual_wakeup.tv_nsec) / 1000ULL;
        return arrival_time_us;
    }

    // Subsequent cycles: Calculate target time and sleep
    struct timespec target_time = calculateNextCycleTime();

    // Sleep until target time (absolute)
    // Note: System-level phase hooks (e.g., LD_PRELOAD) may delay actual wakeup beyond target_time.
    // We don't check for deadline miss before or after sleep, since:
    // 1. Phase delays are intentional and system-managed (not a real deadline miss)
    // 2. This is a benchmark environment with controlled execution (real misses are rare)
    // 3. Cycle progression follows calculated periods regardless of actual wakeup delays
    int ret = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target_time, nullptr);
    if (ret != 0) {
        DEBUG_LOG_CERR << "[FIFOScheduler] clock_nanosleep failed: " << strerror(ret) << std::endl;
        return 0;  // Return 0 on error
    }

    // Get actual wakeup time to report accurate arrival_time
    struct timespec actual_wakeup;
    clock_gettime(CLOCK_MONOTONIC, &actual_wakeup);

    current_cycle_++;

    // Use actual wakeup time as arrival_time (includes any system phase delays)
    uint64_t arrival_time_us = static_cast<uint64_t>(actual_wakeup.tv_sec) * 1000000ULL +
                               static_cast<uint64_t>(actual_wakeup.tv_nsec) / 1000ULL;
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

struct timespec FIFOScheduler::calculateNextCycleTime() {
    // Calculate target_time = first_job_arrival_time + current_cycle * period_ns
    uint64_t base_ns = (uint64_t)first_job_arrival_time_.tv_sec * 1000000000ULL +
                      first_job_arrival_time_.tv_nsec;
    uint64_t target_ns = base_ns + current_cycle_ * period_ns_;

    struct timespec result;
    result.tv_sec = target_ns / 1000000000ULL;
    result.tv_nsec = target_ns % 1000000000ULL;

    return result;
}


uint64_t FIFOScheduler::periodToNanoseconds(int period_ms) const {
    return (uint64_t)period_ms * 1000000ULL;
}
